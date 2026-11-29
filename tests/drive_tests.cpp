// High-gain rhythm guitar (src/drive.h) on Chords "DRIVE": steel strings
// picked near the bridge, palm mutes, a bridge humbucker, a boosted
// three-stage tube preamp with asymmetric clipping, a TMB tone stack, a
// push-pull power amp, a closed 4x12 and a noise gate, double-tracked and
// panned hard left and right. Power chords on the 5 row, E-shape barre
// chords with the volume knob rolled back on the others.

#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include <QJsonArray>
#include <QJsonObject>

#include "chords.h"
#include "drive.h"
#include "testkit.h"

using namespace tf;

namespace {

constexpr float kRate = 48000.0f;
constexpr int kChordsPart = 2;

// ← from the first sound wraps round the end, back to DRIVE.
std::string selectDrive() { std::string s = "page 0 3\n"; for (int k = 0; k < chords::StyleCount - int(chords::Drive); ++k) s += "key " + std::to_string(0.005 + 0.004 * k) + " Left\n"; return s; }
std::string selectStyle(int style) {
    std::string s = "page 0 3\n";
    for (int k = 0; k < style; ++k)
        s += "key " + std::to_string(0.01 + 0.004 * k) + " Right\n";
    return s;
}
// A pad cell: column (degree) and row (colour), y in the middle of the row.
std::string cell(int column, int row, double yIn = 0.5) {
    char b[64];
    std::snprintf(b, sizeof b, "%.4f %.4f", (column + 0.5) / 7.0, (row + yIn) * 0.16);
    return b;
}
// The rhythm rail: a tap chooses the gate under it (x) and its length (y).
std::string railTap(double t, int pattern, double length) {
    char b[96];
    std::snprintf(b, sizeof b, "tap %.3f %.4f %.4f len=0.05\n", t, (pattern + 0.5) / double(chords::PatternCount),
                  0.8 + 0.2 * (length - 0.2) / 0.8);
    return b;
}

double dbfs(double r) { return 20.0 * std::log10(std::max(r, 1e-12)); }

std::vector<double> fftPower(const std::vector<float> &sig, size_t start, size_t n) {
    std::vector<std::complex<double>> x(n, {0.0, 0.0});
    for (size_t i = 0; i < n && start + i < sig.size(); ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(n - 1));
        x[i] = double(sig[start + i]) * w;
    }
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(x[i], x[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const std::complex<double> wl = std::polar(1.0, -2.0 * M_PI / double(len));
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> w = 1.0;
            for (size_t k = 0; k < len / 2; ++k) {
                const auto u = x[i + k], v = x[i + k + len / 2] * w;
                x[i + k] = u + v;
                x[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
    std::vector<double> p(n / 2, 0.0);
    for (size_t k = 1; k < n / 2; ++k)
        p[k] = std::norm(x[k]);
    return p;
}

std::vector<float> mono(const testkit::Take &t) {
    std::vector<float> m(t.left.size());
    for (size_t i = 0; i < m.size(); ++i)
        m[i] = 0.5f * (t.left[i] + t.right[i]);
    return m;
}

double centroid(const std::vector<float> &x, double fromS, size_t n = 16384) {
    const auto p = fftPower(x, size_t(fromS * kRate), n);
    double num = 0, den = 1e-30;
    for (size_t k = 1; k < p.size(); ++k) {
        num += double(k) * kRate / double(n) * p[k];
        den += p[k];
    }
    return num / den;
}

double bandShare(const std::vector<float> &x, double fromS, double lo, double hi, size_t n = 16384) {
    const auto p = fftPower(x, size_t(fromS * kRate), n);
    double in = 0, all = 1e-30;
    for (size_t k = 1; k < p.size(); ++k) {
        const double f = double(k) * kRate / double(n);
        all += p[k];
        if (f >= lo && f < hi)
            in += p[k];
    }
    return in / all;
}

// The frequency of the strongest peak within ±4 % of `guess`, interpolated.
double peakNear(const std::vector<float> &x, size_t from, double guess, size_t n = 65536) {
    const auto p = fftPower(x, from, n);
    const double bin = kRate / double(n);
    const size_t lo = size_t(guess * 0.96 / bin), hi = size_t(guess * 1.04 / bin) + 1;
    size_t best = lo;
    for (size_t k = lo; k <= hi && k + 1 < p.size(); ++k)
        if (p[k] > p[best])
            best = k;
    const double a = std::log(p[best - 1] + 1e-30), b = std::log(p[best] + 1e-30), c = std::log(p[best + 1] + 1e-30);
    const double d = 0.5 * (a - c) / (a - 2.0 * b + c);
    return (double(best) + d) * bin;
}

// One take of a chord: plucked strings through one amp, as a guitarist's
// strum (6 ms a string). Returns the amp's output (and the pickups' sum).
struct ChordTake {
    std::vector<float> in, out;
};
ChordTake playChord(const std::vector<float> &notes, float knob, float gain, float palm, float vel, double seconds = 2.0) {
    static drive::DriveString strings[6];
    drive::DriveAmp amp;
    amp.init(kRate, 0);
    amp.setVoice(knob, gain);
    for (auto &s : strings)
        s.clear();
    ChordTake t;
    const int n = int(seconds * kRate);
    t.in.resize(size_t(n));
    t.out.resize(size_t(n));
    for (int i = 0; i < n; ++i) {
        float x = 0.0f;
        for (size_t k = 0; k < notes.size(); ++k) {
            if (i == int(double(k) * 0.006 * kRate))
                strings[k].pluck(notes[k], vel, 0.6f, palm, kRate, 11u + uint32_t(k));
            x += strings[k].step();
        }
        t.in[size_t(i)] = x;
        t.out[size_t(i)] = amp.step(x, knob, gain) * 0.15f;
    }
    return t;
}

// Where the amp's output energy (100 Hz..5 kHz) lies: on a harmonic of one
// of the chord's notes; on the root's sub-octave grid but on no note's
// harmonic (consonant intermodulation: the power chord's phantom octave);
// or on neither (dissonant intermodulation: mud).
struct Imd {
    double cons, diss;
};
Imd intermodulation(const std::vector<float> &x, const std::vector<float> &notes) {
    const size_t n = 65536;
    const auto p = fftPower(x, size_t(0.25 * kRate), n);
    const double bin = kRate / double(n);
    const double grid = 0.5 * 440.0 * std::exp2((notes[0] - 69.0) / 12.0);
    double tot = 1e-30, cons = 0, diss = 0;
    for (size_t k = 1; k < p.size(); ++k) {
        const double f = double(k) * bin;
        if (f < 100.0 || f > 5000.0)
            continue;
        tot += p[k];
        const double tol = std::max(2.5, 0.004 * f);
        bool harmonic = false;
        for (float m : notes) {
            const double fi = 440.0 * std::exp2((double(m) - 69.0) / 12.0);
            const double h = std::round(f / fi);
            harmonic |= h >= 1.0 && std::fabs(f - h * fi) < tol;
        }
        if (harmonic)
            continue;
        if (std::fabs(f - std::round(f / grid) * grid) < tol)
            cons += p[k];
        else
            diss += p[k];
    }
    return {cons / tot, diss / tot};
}

// Where a stroke near grid time t (s) speaks on one channel: the first
// moment its 0.5 ms envelope reaches half of its peak in [t - 5 ms, t + 40 ms].
double strokeAt(const std::vector<float> &x, double t) {
    const size_t a = size_t(std::max(0.0, t - 0.005) * kRate), b = std::min(x.size(), size_t((t + 0.04) * kRate));
    std::vector<double> e(b - a);
    double env = 0, peak = 0;
    for (size_t i = a; i < b; ++i) {
        env = std::max(double(std::fabs(x[i])), env * 0.958);
        e[i - a] = env;
        peak = std::max(peak, env);
    }
    for (size_t i = 0; i < e.size(); ++i)
        if (e[i] >= 0.5 * peak)
            return double(a + i) / kRate;
    return t;
}

double rmsOf(const std::vector<float> &x, double a, double b) {
    double e = 0;
    for (size_t i = size_t(a * kRate); i < size_t(b * kRate); ++i)
        e += double(x[i]) * x[i];
    return std::sqrt(e / ((b - a) * kRate));
}

} // namespace

class DriveTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("alone", "cpuBudgetPerVoice")
    Q_CLASSINFO("dev",
                "stringIsInTuneAcrossTheNeck palmMuteChugsShortAndDark powerChordsStayClearOfIntermodulationMud "
                "voicingsArePowerChordsAndBarreShapes savedSoundIndicesAreUnchanged "
                "chordsDriveSpeaksAtItsPeersLevelAndReopens nanInfAndDenormalSafety")

private slots:
    // Across the neck, E2..E5 open and fretted, the string sounds within
    // two cents of its note once the pick's tension bloom has settled.
    void stringIsInTuneAcrossTheNeck() {
        for (float midi : {40.0f, 45.0f, 50.0f, 52.0f, 55.0f, 59.0f, 64.0f, 69.0f, 76.0f}) {
            drive::DriveString s;
            s.clear();
            s.pluck(midi, 0.8f, 0.6f, 0.0f, kRate, 5u);
            std::vector<float> x(size_t(1.8 * kRate));
            for (float &v : x)
                v = s.step();
            const double want = 440.0 * std::exp2((midi - 69.0) / 12.0);
            const double got = peakNear(x, size_t(0.2 * kRate), want);
            const double cents = 1200.0 * std::log2(got / want);
            qInfo("DriveString midi %.0f: %.3f Hz (want %.3f) %+.2f cents", midi, got, want, cents);
            QVERIFY2(std::fabs(cents) < 2.0, qPrintable(QString("midi %1 off by %2 cents").arg(midi).arg(cents)));
        }
        // A hard stroke starts sharp (the tension bloom) and settles.
        drive::DriveString s;
        s.clear();
        s.pluck(40.0f, 1.0f, 1.0f, 0.0f, kRate, 3u);
        QVERIFY(s.bloom > std::exp2(3.0f / 1200.0f) - 1.0f);
        for (int i = 0; i < int(0.3 * kRate); ++i)
            s.step();
        QVERIFY(s.bloom < std::exp2(0.05f / 1200.0f) - 1.0f);
    }

    // The palm on the saddles: the open string rings for seconds, the
    // muted one is a short dark thud (the chug).
    void palmMuteChugsShortAndDark() {
        auto ring = [](float palm, double &toMinus30, double &bright) {
            drive::DriveString s;
            s.clear();
            s.pluck(45.0f, 0.8f, 0.6f, palm, kRate, 9u);
            std::vector<float> x(size_t(3.0 * kRate));
            for (float &v : x)
                v = s.step();
            auto rmsAt = [&](size_t a) {
                double e = 0;
                for (size_t i = a; i < a + 480; ++i)
                    e += double(x[i]) * x[i];
                return std::sqrt(e / 480.0);
            };
            double peak = 0;
            for (size_t a = 0; a + 480 < size_t(0.05 * kRate); a += 240)
                peak = std::max(peak, rmsAt(a));
            toMinus30 = 3.0;
            for (size_t a = size_t(0.02 * kRate); a + 480 < x.size(); a += 240)
                if (rmsAt(a) < peak * 0.0316) {
                    toMinus30 = double(a) / kRate;
                    break;
                }
            bright = centroid(x, 0.005, 4096);
        };
        double openT, openC, palmT, palmC;
        ring(0.0f, openT, openC);
        ring(1.0f, palmT, palmC);
        qInfo("A2 open: -30 dB after %.3f s, centroid %.0f Hz | palm-muted: %.3f s, %.0f Hz", openT, openC, palmT,
              palmC);
        QVERIFY2(openT > 1.0, qPrintable(QString("open string dies too fast: %1 s").arg(openT)));
        QVERIFY2(palmT < 0.35, qPrintable(QString("palm mute rings too long: %1 s").arg(palmT)));
        QVERIFY2(palmC < 0.7 * openC, qPrintable(QString("palm mute not darker: %1 vs %2 Hz").arg(palmC).arg(openC)));
    }

    // A harder pick puts far more into the amp, and is brighter; through
    // high gain the output is compressed: the level barely moves.
    void pickDynamicsAreCompressedByTheGain() {
        const auto soft = playChord({45.0f, 52.0f, 57.0f}, 1.0f, 0.8f, 0.0f, 0.35f);
        const auto hard = playChord({45.0f, 52.0f, 57.0f}, 1.0f, 0.8f, 0.0f, 1.0f);
        auto rms = [](const std::vector<float> &x, double a, double b) {
            double e = 0;
            for (size_t i = size_t(a * kRate); i < size_t(b * kRate); ++i)
                e += double(x[i]) * x[i];
            return std::sqrt(e / ((b - a) * kRate));
        };
        const double inDb = dbfs(rms(hard.in, 0.05, 0.6)) - dbfs(rms(soft.in, 0.05, 0.6));
        const double outDb = dbfs(rms(hard.out, 0.05, 0.6)) - dbfs(rms(soft.out, 0.05, 0.6));
        qInfo("pick soft->hard: into the amp %+.1f dB, out of the cab %+.1f dB", inDb, outDb);
        QVERIFY(inDb > 7.0);
        QVERIFY2(std::fabs(outDb) < 3.0, qPrintable(QString("output moved %1 dB").arg(outDb)));
        // (Through this much gain even the attack's tone hardly moves.)
        const double cSoft = centroid(soft.out, 0.01, 4096), cHard = centroid(hard.out, 0.01, 4096);
        qInfo("pick soft->hard: attack centroid %.0f -> %.0f Hz", cSoft, cHard);
        QVERIFY(cHard > 0.95 * cSoft);
        // Sustain: a held power chord through the gain loses little over 1.5 s.
        const double sag = dbfs(rms(hard.out, 0.1, 0.4)) - dbfs(rms(hard.out, 1.6, 1.9));
        qInfo("held power chord: %.1f dB down after 1.5 s", sag);
        QVERIFY2(sag < 6.0, qPrintable(QString("sustain collapses: %1 dB").arg(sag)));
    }

    // Each tube stage clips asymmetrically: a sine comes out with even
    // harmonics as well as odd ones. Turned down, the amp is far cleaner.
    void asymmetricTubeClippingMakesEvenHarmonics() {
        auto harmonics = [](float level, double &h2, double &h3) {
            drive::DriveAmp amp;
            amp.init(kRate, 0);
            amp.setTone(0.5f);
            std::vector<float> y(size_t(1.0 * kRate));
            for (size_t i = 0; i < y.size(); ++i)
                y[i] = amp.step(level * std::sin(2.0f * kPi * 220.0f * float(i) / kRate), 1.0f, 0.8f);
            const auto p = fftPower(y, size_t(0.3 * kRate), 16384);
            auto at = [&](double f) {
                const size_t k = size_t(std::lround(f * 16384.0 / kRate));
                return p[k - 1] + p[k] + p[k + 1];
            };
            h2 = 10.0 * std::log10(at(440.0) / at(220.0));
            h3 = 10.0 * std::log10(at(660.0) / at(220.0));
        };
        double h2, h3, q2, q3;
        harmonics(0.5f, h2, h3);
        harmonics(0.004f, q2, q3);
        qInfo("sine through the amp: H2 %.1f dB, H3 %.1f dB (driven) | H2 %.1f dB, H3 %.1f dB (whisper)", h2, h3, q2,
              q3);
        QVERIFY2(h2 > -25.0, qPrintable(QString("no even harmonics: H2 %1 dB").arg(h2)));
        QVERIFY2(h3 > -25.0, qPrintable(QString("no odd harmonics: H3 %1 dB").arg(h3)));
        QVERIFY2(q3 < h3 - 10.0, qPrintable(QString("quiet input as distorted as loud: %1 vs %2").arg(q3).arg(h3)));
    }

    // Why the 5 row is a power chord: root, fifth and octave through the
    // gain intermodulate onto the root's own sub-octave series; a major
    // third makes products off every note (mud). The E-shape voicing (third
    // above the octave) is no worse than a close one, and the volume knob
    // the full-chord rows roll back cuts the mud by more than half.
    void powerChordsStayClearOfIntermodulationMud() {
        const std::vector<float> power = {45, 52, 57}, eMaj = {45, 52, 57, 61, 64}, close = {45, 49, 52, 57};
        const Imd p = intermodulation(playChord(power, 1.0f, 0.84f, 0.0f, 0.8f).out, power);
        const Imd e = intermodulation(playChord(eMaj, 1.0f, 0.84f, 0.0f, 0.8f).out, eMaj);
        const Imd c = intermodulation(playChord(close, 1.0f, 0.84f, 0.0f, 0.8f).out, close);
        // The triad row as the page plays it: the knob back, the crunch channel.
        const float knob = chords::driveKnob(chords::Triad), gain = 0.84f * chords::driveChannel(chords::Triad);
        const Imd k = intermodulation(playChord(eMaj, knob, gain, 0.0f, 0.8f).out, eMaj);
        const Imd clean = intermodulation(playChord(eMaj, 0.05f, 0.0f, 0.0f, 0.8f).out, eMaj);
        qInfo("dissonant IMD: power %.2f%% | E-shape %.2f%% | close %.2f%% | E-shape, knob %.2f gain %.2f: %.2f%% | clean %.2f%%",
              100 * p.diss, 100 * e.diss, 100 * c.diss, knob, gain, 100 * k.diss, 100 * clean.diss);
        qInfo("power chord's consonant (sub-octave) IMD: %.2f%%", 100 * p.cons);
        QVERIFY2(p.diss < 0.005, qPrintable(QString("power chord muddy: %1").arg(p.diss)));
        QVERIFY2(p.cons > 0.01, "a power chord through gain should grow its sub-octave");
        QVERIFY2(e.diss > 10.0 * p.diss && e.diss > 0.02, "a full chord at full gain should intermodulate");
        QVERIFY(e.diss <= c.diss * 1.05);
        QVERIFY2(k.diss < 0.5 * e.diss, qPrintable(QString("knob back: %1 vs %2").arg(k.diss).arg(e.diss)));
        QVERIFY(clean.diss < 0.002);
    }

    // The cab and the Miller low-passes leave no fizz, and the boost and
    // the interstage caps keep the low end tight; nothing under 60 Hz.
    void noFizzAndATightLowEnd() {
        const auto t = playChord({40.0f, 47.0f, 52.0f}, 1.0f, 1.0f, 0.0f, 1.0f);
        const double fizz = bandShare(t.out, 0.3, 6300.0, 24000.0, 32768);
        const double sub = bandShare(t.out, 0.3, 20.0, 60.0, 32768);
        const double body = bandShare(t.out, 0.3, 80.0, 400.0, 32768);
        qInfo("E2 power chord, max gain: >6.3 kHz %.2f%%, <60 Hz %.3f%%, 80-400 Hz %.1f%%", 100 * fizz, 100 * sub,
              100 * body);
        QVERIFY2(fizz < 0.006, qPrintable(QString("fizz share %1").arg(fizz)));
        QVERIFY2(sub < 0.004, qPrintable(QString("sub share %1").arg(sub)));
        QVERIFY2(body > 0.1, qPrintable(QString("no body: %1").arg(body)));
    }

    // The gate: a damped chord stops dead, the amp's hiss is never heard
    // between notes, and a silent rig sleeps (adds exactly nothing).
    void gateStopsDeadAndTheRigSleeps() {
        drive::DriveNote note;
        note.init(7u);
        note.clear();
        drive::DriveRig rig;
        rig.init(kRate);
        float inL[kBlock], inR[kBlock], outL[kBlock], outR[kBlock];
        double during = 0, after = 0, idle = 0;
        const int blocks = int(2.0 * kRate) / kBlock;
        for (int b = 0; b < blocks; ++b) {
            for (int i = 0; i < kBlock; ++i) {
                const int at = b * kBlock + i;
                if (at == 10)
                    note.strike(45.0f, 0.9f, 0.6f, 0.0f);
                if (at == int(0.5 * kRate))
                    note.damp(0.02f);
                note.step(kRate, inL[i], inR[i]);
                outL[i] = outR[i] = 0.0f;
            }
            rig.process(inL, inR, outL, outR, kBlock, 0.5f, 0.8f, 1.0f);
            const double t = double(b * kBlock) / kRate;
            for (int i = 0; i < kBlock; ++i) {
                const double e = std::max(std::fabs(outL[i]), std::fabs(outR[i]));
                if (t > 0.1 && t < 0.45)
                    during = std::max(during, e);
                if (t > 0.7 && t < 1.2)
                    after = std::max(after, e);
                if (t > 1.8)
                    idle = std::max(idle, e);
            }
        }
        qInfo("gate: while playing %.1f dBFS peak, 0.2 s after the damp %.1f dBFS, idle %.1f dBFS", dbfs(during),
              dbfs(after), dbfs(idle));
        QVERIFY(during > 0.05);
        QVERIFY2(after < 1e-4, qPrintable(QString("gate leaks %1").arg(after)));
        QVERIFY(idle == 0.0);
    }

    // A re-pick of a ringing string: the pick catches the old vibration
    // and the new pluck speaks without a click (no edge sharper than the
    // first stroke's own attack).
    void repickingIsClickFree() {
        // Through the note (as the page plays it), one take: the same note
        // re-picked open, re-picked palm-muted, then another note fretted.
        drive::DriveNote note;
        note.init(3u);
        note.clear();
        note.setLags(0, 0);
        std::vector<float> x(size_t(1.3 * kRate));
        for (size_t i = 0; i < x.size(); ++i) {
            if (i == 0)
                note.strike(45.0f, 0.8f, 0.6f, 0.0f);
            if (i == size_t(0.4 * kRate) + 17)
                note.strike(45.0f, 0.8f, 0.6f, 0.0f);
            if (i == size_t(0.7 * kRate) + 5)
                note.strike(45.0f, 0.8f, 0.6f, 0.6f);
            if (i == size_t(1.0 * kRate) + 11)
                note.strike(47.0f, 0.8f, 0.6f, 0.0f);
            float b = 0;
            note.step(kRate, x[i], b);
        }
        auto edge = [&](double a, double b) {
            double m = 0;
            for (size_t i = size_t(a * kRate) + 2; i < size_t(b * kRate); ++i)
                m = std::max(m, double(std::fabs(x[i] - 2.0f * x[i - 1] + x[i - 2])));
            return m;
        };
        const double first = edge(0.0, 0.05), again = edge(0.39, 0.45), muted = edge(0.69, 0.75),
                     fretted = edge(0.99, 1.06);
        qInfo("second difference: first stroke %.4f, re-pick %.4f, palm-muted re-pick %.4f, new fret %.4f", first,
              again, muted, fretted);
        QVERIFY2(again < 1.3 * first, qPrintable(QString("re-pick click: %1 vs %2").arg(again).arg(first)));
        QVERIFY2(muted < 1.3 * first, qPrintable(QString("muted re-pick click: %1 vs %2").arg(muted).arg(first)));
        QVERIFY2(fretted < 1.3 * first, qPrintable(QString("new-fret click: %1 vs %2").arg(fretted).arg(first)));
    }

    // The shapes a rhythm guitarist frets: the 5 row is root, fifth and
    // octave; the others keep that stack at the bottom and put the third and
    // the colour above the octave, with the fifth again on top (E-shape).
    void voicingsArePowerChordsAndBarreShapes() {
        Tuning t;
        t.set(9, 0, 4, false); // A natural minor
        auto voicing = [&](int degree, int colour) {
            return chords::driveVoicing(t, chords::shapeOf(t, degree, colour), colour,
                                        t.baseMidi() + t.degreeSemis(degree), 0);
        };
        const auto p = voicing(0, chords::Power);
        QCOMPARE(p.count, 3);
        QCOMPARE(p.notes[0], 45.0f);
        QCOMPARE(p.notes[1], 52.0f);
        QCOMPARE(p.notes[2], 57.0f);
        QCOMPARE(p.driveTop, 0.0f);
        const auto tri = voicing(0, chords::Triad); // Am: A2 E3 A3 C4 + E4
        QCOMPARE(tri.count, 4);
        QCOMPARE(tri.notes[0], 45.0f);
        QCOMPARE(tri.notes[1], 52.0f);
        QCOMPARE(tri.notes[2], 57.0f);
        QCOMPARE(tri.notes[3], 60.0f);
        QCOMPARE(tri.driveTop, 64.0f);
        const auto sev = voicing(0, chords::Seventh); // Am7: A2 E3 G3 C4 + E4
        QCOMPARE(sev.notes[2], 55.0f);
        QCOMPARE(sev.notes[3], 60.0f);
        QCOMPARE(sev.driveTop, 64.0f);
        const auto add9 = voicing(0, chords::Add9); // A2 E3 C4 B4 + E4
        QCOMPARE(add9.notes[2], 60.0f);
        QCOMPARE(add9.notes[3], 71.0f);
        for (int d = 0; d < 7; ++d)
            for (int c = 0; c < chords::ColourCount; ++c) {
                const auto v = voicing(d, c);
                // The root on a low string, the colour tones only above its octave.
                QVERIFY2(v.notes[0] >= 40.0f && v.notes[0] < 52.0f, qPrintable(QString::number(v.notes[0])));
                for (int i = 1; i < v.count; ++i) {
                    const float above = v.notes[i] - v.notes[0];
                    QVERIFY2(above >= 5.0f, qPrintable(QString("degree %1 colour %2: %3").arg(d).arg(c).arg(above)));
                    if (above < 11.5f)
                        QVERIFY2(std::fabs(above - 7.0f) < 0.01f || std::fabs(above - 6.0f) < 0.01f ||
                                     std::fabs(above - 5.0f) < 0.01f || std::fabs(above - 10.0f) < 0.01f ||
                                     std::fabs(above - 11.0f) < 0.01f,
                                 qPrintable(QString("a third under the octave: %1").arg(above)));
                }
            }
        // Higher on the neck, one step up.
        const auto up = chords::driveVoicing(t, chords::shapeOf(t, 0, chords::Power), chords::Power,
                                             t.baseMidi() + t.degreeSemis(0), 2);
        QCOMPARE(up.notes[0], 57.0f);
        // The knob: wide open for the power chord, back for the full chords.
        QCOMPARE(chords::driveKnob(chords::Power), 1.0f);
        QVERIFY(chords::driveKnob(chords::Triad) < 0.8f && chords::driveKnob(chords::Seventh) < 0.8f);
    }

    // DRIVE goes on the end: every saved sound keeps its index and name.
    void savedSoundIndicesAreUnchanged() {
        const char *names[] = {"PAD",   "TRANCE",    "ORGAN",   "PIANO",   "PLUCK", "PUMP",  "KEYS",    "STRINGS",
                               "DUB",   "GUITAR",    "ACCORDION", "KALIMBA", "GAMELAN", "STEEL", "SITAR", "CHAMBER",
                               "NYLON", "FELT",      "CHOIR",   "CLEAN",   "BRASS", "FM EP", "ACOUSTIC", "DRIVE"};
        // (Sounds added after DRIVE may follow it.)
        QVERIFY(int(chords::StyleCount) >= int(sizeof names / sizeof names[0]));
        for (int s = 0; s < int(sizeof names / sizeof names[0]); ++s)
            QCOMPARE(QString::fromUtf8(chords::styleDef(s).name), QString::fromUtf8(names[s]));
        QCOMPARE(int(chords::Drive), 23);
        QCOMPARE(int(chords::Brass), 20);
        QCOMPARE(int(chords::Clean), 19);
        QCOMPARE(int(chords::styleDef(chords::Drive).osc), int(chords::StyleDef::DriveOsc));
        QVERIFY(chords::styleDef(chords::Drive).deep);
    }

    // On the page: named DRIVE, at its neighbours' level, power chords and
    // barre chords level with each other, nothing over the ceiling, and a
    // song keeps it by name.
    void chordsDriveSpeaksAtItsPeersLevelAndReopens() {
        QString status;
        std::vector<PartControl::SoundChoice> choices;
        const std::string sel = selectDrive();
        const auto triad = testkit::play(sel + "down 0.25 1 " + cell(0, chords::Triad) + " p=0.60\nup 1.65 1\nend 1.95\n",
                                         [&](Session &s) {
                                             status = s.pageStatus();
                                             choices = s.soundChoices();
                                         });
        QVERIFY2(status.contains(QStringLiteral("DRIVE")), qPrintable(status));
        QVERIFY(int(choices.size()) > int(chords::Drive));
        QCOMPARE(choices[size_t(chords::Drive)].name, QStringLiteral("drive"));
        QVERIFY(choices[size_t(chords::Drive)].what.contains(QStringLiteral("rhythm guitar")));
        QVERIFY(triad.finite());
        QVERIFY2(triad.peak() < 0.96, qPrintable(QString::number(triad.peak())));
        const auto power = testkit::play(sel + "down 0.25 1 " + cell(0, chords::Power) + " p=0.60\nup 1.65 1\nend 1.95\n");
        QVERIFY(power.finite() && power.peak() < 0.96);
        const auto clean = testkit::play(selectStyle(chords::Clean) + "down 0.25 1 " + cell(0, chords::Triad) +
                                         " p=0.60\nup 1.65 1\nend 1.95\n");
        const auto nylon = testkit::play(selectStyle(chords::Nylon) + "down 0.25 1 " + cell(0, chords::Triad) +
                                         " p=0.60\nup 1.65 1\nend 1.95\n");
        // Against its neighbours over the held chord (as every Chords sound is
        // levelled); the full chords against the power chord over their first
        // half second (they are on the crunch channel, which sustains less, as
        // a crunch chord does).
        const double dPower = dbfs(power.rms(0.32, 1.55)), dClean = dbfs(clean.rms(0.32, 1.55)),
                     dNylon = dbfs(nylon.rms(0.32, 1.55));
        const double dTriadOn = dbfs(triad.rms(0.30, 0.80)), dPowerOn = dbfs(power.rms(0.30, 0.80));
        qInfo("Chords level (p=0.60): DRIVE power %.2f | CLEAN %.2f NYLON %.2f dBFS | first 0.5 s: DRIVE triad %.2f vs "
              "power %.2f",
              dPower, dClean, dNylon, dTriadOn, dPowerOn);
        QVERIFY2(dPower > -21.0 && dPower < -16.0, qPrintable(QString::number(dPower)));
        QVERIFY2(std::fabs(dPower - dClean) < 2.5, qPrintable(QString("%1 vs CLEAN %2").arg(dPower).arg(dClean)));
        QVERIFY2(std::fabs(dPower - dNylon) < 2.5, qPrintable(QString("%1 vs NYLON %2").arg(dPower).arg(dNylon)));
        QVERIFY2(std::fabs(dTriadOn - dPowerOn) < 2.5,
                 qPrintable(QString("triad %1 vs power %2").arg(dTriadOn).arg(dPowerOn)));
        // Released, it stops: the hands damp the strings and the gate shuts
        // (all that is left is the studio's room).
        QVERIFY2(power.rms(1.80, 1.95) < 0.03 * power.rms(0.32, 1.55),
                 qPrintable(QString("rings on after release: %1").arg(power.rms(1.80, 1.95))));

        testkit::reopen(sel + "end 0.25\n", 0.25, [](Session &, Session &opened, const QJsonObject &doc) {
            const QString saved = doc[QStringLiteral("parts")]
                                      .toArray()[kChordsPart]
                                      .toObject()[QStringLiteral("settings")]
                                      .toObject()[QStringLiteral("sound")]
                                      .toString();
            QCOMPARE(saved, QStringLiteral("DRIVE"));
            QVERIFY2(opened.pageStatus().contains(QStringLiteral("DRIVE")), qPrintable(opened.pageStatus()));
        });
    }

    // Two takes, hard left and right: as loud as each other, far from mono
    // (yet not out of phase), and each stroke lands a few ms apart, now one
    // side first, now the other, as two performances do.
    void doubleTrackedHardLeftAndRight() {
        const auto t = testkit::play("tempo 0 120\n" + selectDrive() + railTap(0.05, chords::Eighths, 0.35) + "down 0.20 1 " +
                                     cell(0, chords::Power) + " p=0.65\nup 4.20 1\nend 4.5\n");
        QVERIFY(t.finite());
        double ll = 0, rr = 0, lr = 0;
        for (size_t i = size_t(0.3 * kRate); i < size_t(4.1 * kRate); ++i)
            ll += double(t.left[i]) * t.left[i], rr += double(t.right[i]) * t.right[i],
                lr += double(t.left[i]) * t.right[i];
        const double corr = lr / std::sqrt(ll * rr), balance = 10.0 * std::log10(ll / rr);
        double peak = 0;
        for (size_t i = 0; i < t.left.size(); ++i)
            peak = std::max(peak, double(std::max(std::fabs(t.left[i]), std::fabs(t.right[i]))));
        // The gate's eighths at 120 BPM fall every 0.25 s.
        int matched = 0, leftFirst = 0, rightFirst = 0, human = 0;
        for (double g = 0.5; g < 4.0; g += 0.25) {
            const double d = (strokeAt(t.left, g) - strokeAt(t.right, g)) * 1000.0;
            ++matched;
            leftFirst += d < -0.5;
            rightFirst += d > 0.5;
            human += std::fabs(d) < 16.0;
        }
        (void)peak;
        qInfo("double-tracking: L/R correlation %.3f, balance %+.2f dB, %d strokes matched (L first %d, R first %d)",
              corr, balance, matched, leftFirst, rightFirst);
        QVERIFY2(corr < 0.6 && corr > -0.25, qPrintable(QString::number(corr)));
        QVERIFY2(std::fabs(balance) < 1.5, qPrintable(QString::number(balance)));
        QVERIFY2(matched >= 10, qPrintable(QString::number(matched)));
        QVERIFY(leftFirst >= 2 && rightFirst >= 2);
        QVERIFY(human == matched);
    }

    // The gate shortened: palm-muted chugs, each dying back before the next
    // and darker than the open chord; on HOLD the chord rings on.
    void aShorterGateChugsAndHoldRings() {
        const double bpm = 120.0, eighth = 30.0 / bpm;
        const auto chug = testkit::play("tempo 0 120\n" + selectDrive() + railTap(0.05, chords::Eighths, 0.3) +
                                        "down 0.20 1 " + cell(0, chords::Power) + " p=0.65\nup 4.20 1\nend 4.5\n");
        const auto open = testkit::play("tempo 0 120\n" + selectDrive() + "down 0.20 1 " + cell(0, chords::Power) +
                                        " p=0.65\nup 4.20 1\nend 4.5\n");
        QVERIFY(chug.finite() && open.finite());
        const auto m = mono(chug);
        // Each eighth on the grid: under the palm the chug dies back between
        // the strokes (legato: the palm shapes it, nothing stops it dead).
        int dipped = 0, strokes = 0;
        for (double g = 1.0; g < 4.0; g += eighth) {
            const double head = rmsOf(m, g + 0.012, g + 0.06), tail = rmsOf(m, g + 0.20, g + 0.245);
            ++strokes;
            dipped += dbfs(head) - dbfs(tail) > 10.0;
        }
        const double cChug = centroid(m, 1.504, 4096);
        const double cOpen = centroid(mono(open), 1.0, 4096);
        qInfo("chugs: %d of %d die back >10 dB before the next; centroid chug %.0f Hz vs open %.0f Hz", dipped,
              strokes, cChug, cOpen);
        QVERIFY2(dipped >= strokes - 1, qPrintable(QString::number(dipped)));
        QVERIFY2(cChug < 0.9 * cOpen, qPrintable(QString("chug %1 vs open %2").arg(cChug).arg(cOpen)));
        // HOLD: the chord rings on through the gain.
        QVERIFY2(open.rms(3.4, 4.0) > 0.4 * open.rms(0.4, 1.0),
                 qPrintable(QString("held chord dies: %1 vs %2").arg(open.rms(3.4, 4.0)).arg(open.rms(0.4, 1.0))));
    }

    // Chord changes in quick succession (new shapes, rows, released and
    // re-landed): finite, under the ceiling, nothing left ringing after.
    void rapidChordChangesStayCleanAndStop() {
        std::string s = selectDrive();
        for (int i = 0; i < 8; ++i) {
            const double t = 0.25 + 0.2 * i;
            s += "down " + std::to_string(t) + " 1 " + cell(i % 4, (i * 3) % chords::ColourCount) + " p=0.75\n";
            s += "up " + std::to_string(t + 0.16) + " 1\n";
        }
        s += "down 2.0 2 " + cell(4, chords::Power) + " p=0.7\nglide 2.2 2.6 2 " + cell(4, chords::Seventh) +
             " p=0.7\nup 2.9 2\nend 3.6\n";
        const auto t = testkit::play(s);
        QVERIFY(t.finite());
        QVERIFY2(t.peak() < 0.96, qPrintable(QString::number(t.peak())));
        QVERIFY2(t.rms(3.3, 3.6) < 0.03 * t.rms(2.0, 2.8), qPrintable(QString::number(t.rms(3.3, 3.6))));
    }

    void nanInfAndDenormalSafety() {
        const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
        drive::DriveString s;
        s.clear();
        s.pluck(nan, inf, -inf, nan, kRate, 0u);
        for (int i = 0; i < 2048; ++i)
            QVERIFY(std::isfinite(s.step()));
        s.clear();
        s.pluck(52.0f, 0.7f, 0.5f, 0.2f, kRate, 4u);
        double e = 0;
        for (int i = 0; i < 4096; ++i) {
            const float y = s.step();
            QVERIFY(std::isfinite(y));
            e += double(y) * y;
        }
        QVERIFY2(e > 1e-3, "no recovery after NaN");
        drive::DriveRig rig;
        rig.init(kRate);
        float bl[kBlock], br[kBlock], ol[kBlock] = {}, orr[kBlock] = {};
        for (int i = 0; i < kBlock; ++i)
            bl[i] = (i & 1) ? nan : inf, br[i] = -inf;
        rig.process(bl, br, ol, orr, kBlock, nan, inf, -inf);
        for (int i = 0; i < kBlock; ++i)
            QVERIFY(std::isfinite(ol[i]) && std::isfinite(orr[i]));
        // A long decay leaves no denormals in the string or the amp.
        drive::DriveNote note;
        note.init(1u);
        note.clear();
        note.strike(64.0f, 0.5f, 0.5f, 0.0f);
        rig.clear();
        int tiny = 0;
        for (int b = 0; b < int(12.0 * kRate) / kBlock; ++b) {
            for (int i = 0; i < kBlock; ++i) {
                note.step(kRate, bl[i], br[i]);
                ol[i] = orr[i] = 0.0f;
            }
            rig.process(bl, br, ol, orr, kBlock, 0.5f, 0.8f, 1.0f);
            for (int i = 0; i < kBlock; ++i)
                for (float v : {bl[i], br[i], ol[i], orr[i]})
                    tiny += v != 0.0f && std::fabs(v) < 1e-30f;
        }
        QCOMPARE(tiny, 0);
        QVERIFY(!note.active());
    }

    // The cost of a DRIVE chord: five strings, each played by both takes,
    // and the rig's two oversampled amps, strummed on eighths.
    void cpuBudgetPerVoice() {
        TENFOLD_TIMED();
        drive::DriveNote notes[5];
        for (int k = 0; k < 5; ++k) {
            notes[k].init(uint32_t(k + 1));
            notes[k].clear();
        }
        drive::DriveRig rig;
        rig.init(kRate);
        const float midi[5] = {45, 52, 57, 60, 64};
        float bl[kBlock], br[kBlock], ol[kBlock], orr[kBlock];
        const double seconds = 4.0;
        const int blocks = int(seconds * kRate) / kBlock;
        double stringsS = 0;
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b) {
            if (b % 375 == 0)
                for (int k = 0; k < 5; ++k) {
                    notes[k].setLags(0, 300);
                    notes[k].strike(midi[k], 0.8f, 0.6f, (b / 375) % 2 ? 0.8f : 0.0f);
                }
            const auto s0 = std::chrono::steady_clock::now();
            for (int i = 0; i < kBlock; ++i) {
                bl[i] = br[i] = 0.0f;
                for (auto &n : notes) {
                    float a, c;
                    n.step(kRate, a, c);
                    bl[i] += a;
                    br[i] += c;
                }
                ol[i] = orr[i] = 0.0f;
            }
            stringsS += std::chrono::duration<double>(std::chrono::steady_clock::now() - s0).count();
            rig.process(bl, br, ol, orr, kBlock, 0.5f, 0.8f, 1.0f);
        }
        const double total = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        const double pct = 100.0 * total / seconds, perString = 100.0 * stringsS / seconds / 10.0;
        const double rigPct = 100.0 * (total - stringsS) / seconds;
        qInfo("CPU (%% of real time, one core): DRIVE chord (5 strings x 2 takes + rig) %.2f%% | per string-take %.3f%% "
              "| rig (2 amps, 4x oversampled) %.2f%%",
              pct, perString, rigPct);
        QVERIFY2(pct < 12.0, qPrintable(QString("DRIVE CPU too high: %1%").arg(pct)));
    }
};

TESTKIT_REGISTER(DriveTests)

#include "drive_tests.moc"
