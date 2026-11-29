// The Yamaha DX7 (dx7.h) and its two sounds: the Chords page's FM EP
// (ROM1A E.PIANO 1, algorithm 5) and the Bass page's FM (ROM1A BASS 1,
// algorithm 16). The engine against the DX7's own arithmetic: the voice
// data as the ROM has it, exponential rate/level envelopes timed as MSFA
// measured them, keyboard rate scaling, velocity as modulation index, the
// detuned carriers' chorus, operator feedback, the 12-bit floating DAC;
// pitch, levels, re-trigger hygiene, NaN/denormal safety, the pages'
// articulations, saved indices and the CPU a voice costs.

#include <QJsonArray>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

#include "bass.h"
#include "chords.h"
#include "dx7.h"
#include "offline.h"
#include "parts.h"
#include "testkit.h"

using namespace tf;

namespace {

constexpr float kRate = 48000.0f;

template <typename... A>
QString qfmt(const char *f, A... a) {
    char buf[512];
    std::snprintf(buf, sizeof buf, f, a...);
    return QString::fromUtf8(buf);
}

// One voice: struck at t = 0, its key let go at release (seconds).
std::vector<float> strike(const dx7::Patch &p, float midi, float vel, double seconds, double release = 1e9,
                          float bri = 0.0f, uint32_t seed = 7u) {
    dx7::Voice v;
    v.init(kRate, seed);
    v.noteOn(p, midi, vel, bri);
    std::vector<float> x(size_t(seconds * kRate));
    const size_t off = size_t(release * kRate);
    for (size_t i = 0; i < x.size(); ++i) {
        if (i == off)
            v.keyOff();
        x[i] = v.step();
    }
    return x;
}

double rmsDb(const std::vector<float> &x, double a, double b) {
    const size_t i0 = size_t(a * kRate), i1 = std::min(x.size(), size_t(b * kRate));
    double s = 0;
    for (size_t i = i0; i < i1; ++i)
        s += double(x[i]) * x[i];
    return 10.0 * std::log10(s / double(std::max<size_t>(1, i1 - i0)) + 1e-30);
}

// Hann-windowed power at hz over [a, a + len) seconds, dB.
double powerAt(const std::vector<float> &x, double a, double len, double hz) {
    const size_t i0 = size_t(a * kRate), n = size_t(len * kRate);
    double re = 0, im = 0;
    const double w = 2.0 * M_PI * hz / kRate;
    for (size_t i = 0; i < n && i0 + i < x.size(); ++i) {
        const double h = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(n));
        re += h * x[i0 + i] * std::cos(w * double(i));
        im += h * x[i0 + i] * std::sin(w * double(i));
    }
    return 10.0 * std::log10((re * re + im * im) / (double(n) * double(n)) + 1e-30);
}

// The strongest frequency within ±cents of hz.
double peakHz(const std::vector<float> &x, double a, double len, double hz, double cents = 60) {
    double best = hz, top = -1e9;
    for (double c = -cents; c <= cents; c += 0.5) {
        const double f = hz * std::exp2(c / 1200.0);
        const double p = powerAt(x, a, len, f);
        if (p > top)
            top = p, best = f;
    }
    return best;
}

double cents(double a, double b) { return 1200.0 * std::log2(a / b); }

// The power-weighted centre of what lies within ±30 cents of hz, in cents:
// the pitch an ear takes from detuned partials beating.
double centreCents(const std::vector<float> &x, double a, double len, double hz) {
    double num = 0, den = 0;
    for (double c = -30; c <= 30; c += 0.5) {
        const double p = std::pow(10.0, powerAt(x, a, len, hz * std::exp2(c / 1200.0)) / 10.0);
        num += p * c;
        den += p;
    }
    return num / den;
}

// Energy between lo and hi (sum of DFT bins of a 4096-sample frame from a), dB.
double bandDb(const std::vector<float> &x, double a, double lo, double hi) {
    double s = 0;
    for (double f = lo; f <= hi; f += kRate / 4096.0)
        s += std::pow(10.0, powerAt(x, a, 4096.0 / kRate, f) / 10.0);
    return 10.0 * std::log10(s + 1e-30);
}

std::vector<float> mono(const testkit::Take &t) {
    std::vector<float> m(t.left.size());
    for (size_t i = 0; i < m.size(); ++i)
        m[i] = 0.5f * (t.left[i] + t.right[i]);
    return m;
}

// Third difference: a click is a jump in the curvature of the wave.
double maxD3(const std::vector<float> &x, double a, double b) {
    const size_t i0 = size_t(a * kRate), i1 = std::min(x.size(), size_t(b * kRate));
    double m = 0;
    for (size_t i = i0; i + 3 < i1; ++i)
        m = std::max(m, std::fabs(double(x[i + 3]) - 3.0 * x[i + 2] + 3.0 * x[i + 1] - x[i]));
    return m;
}

std::string chordCell(int col, int row) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.4f %.4f", (double(col) + 0.5) / 7.0, (double(row) + 0.5) * (0.8 / 5.0));
    return buf;
}

// The Chords page on FM EP: round from PAD, back past the sounds after it.
std::string onFmEp() { std::string s = "page 0 3\n"; for (int k = 0; k < chords::StyleCount - int(chords::FmEp); ++k) s += "key " + std::to_string(0.005 + 0.004 * k) + " Left\n"; return s; }
// The Chords page on KEYS (the Rhodes-ish electric piano), for comparison.
std::string onKeys() {
    std::string s = "page 0 3\n";
    for (int k = 0; k < int(chords::Keys); ++k)
        s += "key 0.0" + std::to_string(2 + k) + " Right\n";
    return s;
}
// The Bass page on FM: round from SUB.
std::string onFmBass() { return "page 0 2\nkey 0.05 Q\nkey 0.10 Left\n"; }

} // namespace

class Dx7Tests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("alone", "aVoiceCostsLittle")
    Q_CLASSINFO("dev", "theVoiceDataIsTheRoms itStaysFiniteWithoutDenormalsAndSleeps "
                       "chordsFmEpPlaysInTuneAtItsNeighboursLevel bassFmSlapsHarderAndStopsWhenLetGo "
                       "savedSoundsKeepTheirPlaces")

private slots:
    // --- the voice data -------------------------------------------------

    void theVoiceDataIsTheRoms() {
        const dx7::Patch &ep = dx7::ePiano1();
        QCOMPARE(ep.algorithm, 5);
        QCOMPARE(ep.feedback, 6);
        QVERIFY(!ep.keySync);
        // The tine: OP2 at 14:1 over OP1, the most velocity-sensitive.
        QCOMPARE(int(ep.op[1].coarse), 14);
        QCOMPARE(int(ep.op[1].vel), 7);
        QCOMPARE(int(ep.op[1].out), 58);
        // The chorus: carriers OP1 +3, OP3 0, OP5 -7.
        QCOMPARE(int(ep.op[0].det), 3);
        QCOMPARE(int(ep.op[2].det), 0);
        QCOMPARE(int(ep.op[4].det), -7);
        for (int k = 0; k < 6; ++k)
            QCOMPARE(dx7::isCarrier(5, k), k % 2 == 0);
        const dx7::Patch &b = dx7::bass1();
        QCOMPARE(b.algorithm, 16);
        QCOMPARE(b.feedback, 7);
        QVERIFY(b.keySync);
        QCOMPARE(int(b.op[3].coarse), 5);
        QCOMPARE(int(b.op[5].coarse), 9);
        for (int k = 0; k < 6; ++k)
            QCOMPARE(dx7::isCarrier(16, k), k == 0);
        // Every algorithm has at least one carrier, and exactly one
        // operator with feedback.
        for (int a = 1; a <= 32; ++a) {
            int carriers = 0, fb = 0;
            for (int j = 0; j < 6; ++j) {
                carriers += (dx7::algorithm(a)[j] & 7) == 4;
                fb += (dx7::algorithm(a)[j] & 0xc0) == 0xc0;
            }
            QVERIFY2(carriers >= 1 && fb == 1, qPrintable(qfmt("algorithm %d: %d carriers, %d fb", a, carriers, fb)));
        }
        // The DX7's own scalings (MSFA): level 99 is 127 on the chip's
        // scale, 19 and under bend down a table; velocity 127 at
        // sensitivity 7 is +7 steps (5.25 dB), velocity 20 is -42.
        QCOMPARE(dx7::scaleOutLevel(99), 127);
        QCOMPARE(dx7::scaleOutLevel(19), 46);
        QCOMPARE(dx7::scaleVelocity(127, 7), 224);
        QCOMPARE(dx7::scaleVelocity(20, 7), -1344);
        QCOMPARE(dx7::scaleRate(60, 3), 4);
    }

    // --- envelopes ------------------------------------------------------

    void envelopesAreTheDx7s() {
        // A held E.PIANO 1 C4: OP1 falls 18 dB to L2 at rate 25 and then on
        // to nothing at the same rate, both straight lines in dB at the
        // chip's rate (qrate 16 + 4 of keyboard rate scaling: 8.1 dB/s);
        // OP3's rate 20 falls at 4.1 dB/s.
        dx7::Voice v;
        v.init(kRate, 3);
        v.noteOn(dx7::ePiano1(), 60, 100.0f / 127.0f);
        std::vector<double> op1, op3;
        for (int i = 0; i < int(6.0f * kRate); ++i) {
            v.step();
            if (i % int(0.5f * kRate) == 0) {
                op1.push_back(20.0 * std::log10(v.opGain(0) + 1e-12));
                op3.push_back(20.0 * std::log10(v.opGain(2) + 1e-12));
            }
        }
        const double r1 = (op1[4] - op1[10]) / 3.0, r3 = (op3[4] - op3[10]) / 3.0;
        const double r1b = (op1[1] - op1[4]) / 1.5;
        qInfo("E.PIANO 1 C4 decay: OP1 %.2f / %.2f dB/s, OP3 %.2f dB/s", r1b, r1, r3);
        QVERIFY2(std::fabs(r1 - 8.1) < 0.8, qPrintable(qfmt("OP1 %.2f dB/s", r1)));
        QVERIFY2(std::fabs(r1b - 8.1) < 0.8, qPrintable(qfmt("OP1 stage 2 %.2f dB/s", r1b)));
        QVERIFY2(std::fabs(r3 - 4.1) < 0.5, qPrintable(qfmt("OP3 %.2f dB/s", r3)));

        // The attack (rate 95-96) jumps to about -50 dB of its target and
        // closes exponentially: full level in under 3 ms.
        const auto x = strike(dx7::ePiano1(), 60, 0.8f, 0.05);
        double peak = 0;
        size_t at = 0;
        for (size_t i = 0; i < size_t(0.02 * kRate); ++i)
            if (std::fabs(x[i]) > peak)
                peak = std::fabs(x[i]), at = i;
        double early = 0;
        for (size_t i = 0; i < size_t(0.003 * kRate); ++i)
            early = std::max(early, double(std::fabs(x[i])));
        QVERIFY2(early > 0.5 * peak, qPrintable(qfmt("3 ms %.3f of %.3f (peak at %.1f ms)", early, peak, at / 48.0)));

        // Keyboard rate scaling: two octaves up, everything decays faster.
        const auto lo = strike(dx7::ePiano1(), 48, 0.8f, 4.0), hi = strike(dx7::ePiano1(), 84, 0.8f, 4.0);
        const double dLo = rmsDb(lo, 0.3, 0.6) - rmsDb(lo, 3.3, 3.6), dHi = rmsDb(hi, 0.3, 0.6) - rmsDb(hi, 3.3, 3.6);
        qInfo("3 s decay: C3 %.1f dB, C6 %.1f dB", dLo, dHi);
        QVERIFY2(dHi > dLo * 1.4, qPrintable(qfmt("C3 %.1f dB, C6 %.1f dB", dLo, dHi)));

        // Let go, the release rates (50-78) take it away fast; held, it
        // rings for many seconds (sustain levels 0, rates 20-35).
        const auto held = strike(dx7::ePiano1(), 60, 0.8f, 2.6);
        const auto let = strike(dx7::ePiano1(), 60, 0.8f, 2.6, 1.0);
        const double heldDb = rmsDb(held, 2.0, 2.5), letDb = rmsDb(let, 2.0, 2.5);
        qInfo("held %.1f dB, let go at 1 s: %.1f dB", heldDb, letDb);
        QVERIFY2(heldDb > rmsDb(held, 0.1, 0.4) - 30.0, "a held E.PIANO 1 rings on");
        QVERIFY2(letDb < heldDb - 50.0, qPrintable(qfmt("released %.1f vs held %.1f dB", letDb, heldDb)));
    }

    // --- velocity, the modulation index ---------------------------------

    void velocityIsTheModulationIndex() {
        // E.PIANO 1 at A3: the tine's sidebands (13f and 15f around the
        // 14:1 modulator) and the bark come up steeply with velocity (OP2
        // sensitivity 7: 37 dB from 20 to 127), while the carriers'
        // sensitivity 2 lets loudness grow only a little.
        const float midi = 57;
        const double f0 = midiToHz(midi);
        double tine[3], loud[3], low[3];
        const float vels[3] = {20.0f / 127, 64.0f / 127, 1.0f};
        for (int k = 0; k < 3; ++k) {
            const auto x = strike(dx7::ePiano1(), midi, vels[k], 0.4);
            tine[k] = bandDb(x, 0.005, 12.5 * f0, 15.5 * f0);
            low[k] = bandDb(x, 0.005, 0.5 * f0, 1.5 * f0);
            loud[k] = rmsDb(x, 0.0, 0.3);
        }
        qInfo("A3 tine band %.1f / %.1f / %.1f dB, fundamental %.1f / %.1f / %.1f, rms %.1f / %.1f / %.1f", tine[0],
              tine[1], tine[2], low[0], low[1], low[2], loud[0], loud[1], loud[2]);
        QVERIFY2(tine[1] > tine[0] + 8 && tine[2] > tine[1] + 8, "the tine rings out with velocity");
        QVERIFY2((tine[2] - low[2]) > (tine[0] - low[0]) + 20, "relative to the note, the bell comes up 20 dB+");
        QVERIFY2(loud[2] - loud[0] > 3 && loud[2] - loud[0] < 16, "loudness rises a little, not as the index");

        // The tine is gone in a fraction of a second; the body rings on.
        const auto x = strike(dx7::ePiano1(), midi, 1.0f, 1.5);
        const double t0 = bandDb(x, 0.005, 12.5 * f0, 15.5 * f0) - bandDb(x, 0.005, 0.5 * f0, 1.5 * f0);
        const double t1 = bandDb(x, 1.0, 12.5 * f0, 15.5 * f0) - bandDb(x, 1.0, 0.5 * f0, 1.5 * f0);
        qInfo("tine relative to the note: %.1f dB at the strike, %.1f dB a second on", t0, t1);
        QVERIFY2(t1 < t0 - 15, qPrintable(qfmt("%.1f -> %.1f dB", t0, t1)));

        // Brilliance turns the modulators: brighter up, darker down.
        const auto dark = strike(dx7::ePiano1(), midi, 0.7f, 0.4, 1e9, -1.0f);
        const auto bright = strike(dx7::ePiano1(), midi, 0.7f, 0.4, 1e9, 1.0f);
        QVERIFY(bandDb(bright, 0.01, 4 * f0, 16 * f0) > bandDb(dark, 0.01, 4 * f0, 16 * f0) + 10);
    }

    // --- pitch ------------------------------------------------------------

    void everyNoteIsInTune() {
        // The detuned carriers straddle the note: OP1 +3 steps, OP3 0, OP5
        // -7 (a step is about a cent at C4 and nearly two at E2, the curve
        // measured from a DX7), the master tune 4 cents up so their
        // beating centres on the note. The fundamental's
        // power-weighted centre, the pitch an ear takes from three sines
        // beating, is within 4 cents of the note across the keyboard, and
        // its strongest peak no further than the carriers' spread.
        for (int midi : {40, 48, 55, 60, 67, 72, 79, 86}) {
            const auto x = strike(dx7::ePiano1(), float(midi), 0.6f, 2.4);
            const double hz = midiToHz(midi);
            const double lf = std::log2(hz);
            const double step = 1200.0 * 0.0209 * std::exp(-0.396 * lf) / 7.0 * lf;
            double num = 0, den = 0;
            for (double c = -30; c <= 30; c += 0.5) {
                const double p = std::pow(10.0, powerAt(x, 0.2, 2.1, hz * std::exp2(c / 1200.0)) / 10.0);
                num += p * c;
                den += p;
            }
            const double centre = num / den;
            const double peak = cents(peakHz(x, 0.2, 2.1, hz), hz);
            const QString what =
                qfmt("E.PIANO 1 MIDI %d: centre %+.1f c, peak %+.1f c (a detune step %.2f c)", midi, centre, peak, step);
            qInfo("%s", qPrintable(what));
            QVERIFY2(std::fabs(centre) < 4.0, qPrintable(what));
            QVERIFY2(peak > -7.0 * step + 4.0 - 1.5 && peak < 3.0 * step + 4.0 + 1.5, qPrintable(what));
        }
        // The bass sounds the note asked of it (its key an octave above,
        // the 0.5 ratio) from E1 to G3.
        for (float hz : {41.2f, 55.0f, 73.4f, 110.0f, 196.0f}) {
            dx7::Bass b;
            b.init(kRate, 5);
            b.pluck(hz, 0.7f, 0.0f);
            std::vector<float> x(size_t(2.6 * kRate), 0.0f);
            b.render(x.data(), int(x.size()));
            const double c = cents(peakHz(x, 0.3, 2.2, hz), hz);
            const double f1 = powerAt(x, 0.3, 2.2, hz), sub = powerAt(x, 0.3, 2.2, hz * 0.5);
            QVERIFY2(std::fabs(c) < 4.0, qPrintable(qfmt("BASS 1 %.1f Hz: %+.1f cents", hz, c)));
            QVERIFY2(f1 > sub + 20, qPrintable(qfmt("BASS 1 %.1f Hz: nothing under the note (%.1f / %.1f)", hz, f1, sub)));
        }
    }

    // --- the chorus and the feedback -------------------------------------

    void theDetunedCarriersChorus() {
        // E.PIANO 1 held: the three carriers a few cents apart beat, so the
        // fundamental's level swells and sinks slowly. With the detune taken
        // out the same voice only decays.
        dx7::Patch flat = dx7::ePiano1();
        for (auto &o : flat.op)
            o.det = 0;
        auto wobble = [](const std::vector<float> &x) {
            // The fundamental's level every 50 ms from 1 to 5 s, its line
            // (the decay) taken out: what is left is the beating.
            std::vector<double> d;
            for (double t = 1.0; t < 5.0; t += 0.05)
                d.push_back(rmsDb(x, t, t + 0.05));
            const double n = double(d.size());
            double sx = 0, sy = 0, sxx = 0, sxy = 0;
            for (size_t i = 0; i < d.size(); ++i)
                sx += double(i), sy += d[i], sxx += double(i * i), sxy += double(i) * d[i];
            const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx), icpt = (sy - slope * sx) / n;
            double r = 0;
            for (size_t i = 0; i < d.size(); ++i)
                r += std::pow(d[i] - (icpt + slope * double(i)), 2);
            return std::sqrt(r / n);
        };
        const double with = wobble(strike(dx7::ePiano1(), 55, 0.5f, 5.2));
        const double without = wobble(strike(flat, 55, 0.5f, 5.2));
        qInfo("level wobble about the decay: detuned %.2f dB, in unison %.2f dB", with, without);
        QVERIFY2(with > 1.0 && with > 3.0 * without, qPrintable(qfmt("%.2f vs %.2f dB", with, without)));

        // Feedback 6 on OP6 adds harmonics to its stack: with it off, the
        // voice is measurably plainer.
        dx7::Patch nofb = dx7::ePiano1();
        nofb.feedback = 0;
        const double f0 = midiToHz(48);
        const auto a = strike(dx7::ePiano1(), 48, 0.8f, 0.3), b = strike(nofb, 48, 0.8f, 0.3);
        const double ha = bandDb(a, 0.02, 2.5 * f0, 8.5 * f0) - bandDb(a, 0.02, 0.5 * f0, 1.5 * f0);
        const double hb = bandDb(b, 0.02, 2.5 * f0, 8.5 * f0) - bandDb(b, 0.02, 0.5 * f0, 1.5 * f0);
        QVERIFY2(std::fabs(ha - hb) > 1.0, qPrintable(qfmt("upper share %.1f dB with feedback, %.1f without", ha, hb)));
    }

    // --- the DAC ------------------------------------------------------------

    void theDacIsTwelveBitsFloating() {
        // Sign + 11 bits, then a scaler of 1, 1/2, 1/4, 1/8: the step is
        // 1/2048 over half scale and 1/16384 under an eighth.
        QCOMPARE(dx7::dacQuantize(0.0f), 0.0f);
        QCOMPARE(dx7::dacQuantize(0.7f + 0.3f / 2048.0f), std::floor(0.7f * 2048.0f + 0.5f) / 2048.0f);
        QCOMPARE(dx7::dacQuantize(0.01f + 0.4f / 16384.0f), std::floor(0.01f * 16384.0f + 0.5f) / 16384.0f);
        QVERIFY(dx7::dacQuantize(5.0f) < 1.0f && dx7::dacQuantize(-5.0f) > -1.0f);
        // So its error rides on the level over the top 18 dB, about 66 dB
        // under the signal; below an eighth it is a fixed fine floor.
        for (float a : {0.9f, 0.45f, 0.2f, 0.1f}) {
            double e = 0, s = 0;
            for (int i = 0; i < 48000; ++i) {
                const float x = a * std::sin(0.0371f * float(i));
                const float q = dx7::dacQuantize(x);
                e += double(q - x) * (q - x);
                s += double(x) * x;
            }
            const double snr = 10.0 * std::log10(s / e);
            QVERIFY2(snr > 62.0 && snr < 80.0, qPrintable(qfmt("amplitude %.2f: SNR %.1f dB", a, snr)));
        }
        {
            double e = 0;
            for (int i = 0; i < 48000; ++i) {
                const float x = 0.01f * std::sin(0.0371f * float(i));
                e += double(dx7::dacQuantize(x) - x) * (dx7::dacQuantize(x) - x);
            }
            const double floorDb = 10.0 * std::log10(e / 48000.0);
            QVERIFY2(floorDb < -93.0 && floorDb > -100.0, qPrintable(qfmt("quiet floor %.1f dBFS", floorDb)));
        }
    }

    // --- hygiene ------------------------------------------------------------

    void itStaysFiniteWithoutDenormalsAndSleeps() {
        for (float rate : {44100.0f, 48000.0f, 96000.0f}) {
            dx7::Voice v;
            v.init(rate, 11);
            dx7::Bass b;
            b.init(rate, 12);
            Rng rng(77u);
            double peak = 0;
            int odd = 0;
            for (int i = 0; i < int(4.0f * rate); ++i) {
                if (i % 4801 == 0) {
                    v.noteOn(dx7::ePiano1(), 24.0f + 84.0f * rng.unit(), rng.unit(), 2.0f * rng.unit() - 1.0f);
                    b.pluck(30.0f + 300.0f * rng.unit(), rng.unit(), 2.0f * rng.unit() - 1.0f);
                }
                if (i % 3331 == 0) {
                    v.setPitch(24.0f + 84.0f * rng.unit());
                    b.setPitch(30.0f + 300.0f * rng.unit());
                }
                if (i % 7001 == 0) {
                    v.keyOff();
                    b.keyOff();
                }
                const float x = v.step();
                float y = 0;
                b.render(&y, 1);
                for (float z : {x, y}) {
                    QVERIFY(std::isfinite(z));
                    peak = std::max(peak, double(std::fabs(z)));
                    if (z != 0.0f && std::fabs(z) < 1e-30f)
                        ++odd;
                }
            }
            QVERIFY2(peak < 2.0, qPrintable(qfmt("peak %.3f", peak)));
            QCOMPARE(odd, 0);
            // Let go, both fall silent and stop costing anything.
            v.keyOff();
            b.keyOff();
            for (int i = 0; i < int(3.0f * rate); ++i) {
                v.step();
                float y = 0;
                b.render(&y, 1);
            }
            QVERIFY(!v.active());
            QVERIFY(!b.active());
        }
    }

    void aKeyStruckAgainDoesNotClick() {
        // A ringing note struck again climbs from where its envelopes are,
        // as the chip's do: the re-strike is no sharper than the first
        // strike from silence. (The bass's key sync only restarts the
        // phases of a voice that is quiet.)
        dx7::Voice v;
        v.init(kRate, 9);
        std::vector<float> x;
        for (int k = 0; k < 6; ++k) {
            v.noteOn(dx7::ePiano1(), 60, 0.9f);
            for (int i = 0; i < int(0.25f * kRate); ++i)
                x.push_back(v.step());
        }
        const double first = maxD3(x, 0.0, 0.01);
        double again = 0;
        for (int k = 1; k < 6; ++k)
            again = std::max(again, maxD3(x, 0.25 * k - 0.002, 0.25 * k + 0.01));
        qInfo("E.PIANO 1 d3: first strike %.4f, struck again %.4f", first, again);
        QVERIFY2(again <= first * 1.25, qPrintable(qfmt("%.4f vs %.4f", again, first)));

        dx7::Bass b;
        b.init(kRate, 4);
        std::vector<float> y(size_t(1.6 * kRate), 0.0f);
        for (int k = 0; k < 8; ++k) {
            b.pluck(55.0f, 0.95f, 0.0f);
            b.render(y.data() + size_t(0.2 * k * kRate), int(0.2 * kRate));
        }
        const double bFirst = maxD3(y, 0.0, 0.01);
        double bAgain = 0;
        for (int k = 1; k < 8; ++k)
            bAgain = std::max(bAgain, maxD3(y, 0.2 * k - 0.002, 0.2 * k + 0.01));
        qInfo("BASS 1 d3: first %.4f, again %.4f", bFirst, bAgain);
        QVERIFY2(bAgain <= bFirst * 1.25, qPrintable(qfmt("%.4f vs %.4f", bAgain, bFirst)));
    }

    void aFastBassLineStartsEveryNoteFresh() {
        // Sixteenths at 104 BPM, each held 90% of its step: every note gets a
        // voice that has finished, so key sync starts it from phase zero and
        // silence and its attack (the punch) is the same every time, as on a
        // DX7 whose voice rotation hands a mono line a finished voice.
        dx7::Bass b;
        b.init(kRate, 21);
        const int step = int(0.144 * kRate), held = int(0.9 * 0.144 * kRate), look = int(0.006 * kRate);
        std::vector<float> y(size_t(12 * step), 0.0f);
        int fresh = 0;
        for (int k = 0; k < 12; ++k) {
            b.pluck(55.0f, 0.95f, 0.0f);
            // (A fresh voice: its carrier's envelope starts from nothing.)
            fresh += b.voice().opGain(0) == 0.0f;
            b.render(y.data() + k * step, held);
            b.keyOff();
            b.render(y.data() + k * step + held, step - held);
        }
        auto corr = [&](int a, int c) {
            double sab = 0, saa = 0, sbb = 0;
            for (int i = 0; i < look; ++i) {
                sab += double(y[size_t(a + i)]) * y[size_t(c + i)];
                saa += double(y[size_t(a + i)]) * y[size_t(a + i)];
                sbb += double(y[size_t(c + i)]) * y[size_t(c + i)];
            }
            return sab / std::sqrt(saa * sbb + 1e-30);
        };
        double worst = 1;
        for (int k = 1; k < 12; ++k)
            worst = std::min(worst, corr(0, k * step));
        qInfo("BASS 1 sixteenths: %d of 12 notes on a fresh voice; the least alike attack correlates %.3f with "
              "the first (the last note's release still under it)", fresh, worst);
        QCOMPARE(fresh, 12);
        QVERIFY2(worst > 0.93, qPrintable(qfmt("%.3f", worst)));
    }

    // --- the Chords page: FM EP --------------------------------------------

    void chordsFmEpPlaysInTuneAtItsNeighboursLevel() {
        const std::string hold = "down 0.3 1 " + chordCell(0, chords::Triad) + " p=0.6\nup 3.3 1\nend 4.5\n";
        const auto ep = testkit::play(onFmEp() + hold);
        const auto keys = testkit::play(onKeys() + hold);
        QVERIFY(ep.error.empty() && keys.error.empty());
        QVERIFY(ep.finite());
        QVERIFY2(ep.peak() < 0.98, qPrintable(QString::number(ep.peak())));
        const double epDb = 20 * std::log10(ep.rms(0.4, 3.2)), keysDb = 20 * std::log10(keys.rms(0.4, 3.2));
        qInfo("held A minor: FM EP %.1f dB, KEYS %.1f dB", epDb, keysDb);
        QVERIFY2(std::fabs(epDb - keysDb) < 3.0, qPrintable(qfmt("FM EP %.1f vs KEYS %.1f dB", epDb, keysDb)));
        // Let go, the DX7's release: gone within half a second.
        QVERIFY2(20 * std::log10(ep.rms(3.8, 4.4) + 1e-9) < epDb - 40, "let go, the chord stops");
        // In tune: its A (the chord's root, A3 or A4) sits on the note.
        const auto m = mono(ep);
        double best = -1e9, at = 0;
        for (double hz : {220.0, 440.0}) {
            const double p = powerAt(m, 0.8, 1.5, hz);
            if (p > best)
                best = p, at = hz;
        }
        const double c = centreCents(m, 0.4, 2.6, at);
        QVERIFY2(std::fabs(c) < 4.0, qPrintable(qfmt("A at %+.1f cents", c)));
    }

    void chordsFmEpBarksWhenStruckHard() {
        // Soft, a round sine-like tone; hard, the bark and the bell: far
        // more above 2 kHz at the strike.
        auto take = [](float p) {
            return mono(testkit::play(onFmEp() + "down 0.3 1 " + chordCell(0, chords::Triad) +
                                      qfmt(" p=%.2f\nup 2.3 1\nend 2.6\n", double(p)).toStdString()));
        };
        const auto soft = take(0.1f), hard = take(1.0f);
        const double s = bandDb(soft, 0.31, 2000, 8000) - bandDb(soft, 0.31, 100, 700);
        const double h = bandDb(hard, 0.31, 2000, 8000) - bandDb(hard, 0.31, 100, 700);
        qInfo("FM EP 2-8 kHz relative to the body: soft %.1f dB, hard %.1f dB", s, h);
        QVERIFY2(h > s + 12, qPrintable(qfmt("soft %.1f, hard %.1f", s, h)));
        // Nothing harsh far above: the DX7's output filter.
        QVERIFY(bandDb(hard, 0.31, 14000, 20000) < bandDb(hard, 0.31, 100, 700) - 40);
    }

    void chordsFmEpRevoicesAndGatesWithoutClicks() {
        // Sliding to other chords strikes the new keys from where the old
        // ones ring; a gate strikes and lets go on its hits. Neither clicks
        // harder than the chord's own first strike.
        const auto t = testkit::play(onFmEp() + "down 0.30 1 " + chordCell(0, chords::Seventh) +
                                     " p=0.8\nmove 1.30 1 " + chordCell(3, chords::Triad) + " p=0.8\nmove 2.30 1 " +
                                     chordCell(4, chords::Seventh) + " p=0.8\nup 3.3 1\nend 4.0\n");
        QVERIFY(t.error.empty() && t.finite());
        const auto m = mono(t);
        const double first = maxD3(m, 0.29, 0.36);
        const double moved = std::max(maxD3(m, 1.28, 1.40), maxD3(m, 2.28, 2.40));
        const double lift = maxD3(m, 3.28, 3.9);
        qInfo("FM EP d3: first %.4f, revoiced %.4f, let go %.4f", first, moved, lift);
        QVERIFY2(moved <= first * 1.5, qPrintable(qfmt("revoice %.4f vs first %.4f", moved, first)));
        QVERIFY2(lift <= first * 0.5, qPrintable(qfmt("release %.4f vs first %.4f", lift, first)));
        // On a gate (Shift+→: the next pattern) it plays: louder on the hits.
        const auto g = testkit::play(onFmEp() + "key 0.05 Shift+Right\nkey 0.06 Shift+Right\ndown 0.3 1 " +
                                     chordCell(0, chords::Triad) + " p=0.7\nup 4.3 1\nend 4.6\n");
        QVERIFY(g.error.empty() && g.finite() && g.peak() < 0.98);
        QVERIFY(g.rms(0.4, 4.2) > 0.01);
    }

    // --- the Bass page: FM ---------------------------------------------------

    void bassFmSlapsHarderAndStopsWhenLetGo() {
        auto take = [](float p) {
            return mono(testkit::play(onFmBass() + qfmt("down 0.4 1 0.0417 0.40 p=%.2f\nup 1.4 1\nend 1.9\n", double(p))
                                                       .toStdString()));
        };
        const auto soft = take(0.25f), hard = take(1.0f);
        const double s = bandDb(soft, 0.405, 1000, 5000) - bandDb(soft, 0.405, 40, 300);
        const double h = bandDb(hard, 0.405, 1000, 5000) - bandDb(hard, 0.405, 40, 300);
        qInfo("FM bass 1-5 kHz relative to the low end at the pluck: soft %.1f dB, hard %.1f dB", s, h);
        QVERIFY2(h > s + 8, qPrintable(qfmt("soft %.1f, hard %.1f", s, h)));
        // The slap's clank is short: a quarter second on, it has mellowed.
        const double later = bandDb(hard, 0.75, 1000, 5000) - bandDb(hard, 0.75, 40, 300);
        QVERIFY2(later < h - 6, qPrintable(qfmt("%.1f -> %.1f dB", h, later)));
        // Held, it sustains (OP1's level 3 is 32); let go, it stops dead.
        QVERIFY2(rmsDb(hard, 1.1, 1.35) > rmsDb(hard, 0.45, 0.7) - 12, "held, it sustains");
        QVERIFY2(rmsDb(hard, 1.55, 1.85) < rmsDb(hard, 1.1, 1.35) - 45, "let go, it stops");
    }

    void bassFmFingeredLegatoDoesNotRestrike() {
        // A second finger landing on another note while the first holds:
        // the DX7 in mono, fingered: the pitch moves, the clank does not
        // come again. Struck separately, it does.
        const std::string legato = onFmBass() + "down 0.4 1 0.0417 0.40 p=0.95\ndown 0.9 2 0.2917 0.40 p=0.95\n"
                                                "up 1.4 2\nup 1.45 1\nend 1.8\n";
        const std::string apart = onFmBass() + "down 0.4 1 0.0417 0.40 p=0.95\nup 0.85 1\n"
                                               "down 0.9 2 0.2917 0.40 p=0.95\nup 1.4 2\nend 1.8\n";
        const auto l = mono(testkit::play(legato)), a = mono(testkit::play(apart));
        const double lc = bandDb(l, 0.905, 1500, 6000), ac = bandDb(a, 0.905, 1500, 6000);
        qInfo("FM bass clank at the second note: legato %.1f dB, struck %.1f dB", lc, ac);
        QVERIFY2(lc < ac - 6, qPrintable(qfmt("legato %.1f vs struck %.1f", lc, ac)));
    }

    // --- saved songs ------------------------------------------------------

    void savedSoundsKeepTheirPlaces() {
        // The new sounds went on the ends: every earlier index is where it was.
        QCOMPARE(int(chords::Clean), 19);
        QCOMPARE(int(chords::Brass), 20);
        QCOMPARE(int(chords::FmEp), 21);
        QVERIFY(int(chords::StyleCount) >= 27); // (sounds added later go on the end)
        QCOMPARE(QString::fromUtf8(chords::styleDef(chords::FmEp).name), QStringLiteral("FM EP"));
        QCOMPARE(QString::fromUtf8(chords::styleDef(chords::Brass).name), QStringLiteral("BRASS"));
        QCOMPARE(int(bass::Marimbula), 15);
        QCOMPARE(int(bass::PBass), 16);
        QCOMPARE(int(bass::FmBass), 17);
        QVERIFY(int(bass::SoundCount) >= 18); // (sounds added later go on the end)
        QCOMPARE(QString::fromUtf8(bass::recipe(bass::FmBass).name), QStringLiteral("FM"));
        QCOMPARE(QString::fromUtf8(bass::recipe(bass::PBass).name), QStringLiteral("P-BASS"));

        // FM is saved by its name and opens as itself.
        const auto take = testkit::reopen(onFmBass() + "down 0.4 1 0.2083 0.5 p=0.6\nup 1.0 1\nend 1.3\n", 0.3,
                                          [&](Session &before, Session &opened, const QJsonObject &doc) {
                                              QVERIFY2(before.pageStatus(1).contains(QLatin1String("FM")),
                                                       qPrintable(before.pageStatus(1)));
                                              const QJsonObject saved = doc[QStringLiteral("parts")]
                                                                            .toArray()[1]
                                                                            .toObject()[QStringLiteral("settings")]
                                                                            .toObject();
                                              QCOMPARE(saved[QStringLiteral("sound")].toString(), QStringLiteral("FM"));
                                              QCOMPARE(int(opened.probe(1, QStringLiteral("sound"))), int(bass::FmBass));
                                          });
        QVERIFY(take.error.empty() && take.finite());
        QVERIFY2(take.peak() < 1.0, qPrintable(QString::number(take.peak())));
        QVERIFY2(take.rms(0.4, 0.9) > 0.01, qPrintable(QString::number(take.rms(0.4, 0.9))));
    }

    // --- CPU ----------------------------------------------------------------

    void aVoiceCostsLittle() {
        TENFOLD_TIMED();
        // One DX7 voice, ringing, timed alone; then a six-note FM EP chord
        // through the studio, as a share of an 8 ms block.
        dx7::Voice v[6];
        for (int k = 0; k < 6; ++k) {
            v[k].init(kRate, uint32_t(k));
            v[k].noteOn(dx7::ePiano1(), 48.0f + 5.0f * float(k), 0.8f);
        }
        using clock = std::chrono::steady_clock;
        volatile float sink = 0;
        const int n = int(2.0f * kRate);
        const auto t0 = clock::now();
        for (int i = 0; i < n; ++i) {
            float s = 0;
            for (auto &x : v)
                s += x.step();
            sink = sink + s;
        }
        const double ns = double(std::chrono::duration_cast<std::chrono::nanoseconds>(clock::now() - t0).count());
        const double perVoice = ns / double(n) / 6.0;
        const double pct = perVoice * kRate / 1e9 * 100.0;
        qInfo("DX7 voice: %.1f ns a sample, %.3f%% of one core in real time", perVoice, pct);
        QVERIFY2(pct < 1.0, qPrintable(qfmt("%.3f%%", pct)));

        tf::ScriptPlayer player;
        std::string err;
        QVERIFY(player.load(onFmEp() + "down 0.30 1 " + chordCell(0, chords::Seventh) + " p=0.85 size=2.1\n"
                                       "down 1.10 2 " + chordCell(4, chords::Add9) + " p=0.9 size=2.1\nup 1.2 1\nend 2.0\n",
                            &err));
        tf::Studio studio(kRate);
        studio.setTimeOrigin(0);
        tf::setScriptClock(0);
        tf::Session session(&studio);
        session.setClock(&tf::scriptClock);
        float buf[384 * 2];
        double total = 0;
        int ticks = 0;
        for (int tick = 0;; ++tick) {
            const double t = tick / 125.0;
            if (t > player.end())
                break;
            session.refresh();
            player.tick(t, session);
            const auto a = clock::now();
            studio.render(buf, 384);
            if (t >= 0.4) {
                total += double(std::chrono::duration_cast<std::chrono::nanoseconds>(clock::now() - a).count());
                ++ticks;
            }
        }
        const double blockPct = total / std::max(ticks, 1) * 1e-6 / 8.0 * 100.0;
        qInfo("FM EP chords through the studio: %.2f%% of an 8 ms block", blockPct);
        QVERIFY2(blockPct < 12.0, qPrintable(qfmt("%.2f%%", blockPct)));
    }
};

TESTKIT_REGISTER(Dx7Tests)

#include "dx7_tests.moc"
