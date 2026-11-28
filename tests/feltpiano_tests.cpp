// The felt upright acoustic piano (feltpiano.h): pitch accuracy across the
// keyboard, Fletcher upright string inharmonicity, coupled unison beating and
// two-stage prompt+aftersound decay, pitch-scaled ring times, velocity-driven
// felt hammer brightness and dynamic range, vertical intimacy & upright
// soundboard/sympathetic resonance, mechanical damper release & click hygiene,
// 10-finger real-time CPU budget, and full Chords ("FELT") + Arp ("Felt")
// integration.

#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

#include <QJsonArray>

#include "arp.h"
#include "chords.h"
#include "feltpiano.h"
#include "testkit.h"

using namespace tf;

namespace {

constexpr float kRate = 48000.0f;
constexpr int kChordsPart = 2;

std::string chordsFeltPrefix() {
    std::string s = "page 0 3\n";
    const int steps = chords::StyleCount - int(chords::Felt);
    for (int k = 0; k < steps; ++k) {
        char buf[48];
        std::snprintf(buf, sizeof buf, "key %.3f Left\n", 0.005 + 0.004 * k);
        s += buf;
    }
    return s;
}

std::string arpFeltPrefix() {
    std::string s = "page 0 5\n";
    const int steps = arp::SoundCount - int(arp::Felt);
    for (int k = 0; k < steps; ++k) {
        char buf[48];
        std::snprintf(buf, sizeof buf, "key %.3f Left\n", 0.005 + 0.004 * k);
        s += buf;
    }
    return s;
}

struct StereoBuf {
    std::vector<float> l, r;

    double rms(double from, double to) const {
        const size_t a = size_t(std::max(0.0, from) * kRate);
        const size_t b = std::min(l.size(), size_t(to * kRate));
        if (b <= a)
            return 0.0;
        double s = 0.0;
        for (size_t i = a; i < b; ++i)
            s += double(l[i]) * l[i] + double(r[i]) * r[i];
        return std::sqrt(s / double(2 * (b - a)));
    }
    double peak(double from = 0.0, double to = 1e9) const {
        const size_t a = size_t(std::max(0.0, from) * kRate);
        const size_t b = std::min(l.size(), size_t(to * kRate));
        double p = 0.0;
        for (size_t i = a; i < b; ++i)
            p = std::max({p, double(std::fabs(l[i])), double(std::fabs(r[i]))});
        return p;
    }
    double dc(double from = 0.0, double to = 1e9) const {
        const size_t a = size_t(std::max(0.0, from) * kRate);
        const size_t b = std::min(l.size(), size_t(to * kRate));
        if (b <= a)
            return 0.0;
        double sum = 0.0;
        for (size_t i = a; i < b; ++i)
            sum += 0.5 * (l[i] + r[i]);
        return sum / double(b - a);
    }
    bool finite() const {
        for (size_t i = 0; i < l.size(); ++i)
            if (!std::isfinite(l[i]) || !std::isfinite(r[i]))
                return false;
        return true;
    }
};

StereoBuf renderSingleNote(float midi, float vel, float intimacy, double holdSec, double totalSec,
                           bool withBoard = true) {
    feltpiano::Piano<8> piano;
    piano.init(kRate);
    piano.setIntimacy(intimacy);
    piano.setPedalBloom(0.30f);

    feltpiano::Note rawNote;
    rawNote.init(kRate, 0xFE1701u);

    if (withBoard)
        piano.noteOn(1, midi, vel, intimacy);
    else
        rawNote.strike(midi, vel, intimacy);

    const size_t total = size_t(totalSec * kRate);
    const size_t releaseAt = size_t(holdSec * kRate);
    StereoBuf out;
    out.l.assign(total, 0.0f);
    out.r.assign(total, 0.0f);

    bool released = false;
    for (size_t at = 0; at < total; at += kBlock) {
        if (!released && at >= releaseAt) {
            if (withBoard)
                piano.noteOff(1);
            else
                rawNote.release();
            released = true;
        }
        const int k = int(std::min<size_t>(kBlock, total - at));
        if (withBoard) {
            piano.render(out.l.data() + at, out.r.data() + at, k);
        } else {
            for (int i = 0; i < k; ++i)
                rawNote.step(out.l[at + size_t(i)], out.r[at + size_t(i)]);
            rawNote.finishBlock();
        }
    }
    return out;
}

// Hann-windowed DFT magnitude at a single frequency hz over [from, from+len).
double magAt(const std::vector<float> &l, const std::vector<float> &r, double from, double len, double hz) {
    const size_t a = size_t(from * kRate);
    const size_t n = std::min(size_t(len * kRate), l.size() > a ? l.size() - a : 0);
    if (n < 16)
        return 0.0;
    double re = 0.0, im = 0.0;
    const double step = 2.0 * M_PI * hz / double(kRate);
    for (size_t i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(n - 1));
        const double x = 0.5 * (double(l[a + i]) + double(r[a + i])) * w;
        re += x * std::cos(step * double(i));
        im -= x * std::sin(step * double(i));
    }
    return std::sqrt(re * re + im * im) / (0.25 * double(n));
}

// Finds peak frequency within ±cents of target hz.
double peakHz(const StereoBuf &buf, double from, double len, double targetHz, double centsRange = 45.0) {
    const double lo = targetHz * std::exp2(-centsRange / 1200.0);
    const double hi = targetHz * std::exp2(centsRange / 1200.0);
    const double step = std::max(0.05, 0.25 / len);
    double best = targetHz, bestMag = -1.0;
    for (double f = lo; f <= hi; f += step) {
        const double m = magAt(buf.l, buf.r, from, len, f);
        if (m > bestMag) {
            bestMag = m;
            best = f;
        }
    }
    const double c = best;
    for (double f = c - step; f <= c + step; f += step / 20.0) {
        const double m = magAt(buf.l, buf.r, from, len, f);
        if (m > bestMag) {
            bestMag = m;
            best = f;
        }
    }
    return best;
}

double centsDiff(double a, double b) { return 1200.0 * std::log2(a / b); }

// Spectral centroid (Hz) over [from, from+len) using a 4096-point radix-2 FFT.
double spectralCentroid(const std::vector<float> &l, const std::vector<float> &r, double from,
                        double *highShare8k = nullptr, double *bodyShare350 = nullptr) {
    constexpr int N = 4096;
    const size_t a = size_t(from * kRate);
    if (a + N > l.size())
        return 0.0;
    std::vector<double> re(N, 0.0), im(N, 0.0);
    for (int i = 0; i < N; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(N - 1));
        re[size_t(i)] = 0.5 * (double(l[a + size_t(i)]) + double(r[a + size_t(i)])) * w;
    }
    for (int i = 1, j = 0; i < N; ++i) {
        int bit = N >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j) {
            std::swap(re[size_t(i)], re[size_t(j)]);
            std::swap(im[size_t(i)], im[size_t(j)]);
        }
    }
    for (int len = 2; len <= N; len <<= 1) {
        const double ang = -2.0 * M_PI / double(len);
        const double wRe = std::cos(ang), wIm = std::sin(ang);
        for (int i = 0; i < N; i += len) {
            double uRe = 1.0, uIm = 0.0;
            for (int j = 0; j < len / 2; ++j) {
                const int p = i + j, q = p + len / 2;
                const double tRe = uRe * re[size_t(q)] - uIm * im[size_t(q)];
                const double tIm = uRe * im[size_t(q)] + uIm * re[size_t(q)];
                re[size_t(q)] = re[size_t(p)] - tRe;
                im[size_t(q)] = im[size_t(p)] - tIm;
                re[size_t(p)] += tRe;
                im[size_t(p)] += tIm;
                const double nRe = uRe * wRe - uIm * wIm;
                uIm = uRe * wIm + uIm * wRe;
                uRe = nRe;
            }
        }
    }
    double num = 0.0, den = 0.0, e8k = 0.0, eBody = 0.0;
    for (int k = 1; k < N / 2; ++k) {
        const double f = double(k) * double(kRate) / double(N);
        const double p = re[size_t(k)] * re[size_t(k)] + im[size_t(k)] * im[size_t(k)];
        const double m = std::sqrt(p);
        num += f * m;
        den += m;
        if (f >= 8000.0)
            e8k += p;
        if (f >= 100.0 && f <= 380.0)
            eBody += p;
    }
    double totalP = 0.0;
    for (int k = 1; k < N / 2; ++k)
        totalP += re[size_t(k)] * re[size_t(k)] + im[size_t(k)] * im[size_t(k)];
    if (highShare8k)
        *highShare8k = e8k / std::max(totalP, 1e-18);
    if (bodyShare350)
        *bodyShare350 = eBody / std::max(totalP, 1e-18);
    return den > 1e-12 ? num / den : 0.0;
}

} // namespace

class FeltPianoTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("alone", "tenFingerPolyphonyStaysInsideBudget")
    Q_CLASSINFO("dev",
                "tuningAcrossTheKeyboardIsExact velocityShapesFeltHammerTimbreAndDynamics "
                "audioHygieneZeroNaNInfDCOrClipping chordsPagePlaysFeltWithPressureAndIntimacy "
                "arpPagePlaysFeltCleanly")

private slots:
    void initTestCase() { feltpiano::prepare(kRate); }

    void tuningAcrossTheKeyboardIsExact() {
        // Bass bichords (2 strings) through high treble trichords (3 strings):
        // every fundamental lands within ±3.5 cents of concert pitch.
        QCOMPARE(feltpiano::unisonCount(36.0f), 2);
        QCOMPARE(feltpiano::unisonCount(45.0f), 2);
        QCOMPARE(feltpiano::unisonCount(46.0f), 3);
        QCOMPARE(feltpiano::unisonCount(60.0f), 3);
        for (float midi : {33.0f, 40.0f, 48.0f, 57.0f, 60.0f, 69.0f, 72.0f, 84.0f, 91.0f}) {
            const auto buf = renderSingleNote(midi, 0.7f, 0.45f, 1.2, 1.3, false);
            const double want = midiToHz(midi);
            const double got = peakHz(buf, 0.08, 0.65, want);
            const double err = std::fabs(centsDiff(got, want));
            QVERIFY2(err < 3.5, qPrintable(QString("MIDI %1: got %2 Hz vs %3 Hz (%4 cents)")
                                               .arg(midi)
                                               .arg(got, 0, 'f', 2)
                                               .arg(want, 0, 'f', 2)
                                               .arg(err, 0, 'f', 2)));
        }
    }

    void partialsStretchWithUprightInharmonicity() {
        // C4 (MIDI 60) struck briskly with open lid so upper partials shine:
        // partials 2..6 stretch progressively sharp according to Fletcher's B.
        const auto buf = renderSingleNote(60.0f, 0.95f, 0.12f, 1.8, 1.9, false);
        const double f1 = peakHz(buf, 0.08, 1.0, midiToHz(60.0));
        const double B = feltpiano::inharmonicityB(60.0f);
        QVERIFY2(B > 3.5e-4 && B < 7.0e-4, qPrintable(QString::number(B)));
        double prevStretch = -1.0;
        for (int n = 2; n <= 6; ++n) {
            const double fletcher = double(n) * f1 * std::sqrt((1.0 + B * n * n) / (1.0 + B));
            const double got = peakHz(buf, 0.06, 0.9, fletcher, 40.0);
            const double stretchCents = centsDiff(got, double(n) * f1);
            const double fletcherErr = std::fabs(centsDiff(got, fletcher));
            QVERIFY2(fletcherErr < 8.0, qPrintable(QString("n=%1: got %2 vs Fletcher %3 (%4 cents)")
                                                       .arg(n)
                                                       .arg(got, 0, 'f', 2)
                                                       .arg(fletcher, 0, 'f', 2)
                                                       .arg(fletcherErr, 0, 'f', 2)));
            QVERIFY2(stretchCents >= prevStretch - 0.5,
                     qPrintable(QString("n=%1 stretch %2 < prev %3").arg(n).arg(stretchCents).arg(prevStretch)));
            prevStretch = stretchCents;
        }
        // Partial 6 should be audibly stretched sharp (> 8 cents).
        QVERIFY2(prevStretch > 8.0, qPrintable(QString("partial 6 stretch only %1 cents").arg(prevStretch)));
    }

    void unisonStringsBeatAndProduceTwoStageDecay() {
        // Weinreich coupled strings: initial prompt decay is substantially
        // steeper than the warm singing aftersound, and the sustained tail
        // exhibits genuine unison beating rather than a static monotonic decay.
        const auto buf = renderSingleNote(60.0f, 0.8f, 0.45f, 3.6, 3.7, false);
        const double r0 = buf.rms(0.03, 0.13);
        const double r1 = buf.rms(0.55, 0.65);
        const double r2 = buf.rms(1.10, 1.25);
        const double r3 = buf.rms(2.80, 2.95);
        const double promptRate = 20.0 * std::log10(r0 / std::max(r1, 1e-9)) / 0.52;  // dB/s
        const double afterRate = 20.0 * std::log10(r2 / std::max(r3, 1e-9)) / 1.70;   // dB/s
        QVERIFY2(promptRate > afterRate * 1.4,
                 qPrintable(QString("prompt %1 dB/s vs after %2 dB/s").arg(promptRate).arg(afterRate)));
        QVERIFY2(afterRate > 1.2 && afterRate < 16.0, qPrintable(QString("after rate %1 dB/s").arg(afterRate)));

        // Measure gentle beating / non-monotonicity in the 2nd partial or RMS
        // envelope across 0.4..3.4 s (coupled detuned strings swell & breathe).
        double prevDb = 20.0 * std::log10(buf.rms(0.40, 0.50) + 1e-9);
        double maxBounceDb = -100.0;
        for (double t = 0.50; t <= 3.30; t += 0.10) {
            const double curDb = 20.0 * std::log10(buf.rms(t, t + 0.10) + 1e-9);
            maxBounceDb = std::max(maxBounceDb, curDb - prevDb);
            prevDb = curDb;
        }
        // Real beating produces gentle local swells (or near-flat plateaus) above
        // a pure exponential decay slope.
        QVERIFY2(maxBounceDb > -0.35, qPrintable(QString("static decay without beating: max step %1 dB").arg(maxBounceDb)));
    }

    void pitchScaledDecayBassRingsLongerThanTreble() {
        const auto bass = renderSingleNote(36.0f, 0.8f, 0.5f, 2.2, 2.3, true);
        const auto mid = renderSingleNote(60.0f, 0.8f, 0.5f, 2.2, 2.3, true);
        const auto treble = renderSingleNote(84.0f, 0.8f, 0.5f, 2.2, 2.3, true);
        const double keepBass = bass.rms(1.3, 1.8) / std::max(1e-9, bass.rms(0.05, 0.25));
        const double keepMid = mid.rms(1.3, 1.8) / std::max(1e-9, mid.rms(0.05, 0.25));
        const double keepTreble = treble.rms(1.3, 1.8) / std::max(1e-9, treble.rms(0.05, 0.25));
        QVERIFY2(keepBass > keepMid * 1.25 && keepMid > keepTreble * 1.6,
                 qPrintable(QString("retain bass %1, mid %2, treble %3").arg(keepBass).arg(keepMid).arg(keepTreble)));
    }

    void velocityShapesFeltHammerTimbreAndDynamics() {
        // Soft pp yields warm woollen intimacy (centroid ~350-750 Hz);
        // mf opens up warmly; ff compresses the felt to reveal rich singing
        // harmonics without harsh high-frequency energy (>8 kHz).
        const auto pp = renderSingleNote(60.0f, 0.16f, 0.58f, 1.0, 1.1, true);
        const auto mf = renderSingleNote(60.0f, 0.55f, 0.58f, 1.0, 1.1, true);
        const auto ff = renderSingleNote(60.0f, 0.96f, 0.58f, 1.0, 1.1, true);

        double high8kFF = 0.0;
        const double cPP = spectralCentroid(pp.l, pp.r, 0.04);
        const double cMF = spectralCentroid(mf.l, mf.r, 0.04);
        const double cFF = spectralCentroid(ff.l, ff.r, 0.04, &high8kFF);

        const double rmsPP = pp.rms(0.02, 0.50);
        const double rmsMF = mf.rms(0.02, 0.50);
        const double rmsFF = ff.rms(0.02, 0.50);

        std::fprintf(stderr,
                     "feltpiano C4 dynamics: pp=%.0f Hz (rms=%.4f, pk=%.3f) | mf=%.0f Hz (rms=%.4f, pk=%.3f) | "
                     "ff=%.0f Hz (rms=%.4f, pk=%.3f, >8k=%.4f)\n",
                     cPP, rmsPP, pp.peak(), cMF, rmsMF, mf.peak(), cFF, rmsFF, ff.peak(), high8kFF);

        QVERIFY2(cPP > 380.0 && cPP < 750.0, qPrintable(QString("pp centroid %1 Hz").arg(cPP)));
        QVERIFY2(cMF > cPP * 1.20, qPrintable(QString("mf %1 vs pp %2 Hz").arg(cMF).arg(cPP)));
        QVERIFY2(cFF > cMF * 1.18, qPrintable(QString("ff %1 vs mf %2 Hz").arg(cFF).arg(cMF)));
        QVERIFY2(high8kFF < 0.01, qPrintable(QString("ff >8kHz harshness %1").arg(high8kFF)));
        QVERIFY2(rmsFF > 3.2 * rmsPP && rmsMF > 1.5 * rmsPP,
                 qPrintable(QString("rms pp=%1 mf=%2 ff=%3").arg(rmsPP).arg(rmsMF).arg(rmsFF)));
    }

    void verticalIntimacyAndSoundboardShapeWarmth() {
        // Close muffled felt (intimacy=0.90) vs open lid upright (intimacy=0.10):
        const auto closeFelt = renderSingleNote(60.0f, 0.72f, 0.90f, 1.0, 1.1, true);
        const auto openLid = renderSingleNote(60.0f, 0.72f, 0.10f, 1.0, 1.1, true);
        const double cClose = spectralCentroid(closeFelt.l, closeFelt.r, 0.04);
        const double cOpen = spectralCentroid(openLid.l, openLid.r, 0.04);
        QVERIFY2(cOpen > cClose * 1.25,
                 qPrintable(QString("open %1 Hz vs close felt %2 Hz").arg(cOpen).arg(cClose)));

        // Soundboard enriches warm spruce body resonance (100-380 Hz).
        double bodyRaw = 0.0, bodyBoard = 0.0;
        const auto raw = renderSingleNote(64.0f, 0.65f, 0.55f, 0.8, 0.9, false);
        const auto board = renderSingleNote(64.0f, 0.65f, 0.55f, 0.8, 0.9, true);
        spectralCentroid(raw.l, raw.r, 0.04, nullptr, &bodyRaw);
        spectralCentroid(board.l, board.r, 0.04, nullptr, &bodyBoard);
        QVERIFY2(bodyBoard > bodyRaw * 1.05,
                 qPrintable(QString("soundboard body %1 vs raw %2").arg(bodyBoard).arg(bodyRaw)));

        // Sympathetic resonance halo rings gently after a short staccato chord
        // is damped when pedalBloom is high.
        feltpiano::Piano<8> dryP, bloomP;
        dryP.init(kRate);
        bloomP.init(kRate);
        dryP.setPedalBloom(0.0f);
        bloomP.setPedalBloom(0.95f);
        for (int i = 0; i < 3; ++i) {
            const float m = i == 0 ? 57.0f : i == 1 ? 60.0f : 64.0f;
            dryP.noteOn(i + 1, m, 0.8f, 0.5f);
            bloomP.noteOn(i + 1, m, 0.8f, 0.5f);
        }
        StereoBuf dBuf, bBuf;
        const size_t N = size_t(1.4 * kRate), offAt = size_t(0.25 * kRate);
        dBuf.l.assign(N, 0.0f), dBuf.r.assign(N, 0.0f);
        bBuf.l.assign(N, 0.0f), bBuf.r.assign(N, 0.0f);
        bool off = false;
        for (size_t at = 0; at < N; at += kBlock) {
            if (!off && at >= offAt) {
                for (int i = 1; i <= 3; ++i)
                    dryP.noteOff(i, 0.04f), bloomP.noteOff(i, 0.04f);
                off = true;
            }
            const int k = int(std::min<size_t>(kBlock, N - at));
            dryP.render(dBuf.l.data() + at, dBuf.r.data() + at, k);
            bloomP.render(bBuf.l.data() + at, bBuf.r.data() + at, k);
        }
        QVERIFY2(bBuf.rms(0.45, 0.95) > dBuf.rms(0.45, 0.95) * 1.3,
                 qPrintable(QString("bloom halo %1 vs dry %2").arg(bBuf.rms(0.45, 0.95)).arg(dBuf.rms(0.45, 0.95))));
    }

    void mechanicalRealismDamperReleaseAndNoClicks() {
        // Releasing a held note damps it cleanly and sleeps to 0 active voices,
        // and re-striking a ringing note creates zero click spike.
        feltpiano::Piano<8> piano;
        piano.init(kRate);
        piano.noteOn(1, 60.0f, 0.8f, 0.65f);
        StereoBuf buf;
        const size_t N = size_t(2.0 * kRate);
        buf.l.assign(N, 0.0f);
        buf.r.assign(N, 0.0f);
        for (size_t at = 0; at < N; at += kBlock) {
            if (at == size_t(0.35 * kRate))
                piano.noteOn(1, 60.0f, 0.85f, 0.65f); // re-strike mid-ring
            if (at == size_t(0.75 * kRate))
                piano.noteOff(1); // felt damper release
            const int k = int(std::min<size_t>(kBlock, N - at));
            piano.render(buf.l.data() + at, buf.r.data() + at, k);
        }
        QVERIFY(buf.finite());
        // No abrupt sample-to-sample jump across onset, re-strike, or release.
        double maxStep = 0.0;
        for (size_t i = 1; i < N; ++i)
            maxStep = std::max({maxStep, double(std::fabs(buf.l[i] - buf.l[i - 1])),
                                double(std::fabs(buf.r[i] - buf.r[i - 1]))});
        QVERIFY2(maxStep < 0.08, qPrintable(QString("max sample step %1").arg(maxStep)));
        // Clean damper decay after 0.75 s release: down > 35 dB by 1.45 s.
        const double before = buf.rms(0.50, 0.72);
        const double after = buf.rms(1.45, 1.75);
        QVERIFY2(after < before * 0.02, qPrintable(QString("damped tail %1 vs held %2").arg(after).arg(before)));
        QCOMPARE(piano.activeVoices(), 0);
    }

    void audioHygieneZeroNaNInfDCOrClipping() {
        // 10-finger chord cluster at ff, sweeping intimacy and pedal bloom.
        feltpiano::Piano<16> piano;
        piano.init(kRate);
        const float notes[10] = {36, 43, 48, 52, 55, 60, 64, 67, 71, 74};
        for (int i = 0; i < 10; ++i)
            piano.noteOn(i + 1, notes[i], 0.92f, 0.55f);

        const size_t N = size_t(3.5 * kRate);
        StereoBuf buf;
        buf.l.assign(N, 0.0f);
        buf.r.assign(N, 0.0f);
        for (size_t at = 0; at < N; at += kBlock) {
            const float sec = float(at) / kRate;
            piano.setIntimacy(0.2f + 0.7f * std::sin(sec * 2.0f) * std::sin(sec * 2.0f));
            piano.setPedalBloom(0.2f + 0.6f * std::min(1.0f, sec));
            if (at == size_t(1.6 * kRate)) {
                for (int i = 1; i <= 10; ++i)
                    piano.noteOff(i);
            }
            const int k = int(std::min<size_t>(kBlock, N - at));
            piano.render(buf.l.data() + at, buf.r.data() + at, k);
        }
        QVERIFY(buf.finite());
        QVERIFY2(buf.peak() > 0.15 && buf.peak() < 0.98, qPrintable(QString("10-finger peak %1").arg(buf.peak())));
        QVERIFY2(std::fabs(buf.dc(0.0, 2.0)) < 1e-3, qPrintable(QString("DC offset %1").arg(buf.dc(0.0, 2.0))));
        QVERIFY2(buf.rms(2.8, 3.4) < 5e-4, qPrintable(QString("silence tail %1").arg(buf.rms(2.8, 3.4))));
        QCOMPARE(piano.activeVoices(), 0);
    }

    void tenFingerPolyphonyStaysInsideBudget() {
        TENFOLD_TIMED();
        feltpiano::Piano<16> piano;
        piano.init(kRate);
        const float notes[10] = {36, 43, 48, 52, 55, 60, 64, 67, 71, 74};
        float l[kBlock], r[kBlock];
        const int blocks = int(3.0 * kRate) / kBlock;

        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b) {
            if (b % 1500 == 0) {
                for (int i = 0; i < 10; ++i)
                    piano.noteOn(i + 1, notes[i], 0.85f, 0.55f);
            }
            std::fill(l, l + kBlock, 0.0f);
            std::fill(r, r + kBlock, 0.0f);
            piano.render(l, r, kBlock);
        }
        const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        const double pct = 100.0 * elapsed / 3.0;
        std::fprintf(stderr, "feltpiano 10-finger CPU: %.2f%% of real time (%.3f s for 3.0 s)\n", pct, elapsed);
        QVERIFY2(pct < 20.0, qPrintable(QString("10-finger CPU too high: %1%").arg(pct, 0, 'f', 2)));
    }

    void chordsPagePlaysFeltWithPressureAndIntimacy() {
        // Select FELT on the Chords page (Left twice from Pad: CHOIR, then FELT),
        // verify sound choice metadata, pressure dynamics, vertical intimacy,
        // hold mode, and save/reopen by name.
        QString status;
        std::vector<PartControl::SoundChoice> choices;
        const auto soft = testkit::play(
            chordsFeltPrefix() + "down 0.15 1 0.07 0.22 p=0.14\nup 1.2 1\nend 1.8\n",
            [&](Session &s) {
                status = s.pageStatus();
                choices = s.soundChoices();
            });
        QVERIFY2(status.contains(QStringLiteral("FELT")), qPrintable(status));
        QVERIFY(int(choices.size()) > int(chords::Felt));
        QCOMPARE(choices[size_t(chords::Felt)].name, QStringLiteral("felt"));
        QCOMPARE(choices[size_t(chords::Felt)].what, QStringLiteral("intimate felt piano, warm hammers"));
        QVERIFY(soft.finite());
        QVERIFY(soft.peak() < 0.99);

        const auto firm = testkit::play(
            chordsFeltPrefix() + "down 0.15 1 0.07 0.62 p=0.95\nup 1.2 1\nend 1.8\n");
        QVERIFY(firm.finite());
        QVERIFY(firm.peak() < 0.99);
        QVERIFY2(firm.rms(0.18, 0.85) > soft.rms(0.18, 0.85) * 2.0,
                 qPrintable(QString("firm %1 vs soft %2").arg(firm.rms(0.18, 0.85)).arg(soft.rms(0.18, 0.85))));
        const double cSoft = spectralCentroid(soft.left, soft.right, 0.22);
        const double cFirm = spectralCentroid(firm.left, firm.right, 0.22);
        QVERIFY2(cFirm > cSoft * 1.2,
                 qPrintable(QString("chords firm centroid %1 Hz vs soft %2 Hz").arg(cFirm).arg(cSoft)));

        // Save and reopen keeps FELT by name.
        testkit::reopen(chordsFeltPrefix() + "end 0.2\n", 0.2,
                        [](Session &, Session &opened, const QJsonObject &doc) {
                            const QString saved = doc[QStringLiteral("parts")]
                                                      .toArray()[kChordsPart]
                                                      .toObject()[QStringLiteral("settings")]
                                                      .toObject()[QStringLiteral("sound")]
                                                      .toString();
                            QCOMPARE(saved, QStringLiteral("FELT"));
                            QVERIFY(opened.pageStatus().contains(QStringLiteral("FELT")));
                        });

        // Vertical position within the same chord colour row shapes felt intimacy
        // across the full wool-to-open range (>= 2x centroid shift) at equal pressure.
        const auto closeRow = testkit::play(
            chordsFeltPrefix() + "down 0.15 1 0.07 0.33 p=0.65\nup 1.1 1\nend 1.4\n");
        const auto openRow = testkit::play(
            chordsFeltPrefix() + "down 0.15 1 0.07 0.47 p=0.65\nup 1.1 1\nend 1.4\n");
        QVERIFY(closeRow.finite() && openRow.finite());
        const double cCloseY = spectralCentroid(closeRow.left, closeRow.right, 0.22);
        const double cOpenY = spectralCentroid(openRow.left, openRow.right, 0.22);
        QVERIFY2(cOpenY > cCloseY * 1.95,
                 qPrintable(QString("openY %1 Hz vs closeY %2 Hz").arg(cOpenY).arg(cCloseY)));

        // Live Twist and -/= filter keys darken and brighten symmetrically.
        const auto filtDark = testkit::play(
            chordsFeltPrefix() + "key 0.04 -\nkey 0.05 -\nkey 0.06 -\nkey 0.07 -\n"
            "down 0.15 1 0.07 0.40 p=0.70\nup 1.1 1\nend 1.4\n");
        const auto filtBright = testkit::play(
            chordsFeltPrefix() + "key 0.04 =\nkey 0.05 =\nkey 0.06 =\nkey 0.07 =\n"
            "down 0.15 1 0.07 0.40 p=0.70\nup 1.1 1\nend 1.4\n");
        const double cDark = spectralCentroid(filtDark.left, filtDark.right, 0.22);
        const double cBright = spectralCentroid(filtBright.left, filtBright.right, 0.22);
        QVERIFY2(cBright > cDark * 1.45,
                 qPrintable(QString("filter bright %1 Hz vs dark %2 Hz").arg(cBright).arg(cDark)));

        // Held pressure aftertouch audibly blooms the sustained tail (+2.5..+6 dB).
        const auto atLo = testkit::play(
            chordsFeltPrefix() + "down 0.15 1 0.07 0.40 p=0.50\n"
            "glide 0.40 0.70 1 0.07 0.40 p=0.15\nup 2.0 1\nend 2.2\n");
        const auto atHi = testkit::play(
            chordsFeltPrefix() + "down 0.15 1 0.07 0.40 p=0.50\n"
            "glide 0.40 0.70 1 0.07 0.40 p=0.98\nup 2.0 1\nend 2.2\n");
        const double atDeltaDb = 20.0 * std::log10((atHi.rms(0.80, 1.90) + 1e-9) / (atLo.rms(0.80, 1.90) + 1e-9));
        QVERIFY2(atDeltaDb > 2.5 && atDeltaDb < 7.0,
                 qPrintable(QString("aftertouch tail delta %1 dB").arg(atDeltaDb, 0, 'f', 2)));

        // Stereo width: close-miked upright imaging (not near-mono).
        double midE = 0.0, sideE = 0.0;
        for (size_t i = size_t(0.18 * kRate); i < size_t(1.10 * kRate); ++i) {
            const double m = openRow.left[i] + openRow.right[i];
            const double s = openRow.left[i] - openRow.right[i];
            midE += m * m;
            sideE += s * s;
        }
        const double sm = std::sqrt(sideE / std::max(midE, 1e-18));
        QVERIFY2(sm > 0.20, qPrintable(QString("Chords FELT Side/Mid too narrow: %1").arg(sm, 0, 'f', 3)));
    }

    void rapidChordStealingAndRevoiceGlidesAreClickFree() {
        // Heavy rapid chord stealing and row-crossing colour morphs must drain
        // detached m_feltNotes smoothly with low d2/d3 derivative spikes and
        // clean silence after release.
        const auto stress = testkit::play(
            chordsFeltPrefix() +
            "down 0.10 1 0.07 0.40 p=0.80\n"
            "glide 0.25 0.95 1 0.07 0.72 p=0.85\n"
            "up 1.00 1\n"
            "down 1.05 1 0.07 0.40 p=0.85\n"
            "down 1.15 2 0.21 0.56 p=0.85\nup 1.16 1\n"
            "down 1.25 3 0.35 0.70 p=0.85\nup 1.26 2\n"
            "down 1.35 4 0.50 0.40 p=0.85\nup 1.36 3\n"
            "down 1.45 5 0.64 0.56 p=0.85\nup 1.46 4\n"
            "down 1.55 6 0.78 0.70 p=0.85\nup 1.56 5\n"
            "down 1.65 7 0.07 0.24 p=0.85\nup 1.66 6\n"
            "down 1.75 8 0.50 0.40 p=0.85\nup 1.76 7\n"
            "down 1.85 9 0.21 0.70 p=0.85\nup 1.86 8\n"
            "down 1.95 10 0.64 0.40 p=0.85\nup 1.96 9\n"
            "up 2.30 10\nend 3.40\n");
        QVERIFY(stress.finite());
        QVERIFY2(stress.peak() < 0.98, qPrintable(QString("stress peak %1").arg(stress.peak())));
        double maxD2 = 0.0, maxD3 = 0.0;
        auto scan = [&](const std::vector<float> &ch) {
            for (size_t i = 3; i < ch.size(); ++i) {
                const double d2 = double(ch[i]) - 2.0 * ch[i - 1] + ch[i - 2];
                const double d2Prev = double(ch[i - 1]) - 2.0 * ch[i - 2] + ch[i - 3];
                maxD2 = std::max(maxD2, std::fabs(d2));
                maxD3 = std::max(maxD3, std::fabs(d2 - d2Prev));
            }
        };
        scan(stress.left);
        scan(stress.right);
        std::fprintf(stderr, "feltpiano rapid-steal/revoice: max|d2|=%.4f max|d3|=%.4f pk=%.3f\n", maxD2, maxD3,
                     stress.peak());
        QVERIFY2(maxD2 < 0.035, qPrintable(QString("max|d2| %1 >= 0.035").arg(maxD2, 0, 'f', 4)));
        QVERIFY2(maxD3 < 0.020, qPrintable(QString("max|d3| %1 >= 0.020").arg(maxD3, 0, 'f', 4)));
        QVERIFY2(stress.rms(3.0, 3.35) < 5e-4, qPrintable(QString("leaked tail %1").arg(stress.rms(3.0, 3.35))));

        // Direct unit check: stealing a single ringing Note slot for a new pitch
        // (!sameNote) crossfades smoothly with zero hard-cutoff discontinuity, and
        // sameNote re-strikes are click-free too.
        feltpiano::Note n;
        feltpiano::Soundboard sb;
        n.init(kRate, 0x12345u);
        sb.init(kRate);
        const size_t len = size_t(0.6 * kRate);
        std::vector<float> dryL(len, 0.0f), dryR(len, 0.0f), wetL(len, 0.0f), wetR(len, 0.0f);
        n.strike(60.0f, 0.90f, 0.40f);
        for (size_t i = 0; i < len; ++i) {
            if (i == size_t(0.15 * kRate))
                n.strike(60.0f, 0.90f, 0.40f); // sameNote re-strike
            if (i == size_t(0.30 * kRate))
                n.strike(67.0f, 0.90f, 0.40f); // !sameNote voice steal while loud
            n.step(dryL[i], dryR[i]);
            if ((i & 63u) == 63u)
                n.finishBlock();
        }
        for (size_t at = 0; at < len; at += kBlock)
            sb.process(dryL.data() + at, dryR.data() + at, wetL.data() + at, wetR.data() + at,
                       int(std::min<size_t>(kBlock, len - at)), 0.40f, 0.35f);
        double stealD2 = 0.0, stealD3 = 0.0;
        auto scanSteal = [&](const std::vector<float> &ch) {
            for (size_t i = 3; i < ch.size(); ++i) {
                const double d2 = double(ch[i]) - 2.0 * ch[i - 1] + ch[i - 2];
                const double d2p = double(ch[i - 1]) - 2.0 * ch[i - 2] + ch[i - 3];
                stealD2 = std::max(stealD2, std::fabs(d2));
                stealD3 = std::max(stealD3, std::fabs(d2 - d2p));
            }
        };
        scanSteal(wetL);
        scanSteal(wetR);
        QVERIFY2(stealD2 < 0.030, qPrintable(QString("unit steal max|d2| %1").arg(stealD2, 0, 'f', 4)));
        QVERIFY2(stealD3 < 0.018, qPrintable(QString("unit steal max|d3| %1").arg(stealD3, 0, 'f', 4)));
    }

    void levelStagingAndRegisterBalanceMatchPeers() {
        // Chords FELT sits within ±2 dB of PIANO/KEYS at p=0.60, and LOW/MID/HIGH
        // registers stay within ±2 dB of each other.
        const auto felt = testkit::play(chordsFeltPrefix() + "down 0.15 1 0.07 0.40 p=0.60\nup 1.45 1\nend 1.7\n");
        const auto piano = testkit::play(
            "page 0 3\nkey 0.02 Right\nkey 0.04 Right\nkey 0.06 Right\ndown 0.15 1 0.07 0.40 p=0.60\nup 1.45 1\nend 1.7\n");
        const double feltDb = 20.0 * std::log10(felt.rms(0.16, 1.40) + 1e-9);
        const double pianoDb = 20.0 * std::log10(piano.rms(0.16, 1.40) + 1e-9);
        QVERIFY2(std::fabs(feltDb - pianoDb) < 2.2,
                 qPrintable(QString("FELT %1 dBFS vs PIANO %2 dBFS").arg(feltDb, 0, 'f', 2).arg(pianoDb, 0, 'f', 2)));

        const auto regLo = testkit::play(
            chordsFeltPrefix() + "key 0.04 Down\nkey 0.06 Down\ndown 0.15 1 0.07 0.40 p=0.65\nup 1.35 1\nend 1.5\n");
        const auto regHi = testkit::play(
            chordsFeltPrefix() + "key 0.04 Up\nkey 0.06 Up\ndown 0.15 1 0.07 0.40 p=0.65\nup 1.35 1\nend 1.5\n");
        const double loDb = 20.0 * std::log10(regLo.rms(0.16, 1.30) + 1e-9);
        const double hiDb = 20.0 * std::log10(regHi.rms(0.16, 1.30) + 1e-9);
        QVERIFY2(std::fabs(hiDb - loDb) < 2.2,
                 qPrintable(QString("HIGH %1 dBFS vs LOW %2 dBFS").arg(hiDb, 0, 'f', 2).arg(loDb, 0, 'f', 2)));
    }

    void chordsDecayDynamicsAndSpectralWarmingAreMonotonic() {
        // 1. Monotonic 3-second amplitude decay on Chords FELT mf(0.52) and ff(0.96)
        // across LOW, MID, and HIGH registers: +0.02s attack is strictly the loudest
        // window (zero limiter-pumping swell at +0.15s/+0.90s/+1.30s) and decays
        // >= 3 dB by +0.60s and >= 6 dB by +1.30s.
        struct RegCase {
            const char *name;
            const char *keys;
        };
        const RegCase regs[3] = {
            {"LOW", "key 0.04 Down\nkey 0.06 Down\n"},
            {"MID", ""},
            {"HIGH", "key 0.04 Up\nkey 0.06 Up\n"},
        };
        auto dbOf = [](const testkit::Take &t, double from, double dur) {
            return 20.0 * std::log10(t.rms(from, from + dur) + 1e-9);
        };
        for (const auto &reg : regs) {
            for (const double p : {0.52, 0.96}) {
                const double y = p > 0.7 ? 0.47 : 0.40;
                const QString script = QString::fromStdString(chordsFeltPrefix()) +
                                       QStringLiteral("%1down 0.15 1 0.07 %2 p=%3\nup 2.90 1\nend 3.10\n")
                                           .arg(QLatin1String(reg.keys))
                                           .arg(y, 0, 'f', 2)
                                           .arg(p, 0, 'f', 2);
                const auto take = testkit::play(script.toStdString());
                QVERIFY(take.finite());
                QVERIFY2(take.peak() < 0.99, qPrintable(QString("%1 p=%2 pk=%3").arg(reg.name).arg(p).arg(take.peak())));
                const double w02 = dbOf(take, 0.17, 0.06);
                const double w15 = dbOf(take, 0.30, 0.06);
                const double w60 = dbOf(take, 0.75, 0.06);
                const double w90 = dbOf(take, 1.05, 0.06);
                const double w130 = dbOf(take, 1.45, 0.06);
                QVERIFY2(w02 > w15 && w02 > w60 && w02 > w90 && w02 > w130,
                         qPrintable(QString("%1 p=%2 attack swell: +0.02=%3 +0.15=%4 +0.60=%5 +0.90=%6 +1.30=%7")
                                        .arg(reg.name)
                                        .arg(p, 0, 'f', 2)
                                        .arg(w02, 0, 'f', 1)
                                        .arg(w15, 0, 'f', 1)
                                        .arg(w60, 0, 'f', 1)
                                        .arg(w90, 0, 'f', 1)
                                        .arg(w130, 0, 'f', 1)));
                QVERIFY2(w02 - w60 >= 3.0,
                         qPrintable(QString("%1 p=%2 d0.60=%3 dB").arg(reg.name).arg(p, 0, 'f', 2).arg(w60 - w02, 0, 'f', 1)));
                QVERIFY2(w02 - w130 >= 6.0,
                         qPrintable(QString("%1 p=%2 d1.30=%3 dB").arg(reg.name).arg(p, 0, 'f', 2).arg(w130 - w02, 0, 'f', 1)));

                // 2. On MID ff, spectral decay warms monotonically: +350ms and +750ms
                // centroids sit strictly below the +20ms attack centroid.
                if (std::string(reg.name) == "MID" && p > 0.9) {
                    const double c02 = spectralCentroid(take.left, take.right, 0.17);
                    const double c35 = spectralCentroid(take.left, take.right, 0.50);
                    const double c75 = spectralCentroid(take.left, take.right, 0.90);
                    QVERIFY2(c35 < c02 && c75 < c02,
                             qPrintable(QString("MID ff spectral decay inverted: +20ms=%1 +350ms=%2 +750ms=%3 Hz")
                                            .arg(c02, 0, 'f', 0)
                                            .arg(c35, 0, 'f', 0)
                                            .arg(c75, 0, 'f', 0)));
                }
            }
        }

        // 3. Monotonic mf -> ff dynamic contrast (>= 2.5 dB RMS separation) on a 4-chord progression.
        auto prog = [](double p) {
            return chordsFeltPrefix() + QStringLiteral(
                       "down 0.10 1 0.07 0.40 p=%1\nup 0.95 1\n"
                       "down 1.00 2 0.35 0.40 p=%1\nup 1.85 2\n"
                       "down 1.90 3 0.64 0.40 p=%1\nup 2.75 3\n"
                       "down 2.80 4 0.50 0.40 p=%1\nup 3.65 4\nend 3.85\n")
                .arg(p, 0, 'f', 2)
                .toStdString();
        };
        const auto progMf = testkit::play(prog(0.52));
        const auto progFf = testkit::play(prog(0.96));
        const double mfDb = 20.0 * std::log10(progMf.rms(0.12, 3.65) + 1e-9);
        const double ffDb = 20.0 * std::log10(progFf.rms(0.12, 3.65) + 1e-9);
        QVERIFY2(ffDb - mfDb >= 2.5,
                 qPrintable(QString("4-chord mf->ff delta too small: %1 dB (mf=%2 ff=%3)")
                                .arg(ffDb - mfDb, 0, 'f', 2)
                                .arg(mfDb, 0, 'f', 2)
                                .arg(ffDb, 0, 'f', 2)));
    }

    void arpPagePlaysFeltCleanly() {
        const std::string prefix = arpFeltPrefix();
        QString status;
        std::vector<PartControl::SoundChoice> choices;
        const auto take = testkit::play(
            prefix + "down 0.2 1 0.04 0.32 p=0.75\nup 2.2 1\nend 3.8\n",
            [&](Session &s) {
                status = s.pageStatus();
                choices = s.soundChoices();
            });
        QVERIFY2(status.contains(QStringLiteral("felt")), qPrintable(status));
        QVERIFY(choices.size() > size_t(arp::Felt));
        QCOMPARE(choices[size_t(arp::Felt)].name, QStringLiteral("felt"));
        QCOMPARE(choices[size_t(arp::Felt)].what, QStringLiteral("soft felt upright piano"));
        QVERIFY(take.finite());
        QVERIFY2(take.peak() > 0.05 && take.peak() < 0.99, qPrintable(QString::number(take.peak())));
        QVERIFY2(take.rms(0.4, 2.0) > 0.05, qPrintable(QString::number(take.rms(0.4, 2.0))));
        QVERIFY2(take.rms(3.2, 3.7) < 0.005, qPrintable(QString("arp tail %1").arg(take.rms(3.2, 3.7))));

        // Arp -/= tone keys audibly darken and brighten Felt.
        const auto darkArp = testkit::play(
            prefix + "key 0.06 -\nkey 0.07 -\nkey 0.08 -\nkey 0.09 -\n"
            "down 0.15 1 0.04 0.34 p=0.75\nup 1.8 1\nend 2.0\n");
        const auto brightArp = testkit::play(
            prefix + "key 0.06 =\nkey 0.07 =\nkey 0.08 =\nkey 0.09 =\n"
            "down 0.15 1 0.04 0.34 p=0.75\nup 1.8 1\nend 2.0\n");
        const double cArpD = spectralCentroid(darkArp.left, darkArp.right, 0.35);
        const double cArpB = spectralCentroid(brightArp.left, brightArp.right, 0.35);
        QVERIFY2(cArpB > cArpD * 1.20,
                 qPrintable(QString("arp tone bright %1 Hz vs dark %2 Hz").arg(cArpB).arg(cArpD)));

        // Arp TonePad low-Y dark felt keeps loudness within 2.5 dB of mid-Y.
        const auto padDark = testkit::play(
            prefix + "down 0.08 2 0.88 0.36 p=0.5\nup 0.10 2\n"
            "down 0.15 1 0.04 0.34 p=0.75\nup 1.85 1\nend 2.0\n");
        const auto padMid = testkit::play(
            prefix + "down 0.08 2 0.88 0.50 p=0.5\nup 0.10 2\n"
            "down 0.15 1 0.04 0.34 p=0.75\nup 1.85 1\nend 2.0\n");
        const double padDeltaDb =
            20.0 * std::log10((padDark.rms(0.20, 1.80) + 1e-9) / (padMid.rms(0.20, 1.80) + 1e-9));
        QVERIFY2(std::fabs(padDeltaDb) <= 2.5,
                 qPrintable(QString("Arp PadTone low-Y vs mid-Y delta %1 dB").arg(padDeltaDb, 0, 'f', 2)));

        // Save and reopen keeps Arp "felt" by name.
        testkit::reopen(prefix + "end 0.2\n", 0.2,
                        [](Session &, Session &opened, const QJsonObject &doc) {
                            const QString saved = doc[QStringLiteral("parts")]
                                                      .toArray()[4]
                                                      .toObject()[QStringLiteral("settings")]
                                                      .toObject()[QStringLiteral("sound")]
                                                      .toString();
                            QCOMPARE(saved, QStringLiteral("felt"));
                            QVERIFY(opened.pageStatus().contains(QStringLiteral("felt")));
                        });
    }
};

TESTKIT_REGISTER(FeltPianoTests)
#include "feltpiano_tests.moc"
