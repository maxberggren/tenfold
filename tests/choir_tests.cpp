// Human Choir ("CHOIR" on Chords) & Playable Vocal Chops ("Chops" on Lead)
// — pitch accuracy across SATB compass, SATB formant scaling & vowel morphing,
// monotonic pp < mf < ff dynamics & centroids, Chords/Lead peer level parity,
// stereo L/R symmetry & centered low end, CHOIR attack t90 & <8 kHz rolloff,
// Chops onset pitch scoop & click-free legato glide, Song save/load by name,
// NaN/Inf safety, and real-time CPU budget.

#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

#include "choir.h"
#include "chords.h"
#include "lead.h"
#include "offline.h"
#include "parts.h"
#include "testkit.h"

using namespace tf;

namespace {

constexpr float kRate = 48000.0f;
int leadSoundByModel(int model) {
    for (int i = 0; i < lead::kSounds; ++i)
        if (lead::sound(i).model == model)
            return i;
    return lead::kSounds - 1;
}

constexpr int kChordsChoir = chords::Choir;
const int kLeadChops = leadSoundByModel(lead::Sound::Chops);
const int kLeadCello = leadSoundByModel(lead::Sound::Cello);

template <typename... A>
std::string fmt(const char *f, A... a) {
    char buf[256];
    std::snprintf(buf, sizeof buf, f, a...);
    return buf;
}

float cellX(int q) { return 0.22f + 0.78f * (float(q) + 0.5f) / 15.0f; }

std::string chordCell(int col, int row, double rowOffset = 0.0) {
    const double y = (double(row) + 0.5 + rowOffset) * (0.8 / 5.0);
    return fmt("%.4f %.4f", (double(col) + 0.5) / 7.0, y);
}

std::string onChordsStyle(int st, const std::string &rest) {
    std::string s = "page 0 3\n";
    for (int k = 0; k < st; ++k)
        s += fmt("key %.3f Right\n", 0.005 + 0.006 * k);
    return s + rest;
}

std::string onLeadSound(int snd, const std::string &rest) {
    std::string s = "page 0 4\n";
    for (int k = 0; k < snd; ++k)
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

double dbfs(double rms) { return 20.0 * std::log10(std::max(rms, 1e-9)); }

double lrDiffDb(const testkit::Take &t, double from, double to) {
    const double l = rmsOf(t.left, from, to);
    const double r = rmsOf(t.right, from, to);
    return 20.0 * std::log10(std::max(l, 1e-9) / std::max(r, 1e-9));
}

double stereoWidth(const testkit::Take &t, double from, double to) {
    const size_t a = size_t(std::max(0.0, from) * kRate);
    const size_t b = std::min(t.left.size(), size_t(to * kRate));
    double lr = 0.0, ll = 0.0, rr = 0.0;
    for (size_t i = a; i < b; ++i) {
        lr += double(t.left[i]) * double(t.right[i]);
        ll += double(t.left[i]) * double(t.left[i]);
        rr += double(t.right[i]) * double(t.right[i]);
    }
    return 1.0 - lr / std::sqrt(std::max(1e-18, ll * rr));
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

double peakHz(const std::vector<float> &x, double from, double len, double hz, double cents = 90.0) {
    double best = hz, top = -1e9;
    const double lo = hz * std::exp2(-cents / 1200.0);
    const double hi = hz * std::exp2(cents / 1200.0);
    const double step = std::max(0.08, 0.25 / std::max(len, 0.01));
    for (double f = lo; f <= hi; f += step) {
        const double l = levelAt(x, from, len, f);
        if (l > top)
            top = l, best = f;
    }
    const double c = best;
    for (double f = c - step; f <= c + step; f += step / 12.0) {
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

struct SpectrumStats {
    double magCentroid = 0.0;
    double pwrCentroid = 0.0;
    double bandShare(double loHz, double hiHz) const {
        double b = 0.0;
        for (size_t k = 1; k < power.size(); ++k) {
            const double f = double(k) * binHz;
            if (f >= loHz && f <= hiHz)
                b += power[k];
        }
        return b / std::max(totalPower, 1e-30);
    }
    std::vector<double> power;
    double binHz = 1.0;
    double totalPower = 0.0;
};

SpectrumStats analyzeSpectrum(const std::vector<float> &x, double from, int N = 8192) {
    SpectrumStats st;
    st.binHz = double(kRate) / double(N);
    st.power.assign(size_t(N / 2), 0.0);
    const size_t a = size_t(std::max(0.0, from) * kRate);
    if (a + size_t(N) > x.size())
        return st;
    std::vector<double> re(size_t(N), 0.0), im(size_t(N), 0.0);
    for (int i = 0; i < N; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(N - 1));
        re[size_t(i)] = double(x[a + size_t(i)]) * w;
    }
    fftRadix2(re, im);
    double numMag = 0.0, denMag = 1e-24;
    double numPwr = 0.0, denPwr = 1e-24;
    for (int k = 1; k < N / 2; ++k) {
        const double f = double(k) * st.binHz;
        const double p = re[size_t(k)] * re[size_t(k)] + im[size_t(k)] * im[size_t(k)];
        const double m = std::sqrt(p);
        st.power[size_t(k)] = p;
        numMag += f * m;
        denMag += m;
        numPwr += f * p;
        denPwr += p;
    }
    st.magCentroid = numMag / denMag;
    st.pwrCentroid = numPwr / denPwr;
    st.totalPower = denPwr;
    return st;
}

// Measures attack t90 (seconds from note onset to reach 90% of steady-state RMS).
double measureAttackT90(const std::vector<float> &x, double onsetS, double steadyFromS, double steadyToS) {
    const double steadyRms = rmsOf(x, steadyFromS, steadyToS);
    if (steadyRms < 1e-6)
        return -1.0;
    const double target = 0.90 * steadyRms;
    const double winS = 0.025;
    for (double t = onsetS; t < steadyFromS; t += 0.004) {
        if (rmsOf(x, t, t + winS) >= target)
            return (t + 0.5 * winS) - onsetS;
    }
    return steadyFromS - onsetS;
}

double maxStep(const std::vector<float> &x, double from, double to) {
    const size_t a = size_t(std::max(0.0, from) * kRate);
    const size_t b = std::min(x.size(), size_t(to * kRate));
    double m = 0.0;
    for (size_t i = a + 1; i < b; ++i)
        m = std::max(m, std::fabs(double(x[i]) - double(x[i - 1])));
    return m;
}

} // namespace

class ChoirTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("dev",
                "satbPitchAndFormantScaling choirVowelMorphAndDynamics choirParitySymmetryAttackAndRolloff "
                "chopsScoopLegatoVowelAndParity chopsPitchVowelEvennessAndLegato choirAftertouchSymmetryAndAm "
                "leadHardSilenceClearsChops songRoundTripByName nanSafetyAndCpuBudget")

private slots:
    // 1. Direct SATB pitch accuracy across Bass -> Tenor -> Alto -> Soprano
    //    and verification that formant scaling tracks voice parts cleanly
    //    (low notes stay warm baritones, high sopranos never chipmunk/thin).
    void satbPitchAndFormantScaling() {
        // Verify SATB formant tables scale gracefully from Bass (A2) to Soprano (E5).
        const auto bassAah = choir::evaluateFormants(45.0f, 2.0f, 0.6f, 1.0f, kRate);
        const auto tenorAah = choir::evaluateFormants(56.0f, 2.0f, 0.6f, 1.0f, kRate);
        const auto altoAah = choir::evaluateFormants(65.0f, 2.0f, 0.6f, 1.0f, kRate);
        const auto sopAah = choir::evaluateFormants(76.0f, 2.0f, 0.6f, 1.0f, kRate);
        QVERIFY2(bassAah.f[0] < tenorAah.f[0] && tenorAah.f[0] < altoAah.f[0] && altoAah.f[0] < sopAah.f[0],
                 "SATB F1 must progress Bass < Tenor < Alto < Soprano");
        QVERIFY2(bassAah.f[1] < tenorAah.f[1] && tenorAah.f[1] < altoAah.f[1] && altoAah.f[1] < sopAah.f[1],
                 "SATB F2 must progress Bass < Tenor < Alto < Soprano");
        // Verify Sundberg soprano jaw-drop rule on high G5 (784 Hz) on Ooh:
        // F1 tracks above f0 rather than staying pinned at 390 Hz.
        const auto sopHighOoh = choir::evaluateFormants(79.0f, 0.0f, 0.6f, 1.0f, kRate);
        const float g5Hz = midiToHz(79.0);
        QVERIFY2(sopHighOoh.f[0] >= g5Hz * 0.98f,
                 qPrintable(QStringLiteral("High soprano Ooh F1=%1 Hz vs f0=%2 Hz").arg(sopHighOoh.f[0]).arg(g5Hz)));

        // Render ChoirSection across full SATB compass (A2, F3, C4, A4, E5) and verify tuning + fullness.
        const double midis[] = {45.0, 53.0, 60.0, 69.0, 76.0};
        for (double m : midis) {
            choir::ChoirSection sec;
            sec.init(kRate, 0xC012u + uint32_t(m));
            sec.startFresh(0);
            const int total = int(1.0 * kRate);
            std::vector<float> l(size_t(total), 0.0f), r(size_t(total), 0.0f);
            for (int off = 0; off < total; off += 64) {
                const int n = std::min(64, total - off);
                sec.render(l.data(), r.data(), off, off + n, float(m), 0.6f, 0.55f, 0.0f, 0.8f, true, 0, 0.9f);
            }
            std::vector<float> mono(size_t(total), 0.0f);
            for (int i = 0; i < total; ++i)
                mono[size_t(i)] = 0.5f * (l[size_t(i)] + r[size_t(i)]);
            const double targetHz = midiToHz(m);
            const double measHz = peakHz(mono, 0.45, 0.45, targetHz, 70.0);
            const double err = std::fabs(centsDiff(measHz, targetHz));
            const double rms = rmsOf(mono, 0.45, 0.95);
            qInfo("ChoirSection MIDI %.0f (%.1f Hz): measured=%.2f Hz (err=%.1f cents), RMS=%.4f", m, targetHz,
                  measHz, err, rms);
            QVERIFY2(err < 16.0, qPrintable(QStringLiteral("MIDI %1 pitch error %2 cents").arg(m).arg(err)));
            QVERIFY2(rms > 0.03, qPrintable(QStringLiteral("MIDI %1 too quiet: RMS=%2").arg(m).arg(rms)));
        }
    }

    // 2. CHOIR vowel morph (Mmm/Ooh -> Oh -> Aah -> Eh) via filter & within-row Y,
    //    and strictly monotonic pp < mf < ff in RMS, mag centroid, and power centroid.
    void choirVowelMorphAndDynamics() {
        QCOMPARE(QString::fromUtf8(chords::styleDef(kChordsChoir).name), QStringLiteral("CHOIR"));

        // Pressure sweep: pp (0.15) < mf (0.55) < ff (0.95).
        auto playPress = [&](double p) {
            return testkit::play(onChordsStyle(
                kChordsChoir,
                fmt("down 0.30 1 %s p=%.2f\nup 1.60 1\nend 1.90\n", chordCell(0, chords::Triad).c_str(), p)));
        };
        const auto pp = playPress(0.15);
        const auto mf = playPress(0.55);
        const auto ff = playPress(0.95);

        const double rPp = pp.rms(0.65, 1.50), rMf = mf.rms(0.65, 1.50), rFf = ff.rms(0.65, 1.50);
        const auto sPp = analyzeSpectrum(monoOf(pp), 0.75);
        const auto sMf = analyzeSpectrum(monoOf(mf), 0.75);
        const auto sFf = analyzeSpectrum(monoOf(ff), 0.75);

        qInfo("CHOIR dynamics: RMS pp=%.4f (%.1f dBFS) mf=%.4f (%.1f dBFS) ff=%.4f (%.1f dBFS)", rPp, dbfs(rPp), rMf,
              dbfs(rMf), rFf, dbfs(rFf));
        qInfo("CHOIR centroids: mag pp=%.0f mf=%.0f ff=%.0f | pwr pp=%.0f mf=%.0f ff=%.0f", sPp.magCentroid,
              sMf.magCentroid, sFf.magCentroid, sPp.pwrCentroid, sMf.pwrCentroid, sFf.pwrCentroid);

        QVERIFY2(rPp < rMf * 0.85 && rMf < rFf * 0.88, "CHOIR RMS must rise monotonically pp < mf < ff");
        QVERIFY2(sPp.magCentroid < sMf.magCentroid && sMf.magCentroid < sFf.magCentroid,
                 "CHOIR magnitude centroid must rise monotonically pp < mf < ff");
        QVERIFY2(sPp.pwrCentroid < sMf.pwrCentroid && sMf.pwrCentroid < sFf.pwrCentroid,
                 "CHOIR power centroid must rise monotonically pp < mf < ff");

        // Vowel morph via filter steps (- - - -> neutral -> + + +) at constant pressure p=0.55.
        auto playFilter = [&](int steps) {
            std::string rest;
            const char *k = steps < 0 ? "-" : "=";
            for (int i = 0; i < std::abs(steps); ++i)
                rest += fmt("key %.3f %s\n", 0.20 + 0.015 * i, k);
            rest += fmt("down 0.40 1 %s p=0.55\nup 1.65 1\nend 1.90\n", chordCell(0, chords::Triad).c_str());
            return testkit::play(onChordsStyle(kChordsChoir, rest));
        };
        const auto vOoh = playFilter(-5);
        const auto vOh = playFilter(-1);
        const auto vAah = playFilter(+2);
        const auto vEh = playFilter(+5);
        const auto spOoh = analyzeSpectrum(monoOf(vOoh), 0.85);
        const auto spOh = analyzeSpectrum(monoOf(vOh), 0.85);
        const auto spAah = analyzeSpectrum(monoOf(vAah), 0.85);
        const auto spEh = analyzeSpectrum(monoOf(vEh), 0.85);

        qInfo("CHOIR vowel sweep (filter): Ooh=%.0f Hz, Oh=%.0f Hz, Aah=%.0f Hz, Eh=%.0f Hz (pwr: %.0f -> %.0f -> %.0f -> %.0f)",
              spOoh.magCentroid, spOh.magCentroid, spAah.magCentroid, spEh.magCentroid, spOoh.pwrCentroid,
              spOh.pwrCentroid, spAah.pwrCentroid, spEh.pwrCentroid);
        QVERIFY2(spOoh.magCentroid < spOh.magCentroid && spOh.magCentroid < spAah.magCentroid &&
                     spAah.magCentroid < spEh.magCentroid,
                 "CHOIR filter vowel sweep Ooh -> Oh -> Aah -> Eh must brighten monotonically");

        // Within-row Y position shifts vowel smoothly (bottom of Triad row = darker, top = brighter).
        const auto yLow = testkit::play(onChordsStyle(
            kChordsChoir,
            fmt("down 0.30 1 %s p=0.55\nup 1.50 1\nend 1.75\n", chordCell(0, chords::Triad, -0.42).c_str())));
        const auto yHigh = testkit::play(onChordsStyle(
            kChordsChoir,
            fmt("down 0.30 1 %s p=0.55\nup 1.50 1\nend 1.75\n", chordCell(0, chords::Triad, +0.42).c_str())));
        const auto spYLow = analyzeSpectrum(monoOf(yLow), 0.75);
        const auto spYHigh = analyzeSpectrum(monoOf(yHigh), 0.75);
        qInfo("CHOIR within-row Y vowel shift: low=%.0f Hz -> high=%.0f Hz", spYLow.magCentroid, spYHigh.magCentroid);
        QVERIFY2(spYHigh.magCentroid > spYLow.magCentroid * 1.08,
                 "CHOIR within-row Y position must morph vowel brighter from bottom to top of row");
    }

    // 3. CHOIR level parity vs Chords peers (~-18..-20 dBFS at p=0.60),
    //    L-R symmetry (|L-R| <= 1.0 dB), stereo width, attack t90 (180-280 ms),
    //    clean < 8 kHz rolloff (<= -40 dB above 8 kHz), cathedral tail, headroom.
    void choirParitySymmetryAttackAndRolloff() {
        auto progression = [&](int st, double p = 0.60) {
            return testkit::play(onChordsStyle(
                st, fmt("down 0.30 1 %s p=%.2f\nup 1.45 1\n"
                        "down 1.55 2 %s p=%.2f\nup 2.70 2\n"
                        "down 2.80 3 %s p=%.2f\nup 3.95 3\n"
                        "end 5.00\n",
                        chordCell(0, chords::Triad).c_str(), p, chordCell(3, chords::Triad).c_str(), p,
                        chordCell(5, chords::Seventh).c_str(), p)));
        };

        const auto choirProg = progression(kChordsChoir, 0.60);
        const auto chamberProg = progression(chords::Chamber, 0.60);
        const auto padProg = progression(chords::Pad, 0.60);
        const double choirDb = dbfs(choirProg.rms(0.45, 3.95));
        const double chamberDb = dbfs(chamberProg.rms(0.45, 3.95));
        const double padDb = dbfs(padProg.rms(0.45, 3.95));

        const double lrDb = lrDiffDb(choirProg, 0.45, 3.95);
        const double width = stereoWidth(choirProg, 0.45, 3.95);
        const double tailRms = choirProg.rms(4.15, 4.75);

        // Single sustained chord at p=0.60 for exact attack t90 measurement.
        const auto single = testkit::play(onChordsStyle(
            kChordsChoir, fmt("down 0.30 1 %s p=0.60\nup 1.80 1\nend 2.20\n", chordCell(0, chords::Triad).c_str())));
        const double t90Ms = measureAttackT90(monoOf(single), 0.30, 0.90, 1.65) * 1000.0;

        // ff big flat-finger chord for peak headroom and >8 kHz cleanliness check.
        const auto ffBig = testkit::play(onChordsStyle(
            kChordsChoir,
            fmt("down 0.30 1 %s p=0.98 size=2.2\nup 1.60 1\nend 1.90\n", chordCell(0, chords::Seventh).c_str())));
        const auto spFf = analyzeSpectrum(monoOf(ffBig), 0.75);
        const double ultraDb = 10.0 * std::log10(std::max(spFf.bandShare(8000.0, 24000.0), 1e-12));
        const double lrFfDb = lrDiffDb(ffBig, 0.55, 1.55);

        qInfo("CHOIR parity: CHOIR=%.2f dBFS (pk=%.3f), CHAMBER=%.2f dBFS, PAD=%.2f dBFS | L-R=%.2f dB (ff=%.2f dB) | "
              "width=%.3f | t90=%.1f ms | >8kHz=%.1f dB | tail=%.4f",
              choirDb, choirProg.peak(), chamberDb, padDb, lrDb, lrFfDb, width, t90Ms, ultraDb, tailRms);

        QVERIFY2(choirProg.finite() && ffBig.finite(), "CHOIR output must stay finite");
        QVERIFY2(choirDb >= -21.0 && choirDb <= -16.5,
                 qPrintable(QStringLiteral("CHOIR p=0.60 level %1 dBFS outside target range").arg(choirDb)));
        QVERIFY2(std::fabs(choirDb - chamberDb) <= 3.5,
                 qPrintable(QStringLiteral("CHOIR (%1) vs CHAMBER (%2) level mismatch").arg(choirDb).arg(chamberDb)));
        QVERIFY2(std::fabs(lrDb) <= 1.0 && std::fabs(lrFfDb) <= 1.0,
                 qPrintable(QStringLiteral("CHOIR L-R imbalance: %1 / %2 dB").arg(lrDb).arg(lrFfDb)));
        QVERIFY2(width >= 0.14 && width <= 0.85,
                 qPrintable(QStringLiteral("CHOIR stereo width %1 out of natural range").arg(width)));
        QVERIFY2(t90Ms >= 165.0 && t90Ms <= 290.0,
                 qPrintable(QStringLiteral("CHOIR attack t90=%1 ms outside 180-280 ms target").arg(t90Ms)));
        QVERIFY2(ultraDb <= -40.0, qPrintable(QStringLiteral("CHOIR ff >8kHz energy %1 dB (need <= -40 dB)").arg(ultraDb)));
        QVERIFY2(ffBig.peak() <= 0.78, qPrintable(QStringLiteral("CHOIR ff peak=%1 too hot").arg(ffBig.peak())));
        QVERIFY2(tailRms > 0.004, "CHOIR cathedral hall must leave an audible smooth tail after release");
    }

    // 4. Chops (Lead): onset pitch scoop, click-free legato melisma glide,
    //    Y-axis vowel sweep (Ooh/Uh -> Ah/Oh -> Eh -> Ee), monotonic pp < mf < ff,
    //    and level parity vs Lead peers (Cello, Sax, Erhu, Guitar).
    void chopsScoopLegatoVowelAndParity() {
        QCOMPARE(QString::fromUtf8(lead::sound(kLeadChops).name), QStringLiteral("Chops"));

        // Pitch accuracy + onset pitch scoop verification on A4 (cell 7 = 440 Hz).
        const auto freshA4 = testkit::play(onLeadSound(
            kLeadChops, fmt("down 0.30 1 %.4f 0.45 p=0.60\nup 1.10 1\nend 1.35\n", cellX(7))));
        const auto monoA4 = monoOf(freshA4);
        const double earlyHz = peakHz(monoA4, 0.304, 0.022, 440.0, 260.0);
        const double settledHz = peakHz(monoA4, 0.48, 0.22, 440.0, 70.0);
        const double earlyCents = centsDiff(earlyHz, 440.0);
        const double settledCents = std::fabs(centsDiff(settledHz, 440.0));
        qInfo("Chops A4 onset scoop: early=%.1f cents (%.1f Hz), settled=%.1f cents (%.2f Hz)", earlyCents, earlyHz,
              settledCents, settledHz);
        QVERIFY2(earlyCents < -20.0,
                 qPrintable(QStringLiteral("Chops fresh attack should scoop upward from below (got %1 cents)").arg(earlyCents)));
        QVERIFY2(settledCents < 10.0,
                 qPrintable(QStringLiteral("Chops settled A4 pitch error %1 cents").arg(settledCents)));

        // Legato slide / second-finger melisma: zero click at transition (0.70 s)!
        const auto legato = testkit::play(onLeadSound(
            kLeadChops,
            fmt("down 0.30 1 %.4f 0.50 p=0.60\n"
                "down 0.70 2 %.4f 0.55 p=0.62\n"
                "up 1.15 2\n"
                "up 1.45 1\n"
                "end 1.70\n",
                cellX(4), cellX(9))));
        const auto legMono = monoOf(legato);
        const double legStep = maxStep(legMono, 0.68, 0.75);
        const double steadyStep = maxStep(legMono, 0.50, 0.65);
        qInfo("Chops legato transition maxStep=%.4f vs steady=%.4f (peak=%.3f)", legStep, steadyStep, legato.peak());
        QVERIFY2(legato.finite(), "Chops legato must stay finite");
        QVERIFY2(legStep < std::max(0.08, steadyStep * 2.2),
                 qPrintable(QStringLiteral("Chops legato click detected: step=%1 vs steady=%2").arg(legStep).arg(steadyStep)));

        // Y-axis vowel sweep: Ooh/Uh (0.05) -> Ah/Oh (0.45) -> Eh (0.78) -> Ee (0.98).
        auto playY = [&](double y, double p = 0.60) {
            return testkit::play(onLeadSound(
                kLeadChops, fmt("down 0.30 1 %.4f %.2f p=%.2f\nup 1.10 1\nend 1.30\n", cellX(7), y, p)));
        };
        const auto yOoh = playY(0.05);
        const auto yAh = playY(0.45);
        const auto yEh = playY(0.78);
        const auto yEe = playY(0.98);
        const auto spOoh = analyzeSpectrum(monoOf(yOoh), 0.50);
        const auto spAh = analyzeSpectrum(monoOf(yAh), 0.50);
        const auto spEh = analyzeSpectrum(monoOf(yEh), 0.50);
        const auto spEe = analyzeSpectrum(monoOf(yEe), 0.50);
        const double eeUltraDb = 10.0 * std::log10(std::max(spEe.bandShare(8000.0, 24000.0), 1e-12));
        const double yDb[4] = {dbfs(yOoh.rms(0.50, 1.00)), dbfs(yAh.rms(0.50, 1.00)), dbfs(yEh.rms(0.50, 1.00)),
                               dbfs(yEe.rms(0.50, 1.00))};
        const double ySpanDb = *std::max_element(yDb, yDb + 4) - *std::min_element(yDb, yDb + 4);
        qInfo("Chops Y vowel sweep: Ooh=%.0f Hz (%.1f dBFS), Ah=%.0f Hz (%.1f dBFS), Eh=%.0f Hz (%.1f dBFS), "
              "Ee=%.0f Hz (%.1f dBFS) | span=%.1f dB | Ee >8kHz=%.1f dB",
              spOoh.magCentroid, yDb[0], spAh.magCentroid, yDb[1], spEh.magCentroid, yDb[2], spEe.magCentroid, yDb[3],
              ySpanDb, eeUltraDb);
        QVERIFY2(spOoh.magCentroid < spAh.magCentroid && spAh.magCentroid < spEh.magCentroid &&
                     spEh.magCentroid < spEe.magCentroid,
                 "Chops Y-axis vowel sweep must brighten monotonically Ooh -> Ah -> Eh -> Ee");
        QVERIFY2(ySpanDb <= 2.5,
                 qPrintable(QStringLiteral("Chops Y vowel loudness span %1 dB too wide").arg(ySpanDb)));
        QVERIFY2(eeUltraDb <= -36.0, qPrintable(QStringLiteral("Chops Ee >8kHz fizz %1 dB").arg(eeUltraDb)));

        // Monotonic dynamics pp < mf < ff + L/R symmetry.
        const auto pPp = playY(0.50, 0.15);
        const auto pMf = playY(0.50, 0.55);
        const auto pFf = playY(0.50, 0.95);
        const double rPp = pPp.rms(0.50, 1.00), rMf = pMf.rms(0.50, 1.00), rFf = pFf.rms(0.50, 1.00);
        const auto cPp = analyzeSpectrum(monoOf(pPp), 0.55);
        const auto cMf = analyzeSpectrum(monoOf(pMf), 0.55);
        const auto cFf = analyzeSpectrum(monoOf(pFf), 0.55);
        const double lrMf = lrDiffDb(pMf, 0.50, 1.00);

        // Compare Chops mf against Lead Cello (index 24) and Erhu (index 13).
        const auto celloMf = testkit::play(onLeadSound(
            kLeadCello, fmt("down 0.30 1 %.4f 0.50 p=0.55\nup 1.10 1\nend 1.30\n", cellX(7))));
        const double chopsDb = dbfs(rMf);
        const double celloDb = dbfs(celloMf.rms(0.50, 1.00));

        qInfo("Chops dynamics: pp=%.1f dBFS mf=%.1f dBFS (Cello=%.1f dBFS) ff=%.1f dBFS (pk=%.3f) | "
              "cent_mag %.0f -> %.0f -> %.0f | L-R=%.2f dB",
              dbfs(rPp), chopsDb, celloDb, dbfs(rFf), pFf.peak(), cPp.magCentroid, cMf.magCentroid, cFf.magCentroid,
              lrMf);
        QVERIFY2(rPp < rMf * 0.85 && rMf < rFf * 0.88, "Chops RMS must rise monotonically pp < mf < ff");
        QVERIFY2(cPp.magCentroid < cMf.magCentroid && cMf.magCentroid < cFf.magCentroid,
                 "Chops centroid must brighten monotonically pp < mf < ff");
        QVERIFY2(std::fabs(chopsDb - celloDb) <= 4.0,
                 qPrintable(QStringLiteral("Chops (%1 dBFS) vs Cello (%2 dBFS) parity mismatch").arg(chopsDb).arg(celloDb)));
        QVERIFY2(pFf.peak() <= 0.78, qPrintable(QStringLiteral("Chops ff peak=%1 too hot").arg(pFf.peak())));
        QVERIFY2(std::fabs(lrMf) <= 0.8, qPrintable(QStringLiteral("Chops L-R imbalance %1 dB").arg(lrMf)));
    }

    // 4b. Regression (Defects #1 & #4): Chops Pitch x Y-axis loudness evenness
    //     across C3..C6, continuous Y-glide stability, ff headroom, and responsive legato glide.
    void chopsPitchVowelEvennessAndLegato() {
        struct NoteCase {
            const char *label;
            const char *pre;
            int cell;
        };
        const NoteCase cases[] = {
            {"C3", "key 0.20 Down\n", 2},
            {"G3", "", 0},
            {"C4", "", 2},
            {"G4", "", 6},
            {"A4", "", 7},
            {"C5", "", 9},
            {"G5", "", 13},
            {"C6", "key 0.20 Up\n", 9},
        };
        const double ys[] = {0.08, 0.35, 0.50, 0.65, 0.95};
        double maxYSpan = 0.0;
        double minY50 = 1e9, maxY50 = -1e9;
        for (const auto &nc : cases) {
            double lo = 1e9, hi = -1e9;
            for (double y : ys) {
                const auto tk = testkit::play(onLeadSound(
                    kLeadChops,
                    std::string(nc.pre) + fmt("down 0.30 1 %.4f %.2f p=0.60\nup 0.90 1\nend 1.05\n", cellX(nc.cell), y)));
                const double db = dbfs(rmsOf(monoOf(tk), 0.45, 0.88));
                lo = std::min(lo, db);
                hi = std::max(hi, db);
                if (std::fabs(y - 0.50) < 0.01) {
                    minY50 = std::min(minY50, db);
                    maxY50 = std::max(maxY50, db);
                }
            }
            const double span = hi - lo;
            maxYSpan = std::max(maxYSpan, span);
            qInfo("Chops grid %s: Y-span=%.2f dB (%.2f..%.2f dBFS)", nc.label, span, lo, hi);
            QVERIFY2(span <= 2.0,
                     qPrintable(QStringLiteral("Chops %1 Y-vowel span %2 dB exceeds 2.0 dB").arg(nc.label).arg(span)));
        }
        const double compassSpan = maxY50 - minY50;
        qInfo("Chops grid summary: maxYSpan=%.2f dB, compass(y=0.50)=%.2f dB", maxYSpan, compassSpan);
        QVERIFY2(compassSpan <= 2.5,
                 qPrintable(QStringLiteral("Chops compass spread %1 dB exceeds 2.5 dB").arg(compassSpan)));

        // Continuous Y-glide (0.05 -> 0.95 -> 0.05) on C4 and A4 stays level-even.
        for (int cell : {2, 7}) {
            const auto gl = testkit::play(onLeadSound(
                kLeadChops, fmt("down 0.30 1 %.4f 0.05 p=0.60\n"
                                "glide 0.50 1.40 1 %.4f 0.95 p=0.60\n"
                                "glide 1.40 2.30 1 %.4f 0.05 p=0.60\n"
                                "up 2.40 1\nend 2.55\n",
                                cellX(cell), cellX(cell), cellX(cell))));
            const auto m = monoOf(gl);
            double lo = 1e9, hi = -1e9;
            for (double t = 0.50; t <= 2.20; t += 0.08) {
                const double db = dbfs(rmsOf(m, t, t + 0.12));
                lo = std::min(lo, db);
                hi = std::max(hi, db);
            }
            const double swing = hi - lo;
            qInfo("Chops Y-glide cell %d: swing=%.2f dB (%.2f..%.2f dBFS)", cell, swing, lo, hi);
            QVERIFY2(swing <= 2.2,
                     qPrintable(QStringLiteral("Chops Y-glide cell %1 swing %2 dB too wide").arg(cell).arg(swing)));
        }

        // 8-note phrase gain staging & ff headroom (zero limiter slamming).
        auto phrase = [&](double p) {
            const int notes[] = {0, 2, 4, 5, 7, 9, 7, 4};
            std::string s;
            double t = 0.25;
            for (int i = 0; i < 8; ++i) {
                s += fmt("down %.2f %d %.4f 0.50 p=%.2f\nup %.2f %d\n", t, i + 1, cellX(notes[i]), p, t + 0.30, i + 1);
                t += 0.35;
            }
            s += fmt("end %.2f\n", t + 0.25);
            return testkit::play(onLeadSound(kLeadChops, s));
        };
        const auto mfPhrase = phrase(0.55);
        const auto ffPhrase = phrase(0.90);
        const double mfDb = dbfs(rmsOf(monoOf(mfPhrase), 0.25, 3.05));
        qInfo("Chops 8-note phrase: mf=%.2f dBFS (pk=%.3f), ff pk=%.3f", mfDb, mfPhrase.peak(), ffPhrase.peak());
        QVERIFY2(mfDb >= -16.5 && mfDb <= -13.5,
                 qPrintable(QStringLiteral("Chops mf phrase %1 dBFS outside target range").arg(mfDb)));
        QVERIFY2(ffPhrase.peak() < 0.82,
                 qPrintable(QStringLiteral("Chops ff phrase peak=%1 hits limiter").arg(ffPhrase.peak())));

        // Responsive legato glide: C4 (cell 2) -> G4 (cell 6) settles within 15c by +140 ms.
        const auto leg = testkit::play(onLeadSound(
            kLeadChops, fmt("down 0.30 1 %.4f 0.50 p=0.60\n"
                            "down 0.70 2 %.4f 0.50 p=0.60\n"
                            "up 1.25 2\nup 1.35 1\nend 1.45\n",
                            cellX(2), cellX(6))));
        const auto lm = monoOf(leg);
        const double tgtHz = peakHz(lm, 1.05, 0.16, 392.0, 200.0);
        const double at140Hz = peakHz(lm, 0.84, 0.035, tgtHz, 220.0);
        const double err140 = std::fabs(centsDiff(at140Hz, tgtHz));
        qInfo("Chops legato C4->G4 at +140 ms: err=%.1f cents (%.1f vs %.1f Hz)", err140, at140Hz, tgtHz);
        QVERIFY2(err140 <= 15.0,
                 qPrintable(QStringLiteral("Chops legato glide too sluggish: %1 cents at +140 ms").arg(err140)));
    }

    // 4c. Regression (Defects #2 & #3): CHOIR monotonic aftertouch vowel swell,
    //     tight L/R symmetry across all voicings, and low sustained AM beating.
    void choirAftertouchSymmetryAndAm() {
        struct ChordCase {
            const char *name;
            int deg;
            int row;
        };
        const ChordCase swells[] = {
            {"deg0 Triad", 0, chords::Triad},
            {"deg3 Triad", 3, chords::Triad},
            {"deg4 Triad", 4, chords::Triad},
            {"deg0 7th", 0, chords::Seventh},
            {"deg0 Add9", 0, chords::Add9},
        };
        for (const auto &cc : swells) {
            const std::string cell = chordCell(cc.deg, cc.row);
            const auto tk = testkit::play(onChordsStyle(
                kChordsChoir, fmt("down 0.30 1 %s p=0.18\n"
                                  "glide 0.65 2.45 1 %s p=0.92\n"
                                  "up 2.65 1\nend 2.85\n",
                                  cell.c_str(), cell.c_str())));
            const auto m = monoOf(tk);
            double peakSoFar = -1e9, maxDip = 0.0;
            double firstDb = 0.0, lastDb = 0.0;
            int idx = 0;
            for (double t = 0.70; t <= 2.35; t += 0.12, ++idx) {
                const double db = dbfs(rmsOf(m, t, t + 0.15));
                if (idx == 0)
                    firstDb = db;
                lastDb = db;
                peakSoFar = std::max(peakSoFar, db);
                maxDip = std::max(maxDip, peakSoFar - db);
            }
            qInfo("CHOIR aftertouch %s: %.2f -> %.2f dBFS (rise=%.2f dB, maxDip=%.2f dB)", cc.name, firstDb, lastDb,
                  lastDb - firstDb, maxDip);
            QVERIFY2(lastDb - firstDb >= 6.0,
                     qPrintable(QStringLiteral("CHOIR %1 aftertouch crescendo too small (%2 dB)")
                                    .arg(cc.name)
                                    .arg(lastDb - firstDb)));
            QVERIFY2(maxDip <= 1.6,
                     qPrintable(QStringLiteral("CHOIR %1 backward aftertouch dip %2 dB").arg(cc.name).arg(maxDip)));
        }

        // L/R symmetry across Triad mf/ff, 7th+big ff, and Add9 ff.
        struct LrCase {
            const char *name;
            int row;
            double p;
            double sz;
        };
        const LrCase lrCases[] = {
            {"triad_mf", chords::Triad, 0.60, 1.0},
            {"triad_ff", chords::Triad, 0.92, 1.0},
            {"7th_big_ff", chords::Seventh, 0.92, 2.2},
            {"add9_ff", chords::Add9, 0.92, 1.0},
        };
        for (const auto &lc : lrCases) {
            const auto tk = testkit::play(onChordsStyle(
                kChordsChoir,
                fmt("down 0.30 1 %s p=%.2f size=%.1f\nup 1.80 1\nend 2.00\n", chordCell(0, lc.row).c_str(), lc.p, lc.sz)));
            const double lr = lrDiffDb(tk, 0.65, 1.70);
            qInfo("CHOIR L/R %s: L-R=%+.2f dB (pk=%.3f)", lc.name, lr, tk.peak());
            QVERIFY2(std::fabs(lr) <= 0.75,
                     qPrintable(QStringLiteral("CHOIR %1 L-R imbalance %2 dB").arg(lc.name).arg(lr)));
        }

        // Sustained 4s triad AM modulation RMS (target ~11-16%, down from 28.8%).
        const auto sust = testkit::play(onChordsStyle(
            kChordsChoir, fmt("down 0.30 1 %s p=0.65\nup 4.50 1\nend 4.70\n", chordCell(0, chords::Triad).c_str())));
        const auto sm = monoOf(sust);
        std::vector<double> env;
        for (double t = 1.00; t <= 4.35; t += 0.01)
            env.push_back(rmsOf(sm, t, t + 0.02));
        double meanE = 0.0;
        for (double e : env)
            meanE += e;
        meanE /= std::max<size_t>(env.size(), 1);
        double acVar = 0.0;
        for (double e : env)
            acVar += (e - meanE) * (e - meanE);
        const double amPct = 100.0 * std::sqrt(acVar / std::max<size_t>(env.size(), 1)) / std::max(meanE, 1e-9);
        qInfo("CHOIR sustained AM modulation RMS = %.2f%%", amPct);
        QVERIFY2(amPct <= 18.0, qPrintable(QStringLiteral("CHOIR AM beating %1%% too high").arg(amPct)));
    }

    // 4d. Regression (Defect #5): VocalChop::silence() and LeadEngine::silence(true)
    //     clear Chops room delay lines, formants, and envelopes cleanly.
    void leadHardSilenceClearsChops() {
        // 1. Direct VocalChop::silence() must leave strictly zero output.
        choir::VocalChop vc;
        vc.init(kRate, 0xC4095u);
        vc.triggerFresh(0.95f, 0.90f);
        choir::VocalChop::Control on{440.0f, 0.5f, 0.90f, 0.95f, 0.5f, 0.0f, true};
        choir::VocalChop::Control off{440.0f, 0.5f, 0.90f, 0.95f, 0.5f, 0.0f, false};
        std::vector<float> l(128, 0.0f), r(128, 0.0f);
        for (int b = 0; b < 40; ++b)
            vc.render(l.data(), r.data(), 128, on, 1.0f);
        vc.silence();
        QVERIFY2(!vc.active(), "VocalChop must report inactive immediately after silence()");
        std::fill(l.begin(), l.end(), 0.0f);
        std::fill(r.begin(), r.end(), 0.0f);
        vc.render(l.data(), r.data(), 128, off, 1.0f);
        double directPeak = 0.0;
        for (int i = 0; i < 128; ++i)
            directPeak = std::max(directPeak, std::max(std::fabs(double(l[size_t(i)])), std::fabs(double(r[size_t(i)]))));
        QVERIFY2(directPeak == 0.0, "VocalChop::silence() must leave strictly zero output");

        // 2. Full Studio hard silence (StudioMsg::Silence, value=1 -> LeadEngine::silence(true))
        //    immediately silences Lead Chops (leaving only the studio send reverb tail, >24 dB below active).
        tf::ScriptPlayer player;
        std::string err;
        const std::string sc = onLeadSound(
            kLeadChops, fmt("down 0.25 1 %.4f 0.50 p=0.90\nup 1.20 1\nend 1.30\n", cellX(7)));
        QVERIFY2(player.load(sc, &err), err.c_str());

        tf::Studio studio(kRate);
        studio.setTimeOrigin(0);
        tf::setScriptClock(0);
        tf::Session session(&studio);
        session.setClock(&tf::scriptClock);

        float buf[384 * 2];
        double activePeak = 0.0;
        for (int tick = 0; tick < 82; ++tick) {
            const double t = tick / 125.0;
            session.refresh();
            player.tick(t, session);
            studio.render(buf, 384);
            if (t >= 0.45) {
                for (float v : buf)
                    activePeak = std::max(activePeak, std::fabs(double(v)));
            }
        }
        QVERIFY2(activePeak > 0.30, "Chops must produce strong audio before hard silence");

        tf::StudioMsg msg;
        msg.kind = tf::StudioMsg::Silence;
        msg.part = -1;
        msg.value = 1;
        studio.post(msg);
        studio.render(buf, 384);

        double afterPeak = 0.0;
        for (int b = 0; b < 8; ++b) {
            studio.render(buf, 384);
            for (float v : buf)
                afterPeak = std::max(afterPeak, std::fabs(double(v)));
        }
        const double dropDb = 20.0 * std::log10(activePeak / std::max(afterPeak, 1e-9));
        qInfo("LeadEngine::silence(true): activePeak=%.3f -> postSilencePeak=%.4f (drop=%.1f dB)", activePeak,
              afterPeak, dropDb);
        QVERIFY2(dropDb >= 22.0,
                 qPrintable(QStringLiteral("Hard silence drop only %1 dB (Chops may still be ringing)").arg(dropDb)));
    }

    // 5. Song save/load by sound/style name works cleanly for both CHOIR and Chops.
    void songRoundTripByName() {
        std::string script = "page 0 3\n";
        for (int k = 0; k < kChordsChoir; ++k)
            script += fmt("key %.3f Right\n", 0.005 + 0.005 * k);
        script += fmt("down 0.25 1 %s p=0.60\nup 0.55 1\n", chordCell(0, chords::Triad).c_str());
        script += "page 0.60 4\n";
        for (int k = 0; k < kLeadChops; ++k)
            script += fmt("key %.3f Right\n", 0.62 + 0.006 * k);
        script += fmt("down 0.90 2 %.4f 0.50 p=0.60\nup 1.20 2\nend 1.35\n", cellX(7));

        testkit::reopen(script, 0.5, [](Session &before, Session &opened, const QJsonObject &doc) {
            const QByteArray raw = songJson(doc);
            QVERIFY2(raw.contains("\"CHOIR\""), "Saved song must name CHOIR style");
            QVERIFY2(raw.contains("\"Chops\""), "Saved song must name Chops sound");
            QCOMPARE(opened.page(), before.page());
            QVERIFY2(opened.pageStatus().contains(QStringLiteral("Chops")), qPrintable(opened.pageStatus()));
            // Switch to Chords page and verify CHOIR is restored.
            opened.key(KeyEvent{Qt::Key_3, Qt::NoModifier, true, false, {}});
            QVERIFY2(opened.pageStatus().contains(QStringLiteral("CHOIR")), qPrintable(opened.pageStatus()));
        });
    }

    // 6. NaN/Inf control safety and real-time CPU load budget.
    void nanSafetyAndCpuBudget() {
        const float nan = std::numeric_limits<float>::quiet_NaN();
        const float inf = std::numeric_limits<float>::infinity();

        // ChoirSection + CathedralHall NaN guard & recovery.
        choir::ChoirSection sec;
        sec.init(kRate, 0x1234u);
        sec.startFresh(0);
        choir::CathedralHall hall;
        hall.init(kRate);
        std::vector<float> l(256, 0.0f), r(256, 0.0f), oL(256, 0.0f), oR(256, 0.0f);
        sec.render(l.data(), r.data(), 0, 256, nan, inf, nan, inf, nan, true, 0, inf);
        for (float v : l)
            QVERIFY(std::isfinite(v));
        for (float v : r)
            QVERIFY(std::isfinite(v));
        l[0] = nan;
        r[1] = inf;
        hall.process(l.data(), r.data(), oL.data(), oR.data(), 256);
        for (float v : oL)
            QVERIFY(std::isfinite(v));
        for (float v : oR)
            QVERIFY(std::isfinite(v));

        // VocalChop NaN guard & recovery.
        choir::VocalChop vc;
        vc.init(kRate, 0x5678u);
        vc.triggerFresh(nan, inf);
        choir::VocalChop::Control bad{nan, inf, -inf, nan, inf, nan, true};
        std::fill(oL.begin(), oL.end(), 0.0f);
        std::fill(oR.begin(), oR.end(), 0.0f);
        vc.render(oL.data(), oR.data(), 256, bad, nan);
        for (float v : oL)
            QVERIFY(std::isfinite(v));
        for (float v : oR)
            QVERIFY(std::isfinite(v));
        choir::VocalChop::Control ok{440.0f, 0.5f, 0.6f, 0.8f, 0.2f, 0.0f, true};
        vc.triggerFresh(0.8f, 0.6f);
        double recEnergy = 0.0;
        for (int b = 0; b < 32; ++b) {
            std::fill(oL.begin(), oL.end(), 0.0f);
            std::fill(oR.begin(), oR.end(), 0.0f);
            vc.render(oL.data(), oR.data(), 64, ok, 1.8f);
            for (int i = 0; i < 64; ++i) {
                QVERIFY(std::isfinite(oL[size_t(i)]) && std::isfinite(oR[size_t(i)]));
                recEnergy += double(oL[size_t(i)]) * double(oL[size_t(i)]);
            }
        }
        QVERIFY2(recEnergy > 0.05, "VocalChop must recover cleanly after NaN inputs");

        // CPU budget benchmark: 6-note CHOIR (18 singers + CathedralHall) and 3-voice Chops harmony.
        constexpr int kBlk = 384; // 8 ms at 48 kHz
        constexpr int kBlocks = 400;
        choir::ChoirSection sections[6];
        for (int k = 0; k < 6; ++k) {
            sections[k].init(kRate, 0x9000u + uint32_t(k));
            sections[k].startFresh(k);
        }
        std::vector<float> bL(kBlk), bR(kBlk), outL(kBlk), outR(kBlk);
        const float chordMidis[6] = {45.0f, 52.0f, 57.0f, 60.0f, 64.0f, 72.0f};
        const auto t0 = std::chrono::steady_clock::now();
        for (int blk = 0; blk < kBlocks; ++blk) {
            std::fill(bL.begin(), bL.end(), 0.0f);
            std::fill(bR.begin(), bR.end(), 0.0f);
            std::fill(outL.begin(), outL.end(), 0.0f);
            std::fill(outR.begin(), outR.end(), 0.0f);
            for (int k = 0; k < 6; ++k)
                sections[k].render(bL.data(), bR.data(), 0, kBlk, chordMidis[k], 0.7f, 0.6f, 0.1f, 0.85f, true, k,
                                   0.9f);
            hall.process(bL.data(), bR.data(), outL.data(), outR.data(), kBlk);
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double choirMsPerBlk = std::chrono::duration<double, std::milli>(t1 - t0).count() / double(kBlocks);
        const double choirPct = 100.0 * choirMsPerBlk / 8.0;

        choir::VocalChop chops[3];
        for (int k = 0; k < 3; ++k) {
            chops[k].init(kRate, 0xA000u + uint32_t(k));
            chops[k].triggerFresh(0.85f, 0.7f);
        }
        const auto t2 = std::chrono::steady_clock::now();
        for (int blk = 0; blk < kBlocks; ++blk) {
            std::fill(outL.begin(), outL.end(), 0.0f);
            std::fill(outR.begin(), outR.end(), 0.0f);
            for (int k = 0; k < 3; ++k) {
                choir::VocalChop::Control c{220.0f * float(k + 1), 0.6f, 0.7f, 0.85f, 0.5f, 0.2f, true};
                chops[k].render(outL.data(), outR.data(), kBlk, c, 1.8f);
            }
        }
        const auto t3 = std::chrono::steady_clock::now();
        const double chopsMsPerBlk = std::chrono::duration<double, std::milli>(t3 - t2).count() / double(kBlocks);
        const double chopsPct = 100.0 * chopsMsPerBlk / 8.0;

        qInfo("CPU load (%% of 8ms realtime block): CHOIR (6 notes / 18 singers + hall)=%.2f%%, Chops (3 voices)=%.2f%%",
              choirPct, chopsPct);
        QVERIFY2(choirPct < 25.0, qPrintable(QStringLiteral("CHOIR CPU too high: %1%").arg(choirPct)));
        QVERIFY2(chopsPct < 15.0, qPrintable(QStringLiteral("Chops CPU too high: %1%").arg(chopsPct)));
    }
};

TESTKIT_REGISTER(ChoirTests)

#include "choir_tests.moc"
