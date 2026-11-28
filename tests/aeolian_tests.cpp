// Aeolian-Formant Glass-Fluid Harp (src/aeolian.h, Lead "Aeolian glass"):
// physical multi-mode Strouhal vortex lock-in, hollow borosilicate quartz
// dispersion & forbidden half-integer aurora lattice (4.524, 6.785, 9.09),
// internal silicone-oil meniscus slosh caustics, post-release upward aurora
// bloom, deformable twin-chamber acoustic formants, spectral uniqueness vs.
// all other Lead sounds, audio hygiene, and real-time CPU budget.

#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

#include "aeolian.h"
#include "lead.h"
#include "offline.h"
#include "parts.h"
#include "testkit.h"

using namespace tf;

namespace {

constexpr float kRate = 48000.0f;
constexpr int kLeadAeolian = 25;

template <typename... A>
std::string fmt(const char *f, A... a) {
    char buf[256];
    std::snprintf(buf, sizeof buf, f, a...);
    return buf;
}

float cellX(int q) { return 0.22f + 0.78f * (float(q) + 0.5f) / 15.0f; }

std::string onLeadSound(int snd, const std::string &rest) {
    std::string s = "page 0 4\n";
    for (int k = 0; k < snd; ++k)
        s += fmt("key %.3f Right\n", 0.005 + 0.010 * k);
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

// Single-frequency DFT magnitude (dB) over [from, from+len) with Hann window.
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

// Peak frequency within ±cents of target hz.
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

// Power-weighted spectral centroid (Hz) via radix-2 FFT.
double powerCentroidHz(const std::vector<float> &x, double from, int N = 8192) {
    const size_t a = size_t(from * kRate);
    if (a + size_t(N) > x.size())
        return 0.0;
    std::vector<double> re(size_t(N), 0.0), im(size_t(N), 0.0);
    for (int i = 0; i < N; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(N - 1));
        re[size_t(i)] = double(x[a + size_t(i)]) * w;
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
    double num = 0.0, den = 1e-24;
    for (int k = 1; k < N / 2; ++k) {
        const double f = double(k) * double(kRate) / double(N);
        const double p = re[size_t(k)] * re[size_t(k)] + im[size_t(k)] * im[size_t(k)];
        num += f * p;
        den += p;
    }
    return num / den;
}

double bandDb(const std::vector<float> &x, double from, double fLo, double fHi, int N = 8192) {
    const size_t a = size_t(from * kRate);
    if (a + size_t(N) > x.size())
        return -120.0;
    std::vector<double> re(size_t(N), 0.0), im(size_t(N), 0.0);
    for (int i = 0; i < N; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(N - 1));
        re[size_t(i)] = double(x[a + size_t(i)]) * w;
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
    double pSum = 1e-24;
    for (int k = 1; k < N / 2; ++k) {
        const double f = double(k) * double(kRate) / double(N);
        if (f >= fLo && f <= fHi)
            pSum += re[size_t(k)] * re[size_t(k)] + im[size_t(k)] * im[size_t(k)];
    }
    return 10.0 * std::log10(pSum / (double(N) * double(N)));
}

double stereoSpread(const testkit::Take &t, double from, double to) {
    const size_t a = size_t(std::max(0.0, from) * kRate);
    const size_t b = std::min(t.left.size(), size_t(to * kRate));
    double midE = 0.0, sideE = 0.0;
    for (size_t i = a; i < b; ++i) {
        const double m = 0.5 * (t.left[i] + t.right[i]);
        const double s = 0.5 * (t.left[i] - t.right[i]);
        midE += m * m;
        sideE += s * s;
    }
    return std::sqrt(sideE / std::max(midE, 1e-18));
}

} // namespace

class AeolianTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("dev", "playsInTuneAcrossNeck pressureWakesAuroraLattice heightMorphsTwinChamberFormants")
    Q_CLASSINFO("alone", "realtimeCpuBudget")

private slots:
    void playsInTuneAcrossNeck() {
        QCOMPARE(QString::fromUtf8(lead::sound(kLeadAeolian).name), QStringLiteral("Aeolian glass"));
        const struct {
            int cell;
            double hz;
        } cases[] = {{0, 220.0}, {7, 440.0}, {11, 659.255}};
        for (const auto &c : cases) {
            const auto take = testkit::play(
                onLeadSound(kLeadAeolian, fmt("down 0.30 1 %.4f 0.50 p=0.58\nup 1.25 1\nend 1.60\n", cellX(c.cell))));
            QVERIFY2(take.finite(), "non-finite sample");
            const auto m = monoOf(take);
            const double meas = peakHz(m, 0.55, 0.25, c.hz, 60.0);
            const double err = std::fabs(centsDiff(meas, c.hz));
            const double steadyRms = rmsOf(m, 0.45, 1.10);
            const double attackFirst10ms = rmsOf(m, 0.30, 0.31);
            qInfo("Aeolian %.1f Hz: measured=%.2f Hz (err=%.2f cents), steadyRMS=%.4f, first10ms=%.5f",
                  c.hz, meas, err, steadyRms, attackFirst10ms);
            QVERIFY2(err < 8.0, qPrintable(QStringLiteral("pitch err %1 cents at %2 Hz").arg(err).arg(c.hz)));
            QVERIFY2(steadyRms > 0.04, "too quiet");
            // Zero-click Aeolian onset: first 10 ms stays softer than steady body (no percussive click).
            QVERIFY2(attackFirst10ms < steadyRms * 0.45, "onset should bloom smoothly without click");
        }
    }

    void pressureWakesAuroraLattice() {
        // Low pressure: whisper-pure breath-glass dominated by fundamental/octave.
        // High pressure: nonlinear vortex bifurcation lights up the forbidden
        // half-integer aurora lattice (4.524, 6.785, 9.090) dramatically.
        const auto soft = testkit::play(
            onLeadSound(kLeadAeolian, fmt("down 0.30 1 %.4f 0.55 p=0.18\nup 1.40 1\nend 1.70\n", cellX(7))));
        const auto loud = testkit::play(
            onLeadSound(kLeadAeolian, fmt("down 0.30 1 %.4f 0.55 p=0.92\nup 1.40 1\nend 1.70\n", cellX(7))));
        QVERIFY(soft.finite() && loud.finite());

        const auto mSoft = monoOf(soft);
        const auto mLoud = monoOf(loud);
        const double f0Soft = levelAt(mSoft, 0.65, 0.45, 440.0);
        const double f0Loud = levelAt(mLoud, 0.65, 0.45, 440.0);
        // Aurora I = 4.514 * 440 = 1986.16 Hz; Aurora II = 9.045 * 440 = 3979.8 Hz.
        const double a1Soft = levelAt(mSoft, 0.65, 0.45, 440.0 * 4.514);
        const double a1Loud = levelAt(mLoud, 0.65, 0.45, 440.0 * 4.514);
        const double a2Soft = levelAt(mSoft, 0.65, 0.45, 440.0 * 9.045);
        const double a2Loud = levelAt(mLoud, 0.65, 0.45, 440.0 * 9.045);

        const double relSoft = a1Soft - f0Soft;
        const double relLoud = a1Loud - f0Loud;
        const double cSoft = powerCentroidHz(mSoft, 0.70);
        const double cLoud = powerCentroidHz(mLoud, 0.70);
        qInfo("Aeolian pressure: pp f0=%.1f a1=%.1f (rel=%.1f dB) c=%.0f Hz | ff f0=%.1f a1=%.1f a2=%.1f (rel=%.1f dB) c=%.0f Hz",
              f0Soft, a1Soft, relSoft, cSoft, f0Loud, a1Loud, a2Loud, relLoud, cLoud);

        QVERIFY2(rmsOf(mLoud, 0.6, 1.2) > rmsOf(mSoft, 0.6, 1.2) * 1.6, "pressure must swell level");
        QVERIFY2(relLoud > relSoft + 5.0, "high pressure must bloom the 4.514x aurora mode relative to f0");
        QVERIFY2(a2Loud > a2Soft + 8.0, "high pressure must awaken the 9.045x Aurora II partial");
        QVERIFY2(cLoud > cSoft * 1.12, "spectral centroid should rise with pressure bifurcation");
    }

    void heightMorphsTwinChamberFormants() {
        // Low height (0.06): dark submerged chalice.
        // High height (0.94): sunlit prism glass, with balanced loudness.
        const auto lowY = testkit::play(
            onLeadSound(kLeadAeolian, fmt("down 0.30 1 %.4f 0.06 p=0.72\nup 1.40 1\nend 1.70\n", cellX(7))));
        const auto highY = testkit::play(
            onLeadSound(kLeadAeolian, fmt("down 0.30 1 %.4f 0.94 p=0.72\nup 1.40 1\nend 1.70\n", cellX(7))));
        QVERIFY(lowY.finite() && highY.finite());

        const auto mLow = monoOf(lowY);
        const auto mHigh = monoOf(highY);
        const double rmsLow = rmsOf(mLow, 0.60, 1.25);
        const double rmsHigh = rmsOf(mHigh, 0.60, 1.25);
        const double lowBandLoY = bandDb(mLow, 0.70, 240.0, 950.0);
        const double hiBandLoY = bandDb(mLow, 0.70, 1800.0, 4800.0);
        const double lowBandHiY = bandDb(mHigh, 0.70, 240.0, 950.0);
        const double hiBandHiY = bandDb(mHigh, 0.70, 1800.0, 4800.0);
        const double tiltLow = hiBandLoY - lowBandLoY;
        const double tiltHigh = hiBandHiY - lowBandHiY;
        const double levelDiffDb = std::fabs(20.0 * std::log10((rmsHigh + 1e-9) / (rmsLow + 1e-9)));

        qInfo("Aeolian height vessel: y=0.06 tilt=%.1f dB (rms=%.4f), y=0.94 tilt=%.1f dB (rms=%.4f), levelDiff=%.1f dB",
              tiltLow, rmsLow, tiltHigh, rmsHigh, levelDiffDb);

        QVERIFY2(tiltHigh > tiltLow + 5.5, "raising finger height must open the translucent glass vessel upward");
        QVERIFY2(levelDiffDb < 5.5, "automatic vessel normalization should keep loudness balanced across height");
    }

    void postReleaseAuroraBloomAndFluidCaustics() {
        // Verify true sub-2Hz liquid meniscus ODE physics (regression vs 550 Hz bug!).
        {
            aeolian::AeolianVoice v;
            v.init(kRate, 0x7777u);
            aeolian::AeolianVoice::Control c;
            c.hz = 440.0f;
            c.press = 0.75f;
            c.height = 0.55f;
            c.fluid = 0.80f;
            c.vel = 0.8f;
            c.gate = true;
            float l[128], r[128];
            int crossings = 0;
            float prev = 0.0f;
            float maxAbs = 0.0f;
            for (int blk = 0; blk < int(2.0f * kRate / 128.0f); ++blk) {
                v.render(l, r, 128, c, 2.0f);
                const float pos = v.sloshPosition();
                maxAbs = std::max(maxAbs, std::fabs(pos));
                if (blk > 0 && ((prev <= 0.0f && pos > 0.0f) || (prev >= 0.0f && pos < 0.0f)))
                    ++crossings;
                prev = pos;
            }
            const double estHz = double(crossings) / 4.0;
            qInfo("Aeolian meniscus ODE: crossings=%d in 2s (est=%.2f Hz), peakPos=%.3f", crossings, estHz, maxAbs);
            QVERIFY2(estHz >= 0.20 && estHz <= 3.0, "liquid meniscus must slosh slowly (0.2–3 Hz), never audio-rate");
            QVERIFY2(maxAbs > 0.05 && maxAbs <= 1.26, "liquid meniscus must stay smoothly bounded");
        }

        // Sustained note release: aurora floats gracefully higher relative to decaying f0,
        // WITHOUT popping louder than the held fundamental!
        const auto take = testkit::play(
            onLeadSound(kLeadAeolian, fmt("down 0.30 1 %.4f 0.65 p=0.78 size=1.8\nup 1.50 1\nend 3.20\n", cellX(7))));
        QVERIFY(take.finite());
        const auto m = monoOf(take);

        const double heldF0 = levelAt(m, 0.85, 0.45, 440.0);
        const double heldA1 = levelAt(m, 0.85, 0.45, 440.0 * 4.514);
        const double tailF0 = levelAt(m, 1.75, 0.45, 440.0);
        const double tailA1 = levelAt(m, 1.75, 0.45, 440.0 * 4.514);
        const double tailRms = rmsOf(m, 1.65, 2.30);
        const double spread = stereoSpread(take, 0.70, 2.10);

        // Living sustain check (20ms window RMS CV during steady hold).
        std::vector<double> env;
        for (double t = 0.60; t < 1.40; t += 0.02)
            env.push_back(rmsOf(m, t, t + 0.02));
        double mean = 0.0, var = 0.0;
        for (double e : env)
            mean += e;
        mean /= double(env.size());
        for (double e : env)
            var += (e - mean) * (e - mean);
        const double envCv = std::sqrt(var / double(env.size())) / std::max(mean, 1e-9);

        qInfo("Aeolian release & life: held(a1-f0)=%.1f dB, tail(a1-f0)=%.1f dB, tailA1-heldF0=%.1f dB, tailRMS=%.4f, spread=%.3f, envCV=%.3f",
              heldA1 - heldF0, tailA1 - tailF0, tailA1 - heldF0, tailRms, spread, envCv);

        QVERIFY2(tailRms > 0.010, "released quartz crystal should float into an audible stardust tail");
        QVERIFY2((tailA1 - tailF0) > (heldA1 - heldF0) + 1.5,
                 "aurora partial should linger and bloom relative to decaying f0 after release");
        QVERIFY2(tailA1 < heldF0 - 6.0, "release aurora must dissolve organically, never jump louder than held f0");
        QVERIFY2(spread > 0.16, "fluid meniscus caustics + sanctuary halo should create genuine stereo depth");
        QVERIFY2(envCv > 0.035, "sustained tone must breathe organically, not lock to a robotic flat servo");
    }

    void audioHygieneHeadroomAndNanSafety() {
        // Direct unit test for NaN/Inf resilience.
        aeolian::AeolianVoice voice;
        voice.init(kRate, 0x12345u);
        float l[128], r[128];
        aeolian::AeolianVoice::Control bad;
        bad.hz = std::numeric_limits<float>::quiet_NaN();
        bad.press = std::numeric_limits<float>::infinity();
        bad.height = -std::numeric_limits<float>::infinity();
        bad.fluid = std::numeric_limits<float>::quiet_NaN();
        bad.vel = std::numeric_limits<float>::quiet_NaN();
        bad.gate = true;
        voice.render(l, r, 128, bad, 1.0f);
        for (int i = 0; i < 128; ++i)
            QVERIFY(std::isfinite(l[i]) && std::isfinite(r[i]));

        aeolian::AeolianVoice::Control ok;
        ok.hz = 440.0f;
        ok.press = 0.65f;
        ok.height = 0.55f;
        ok.fluid = 0.4f;
        ok.vel = 0.8f;
        ok.gate = true;
        double recE = 0.0;
        for (int blk = 0; blk < 40; ++blk) {
            voice.render(l, r, 128, ok, 2.0f);
            for (int i = 0; i < 128; ++i) {
                QVERIFY(std::isfinite(l[i]) && std::isfinite(r[i]));
                recE += l[i] * l[i] + r[i] * r[i];
            }
        }
        QVERIFY2(std::sqrt(recE / (40 * 256)) > 0.03, "must recover cleanly after NaN controls");

        // Studio headroom & DC checks at mf and ff.
        const auto mf = testkit::play(
            onLeadSound(kLeadAeolian, fmt("down 0.30 1 %.4f 0.55 p=0.58\nup 1.40 1\nend 1.80\n", cellX(7))));
        const auto ff = testkit::play(
            onLeadSound(kLeadAeolian, fmt("down 0.30 1 %.4f 0.90 p=0.98 size=2.2\nup 1.40 1\nend 1.80\n", cellX(11))));
        const double mfDbfs = 20.0 * std::log10(mf.rms(0.55, 1.30) + 1e-12);
        const double ffPeak = ff.peak();
        const double dc = std::fabs(dcOf(monoOf(ff), 0.5, 1.3));
        qInfo("Aeolian headroom: mf=%.2f dBFS (pk=%.3f), ff pk=%.3f, dc=%.6f", mfDbfs, mf.peak(), ffPeak, dc);
        QVERIFY2(mfDbfs > -22.0 && mfDbfs < -9.0, qPrintable(QStringLiteral("mf=%1 dBFS").arg(mfDbfs)));
        QVERIFY2(ffPeak < 0.85, qPrintable(QStringLiteral("ff peak=%1").arg(ffPeak)));
        QVERIFY2(dc < 0.005, qPrintable(QStringLiteral("DC offset=%1").arg(dc)));
    }

    void realtimeCpuBudget() {
        TENFOLD_TIMED();
        aeolian::AeolianVoice voices[4];
        for (int i = 0; i < 4; ++i)
            voices[i].init(kRate, 0xAE01u + uint32_t(i) * 997u);

        constexpr int kBlock = 384; // 8 ms at 48 kHz
        constexpr int kBlocks = 400;
        float l[kBlock], r[kBlock];
        const float pitches[4] = {220.0f, 329.63f, 440.0f, 523.25f};
        aeolian::AeolianVoice::Control c;
        c.press = 0.78f;
        c.height = 0.62f;
        c.fluid = 0.5f;
        c.vel = 0.8f;
        c.gate = true;

        // Warmup.
        for (int i = 0; i < 4; ++i) {
            c.hz = pitches[i];
            voices[i].render(l, r, kBlock, c, 1.5f);
        }

        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < kBlocks; ++b) {
            for (int i = 0; i < 4; ++i) {
                c.hz = pitches[i];
                voices[i].render(l, r, kBlock, c, 1.5f);
            }
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        const double audioMs = double(kBlocks * kBlock) / double(kRate) * 1000.0;
        const double pct = 100.0 * ms / audioMs;
        qInfo("Aeolian 4-voice CPU load: %.2f%% of realtime (%.2f ms for %.0f ms audio)", pct, ms, audioMs);
        QVERIFY2(pct < 20.0, qPrintable(QStringLiteral("CPU load %1%").arg(pct)));
    }
};

TESTKIT_REGISTER(AeolianTests)

#include "aeolian_tests.moc"
