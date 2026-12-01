// The six-operator FM engine (fm.h) against the acceptance targets of the
// clean-room spec (docs/fm-cleanroom-spec.md §9), its two patches (Chords'
// FM EP, Bass's FM), and the pages that play them: pitch, envelope times,
// levels, spectra and aliasing, the 32 algorithms, feedback, voices,
// robustness, CPU, velocity, re-strikes, and the saved slots.

#include <QJsonArray>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <functional>
#include <vector>

#include "bass.h"
#include "chords.h"
#include "fm.h"
#include "offline.h"
#include "testkit.h"

using namespace tf;

namespace {

constexpr float kRate = 48000.0f;
constexpr double kTwoPiD = 6.283185307179586;

template <typename... A>
QString qfmt(const char *f, A... a) {
    char buf[512];
    std::snprintf(buf, sizeof buf, f, a...);
    return QString::fromUtf8(buf);
}

// --- signal helpers -----------------------------------------------------------

// In-place radix-2 FFT.
void fft(std::vector<std::complex<double>> &a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = -kTwoPiD / double(len);
        const std::complex<double> wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> w(1);
            for (size_t k = 0; k < len / 2; ++k) {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

double besselI0(double x) {
    double s = 1, t = 1;
    for (int k = 1; k < 60; ++k) {
        t *= (x / (2 * k)) * (x / (2 * k));
        s += t;
    }
    return s;
}

// Magnitude spectrum (Kaiser window), scaled so a full-scale sine's peak is
// 1.0 (0 dBFS) and in dB.
std::vector<double> spectrumDb(const std::vector<float> &x, size_t from, size_t n, double beta = 20.0) {
    std::vector<std::complex<double>> a(n);
    double wsum = 0;
    const double i0 = besselI0(beta);
    for (size_t i = 0; i < n; ++i) {
        const double r = 2.0 * double(i) / double(n - 1) - 1.0;
        const double w = besselI0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / i0;
        wsum += w;
        a[i] = (from + i < x.size() ? double(x[from + i]) : 0.0) * w;
    }
    fft(a);
    std::vector<double> db(n / 2);
    for (size_t k = 0; k < n / 2; ++k)
        db[k] = 20.0 * std::log10(std::abs(a[k]) * 2.0 / wsum + 1e-300);
    return db;
}

// The strongest bin within ±w bins of frequency hz.
double peakDb(const std::vector<double> &db, double hz, double binHz, int w = 6) {
    const int c = int(std::lround(hz / binHz));
    double best = -400;
    for (int k = std::max(0, c - w); k <= std::min(int(db.size()) - 1, c + w); ++k)
        best = std::max(best, db[size_t(k)]);
    return best;
}

// Frequency from positive-going zero crossings (linear interpolation).
double zeroCrossHz(const std::vector<float> &x, size_t from, float rate) {
    double first = -1, last = -1;
    int count = 0;
    for (size_t i = from + 1; i < x.size(); ++i)
        if (x[i - 1] < 0 && x[i] >= 0) {
            const double t = double(i - 1) + double(-x[i - 1]) / double(x[i] - x[i - 1]);
            if (first < 0)
                first = t;
            last = t;
            ++count;
        }
    return count > 1 ? double(count - 1) * rate / (last - first) : 0.0;
}

double cents(double hz, double ref) { return 1200.0 * std::log2(hz / ref); }

// A patch with only op 0 sounding: algorithm 1, a lone carrier (§9.1.1).
fm::Patch lone() { return fm::initVoice(); }

// Plays one note on a one-voice pool and returns n host samples.
std::vector<float> play1(const fm::Patch &p, float midi, float vel, double seconds, double hold = 1e9,
                         float rate = kRate, bool vintage = false) {
    fm::Pool<1> pool;
    pool.init(rate, 7u, vintage);
    pool.noteOn(p, midi, vel);
    std::vector<float> out(size_t(seconds * rate));
    for (size_t i = 0; i < out.size(); ++i) {
        if (double(i) / rate >= hold && pool.voice(0).keyDown())
            pool.allOff();
        out[i] = pool.step();
    }
    return out;
}

double rmsDb(const std::vector<float> &x, size_t a, size_t b) {
    double s = 0;
    b = std::min(b, x.size());
    for (size_t i = a; i < b; ++i)
        s += double(x[i]) * x[i];
    return 10.0 * std::log10(s / double(std::max<size_t>(1, b - a)) + 1e-300);
}
double peakAbs(const std::vector<float> &x, size_t a, size_t b) {
    double p = 0;
    for (size_t i = a; i < std::min(b, x.size()); ++i)
        p = std::max(p, double(std::fabs(x[i])));
    return p;
}

// The share of energy above hz in [a, b), in dB.
double highShareDb(const std::vector<float> &x, size_t a, size_t n, double hz) {
    const auto db = spectrumDb(x, a, n, 8.0);
    const double bin = kRate / double(n);
    double hi = 0, all = 0;
    for (size_t k = 1; k < db.size(); ++k) {
        const double p = std::pow(10.0, db[k] / 10.0);
        all += p;
        if (double(k) * bin >= hz)
            hi += p;
    }
    return 10.0 * std::log10(hi / all + 1e-300);
}

// A voice ticked by hand, for envelope and pitch laws.
struct Ticker {
    fm::Voice v;
    explicit Ticker(float coreRate = 96000.0f) { v.init(coreRate, 16, 3u); }
    double dt() const { return 16.0 / double(v.sampleRate()); }
    // Ticks until pred holds (or the limit); returns the seconds it took.
    double until(const std::function<bool()> &pred, double limit) {
        double t = 0;
        while (!pred() && t < limit) {
            v.tick();
            t += dt();
        }
        return t;
    }
};

// Op 0 alone with one envelope; L4 is where it starts and ends.
fm::Patch egPatch(std::array<int, 4> r, std::array<int, 4> l, int rs = 0) {
    fm::Patch p = lone();
    for (int s = 0; s < 4; ++s) {
        p.op[0].rate[s] = uint8_t(r[size_t(s)]);
        p.op[0].level[s] = uint8_t(l[size_t(s)]);
    }
    p.op[0].rateScale = uint8_t(rs);
    return p;
}

// The pages.
std::string toFmBass() { return "page 0 2\nkey 0.05 Q\nkey 0.10 Left\n"; }
std::string toFmEp() {
    std::string s = "page 0 3\n";
    for (int k = 0; k < 6; ++k) // ← from PAD wraps round: VIBES, CLAV, WURLI, DRIVE, ACOUSTIC, FM EP
        s += "key " + std::to_string(0.01 + 0.005 * k) + " Left\n";
    return s;
}

} // namespace

class FmTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("dev", "initVoiceIsInTune allAlgorithmsSoundAndStayStable thePatchesStayFiniteAndSleep "
                       "theSlotsAreKeptAndReopen")
private slots:
    // --- §9.1 pitch -------------------------------------------------------------

    void initVoiceIsInTune() {
        const fm::Patch p = lone();
        for (auto [midi, hz] : {std::pair{69.0f, 440.0}, std::pair{60.0f, 261.6256}}) {
            const auto x = play1(p, midi, 1.0f, 3.0);
            const double got = zeroCrossHz(x, 4800, kRate);
            QVERIFY2(std::fabs(cents(got, hz)) < 0.1, qPrintable(qfmt("MIDI %.0f: %.4f Hz", midi, got)));
        }
        // At 44.1 kHz too.
        const auto x = play1(p, 69, 1.0f, 3.0, 1e9, 44100.0f);
        QVERIFY(std::fabs(cents(zeroCrossHz(x, 4410, 44100.0f), 440.0)) < 0.1);
    }

    void ratiosFixedFrequenciesAndDetune() {
        // Ratio mode: coarse 0 is 0.5, 1..31 integers, fine 99 is 1.99× coarse.
        QCOMPARE(fm::ratioOf(0, 0), 0.5f);
        for (int c = 1; c <= 31; ++c)
            QVERIFY(std::fabs(fm::ratioOf(c, 0) - float(c)) < 1e-5f);
        QVERIFY(std::fabs(fm::ratioOf(1, 99) - 1.99f) < 1e-5f);
        QVERIFY(std::fabs(fm::ratioOf(5, 99) - 9.95f) < 1e-4f);
        // ...and as played: the increments of a voice, ≤ 0.1 cent.
        for (auto [c, f] : {std::pair{0, 0}, std::pair{1, 0}, std::pair{7, 0}, std::pair{31, 0}, std::pair{2, 99}}) {
            fm::Patch p = lone();
            p.op[0].coarse = uint8_t(c), p.op[0].fine = uint8_t(f);
            Ticker t;
            t.v.noteOn(p, 45, 1, 0, false);
            t.v.tick();
            const double hz = double(t.v.increment(0)) * t.v.sampleRate() / 4294967296.0;
            const double want = 110.0 * double(fm::ratioOf(c, f));
            QVERIFY2(std::fabs(cents(hz, want)) < 0.1, qPrintable(qfmt("coarse %d fine %d: %.4f Hz", c, f, hz)));
        }
        // Fixed mode: 1, 10, 100, 1000 Hz; fine 99 on 1000 is 9,772 Hz ± 0.1 %.
        const float bases[4] = {1, 10, 100, 1000};
        for (int c = 0; c < 4; ++c)
            QVERIFY(std::fabs(fm::fixedHzOf(c, 0) / bases[c] - 1.0f) < 1e-5f);
        QVERIFY(std::fabs(fm::fixedHzOf(3, 99) / 9772.0f - 1.0f) < 1e-3f);
        {
            fm::Patch p = lone();
            p.op[0].fixed = true, p.op[0].coarse = 3, p.op[0].fine = 99;
            const auto x = play1(p, 30, 1.0f, 1.0);
            QVERIFY(std::fabs(zeroCrossHz(x, 4800, kRate) / 9772.0 - 1.0) < 1e-3);
        }
        // Detune ±7 at MIDI 60: ±1.75 cents ± 0.2.
        for (int d : {-7, 7}) {
            fm::Patch p = lone();
            p.op[0].detune = int8_t(d);
            const auto x = play1(p, 60, 1.0f, 6.0);
            const double c = cents(zeroCrossHz(x, 4800, kRate), 261.6256);
            QVERIFY2(std::fabs(c - 0.25 * d) < 0.2, qPrintable(qfmt("detune %d: %.3f cents", d, c)));
        }
    }

    void pitchEgVibratoAndLfo() {
        // Pitch EG: level 0 is −4 octaves, 99 +4, 50 none.
        QVERIFY(std::fabs(fm::pitchLevelOct(0) + 4.0f) < 1e-5f);
        QVERIFY(std::fabs(fm::pitchLevelOct(99) - 4.0f) < 1e-5f);
        QCOMPARE(fm::pitchLevelOct(50), 0.0f);
        for (auto [L, oct] : {std::pair{0, -4.0}, std::pair{99, 4.0}, std::pair{50, 0.0}}) {
            fm::Patch p = lone();
            for (auto &l : p.pitchLevel)
                l = uint8_t(L);
            Ticker t;
            t.v.noteOn(p, 57, 1, 0, false);
            t.v.tick();
            const double hz = double(t.v.increment(0)) * t.v.sampleRate() / 4294967296.0;
            QVERIFY2(std::fabs(cents(hz, 220.0 * std::exp2(oct))) < 0.1, qPrintable(qfmt("PEG %d: %.3f Hz", L, hz)));
        }
        // Vibrato: PMS 7, PMD 99 swings ±1200 cents ± 2 %.
        {
            fm::Patch p = lone();
            p.pms = 7, p.lfoPmd = 99, p.lfoSpeed = 60, p.lfoWave = 4;
            Ticker t;
            t.v.noteOn(p, 69, 1, 0, false);
            double lo = 1e9, hi = 0;
            for (int i = 0; i < 6000 * 2; ++i) {
                t.v.tick();
                const double hz = double(t.v.increment(0)) * t.v.sampleRate() / 4294967296.0;
                lo = std::min(lo, hz), hi = std::max(hi, hz);
            }
            QVERIFY2(std::fabs(cents(hi, 440) - 1200) < 24 && std::fabs(cents(lo, 440) + 1200) < 24,
                     qPrintable(qfmt("vibrato %.1f / %.1f cents", cents(lo, 440), cents(hi, 440))));
        }
        // LFO speed: 0 → 0.06 Hz, 99 → 50 Hz (± 5 %), measured as the
        // vibrato's period; delay 99: 3 s ± 20 % before it starts.
        QVERIFY(std::fabs(fm::lfoHz(0) / 0.06f - 1) < 0.05f && std::fabs(fm::lfoHz(99) / 50.0f - 1) < 0.05f);
        for (auto [speed, hz, secs] : {std::tuple{0, 0.06, 40.0}, std::tuple{99, 50.0, 1.0}}) {
            fm::Patch p = lone();
            p.pms = 3, p.lfoPmd = 99, p.lfoSpeed = uint8_t(speed), p.lfoWave = 3; // square: clean edges
            Ticker t;
            t.v.noteOn(p, 69, 1, 0, false);
            uint32_t was = 0;
            std::vector<double> edges;
            for (double time = 0; time < secs; time += t.dt()) {
                t.v.tick();
                const uint32_t inc = t.v.increment(0);
                if (was && inc > was + 1000)
                    edges.push_back(time);
                was = inc;
            }
            QVERIFY2(edges.size() >= 2, qPrintable(qfmt("speed %d: %d edges", speed, int(edges.size()))));
            const double got = double(edges.size() - 1) / (edges.back() - edges.front());
            QVERIFY2(std::fabs(got / hz - 1) < 0.05, qPrintable(qfmt("speed %d: %.4f Hz", speed, got)));
        }
        {
            fm::Patch p = lone();
            p.pms = 5, p.lfoPmd = 99, p.lfoSpeed = 70, p.lfoDelay = 99, p.lfoWave = 4;
            Ticker t;
            t.v.noteOn(p, 69, 1, 0, false);
            t.v.tick();
            const uint32_t still = t.v.increment(0);
            const double starts = t.until([&] { return std::abs(int64_t(t.v.increment(0)) - int64_t(still)) > 2000; }, 10);
            QVERIFY2(starts > 2.4 && starts < 3.6, qPrintable(qfmt("delay 99: %.2f s", starts)));
        }
    }

    // --- §9.2 envelope times -------------------------------------------------------

    void envelopeTimesFollowTheManual() {
        // R4 = 0 from 99 to silence: 180 s ± 25 %.
        {
            const fm::Patch p = egPatch({99, 99, 99, 0}, {99, 99, 99, 0});
            Ticker t;
            t.v.noteOn(p, 60, 1, 0, false);
            t.until([&] { return t.v.envelopeStage(0) == 3; }, 1);
            t.v.noteOff();
            const double s = t.until([&] { return t.v.envelopeDb(0) >= fm::kFloorDb; }, 400);
            QVERIFY2(s > 135 && s < 225, qPrintable(qfmt("R4 0 release: %.1f s", s)));
        }
        // R1 = 0 from L4 = 0 to L1 = 99: 40 s ± 25 %.
        {
            const fm::Patch p = egPatch({0, 99, 99, 99}, {99, 99, 99, 0});
            Ticker t;
            t.v.noteOn(p, 60, 1, 0, false);
            const double s = t.until([&] { return t.v.envelopeStage(0) >= 1; }, 100);
            QVERIFY2(s > 30 && s < 50, qPrintable(qfmt("R1 0 attack: %.1f s", s)));
        }
        // Rising beats falling at every rate over every distance; time falls
        // strictly as the rate rises.
        for (int R = 0; R <= 99; ++R) {
            for (float hiDb : {0.0f, 1.0f, 6.0f, 20.0f, 50.0f, 90.0f})
                for (float dist : {0.5f, 1.0f, 6.0f, 30.0f, 96.0f}) {
                    const float loDb = hiDb + dist;
                    if (loDb > 96.0f)
                        continue;
                    const float rise = fm::riseTau(float(R)) * std::log((loDb + fm::kAttackOffsetDb) / (hiDb + fm::kAttackOffsetDb));
                    const float fall = dist / fm::fallSpeed(float(R));
                    QVERIFY2(rise < fall, qPrintable(qfmt("R %d %.1f→%.1f dB: rise %.4g s, fall %.4g s", R, loDb, hiDb, rise, fall)));
                }
            if (R > 0)
                QVERIFY(fm::fallSpeed(float(R)) > fm::fallSpeed(float(R - 1)) && fm::riseTau(float(R)) < fm::riseTau(float(R - 1)));
        }
        // R = 99: a full fall ≤ 5 ms, a full rise ≤ 1 ms (as played).
        {
            const fm::Patch p = egPatch({99, 99, 99, 99}, {99, 99, 99, 0});
            Ticker t;
            t.v.noteOn(p, 60, 1, 0, false);
            const double up = t.until([&] { return t.v.envelopeStage(0) >= 1; }, 1);
            t.until([&] { return t.v.envelopeStage(0) == 3; }, 1);
            t.v.noteOff();
            const double down = t.until([&] { return t.v.envelopeDb(0) >= fm::kFloorDb; }, 1);
            QVERIFY2(up <= 0.001 && down <= 0.005, qPrintable(qfmt("R 99: rise %.2f ms, fall %.2f ms", up * 1e3, down * 1e3)));
        }
        // A decay is a straight line in dB (± 0.5 dB).
        {
            const fm::Patch p = egPatch({99, 45, 99, 99}, {99, 0, 0, 0});
            Ticker t;
            t.v.noteOn(p, 60, 1, 0, false);
            t.until([&] { return t.v.envelopeStage(0) >= 1; }, 1);
            std::vector<std::pair<double, double>> pts;
            double time = 0;
            while (t.v.envelopeStage(0) == 1) {
                pts.push_back({time, t.v.envelopeDb(0)});
                t.v.tick();
                time += t.dt();
            }
            const auto [t0, a0] = pts.front();
            const auto [t1, a1] = pts.back();
            double worst = 0;
            for (auto [tt, a] : pts)
                worst = std::max(worst, std::fabs(a - (a0 + (a1 - a0) * (tt - t0) / (t1 - t0))));
            QVERIFY2(worst < 0.5 && pts.size() > 100, qPrintable(qfmt("off the line by %.3f dB", worst)));
        }
        // Key-off and a re-strike go on from the current level: no step
        // larger than the segment's own speed allows (and under 0.5 dB).
        for (bool restrike : {false, true}) {
            const fm::Patch p = egPatch({50, 40, 40, 50}, {99, 60, 40, 0});
            Ticker t;
            t.v.noteOn(p, 60, 1, 0, false);
            t.until([&] { return false; }, 0.3);
            const float before = t.v.envelopeDb(0);
            if (restrike)
                t.v.noteOn(p, 60, 1, 0, true);
            else
                t.v.noteOff();
            t.v.tick();
            const float after = t.v.envelopeDb(0);
            QVERIFY2(std::fabs(after - before) < 0.5f, qPrintable(qfmt("%s: %.2f → %.2f dB", restrike ? "re-strike" : "key-off", before, after)));
        }
        // Rate scaling 7: MIDI 36 takes 4–6× as long as MIDI 96; 0: the same.
        for (int rs : {0, 7}) {
            double secs[2];
            for (int k = 0; k < 2; ++k) {
                const fm::Patch p = egPatch({99, 40, 99, 99}, {99, 0, 0, 0}, rs);
                Ticker t;
                t.v.noteOn(p, k == 0 ? 36.0f : 96.0f, 1, 0, false);
                secs[k] = t.until([&] { return t.v.envelopeStage(0) >= 2; }, 100);
            }
            const double ratio = secs[0] / secs[1];
            if (rs == 0)
                QVERIFY2(std::fabs(ratio - 1) < 0.01, qPrintable(qfmt("RS 0: %.3f", ratio)));
            else
                QVERIFY2(ratio > 4 && ratio < 6, qPrintable(qfmt("RS 7: %.3f", ratio)));
        }
    }

    // --- §9.3 levels --------------------------------------------------------------

    void levelsScalingAndVelocity() {
        auto amp = [](const fm::Patch &p, float midi = 57, float vel = 1) {
            const auto x = play1(p, midi, vel, 0.4);
            return 20.0 * std::log10(peakAbs(x, 9600, x.size()) + 1e-30);
        };
        // Level 0 is silence; OL 50 is ≥ 30 dB under OL 99. (The INIT
        // voice's algorithm 1 has two carriers: one alone is −6 dB.)
        fm::Patch p = lone();
        const double full = amp(p);
        QVERIFY2(std::fabs(full + 6.0206) < 0.1, qPrintable(qfmt("OL 99: %.2f dBFS", full)));
        p.op[0].outLevel = 0;
        QVERIFY(amp(p) < -96);
        p = lone();
        p.op[0].level[0] = p.op[0].level[1] = p.op[0].level[2] = 0;
        QVERIFY(amp(p) < -96);
        p = lone();
        p.op[0].outLevel = 50;
        QVERIFY2(amp(p) < full - 30, qPrintable(qfmt("OL 50: %.2f dB", amp(p))));
        // −LIN at depth 99: 22 dB an octave (± 1), one octave right of the break point.
        p = lone();
        p.op[0].breakPoint = 39, p.op[0].rightCurve = 0, p.op[0].rightDepth = 99;
        const double drop = amp(p, 60) - amp(p, 72);
        QVERIFY2(std::fabs(drop - 22) < 1, qPrintable(qfmt("−LIN 99: %.2f dB/oct", drop)));
        // + curves never pass the level-99 ceiling.
        for (int curve : {2, 3}) {
            p = lone();
            p.op[0].outLevel = 90;
            p.op[0].leftCurve = p.op[0].rightCurve = uint8_t(curve);
            p.op[0].leftDepth = p.op[0].rightDepth = 99;
            for (float midi : {24.0f, 40.0f, 84.0f, 108.0f})
                QVERIFY2(amp(p, midi) < full + 0.05, qPrintable(qfmt("curve %d at %.0f: %.2f dB", curve, midi, amp(p, midi) - full)));
        }
        // Velocity: sensitivity 7 reaches +4 dB at most, 0–6 never pass the
        // output level, velocity 1 at 7 is ≤ −40 dB.
        p = lone();
        p.op[0].outLevel = 90;
        const double ol = amp(p);
        for (int s = 0; s <= 7; ++s) {
            p.op[0].velSens = uint8_t(s);
            const double top = amp(p, 57, 1.0f) - ol;
            QVERIFY2(s == 7 ? top <= 4.05 && top > 3.5 : top <= 0.05, qPrintable(qfmt("sens %d: %+.2f dB", s, top)));
        }
        p.op[0].velSens = 7;
        QVERIFY2(amp(p, 57, 1.0f / 127.0f) - ol <= -40, qPrintable(qfmt("velocity 1: %.1f dB", amp(p, 57, 1.0f / 127.0f) - ol)));
        // AMS 3, AMD 99: 42 dB ± 3 peak to peak.
        {
            fm::Patch a = lone();
            a.op[0].ampModSens = 3, a.lfoAmd = 99, a.lfoSpeed = 40, a.lfoWave = 0;
            const auto x = play1(a, 69, 1, 4.0);
            double lo = 1e9, hi = -1e9;
            for (size_t i = 9600; i + 480 < x.size(); i += 480) {
                const double d = 20.0 * std::log10(peakAbs(x, i, i + 480) + 1e-30);
                lo = std::min(lo, d), hi = std::max(hi, d);
            }
            QVERIFY2(std::fabs(hi - lo - 42) < 3, qPrintable(qfmt("AM: %.2f dB p-p", hi - lo)));
        }
        // Carrier compensation: N synced carriers at 99 in an N-carrier
        // algorithm sum to one uncompensated carrier (± 0.1 dB).
        for (auto [alg, n] : {std::pair{16, 1}, std::pair{1, 2}, std::pair{5, 3}, std::pair{21, 4}, std::pair{24, 5}, std::pair{32, 6}}) {
            fm::Patch c = lone();
            c.algorithm = uint8_t(alg);
            const auto &al = fm::kAlgorithms[size_t(alg - 1)];
            for (int i = 0; i < 6; ++i)
                c.op[i].outLevel = (al.carriers & (1u << i)) ? 99 : 0;
            const double got = amp(c);
            QVERIFY2(std::fabs(got) < 0.1, qPrintable(qfmt("alg %d (%d carriers): %.3f dB", alg, n, got)));
        }
    }

    // --- §9.4 spectra and aliasing ---------------------------------------------------

    void spectraAreCleanAndAliasingLow() {
        const size_t n = 65536;
        const double bin = kRate / double(n);
        // A lone carrier, any note to 12 kHz: nothing else above −100 dBFS.
        for (float midi : {33.0f, 69.0f, 100.0f, 126.0f}) {
            const auto x = play1(lone(), midi, 1, 2.0);
            const auto db = spectrumDb(x, 9600, n);
            const double f0 = 440.0 * std::exp2((midi - 69.0) / 12.0);
            double worst = -400;
            for (size_t k = size_t(20.0 / bin); k < db.size(); ++k)
                if (std::fabs(double(k) * bin - f0) > 12 * bin)
                    worst = std::max(worst, db[k]);
            QVERIFY2(worst < -100, qPrintable(qfmt("MIDI %.0f: a spur at %.1f dBFS", midi, worst)));
        }
        // Index 2.405 (J0's zero): the carrier ≥ 30 dB under its unmodulated
        // level. [Measured at 1:3, carrier:modulator: at 1:1 the −2nd
        // sideband folds onto the carrier (J0 − J2), so there is no null.]
        {
            fm::Patch p = lone();
            p.op[1].outLevel = 99, p.op[1].velSens = 7, p.op[1].coarse = 3;
            p.op[0].velSens = 0;
            const float vel = std::pow(10.0f, (-20.0f * std::log10(2.405f / (4.0f * fm::kPi)) * -1.0f - 4.0f) / 40.0f);
            const auto x = play1(p, 69, vel, 2.0);
            const auto db = spectrumDb(x, 9600, n);
            QVERIFY2(peakDb(db, 440, bin) < -30, qPrintable(qfmt("carrier at index 2.405: %.1f dB", peakDb(db, 440, bin))));
        }
        // 1:1 at index 1: the first sideband −3.1 dB ± 0.3 against the
        // carrier (which carries the folded −2nd: J0 − J2 vs J1 + J3).
        {
            fm::Patch p = lone();
            p.op[1].outLevel = 99, p.op[1].velSens = 7;
            const float vel = std::pow(10.0f, (20.0f * std::log10(1.0f / (4.0f * fm::kPi)) - 4.0f) / 40.0f);
            const auto x = play1(p, 69, vel, 2.0);
            const auto db = spectrumDb(x, 9600, n);
            const double rel = peakDb(db, 880, bin) - peakDb(db, 440, bin);
            QVERIFY2(std::fabs(rel + 3.1) < 0.3, qPrintable(qfmt("first sideband %.2f dB", rel)));
        }
        // 1:1 at full modulation (index 4π), MIDI 60–96: what isn't on a
        // harmonic, 20 Hz–16 kHz, is under −60 dB of the whole.
        for (bool vintage : {false, true})
            for (float midi : {60.0f, 72.0f, 84.0f, 96.0f}) {
                fm::Patch p = lone();
                p.op[1].outLevel = 99;
                p.vintage = vintage;
                const auto x = play1(p, midi, 1, 2.0, 1e9, kRate, vintage);
                const auto db = spectrumDb(x, 9600, n, 14.0);
                const double f0 = 440.0 * std::exp2((midi - 69.0) / 12.0);
                double all = 0, off = 0;
                for (size_t k = 1; k < db.size(); ++k) {
                    const double f = double(k) * bin, pw = std::pow(10.0, db[k] / 10.0);
                    all += pw;
                    const double h = f / f0;
                    if (f >= 20 && f <= 16000 && std::fabs(h - std::round(h)) * f0 > 10 * bin)
                        off += pw;
                }
                const double rel = 10.0 * std::log10(off / all + 1e-300);
                if (vintage)
                    qInfo("vintage (49,096 Hz, no band-limit) MIDI %.0f: aliasing %.1f dB", double(midi), rel);
                else
                    QVERIFY2(rel < -60, qPrintable(qfmt("MIDI %.0f: aliasing %.1f dB", midi, rel)));
            }
    }

    // --- §9.5 the algorithms --------------------------------------------------------

    void allAlgorithmsSoundAndStayStable() {
        for (int alg = 1; alg <= 32; ++alg) {
            fm::Patch p = lone();
            p.algorithm = uint8_t(alg);
            p.feedback = 7;
            for (int i = 0; i < 6; ++i) {
                p.op[i].outLevel = 99;
                p.op[i].coarse = uint8_t(1 + i % 3);
            }
            for (float midi : {36.0f, 84.0f, 108.0f}) {
                const auto x = play1(p, midi, 1, 0.6);
                bool finite = true;
                for (float v : x)
                    finite = finite && std::isfinite(v);
                QVERIFY2(finite, qPrintable(qfmt("alg %d", alg)));
                const double pk = peakAbs(x, 0, x.size()), r = rmsDb(x, 4800, x.size());
                QVERIFY2(pk < 1.5 && r > -30, qPrintable(qfmt("alg %d MIDI %.0f: peak %.2f, rms %.1f dB", alg, midi, pk, r)));
            }
        }
    }

    void modulationReachesOnlyItsCarriers() {
        // Each carrier at its own fixed pitch; one modulator (a fixed 100 Hz)
        // at a time: sidebands ±100 Hz appear on the carriers it feeds, and
        // only there.
        const size_t n = 32768;
        const double bin = kRate / double(n);
        const int fines[6] = {0, 30, 48, 60, 70, 78}; // 1000, 1995, 3020, 3981, 5012, 6026 Hz
        for (int alg = 1; alg <= 32; ++alg) {
            const auto &al = fm::kAlgorithms[size_t(alg - 1)];
            for (int m = 0; m < 6; ++m) {
                bool isMod = false;
                for (int c = 0; c < 6; ++c)
                    isMod = isMod || (al.mods[c] & (1u << m));
                if (!isMod)
                    continue;
                fm::Patch p = lone();
                p.algorithm = uint8_t(alg);
                for (int i = 0; i < 6; ++i) {
                    p.op[i].fixed = true;
                    p.op[i].coarse = 3;
                    p.op[i].fine = uint8_t(fines[i]);
                    p.op[i].outLevel = (al.carriers & (1u << i)) ? 99 : 0;
                }
                p.op[m].coarse = 2, p.op[m].fine = 0, p.op[m].outLevel = 75; // index ≈ 1.3
                const auto x = play1(p, 60, 1, 1.0);
                const auto db = spectrumDb(x, 4800, n, 12.0);
                for (int c = 0; c < 6; ++c) {
                    if (!(al.carriers & (1u << c)))
                        continue;
                    const double fc = fm::fixedHzOf(3, fines[c]);
                    const double side = peakDb(db, fc + 100, bin, 2) - peakDb(db, fc, bin, 2);
                    const bool fed = al.mods[c] & (1u << m);
                    QVERIFY2(fed ? side > -20 : side < -80,
                             qPrintable(qfmt("alg %d OP%d→OP%d: sideband %.1f dB", alg, m + 1, c + 1, side)));
                }
            }
        }
    }

    void modulationIsSameSampleAndFeedbackOnlyWhereListed() {
        // OP2 → OP1 in algorithm 1: OP1's next sample uses OP2's output of the
        // same sample (§2.3).
        {
            fm::Patch p = lone();
            p.op[1].outLevel = 90, p.op[1].coarse = 3;
            Ticker t;
            t.v.noteOn(p, 69, 1, 0, false);
            float warm[16];
            for (int k = 0; k < 600; ++k) { // 0.1 s: every envelope at its level
                t.v.tick();
                t.v.run(warm, 16);
            }
            t.v.tick(); // a tick with nothing left to ramp
            QVERIFY(std::fabs(t.v.gainStep(0)) < 1e-6f && std::fabs(t.v.gainStep(1)) < 1e-6f);
            float y[3] = {};
            const uint32_t ph1 = t.v.phase(0), ph2 = t.v.phase(1), i1 = t.v.increment(0), i2 = t.v.increment(1);
            const double g1 = t.v.gain(0), g2 = t.v.gain(1);
            t.v.run(y, 2);
            auto at = [](uint32_t ph) { return std::sin(kTwoPiD * double(ph) / 4294967296.0); };
            const double m2now = g2 * at(ph2 + i2), m2was = g2 * at(ph2);
            const double same = g1 * std::sin(kTwoPiD * (double(uint32_t(ph1 + i1)) / 4294967296.0 + 2.0 * m2now));
            const double late = g1 * std::sin(kTwoPiD * (double(uint32_t(ph1 + i1)) / 4294967296.0 + 2.0 * m2was));
            QVERIFY2(std::fabs(y[1] - same) < 1e-3 && std::fabs(y[1] - late) > 1e-2,
                     qPrintable(qfmt("got %.5f, same-sample %.5f, delayed %.5f", y[1], same, late)));
        }
        // Feedback: a lone carrier changes with the feedback level only if it
        // is the algorithm's self-feedback operator.
        for (int alg = 1; alg <= 32; ++alg) {
            const auto &al = fm::kAlgorithms[size_t(alg - 1)];
            for (int c = 0; c < 6; ++c) {
                if (!(al.carriers & (1u << c)))
                    continue;
                std::vector<float> outs[2];
                for (int fb = 0; fb < 2; ++fb) {
                    fm::Patch p = lone();
                    p.algorithm = uint8_t(alg);
                    p.feedback = uint8_t(fb ? 7 : 0);
                    for (int i = 0; i < 6; ++i)
                        p.op[i].outLevel = i == c ? 99 : 0;
                    outs[fb] = play1(p, 60, 1, 0.2);
                }
                double diff = 0;
                for (size_t i = 0; i < outs[0].size(); ++i)
                    diff = std::max(diff, double(std::fabs(outs[0][i] - outs[1][i])));
                // (A carrier's 1/N compensation is in its level, so the
                // feedback of one of six carriers is a sixth as deep.)
                const bool fbOp = al.fbFrom == c && al.fbTo == c;
                QVERIFY2(fbOp ? diff > 0.01 : diff < 1e-6, qPrintable(qfmt("alg %d OP%d: %.3g", alg, c + 1, diff)));
            }
        }
    }

    // --- §9.6 feedback ---------------------------------------------------------------

    void feedbackIsPureAtZeroAndStableAtSeven() {
        // Each step doubles β; 7 is π/2.
        QVERIFY(std::fabs(fm::feedbackBeta(7) - fm::kPi / 2) < 1e-6f);
        for (int f = 2; f <= 7; ++f)
            QVERIFY(std::fabs(fm::feedbackBeta(f) / fm::feedbackBeta(f - 1) - 2.0f) < 1e-5f);
        QCOMPARE(fm::feedbackBeta(0), 0.0f);
        const size_t n = 65536;
        const double bin = kRate / double(n);
        // FBL 0: a pure sine (THD < −90 dB).
        {
            fm::Patch p = lone();
            p.algorithm = 32;
            p.feedback = 0;
            for (int i = 0; i < 5; ++i)
                p.op[i].outLevel = 0;
            p.op[5].outLevel = 99;
            const auto x = play1(p, 57, 1, 2.0);
            const auto db = spectrumDb(x, 9600, n);
            double h = 0;
            for (int k = 2; k <= 20; ++k)
                h += std::pow(10.0, peakDb(db, 220.0 * k, bin) / 10.0);
            const double thd = 10.0 * std::log10(h) - peakDb(db, 220, bin);
            QVERIFY2(thd < -90, qPrintable(qfmt("THD %.1f dB", thd)));
        }
        // FBL 7, a lone carrier at any note: nothing at the core's Nyquist
        // (no period-2 hunting) over −60 dB, and harmonics falling on average.
        for (float midi : {36.0f, 60.0f, 84.0f, 108.0f}) {
            fm::Patch p = lone();
            p.algorithm = 32;
            p.feedback = 7;
            for (int i = 0; i < 5; ++i)
                p.op[i].outLevel = 0;
            p.op[5].outLevel = 99;
            fm::Voice v;
            v.init(kHardwareRateForTest, 8, 5u);
            v.noteOn(p, midi, 1, 0, false);
            std::vector<float> x(size_t(kHardwareRateForTest), 0.0f);
            for (size_t i = 0; i < x.size(); i += 8) {
                v.tick();
                v.run(x.data() + i, 8);
            }
            const size_t m = 32768;
            const auto db = spectrumDb(x, 8000, m, 14.0);
            const double cbin = kHardwareRateForTest / double(m);
            const double f0 = 440.0 * std::exp2((midi - 69.0) / 12.0);
            const double fund = peakDb(db, f0, cbin);
            double nyq = -400;
            for (size_t k = db.size() - 40; k < db.size(); ++k)
                nyq = std::max(nyq, db[k]);
            QVERIFY2(nyq - fund < -60, qPrintable(qfmt("MIDI %.0f: %.1f dB at Nyquist", midi, nyq - fund)));
            if (midi <= 60) {
                double lo = 0, hi = 0;
                for (int k = 2; k <= 5; ++k)
                    lo += peakDb(db, f0 * k, cbin) / 4;
                for (int k = 6; k <= 12; ++k)
                    hi += peakDb(db, f0 * k, cbin) / 7;
                QVERIFY2(lo > hi && peakDb(db, 2 * f0, cbin) - fund > -30,
                         qPrintable(qfmt("MIDI %.0f: harmonics 2–5 %.1f dB, 6–12 %.1f dB", midi, lo, hi)));
            }
        }
    }

    // --- §9.7 voices and robustness --------------------------------------------------

    void sixteenVoicesAndAClickFreeSteal() {
        // A slow-attack sine organ, so a steal's click would stand out.
        fm::Patch p = lone();
        p.op[0].rate[0] = 75, p.op[0].rate[3] = 60;
        fm::Pool<16> pool;
        pool.init(kRate, 3u);
        std::vector<float> x;
        for (int k = 0; k < 16; ++k) {
            pool.noteOn(p, 48.0f + float(k) * 2.0f, 0.6f);
            for (int i = 0; i < 480; ++i)
                x.push_back(pool.step());
        }
        QCOMPARE(pool.sounding(), 16);
        for (int i = 0; i < 4800; ++i)
            x.push_back(pool.step());
        const size_t at = x.size();
        pool.noteOn(p, 90, 0.6f); // the 17th: takes the oldest
        QCOMPARE(pool.sounding(), 16);
        for (int i = 0; i < 4800; ++i)
            x.push_back(pool.step());
        // A click: a jump in the waveform's second difference.
        double base = 0, around = 0;
        for (size_t i = at - 4000; i < at - 200; ++i)
            base = std::max(base, double(std::fabs(x[i + 1] - 2 * x[i] + x[i - 1])));
        for (size_t i = at - 50; i < at + 600; ++i)
            around = std::max(around, double(std::fabs(x[i + 1] - 2 * x[i] + x[i - 1])));
        QVERIFY2(around < std::max(2.0 * base, 0.01), qPrintable(qfmt("steal: %.4f against %.4f", around, base)));
        // Without the tail the same steal would click (the test can see one).
        QVERIFY(peakAbs(x, at - 480, at) > 0.1);
    }

    void thePatchesStayFiniteAndSleep() {
        // Every voice, every note, every velocity: finite, no denormals,
        // silent when let go, costing nothing when asleep.
        for (float rate : {44100.0f, 48000.0f, 96000.0f}) {
            fm::Key key;
            key.init(rate, 9u);
            fm::Bass bass;
            bass.init(rate, 11u);
            fm::Rand rng;
            double peak = 0, dc = 0;
            for (int i = 0; i < int(6 * rate); ++i) {
                if (i % int(0.21f * rate) == 0) {
                    const float midi = 30.0f + 70.0f * rng.unit(), vel = 0.02f + 0.98f * rng.unit();
                    key.noteOn(fm::glassTine(), midi, vel, rng.unit() * 2 - 1);
                    bass.pluck(30.0f * std::exp2(4.0f * rng.unit()), vel, rng.unit() * 2 - 1);
                }
                if (i % int(0.37f * rate) == 0) {
                    key.keyOff();
                    bass.keyOff();
                }
                if (i % int(0.13f * rate) == 0) {
                    key.setPitch(40.0f + 40.0f * rng.unit());
                    bass.setPitch(40.0f + 200.0f * rng.unit());
                }
                float b = 0;
                bass.render(&b, 1);
                dc += double(b);
                const float y = key.step() + b;
                QVERIFY2(std::isfinite(y), qPrintable(qfmt("rate %.0f sample %d", rate, i)));
                QVERIFY2(y == 0 || std::fabs(y) > 1e-30f, qPrintable(qfmt("denormal at %d", i)));
                peak = std::max(peak, double(std::fabs(y)));
            }
            QVERIFY2(peak > 0.05 && peak < 2.0, qPrintable(qfmt("peak %.3f", peak)));
            // (The bass's DC; the EP's goes in the Chords page's high-pass.)
            QVERIFY2(std::fabs(dc / (6.0 * rate)) < 2e-3, qPrintable(qfmt("bass DC %.5f", dc / (6.0 * rate))));
            key.keyOff();
            bass.keyOff();
            // A long decay to silence: it ends, and nothing is left running.
            for (int i = 0; i < int(30 * rate); ++i) {
                float y = key.step();
                bass.render(&y, 1);
                QVERIFY(y == 0 || std::fabs(y) > 1e-30f);
            }
            QVERIFY(!key.active());
            QVERIFY(!bass.active());
        }
        // A silent pool costs (almost) nothing.
        fm::Pool<16> pool;
        pool.init(kRate, 1u);
        const auto t0 = std::chrono::steady_clock::now();
        float s = 0;
        for (int i = 0; i < int(10 * kRate); ++i)
            s += pool.step();
        const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        QVERIFY2(s == 0 && secs < 0.05, qPrintable(qfmt("idle pool: %.4f s for 10 s", secs)));
    }

    // --- §9.8 CPU --------------------------------------------------------------------

    void cpuFitsTheBudget() {
        // 16 voices × 6 operators, all sounding, 10 s at 48 kHz: ≤ 5 % of a
        // core (the spec); one voice ≤ 0.5 %. Reported as ns a voice a sample.
        fm::Patch p = lone();
        p.algorithm = 5;
        p.feedback = 7;
        for (int i = 0; i < 6; ++i)
            p.op[i].outLevel = 90;
        double nsPerVoice[2] = {};
        for (int round = 0; round < 2; ++round) {
            const int voices = round == 0 ? 16 : 1;
            fm::Pool<16> pool;
            pool.init(kRate, 2u);
            for (int k = 0; k < voices; ++k)
                pool.noteOn(p, 40.0f + float(k) * 3.0f, 0.8f);
            const int samples = int(10 * kRate);
            float sink = 0;
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < samples; ++i)
                sink += pool.step();
            const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            QVERIFY(std::isfinite(sink));
            QCOMPARE(pool.sounding(), voices);
            nsPerVoice[round] = secs * 1e9 / double(samples) / voices;
            const double load = secs / 10.0;
            qInfo("FM: %d voice(s), %.1f ns a voice a sample, %.3f %% of a core", voices, nsPerVoice[round], 100 * load);
            QVERIFY2(load < (voices == 16 ? 0.05 : 0.005) * (qEnvironmentVariableIsSet("TENFOLD_TIMED") ? 1.0 : 3.0),
                     qPrintable(qfmt("%d voices: %.3f %% of a core", voices, 100 * load)));
        }
        // The two patches as played: a note's first four seconds, struck
        // every second (the EP's bells and the bass's pop, then their bodies).
        {
            fm::Key key;
            key.init(kRate, 3u);
            fm::Bass bass;
            bass.init(kRate, 3u);
            float sink = 0;
            double t[2] = {};
            for (int which = 0; which < 2; ++which) {
                const auto t0 = std::chrono::steady_clock::now();
                for (int i = 0; i < int(4 * kRate); ++i) {
                    if (i % int(kRate) == 0) {
                        if (which == 0)
                            key.noteOn(fm::glassTine(), 57.0f + float(i / int(kRate)), 0.8f, 0);
                        else
                            bass.pluck(55.0f * float(1 + i / int(kRate)), 0.8f, 0);
                    }
                    if (which == 0)
                        sink += key.step();
                    else
                        bass.render(&sink, 1);
                }
                t[which] = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() * 1e9 / (4 * kRate);
            }
            QVERIFY(std::isfinite(sink));
            qInfo("FM EP key: %.1f ns a sample (1–2 voices sounding); FM bass: %.1f ns a sample", t[0], t[1]);
        }
        // The vintage path (49,096 Hz, resampled) against the clean one.
        {
            fm::Patch pv = p;
            pv.vintage = true;
            fm::Pool<16> pool;
            pool.init(kRate, 2u, true);
            for (int k = 0; k < 16; ++k)
                pool.noteOn(pv, 40.0f + float(k) * 3.0f, 0.8f);
            QVERIFY(pool.vintage());
            const auto t0 = std::chrono::steady_clock::now();
            float sink = 0;
            for (int i = 0; i < int(10 * kRate); ++i)
                sink += pool.step();
            const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            qInfo("FM vintage: %.1f ns a voice a sample (%.2f× clean)", secs * 1e9 / (10 * kRate) / 16,
                  secs * 1e9 / (10 * kRate) / 16 / nsPerVoice[0]);
            QVERIFY(std::isfinite(sink));
        }
    }

    // --- the two patches ----------------------------------------------------------------

    void theEpBarksWithVelocity() {
        // Soft is round, hard is bright: the share over 1.5 kHz in the first
        // 200 ms climbs far more than the level does; it settles to a near
        // sine within a second either way, and higher notes die sooner.
        auto strike = [](float midi, float vel) {
            fm::Key k;
            k.init(kRate, 4u);
            k.noteOn(fm::glassTine(), midi, vel, 0);
            std::vector<float> x(size_t(4 * kRate));
            for (float &v : x)
                v = k.step();
            return x;
        };
        double lastHi = -400;
        double lvl[3], hi[3];
        int i = 0;
        for (float vel : {0.2f, 0.55f, 1.0f}) {
            const auto x = strike(60, vel);
            hi[i] = highShareDb(x, 0, 8192, 1500);
            lvl[i] = rmsDb(x, 0, 9600);
            QVERIFY2(hi[i] > lastHi + 3, qPrintable(qfmt("vel %.2f: %.1f dB over 1.5 kHz", vel, hi[i])));
            lastHi = hi[i];
            // A second in, it's almost a sine.
            QVERIFY2(highShareDb(x, 48000, 8192, 1500) < -35, qPrintable(qfmt("vel %.2f late: %.1f", vel, highShareDb(x, 48000, 8192, 1500))));
            ++i;
        }
        QVERIFY2(hi[2] - hi[0] > 2 * (lvl[2] - lvl[0]), qPrintable(qfmt("colour %+.1f dB, level %+.1f dB", hi[2] - hi[0], lvl[2] - lvl[0])));
        QVERIFY2(hi[0] < -30, qPrintable(qfmt("soft: %.1f dB", hi[0])));
        // Higher notes decay faster: −30 dB sooner at C6 than at C3.
        auto t30 = [](const std::vector<float> &x) {
            const double ref = rmsDb(x, 0, 4800);
            for (size_t a = 0; a + 4800 < x.size(); a += 2400)
                if (rmsDb(x, a, a + 4800) < ref - 30)
                    return double(a) / kRate;
            return 99.0;
        };
        const double lo = t30(strike(48, 0.7f)), high = t30(strike(84, 0.7f));
        QVERIFY2(high < 0.8 * lo, qPrintable(qfmt("−30 dB: C3 %.2f s, C6 %.2f s", lo, high)));
        // The two bodies beat: a slow shimmer, under 2 Hz, a few dB deep
        // (the level's wobble round its straight decay).
        const auto x = strike(69, 0.3f);
        std::vector<double> tt, dd;
        for (size_t a = size_t(1.0 * kRate); a + 2400 < size_t(3.5 * kRate); a += 1200) {
            tt.push_back(double(a) / kRate);
            dd.push_back(rmsDb(x, a, a + 2400));
        }
        double mt = 0, md = 0;
        for (size_t i = 0; i < tt.size(); ++i)
            mt += tt[i] / double(tt.size()), md += dd[i] / double(tt.size());
        double sxy = 0, sxx = 0;
        for (size_t i = 0; i < tt.size(); ++i)
            sxy += (tt[i] - mt) * (dd[i] - md), sxx += (tt[i] - mt) * (tt[i] - mt);
        double mn = 1e9, mx = -1e9;
        int crossings = 0;
        double was = 0;
        for (size_t i = 0; i < tt.size(); ++i) {
            const double r = dd[i] - (md + sxy / sxx * (tt[i] - mt));
            mn = std::min(mn, r), mx = std::max(mx, r);
            crossings += i > 0 && (r > 0) != (was > 0);
            was = r;
        }
        QVERIFY2(mx - mn > 0.5 && mx - mn < 10 && crossings <= 10,
                 qPrintable(qfmt("shimmer %.2f dB p-p, %d crossings in 2.5 s", mx - mn, crossings)));
    }

    void theBassPopsWithVelocityAndStopsDead() {
        auto pluck = [](float hz, float vel, double hold) {
            fm::Bass b;
            b.init(kRate, 6u);
            b.pluck(hz, vel, 0);
            std::vector<float> x(size_t(1.5 * kRate));
            for (size_t i = 0; i < x.size(); ++i) {
                if (i == size_t(hold * kRate))
                    b.keyOff();
                float y = 0;
                b.render(&y, 1);
                x[i] = y;
            }
            return x;
        };
        for (float hz : {41.2f, 82.4f, 164.8f}) {
            const auto soft = pluck(hz, 0.25f, 0.8), hard = pluck(hz, 1.0f, 0.8);
            const double popSoft = highShareDb(soft, 0, 4096, 1000), popHard = highShareDb(hard, 0, 4096, 1000);
            const double lowSoft = rmsDb(soft, 0, 9600), lowHard = rmsDb(hard, 0, 9600);
            // The pop grows far more than the level, and falls fast.
            QVERIFY2(popHard - popSoft > 12, qPrintable(qfmt("%.1f Hz: pop %.1f → %.1f dB", hz, popSoft, popHard)));
            QVERIFY2(lowHard - lowSoft < 0.6 * (popHard - popSoft), qPrintable(qfmt("%.1f Hz: level %+.1f dB", hz, lowHard - lowSoft)));
            QVERIFY2(highShareDb(hard, size_t(0.5 * kRate), 4096, 1000) < popHard - 10,
                     qPrintable(qfmt("%.1f Hz: still bright at 0.5 s", hz)));
            // Let go, it's 40 dB down within 60 ms, and silent by 0.3 s.
            const size_t off = size_t(0.8 * kRate);
            const double held = rmsDb(hard, off - 2400, off);
            QVERIFY2(rmsDb(hard, off + 2880, off + 3840) < held - 40, qPrintable(qfmt("%.1f Hz: release", hz)));
            QVERIFY(peakAbs(hard, off + 14400, hard.size()) < 1e-3);
        }
    }

    void restrikesDontClick() {
        // The same EP key struck again while it rings: no sharper edge than
        // the first strike's own attack; the bass plucked again likewise.
        fm::Key k;
        k.init(kRate, 4u);
        k.noteOn(fm::glassTine(), 57, 0.8f, 0);
        std::vector<float> x;
        for (int i = 0; i < 24000; ++i)
            x.push_back(k.step());
        k.noteOn(fm::glassTine(), 57, 0.8f, 0);
        for (int i = 0; i < 24000; ++i)
            x.push_back(k.step());
        auto edge = [&](size_t a, size_t b) {
            double e = 0;
            for (size_t i = a + 1; i + 1 < b; ++i)
                e = std::max(e, double(std::fabs(x[i + 1] - 2 * x[i] + x[i - 1])));
            return e;
        };
        const double first = edge(1, 2400), again = edge(24000 - 50, 24000 + 2400);
        QVERIFY2(again < 1.2 * first, qPrintable(qfmt("re-strike edge %.4f, first %.4f", again, first)));
        // A different note on the same key: the last one lets go, the new
        // one starts, both voices sounding for a moment, no click.
        k.noteOn(fm::glassTine(), 60, 0.8f, 0);
        const size_t at = x.size();
        for (int i = 0; i < 2400; ++i)
            x.push_back(k.step());
        QVERIFY2(edge(at - 50, at + 2400) < 1.2 * first, qPrintable(qfmt("new note edge %.4f", edge(at - 50, at + 2400))));
    }

    // --- the pages -------------------------------------------------------------------

    void theSlotsAreKeptAndReopen() {
        // The slots saved songs name (and the names they save).
        QCOMPARE(int(chords::FmEp), 21);
        QCOMPARE(int(bass::FmBass), 17);
        QCOMPARE(QString::fromUtf8(chords::styleDef(chords::FmEp).name), QStringLiteral("FM EP"));
        QCOMPARE(QString::fromUtf8(bass::recipe(bass::FmBass).name), QStringLiteral("FM"));
        {
            const std::string script = toFmBass() + "down 0.4 1 0.2083 0.5 p=0.9\nup 1.0 1\nend 1.3\n";
            const auto take = testkit::reopen(script, 0.3, [&](Session &, Session &opened, const QJsonObject &doc) {
                const auto s = doc[QStringLiteral("parts")].toArray()[1].toObject()[QStringLiteral("settings")].toObject();
                QCOMPARE(s[QStringLiteral("sound")].toString(), QStringLiteral("FM"));
                QCOMPARE(int(opened.probe(1, QStringLiteral("sound"))), int(bass::FmBass));
            });
            QVERIFY(take.error.empty());
            QVERIFY(take.finite());
            QVERIFY2(take.peak() < 1.0, qPrintable(QString::number(take.peak())));
            QVERIFY2(take.rms(0.4, 0.9) > 0.01, qPrintable(QString::number(take.rms(0.4, 0.9))));
        }
        {
            const std::string script = toFmEp() + "down 0.3 1 0.5 0.56 p=0.9\nup 1.5 1\nend 1.8\n";
            const auto take = testkit::reopen(script, 0.3, [&](Session &before, Session &opened, const QJsonObject &doc) {
                const auto s = doc[QStringLiteral("parts")].toArray()[2].toObject()[QStringLiteral("settings")].toObject();
                QCOMPARE(s[QStringLiteral("sound")].toString(), QStringLiteral("FM EP"));
                QVERIFY2(before.pageStatus(2).contains(QLatin1String("FM EP")), qPrintable(before.pageStatus(2)));
                QVERIFY2(opened.pageStatus(2).contains(QLatin1String("FM EP")), qPrintable(opened.pageStatus(2)));
            });
            QVERIFY(take.error.empty());
            QVERIFY(take.finite());
            QVERIFY2(take.peak() < 1.0, qPrintable(QString::number(take.peak())));
            QVERIFY2(take.rms(0.4, 1.4) > 0.005, qPrintable(QString::number(take.rms(0.4, 1.4))));
        }
    }

    void thePagesPlayInTimeWithTheGestures() {
        // On the pages: the press is the velocity (harder is brighter), the
        // FM bass's slide is legato (no new pop), and the CPU stays low.
        auto bright = [](const std::string &script, double a, size_t n) {
            const auto take = testkit::play(script);
            std::vector<float> m(take.left.size());
            for (size_t i = 0; i < m.size(); ++i)
                m[i] = 0.5f * (take.left[i] + take.right[i]);
            return highShareDb(m, size_t(a * kRate), n, 1000);
        };
        const double soft = bright(toFmBass() + "down 0.3 1 0.2083 0.45 p=0.30\nup 0.9 1\nend 1.0\n", 0.3, 4096);
        const double hard = bright(toFmBass() + "down 0.3 1 0.2083 0.45 p=1.00\nup 0.9 1\nend 1.0\n", 0.3, 4096);
        QVERIFY2(hard > soft + 6, qPrintable(qfmt("bass page: soft %.1f, hard %.1f dB", soft, hard)));
        const double epSoft = bright(toFmEp() + "down 0.3 1 0.5 0.56 p=0.30\nup 1.5 1\nend 1.6\n", 0.3, 8192);
        const double epHard = bright(toFmEp() + "down 0.3 1 0.5 0.56 p=1.00\nup 1.5 1\nend 1.6\n", 0.3, 8192);
        QVERIFY2(epHard > epSoft + 6, qPrintable(qfmt("chords page: soft %.1f, hard %.1f dB", epSoft, epHard)));
        // A second finger slides the bass: the pitch moves, no re-strike.
        const auto slide = testkit::play(toFmBass() + "down 0.3 1 0.2083 0.45 p=0.9\ndown 0.8 2 0.4583 0.45 p=0.9\n"
                                                      "up 1.4 2\nup 1.5 1\nend 1.6\n");
        QVERIFY(slide.error.empty());
        QVERIFY(slide.finite());
        QVERIFY(slide.rms(0.85, 1.3) > 0.005);
        const RenderStats st = renderScript(toFmEp() + "down 0.3 1 0.5 0.56 p=0.9\nup 2.0 1\ndown 0.4 2 0.5 0.4 p=0.7\nup 2.0 2\nend 2.5\n", "");
        QVERIFY(st.error.empty());
        // (Against the clock, beside the other tests: with room for them,
        // and not at all on a shared virtual machine, as for the timed tests.)
        if (!qEnvironmentVariableIsSet("TENFOLD_SKIP_TIMING"))
            QVERIFY2(st.p99Load < 0.2 * (qEnvironmentVariableIsSet("TENFOLD_TIMED") ? 1.0 : 3.0),
                     qPrintable(qfmt("chords p99 load %.3f", st.p99Load)));

    }

private:
    static constexpr float kHardwareRateForTest = fm::kHardwareRate;
};

TESTKIT_REGISTER(FmTests)
#include "fm_tests.moc"
