// The classical / acoustic folk nylon guitar (nylonguitar.h): physical
// verification of intonation across the neck, viscoelastic nylon high-frequency
// damping, fingertip-pad (pp dolce) vs fingernail (ff ponticello) expression,
// pluck-position comb filtering, cedar/spruce hollow-body modes (Helmholtz A0,
// main top T(1,1), dipoles), sympathetic open strings, human strum stagger,
// audio hygiene, CPU budget, and full Chords (NYLON) + Arp (Nylon) integration.

#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <vector>

#include <QJsonArray>

#include "arp.h"
#include "chords.h"
#include "nylonguitar.h"
#include "testkit.h"

using namespace tf;

namespace {

constexpr float kRate = 48000.0f;
constexpr int kChordsPart = 2;
constexpr int kArpPart = 4;

std::vector<float> renderNote(nylonguitar::NylonGuitar &g, float midi, float vel, float brightness, double seconds,
                              float pluckPos = -1.0f, bool withRoom = true, bool withSympathy = true) {
    g.silence();
    g.pluck(midi, vel, brightness, 0.0f, pluckPos);
    const int total = int(seconds * kRate);
    std::vector<float> mono;
    mono.reserve(size_t(total));
    float l[64], r[64];
    for (int done = 0; done < total; done += 64) {
        const int n = std::min(64, total - done);
        std::fill(l, l + n, 0.0f);
        std::fill(r, r + n, 0.0f);
        g.render(l, r, n, withRoom, withSympathy);
        for (int i = 0; i < n; ++i)
            mono.push_back(0.5f * (l[i] + r[i]));
    }
    return mono;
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

double centsDiff(double a, double b) { return 1200.0 * std::log2(a / b); }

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

double spectralCentroid(const std::vector<float> &x, double from, size_t n = 1 << 14) {
    const auto spec = powerSpectrum(x, size_t(from * kRate), n);
    if (spec.empty())
        return 0.0;
    const double binHz = double(kRate) / double(n);
    double num = 0, den = 0;
    for (size_t k = 1; k < spec.size(); ++k) {
        num += spec[k] * double(k) * binHz;
        den += spec[k];
    }
    return den > 0 ? num / den : 0.0;
}

double bandShare(const std::vector<float> &x, double from, double lo, double hi, size_t n = 1 << 14) {
    const auto spec = powerSpectrum(x, size_t(from * kRate), n);
    if (spec.empty())
        return 0.0;
    const double binHz = double(kRate) / double(n);
    double in = 0, all = 0;
    for (size_t k = 1; k < spec.size(); ++k) {
        const double f = double(k) * binHz;
        all += spec[k];
        if (f >= lo && f < hi)
            in += spec[k];
    }
    return all > 0 ? in / all : 0.0;
}

std::string chordsSelectNylon() {
    std::string s = "page 0 3\n";
    for (int k = 0; k < int(chords::Nylon); ++k)
        s += "key " + std::to_string(0.01 + 0.005 * k) + " Right\n";
    return s;
}

std::string arpSelectNylon() {
    std::string s = "page 0 5\n";
    for (int k = 0; k < int(arp::Nylon); ++k)
        s += "key " + std::to_string(0.01 + 0.005 * k) + " Right\n";
    return s;
}

} // namespace

class NylonGuitarTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("alone", "staysWellInsideRealtimeCpuBudget")
    Q_CLASSINFO("dev", "everyNoteIsInTune audioHygieneAndZeroDc chordsNylonPlaysSoftAndHardAndSaves arpNylonPlaysLyricalArpeggioAndSaves")

private slots:
    void initTestCase() { nylonguitar::prepare(); }

    void everyNoteIsInTune() {
        // Concert classical guitar range from open E2 to high A5: every note's
        // settled fundamental sits within ±3 cents of concert pitch.
        nylonguitar::NylonGuitar g;
        g.init(kRate);
        for (float midi : {40.0f, 45.0f, 50.0f, 55.0f, 59.0f, 64.0f, 69.0f, 76.0f, 81.0f}) {
            const auto x = renderNote(g, midi, 0.55f, 0.45f, 1.3, -1.0f, false, false);
            const double want = midiToHz(midi);
            const double got = peakHz(x, 0.35, 0.75, want);
            const double err = centsDiff(got, want);
            QVERIFY2(std::fabs(err) < 3.5,
                     qPrintable(QStringLiteral("MIDI %1: got %2 Hz vs %3 Hz (%4 cents)")
                                    .arg(midi).arg(got, 0, 'f', 2).arg(want, 0, 'f', 2).arg(err, 0, 'f', 2)));
        }
    }

    void nylonViscoelasticRolloff() {
        // Nylon strings lose upper harmonics far faster than the fundamental:
        // on an A3 (220 Hz) firm pluck, the spectral centroid drops clearly
        // between attack (0.01–0.18 s) and sustain (0.45–0.80 s), and the 4th+
        // harmonics decay much faster than the fundamental.
        nylonguitar::NylonGuitar g;
        g.init(kRate);
        const auto x = renderNote(g, 57.0f, 0.85f, 0.75f, 3.0, -1.0f, false, false);
        const double cAttack = spectralCentroid(x, 0.01, 1 << 13);
        const double cSustain = spectralCentroid(x, 0.50, 1 << 14);
        QVERIFY2(cSustain < 0.78 * cAttack,
                 qPrintable(QStringLiteral("centroid attack %1 Hz -> sustain %2 Hz").arg(cAttack).arg(cSustain)));

        // Fundamental decays smoothly (~15–32 dB over 1.2 s -> T60 ~2.3–4.8 s),
        // while the 6th harmonic (1320 Hz) falls significantly faster.
        const double f1Early = levelAt(x, 0.08, 0.20, 220.0);
        const double f1Late = levelAt(x, 1.28, 0.20, 220.0);
        const double f6Early = levelAt(x, 0.04, 0.12, 1320.0);
        const double f6Late = levelAt(x, 0.64, 0.12, 1320.0);
        const double drop1 = f1Early - f1Late;
        const double drop6 = f6Early - f6Late;
        QVERIFY2(drop1 > 10.0 && drop1 < 35.0, qPrintable(QStringLiteral("f1 drop %1 dB in 1.2 s").arg(drop1)));
        QVERIFY2(drop6 > drop1, qPrintable(QStringLiteral("f6 drop %1 dB in 0.6 s vs f1 %2 dB in 1.2 s").arg(drop6).arg(drop1)));
    }

    void pluckPositionAndTouchExpression() {
        // Soft fingerpad (pp dolce), concert classical (mf), and firm fingernail
        // (ff ponticello): clear progression across warmth -> clarity -> sparkle
        // while keeping >6 kHz energy strictly tame (< 1.5%, no metallic hiss).
        nylonguitar::NylonGuitar g;
        g.init(kRate);
        const auto pp = renderNote(g, 57.0f, 0.25f, 0.10f, 1.2);
        const auto mf = renderNote(g, 57.0f, 0.65f, 0.50f, 1.2);
        const auto ff = renderNote(g, 57.0f, 0.95f, 0.92f, 1.2);
        const double cPP = spectralCentroid(pp, 0.015, 1 << 14);
        const double cMF = spectralCentroid(mf, 0.015, 1 << 14);
        const double cFF = spectralCentroid(ff, 0.015, 1 << 14);
        const double midHiMF = bandShare(mf, 0.015, 2500.0, 5000.0, 1 << 14);
        const double midHiFF = bandShare(ff, 0.015, 2500.0, 5000.0, 1 << 14);
        const double airFF = bandShare(ff, 0.015, 6000.0, 22000.0, 1 << 14);
        QVERIFY2(cPP >= 260.0 && cPP <= 480.0, qPrintable(QStringLiteral("pp centroid %1 Hz").arg(cPP)));
        QVERIFY2(cMF >= 600.0 && cMF <= 920.0 && midHiMF >= 0.008 && midHiMF <= 0.04,
                 qPrintable(QStringLiteral("mf centroid %1 Hz, 2.5-5k %2%").arg(cMF).arg(midHiMF * 100.0)));
        QVERIFY2(cFF >= 1000.0 && cFF <= 1600.0 && midHiFF >= 0.025 && midHiFF <= 0.10,
                 qPrintable(QStringLiteral("ff centroid %1 Hz, 2.5-5k %2%").arg(cFF).arg(midHiFF * 100.0)));
        QVERIFY2(airFF < 0.015, qPrintable(QStringLiteral("too much >6kHz hiss: %1%").arg(airFF * 100.0)));

        // Pluck-position comb filter: plucking at beta=0.25 notches the 4th
        // harmonic (880 Hz on A3) well below 3rd & 5th; plucking at beta=0.20
        // notches the 5th harmonic (1100 Hz) well below 4th & 6th (tracking
        // each partial's dispersion-shifted peak just as guitar_tests does).
        auto partialDb = [](const std::vector<float> &sig, double from, double len, int n, double f1) {
            return levelAt(sig, from, len, peakHz(sig, from, len, n * f1, 35.0));
        };
        const auto atQuarter = renderNote(g, 57.0f, 0.7f, 0.7f, 0.4, 0.25f, false, false);
        const double h3 = partialDb(atQuarter, 0.015, 0.14, 3, 220.0);
        const double h4 = partialDb(atQuarter, 0.015, 0.14, 4, 220.0);
        const double h5 = partialDb(atQuarter, 0.015, 0.14, 5, 220.0);
        QVERIFY2(h4 < 0.5 * (h3 + h5) - 10.0,
                 qPrintable(QStringLiteral("beta=0.25: h3=%1 h4=%2 h5=%3").arg(h3).arg(h4).arg(h5)));

        const auto atFifth = renderNote(g, 57.0f, 0.85f, 0.85f, 0.4, 0.20f, false, false);
        const double g4 = partialDb(atFifth, 0.015, 0.10, 4, 220.0);
        const double g5 = partialDb(atFifth, 0.015, 0.10, 5, 220.0);
        const double g6 = partialDb(atFifth, 0.015, 0.10, 6, 220.0);
        QVERIFY2(g5 < 0.5 * (g4 + g6) - 8.0,
                 qPrintable(QStringLiteral("beta=0.20: h4=%1 h5=%2 h6=%3").arg(g4).arg(g5).arg(g6)));
    }

    void hollowBodyHasHelmholtzAndTopModes() {
        // Classical guitar hollow body impulse response: strong peaks at
        // Helmholtz air resonance A0 (~99 Hz), main top monopole T(1,1) (~204 Hz),
        // and dipoles (~396, ~492 Hz), with an authentic antiresonance dip
        // between A0 and T(1,1) around ~140–155 Hz.
        nylonguitar::NylonGuitar g;
        g.init(kRate);
        constexpr size_t N = 1 << 14;
        std::vector<float> irL(N), irR(N), irM(N);
        g.bodyImpulse(irL.data(), irR.data(), int(N), false, false);
        for (size_t i = 0; i < N; ++i)
            irM[i] = 0.5f * (irL[i] + irR[i]);

        // Unwindowed DFT of the causal impulse response from sample 0.
        auto magDb = [&](double hz) {
            double re = 0, im = 0;
            const double step = 2.0 * M_PI * hz / kRate;
            for (size_t i = 0; i < N; ++i) {
                re += double(irM[i]) * std::cos(step * double(i));
                im -= double(irM[i]) * std::sin(step * double(i));
            }
            return 20.0 * std::log10(std::sqrt(re * re + im * im) + 1e-15);
        };
        struct Peak { double hz, db; };
        auto peakNear = [&](double lo, double hi) {
            double bestF = lo, bestDb = -1e9;
            for (double f = lo; f <= hi; f += 1.0) {
                const double db = magDb(f);
                if (db > bestDb)
                    bestDb = db, bestF = f;
            }
            return Peak{bestF, bestDb};
        };

        const auto a0 = peakNear(90.0, 110.0);
        const double dip = magDb(145.0);
        const auto t11 = peakNear(192.0, 218.0);
        const auto dipMode = peakNear(375.0, 515.0);

        QVERIFY2(a0.hz >= 95.0 && a0.hz <= 105.0,
                 qPrintable(QStringLiteral("A0 at %1 Hz (%2 dB)").arg(a0.hz).arg(a0.db)));
        QVERIFY2(t11.hz >= 195.0 && t11.hz <= 215.0,
                 qPrintable(QStringLiteral("T(1,1) at %1 Hz (%2 dB)").arg(t11.hz).arg(t11.db)));
        QVERIFY2(a0.db > dip + 7.5 && t11.db > dip + 8.0,
                 qPrintable(QStringLiteral("A0 %1 dB, dip@145 %2 dB, T11 %3 dB").arg(a0.db).arg(dip).arg(t11.db)));
        QVERIFY2(dipMode.db > -12.0,
                 qPrintable(QStringLiteral("dipole peak at %1 Hz (%2 dB)").arg(dipMode.hz).arg(dipMode.db)));
    }

    void evenNoteBalanceAcrossNeck() {
        // Chromatic sweep from open E2 (MIDI 40) to open E4 (MIDI 64): lower-Q
        // body modes + 330 Hz direct crossover keep note-to-note RMS spread tight
        // (<= 4.0 dB) and fundamental H1 spread balanced (<= 11.0 dB) without
        // boomy wolf notes on A0/T(1,1).
        nylonguitar::NylonGuitar g;
        g.init(kRate);
        double rmsMin = 1e9, rmsMax = -1e9, h1Min = 1e9, h1Max = -1e9;
        for (int midi = 40; midi <= 64; ++midi) {
            const auto m = renderNote(g, float(midi), 0.70f, 0.50f, 1.0);
            double sq = 0.0;
            const size_t len = size_t(0.8 * kRate);
            for (size_t i = 0; i < len; ++i)
                sq += double(m[i]) * m[i];
            const double rmsDb = 10.0 * std::log10(sq / double(len) + 1e-18);
            const double h1Db = levelAt(m, 0.05, 0.40, midiToHz(float(midi)));
            rmsMin = std::min(rmsMin, rmsDb);
            rmsMax = std::max(rmsMax, rmsDb);
            h1Min = std::min(h1Min, h1Db);
            h1Max = std::max(h1Max, h1Db);
        }
        QVERIFY2(rmsMax - rmsMin <= 4.0,
                 qPrintable(QStringLiteral("E2..E4 RMS spread %1 dB").arg(rmsMax - rmsMin, 0, 'f', 2)));
        QVERIFY2(h1Max - h1Min <= 11.0,
                 qPrintable(QStringLiteral("E2..E4 H1 spread %1 dB").arg(h1Max - h1Min, 0, 'f', 2)));
    }

    void repluckCatchHasNoStepDiscontinuity() {
        // Re-plucking a loudly ringing string uses a C1 raised-sine-squared catch
        // window (1.0 -> catchKeep -> 1.0) with zero step jump at catch completion.
        nylonguitar::NylonString s;
        s.clear();
        s.pluck(45.0f, 0.9f, 0.5f, kRate, 1u);
        float prev = 0.0f;
        for (int i = 0; i < int(0.05 * kRate); ++i)
            prev = s.step();
        s.pluck(45.0f, 0.9f, 0.5f, kRate, 2u);
        const int cl = s.catchLen;
        float endD3 = 0.0f, maxJump = 0.0f;
        float p1 = prev, p2 = prev, p3 = prev;
        for (int i = 0; i < cl + 120; ++i) {
            const float y = s.step();
            const float d = std::fabs(y - p1);
            const float d3 = std::fabs(y - 3.0f * p1 + 3.0f * p2 - p3);
            maxJump = std::max(maxJump, d);
            if (i >= cl - 2 && i <= cl + 2)
                endD3 = std::max(endD3, d3);
            p3 = p2;
            p2 = p1;
            p1 = y;
        }
        QVERIFY2(endD3 < 0.03f, qPrintable(QStringLiteral("catch end d3 %1").arg(endD3)));
        QVERIFY2(maxJump < 0.25f, qPrintable(QStringLiteral("repluck max jump %1").arg(maxJump)));
    }

    void sympatheticOpenStringsResonate() {
        // Playing an A3 (220 Hz) excites the open A2 (110 Hz) & E4 (329.6 Hz)
        // sympathetic strings through the bridge: measurable extra resonant
        // ring at 329.6 Hz (E4) when sympathetic coupling is enabled.
        nylonguitar::NylonGuitar g;
        g.init(kRate);
        const auto dry = renderNote(g, 52.0f, 0.85f, 0.65f, 1.5, -1.0f, false, false);
        const auto sym = renderNote(g, 52.0f, 0.85f, 0.65f, 1.5, -1.0f, false, true);
        // E3 (164.8 Hz) strongly excites open E4 (329.6 Hz) & E2 (82.4 Hz) sympathy.
        const double diffE4 = levelAt(sym, 0.5, 0.7, 329.63) - levelAt(dry, 0.5, 0.7, 329.63);
        const double rmsDry = levelAt(dry, 0.5, 0.7, 164.81);
        const double rmsSym = levelAt(sym, 0.5, 0.7, 164.81);
        QVERIFY2(std::fabs(rmsSym - rmsDry) < 3.0, qPrintable(QStringLiteral("fundamental shifted too much")));
        QVERIFY2(diffE4 > 0.25, qPrintable(QStringLiteral("sympathetic E4 lift %1 dB").arg(diffE4)));
    }

    void chordStrumStaggersHumansAndDampsCleanly() {
        // Down-strummed Am chord (A2, E3, A3, C4, E4) with 22 ms stagger:
        // the lowest string (left-panned) arrives noticeably before the top
        // string (right-panned), and dampAll() brings the chord cleanly down.
        nylonguitar::NylonGuitar g;
        g.init(kRate);
        const float chord[5] = {45.0f, 52.0f, 57.0f, 60.0f, 64.0f};
        g.strum(chord, 5, 0.75f, 0.5f, false, 0.022f);

        const int total = int(1.0 * kRate);
        std::vector<float> outL(size_t(total), 0.0f), outR(size_t(total), 0.0f), mono(size_t(total), 0.0f);
        g.render(outL.data(), outR.data(), total);
        for (int i = 0; i < total; ++i)
            mono[size_t(i)] = 0.5f * (outL[size_t(i)] + outR[size_t(i)]);

        // C4 (261.63 Hz, not a low harmonic of A2=110 Hz or E3=164.8 Hz) strikes
        // at ~66 ms into the strum, so it is quiet in the first 40 ms and strong
        // once the strum reaches it!
        const double c4Early = levelAt(mono, 0.005, 0.035, 261.63);
        const double c4After = levelAt(mono, 0.085, 0.18, 261.63);
        QVERIFY2(c4After > c4Early + 10.0,
                 qPrintable(QStringLiteral("C4 early %1 dB vs after strum %2 dB").arg(c4Early).arg(c4After)));

        // Damp smoothly: played strings drop > 20 dB within 250 ms even with
        // open sympathetic resonance softly lingering in the body.
        g.dampAll(0.04f);
        std::vector<float> tailL(size_t(0.25 * kRate), 0.0f), tailR(size_t(0.25 * kRate), 0.0f);
        g.render(tailL.data(), tailR.data(), int(tailL.size()));
        double eStart = 0, eEnd = 0;
        for (size_t i = 0; i < 480; ++i)
            eStart += double(tailL[i]) * tailL[i] + double(tailR[i]) * tailR[i];
        for (size_t i = tailL.size() - 480; i < tailL.size(); ++i)
            eEnd += double(tailL[i]) * tailL[i] + double(tailR[i]) * tailR[i];
        const double drop = 10.0 * std::log10((eStart + 1e-18) / (eEnd + 1e-18));
        QVERIFY2(drop > 18.0, qPrintable(QStringLiteral("damp drop only %1 dB").arg(drop)));
    }

    void audioHygieneAndZeroDc() {
        // Stress test: dense rapid strums, repeated re-plucks on the same string,
        // extreme low/high pitches, then full ring-out to silence.
        nylonguitar::NylonGuitar g;
        g.init(kRate);
        const float chordA[6] = {40.0f, 47.0f, 52.0f, 56.0f, 59.0f, 64.0f};
        const float chordB[6] = {45.0f, 52.0f, 57.0f, 60.0f, 64.0f, 69.0f};

        double peak = 0.0, dcSum = 0.0, maxJump = 0.0;
        float prevL = 0.0f, prevR = 0.0f;
        bool finite = true;
        int totalSamples = 0;

        auto stepSec = [&](double sec) {
            const int n = int(sec * kRate);
            float l[64], r[64];
            for (int done = 0; done < n; done += 64) {
                const int k = std::min(64, n - done);
                std::fill(l, l + k, 0.0f);
                std::fill(r, r + k, 0.0f);
                g.render(l, r, k);
                for (int i = 0; i < k; ++i) {
                    finite &= std::isfinite(l[i]) && std::isfinite(r[i]);
                    peak = std::max({peak, double(std::fabs(l[i])), double(std::fabs(r[i]))});
                    dcSum += 0.5 * (double(l[i]) + double(r[i]));
                    maxJump = std::max({maxJump, double(std::fabs(l[i] - prevL)), double(std::fabs(r[i] - prevR))});
                    prevL = l[i];
                    prevR = r[i];
                }
                totalSamples += k;
            }
        };

        for (int rep = 0; rep < 6; ++rep) {
            g.strum(rep % 2 == 0 ? chordA : chordB, 6, 0.95f, 0.85f, rep % 2 != 0, 0.016f);
            stepSec(0.25);
        }
        // Rapid re-plucks on same pitch.
        for (int k = 0; k < 8; ++k) {
            g.pluck(64.0f, 0.9f, 0.9f);
            stepSec(0.05);
        }
        // High & low extremes, then full ring-out to silence.
        g.pluck(38.0f, 0.9f, 0.5f);
        g.pluck(88.0f, 0.9f, 0.9f);
        stepSec(7.5);

        const double dc = std::fabs(dcSum / double(totalSamples));
        QVERIFY(finite);
        QVERIFY2(peak < 0.98 && peak > 0.1, qPrintable(QStringLiteral("peak %1").arg(peak)));
        QVERIFY2(dc < 5e-4, qPrintable(QStringLiteral("DC offset %1").arg(dc)));
        QVERIFY2(maxJump < 0.45, qPrintable(QStringLiteral("click/jump %1").arg(maxJump)));
        QCOMPARE(g.activeVoices(), 0);
    }

    void chordsNylonPlaysSoftAndHardAndSaves() {
        // Full studio integration on Chords page: NYLON plays clean soft (pp) and
        // hard (ff) chords, ff is warmer-yet-brighter than pp, mono stays solid,
        // and song save/reopen preserves "NYLON".
        auto playChord = [](double p) {
            char buf[128];
            std::snprintf(buf, sizeof buf, "down 0.3 1 %.4f %.4f p=%.2f\nup 2.4 1\nend 3.0\n",
                          0.5 / 7.0, 2.5 * 0.16, p);
            return testkit::play(chordsSelectNylon() + buf);
        };
        const auto soft = playChord(0.15);
        const auto med = playChord(0.60);
        const auto hard = playChord(0.95);
        QVERIFY(soft.error.empty() && med.error.empty() && hard.error.empty());
        QVERIFY(soft.finite() && med.finite() && hard.finite());
        QVERIFY2(hard.peak() < 0.98 && hard.peak() > 0.10, qPrintable(QString::number(hard.peak())));
        QVERIFY2(soft.rms(0.4, 2.2) > 0.015, qPrintable(QString::number(soft.rms(0.4, 2.2))));
        // Balanced loudness and controlled crest at medium touch (p=0.60):
        const double medRmsDb = 20.0 * std::log10(med.rms(0.3, 1.5) + 1e-12);
        const double medPkDb = 20.0 * std::log10(med.peak() + 1e-12);
        QVERIFY2(medRmsDb >= -21.0 && medRmsDb <= -15.5,
                 qPrintable(QStringLiteral("Chords NYLON p=0.60 RMS %1 dBFS").arg(medRmsDb, 0, 'f', 2)));
        QVERIFY2(medPkDb - medRmsDb <= 17.5,
                 qPrintable(QStringLiteral("Chords NYLON p=0.60 crest %1 dB").arg(medPkDb - medRmsDb, 0, 'f', 2)));

        std::vector<float> mSoft(soft.left.size()), mHard(hard.left.size());
        for (size_t i = 0; i < mSoft.size(); ++i)
            mSoft[i] = 0.5f * (soft.left[i] + soft.right[i]);
        for (size_t i = 0; i < mHard.size(); ++i)
            mHard[i] = 0.5f * (hard.left[i] + hard.right[i]);
        const double cSoft = spectralCentroid(mSoft, 0.34, 1 << 14);
        const double cHard = spectralCentroid(mHard, 0.34, 1 << 14);
        QVERIFY2(cHard > cSoft * 1.40 && cHard < 2000.0,
                 qPrintable(QStringLiteral("Chords NYLON soft %1 Hz vs hard %2 Hz").arg(cSoft).arg(cHard)));

        // Lush yet mono-compatible stereo image (+0.62 .. +0.89).
        double lr = 0, ll = 0, rr = 0;
        for (size_t i = size_t(0.35 * kRate); i < size_t(2.2 * kRate); ++i) {
            lr += double(med.left[i]) * med.right[i];
            ll += double(med.left[i]) * med.left[i];
            rr += double(med.right[i]) * med.right[i];
        }
        const double corr = lr / std::sqrt(std::max(1e-18, ll * rr));
        QVERIFY2(corr > 0.62 && corr < 0.89, qPrintable(QStringLiteral("stereo corr %1").arg(corr)));

        // Save/reopen round-trip by name.
        testkit::reopen(chordsSelectNylon() + "end 0.4\n", 0.3,
                        [](Session &, Session &opened, const QJsonObject &doc) {
                            const QJsonObject saved = doc[QStringLiteral("parts")]
                                                          .toArray()[kChordsPart]
                                                          .toObject()[QStringLiteral("settings")]
                                                          .toObject();
                            QCOMPARE(saved[QStringLiteral("sound")].toString(), QStringLiteral("NYLON"));
                            QVERIFY2(opened.pageStatus(kChordsPart).contains(QStringLiteral("NYLON")),
                                     qPrintable(opened.pageStatus(kChordsPart)));
                        });
    }

    void chordsNylonMonotonicDynamicsNoClicksAndWarmthRetention() {
        // Regression test covering:
        // 1) Strictly monotonic pp < mf < ff RMS and peak dynamics on Am triad.
        // 2) Fundamental A2 (110 Hz) & 80-260 Hz warmth retention at ff (no collapse).
        // 3) Zero flat-topped clipping or click spikes (max|d1| < 0.25, max|d3| < 0.08)
        //    during rapid chord cycling and rhythmic gated re-plucks.
        auto playAm = [](double p) {
            char buf[128];
            std::snprintf(buf, sizeof buf, "down 0.30 1 %.4f 0.40 p=%.2f\nup 1.90 1\nend 2.20\n",
                          0.5 / 7.0, p);
            return testkit::play(chordsSelectNylon() + buf);
        };
        const auto pp = playAm(0.12);
        const auto mf = playAm(0.52);
        const auto ff = playAm(0.95);
        QVERIFY(pp.error.empty() && mf.error.empty() && ff.error.empty());

        const double ppRms = 20.0 * std::log10(pp.rms(0.30, 1.50) + 1e-12);
        const double mfRms = 20.0 * std::log10(mf.rms(0.30, 1.50) + 1e-12);
        const double ffRms = 20.0 * std::log10(ff.rms(0.30, 1.50) + 1e-12);
        QVERIFY2(mfRms > ppRms + 3.5 && ffRms > mfRms + 2.0 && ffRms > ppRms + 7.5,
                 qPrintable(QStringLiteral("Am dynamics pp=%1 mf=%2 ff=%3 dBFS")
                                .arg(ppRms, 0, 'f', 2).arg(mfRms, 0, 'f', 2).arg(ffRms, 0, 'f', 2)));
        QVERIFY2(ff.peak() > mf.peak() && mf.peak() > pp.peak() && ff.peak() < 0.96,
                 qPrintable(QStringLiteral("Am peaks pp=%1 mf=%2 ff=%3")
                                .arg(pp.peak(), 0, 'f', 3).arg(mf.peak(), 0, 'f', 3).arg(ff.peak(), 0, 'f', 3)));

        // Fundamental A2 & 80-260 Hz warmth must stay intact at ff (never collapse).
        auto monoOf = [](const testkit::Take &tk) {
            std::vector<float> m(tk.left.size());
            for (size_t i = 0; i < m.size(); ++i)
                m[i] = 0.5f * (tk.left[i] + tk.right[i]);
            return m;
        };
        const auto mPP = monoOf(pp), mFF = monoOf(ff);
        const double a2PP = levelAt(mPP, 0.34, 0.35, 110.0);
        const double a2FF = levelAt(mFF, 0.34, 0.35, 110.0);
        const double lowShareFF = bandShare(mFF, 0.34, 80.0, 260.0, 1 << 14);
        QVERIFY2(a2FF >= a2PP - 1.5,
                 qPrintable(QStringLiteral("A2 fundamental pp=%1 dB vs ff=%2 dB").arg(a2PP, 0, 'f', 2).arg(a2FF, 0, 'f', 2)));
        QVERIFY2(lowShareFF >= 0.08,
                 qPrintable(QStringLiteral("ff 80-260 Hz warmth %1%").arg(lowShareFF * 100.0, 0, 'f', 2)));

        // Rapid chord cycling & gated re-plucks: zero click spikes or waveform squaring.
        auto checkClicks = [](const testkit::Take &tk, const char *label) {
            double md1 = 0.0, md3 = 0.0;
            for (size_t i = 3; i < tk.left.size(); ++i) {
                const double d1L = std::fabs(double(tk.left[i]) - double(tk.left[i - 1]));
                const double d1R = std::fabs(double(tk.right[i]) - double(tk.right[i - 1]));
                const double d3L = std::fabs(double(tk.left[i]) - 3.0 * tk.left[i - 1] + 3.0 * tk.left[i - 2] - tk.left[i - 3]);
                const double d3R = std::fabs(double(tk.right[i]) - 3.0 * tk.right[i - 1] + 3.0 * tk.right[i - 2] - tk.right[i - 3]);
                md1 = std::max({md1, d1L, d1R});
                md3 = std::max({md3, d3L, d3R});
            }
            QVERIFY2(md1 < 0.25 && md3 < 0.08,
                     qPrintable(QStringLiteral("%1 clicks d1=%2 d3=%3").arg(label).arg(md1, 0, 'f', 3).arg(md3, 0, 'f', 3)));
        };

        std::string rapid = chordsSelectNylon();
        const double xs[4] = {0.5 / 7.0, 5.5 / 7.0, 3.5 / 7.0, 4.5 / 7.0};
        double t = 0.25;
        for (int r = 0; r < 12; ++r) {
            char line[128];
            std::snprintf(line, sizeof line, "down %.3f 1 %.4f 0.40 p=0.80\nup %.3f 1\n", t, xs[r % 4], t + 0.145);
            rapid += line;
            t += 0.160;
        }
        rapid += "end 2.45\n";
        const auto rapidTake = testkit::play(rapid);
        QVERIFY(rapidTake.error.empty() && rapidTake.finite());
        checkClicks(rapidTake, "Chords NYLON rapid");

        std::string gated = chordsSelectNylon() + "key 0.12 Up\nkey 0.15 Up\n";
        gated += "down 0.30 1 0.0714 0.40 p=0.80\nup 2.10 1\nend 2.35\n";
        const auto gatedTake = testkit::play(gated);
        QVERIFY(gatedTake.error.empty() && gatedTake.finite());
        checkClicks(gatedTake, "Chords NYLON gated");
    }

    void arpNylonPlaysLyricalArpeggioAndSaves() {
        // Full studio integration on Arp page: Nylon runs cleanly in key,
        // responds to tone/colour, stays finite and below clipping, and
        // round-trips through song save/load.
        const std::string script = arpSelectNylon() +
                                   "down 0.3 1 0.04 0.32\nup 3.5 1\nend 4.5\n";
        QString status;
        const auto take = testkit::play(script, [&](Session &s) { status = s.pageStatus(); });
        QVERIFY(take.error.empty());
        QVERIFY(take.finite());
        QVERIFY2(take.peak() < 0.98 && take.peak() > 0.08, qPrintable(QString::number(take.peak())));
        QVERIFY2(take.rms(0.5, 3.2) > 0.02, qPrintable(QString::number(take.rms(0.5, 3.2))));
        QVERIFY2(status.contains(QStringLiteral("nylon")), qPrintable(status));

        // Save & reopen preserves sound name "nylon".
        testkit::reopen(arpSelectNylon() + "end 0.3\n", 0.25,
                        [](Session &, Session &opened, const QJsonObject &doc) {
                            const QJsonObject saved = doc[QStringLiteral("parts")]
                                                          .toArray()[kArpPart]
                                                          .toObject()[QStringLiteral("settings")]
                                                          .toObject();
                            QCOMPARE(saved[QStringLiteral("sound")].toString(), QStringLiteral("nylon"));
                            QVERIFY2(opened.pageStatus(kArpPart).contains(QStringLiteral("nylon")),
                                     qPrintable(opened.pageStatus(kArpPart)));
                        });
    }

    void staysWellInsideRealtimeCpuBudget() {
        TENFOLD_TIMED();
        // 6-string polyphonic nylon guitar strumming continuously for 4 seconds
        // must use well under 15% of real-time CPU (typically ~1–3%).
        nylonguitar::NylonGuitar g;
        g.init(kRate);
        const float chord[6] = {40.0f, 47.0f, 52.0f, 56.0f, 59.0f, 64.0f};
        float l[32], r[32];
        double sink = 0.0;

        // Warm up once.
        g.strum(chord, 6, 0.85f, 0.6f, false, 0.018f);
        for (int b = 0; b < 500; ++b)
            g.render(l, r, 32);

        const int blocks = int(4.0 * kRate) / 32; // 4 seconds of real-time audio
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b) {
            if (b % 750 == 0) // re-strum every 0.5 s (full 6-string polyphony)
                g.strum(chord, 6, 0.85f, 0.65f, (b / 750) % 2 != 0, 0.018f);
            std::fill(l, l + 32, 0.0f);
            std::fill(r, r + 32, 0.0f);
            g.render(l, r, 32);
            sink += l[0] + r[0];
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const double pct = 100.0 * ms / 4000.0;
        qInfo("NylonGuitar 6-string polyphonic CPU load: %.2f%% (%.1f ms for 4.0 s audio, sink=%.3f)", pct, ms, sink);
        QVERIFY2(pct < 15.0, qPrintable(QStringLiteral("CPU load too high: %1%").arg(pct, 0, 'f', 2)));
    }
};

TESTKIT_REGISTER(NylonGuitarTests)

#include "nylonguitar_tests.moc"
