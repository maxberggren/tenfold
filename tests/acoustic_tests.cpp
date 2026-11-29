// The steel-string acoustic (acoustic.h; Chords ACOUSTIC, Arp acoustic):
// intonation across the neck, the stiff strings' stretched partials, steel's
// lasting shimmer against nylon's, pick against finger and thumb, the pluck
// position's comb, the dreadnought's air and top modes, chucks, re-strike
// hygiene, the chord book's shapes and capo, the strum's sweep and its
// chucked backbeat, levels, saving, the sounds' saved indices and the CPU.

#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <set>
#include <vector>

#include <QJsonArray>

#include "acoustic.h"
#include "arp.h"
#include "chords.h"
#include "nylonguitar.h"
#include "testkit.h"

using namespace tf;

namespace {

constexpr float kRate = 48000.0f;
constexpr int kChordsPart = 2;
constexpr int kArpPart = 4;

// One string struck and left to ring, dry (no body): the string's own output.
std::vector<float> ringString(float midi, const acoustic::Stroke &st, double seconds, int string = -1) {
    acoustic::SteelString s;
    s.strike(midi, st, kRate, 0x1234u, string);
    std::vector<float> out(size_t(seconds * kRate));
    for (auto &x : out)
        x = s.step();
    return out;
}

// One string through the dreadnought's body, mono.
std::vector<float> ringGuitar(float midi, const acoustic::Stroke &st, double seconds) {
    static acoustic::Body body; // big: off the stack
    body.init(kRate);
    body.dampSympathy(st.mute > 0.5f); // a chuck's hand is on every string
    acoustic::SteelString s;
    s.strike(midi, st, kRate, 0x1234u);
    const int total = int(seconds * kRate);
    std::vector<float> out;
    out.reserve(size_t(total));
    float in[64], l[64], r[64];
    for (int done = 0; done < total; done += 64) {
        const int n = std::min(64, total - done);
        for (int i = 0; i < n; ++i)
            in[i] = s.step();
        std::fill(l, l + n, 0.0f);
        std::fill(r, r + n, 0.0f);
        body.process(in, in, l, r, n);
        for (int i = 0; i < n; ++i)
            out.push_back(0.5f * (l[i] + r[i]));
    }
    return out;
}

double levelAt(const std::vector<float> &x, double from, double len, double hz) {
    const size_t a = size_t(from * kRate), n = size_t(len * kRate);
    double re = 0, im = 0;
    const double step = 2.0 * M_PI * hz / kRate;
    for (size_t i = 0; i < n && a + i < x.size(); ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(n - 1));
        re += w * double(x[a + i]) * std::cos(step * double(i));
        im -= w * double(x[a + i]) * std::sin(step * double(i));
    }
    return 20.0 * std::log10(std::sqrt(re * re + im * im) / (0.25 * double(n)) + 1e-15);
}

// The frequency of the strongest component within centsSpan of hz.
double peakHz(const std::vector<float> &x, double from, double len, double hz, double centsSpan = 40.0) {
    double best = hz, top = -1e9;
    const double lo = hz * std::exp2(-centsSpan / 1200.0), hi = hz * std::exp2(centsSpan / 1200.0);
    const double step = std::max(0.05, 0.25 / len);
    for (double f = lo; f <= hi; f += step) {
        const double l = levelAt(x, from, len, f);
        if (l > top)
            top = l, best = f;
    }
    const double c = best;
    for (double f = c - step; f <= c + step; f += step / 20.0) {
        const double l = levelAt(x, from, len, f);
        if (l > top)
            top = l, best = f;
    }
    return best;
}

double cents(double a, double b) { return 1200.0 * std::log2(a / b); }

std::vector<double> powerSpectrum(const std::vector<float> &x, size_t start, size_t n) {
    if (start + n > x.size())
        return {};
    std::vector<std::complex<double>> buf(n);
    for (size_t i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(n - 1));
        buf[i] = double(x[start + i]) * w;
    }
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(buf[i], buf[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const std::complex<double> wl = std::polar(1.0, -2.0 * M_PI / double(len));
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> w = 1.0;
            for (size_t k = 0; k < len / 2; ++k) {
                const auto u = buf[i + k], v = buf[i + k + len / 2] * w;
                buf[i + k] = u + v;
                buf[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
    std::vector<double> p(n / 2);
    for (size_t k = 1; k < n / 2; ++k)
        p[k] = std::norm(buf[k]);
    return p;
}

double centroid(const std::vector<float> &x, double from, size_t n = 1 << 13) {
    const auto spec = powerSpectrum(x, size_t(from * kRate), n);
    double num = 0, den = 0;
    for (size_t k = 1; k < spec.size(); ++k) {
        num += spec[k] * double(k) * kRate / double(n);
        den += spec[k];
    }
    return den > 0 ? num / den : 0.0;
}

double bandDb(const std::vector<float> &x, double from, double lo, double hi, size_t n = 1 << 13) {
    const auto spec = powerSpectrum(x, size_t(from * kRate), n);
    double in = 0;
    for (size_t k = 1; k < spec.size(); ++k) {
        const double f = double(k) * kRate / double(n);
        if (f >= lo && f < hi)
            in += spec[k];
    }
    return 10.0 * std::log10(in + 1e-30);
}

double rmsDb(const std::vector<float> &x, double from, double to) {
    double s = 0;
    size_t n = 0;
    for (size_t i = size_t(from * kRate); i < size_t(to * kRate) && i < x.size(); ++i, ++n)
        s += double(x[i]) * x[i];
    return 10.0 * std::log10(s / double(std::max<size_t>(1, n)) + 1e-30);
}

std::vector<float> mono(const testkit::Take &t) {
    std::vector<float> m(t.left.size());
    for (size_t i = 0; i < m.size(); ++i)
        m[i] = 0.5f * (t.left[i] + t.right[i]);
    return m;
}

// ← from the first sound goes round the end, back to ACOUSTIC on Chords,
// acoustic on the Arp (sounds added after them are stepped past).
std::string chordsSelect() { std::string s = "page 0 3\n"; for (int k = 0; k < chords::StyleCount - int(chords::Acoustic); ++k) s += "key " + std::to_string(0.005 + 0.004 * k) + " Left\n"; return s; }
std::string arpSelect() { std::string s = "page 0 5\n"; for (int k = 0; k < arp::SoundCount - int(arp::Acoustic); ++k) s += "key " + std::to_string(0.005 + 0.004 * k) + " Left\n"; return s; }

// A chord column's centre and a colour row's (triad: row 2).
float colX(int col) { return (float(col) + 0.5f) / 7.0f; }
constexpr float kTriadY = 0.40f;

int popcount(int v) { return __builtin_popcount(unsigned(v)); }

} // namespace

class AcousticTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("alone", "staysInsideTheCpuBudget")
    Q_CLASSINFO("dev", "everyNoteIsInTune chordBookPlaysRealShapes chordsAcousticStrumsAndSaves "
                       "arpAcousticFingerpicksAndSaves existingSoundsKeepTheirIndices")

private slots:
    void everyNoteIsInTune() {
        // Open and fretted, on the string the note falls on: within 1.5 cents.
        acoustic::Stroke st;
        st.vel = 0.7f;
        st.tone = 0.5f;
        for (float midi : {40.0f, 43.0f, 45.0f, 50.0f, 52.0f, 55.0f, 57.0f, 59.0f, 62.0f, 64.0f, 67.0f, 72.0f, 76.0f}) {
            const auto x = ringString(midi, st, 1.6);
            const double hz = midiToHz(midi);
            const double got = peakHz(x, 0.5, 1.0, hz);
            const double err = cents(got, hz);
            qInfo("acoustic %.0f: %.3f Hz for %.3f (%+.2f cents)", double(midi), got, hz, err);
            QVERIFY2(std::fabs(err) < 1.5, qPrintable(QStringLiteral("midi %1: %2 cents").arg(midi).arg(err)));
        }
    }

    void stiffStringsStretchTheirPartials() {
        // f_n = n f0 sqrt(1 + B n^2): the open B3's 8th partial ~3 cents
        // sharp, and four times the stretch at the 12th fret (B over L^2).
        acoustic::Stroke st;
        st.tone = 0.8f;
        auto stretch = [&](float midi, int s, int n) {
            const auto x = ringString(midi, st, 1.6, s);
            const double f0 = peakHz(x, 0.3, 1.0, midiToHz(midi), 20.0);
            const double fn = peakHz(x, 0.3, 1.0, n * f0, 30.0);
            return cents(fn, n * f0);
        };
        const double B = acoustic::stringSpec(4).B;
        const double want0 = 1200.0 * std::log2(std::sqrt(1.0 + B * 64.0));
        const double open = stretch(59.0f, 4, 8);
        const double want12 = 1200.0 * std::log2(std::sqrt(1.0 + 4.0 * B * 16.0));
        const double high = stretch(71.0f, 4, 4);
        qInfo("B3 open 8th partial %+.2f cents (theory %+.2f); B4 at the 12th, 4th partial %+.2f (theory %+.2f)",
              open, want0, high, want12);
        QVERIFY2(std::fabs(open - want0) < 1.0, qPrintable(QString::number(open)));
        QVERIFY2(std::fabs(high - want12) < 1.0, qPrintable(QString::number(high)));
        QVERIFY(open > 1.5);
    }

    void steelKeepsItsShimmer() {
        // The partials near 3 kHz of a steel string last: their T60 is at
        // least 1.2 s, and well over the nylon string's at the same note.
        acoustic::Stroke st;
        st.vel = 0.8f;
        st.tone = 0.6f;
        const float midi = 52.0f; // E3, the D string
        const auto steel = ringString(midi, st, 3.0);
        nylonguitar::NylonString ny;
        ny.pluck(midi, 0.8f, 0.6f, kRate, 7u);
        std::vector<float> nylon(size_t(3.0 * kRate));
        for (auto &x : nylon)
            x = ny.step();
        auto t60 = [](const std::vector<float> &x) {
            const double a = bandDb(x, 0.2, 2400, 3600), b = bandDb(x, 1.2, 2400, 3600);
            return 60.0 / std::max(1e-3, (a - b) / 1.0);
        };
        const double ts = t60(steel), tn = t60(nylon);
        qInfo("T60 at 2.4-3.6 kHz: steel %.2f s, nylon %.2f s", ts, tn);
        QVERIFY2(ts > 1.2, qPrintable(QString::number(ts)));
        QVERIFY2(ts > 1.6 * tn, qPrintable(QStringLiteral("steel %1 nylon %2").arg(ts).arg(tn)));
        // And the fundamental of an open bass string rings for seconds.
        const auto e2 = ringString(40.0f, st, 4.0);
        const double drop = levelAt(e2, 0.3, 0.5, 82.4) - levelAt(e2, 3.0, 0.5, 82.4);
        qInfo("E2 fundamental falls %.1f dB from 0.3 s to 3 s (T60 %.1f s)", drop, 60.0 * 2.7 / drop);
        QVERIFY2(drop < 30.0 && drop > 4.0, qPrintable(QString::number(drop)));
    }

    void pickIsBrighterThanFingerAndThumb() {
        // The attack's treble (3-8 kHz in its first 40 ms, against its
        // 100-1000 Hz): a pick's slip-off and a nail-edged finger about as
        // bright, both far brighter than the thumb's flesh, and a hard pick
        // brighter than a soft one.
        auto treble = [](acoustic::Touch t, float tone, float vel) {
            acoustic::Stroke st;
            st.vel = vel;
            st.tone = tone;
            st.touch = t;
            const auto x = ringString(50.0f, st, 0.3);
            return bandDb(x, 0.0, 3000, 8000, 2048) - bandDb(x, 0.0, 100, 1000, 2048);
        };
        const double pick = treble(acoustic::Touch::Pick, 0.5f, 0.8f), finger = treble(acoustic::Touch::Finger, 0.5f, 0.8f),
                     thumb = treble(acoustic::Touch::Thumb, 0.5f, 0.8f), soft = treble(acoustic::Touch::Pick, 0.05f, 0.4f);
        qInfo("D3 attack treble vs body: pick %.1f dB, soft pick %.1f, finger %.1f, thumb %.1f", pick, soft, finger, thumb);
        QVERIFY(pick > finger - 2.0); // a nail-edged finger is about as bright as a pick
        QVERIFY(finger > thumb + 6.0);
        QVERIFY(pick > soft + 6.0);
    }

    void pluckPositionCutsItsComb() {
        // A finger at 13 cm from the saddle of the open A string (beta
        // ~0.2): the 5th partial falls in the comb's notch.
        acoustic::Stroke st;
        st.touch = acoustic::Touch::Finger;
        st.tone = 0.0f;
        st.vel = 0.8f;
        const auto x = ringString(45.0f, st, 1.2, 1);
        const double f0 = 110.0;
        const double h4 = levelAt(x, 0.1, 0.8, 4 * f0 * 1.0003), h5 = levelAt(x, 0.1, 0.8, 5 * f0 * 1.0005),
                     h6 = levelAt(x, 0.1, 0.8, 6 * f0 * 1.0007);
        qInfo("A2 beta~0.2: h4 %.1f h5 %.1f h6 %.1f dB", h4, h5, h6);
        QVERIFY2(h5 < 0.5 * (h4 + h6) - 8.0, qPrintable(QStringLiteral("%1 %2 %3").arg(h4).arg(h5).arg(h6)));
    }

    void bodyHasAirAndTopModes() {
        // The dreadnought's impulse response: peaks at the air mode (~100
        // Hz) and the top's (~200 Hz), the anti-resonance between them.
        static acoustic::Body body;
        body.init(kRate);
        const int n = int(0.5 * kRate);
        const size_t un = static_cast<size_t>(n);
        std::vector<float> l(un), r(un), in(un, 0.0f);
        in[0] = 1.0f;
        for (int at = 0; at < n; at += 64) {
            const int k = std::min(64, n - at);
            body.process(in.data() + at, in.data() + at, l.data() + at, r.data() + at, k, false, false);
        }
        std::vector<float> m(un);
        for (int i = 0; i < n; ++i)
            m[size_t(i)] = 0.5f * (l[size_t(i)] + r[size_t(i)]);
        auto at = [&](double hz) { return levelAt(m, 0.0, 0.5, hz); };
        const double a0 = std::max({at(96), at(101), at(106)}), t11 = std::max({at(192), at(198), at(204)});
        const double dip = std::min({at(140), at(150), at(160)}), low = at(60);
        qInfo("body: A0 %.1f dB, T11 %.1f dB, dip %.1f dB, 60 Hz %.1f dB, 400 %.1f, 700 %.1f, 2.8k %.1f", a0, t11,
              dip, low, at(404), at(700), at(2850));
        QVERIFY(a0 > dip + 6.0);
        QVERIFY(t11 > dip + 6.0);
        QVERIFY(a0 > low + 6.0);
        // The dreadnought's mid scoop: quieter at 700 Hz than at its top's 400.
        QVERIFY(at(690) < at(404));
    }

    void chuckIsPercussiveAndDies() {
        acoustic::Stroke st;
        st.vel = 0.9f;
        const auto open = ringGuitar(52.0f, st, 0.4);
        st.mute = 1.0f;
        const auto dead = ringGuitar(52.0f, st, 0.4);
        const double openLate = rmsDb(open, 0.15, 0.35), deadLate = rmsDb(dead, 0.15, 0.35);
        const double deadHit = rmsDb(dead, 0.0, 0.03), openHit = rmsDb(open, 0.0, 0.03);
        qInfo("chuck: hit %.1f dB (open %.1f), 150-350 ms %.1f dB (open %.1f)", deadHit, openHit, deadLate, openLate);
        QVERIFY(deadLate < openLate - 25.0);
        QVERIFY(deadHit > openHit - 12.0);
        // Struck dead, the string's pitch is barely there next to its noise.
        QVERIFY(levelAt(dead, 0.0, 0.06, 164.8) < levelAt(open, 0.0, 0.06, 164.8) - 6.0);
    }

    void restrikeIsClickFreeAndSleeps() {
        // Struck again and again while ringing (a strum's repeated strings),
        // then muted: never a jump, never a NaN or a denormal, silent at the
        // end and asleep.
        acoustic::SteelString s;
        acoustic::Stroke st;
        float maxJump = 0, last = 0, peak = 0;
        bool finite = true, denormal = false;
        const int total = int(6.0 * kRate);
        for (int i = 0; i < total; ++i) {
            if (i % int(0.125 * kRate) == 0 && i < int(3.0 * kRate)) {
                st.up = (i / int(0.125 * kRate)) % 2 == 1;
                st.vel = st.up ? 0.6f : 0.95f;
                st.mute = (i / int(0.125 * kRate)) % 8 == 4 ? 1.0f : 0.0f;
                s.strike(45.0f + float((i / int(0.5 * kRate)) % 3) * 2.0f, st, kRate, uint32_t(i) | 1u, 1);
            }
            if (i == int(3.5 * kRate))
                s.damp(0.06f);
            const float x = s.step();
            finite &= std::isfinite(x);
            denormal |= x != 0.0f && std::fabs(x) < 1e-30f;
            maxJump = std::max(maxJump, std::fabs(x - last));
            peak = std::max(peak, std::fabs(x));
            last = x;
        }
        qInfo("restrike: peak %.3f, largest step %.3f", peak, maxJump);
        QVERIFY(finite);
        QVERIFY(!denormal);
        QVERIFY(peak < 1.5);
        QVERIFY2(maxJump < 0.5 * peak + 0.05, qPrintable(QString::number(maxJump)));
        QVERIFY(!s.active);
        QCOMPARE(s.step(), 0.0f);
    }

    void chordBookPlaysRealShapes() {
        // The open chords every player knows, at the nut, exactly.
        struct Want {
            int root;
            std::vector<int> rel;
            int frets[6];
        };
        const Want book[] = {
            {0, {0, 4, 7}, {-1, 3, 2, 0, 1, 0}},       // C
            {7, {0, 4, 7}, {3, 2, 0, 0, 0, 3}},        // G
            {2, {0, 4, 7}, {-1, -1, 0, 2, 3, 2}},      // D
            {9, {0, 4, 7}, {-1, 0, 2, 2, 2, 0}},       // A
            {4, {0, 4, 7}, {0, 2, 2, 1, 0, 0}},        // E
            {9, {0, 3, 7}, {-1, 0, 2, 2, 1, 0}},       // Am
            {4, {0, 3, 7}, {0, 2, 2, 0, 0, 0}},        // Em
            {2, {0, 3, 7}, {-1, -1, 0, 2, 3, 1}},      // Dm
            {5, {0, 4, 7}, {1, 3, 3, 2, 1, 1}},        // F, the E-shape barre
            {11, {0, 3, 7}, {-1, 2, 4, 4, 3, 2}},      // Bm, the A-shape barre
            {7, {0, 4, 7, 10}, {3, 2, 0, 0, 0, 1}},    // G7
            {4, {0, 4, 7, 10}, {0, 2, 0, 1, 0, 0}},    // E7
            {0, {0, 4, 7, 11}, {-1, 3, 2, 0, 0, 0}},   // Cmaj7
            {9, {0, 3, 7, 10}, {-1, 0, 2, 0, 1, 0}},   // Am7
            {11, {0, 4, 7, 10}, {-1, 2, 1, 2, 0, 2}},  // B7
        };
        for (const auto &w : book) {
            const auto sh = acoustic::findShape(w.root, w.rel.data(), int(w.rel.size()), 0);
            QString got;
            for (int f : sh.fret)
                got += f < 0 ? QStringLiteral("x") : QString::number(f);
            QString want;
            for (int f : w.frets)
                want += f < 0 ? QStringLiteral("x") : QString::number(f);
            QVERIFY2(sh.valid && got == want, qPrintable(got + QStringLiteral(" for ") + want));
        }
        // Every chord the page can ask for, in every register, is a shape a
        // hand can hold: the root in the bass and lowest, every tone there
        // (a seventh may drop its fifth), at most four fingers or a barre and
        // three, a reach of four frets, at least four strings (three for a
        // power chord) and no more than one muted inside it.
        const std::vector<std::vector<int>> kinds = {{0, 7},        {0, 5, 7},     {0, 2, 7},     {0, 4, 7},
                                                     {0, 3, 7},     {0, 3, 6},     {0, 2, 4, 7},  {0, 2, 3, 7},
                                                     {0, 4, 7, 10}, {0, 3, 7, 10}, {0, 4, 7, 11}, {0, 3, 6, 10}};
        for (int reg = -2; reg <= 3; ++reg)
            for (int root = 0; root < 12; ++root)
                for (const auto &k : kinds) {
                    const auto sh = acoustic::findShape(root, k.data(), int(k.size()), reg);
                    QVERIFY2(sh.valid, qPrintable(QStringLiteral("root %1 kind %2 reg %3").arg(root).arg(k.size()).arg(reg)));
                    int want = 0, have = 0, lowestMidi = 99, fmin = 99, fmax = -1, fretted = 0, gaps = 0, count = 0;
                    for (int r : k)
                        want |= 1 << r;
                    for (int s = 0; s < 6; ++s) {
                        if (sh.fret[s] < 0) {
                            if (count > 0)
                                ++gaps;
                            continue;
                        }
                        ++count;
                        const int m = acoustic::kOpenMidi[s] + sh.fret[s];
                        QCOMPARE(int(sh.midi[s]), m);
                        if (count == 1)
                            QCOMPARE((m - root + 120) % 12, 0);
                        lowestMidi = std::min(lowestMidi, m);
                        have |= 1 << ((m - root + 120) % 12);
                        if (sh.fret[s] > sh.capo) {
                            ++fretted;
                            fmin = std::min(fmin, sh.fret[s]);
                            fmax = std::max(fmax, sh.fret[s]);
                        }
                    }
                    for (int s = 5; s >= 0 && sh.fret[s] < 0; --s)
                        --gaps;
                    QCOMPARE(lowestMidi, int(sh.midi[sh.lowest]));
                    int missing = want & ~have;
                    if (k.size() >= 4)
                        missing &= ~(1 << 7);
                    QVERIFY2(missing == 0, qPrintable(QStringLiteral("root %1 reg %2 missing %3").arg(root).arg(reg).arg(missing)));
                    QVERIFY(count >= (popcount(want) <= 2 ? 3 : 4));
                    QVERIFY(gaps <= 1);
                    if (fretted > 0)
                        QVERIFY(fmax - fmin <= 3);
                    QVERIFY(fretted <= 4 || sh.barre);
                    QVERIFY(fmax <= 15);
                }
    }

    void capoRaisesTheRegister() {
        // ↑ puts a capo on: the same chord in an open shape further up, its
        // open strings at the capo.
        const int maj[3] = {0, 4, 7};
        const auto low = acoustic::findShape(2, maj, 3, 0), up = acoustic::findShape(2, maj, 3, 1),
                   high = acoustic::findShape(2, maj, 3, 2);
        QCOMPARE(low.capo, 0);
        QVERIFY(up.capo >= 2 && up.capo <= 7);
        QVERIFY(high.capo >= 5);
        auto top = [](const acoustic::Shape &s) {
            float t = 0;
            for (float m : s.midi)
                t = std::max(t, m);
            return t;
        };
        QVERIFY(top(up) > top(low));
        // Its open strings ring in sympathy at the capo's pitches.
        int opens = 0;
        for (int f : up.fret)
            opens += f == up.capo;
        QVERIFY(opens >= 1);
        // And it is cached: asked again, the same shape.
        acoustic::ShapeCache cache;
        const auto &a = cache.get(2, maj, 3, 1);
        const auto &b = cache.get(2, maj, 3, 1);
        QCOMPARE(&a, &b);
        QCOMPARE(a.capo, up.capo);
    }

    void chordsAcousticStrumsAndSaves() {
        // On the page: plays, at a level beside NYLON and CLEAN, brighter
        // pressed harder, wide but mono-safe, and saved by name.
        auto playChord = [](double p) {
            char buf[160];
            std::snprintf(buf, sizeof buf, "tempo 0 96\ntap 0.1 0.0625 0.95\ndown 0.3 1 %.4f %.4f p=%.2f\nup 2.6 1\nend 3.2\n",
                          colX(0), kTriadY, p);
            return testkit::play(chordsSelect() + buf);
        };
        QString status;
        const auto soft = playChord(0.15), med = playChord(0.6), hard = playChord(0.95);
        testkit::play(chordsSelect() + "end 0.3\n", [&](Session &s) { status = s.pageStatus(); });
        QVERIFY2(status.contains(QStringLiteral("ACOUSTIC")), qPrintable(status));
        QVERIFY(soft.error.empty() && med.error.empty() && hard.error.empty());
        QVERIFY(soft.finite() && med.finite() && hard.finite());
        QVERIFY2(hard.peak() < 0.96 && hard.peak() > 0.1, qPrintable(QString::number(hard.peak())));
        const double medDb = 20.0 * std::log10(med.rms(0.3, 1.5) + 1e-12);
        qInfo("Chords ACOUSTIC p=0.6: %.1f dBFS RMS, peak %.3f", medDb, med.peak());
        QVERIFY2(medDb > -21.0 && medDb < -15.0, qPrintable(QString::number(medDb)));
        const auto ms = mono(soft), mh = mono(hard);
        const double cs = centroid(ms, 0.32), ch = centroid(mh, 0.32);
        const double ts = bandDb(ms, 0.3, 3000, 8000, 4096) - bandDb(ms, 0.3, 100, 1000, 4096),
                     th = bandDb(mh, 0.3, 3000, 8000, 4096) - bandDb(mh, 0.3, 100, 1000, 4096);
        qInfo("Chords ACOUSTIC centroid soft %.0f Hz, hard %.0f Hz; strum treble soft %.1f dB, hard %.1f dB", cs, ch,
              ts, th);
        QVERIFY(ch > cs * 1.08);
        QVERIFY(th > ts + 4.0);
        QVERIFY(hard.rms(0.3, 1.5) > 1.4 * soft.rms(0.3, 1.5));
        double lr = 0, ll = 0, rr = 0;
        for (size_t i = size_t(0.35 * kRate); i < size_t(2.2 * kRate); ++i) {
            lr += double(med.left[i]) * med.right[i];
            ll += double(med.left[i]) * med.left[i];
            rr += double(med.right[i]) * med.right[i];
        }
        const double corr = lr / std::sqrt(std::max(1e-18, ll * rr));
        qInfo("Chords ACOUSTIC L/R correlation %.2f", corr);
        QVERIFY(corr > 0.4 && corr < 0.95);
        // It rings on after the strum, and stops once let go.
        QVERIFY(med.rms(1.8, 2.5) > 0.08 * med.rms(0.3, 0.8)); // a fretted Am: overall T60 ~4 s
        QVERIFY(med.rms(3.0, 3.2) < 0.5 * med.rms(1.8, 2.5));

        testkit::reopen(chordsSelect() + "end 0.4\n", 0.3, [](Session &, Session &opened, const QJsonObject &doc) {
            const QJsonObject saved =
                doc[QStringLiteral("parts")].toArray()[kChordsPart].toObject()[QStringLiteral("settings")].toObject();
            QCOMPARE(saved[QStringLiteral("sound")].toString(), QStringLiteral("ACOUSTIC"));
            QVERIFY2(opened.pageStatus(kChordsPart).contains(QStringLiteral("ACOUSTIC")),
                     qPrintable(opened.pageStatus(kChordsPart)));
        });
    }

    void strumSweepsTheStrings() {
        // A chord struck on its own (HOLD): the pick crosses five or six
        // strings over 15 to 60 ms, low to high, each string's tick heard.
        const auto take = testkit::play(chordsSelect() + "tempo 0 96\ntap 0.1 0.0625 0.95\n" +
                                        "down 0.5 1 " + std::to_string(colX(2)) + " 0.40 p=0.6\nup 1.5 1\nend 1.6\n");
        const auto m = mono(take);
        // The onsets: 1 ms bins of the second difference's energy (the
        // pick ticks) that jump past three times the loudest of the 4 ms
        // before them.
        const size_t a = size_t(0.45 * kRate), bins = 200, w = size_t(0.001 * kRate);
        std::vector<double> e(bins, 0.0);
        for (size_t b = 0; b < bins; ++b)
            for (size_t j = 0; j < w; ++j) {
                const size_t i = a + b * w + j;
                const double d = double(m[i + 1]) - 2.0 * m[i] + m[i - 1];
                e[b] += d * d;
            }
        const double top = *std::max_element(e.begin(), e.end());
        std::vector<double> onsets;
        for (size_t b = 4; b < bins; ++b) {
            const double before = std::max({e[b - 1], e[b - 2], e[b - 3], e[b - 4]});
            if (e[b] > 0.03 * top && e[b] > 3.0 * before)
                onsets.push_back(0.45 + double(b) * 0.001);
        }
        QString list;
        for (double o : onsets)
            list += QString::number((o) * 1000.0, 'f', 1) + QStringLiteral(" ");
        qInfo("strum onsets (ms): %s", qPrintable(list));
        QVERIFY2(onsets.size() >= 4, qPrintable(list));
        // (Only this strum's: the first 80 ms.)
        while (onsets.size() > 1 && onsets.back() - onsets.front() > 0.08)
            onsets.pop_back();
        QVERIFY2(onsets.size() >= 4, qPrintable(list));
        const double spread = onsets.back() - onsets.front();
        QVERIFY2(spread > 0.012 && spread < 0.07, qPrintable(list));
    }

    void shortGateChucksTheBackbeat() {
        // 8THS (held on the rail: a tap on the lit cell would turn the gate
        // off): with a long gate every stroke rings; short, the
        // downstroke on beat 2 is a chuck, dead within a few tens of ms.
        auto bar = [](float y) {
            char buf[200];
            std::snprintf(buf, sizeof buf, "tempo 0 120\ndown 0.05 9 0.3125 %.2f\nup 0.45 9\ndown 0.5 1 %.4f 0.40 p=0.6\nup 4.4 1\nend 4.5\n",
                          y, colX(0));
            return testkit::play(chordsSelect() + buf);
        };
        const auto open = bar(0.97f), chucked = bar(0.85f);
        // Beat 2 of the bar the chord started in: the gate's grid follows
        // the transport, so find the beat after 0.5 s: at 120 BPM a beat is
        // 0.5 s; bars start at 0, so beat 2 is at 0.5 + n*2.0.
        const auto mo = mono(open), mc = mono(chucked);
        // Energy 60-200 ms after the backbeat stroke (2.5 s) against the same
        // after the downbeat (2.0 s).
        const double oBack = rmsDb(mo, 2.56, 2.70), oDown = rmsDb(mo, 2.06, 2.20);
        const double cBack = rmsDb(mc, 2.56, 2.70), cDown = rmsDb(mc, 2.06, 2.20);
        qInfo("open: downbeat %.1f backbeat %.1f dB; chucked: downbeat %.1f backbeat %.1f dB", oDown, oBack, cDown, cBack);
        QVERIFY(std::fabs(oBack - oDown) < 6.0);
        QVERIFY(cBack < cDown - 6.0);
        QVERIFY(chucked.finite() && chucked.peak() < 0.96);
    }

    void arpAcousticFingerpicksAndSaves() {
        const std::string script = arpSelect() + "down 0.3 1 0.04 0.32\nup 3.5 1\nend 4.5\n";
        QString status;
        const auto take = testkit::play(script, [&](Session &s) { status = s.pageStatus(); });
        QVERIFY(take.error.empty());
        QVERIFY(take.finite());
        QVERIFY2(take.peak() < 0.96 && take.peak() > 0.08, qPrintable(QString::number(take.peak())));
        const double db = 20.0 * std::log10(take.rms(0.5, 3.2) + 1e-12);
        qInfo("Arp acoustic: %.1f dBFS RMS, peak %.3f", db, take.peak());
        QVERIFY2(db > -26.0 && db < -14.0, qPrintable(QString::number(db)));
        QVERIFY2(status.contains(QStringLiteral("acoustic")), qPrintable(status));
        testkit::reopen(arpSelect() + "end 0.3\n", 0.25, [](Session &, Session &opened, const QJsonObject &doc) {
            const QJsonObject saved =
                doc[QStringLiteral("parts")].toArray()[kArpPart].toObject()[QStringLiteral("settings")].toObject();
            QCOMPARE(saved[QStringLiteral("sound")].toString(), QStringLiteral("acoustic"));
            QVERIFY2(opened.pageStatus(kArpPart).contains(QStringLiteral("acoustic")),
                     qPrintable(opened.pageStatus(kArpPart)));
        });
    }

    void existingSoundsKeepTheirIndices() {
        // New sounds go on the end: what songs and loops store stays put.
        QCOMPARE(int(chords::Pad), 0);
        QCOMPARE(int(chords::Nylon), 16);
        QCOMPARE(int(chords::Clean), 19);
        QCOMPARE(int(chords::Brass), 20);
        QCOMPARE(int(chords::Acoustic), 22);
        QVERIFY(int(chords::StyleCount) >= 27); // (sounds added later go on the end)
        QCOMPARE(QString::fromUtf8(chords::styleDef(chords::Acoustic).name), QStringLiteral("ACOUSTIC"));
        QCOMPARE(QString::fromUtf8(chords::styleDef(chords::Brass).name), QStringLiteral("BRASS"));
        QCOMPARE(QString::fromUtf8(chords::styleDef(chords::Nylon).name), QStringLiteral("NYLON"));
        QCOMPARE(int(arp::Nylon), 15);
        QCOMPARE(int(arp::Felt), 16);
        QCOMPARE(int(arp::Chladni), 17);
        QCOMPARE(int(arp::Acoustic), 18);
        QVERIFY(int(arp::SoundCount) >= 28); // (sounds added later go on the end)
        QCOMPARE(QString::fromUtf8(arp::soundName(arp::Chladni)), QStringLiteral("chladni"));
        QCOMPARE(QString::fromUtf8(arp::soundName(arp::Acoustic)), QStringLiteral("acoustic"));
        QCOMPARE(QString::fromUtf8(arp::soundShort(arp::Acoustic)), QStringLiteral("ACOUSTIC"));
    }

    void staysInsideTheCpuBudget() {
        TENFOLD_TIMED();
        // Six strings re-strummed every eighth at 120 BPM through the body:
        // the Chords sound's cost for one held chord.
        static acoustic::Body body;
        body.init(kRate);
        acoustic::SteelString strings[6];
        const float chord[6] = {40, 47, 52, 55, 59, 67};
        float in[64], l[64], r[64];
        double sink = 0;
        const int blocks = int(4.0 * kRate) / 64;
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b) {
            if (b % 188 == 0)
                for (int s = 0; s < 6; ++s) {
                    acoustic::Stroke st;
                    st.up = (b / 188) % 2 == 1;
                    strings[s].strike(chord[s], st, kRate, uint32_t(b * 7 + s) | 1u, s);
                }
            for (int i = 0; i < 64; ++i) {
                float x = 0;
                for (auto &s : strings)
                    x += s.step();
                in[i] = x;
            }
            std::fill(l, l + 64, 0.0f);
            std::fill(r, r + 64, 0.0f);
            body.process(in, in, l, r, 64);
            sink += l[0];
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const double pct = 100.0 * ms / 4000.0;
        // One string alone.
        acoustic::SteelString one;
        one.strike(52.0f, acoustic::Stroke{}, kRate, 3u, 2);
        const auto t1 = std::chrono::steady_clock::now();
        for (int i = 0; i < int(4.0 * kRate); ++i)
            sink += one.step();
        const double oneMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count();
        qInfo("Acoustic CPU: six strings + body %.2f%% of real time; one string %.3f%% (sink %.2f)", pct,
              100.0 * oneMs / 4000.0, sink);
        QVERIFY2(pct < 8.0, qPrintable(QString::number(pct)));
    }
};

TESTKIT_REGISTER(AcousticTests)
#include "acoustic_tests.moc"
