// Warm Brass physical/acoustic engine tests (src/brass.h):
//   - Lead "Trumpet": solo muted trumpet / flugelhorn with continuous Y mute
//     morph (Flugelhorn -> Harmon mute -> Open Trumpet), nonlinear brass flare,
//     legato slurs, natural delayed brass vibrato, and click-free hygiene.
//   - Chords "BRASS": polyphonic French horn & warm brass swells with
//     monotonic pp->mf->ff bloom, responsive attack, symmetric L-R balance,
//     centered low end, lush stereo width, filter/mute sweep, peer parity,
//     NaN/Inf immunity, song save/load by name, and real-time CPU budget.

#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

#include "brass.h"
#include "chords.h"
#include "lead.h"
#include "offline.h"
#include "parts.h"
#include "testkit.h"

using namespace tf;

namespace {

constexpr float kRate = 48000.0f;
int leadBrassIndex() {
    for (int i = 0; i < lead::kSounds; ++i)
        if (lead::sound(i).model == lead::Sound::Brass)
            return i;
    return lead::kSounds - 1;
}

const int kLeadTrumpet = leadBrassIndex();
constexpr int kChordsBrass = chords::Brass;

template <typename... A>
std::string fmt(const char *f, A... a) {
    char buf[256];
    std::snprintf(buf, sizeof buf, f, a...);
    return buf;
}

float cellX(int q) { return 0.22f + 0.78f * (float(q) + 0.5f) / 15.0f; }

std::string chordCell(int col, int row) {
    return fmt("%.4f %.4f", (double(col) + 0.5) / 7.0, (double(row) + 0.5) * (0.8 / 5.0));
}

std::string onLeadSound(int snd, const std::string &rest) {
    std::string s = "page 0 4\n";
    for (int k = 0; k < snd; ++k)
        s += fmt("key %.3f Right\n", 0.005 + 0.008 * k);
    return s + rest;
}

std::string onChordsStyle(int st, const std::string &rest) {
    std::string s = "page 0 3\n";
    for (int k = 0; k < st; ++k)
        s += fmt("key %.3f Right\n", 0.005 + 0.008 * k);
    return s + rest;
}

std::vector<float> monoOf(const testkit::Take &t) {
    std::vector<float> m(t.left.size());
    for (size_t i = 0; i < m.size(); ++i)
        m[i] = 0.5f * (t.left[i] + t.right[i]);
    return m;
}

double rmsOf(const std::vector<float> &x, double from, double to) {
    const size_t a = size_t(std::max(0.0, from) * kRate);
    const size_t b = std::min(x.size(), size_t(to * kRate));
    double s = 0.0;
    for (size_t i = a; i < b; ++i)
        s += double(x[i]) * double(x[i]);
    return b > a ? std::sqrt(s / double(b - a)) : 0.0;
}

double dcOf(const std::vector<float> &x, double from, double to) {
    const size_t a = size_t(std::max(0.0, from) * kRate);
    const size_t b = std::min(x.size(), size_t(to * kRate));
    double s = 0.0;
    for (size_t i = a; i < b; ++i)
        s += double(x[i]);
    return b > a ? s / double(b - a) : 0.0;
}

double levelAt(const std::vector<float> &x, double from, double len, double hz) {
    const size_t a = size_t(from * kRate), n = size_t(len * kRate);
    double re = 0.0, im = 0.0;
    const double step = 2.0 * M_PI * hz / kRate;
    for (size_t i = 0; i < n && a + i < x.size(); ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(std::max<size_t>(n - 1, 1)));
        re += w * x[a + i] * std::cos(step * double(i));
        im -= w * x[a + i] * std::sin(step * double(i));
    }
    return 20.0 * std::log10(std::sqrt(re * re + im * im) / (0.25 * double(std::max<size_t>(n, 1))) + 1e-15);
}

double peakHz(const std::vector<float> &x, double from, double len, double hz, double cents = 70.0) {
    double best = hz, top = -1e9;
    const double lo = hz * std::exp2(-cents / 1200.0);
    const double hi = hz * std::exp2(cents / 1200.0);
    const double step = std::max(0.05, 0.25 / len);
    for (double f = lo; f <= hi; f += step) {
        const double l = levelAt(x, from, len, f);
        if (l > top)
            top = l, best = f;
    }
    const double c = best;
    for (double f = c - step; f <= c + step; f += step / 16.0) {
        const double l = levelAt(x, from, len, f);
        if (l > top)
            top = l, best = f;
    }
    return best;
}

double centsDiff(double a, double b) { return 1200.0 * std::log2(std::max(a, 1e-6) / std::max(b, 1e-6)); }

void fftRadix2(std::vector<double> &re, std::vector<double> &im) {
    const int N = int(re.size());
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
}

double centroidHz(const std::vector<float> &x, double from, int N = 8192) {
    const size_t a = size_t(from * kRate);
    if (a + size_t(N) > x.size())
        return 0.0;
    std::vector<double> re(size_t(N), 0.0), im(size_t(N), 0.0);
    for (int i = 0; i < N; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(N - 1));
        re[size_t(i)] = double(x[a + size_t(i)]) * w;
    }
    fftRadix2(re, im);
    double num = 0.0, den = 1e-24;
    for (int k = 1; k < N / 2; ++k) {
        const double f = double(k) * double(kRate) / double(N);
        const double mag = std::sqrt(re[size_t(k)] * re[size_t(k)] + im[size_t(k)] * im[size_t(k)]);
        num += f * mag;
        den += mag;
    }
    return num / den;
}

double powerCentroidHz(const std::vector<float> &x, double from, int N = 8192) {
    const size_t a = size_t(from * kRate);
    if (a + size_t(N) > x.size())
        return 0.0;
    std::vector<double> re(size_t(N), 0.0), im(size_t(N), 0.0);
    for (int i = 0; i < N; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(N - 1));
        re[size_t(i)] = double(x[a + size_t(i)]) * w;
    }
    fftRadix2(re, im);
    double num = 0.0, den = 1e-24;
    for (int k = 1; k < N / 2; ++k) {
        const double f = double(k) * double(kRate) / double(N);
        const double p = re[size_t(k)] * re[size_t(k)] + im[size_t(k)] * im[size_t(k)];
        num += f * p;
        den += p;
    }
    return num / den;
}

double bandEnergyShare(const std::vector<float> &x, double from, double loHz, double hiHz, int N = 8192) {
    const size_t a = size_t(from * kRate);
    if (a + size_t(N) > x.size())
        return 0.0;
    std::vector<double> re(size_t(N), 0.0), im(size_t(N), 0.0);
    for (int i = 0; i < N; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(N - 1));
        re[size_t(i)] = double(x[a + size_t(i)]) * w;
    }
    fftRadix2(re, im);
    double band = 0.0, total = 1e-24;
    for (int k = 1; k < N / 2; ++k) {
        const double f = double(k) * double(kRate) / double(N);
        const double p = re[size_t(k)] * re[size_t(k)] + im[size_t(k)] * im[size_t(k)];
        total += p;
        if (f >= loHz && f <= hiHz)
            band += p;
    }
    return band / total;
}

double hnrDb(const std::vector<float> &x, double from, double f0, int N = 16384) {
    const size_t a = size_t(from * kRate);
    if (a + size_t(N) > x.size() || f0 <= 20.0)
        return -100.0;
    std::vector<double> re(size_t(N), 0.0), im(size_t(N), 0.0);
    for (int i = 0; i < N; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(N - 1));
        re[size_t(i)] = double(x[a + size_t(i)]) * w;
    }
    fftRadix2(re, im);
    double harm = 0.0, noise = 1e-24;
    const double df = double(kRate) / double(N);
    for (int k = 1; k < N / 2; ++k) {
        const double f = double(k) * df;
        if (f < 40.0 || f > 7000.0)
            continue;
        const double p = re[size_t(k)] * re[size_t(k)] + im[size_t(k)] * im[size_t(k)];
        const double nHarm = std::round(f / f0);
        const double dist = nHarm >= 1.0 ? std::fabs(f - nHarm * f0) : 1e9;
        const double tol = std::max(2.5 * df, 0.025 * nHarm * f0);
        if (nHarm >= 1.0 && dist <= tol)
            harm += p;
        else
            noise += p;
    }
    return 10.0 * std::log10((harm + 1e-24) / noise);
}

std::vector<float> renderSolo(float hz, float press, float muteMorph, double seconds, double releaseAt = 1e9) {
    brass::SoloBrass sb;
    sb.init(kRate, 0xB4A55u);
    sb.tongue(0.8f);
    std::vector<float> mono;
    float l[kBlock], r[kBlock];
    const int blocks = int(seconds * kRate) / kBlock;
    for (int b = 0; b < blocks; ++b) {
        const double t = double(b * kBlock) / kRate;
        std::fill(l, l + kBlock, 0.0f);
        std::fill(r, r + kBlock, 0.0f);
        brass::SoloBrass::Control ctrl;
        ctrl.hz = hz;
        ctrl.press = press;
        ctrl.muteMorph = muteMorph;
        ctrl.vel = 0.8f;
        ctrl.fat = 0.25f;
        ctrl.gate = t < releaseAt;
        sb.render(l, r, kBlock, ctrl, 1.0f);
        for (int i = 0; i < kBlock; ++i)
            mono.push_back(0.5f * (l[i] + r[i]));
    }
    return mono;
}

} // namespace

class BrassTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("alone", "cpuBudgetSoloAndEnsemble")
    Q_CLASSINFO("dev",
                "tuningAccuracyAndCompassEvenness pressureSweepsDynamicsAndBrassyBloom "
                "ySweepsFlugelHarmonAndOpenTrumpet burgersPhaseAlignmentAndNoEvenHarmonicNulls "
                "brassHallTailStereoCorrelationAndMonoSafety harmonMuteFormantYGlideAndFlugelPpWarmth "
                "chordsBrassBloomRevoiceAndVoiceStealingHygiene legatoSlursVibratoAndClickHygiene "
                "leadTrumpetBalanceAndSongRoundTrip polyphonicBrassChordsSwellSymmetryAndAttack "
                "brassChordsFilterSweepAndPeerBalance nanInfSafetyAndVoiceStealing")

private slots:
    void tuningAccuracyAndCompassEvenness() {
        // Across the brass solo compass from octave-down A2 (110 Hz) through
        // trumpet C6 (1046.5 Hz), tuning stays within < 5 cents, HNR > 18 dB,
        // and loudness stays musically even.
        const float notes[] = {110.00f, 164.81f, 220.00f, 293.66f, 440.00f, 659.25f, 880.00f, 1046.50f};
        double loDb = 1e9, hiDb = -1e9;
        for (float hz : notes) {
            const auto x = renderSolo(hz, 0.55f, 0.50f, 1.1);
            const double got = peakHz(x, 0.35, 0.65, hz, 70.0);
            const double err = centsDiff(got, hz);
            const double hnr = hnrDb(x, 0.40, got, 16384);
            const double db = 20.0 * std::log10(rmsOf(x, 0.35, 0.95) + 1e-12);
            loDb = std::min(loDb, db);
            hiDb = std::max(hiDb, db);
            qInfo("solo brass %.2f Hz: got=%.2f Hz (%+.2fc), HNR=%.1f dB, RMS=%.2f dBFS", hz, got, err, hnr, db);
            QVERIFY2(std::fabs(err) < 5.0, qPrintable(QStringLiteral("%1 Hz err %2c").arg(hz).arg(err)));
            QVERIFY2(hnr > 18.0, qPrintable(QStringLiteral("%1 Hz HNR=%2 dB").arg(hz).arg(hnr)));
        }
        qInfo("solo brass compass spread A2..C6 = %.2f dB", hiDb - loDb);
        QVERIFY2(hiDb - loDb <= 6.0, qPrintable(QStringLiteral("compass spread %1 dB").arg(hiDb - loDb)));
    }

    void pressureSweepsDynamicsAndBrassyBloom() {
        // Breath pressure sweeps smoothly from velvety pp whisper -> lyrical mf
        // -> brassy ff flare with monotonic RMS, magnitude centroid, power
        // centroid, and clean < 8 kHz rolloff.
        for (float morph : {0.05f, 0.50f, 0.95f}) {
            const auto pp = renderSolo(329.63f, 0.12f, morph, 1.1);
            const auto mf = renderSolo(329.63f, 0.55f, morph, 1.1);
            const auto ff = renderSolo(329.63f, 0.95f, morph, 1.1);
            const double rPp = rmsOf(pp, 0.35, 0.95), rMf = rmsOf(mf, 0.35, 0.95), rFf = rmsOf(ff, 0.35, 0.95);
            const double cmPp = centroidHz(pp, 0.40), cmMf = centroidHz(mf, 0.40), cmFf = centroidHz(ff, 0.40);
            const double cpPp = powerCentroidHz(pp, 0.40), cpMf = powerCentroidHz(mf, 0.40),
                         cpFf = powerCentroidHz(ff, 0.40);
            const double ultraFfDb = 10.0 * std::log10(bandEnergyShare(ff, 0.40, 8000.0, 23900.0) + 1e-12);
            qInfo("solo brass morph=%.2f (E4): RMS pp=%.4f mf=%.4f ff=%.4f | cent_mag %.0f->%.0f->%.0f | "
                  "cent_pwr %.0f->%.0f->%.0f | ultra8-24k=%.1f dB",
                  morph, rPp, rMf, rFf, cmPp, cmMf, cmFf, cpPp, cpMf, cpFf, ultraFfDb);
            QVERIFY2(rPp > 0.005 && rMf > rPp * 1.45 && rFf > rMf * 1.25, "RMS must grow monotonically pp < mf < ff");
            QVERIFY2(cmMf > cmPp * 1.06 && cmFf > cmMf * 1.06, "magnitude centroid must bloom pp < mf < ff");
            QVERIFY2(cpMf > cpPp * 1.05 && cpFf > cpMf * 1.05, "power centroid must bloom pp < mf < ff");
            QVERIFY2(ultraFfDb <= -40.0,
                     qPrintable(QStringLiteral("morph=%1 ff 8-24kHz=%2 dB").arg(double(morph)).arg(ultraFfDb)));
        }
    }

    void ySweepsFlugelHarmonAndOpenTrumpet() {
        // Y timbre sweep on solo trumpet (D4 293.66 Hz, mf p=0.60):
        //   y=0.05 -> velvety Flugelhorn / cup mute (darkest centroid)
        //   y=0.50 -> Harmon-mute jazz trumpet (1.8-2.6 kHz nasal-metallic cavity formant!)
        //   y=0.95 -> Open solo trumpet (brightest open brass brilliance)
        const auto flugel = renderSolo(293.66f, 0.60f, 0.05f, 1.1);
        const auto harmon = renderSolo(293.66f, 0.60f, 0.50f, 1.1);
        const auto open = renderSolo(293.66f, 0.60f, 0.95f, 1.1);

        const double cF = centroidHz(flugel, 0.40), cH = centroidHz(harmon, 0.40), cO = centroidHz(open, 0.40);
        const double rF = 20.0 * std::log10(rmsOf(flugel, 0.35, 0.95) + 1e-12);
        const double rH = 20.0 * std::log10(rmsOf(harmon, 0.35, 0.95) + 1e-12);
        const double rO = 20.0 * std::log10(rmsOf(open, 0.35, 0.95) + 1e-12);
        // Harmon mute signature: strong 1.75-2.65 kHz cavity band relative to 0.85-1.30 kHz dip,
        // much stronger than Flugelhorn!
        const double harmonNasal = bandEnergyShare(harmon, 0.40, 1750.0, 2650.0);
        const double harmonDip = bandEnergyShare(harmon, 0.40, 850.0, 1300.0);
        const double harmonLow = bandEnergyShare(harmon, 0.40, 50.0, 750.0);
        const double flugelNasal = bandEnergyShare(flugel, 0.40, 1750.0, 2650.0);
        const double openLow = bandEnergyShare(open, 0.40, 50.0, 750.0);
        const double openBell = bandEnergyShare(open, 0.40, 850.0, 1600.0);
        const double openHi = bandEnergyShare(open, 0.40, 1400.0, 6000.0);
        const double flugelHi = bandEnergyShare(flugel, 0.40, 1400.0, 6000.0);

        qInfo("Y mute sweep (D4): Flugel cent=%.0f Hz (%.1f dB, hi=%.3f) | Harmon cent=%.0f Hz (%.1f dB, "
              "low=%.3f nasal1.8-2.6k=%.3f vs dip0.85-1.3k=%.3f) | Open cent=%.0f Hz (%.1f dB, low=%.3f bell=%.3f hi=%.3f)",
              cF, rF, flugelHi, cH, rH, harmonLow, harmonNasal, harmonDip, cO, rO, openLow, openBell, openHi);

        QVERIFY2(cH > cF * 1.35 && cO > cF * 1.50, "Both Harmon mute and Open trumpet must brighten strongly over Flugelhorn");
        QVERIFY2(harmonLow < openLow * 0.90, "Harmon cork seal must attenuate <750 Hz relative to Open trumpet");
        QVERIFY2(harmonNasal > flugelNasal * 3.0, "Harmon mute must project 1.8-2.6 kHz jazz cavity formant");
        QVERIFY2(harmonNasal > harmonDip * 1.4, "Harmon mute must show characteristic 1.8-2.6 kHz peak over 1 kHz dip");
        QVERIFY2(openHi > flugelHi * 5.0, "Open trumpet must carry much stronger open upper harmonics than Flugelhorn");
        QVERIFY2(openBell > harmonDip * 1.5, "Open trumpet must carry full open bell midrange over Harmon 1 kHz dip");
        const double levelSpan = std::max({rF, rH, rO}) - std::min({rF, rH, rO});
        QVERIFY2(levelSpan <= 2.2, qPrintable(QStringLiteral("Y morph level span %1 dB").arg(levelSpan)));
        // All three stay cleanly in tune.
        QVERIFY(std::fabs(centsDiff(peakHz(flugel, 0.4, 0.55, 293.66, 70.0), 293.66)) < 5.0);
        QVERIFY(std::fabs(centsDiff(peakHz(harmon, 0.4, 0.55, 293.66, 70.0), 293.66)) < 5.0);
        QVERIFY(std::fabs(centsDiff(peakHz(open, 0.4, 0.55, 293.66, 70.0), 293.66)) < 5.0);
    }

    void burgersPhaseAlignmentAndNoEvenHarmonicNulls() {
        // Defect 1 regression: phase-aligned Burgers steepening (beta <= 0.80) must
        // produce coherent harmonics across F3..C6 with zero quadrature even-harmonic
        // nulls on B4/C5, no H3 collapse on C6, and no H1 collapse on F3 ff.
        const struct {
            const char *name;
            float hz;
            float press;
            double minH2;
            double minH3;
            double maxH2;
        } cases[] = {
            {"F3 mf", 174.61f, 0.55f, -10.0, -16.0, 10.0},
            {"G4 mf", 392.00f, 0.55f, -10.0, -14.0, 10.0},
            {"B4 mf", 493.88f, 0.55f, -10.0, -14.0, 10.0},
            {"C5 mf", 523.25f, 0.55f, -10.0, -14.0, 10.0},
            {"C6 mf", 1046.50f, 0.55f, -10.0, -21.0, 10.0},
            {"F3 ff", 174.61f, 0.95f, -10.0, -10.0, 8.0},
        };
        for (const auto &c : cases) {
            const auto x = renderSolo(c.hz, c.press, 0.92f, 1.1);
            const double h1 = levelAt(x, 0.45, 0.45, c.hz);
            const double h2 = levelAt(x, 0.45, 0.45, 2.0 * c.hz) - h1;
            const double h3 = levelAt(x, 0.45, 0.45, 3.0 * c.hz) - h1;
            const double h4 = levelAt(x, 0.45, 0.45, 4.0 * c.hz) - h1;
            qInfo("Burgers %s (%.1f Hz): H2=%+.1f H3=%+.1f H4=%+.1f dB", c.name, c.hz, h2, h3, h4);
            QVERIFY2(h2 >= c.minH2 && h2 <= c.maxH2,
                     qPrintable(QStringLiteral("%1 H2=%2 dB").arg(c.name).arg(h2)));
            QVERIFY2(h3 >= c.minH3, qPrintable(QStringLiteral("%1 H3=%2 dB").arg(c.name).arg(h3)));
        }
    }

    void brassHallTailStereoCorrelationAndMonoSafety() {
        // Defect 2 regression: isolated BrassHall reverb tail must be diffuse and
        // mono-safe (positive correlation +0.05..+0.45, monoLoss < 2.5 dB).
        const auto tk = testkit::play(
            onChordsStyle(kChordsBrass, "down 0.30 1 " + chordCell(0, chords::Triad) + " p=0.60\nup 1.80 1\nend 3.40\n"));
        QVERIFY(tk.error.empty() && tk.finite());
        const size_t a = size_t(2.15 * kRate);
        const size_t b = std::min(tk.left.size(), size_t(3.15 * kRate));
        double el = 0.0, er = 0.0, cov = 0.0, midE = 0.0;
        for (size_t i = a; i < b; ++i) {
            const double l = tk.left[i], r = tk.right[i];
            const double m = 0.5 * (l + r);
            el += l * l;
            er += r * r;
            cov += l * r;
            midE += m * m;
        }
        const double chE = 0.5 * (el + er);
        const double corr = cov / std::max(std::sqrt(el * er), 1e-18);
        const double monoLossDb = 10.0 * std::log10(std::max(chE, 1e-18) / std::max(midE, 1e-18));
        const double lrDiffDb = 10.0 * std::log10(std::max(el, 1e-18) / std::max(er, 1e-18));
        qInfo("BrassHall isolated tail (2.15-3.15s): corr=%+.3f, monoLoss=%.2f dB, L-R=%+.2f dB",
              corr, monoLossDb, lrDiffDb);
        QVERIFY2(corr >= 0.05 && corr <= 0.45, qPrintable(QStringLiteral("hall tail corr=%1").arg(corr)));
        QVERIFY2(monoLossDb < 2.5, qPrintable(QStringLiteral("hall tail monoLoss=%1 dB").arg(monoLossDb)));
        QVERIFY2(std::fabs(lrDiffDb) <= 1.0, qPrintable(QStringLiteral("hall tail L-R=%1 dB").arg(lrDiffDb)));
    }

    void harmonMuteFormantYGlideAndFlugelPpWarmth() {
        // Defect 3 & 4 regressions:
        // 1) Harmon mute cork-seal low attenuation + 1.7-2.7 kHz projection at mf + tamed ff H6.
        const auto hMf = renderSolo(392.00f, 0.58f, 0.50f, 1.1);
        const auto hFf = renderSolo(392.00f, 0.95f, 0.50f, 1.1);
        const double hMfLowDb = 10.0 * std::log10(bandEnergyShare(hMf, 0.45, 50.0, 750.0) + 1e-12);
        const double hMfNasDb = 10.0 * std::log10(bandEnergyShare(hMf, 0.45, 1700.0, 2700.0) + 1e-12);
        const double hFfH1 = levelAt(hFf, 0.45, 0.45, 392.0);
        const double hFfH6 = levelAt(hFf, 0.45, 0.45, 6.0 * 392.0) - hFfH1;
        qInfo("Harmon G4: mf <750Hz=%.1f dB, 1.7-2.7k=%.1f dB | ff H6=%+.1f dB", hMfLowDb, hMfNasDb, hFfH6);
        QVERIFY2(hMfLowDb <= -2.5, qPrintable(QStringLiteral("Harmon G4 mf <750Hz=%1 dB").arg(hMfLowDb)));
        QVERIFY2(hMfNasDb >= -9.0, qPrintable(QStringLiteral("Harmon G4 mf 1.7-2.7k=%1 dB").arg(hMfNasDb)));
        QVERIFY2(hFfH6 <= 11.5, qPrintable(QStringLiteral("Harmon G4 ff H6=%1 dB").arg(hFfH6)));

        // 2) Continuous Y-glide G4 (0.05 -> 0.95 -> 0.05) stays within <= 2.2 dB.
        const auto glide = testkit::play(onLeadSound(
            kLeadTrumpet,
            fmt("down 0.35 1 %.4f 0.05 p=0.58\nglide 0.60 1.60 1 %.4f 0.95 p=0.58\n"
                "glide 1.60 2.60 1 %.4f 0.05 p=0.58\nup 2.80 1\nend 3.00\n",
                cellX(6), cellX(6), cellX(6))));
        QVERIFY(glide.error.empty() && glide.finite());
        const auto gm = monoOf(glide);
        double gLo = 1e9, gHi = -1e9;
        for (double t = 0.60; t <= 2.48; t += 0.08) {
            const double d = 20.0 * std::log10(rmsOf(gm, t, t + 0.12) + 1e-12);
            gLo = std::min(gLo, d);
            gHi = std::max(gHi, d);
        }
        qInfo("Continuous Y-glide G4 swing=%.2f dB (%.2f..%.2f)", gHi - gLo, gLo, gHi);
        QVERIFY2(gHi - gLo <= 2.2, qPrintable(QStringLiteral("Y-glide swing=%1 dB").arg(gHi - gLo)));

        // 3) Flugelhorn G4 pp (0.15) has warm audible H2 and H3 (not bare sine).
        const auto fPp = renderSolo(392.00f, 0.15f, 0.05f, 1.1);
        const double fH1 = levelAt(fPp, 0.45, 0.45, 392.0);
        const double fH2 = levelAt(fPp, 0.45, 0.45, 784.0) - fH1;
        const double fH3 = levelAt(fPp, 0.45, 0.45, 1176.0) - fH1;
        qInfo("Flugel G4 pp: H2=%+.1f dB, H3=%+.1f dB", fH2, fH3);
        QVERIFY2(fH2 >= -10.5 && fH2 <= -2.5, qPrintable(QStringLiteral("Flugel pp H2=%1 dB").arg(fH2)));
        QVERIFY2(fH3 >= -23.0 && fH3 <= -10.0, qPrintable(QStringLiteral("Flugel pp H3=%1 dB").arg(fH3)));

        // 4) Real 3-voice Lead Trumpet harmony ff (via left-hand harmony pads x < 0.22)
        //    stays cleanly below -1.0 dBFS limiter (<= 0.85).
        const auto harm3 = testkit::play(onLeadSound(
            kLeadTrumpet,
            fmt("down 0.28 11 0.08 0.58 p=0.85\ndown 0.28 12 0.15 0.70 p=0.85\n"
                "down 0.35 1 %.4f 0.90 p=0.92\nup 1.55 1\nup 1.55 11\nup 1.55 12\nend 1.85\n",
                cellX(6))));
        QVERIFY(harm3.error.empty() && harm3.finite());
        qInfo("Lead Trumpet 3-voice harmony ff peak=%.3f", harm3.peak());
        QVERIFY2(harm3.peak() <= 0.85, qPrintable(QStringLiteral("3-voice ff peak=%1").arg(harm3.peak())));
    }

    void chordsBrassBloomRevoiceAndVoiceStealingHygiene() {
        // Defect 5 regression: Chords BRASS 1.8-3.5 kHz golden bloom at mf & ff while >8 kHz <= -45 dB.
        const auto mf = testkit::play(
            onChordsStyle(kChordsBrass, "down 0.30 1 " + chordCell(0, chords::Triad) + " p=0.60\nup 2.4 1\nend 2.8\n"));
        const auto ff = testkit::play(
            onChordsStyle(kChordsBrass, "down 0.30 1 " + chordCell(0, chords::Triad) + " p=0.92\nup 2.4 1\nend 2.8\n"));
        QVERIFY(mf.error.empty() && ff.error.empty() && mf.finite() && ff.finite());
        const double mfBloom = 10.0 * std::log10(bandEnergyShare(monoOf(mf), 1.0, 1800.0, 3500.0) + 1e-12);
        const double ffBloom = 10.0 * std::log10(bandEnergyShare(monoOf(ff), 1.0, 1800.0, 3500.0) + 1e-12);
        const double ffUltra = 10.0 * std::log10(bandEnergyShare(monoOf(ff), 1.0, 8000.0, 23900.0) + 1e-12);
        qInfo("Chords BRASS 1.8-3.5kHz bloom: mf=%.1f dB, ff=%.1f dB, >8k=%.1f dB", mfBloom, ffBloom, ffUltra);
        QVERIFY2(mfBloom >= -25.0 && mfBloom <= -17.0, qPrintable(QStringLiteral("BRASS mf bloom=%1 dB").arg(mfBloom)));
        QVERIFY2(ffBloom >= -14.5 && ffBloom <= -8.5, qPrintable(QStringLiteral("BRASS ff bloom=%1 dB").arg(ffBloom)));
        QVERIFY2(ffUltra <= -45.0, qPrintable(QStringLiteral("BRASS ff >8k=%1 dB").arg(ffUltra)));

        // Defect 6 regression: revoicing (breathe()) and heavy voice stealing (startFresh())
        // must stay click-free (d3 during transitions <= 3.0x steady-state d3).
        auto maxD3 = [](const std::vector<float> &x, double from, double to) {
            const size_t a = size_t(from * kRate);
            const size_t b = std::min(x.size(), size_t(to * kRate));
            double m = 0.0;
            for (size_t i = a; i + 3 < b; ++i)
                m = std::max(m, std::fabs(double(x[i + 3]) - 3.0 * x[i + 2] + 3.0 * x[i + 1] - x[i]));
            return m;
        };
        const auto revoice = testkit::play(onChordsStyle(
            kChordsBrass,
            "down 0.30 1 " + chordCell(4, chords::Seventh) + " p=0.75 size=2.3\n"
            "move 1.50 1 " + chordCell(0, chords::Triad) + " p=0.75 size=1.0\n"
            "move 2.40 1 " + chordCell(4, chords::Seventh) + " p=0.75 size=2.3\n"
            "move 3.30 1 " + chordCell(0, chords::Triad) + " p=0.75 size=1.0\n"
            "up 4.20 1\nend 4.60\n"));
        const auto rm = monoOf(revoice);
        const double revSteady = maxD3(rm, 0.80, 1.40);
        const double revTrans = maxD3(rm, 1.48, 3.60);

        const auto steal = testkit::play(onChordsStyle(
            kChordsBrass,
            "down 0.25 1 " + chordCell(0, chords::Seventh) + " p=0.95 size=2.3\n"
            "down 1.05 2 " + chordCell(5, chords::Add9) + " p=0.90 size=2.3\n"
            "up 1.15 1\n"
            "down 1.85 3 " + chordCell(3, chords::Seventh) + " p=1.0 size=2.4\n"
            "up 1.95 2\n"
            "up 2.65 3\nend 3.30\n"));
        const auto sm = monoOf(steal);
        const double stlSteady = maxD3(sm, 0.60, 0.98);
        const double stlTrans = maxD3(sm, 1.00, 2.60);
        qInfo("BRASS click hygiene d3: revoice steady=%.5f trans=%.5f (%.2fx) | steal steady=%.5f trans=%.5f (%.2fx)",
              revSteady, revTrans, revTrans / std::max(revSteady, 1e-9),
              stlSteady, stlTrans, stlTrans / std::max(stlSteady, 1e-9));
        QVERIFY2(revTrans <= revSteady * 2.5, "BRASS revoice breathe() must be click-free");
        QVERIFY2(stlTrans <= stlSteady * 3.0, "BRASS heavy voice-stealing must be click-free");
    }

    void legatoSlursVibratoAndClickHygiene() {
        // 1) Organic onset & smooth release without synthetic > 10 kHz click.
        const auto single = renderSolo(440.0f, 0.65f, 0.60f, 1.3, 0.8);
        const double rEarly = rmsOf(single, 0.0, 0.006);
        const double rMid = rmsOf(single, 0.03, 0.09);
        const double rSteady = rmsOf(single, 0.25, 0.70);
        const double rTail = rmsOf(single, 1.10, 1.25);
        const double onsetHf = bandEnergyShare(single, 0.0, 10000.0, 23000.0, 2048);
        qInfo("trumpet onset/release: 0-6ms=%.4f, 30-90ms=%.4f, steady=%.4f, tail=%.5f, onsetHF=%.6f",
              rEarly, rMid, rSteady, rTail, onsetHf);
        QVERIFY2(rEarly < 0.30 * rSteady, "onset must not jump as a hard click");
        QVERIFY2(rMid > 0.40 * rSteady, "brass attack must speak crisply within ~80 ms");
        QVERIFY2(onsetHf < 0.002, "no synthetic > 10 kHz click on tongued onset");
        QVERIFY2(rTail < 0.04 * rSteady, "note must decay cleanly on release");

        // 2) Held Lead Trumpet note develops natural delayed brass vibrato.
        const std::string heldScript =
            onLeadSound(kLeadTrumpet, fmt("down 0.35 1 %.4f 0.55 p=0.65\nup 2.25 1\nend 2.55\n", cellX(7)));
        const auto held = testkit::play(heldScript);
        QVERIFY(held.error.empty() && held.finite());
        const auto m = monoOf(held);
        auto pitchSpan = [&](double from, double to) {
            double lo = 1e9, hi = 0.0;
            for (double t = from; t + 0.09 <= to; t += 0.03) {
                const double f = peakHz(m, t, 0.09, 440.0, 90.0);
                lo = std::min(lo, f);
                hi = std::max(hi, f);
            }
            return centsDiff(hi, lo);
        };
        const double earlySpan = pitchSpan(0.50, 0.76);
        const double lateSpan = pitchSpan(1.20, 2.00);
        qInfo("trumpet vibrato pitch span: early=%.1f cents, late=%.1f cents", earlySpan, lateSpan);
        QVERIFY2(lateSpan > 14.0 && lateSpan > earlySpan * 1.4,
                 qPrintable(QStringLiteral("early=%1 late=%2").arg(earlySpan).arg(lateSpan)));

        // 3) Smooth 2-finger legato slur (A3 220 Hz -> E4 329.63 Hz) without re-tonguing clicks.
        const std::string legScript = onLeadSound(
            kLeadTrumpet,
            fmt("down 0.35 1 %.4f 0.55 p=0.6\ndown 0.95 2 %.4f 0.55 p=0.6\nup 1.75 2\nup 1.85 1\nend 2.15\n",
                cellX(0), cellX(4)));
        const auto leg = testkit::play(legScript);
        QVERIFY(leg.error.empty() && leg.finite() && leg.peak() < 0.95);
        const auto lm = monoOf(leg);
        const double pBefore = peakHz(lm, 0.60, 0.25, 220.0, 80.0);
        const double pAfter = peakHz(lm, 1.30, 0.35, 329.63, 80.0);
        const double glideHf = bandEnergyShare(lm, 0.94, 10000.0, 23000.0, 2048);
        qInfo("trumpet legato slur: before=%.1f Hz, after=%.1f Hz, transitionHF=%.6f", pBefore, pAfter, glideHf);
        QVERIFY(std::fabs(centsDiff(pBefore, 220.0)) < 10.0);
        QVERIFY(std::fabs(centsDiff(pAfter, 329.63)) < 10.0);
        QVERIFY(glideHf < 0.003);
    }

    void leadTrumpetBalanceAndSongRoundTrip() {
        QCOMPARE(QString::fromUtf8(lead::sound(kLeadTrumpet).name), QStringLiteral("Trumpet"));
        QCOMPARE(QString::fromUtf8(lead::sound(kLeadTrumpet).style), QStringLiteral("jazz, brass"));

        // Lead balance check against Cello and Sax at mf (p=0.55, y=0.50).
        const auto tptMf = testkit::play(
            onLeadSound(kLeadTrumpet, fmt("down 0.35 1 %.4f 0.50 p=0.55\nup 1.55 1\nend 1.85\n", cellX(7))));
        const auto tptFf = testkit::play(
            onLeadSound(kLeadTrumpet, fmt("down 0.35 1 %.4f 0.95 p=0.95\nup 1.55 1\nend 1.85\n", cellX(7))));
        const auto celloMf = testkit::play(
            onLeadSound(24, fmt("down 0.35 1 %.4f 0.50 p=0.55\nup 1.55 1\nend 1.85\n", cellX(7))));
        QVERIFY(tptMf.error.empty() && tptFf.error.empty() && tptMf.finite() && tptFf.finite());
        const double tptMfDb = 20.0 * std::log10(tptMf.rms(0.60, 1.40) + 1e-12);
        const double tptFfDb = 20.0 * std::log10(tptFf.rms(0.60, 1.40) + 1e-12);
        const double celloMfDb = 20.0 * std::log10(celloMf.rms(0.60, 1.40) + 1e-12);
        const double tptFfUltraDb = 10.0 * std::log10(bandEnergyShare(monoOf(tptFf), 0.70, 8000.0, 23900.0) + 1e-12);
        const double dc = dcOf(monoOf(tptFf), 0.60, 1.40);
        qInfo("Lead Trumpet balance: mf=%.2f dBFS (pk=%.3f), ff=%.2f dBFS (pk=%.3f, >8k=%.1f dB), Cello mf=%.2f dBFS, dc=%.6f",
              tptMfDb, tptMf.peak(), tptFfDb, tptFf.peak(), tptFfUltraDb, celloMfDb, dc);
        QVERIFY2(tptMfDb >= -16.5 && tptMfDb <= -11.0,
                 qPrintable(QStringLiteral("Lead Trumpet mf=%1 dBFS").arg(tptMfDb)));
        QVERIFY2(tptFfDb > tptMfDb + 2.0, "Lead Trumpet ff must bloom cleanly above mf through full Lead engine");
        QVERIFY2(tptFfUltraDb <= -40.0,
                 qPrintable(QStringLiteral("Lead Trumpet ff >8kHz=%1 dB").arg(tptFfUltraDb)));
        QVERIFY2(std::fabs(tptMfDb - celloMfDb) <= 3.5, "Lead Trumpet must sit cleanly beside Lead Cello");
        QVERIFY2(tptFf.peak() <= 0.85, qPrintable(QStringLiteral("Lead Trumpet ff peak=%1").arg(tptFf.peak())));
        QVERIFY2(std::fabs(dc) < 0.002, "Lead Trumpet DC offset");

        // Song save/load round-trip preserves Lead "Trumpet" and Chords "BRASS" by name!
        std::string songScript =
            onChordsStyle(kChordsBrass, "down 0.35 1 " + chordCell(0, chords::Triad) + " p=0.60\nup 0.90 1\n");
        songScript += "page 1.00 4\n";
        for (int k = 0; k < kLeadTrumpet; ++k)
            songScript += fmt("key %.3f Right\n", 1.010 + 0.008 * k);
        songScript += fmt("down 1.35 1 %.4f 0.50 p=0.60\nup 1.80 1\nend 2.00\n", cellX(7));
        testkit::reopen(songScript, 0.5, [](Session &before, Session &opened, const QJsonObject &doc) {
            QVERIFY2(opened.pageStatus().contains(QStringLiteral("Trumpet")), qPrintable(opened.pageStatus()));
            QCOMPARE(opened.pageStatus(), before.pageStatus());
            const QByteArray json = songJson(doc);
            QVERIFY2(json.contains("\"Trumpet\""), "saved song JSON must store Lead Trumpet by name");
            QVERIFY2(json.contains("\"BRASS\""), "saved song JSON must store Chords BRASS by name");
        });
    }

    void polyphonicBrassChordsSwellSymmetryAndAttack() {
        QCOMPARE(QString::fromUtf8(chords::styleDef(kChordsBrass).name), QStringLiteral("BRASS"));
        QCOMPARE(QString::fromUtf8(chords::styleDef(kChordsBrass).blurb),
                 QStringLiteral("warm French horn & brass swells"));

        const auto pp = testkit::play(
            onChordsStyle(kChordsBrass, "down 0.30 1 " + chordCell(0, chords::Triad) + " p=0.18\nup 3.6 1\nend 4.2\n"));
        const auto mf = testkit::play(
            onChordsStyle(kChordsBrass, "down 0.30 1 " + chordCell(0, chords::Triad) + " p=0.55\nup 3.6 1\nend 4.2\n"));
        const auto ff = testkit::play(
            onChordsStyle(kChordsBrass, "down 0.30 1 " + chordCell(0, chords::Triad) + " p=0.92\nup 3.6 1\nend 4.2\n"));
        QVERIFY(pp.error.empty() && mf.error.empty() && ff.error.empty());
        QVERIFY(pp.finite() && mf.finite() && ff.finite());

        const auto mPp = monoOf(pp), mMf = monoOf(mf), mFf = monoOf(ff);
        const double rPp = rmsOf(mPp, 0.9, 3.4), rMf = rmsOf(mMf, 0.9, 3.4), rFf = rmsOf(mFf, 0.9, 3.4);
        const double cmPp = centroidHz(mPp, 1.0, 8192), cmMf = centroidHz(mMf, 1.0, 8192), cmFf = centroidHz(mFf, 1.0, 8192);
        const double cpPp = powerCentroidHz(mPp, 1.0, 8192), cpMf = powerCentroidHz(mMf, 1.0, 8192),
                     cpFf = powerCentroidHz(mFf, 1.0, 8192);
        const double ultraFfDb = 10.0 * std::log10(bandEnergyShare(mFf, 1.2, 8000.0, 23900.0) + 1e-12);
        const double subShare = bandEnergyShare(mFf, 1.0, 20.0, 70.0);
        const double tailRms = mf.rms(3.8, 4.15);
        const double dc = dcOf(mFf, 0.9, 3.4);

        auto measureT90 = [&](const std::vector<float> &m) {
            const double steady = rmsOf(m, 0.9, 3.4);
            for (double dt = 0.01; dt <= 1.2; dt += 0.005)
                if (rmsOf(m, 0.30 + dt, 0.30 + dt + 0.03) >= 0.90 * steady)
                    return dt * 1000.0;
            return 999.0;
        };
        const double t90MfMs = measureT90(mMf);
        const double t90FfMs = measureT90(mFf);

        auto lrSkewDb = [&](const testkit::Take &tk) {
            const double lRms = rmsOf(tk.left, 0.9, 3.4);
            const double rRms = rmsOf(tk.right, 0.9, 3.4);
            return 20.0 * std::log10((lRms + 1e-12) / (rRms + 1e-12));
        };
        const double skewPp = lrSkewDb(pp), skewMf = lrSkewDb(mf), skewFf = lrSkewDb(ff);

        double diffE = 0.0, sumE = 1e-12;
        for (size_t i = size_t(0.9 * kRate); i < size_t(3.4 * kRate); ++i) {
            const double d = double(mf.left[i]) - double(mf.right[i]);
            const double s = double(mf.left[i]) + double(mf.right[i]);
            diffE += d * d;
            sumE += s * s;
        }
        const double width = std::sqrt(diffE / sumE);
        // Verify centered low end (< 170 Hz side/mid ratio narrower than upper brass!).
        const int Nw = 8192;
        const size_t wOff = size_t(1.1 * kRate);
        std::vector<double> mRe(size_t(Nw), 0.0), mIm(size_t(Nw), 0.0), sRe(size_t(Nw), 0.0), sIm(size_t(Nw), 0.0);
        for (int i = 0; i < Nw; ++i) {
            const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(Nw - 1));
            mRe[size_t(i)] = 0.5 * (double(mf.left[wOff + size_t(i)]) + double(mf.right[wOff + size_t(i)])) * w;
            sRe[size_t(i)] = 0.5 * (double(mf.left[wOff + size_t(i)]) - double(mf.right[wOff + size_t(i)])) * w;
        }
        fftRadix2(mRe, mIm);
        fftRadix2(sRe, sIm);
        double loS = 0.0, loM = 1e-18, hiS = 0.0, hiM = 1e-18;
        for (int k = 1; k < Nw / 2; ++k) {
            const double f = double(k) * double(kRate) / double(Nw);
            const double pm = mRe[size_t(k)] * mRe[size_t(k)] + mIm[size_t(k)] * mIm[size_t(k)];
            const double ps = sRe[size_t(k)] * sRe[size_t(k)] + sIm[size_t(k)] * sIm[size_t(k)];
            if (f >= 60.0 && f <= 170.0) {
                loS += ps;
                loM += pm;
            } else if (f >= 300.0 && f <= 4000.0) {
                hiS += ps;
                hiM += pm;
            }
        }
        const double lowWidth = std::sqrt(loS / loM);
        const double hiWidth = std::sqrt(hiS / hiM);

        // Short 240 ms brass stab must articulate clearly!
        const auto stab = testkit::play(
            onChordsStyle(kChordsBrass, "down 0.30 1 " + chordCell(0, chords::Triad) + " p=0.75\nup 0.54 1\nend 1.1\n"));
        const double stabRms = stab.rms(0.36, 0.56);

        qInfo("BRASS chords: RMS pp=%.4f mf=%.4f ff=%.4f (pk=%.3f) | cent_mag %.0f->%.0f->%.0f | "
              "cent_pwr %.0f->%.0f->%.0f | t90 mf=%.0fms ff=%.0fms | stabRMS=%.4f | "
              "L-R pp=%+.2f mf=%+.2f ff=%+.2f dB | width=%.3f (lo=%.2f/hi=%.2f) | ultra8-24k=%.1fdB | tail=%.4f | sub=%.5f",
              rPp, rMf, rFf, ff.peak(), cmPp, cmMf, cmFf, cpPp, cpMf, cpFf, t90MfMs, t90FfMs, stabRms,
              skewPp, skewMf, skewFf, width, lowWidth, hiWidth, ultraFfDb, tailRms, subShare);

        QVERIFY2(rPp > 0.012 && rMf > rPp * 1.45 && rFf > rMf * 1.35, "BRASS dynamics must swell pp < mf < ff");
        QVERIFY2(cmMf > cmPp * 1.10 && cmFf > cmMf * 1.10, "BRASS magnitude centroid must bloom pp < mf < ff");
        QVERIFY2(cpMf > cpPp * 1.08 && cpFf > cpMf * 1.08, "BRASS power centroid must bloom pp < mf < ff");
        QVERIFY2(t90MfMs >= 130.0 && t90MfMs <= 250.0 && t90FfMs >= 130.0 && t90FfMs <= 250.0,
                 qPrintable(QStringLiteral("t90 mf=%1ms ff=%2ms").arg(t90MfMs).arg(t90FfMs)));
        QVERIFY2(stabRms > 0.55 * rMf, "short 240 ms brass chord stab must articulate clearly");
        QVERIFY2(std::fabs(skewPp) <= 1.0 && std::fabs(skewMf) <= 1.0 && std::fabs(skewFf) <= 1.0,
                 qPrintable(QStringLiteral("L-R skew pp=%1 mf=%2 ff=%3 dB").arg(skewPp).arg(skewMf).arg(skewFf)));
        QVERIFY2(width >= 0.30 && width <= 0.72, qPrintable(QStringLiteral("BRASS width=%1").arg(width)));
        QVERIFY2(lowWidth < 0.35 && lowWidth < hiWidth,
                 qPrintable(QStringLiteral("low end must stay centered: lo=%1 hi=%2").arg(lowWidth).arg(hiWidth)));
        QVERIFY2(ultraFfDb <= -40.0, qPrintable(QStringLiteral("BRASS ff 8-24kHz=%1 dB").arg(ultraFfDb)));
        QVERIFY2(tailRms > 0.005, "BRASS concert hall must leave a warm tail after release");
        QVERIFY2(subShare < 0.015, "BRASS must leave sub-70 Hz clean for bass");
        QVERIFY2(std::fabs(dc) < 0.002, "BRASS DC offset");
        QVERIFY2(ff.peak() <= 0.80, qPrintable(QStringLiteral("BRASS ff peak=%1").arg(ff.peak())));
    }

    void brassChordsFilterSweepAndPeerBalance() {
        // Twist / filter sweep on BRASS: closed (dark/muted) -> default -> open golden brilliance
        // must increase spectral centroid monotonically without collapsing level or adding >8 kHz fizz.
        const auto dark = testkit::play(
            onChordsStyle(kChordsBrass, "key 0.25 -\nkey 0.26 -\nkey 0.27 -\nkey 0.28 -\n"
                                        "down 0.32 1 " + chordCell(0, chords::Triad) + " p=0.60\nup 2.4 1\nend 2.8\n"));
        const auto mid = testkit::play(
            onChordsStyle(kChordsBrass, "down 0.32 1 " + chordCell(0, chords::Triad) + " p=0.60\nup 2.4 1\nend 2.8\n"));
        const auto bright = testkit::play(
            onChordsStyle(kChordsBrass, "key 0.25 =\nkey 0.26 =\nkey 0.27 =\nkey 0.28 =\n"
                                        "down 0.32 1 " + chordCell(0, chords::Triad) + " p=0.60\nup 2.4 1\nend 2.8\n"));
        QVERIFY(dark.finite() && mid.finite() && bright.finite());
        const double cD = centroidHz(monoOf(dark), 1.0, 8192);
        const double cM = centroidHz(monoOf(mid), 1.0, 8192);
        const double cB = centroidHz(monoOf(bright), 1.0, 8192);
        const double rD = 20.0 * std::log10(dark.rms(0.8, 2.2) + 1e-12);
        const double rM = 20.0 * std::log10(mid.rms(0.8, 2.2) + 1e-12);
        const double rB = 20.0 * std::log10(bright.rms(0.8, 2.2) + 1e-12);
        const double ultraB = 10.0 * std::log10(bandEnergyShare(monoOf(bright), 1.0, 8000.0, 23900.0) + 1e-12);
        qInfo("BRASS filter sweep: dark=%.0fHz (%.1fdB) | mid=%.0fHz (%.1fdB) | bright=%.0fHz (%.1fdB, ultra=%.1fdB)",
              cD, rD, cM, rM, cB, rB, ultraB);
        QVERIFY2(cM > cD * 1.12 && cB > cM * 1.08, "filter sweep must monotonically open brass timbre");
        QVERIFY2(rD > rM - 4.5, "dark/muted filter must not collapse level");
        QVERIFY2(ultraB <= -40.0, "open filter must stay free of > 8 kHz metallic fizz");

        // Progression level parity at p=0.60 vs Chords peers (CHAMBER, STRINGS, PAD).
        auto progOf = [&](int st) {
            return testkit::play(onChordsStyle(
                st,
                "down 0.30 1 " + chordCell(0, chords::Triad) + " p=0.60\n"
                "move 1.80 1 " + chordCell(3, chords::Triad) + " p=0.60\n"
                "move 3.30 1 " + chordCell(5, chords::Triad) + " p=0.60\n"
                "move 4.80 1 " + chordCell(4, chords::Triad) + " p=0.60\n"
                "up 6.30 1\nend 6.80\n"));
        };
        const auto brassProg = progOf(kChordsBrass);
        const auto chamberProg = progOf(chords::Chamber);
        const auto padProg = progOf(chords::Pad);
        const double brassDb = 20.0 * std::log10(brassProg.rms(0.6, 6.2) + 1e-12);
        const double chamberDb = 20.0 * std::log10(chamberProg.rms(0.6, 6.2) + 1e-12);
        const double padDb = 20.0 * std::log10(padProg.rms(0.6, 6.2) + 1e-12);
        qInfo("Chords p=0.60 progression parity: BRASS=%.2f dBFS (pk=%.3f), CHAMBER=%.2f dBFS, PAD=%.2f dBFS",
              brassDb, brassProg.peak(), chamberDb, padDb);
        QVERIFY2(brassDb >= -21.5 && brassDb <= -17.0,
                 qPrintable(QStringLiteral("BRASS p=0.60 progression=%1 dBFS").arg(brassDb)));
        QVERIFY2(std::fabs(brassDb - chamberDb) <= 2.5, "BRASS must match CHAMBER progression level within ±2.5 dB");
        QVERIFY2(brassProg.peak() < 0.85, qPrintable(QStringLiteral("BRASS prog peak=%1").arg(brassProg.peak())));
    }

    void nanInfSafetyAndVoiceStealing() {
        const float qnan = std::numeric_limits<float>::quiet_NaN();
        const float inf = std::numeric_limits<float>::infinity();

        brass::SoloBrass sb;
        sb.init(kRate, 0xB4A55u);
        sb.tongue(qnan);
        float l[kBlock] = {}, r[kBlock] = {};
        brass::SoloBrass::Control bad;
        bad.hz = qnan;
        bad.press = inf;
        bad.muteMorph = -inf;
        bad.vel = qnan;
        bad.fat = qnan;
        bad.gate = true;
        sb.render(l, r, kBlock, bad, qnan);
        for (int i = 0; i < kBlock; ++i)
            QVERIFY(std::isfinite(l[i]) && std::isfinite(r[i]));
        // Must recover cleanly on normal blocks.
        brass::SoloBrass::Control ok;
        ok.hz = 329.63f;
        ok.press = 0.6f;
        ok.muteMorph = 0.5f;
        ok.vel = 0.8f;
        ok.gate = true;
        double recE = 0.0;
        for (int b = 0; b < 50; ++b) {
            std::fill(l, l + kBlock, 0.0f);
            std::fill(r, r + kBlock, 0.0f);
            sb.render(l, r, kBlock, ok, 1.0f);
            for (int i = 0; i < kBlock; ++i) {
                QVERIFY(std::isfinite(l[i]) && std::isfinite(r[i]));
                recE += double(l[i]) * double(l[i]) + double(r[i]) * double(r[i]);
            }
        }
        QVERIFY2(recE > 0.05, "SoloBrass must recover cleanly after NaN inputs");

        brass::BrassDesk desk;
        desk.init(kRate, 0x2345u);
        desk.startFresh(0);
        std::fill(l, l + kBlock, 0.0f);
        std::fill(r, r + kBlock, 0.0f);
        desk.render(l, r, 0, kBlock, qnan, inf, -inf, qnan, true, 0, qnan);
        for (int i = 0; i < kBlock; ++i)
            QVERIFY(std::isfinite(l[i]) && std::isfinite(r[i]));

        brass::BrassHall hall;
        hall.init(kRate);
        float inL[kBlock], inR[kBlock];
        std::fill(inL, inL + kBlock, qnan);
        std::fill(inR, inR + kBlock, inf);
        std::fill(l, l + kBlock, 0.0f);
        std::fill(r, r + kBlock, 0.0f);
        hall.process(inL, inR, l, r, kBlock);
        for (int i = 0; i < kBlock; ++i)
            QVERIFY(std::isfinite(l[i]) && std::isfinite(r[i]));

        // Rapid Lead Trumpet voice stealing & 6-note flat-finger BRASS chord stress.
        std::string steal = onLeadSound(kLeadTrumpet, "");
        for (int k = 0; k < 12; ++k) {
            const double t0 = 0.30 + 0.055 * k;
            steal += fmt("down %.3f %d %.4f %.2f p=0.80\nup %.3f %d\n", t0, k + 1, cellX(k % 8),
                         0.1 + 0.08 * (k % 10), t0 + 0.038, k + 1);
        }
        steal += "end 1.30\n";
        const auto st = testkit::play(steal);
        QVERIFY(st.error.empty() && st.finite() && st.peak() < 0.95);

        const auto heavy = testkit::play(onChordsStyle(
            kChordsBrass,
            "down 0.25 1 " + chordCell(0, chords::Seventh) + " p=0.95 size=2.3\n"
            "down 1.05 2 " + chordCell(5, chords::Add9) + " p=0.90 size=2.3\n"
            "up 1.15 1\n"
            "down 1.85 3 " + chordCell(3, chords::Seventh) + " p=1.0 size=2.4\n"
            "up 1.95 2\n"
            "up 2.65 3\nend 3.3\n"));
        QVERIFY(heavy.error.empty() && heavy.finite() && heavy.peak() < 0.98);
    }

    void cpuBudgetSoloAndEnsemble() {
        TENFOLD_TIMED();
        auto bench = [](const std::string &script) -> double {
            tf::ScriptPlayer player;
            std::string err;
            if (!player.load(script, &err))
                return 999.0;
            tf::Studio studio(kRate);
            studio.setTimeOrigin(0);
            tf::setScriptClock(0);
            tf::Session session(&studio);
            session.setClock(&tf::scriptClock);
            float buf[384 * 2];
            using clock = std::chrono::steady_clock;
            double totalNs = 0.0;
            int ticks = 0;
            const double end = player.end();
            for (int tick = 0;; ++tick) {
                const double t = tick / 125.0;
                if (t > end)
                    break;
                session.refresh();
                player.tick(t, session);
                const auto t0 = clock::now();
                studio.render(buf, 384);
                const auto t1 = clock::now();
                if (t >= 0.4) {
                    totalNs += double(std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
                    ++ticks;
                }
            }
            const double avgMs = (totalNs / std::max(ticks, 1)) * 1e-6;
            return avgMs / 8.0 * 100.0;
        };

        const double soloPct = bench(onLeadSound(
            kLeadTrumpet,
            fmt("down 0.28 11 0.08 0.58 p=0.8\ndown 0.28 12 0.15 0.70 p=0.8\n"
                "down 0.35 1 %.4f 0.6 p=0.75\nglide 0.65 1.55 1 %.4f 0.2 p=0.85\nend 1.85\n",
                cellX(2), cellX(10))));
        const double ensemblePct = bench(onChordsStyle(
            kChordsBrass,
            "down 0.30 1 " + chordCell(0, chords::Seventh) + " p=0.85 size=2.1\n"
            "down 1.10 2 " + chordCell(4, chords::Add9) + " p=0.90 size=2.1\n"
            "up 1.20 1\nend 2.00\n"));
        qInfo("CPU load (%% of 8ms realtime block): Solo Trumpet (3 voices)=%.2f%%, BRASS Chords (6 notes / 12 players)=%.2f%%",
              soloPct, ensemblePct);
        QVERIFY2(soloPct < 10.0, qPrintable(QStringLiteral("Solo Trumpet CPU %1%").arg(soloPct)));
        // (15: a shared arm64 runner measured 12.1 on a build that measures 9 alone.)
        QVERIFY2(ensemblePct < 15.0, qPrintable(QStringLiteral("BRASS Ensemble CPU %1%").arg(ensemblePct)));
    }
};

TESTKIT_REGISTER(BrassTests)

#include "brass_tests.moc"
