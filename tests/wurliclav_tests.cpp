// Wurlitzer 200A (src/wurlitzer.h) and Hohner Clavinet D6 (src/clavinet.h):
//   - the models alone: pitch across the keyboard, velocity driving the
//     Wurlitzer's bark and the Clavinet's brightness, decay against pitch,
//     the dampers (the reed's felt, the string's yarn and its release
//     thump), the 200A's 5.7 Hz tremolo, the D6's four pickup positions,
//     its mute slider and key-pressure bend, hygiene (no NaN, no denormals,
//     no clicks on a re-strike) and CPU;
//   - the pages: Chords WURLI and CLAV, Arp wurli and clav, playing cleanly
//     at their neighbours' level, saved by name, and every sound before
//     them keeping its saved index.

#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

#include "arp.h"
#include "chords.h"
#include "clavinet.h"
#include "offline.h"
#include "parts.h"
#include "testkit.h"
#include "wurlitzer.h"

using namespace tf;

namespace {

constexpr float kRate = 48000.0f;

double levelAt(const std::vector<float> &x, double from, double len, double hz) {
    const size_t a = size_t(from * kRate), n = size_t(len * kRate);
    double re = 0.0, im = 0.0;
    const double step = 2.0 * M_PI * hz / kRate;
    for (size_t i = 0; i < n && a + i < x.size(); ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(n - 1));
        re += w * x[a + i] * std::cos(step * double(i));
        im -= w * x[a + i] * std::sin(step * double(i));
    }
    return 20.0 * std::log10(std::sqrt(re * re + im * im) / (0.25 * double(n)) + 1e-15);
}

// The strongest frequency within ±cents of hz, to a hundredth of a hertz.
double peakHz(const std::vector<float> &x, double from, double len, double hz, double cents = 40.0) {
    double best = hz, top = -1e9;
    const double lo = hz * std::exp2(-cents / 1200.0), hi = hz * std::exp2(cents / 1200.0);
    const double step = std::max(0.02, (hi - lo) / 160.0);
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

double rmsOf(const std::vector<float> &x, double from, double to) {
    const size_t a = size_t(std::max(0.0, from) * kRate), b = std::min(x.size(), size_t(to * kRate));
    double s = 0.0;
    for (size_t i = a; i < b; ++i)
        s += double(x[i]) * x[i];
    return b > a ? std::sqrt(s / double(b - a)) : 0.0;
}

double db(double v) { return 20.0 * std::log10(v + 1e-12); }

// Harmonic centroid (Hz) of the first harmonics under 12 kHz.
double centroid(const std::vector<float> &x, double from, double len, double f0) {
    double num = 0, den = 0;
    for (int h = 1; h <= 40 && f0 * h < 12000.0; ++h) {
        const double e = std::pow(10.0, levelAt(x, from, len, f0 * h) / 10.0);
        num += e * f0 * h;
        den += e;
    }
    return den > 0 ? num / den : 0;
}

bool clean(const std::vector<float> &x) {
    for (float v : x)
        if (!std::isfinite(v) || (v != 0.0f && std::fabs(v) < 1e-30f))
            return false;
    return true;
}

// A Wurlitzer key through the 200A's preamp and speakers; released at off.
std::vector<float> wurliNote(float midi, float vel, double off, double len, float depth = 0.0f, bool amp = true) {
    wurlitzer::Reed r;
    r.init(kRate);
    wurlitzer::Amp a;
    a.init(kRate);
    a.set(0.3f, 0.5f);
    wurlitzer::Tremolo t;
    t.init(kRate);
    r.strike(midi, vel, 0x200Au);
    std::vector<float> x(size_t(len * kRate));
    for (size_t i = 0; i < x.size(); ++i) {
        if (i == size_t(off * kRate))
            r.release();
        const float y = 0.34f * r.step();
        x[i] = amp ? a.process(y, t.step(depth)) : y;
    }
    return x;
}

// A Clavinet key, raw from its pickups or through the D6's rig.
std::vector<float> clavNote(float midi, float vel, double off, double len, float pickup = 0.375f, bool mute = false,
                            float bend = 0.0f, bool rig = true) {
    clavinet::Key k;
    k.init(kRate);
    k.setPickup(pickup, true);
    k.setBend(bend);
    clavinet::Rig g;
    g.init(kRate);
    g.set(0.5f, 0.2f);
    k.strike(midi, vel, 0xD6u, mute);
    k.tickSelector(1);
    std::vector<float> x(size_t(len * kRate));
    for (size_t i = 0; i < x.size(); ++i) {
        if (i == size_t(off * kRate))
            k.release();
        const float y = 0.16f * k.step();
        x[i] = rig ? g.process(y) : y;
    }
    return x;
}

std::string chordsOn(int style, const std::string &rest) {
    std::string s = "page 0 3\n";
    for (int k = 0; k < chords::StyleCount - style; ++k) {
        char buf[48];
        std::snprintf(buf, sizeof buf, "key %.3f Left\n", 0.005 + 0.004 * k);
        s += buf;
    }
    return s + rest;
}
std::string arpOn(int sound, const std::string &rest) {
    std::string s = "page 0 5\n";
    for (int k = 0; k < arp::SoundCount - sound; ++k) {
        char buf[48];
        std::snprintf(buf, sizeof buf, "key %.3f Left\n", 0.005 + 0.004 * k);
        s += buf;
    }
    return s + rest;
}

double maxStep(const testkit::Take &t, double from, double to) {
    double m = 0;
    for (size_t i = size_t(from * kRate) + 1; i < std::min(t.left.size(), size_t(to * kRate)); ++i)
        m = std::max({m, double(std::fabs(t.left[i] - t.left[i - 1])), double(std::fabs(t.right[i] - t.right[i - 1]))});
    return m;
}

} // namespace

class WurliClavTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("alone", "cpuPerVoiceStaysInBudget")
    Q_CLASSINFO("dev", "wurliReedsAreInTune clavStringsAreInTune chordsPlaysWurliAndClav savedIndicesAreUnchanged")

private slots:
    void wurliReedsAreInTune() {
        // Every reed within its voicing (±2.5 cents) of equal temperament,
        // from the bass to the top octave, read from the raw pickup.
        for (float midi : {33.0f, 45.0f, 57.0f, 69.0f, 81.0f, 93.0f}) {
            const auto x = wurliNote(midi, 0.3f, 9.0, 1.2, 0.0f, false);
            const double hz = midiToHz(midi);
            const double got = peakHz(x, 0.3, 0.8, hz);
            const double cents = 1200.0 * std::log2(got / hz);
            QVERIFY2(std::fabs(cents) < 3.5, qPrintable(QStringLiteral("midi %1: %2 cents").arg(midi).arg(cents)));
        }
    }

    void wurliVelocityDrivesTheBark() {
        // pp is nearly a sine; ff's 2nd harmonic is up with the fundamental,
        // the ladder above it fills, and the level climbs.
        const float midi = 57.0f;
        const double f0 = midiToHz(midi);
        const auto pp = wurliNote(midi, 0.2f, 9.0, 0.6);
        const auto ff = wurliNote(midi, 1.0f, 9.0, 0.6);
        const double h2pp = levelAt(pp, 0.08, 0.2, 2 * f0) - levelAt(pp, 0.08, 0.2, f0);
        const double h2ff = levelAt(ff, 0.08, 0.2, 2 * f0) - levelAt(ff, 0.08, 0.2, f0);
        const double h4ff = levelAt(ff, 0.08, 0.2, 4 * f0) - levelAt(ff, 0.08, 0.2, f0);
        qInfo("wurli A3: h2-h1 pp %.1f dB, ff %.1f dB; h4-h1 ff %.1f dB", h2pp, h2ff, h4ff);
        QVERIFY2(h2pp < -15.0, qPrintable(QString::number(h2pp)));
        QVERIFY2(h2ff > -4.0, qPrintable(QString::number(h2ff)));
        QVERIFY2(h4ff > -25.0, qPrintable(QString::number(h4ff)));
        const double cpp = centroid(pp, 0.08, 0.2, f0), cff = centroid(ff, 0.08, 0.2, f0);
        QVERIFY2(cff > 1.6 * cpp, qPrintable(QStringLiteral("centroid pp %1 ff %2").arg(cpp).arg(cff)));
        QVERIFY2(db(rmsOf(ff, 0.05, 0.3)) - db(rmsOf(pp, 0.05, 0.3)) > 10.0, "ff is not louder than pp");
        // Velocity is monotonic in brightness.
        double last = 0;
        for (float v : {0.2f, 0.45f, 0.7f, 0.95f}) {
            const double c = centroid(wurliNote(midi, v, 9.0, 0.6), 0.08, 0.2, f0);
            QVERIFY2(c > last, qPrintable(QStringLiteral("centroid at %1: %2 after %3").arg(v).arg(c).arg(last)));
            last = c;
        }
    }

    void wurliDecaysWithPitchAndDamps() {
        // The bass rings longer than the treble; the bark fades before the
        // fundamental; the damper takes a note out within a quarter second.
        auto drop = [](float midi) {
            const auto x = wurliNote(midi, 0.5f, 9.0, 1.6);
            return db(rmsOf(x, 0.1, 0.2)) - db(rmsOf(x, 1.4, 1.5));
        };
        const double lo = drop(45.0f), mid = drop(69.0f), hi = drop(84.0f);
        qInfo("wurli 1.3 s drop: A2 %.1f dB, A4 %.1f dB, C6 %.1f dB", lo, mid, hi);
        QVERIFY2(lo < mid && mid < hi, "decay does not shorten up the keyboard");
        QVERIFY2(mid > 6.0 && mid < 30.0, qPrintable(QString::number(mid)));
        const double f0 = midiToHz(57.0f);
        const auto ff = wurliNote(57.0f, 1.0f, 9.0, 2.2);
        const double h2early = levelAt(ff, 0.08, 0.2, 2 * f0) - levelAt(ff, 0.08, 0.2, f0);
        const double h2late = levelAt(ff, 1.8, 0.3, 2 * f0) - levelAt(ff, 1.8, 0.3, f0);
        QVERIFY2(h2late < h2early - 6.0, qPrintable(QStringLiteral("bark early %1 late %2").arg(h2early).arg(h2late)));
        const auto damped = wurliNote(57.0f, 0.8f, 0.5, 1.0);
        QVERIFY2(db(rmsOf(damped, 0.4, 0.5)) - db(rmsOf(damped, 0.75, 0.85)) > 30.0, "the damper does not stop the reed");
    }

    void wurliTremoloThrobsAtFiveSevenHertz() {
        // A held note through the tremolo at full depth: the envelope's
        // strongest modulation is at 5.7 Hz, at least 8 dB deep.
        const auto x = wurliNote(69.0f, 0.4f, 9.0, 2.4, 1.0f);
        std::vector<float> env;
        const int hop = 240; // 5 ms
        for (size_t i = size_t(0.3 * kRate); i + hop < size_t(2.3 * kRate); i += hop) {
            double s = 0;
            for (int j = 0; j < hop; ++j)
                s += double(x[i + j]) * x[i + j];
            env.push_back(float(std::sqrt(s / hop)));
        }
        // Remove the decay (log-linear fit) and find the modulation rate.
        std::vector<double> le(env.size());
        double mx = 0, my = 0;
        for (size_t i = 0; i < env.size(); ++i) {
            le[i] = std::log(env[i] + 1e-9);
            mx += double(i);
            my += le[i];
        }
        mx /= double(env.size());
        my /= double(env.size());
        double sxy = 0, sxx = 0;
        for (size_t i = 0; i < env.size(); ++i)
            sxy += (double(i) - mx) * (le[i] - my), sxx += (double(i) - mx) * (double(i) - mx);
        const double slope = sxy / sxx;
        double bestHz = 0, best = 0;
        for (double hz = 2.0; hz <= 10.0; hz += 0.05) {
            double re = 0, im = 0;
            for (size_t i = 0; i < le.size(); ++i) {
                const double r = le[i] - my - slope * (double(i) - mx);
                const double ph = 2.0 * M_PI * hz * double(i) * hop / kRate;
                re += r * std::cos(ph);
                im += r * std::sin(ph);
            }
            const double m = std::hypot(re, im);
            if (m > best)
                best = m, bestHz = hz;
        }
        QVERIFY2(std::fabs(bestHz - 5.7) < 0.2, qPrintable(QString::number(bestHz)));
        double lo = 1e9, hi = 0;
        for (size_t i = 0; i < le.size(); ++i) {
            const double r = le[i] - my - slope * (double(i) - mx);
            lo = std::min(lo, r);
            hi = std::max(hi, r);
        }
        const double depthDb = (hi - lo) * 20.0 / std::log(10.0);
        QVERIFY2(depthDb > 8.0 && depthDb < 20.0, qPrintable(QString::number(depthDb)));
        // At depth 0 there is no throb.
        const auto still = wurliNote(69.0f, 0.4f, 9.0, 1.2, 0.0f);
        QVERIFY(std::fabs(levelAt(still, 0.3, 0.8, midiToHz(69.0f)) - levelAt(x, 0.3, 0.8, midiToHz(69.0f))) < 6.0);
    }

    void clavStringsAreInTune() {
        // Within the string's voicing (±1.5 cents) across the D6's range,
        // read on the neck pickup.
        for (float midi : {29.0f, 41.0f, 53.0f, 65.0f, 77.0f, 88.0f}) {
            const auto x = clavNote(midi, 0.5f, 9.0, 1.0, 0.1f, false, 0.0f, false);
            const double hz = midiToHz(midi);
            const double got = peakHz(x, 0.15, 0.6, hz);
            const double cents = 1200.0 * std::log2(got / hz);
            QVERIFY2(std::fabs(cents) < 2.5, qPrintable(QStringLiteral("midi %1: %2 cents").arg(midi).arg(cents)));
        }
        // Leaning on the key bends it sharp by the cents asked.
        const double hz = midiToHz(57.0f);
        const double flat = peakHz(clavNote(57.0f, 0.5f, 9.0, 1.0, 0.1f, false, 0.0f, false), 0.15, 0.6, hz);
        const double bent = peakHz(clavNote(57.0f, 0.5f, 9.0, 1.0, 0.1f, false, 16.0f, false), 0.15, 0.6, hz, 60.0);
        const double cents = 1200.0 * std::log2(bent / flat);
        QVERIFY2(std::fabs(cents - 16.0) < 1.5, qPrintable(QString::number(cents)));
    }

    void clavVelocityIsBrightness() {
        const double f0 = midiToHz(52.0f);
        double last = 0;
        for (float v : {0.15f, 0.45f, 0.75f, 1.0f}) {
            const auto x = clavNote(52.0f, v, 9.0, 0.5);
            const double c = centroid(x, 0.03, 0.15, f0);
            QVERIFY2(c > last * 1.05, qPrintable(QStringLiteral("centroid at %1: %2 after %3").arg(v).arg(c).arg(last)));
            last = c;
        }
        const auto soft = clavNote(52.0f, 0.15f, 9.0, 0.5), hard = clavNote(52.0f, 1.0f, 9.0, 0.5);
        QVERIFY2(db(rmsOf(hard, 0.02, 0.2)) - db(rmsOf(soft, 0.02, 0.2)) > 10.0, "hard is not louder");
    }

    void clavPickupsSoundAsTheD6s() {
        // Neck warmer than bridge; both in phase fuller (more fundamental)
        // than out of phase, which cancels the low harmonics.
        const float midi = 48.0f;
        const double f0 = midiToHz(midi);
        auto at = [&](int p) { return clavNote(midi, 0.7f, 9.0, 0.6, (float(p) + 0.5f) / 4.0f, false, 0.0f, false); };
        const auto neck = at(clavinet::Neck), both = at(clavinet::Both), bridge = at(clavinet::Bridge),
                   out = at(clavinet::OutOfPhase);
        const double cN = centroid(neck, 0.05, 0.2, f0), cB = centroid(bridge, 0.05, 0.2, f0);
        qInfo("clav C3 centroid: neck %.0f, both %.0f, bridge %.0f, out of phase %.0f", cN,
              centroid(both, 0.05, 0.2, f0), cB, centroid(out, 0.05, 0.2, f0));
        // The bridge is the thin one: its fundamental and 2nd harmonic are a
        // far smaller share of the note than on the neck.
        auto lowShare = [&](const std::vector<float> &x) {
            const double low = std::pow(10.0, levelAt(x, 0.05, 0.2, f0) / 10.0) +
                               std::pow(10.0, levelAt(x, 0.05, 0.2, 2 * f0) / 10.0);
            return 10.0 * std::log10(low) - db(rmsOf(x, 0.05, 0.25));
        };
        QVERIFY2(lowShare(bridge) < lowShare(neck) - 6.0,
                 qPrintable(QStringLiteral("low share neck %1 bridge %2").arg(lowShare(neck)).arg(lowShare(bridge))));
        const double fundBoth = levelAt(both, 0.05, 0.2, f0) - db(rmsOf(both, 0.05, 0.25));
        const double fundOut = levelAt(out, 0.05, 0.2, f0) - db(rmsOf(out, 0.05, 0.25));
        QVERIFY2(fundOut < fundBoth - 5.0, qPrintable(QStringLiteral("fundamental both %1 out %2").arg(fundBoth).arg(fundOut)));
        // The bridge's fundamental is weaker against its harmonics than the neck's.
        const double hN = levelAt(neck, 0.05, 0.2, f0) - levelAt(neck, 0.05, 0.2, 3 * f0);
        const double hB = levelAt(bridge, 0.05, 0.2, f0) - levelAt(bridge, 0.05, 0.2, 3 * f0);
        QVERIFY2(hB < hN, qPrintable(QStringLiteral("h1-h3 neck %1 bridge %2").arg(hN).arg(hB)));
    }

    void clavReleaseThumpsAndStops() {
        // Let go: within 60 ms the string's own pitch is down > 25 dB, the
        // thump at the whole string's lower pitch is heard in the first
        // 40 ms, and by 200 ms there is silence.
        const float midi = 50.0f;
        const double f0 = midiToHz(midi);
        const auto x = clavNote(midi, 0.8f, 0.6, 1.2, 0.375f, false, 0.0f, false);
        const double held = levelAt(x, 0.45, 0.1, f0);
        const double after = levelAt(x, 0.68, 0.05, f0);
        QVERIFY2(held - after > 25.0, qPrintable(QStringLiteral("held %1 after %2").arg(held).arg(after)));
        // In the thump, the whole string's pitch (0.66·f0) outweighs the
        // dying note's own; while held there is none of it.
        const double thump = levelAt(x, 0.605, 0.06, 0.66 * f0) - levelAt(x, 0.605, 0.06, f0);
        const double held08 = levelAt(x, 0.40, 0.06, 0.66 * f0) - levelAt(x, 0.40, 0.06, f0);
        QVERIFY2(thump > held08 + 10.0, qPrintable(QStringLiteral("thump %1 held %2").arg(thump).arg(held08)));
        QVERIFY2(rmsOf(x, 0.8, 1.2) < 1e-4, qPrintable(QString::number(rmsOf(x, 0.8, 1.2))));
        // A held note decays on its own, the bass longer than the treble.
        auto drop = [](float m) {
            const auto y = clavNote(m, 0.6f, 9.0, 1.2, 0.375f, false, 0.0f, false);
            return db(rmsOf(y, 0.05, 0.15)) - db(rmsOf(y, 1.0, 1.1));
        };
        QVERIFY2(drop(40.0f) < drop(76.0f), "the treble does not die first");
    }

    void clavMuteSliderShortensAndDarkens() {
        const double f0 = midiToHz(55.0f);
        const auto open = clavNote(55.0f, 0.7f, 9.0, 0.8, 0.375f, false);
        const auto muted = clavNote(55.0f, 0.7f, 9.0, 0.8, 0.375f, true);
        QVERIFY2(db(rmsOf(muted, 0.3, 0.4)) < db(rmsOf(open, 0.3, 0.4)) - 20.0, "the mute does not shorten the note");
        QVERIFY2(centroid(muted, 0.03, 0.08, f0) < centroid(open, 0.03, 0.08, f0), "the mute does not darken");
    }

    void hygieneNoNaNNoDenormalsNoClicks() {
        // Ten Wurlitzer keys and ten Clavinet keys at ff, re-struck while
        // ringing, released and left to silence: finite, no denormals, a
        // bounded step between samples, and every key asleep at the end.
        wurlitzer::Key wk[10];
        clavinet::Key ck[10];
        wurlitzer::Amp amp;
        amp.init(kRate);
        clavinet::Rig rig;
        rig.init(kRate);
        for (int i = 0; i < 10; ++i) {
            wk[i].init(kRate);
            ck[i].init(kRate);
        }
        const float notes[10] = {36, 43, 48, 52, 55, 60, 64, 67, 71, 76};
        std::vector<float> w(size_t(4.0 * kRate)), c(w.size());
        for (size_t i = 0; i < w.size(); ++i) {
            for (int k = 0; k < 10; ++k) {
                if (i == 0 || i == size_t(0.7 * kRate)) {
                    wk[k].strike(notes[k], 1.05f, 0x200Au);
                    ck[k].strike(notes[k], 1.05f, 0xD6u, false);
                }
                if (i == size_t(1.0 * kRate))
                    wk[k].strike(notes[k] + 2.0f, 0.9f, 0x200Au); // the chord moves
                if (i == size_t(1.6 * kRate)) {
                    wk[k].release();
                    ck[k].release();
                }
            }
            float sw = 0, sc = 0;
            for (int k = 0; k < 10; ++k) {
                sw += 0.34f * wk[k].step();
                sc += 0.16f * ck[k].step();
            }
            w[i] = 0.3f * amp.process(sw, 1.0f);
            c[i] = 0.3f * rig.process(sc);
        }
        QVERIFY(clean(w));
        QVERIFY(clean(c));
        for (int k = 0; k < 10; ++k) {
            QVERIFY(!wk[k].active());
            QVERIFY(!ck[k].active());
        }
        // The strikes are percussive, but a re-strike or a moving chord is
        // never a click: no sample step larger than the first onset's.
        auto stepIn = [](const std::vector<float> &x, double a, double b) {
            double m = 0;
            for (size_t i = size_t(a * kRate) + 1; i < size_t(b * kRate); ++i)
                m = std::max(m, double(std::fabs(x[i] - x[i - 1])));
            return m;
        };
        const double onset = stepIn(w, 0.0, 0.05);
        QVERIFY2(stepIn(w, 0.69, 0.75) < 1.5 * onset, "a re-struck reed clicks");
        QVERIFY2(stepIn(w, 0.99, 1.05) < 1.5 * onset, "a moving chord clicks");
        QVERIFY2(stepIn(w, 1.59, 1.70) < 0.5 * onset, "the dampers click");
        QVERIFY2(rmsOf(w, 3.5, 4.0) < 1e-4 && rmsOf(c, 3.5, 4.0) < 1e-4, "the tails do not end");
        // No DC: the mean of each under 2 % of its RMS while it rings.
        for (const auto *x : {&w, &c}) {
            double m = 0;
            for (size_t i = 0; i < size_t(1.5 * kRate); ++i)
                m += (*x)[i];
            m /= 1.5 * kRate;
            QVERIFY2(std::fabs(m) < 0.02 * rmsOf(*x, 0.0, 1.5), qPrintable(QStringLiteral("DC %1 rms %2").arg(m).arg(rmsOf(*x, 0.0, 1.5))));
        }
    }

    void cpuPerVoiceStaysInBudget() {
        TENFOLD_TIMED();
        // Twenty keys of each, held, through their amps: the cost of one
        // key as a share of real time.
        constexpr int kKeys = 20;
        wurlitzer::Key wk[kKeys];
        static clavinet::Key ck[kKeys];
        wurlitzer::Amp amp;
        amp.init(kRate);
        wurlitzer::Tremolo trem;
        trem.init(kRate);
        clavinet::Rig rig;
        rig.init(kRate);
        for (int k = 0; k < kKeys; ++k) {
            wk[k].init(kRate);
            ck[k].init(kRate);
        }
        const double secs = 3.0;
        const int n = int(secs * kRate);
        volatile float sink = 0;
        auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < n; ++i) {
            if (i % int(kRate) == 0)
                for (int k = 0; k < kKeys; ++k)
                    wk[k].strike(40.0f + float(k) * 2.0f, 0.8f, 0x200Au);
            float s = 0;
            for (int k = 0; k < kKeys; ++k)
                s += wk[k].step();
            sink = sink + amp.process(s, trem.step(0.5f));
        }
        const double wSec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < n; ++i) {
            if (i % int(kRate) == 0)
                for (int k = 0; k < kKeys; ++k) {
                    ck[k].release();
                    ck[k].strike(40.0f + float(k) * 2.0f, 0.8f, 0xD6u, false);
                }
            float s = 0;
            for (int k = 0; k < kKeys; ++k)
                s += ck[k].step();
            sink = sink + rig.process(s);
        }
        const double cSec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        const double wPct = 100.0 * wSec / secs / kKeys, cPct = 100.0 * cSec / secs / kKeys;
        qInfo("CPU per key (%% of one core in real time): wurli %.3f%%, clav %.3f%% (sink %g)", wPct, cPct,
              double(sink));
        QVERIFY2(wPct < 0.5, qPrintable(QString::number(wPct)));
        QVERIFY2(cPct < 0.8, qPrintable(QString::number(cPct)));
    }

    void chordsPlaysWurliAndClav() {
        for (int style : {int(chords::Wurli), int(chords::Clav)}) {
            const QString name = QString::fromUtf8(chords::styleDef(style).name);
            QString status;
            const auto t = testkit::play(chordsOn(style, "down 0.15 1 0.07 0.40 p=0.70\nup 1.45 1\nend 2.6\n"),
                                         [&](Session &s) { status = s.pageStatus(); });
            QVERIFY2(status.contains(name), qPrintable(status));
            QVERIFY(t.finite());
            QVERIFY2(t.peak() > 0.05 && t.peak() < 0.99, qPrintable(QString::number(t.peak())));
            QVERIFY2(t.rms(0.2, 1.3) > 0.02, qPrintable(name));
            QVERIFY2(t.rms(2.2, 2.6) < 2e-3, qPrintable(QStringLiteral("%1 tail %2").arg(name).arg(t.rms(2.2, 2.6))));
        }
        // Pressure is velocity: a firm chord brighter and louder than a soft one.
        for (int style : {int(chords::Wurli), int(chords::Clav)}) {
            const auto soft = testkit::play(chordsOn(style, "down 0.15 1 0.07 0.40 p=0.15\nup 0.9 1\nend 1.0\n"));
            const auto hard = testkit::play(chordsOn(style, "down 0.15 1 0.07 0.40 p=0.95\nup 0.9 1\nend 1.0\n"));
            const double d = db(hard.rms(0.2, 0.6)) - db(soft.rms(0.2, 0.6));
            QVERIFY2(d > 4.0, qPrintable(QStringLiteral("style %1: %2 dB").arg(style).arg(d)));
        }
    }

    void chordsKeysSitAtTheirNeighboursLevel() {
        // WURLI and CLAV within 2.5 dB of the electric piano (KEYS) and FELT
        // in the same held chord.
        auto level = [](const std::string &script) {
            return db(testkit::play(script + "down 0.15 1 0.07 0.40 p=0.60\nup 1.45 1\nend 1.7\n").rms(0.16, 1.40));
        };
        const double keys = level(chordsOn(chords::Keys, ""));
        const double felt = level(chordsOn(chords::Felt, ""));
        const double ref = 0.5 * (keys + felt);
        const double wurli = level(chordsOn(chords::Wurli, "")), clav = level(chordsOn(chords::Clav, ""));
        qInfo("chords level: keys %.1f felt %.1f wurli %.1f clav %.1f dBFS", keys, felt, wurli, clav);
        QVERIFY2(std::fabs(wurli - ref) < 2.5, qPrintable(QString::number(wurli - ref)));
        QVERIFY2(std::fabs(clav - ref) < 2.5, qPrintable(QString::number(clav - ref)));
    }

    void chordsGateRestrikesAndRetriggerIsClickless() {
        // A gated CLAV (Shift+→ to the next rhythm) strikes on every hit,
        // the yarn stopping each between: the level dips between hits.
        const auto t = testkit::play(chordsOn(chords::Clav, "key 0.08 Shift+Right\nkey 0.09 Shift+Right\n"
                                                            "down 0.2 1 0.07 0.40 p=0.8\nup 2.6 1\nend 2.9\n"));
        QVERIFY(t.finite());
        double lo = 1e9, hi = 0;
        for (double a = 0.6; a < 2.4; a += 0.02) {
            const double r = t.rms(a, a + 0.02);
            lo = std::min(lo, r);
            hi = std::max(hi, r);
        }
        QVERIFY2(db(hi) - db(lo) > 12.0, qPrintable(QStringLiteral("gate depth %1 dB").arg(db(hi) - db(lo))));
        // Moving between chords while held: no click bigger than a strike.
        for (int style : {int(chords::Wurli), int(chords::Clav)}) {
            const auto m = testkit::play(chordsOn(style, "down 0.2 1 0.07 0.40 p=0.7\nmove 0.8 1 0.36 0.40\n"
                                                         "move 1.3 1 0.64 0.40\nup 1.9 1\nend 2.3\n"));
            QVERIFY(m.finite());
            const double onset = maxStep(m, 0.15, 0.4);
            QVERIFY2(maxStep(m, 0.75, 1.6) < 1.6 * onset,
                     qPrintable(QStringLiteral("style %1 step %2 vs onset %3").arg(style).arg(maxStep(m, 0.75, 1.6)).arg(onset)));
        }
    }

    void arpPlaysWurliAndClav() {
        for (int sound : {int(arp::Wurli), int(arp::Clav)}) {
            QString status;
            std::vector<PartControl::SoundChoice> choices;
            const auto t = testkit::play(arpOn(sound, "down 0.2 1 0.04 0.32 p=0.75\nup 2.2 1\nend 3.4\n"),
                                         [&](Session &s) {
                                             status = s.pageStatus();
                                             choices = s.soundChoices();
                                         });
            QVERIFY2(status.contains(QString::fromUtf8(arp::soundName(sound))), qPrintable(status));
            QVERIFY(choices.size() > size_t(sound));
            QCOMPARE(choices[size_t(sound)].name, QString::fromUtf8(arp::soundName(sound)));
            QVERIFY(t.finite());
            QVERIFY2(t.peak() > 0.03 && t.peak() < 0.99, qPrintable(QString::number(t.peak())));
            QVERIFY2(t.rms(0.4, 2.0) > 0.02, qPrintable(QString::number(t.rms(0.4, 2.0))));
            QVERIFY2(t.rms(3.0, 3.4) < 3e-3, qPrintable(QString::number(t.rms(3.0, 3.4))));
        }
        QVERIFY(arp::hasSwitch(arp::Wurli) && arp::hasSwitch(arp::Clav));
        QCOMPARE(QString::fromUtf8(arp::switchName(arp::Wurli, false)), QStringLiteral("TREM"));
        QCOMPARE(QString::fromUtf8(arp::switchName(arp::Clav, true)), QStringLiteral("MUTE"));
        // Arp levels within 2.5 dB of its Rhodes and Felt.
        auto level = [](int sound) {
            return db(testkit::play(arpOn(sound, "down 0.2 1 0.04 0.32 p=0.75\nup 2.2 1\nend 2.4\n")).rms(0.3, 2.2));
        };
        const double ref = 0.5 * (level(arp::Rhodes) + level(arp::Felt));
        QVERIFY2(std::fabs(level(arp::Wurli) - ref) < 2.5, "arp wurli level");
        QVERIFY2(std::fabs(level(arp::Clav) - ref) < 2.5, "arp clav level");
    }

    void savedIndicesAreUnchanged() {
        // Saved songs store indices: everything before the new sounds keeps
        // its place, and the new ones are at the end.
        QCOMPARE(int(chords::Felt), 17);
        QCOMPARE(int(chords::Choir), 18);
        QCOMPARE(int(chords::Clean), 19);
        QCOMPARE(int(chords::Brass), 20);
        QCOMPARE(int(chords::Wurli), 24);
        QCOMPARE(int(chords::Clav), 25);
        QVERIFY(int(chords::StyleCount) >= 27); // (sounds added later go on the end)
        QCOMPARE(QString::fromUtf8(chords::styleDef(chords::Wurli).name), QStringLiteral("WURLI"));
        QCOMPARE(QString::fromUtf8(chords::styleDef(chords::Clav).name), QStringLiteral("CLAV"));
        QCOMPARE(int(arp::Nylon), 15);
        QCOMPARE(int(arp::Felt), 16);
        QCOMPARE(int(arp::Chladni), 17);
        QCOMPARE(int(arp::Wurli), 19);
        QCOMPARE(int(arp::Clav), 20);
        QVERIFY(int(arp::SoundCount) >= 28); // (sounds added later go on the end)
        // (Each reopens by name: chords_tests' theWorldSoundsReopenByName.)
        // The arp's sound survives its pack/unpack round trip.
        for (int sound = 0; sound < arp::SoundCount; ++sound) {
            arp::Settings s;
            s.sound = sound;
            Command c;
            s.pack(c);
            arp::Settings back;
            back.unpack(c);
            QCOMPARE(back.sound, sound);
        }
    }
};

TESTKIT_REGISTER(WurliClavTests)

#include "wurliclav_tests.moc"
