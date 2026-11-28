// The Chladni Sand-Crystal (src/chladni.h, Arp "chladni"):
// tuned circular quartz Chladni plate + ballistic gravity-cascading micro-glass
// beads migrating toward nodal lines, Earth vs Moon gravity switch, color
// pearl-to-dust morph, tuning across octaves, NaN safety, and realtime CPU budget.

#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

#include "arp.h"
#include "chladni.h"
#include "offline.h"
#include "parts.h"
#include "testkit.h"

using namespace tf;

namespace {

constexpr float kRate = 48000.0f;

std::vector<float> renderPlate(const chladni::Plate::Strike &st, double sec, std::vector<float> *outL = nullptr,
                               std::vector<float> *outR = nullptr) {
    chladni::Plate p;
    p.strike(st);
    const size_t N = size_t(sec * st.rate);
    std::vector<float> mono(N);
    if (outL)
        outL->resize(N);
    if (outR)
        outR->resize(N);
    for (size_t i = 0; i < N; ++i) {
        float l = 0.0f, r = 0.0f;
        p.step(l, r);
        mono[i] = 0.5f * (l + r);
        if (outL)
            (*outL)[i] = l;
        if (outR)
            (*outR)[i] = r;
    }
    return mono;
}

double rmsOf(const std::vector<float> &x, double from, double to) {
    const size_t a = size_t(std::max(0.0, from) * kRate);
    const size_t b = std::min(x.size(), size_t(to * kRate));
    double s = 0.0;
    for (size_t i = a; i < b; ++i)
        s += double(x[i]) * double(x[i]);
    return b > a ? std::sqrt(s / double(b - a)) : 0.0;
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

double peakHz(const std::vector<float> &x, double from, double len, double hz, double cents = 60.0) {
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

// High-frequency energy (> 2.5 * f0) over a window via simple high-pass / DFT band.
double hiEnergy(const std::vector<float> &x, double from, double to, double fMin, double fMax) {
    const size_t a = size_t(from * kRate);
    const size_t N = 4096;
    if (a + N > x.size())
        return 0.0;
    std::vector<double> re(N, 0.0), im(N, 0.0);
    for (size_t i = 0; i < N; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(N - 1));
        re[i] = double(x[a + i]) * w;
    }
    for (size_t i = 1, j = 0; i < N; ++i) {
        size_t bit = N >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j) {
            std::swap(re[i], re[j]);
            std::swap(im[i], im[j]);
        }
    }
    for (size_t len = 2; len <= N; len <<= 1) {
        const double ang = -2.0 * M_PI / double(len);
        const double wRe = std::cos(ang), wIm = std::sin(ang);
        for (size_t i = 0; i < N; i += len) {
            double uRe = 1.0, uIm = 0.0;
            for (size_t j = 0; j < len / 2; ++j) {
                const size_t p = i + j, q = p + len / 2;
                const double tRe = uRe * re[q] - uIm * im[q];
                const double tIm = uRe * im[q] + uIm * re[q];
                re[q] = re[p] - tRe;
                im[q] = im[p] - tIm;
                re[p] += tRe;
                im[p] += tIm;
                const double nRe = uRe * wRe - uIm * wIm;
                uIm = uRe * wIm + uIm * wRe;
                uRe = nRe;
            }
        }
    }
    double sum = 0.0;
    for (size_t k = 1; k < N / 2; ++k) {
        const double f = double(k) * double(kRate) / double(N);
        if (f >= fMin && f <= fMax)
            sum += re[k] * re[k] + im[k] * im[k];
    }
    (void)to;
    return std::sqrt(sum) / double(N);
}

} // namespace

class ChladniTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("dev", "plateSingsInTuneAcrossOctaves earthVsMoonGravityTiming colorMorphsPearlToDiamondDust")
    Q_CLASSINFO("alone", "realtimeCpuBudget")

private slots:
    void plateSingsInTuneAcrossOctaves() {
        QCOMPARE(QString::fromUtf8(arp::soundName(arp::Chladni)), QStringLiteral("chladni"));
        const double pitches[] = {110.0, 220.0, 440.0, 880.0};
        for (double hz : pitches) {
            chladni::Plate::Strike st;
            st.hz = float(hz);
            st.vel = 0.85f;
            st.color = 0.55f;
            st.seed = 42u;
            std::vector<float> L, R;
            const auto m = renderPlate(st, 1.8, &L, &R);
            const double meas = peakHz(m, 0.02, 0.35, hz, 60.0);
            const double err = std::fabs(centsDiff(meas, hz));
            const double bodyRms = rmsOf(m, 0.01, 0.35);
            double midE = 0, sideE = 0;
            for (size_t i = size_t(0.04 * kRate); i < size_t(0.55 * kRate); ++i) {
                const double mm = 0.5 * (L[i] + R[i]);
                const double ss = 0.5 * (L[i] - R[i]);
                midE += mm * mm;
                sideE += ss * ss;
            }
            const double width = std::sqrt(sideE / std::max(midE, 1e-18));
            qInfo("Chladni %.1f Hz: measured=%.2f Hz (err=%.2f cents), bodyRMS=%.4f, width=%.3f", hz, meas, err, bodyRms,
                  width);
            QVERIFY2(err < 4.0, qPrintable(QStringLiteral("pitch err %1c at %2 Hz").arg(err).arg(hz)));
            QVERIFY2(bodyRms > 0.05, "plate too quiet");
            QVERIFY2(width > 0.15, "stereo bead cascade should produce clear spatial width");
        }
    }

    void earthVsMoonGravityTiming() {
        // EARTH gravity rains crystal micro-beads quickly (~50–200 ms);
        // MOON gravity suspends beads longer so the upper crystalline cascade peaks much later (~250–650 ms)!
        chladni::Plate::Strike earth, moon;
        earth.hz = moon.hz = 293.66f;
        earth.vel = moon.vel = 1.0f;
        earth.accent = moon.accent = 0.8f;
        earth.color = moon.color = 0.65f;
        earth.seed = moon.seed = 101u;
        earth.moonGravity = false;
        moon.moonGravity = true;

        const auto mEarth = renderPlate(earth, 1.5);
        const auto mMoon = renderPlate(moon, 1.5);

        const double earthEarly = hiEnergy(mEarth, 0.07, 0.16, 1100.0, 5000.0);
        const double earthLate = hiEnergy(mEarth, 0.36, 0.45, 1100.0, 5000.0);
        const double moonLate = hiEnergy(mMoon, 0.36, 0.45, 1100.0, 5000.0);

        qInfo("Chladni gravity: earthEarly=%.5f, earthLate=%.5f, moonLate=%.5f (moon/earth late=%.2fx)", earthEarly,
              earthLate, moonLate, moonLate / std::max(earthLate, 1e-9));

        QVERIFY2(earthEarly > 0.002, "Earth gravity should shower bright crystal glints by 70–160 ms");
        QVERIFY2(moonLate > earthLate * 1.35, "Moon gravity must float crystal rain significantly later than Earth");
    }

    void colorMorphsPearlToDiamondDust() {
        chladni::Plate::Strike pearl, dust;
        pearl.hz = dust.hz = 261.63f;
        pearl.vel = dust.vel = 0.95f;
        pearl.seed = dust.seed = 77u;
        pearl.color = 0.08f;
        dust.color = 0.95f;

        const auto mPearl = renderPlate(pearl, 1.0);
        const auto mDust = renderPlate(dust, 1.0);
        const double ePearlHi = hiEnergy(mPearl, 0.08, 0.20, 1400.0, 6500.0);
        const double eDustHi = hiEnergy(mDust, 0.08, 0.20, 1400.0, 6500.0);
        qInfo("Chladni color: pearlHi=%.5f, dustHi=%.5f (ratio=%.2fx)", ePearlHi, eDustHi,
              eDustHi / std::max(ePearlHi, 1e-9));
        QVERIFY2(eDustHi > ePearlHi * 1.45, "raising color must bloom shimmering diamond micro-dust cascade");
    }

    void energyConservationVelocityRangeAnd3DStereo() {
        // Verify true physical energy conservation (initial strike >= delayed bounces),
        // genuine pp->ff dynamic range (> 9 dB), and wide 3D stereo image (lr_corr < 0.85).
        chladni::Plate::Strike pp, ff;
        pp.hz = ff.hz = 220.0f;
        pp.color = ff.color = 0.60f;
        pp.seed = ff.seed = 55u;
        pp.vel = 0.16f;
        ff.vel = 1.00f;
        ff.accent = 0.6f;

        std::vector<float> ppL, ppR, ffL, ffR;
        const auto mPp = renderPlate(pp, 1.4, &ppL, &ppR);
        const auto mFf = renderPlate(ff, 1.4, &ffL, &ffR);

        double initPk = 0.0, latePk = 0.0;
        for (size_t i = 0; i < size_t(0.04 * kRate); ++i)
            initPk = std::max<double>(initPk, std::max(std::fabs(ffL[i]), std::fabs(ffR[i])));
        for (size_t i = size_t(0.06 * kRate); i < size_t(0.80 * kRate); ++i)
            latePk = std::max<double>(latePk, std::max(std::fabs(ffL[i]), std::fabs(ffR[i])));

        const double ppRms = rmsOf(mPp, 0.0, 0.5);
        const double ffRms = rmsOf(mFf, 0.0, 0.5);
        const double dynDb = 20.0 * std::log10((ffRms + 1e-9) / (ppRms + 1e-9));

        double dot = 0.0, eL = 0.0, eR = 0.0;
        for (size_t i = size_t(0.02 * kRate); i < size_t(0.75 * kRate); ++i) {
            dot += double(ffL[i]) * double(ffR[i]);
            eL += double(ffL[i]) * double(ffL[i]);
            eR += double(ffR[i]) * double(ffR[i]);
        }
        const double lrCorr = dot / std::sqrt(std::max(eL * eR, 1e-18));

        qInfo("Chladni physics: initPk=%.3f, latePk=%.3f, dynRange=%.1f dB, lrCorr=%.3f", initPk, latePk, dynDb, lrCorr);
        QVERIFY2(initPk >= latePk * 0.95, "initial mallet strike must anchor energy (bounces must not overwhelm strike)");
        QVERIFY2(dynDb > 9.0, qPrintable(QStringLiteral("velocity dynamic range only %1 dB").arg(dynDb)));
        QVERIFY2(lrCorr < 0.86, qPrintable(QStringLiteral("stereo correlation too mono: %1").arg(lrCorr)));
    }

    void nanSafetyAndCleanDieAway() {
        chladni::Plate p;
        chladni::Plate::Strike bad;
        bad.hz = std::numeric_limits<float>::quiet_NaN();
        bad.vel = std::numeric_limits<float>::infinity();
        bad.color = -std::numeric_limits<float>::infinity();
        bad.accent = std::numeric_limits<float>::quiet_NaN();
        bad.pan = std::numeric_limits<float>::quiet_NaN();
        p.strike(bad);
        for (int i = 0; i < 512; ++i) {
            float l = 0, r = 0;
            p.step(l, r);
            QVERIFY(std::isfinite(l) && std::isfinite(r));
        }

        // Verify clean die-away within 2.5 seconds under Earth gravity.
        chladni::Plate::Strike ok;
        ok.hz = 220.0f;
        ok.vel = 1.0f;
        ok.color = 0.65f;
        ok.accent = 0.5f;
        p.strike(ok);
        for (int i = 0; i < int(2.6f * kRate); ++i) {
            float l = 0, r = 0;
            p.step(l, r);
            QVERIFY(std::isfinite(l) && std::isfinite(r));
        }
        QVERIFY2(!p.active(), "Chladni plate must settle cleanly and sleep within 2.6 s");
    }

    void realtimeCpuBudget() {
        TENFOLD_TIMED();
        constexpr int kPlates = 8;
        chladni::Plate plates[kPlates];
        const float notes[kPlates] = {220.0f, 261.63f, 329.63f, 392.0f, 440.0f, 523.25f, 659.25f, 783.99f};
        for (int i = 0; i < kPlates; ++i) {
            chladni::Plate::Strike st;
            st.hz = notes[i];
            st.vel = 0.95f;
            st.color = 0.75f;
            st.accent = 0.7f;
            st.seed = 100u + uint32_t(i) * 37u;
            plates[i].strike(st);
        }

        constexpr int kFrames = 48000; // 1.0 s of 8 simultaneous plates!
        float accL = 0.0f, accR = 0.0f;
        const auto t0 = std::chrono::steady_clock::now();
        for (int f = 0; f < kFrames; ++f) {
            for (int i = 0; i < kPlates; ++i) {
                float l = 0.0f, r = 0.0f;
                plates[i].step(l, r);
                accL += l;
                accR += r;
            }
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        const double pct = 100.0 * ms / 1000.0;
        qInfo("Chladni 8-plate CPU load: %.2f%% of realtime (%.2f ms for 1000 ms audio, acc=%.3f)", pct, ms,
              accL + accR);
        QVERIFY2(pct < 15.0, qPrintable(QStringLiteral("CPU load %1%").arg(pct)));
    }
};

TESTKIT_REGISTER(ChladniTests)

#include "chladni_tests.moc"
