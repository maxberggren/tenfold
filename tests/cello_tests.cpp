// Solo Bowed Cello (src/cello.h, Lead "Cello") and Chamber Strings
// (Chords "CHAMBER"): physical Helmholtz stick-slip bowing, measured cello
// body resonances (A0, B1-, B1+, chest, bridge hill), expressive pressure &
// bow-contact dynamics, organic attacks, vibrato & legato, audio hygiene,
// and real-time CPU budget.

#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string_view>
#include <vector>

#include "cello.h"
#include "chords.h"
#include "lead.h"
#include "offline.h"
#include "parts.h"
#include "testkit.h"

using namespace tf;

namespace {

constexpr float kRate = 48000.0f;
// Found by model: later Lead sounds (Aeolian, Helix, Pulsar) are listed after it.
int leadCelloIndex() {
    for (int i = 0; i < lead::kSounds; ++i)
        if (lead::sound(i).model == lead::Sound::Cello)
            return i;
    return lead::kSounds - 1;
}

const int kLeadCello = leadCelloIndex();
// Found by name: later styles (NYLON, FELT) are listed after it.
const int kChordsChamber = [] {
    for (int k = 0; k < chords::StyleCount; ++k)
        if (std::string_view(chords::styleDef(k).name) == "CHAMBER")
            return k;
    return chords::StyleCount - 1;
}();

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
        s += fmt("key %.3f Right\n", 0.005 + 0.010 * k);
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

// Power-weighted spectral centroid (Hz) over [from, from+len) via radix-2 DFT on a 4096-sample Hann window.
double centroidHz(const std::vector<float> &x, double from, int N = 4096) {
    const size_t a = size_t(from * kRate);
    if (a + size_t(N) > x.size())
        return 0.0;
    std::vector<double> re(size_t(N), 0.0), im(size_t(N), 0.0);
    for (int i = 0; i < N; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(N - 1));
        re[size_t(i)] = double(x[a + size_t(i)]) * w;
    }
    // In-place radix-2 Cooley-Tukey FFT.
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

// Harmonic-to-noise ratio (dB) around measured fundamental f0 over [from, from+N/kRate).
double hnrDb(const std::vector<float> &x, double from, double f0, int N = 16384) {
    const size_t a = size_t(from * kRate);
    if (a + size_t(N) > x.size() || f0 <= 20.0)
        return -100.0;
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
    double harm = 0.0, noise = 1e-24;
    const double df = double(kRate) / double(N);
    for (int k = 1; k < N / 2; ++k) {
        const double f = double(k) * df;
        if (f < 40.0 || f > 6000.0)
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

double bandEnergyShare(const std::vector<float> &x, double from, double loHz, double hiHz, int N = 8192) {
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

std::vector<float> renderSolo(float hz, float press, float bowPos, double seconds, double releaseAt = 1e9,
                              cello::SoloCello *outCello = nullptr) {
    cello::SoloCello local;
    cello::SoloCello &c = outCello ? *outCello : local;
    c.init(kRate, 0xCE110u);
    std::vector<float> mono;
    float l[kBlock], r[kBlock];
    const int blocks = int(seconds * kRate) / kBlock;
    for (int b = 0; b < blocks; ++b) {
        const double t = double(b * kBlock) / kRate;
        if (b == int(0.4 * kRate) / kBlock)
            c.resetCounts();
        std::fill(l, l + kBlock, 0.0f);
        std::fill(r, r + kBlock, 0.0f);
        cello::SoloCello::Control ctrl;
        ctrl.hz = hz;
        ctrl.press = press;
        ctrl.bowPos = bowPos;
        ctrl.vel = 0.8f;
        ctrl.gate = t < releaseAt;
        ctrl.bowDir = 1.0f;
        ctrl.strokeArc = 1.0f;
        c.render(l, r, kBlock, ctrl, 1.0f);
        for (int i = 0; i < kBlock; ++i)
            mono.push_back(0.5f * (l[i] + r[i]));
    }
    return mono;
}

} // namespace

class CelloTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("alone", "cpuBudgetSoloAndChamber")
    Q_CLASSINFO("dev", "helmholtzStickSlipAndTuning soloCelloLeadPlaysCleanly chamberStringsChordsPlayCleanly")

private slots:
    void helmholtzStickSlipAndTuning() {
        // Across the cello's compass from open C2 (65.41 Hz) to high A4 (440 Hz),
        // the waveguide settles into clean single-slip-per-period Helmholtz motion
        // and sings accurately in tune (< 8 cents).
        const float notes[] = {65.41f, 98.00f, 146.83f, 220.00f, 329.63f, 440.00f};
        for (float hz : notes) {
            cello::SoloCello sc;
            const auto x = renderSolo(hz, 0.55f, 0.50f, 1.3, 1e9, &sc);
            const double got = peakHz(x, 0.45, 0.75, hz, 80.0);
            const double err = centsDiff(got, hz);
            const float slipRatio = sc.string().slipsPerSecond() / hz;
            qInfo("cello %.2f Hz: measured %.2f Hz (%.2f cents), slips/period=%.3f, slipShare=%.3f", hz, got, err,
                  slipRatio, sc.string().slipShare());
            QVERIFY2(std::fabs(err) < 8.0, qPrintable(QStringLiteral("%1 Hz -> %2 Hz (%3 c)").arg(hz).arg(got).arg(err)));
            QVERIFY2(std::fabs(slipRatio - 1.0f) < 0.08f,
                     qPrintable(QStringLiteral("%1 Hz: slips/period=%2").arg(hz).arg(slipRatio)));
        }
        // Slip share scales with bow position beta (larger at sul tasto than sul ponticello).
        cello::SoloCello tasto, pont;
        (void)renderSolo(220.0f, 0.55f, 0.05f, 1.1, 1e9, &tasto);
        (void)renderSolo(220.0f, 0.55f, 0.95f, 1.1, 1e9, &pont);
        QVERIFY2(tasto.string().slipShare() > pont.string().slipShare() * 1.4f,
                 qPrintable(QStringLiteral("slipShare tasto=%1 pont=%2")
                                .arg(tasto.string().slipShare())
                                .arg(pont.string().slipShare())));
    }

    void celloBodyResonancePeaks() {
        // Impulse response of cello::Body must show clear acoustic resonances at
        // A0 (~65 Hz), B1- (~130 Hz), B1+ (~184 Hz), chest (~280-450 Hz), and
        // cello bridge hill (~1.0-1.5 kHz), rolling off smoothly above 8 kHz.
        cello::Body body;
        body.init(kRate, 1.0f);
        const int N = 16384;
        std::vector<float> ir(size_t(N), 0.0f);
        for (int i = 0; i < N; ++i) {
            float ol = 0.0f, orr = 0.0f;
            body.step(i == 0 ? 1.0f : 0.0f, 0.0f, 0.0f, ol, orr);
            ir[size_t(i)] = 0.5f * (ol + orr);
        }
        auto magDb = [&](double hz) {
            double re = 0.0, im = 0.0;
            const double w = 2.0 * M_PI * hz / kRate;
            for (int i = 0; i < N; ++i) {
                re += double(ir[size_t(i)]) * std::cos(w * i);
                im -= double(ir[size_t(i)]) * std::sin(w * i);
            }
            return 20.0 * std::log10(std::sqrt(re * re + im * im) + 1e-12);
        };
        struct Peak {
            double hz;
            double db;
        };
        auto findPeak = [&](double lo, double hi) {
            double bestF = lo, bestDb = -200.0;
            for (double f = lo; f <= hi; f += 1.0) {
                const double d = magDb(f);
                if (d > bestDb)
                    bestDb = d, bestF = f;
            }
            return Peak{bestF, bestDb};
        };
        const auto [a0F, a0Db] = findPeak(55.0, 78.0);
        const auto [b1mF, b1mDb] = findPeak(115.0, 148.0);
        const auto [b1pF, b1pDb] = findPeak(168.0, 205.0);
        const auto [chestF, chestDb] = findPeak(260.0, 470.0);
        const auto [bridgeF, bridgeDb] = findPeak(1000.0, 1550.0);
        const double dipLow = magDb(32.0);
        const double topHigh = magDb(10000.0);
        qInfo("cello body peaks: A0=%.1f Hz (%.1f dB), B1-=%.1f Hz (%.1f dB), B1+=%.1f Hz (%.1f dB), "
              "chest=%.1f Hz (%.1f dB), bridge=%.1f Hz (%.1f dB), 10kHz=%.1f dB",
              a0F, a0Db, b1mF, b1mDb, b1pF, b1pDb, chestF, chestDb, bridgeF, bridgeDb, topHigh);
        QVERIFY2(a0F >= 60.0 && a0F <= 72.0 && a0Db > dipLow + 6.0, "A0 Helmholtz peak missing");
        QVERIFY2(b1mF >= 120.0 && b1mF <= 142.0 && b1mDb > dipLow + 6.0, "B1- wood peak missing");
        QVERIFY2(b1pF >= 174.0 && b1pF <= 196.0 && b1pDb > dipLow + 6.0, "B1+ wood peak missing");
        QVERIFY2(chestF >= 270.0 && chestF <= 460.0 && chestDb > topHigh + 8.0, "chest formant peak missing");
        QVERIFY2(bridgeF >= 1020.0 && bridgeF <= 1520.0 && bridgeDb > topHigh + 8.0, "bridge hill peak missing");
        QVERIFY2(topHigh < bridgeDb - 10.0, "wood body must roll off highs above 8 kHz");
    }

    void pressureSweepsFlautandoToFortissimo() {
        // Pressure sweeps from soft airy flautando (0.12) -> singing cantabile (0.50)
        // -> rosiny fortissimo bite (0.95) in both loudness and spectral centroid.
        const auto pp = renderSolo(196.0f, 0.12f, 0.50f, 1.2);
        const auto mf = renderSolo(196.0f, 0.50f, 0.50f, 1.2);
        const auto ff = renderSolo(196.0f, 0.95f, 0.50f, 1.2);
        const double rPp = rmsOf(pp, 0.4, 1.1), rMf = rmsOf(mf, 0.4, 1.1), rFf = rmsOf(ff, 0.4, 1.1);
        const double cPp = centroidHz(pp, 0.5), cMf = centroidHz(mf, 0.5), cFf = centroidHz(ff, 0.5);
        qInfo("cello dynamics (G3 196 Hz): pp RMS=%.4f cent=%.0f Hz | mf RMS=%.4f cent=%.0f Hz | ff RMS=%.4f cent=%.0f Hz",
              rPp, cPp, rMf, cMf, rFf, cFf);
        QVERIFY2(rPp > 0.005 && rMf > rPp * 1.4 && rFf > rMf * 1.35, "dynamic RMS must grow pp < mf < ff");
        QVERIFY2(cMf > cPp * 1.08 && cFf > cMf * 1.12,
                 qPrintable(QStringLiteral("centroids pp=%1 mf=%2 ff=%3").arg(cPp).arg(cMf).arg(cFf)));
    }

    void bowPositionSweepsSulTastoToSulPonticello() {
        // Y sweeps bow contact point from warm flute-like sul tasto (y=0.05) ->
        // ordinario (y=0.50) -> bright nasal sul ponticello (y=0.95).
        const auto tasto = renderSolo(220.0f, 0.55f, 0.05f, 1.2);
        const auto ord = renderSolo(220.0f, 0.55f, 0.50f, 1.2);
        const auto pont = renderSolo(220.0f, 0.55f, 0.95f, 1.2);
        const double cT = centroidHz(tasto, 0.5), cO = centroidHz(ord, 0.5), cP = centroidHz(pont, 0.5);
        const double hiT = bandEnergyShare(tasto, 0.5, 1500.0, 8000.0);
        const double hiP = bandEnergyShare(pont, 0.5, 1500.0, 8000.0);
        qInfo("cello bow pos (A3 220 Hz): sul tasto cent=%.0f Hz (hi=%.3f) | ord cent=%.0f Hz | sul pont cent=%.0f Hz (hi=%.3f)",
              cT, hiT, cO, cP, hiP);
        QVERIFY2(cO > cT * 1.15 && cP > cO * 1.20,
                 qPrintable(QStringLiteral("centroids tasto=%1 ord=%2 pont=%3").arg(cT).arg(cO).arg(cP)));
        QVERIFY2(hiP > hiT * 2.5, "sul ponticello must have much stronger upper-harmonic energy");
        // Both stay in tune.
        QVERIFY(std::fabs(centsDiff(peakHz(tasto, 0.5, 0.6, 220.0, 70.0), 220.0)) < 8.0);
        QVERIFY(std::fabs(centsDiff(peakHz(pont, 0.5, 0.6, 220.0, 70.0), 220.0)) < 8.0);
    }

    void organicAttackBloomWithoutClick() {
        // Note onset blooms organically over 50-100 ms with zero click, and release
        // decays smoothly into wooden silence.
        const auto x = renderSolo(146.83f, 0.55f, 0.50f, 1.6, 0.9);
        const double rEarly = rmsOf(x, 0.0, 0.015);
        const double rMid = rmsOf(x, 0.05, 0.12);
        const double rSteady = rmsOf(x, 0.25, 0.75);
        const double rAfterRel = rmsOf(x, 1.35, 1.55);
        const double hfOnset = bandEnergyShare(x, 0.0, 10000.0, 23000.0, 2048);
        qInfo("cello attack/release: 0-15ms=%.4f, 50-120ms=%.4f, steady=%.4f, tail=%.5f, onsetHF=%.6f",
              rEarly, rMid, rSteady, rAfterRel, hfOnset);
        QVERIFY2(rEarly < 0.28 * rSteady, "attack must bloom organically, not jump instantly");
        QVERIFY2(rMid > 0.30 * rSteady, "attack must speak within ~100 ms");
        QVERIFY2(hfOnset < 0.005, "no synthetic click energy above 10 kHz on onset");
        QVERIFY2(rAfterRel < 0.05 * rSteady, "note must decay cleanly after bow lift");
    }

    void naturalVibratoAndLegatoGlide() {
        // Held Lead Cello note develops warm vibrato after its onset delay, and a
        // 2-finger legato transition glides smoothly without click.
        const std::string heldScript =
            onLeadSound(kLeadCello, fmt("down 0.3 1 %.4f 0.55 p=0.65\nup 2.2 1\nend 2.5\n", cellX(7)));
        const auto held = testkit::play(heldScript);
        QVERIFY(held.error.empty());
        QVERIFY(held.finite());
        const auto m = monoOf(held);
        // Pitch excursion late (1.1..1.9s) exceeds early steady pitch (0.45..0.68s).
        auto pitchSpan = [&](double from, double to) {
            double lo = 1e9, hi = 0.0;
            for (double t = from; t + 0.09 <= to; t += 0.03) {
                const double f = peakHz(m, t, 0.09, 220.0, 90.0);
                lo = std::min(lo, f);
                hi = std::max(hi, f);
            }
            return centsDiff(hi, lo);
        };
        const double earlySpan = pitchSpan(0.45, 0.72);
        const double lateSpan = pitchSpan(1.15, 1.95);
        qInfo("cello vibrato pitch span: early=%.1f cents, late=%.1f cents", earlySpan, lateSpan);
        QVERIFY2(lateSpan > 16.0 && lateSpan > earlySpan * 1.5,
                 qPrintable(QStringLiteral("early=%1 late=%2").arg(earlySpan).arg(lateSpan)));

        // Legato glide from cell 0 (A2 110 Hz) -> cell 4 (E3 164.81 Hz).
        const std::string legScript = onLeadSound(
            kLeadCello,
            fmt("down 0.3 1 %.4f 0.5 p=0.6\ndown 0.9 2 %.4f 0.5 p=0.6\nup 1.7 2\nup 1.8 1\nend 2.1\n", cellX(0), cellX(4)));
        const auto leg = testkit::play(legScript);
        QVERIFY(leg.finite());
        QVERIFY(leg.peak() < 1.0);
        const auto lm = monoOf(leg);
        const double pBefore = peakHz(lm, 0.55, 0.25, 110.0, 80.0);
        const double pAfter = peakHz(lm, 1.25, 0.35, 164.81, 80.0);
        const double glideHf = bandEnergyShare(lm, 0.89, 10000.0, 23000.0, 2048);
        qInfo("cello legato: before=%.1f Hz, after=%.1f Hz, transitionHF=%.6f", pBefore, pAfter, glideHf);
        QVERIFY(std::fabs(centsDiff(pBefore, 110.0)) < 12.0);
        QVERIFY(std::fabs(centsDiff(pAfter, 164.81)) < 12.0);
        QVERIFY(glideHf < 0.005);
    }

    void soloCelloLeadPlaysCleanly() {
        QCOMPARE(QString::fromUtf8(lead::sound(kLeadCello).name), QStringLiteral("Cello"));
        QCOMPARE(QString::fromUtf8(lead::sound(kLeadCello).style), QStringLiteral("chamber"));
        // Low note (octave down -> A1/C2 territory) preserves warm low body via deep HPF.
        const std::string lowScript = onLeadSound(
            kLeadCello, fmt("key 0.28 Down\ndown 0.35 1 %.4f 0.45 p=0.65\nup 1.5 1\nend 1.8\n", cellX(2)));
        const auto lowTake = testkit::play(lowScript);
        QVERIFY(lowTake.error.empty());
        QVERIFY(lowTake.finite());
        QVERIFY(lowTake.peak() < 1.0);
        QVERIFY(lowTake.rms(0.5, 1.3) > 0.03);
        const auto lm = monoOf(lowTake);
        QVERIFY2(std::fabs(dcOf(lm, 0.5, 1.3)) < 0.002, "DC offset on Lead Cello");
        // Cell 2 in A minor shifted -1 oct from Cello's -1 oct = C2 (65.41 Hz)!
        const double lowFund = levelAt(lm, 0.6, 0.6, 65.41);
        const double lowH2 = levelAt(lm, 0.6, 0.6, 130.81);
        qInfo("Lead Cello C2 (65.4 Hz): f0=%.1f dB, 2*f0=%.1f dB, RMS=%.4f, peak=%.4f", lowFund, lowH2,
              lowTake.rms(0.5, 1.3), lowTake.peak());
        QVERIFY2(lowFund > -38.0, "Low C2 / A0 mode must survive Lead output HPF");

        // Compare Lead Cello vs Lead Erhu on cell 7: Cello is much warmer & lower centroid.
        const auto celloA = testkit::play(
            onLeadSound(kLeadCello, fmt("down 0.3 1 %.4f 0.5 p=0.6\nup 1.4 1\nend 1.6\n", cellX(7))));
        const auto erhuA = testkit::play(
            onLeadSound(13, fmt("down 0.3 1 %.4f 0.5 p=0.6\nup 1.4 1\nend 1.6\n", cellX(7))));
        const double cCello = centroidHz(monoOf(celloA), 0.6);
        const double cErhu = centroidHz(monoOf(erhuA), 0.6);
        qInfo("Lead Cello vs Erhu centroid: cello=%.0f Hz, erhu=%.0f Hz", cCello, cErhu);
        QVERIFY2(cCello < cErhu * 0.72, "Solo Cello must be unmistakably warmer/deeper than Erhu");
    }

    void chamberStringsChordsPlayCleanly() {
        QCOMPARE(QString::fromUtf8(chords::styleDef(kChordsChamber).name), QStringLiteral("CHAMBER"));
        QCOMPARE(QString::fromUtf8(chords::styleDef(kChordsChamber).blurb), QStringLiteral("warm bowed chamber strings"));

        // Soft vs loud pressure swell on i triad.
        const auto soft = testkit::play(
            onChordsStyle(kChordsChamber, "down 0.3 1 " + chordCell(0, chords::Triad) + " p=0.20\nup 2.4 1\nend 3.5\n"));
        const auto loud = testkit::play(
            onChordsStyle(kChordsChamber, "down 0.3 1 " + chordCell(0, chords::Triad) + " p=0.90\nup 2.4 1\nend 3.5\n"));
        QVERIFY(soft.error.empty() && loud.error.empty());
        QVERIFY(soft.finite() && loud.finite());
        QVERIFY2(loud.peak() < 1.0, qPrintable(QString::number(loud.peak())));
        const double rSoft = soft.rms(0.7, 2.2), rLoud = loud.rms(0.7, 2.2);
        const double cSoft = centroidHz(monoOf(soft), 1.0), cLoud = centroidHz(monoOf(loud), 1.0);
        const double tail = loud.rms(2.6, 3.2);
        const double sub = bandEnergyShare(monoOf(loud), 1.0, 20.0, 80.0);
        const double dc = dcOf(monoOf(loud), 0.7, 2.2);
        // Stereo width: L and R are richly distinct (chamber seating + recital hall).
        double diffE = 0.0, sumE = 1e-12;
        for (size_t i = size_t(0.8 * kRate); i < size_t(2.0 * kRate); ++i) {
            const double d = double(loud.left[i]) - double(loud.right[i]);
            const double s = double(loud.left[i]) + double(loud.right[i]);
            diffE += d * d;
            sumE += s * s;
        }
        const double width = std::sqrt(diffE / sumE);
        qInfo("CHAMBER chords: soft RMS=%.4f (cent=%.0f Hz) | loud RMS=%.4f (cent=%.0f Hz) | peak=%.4f | width=%.3f | "
              "tail=%.4f | sub=%.5f | dc=%.6f",
              rSoft, cSoft, rLoud, cLoud, loud.peak(), width, tail, sub, dc);
        QVERIFY2(rSoft > 0.015 && rLoud > rSoft * 1.45, "Chamber strings must swell warmly with pressure");
        QVERIFY2(cLoud > cSoft * 1.08, "Chamber strings must brighten expressively with pressure");
        QVERIFY2(width > 0.22 && width < 0.85,
                 qPrintable(QStringLiteral("Chamber width=%1 (must be wide & phase-coherent in mono)").arg(width)));
        QVERIFY2(tail > 0.005, "Chamber strings should leave a warm acoustic hall tail after release");
        QVERIFY2(sub < 0.01, "Chamber strings must leave sub-80 Hz clean for bass");
        QVERIFY2(std::fabs(dc) < 0.002, "Chamber strings must have zero DC offset");

        // Compare CHAMBER against 80s STRINGS machine: CHAMBER is far warmer & richer in cello low-mids.
        const auto synthStr = testkit::play(
            onChordsStyle(chords::Strings, "down 0.3 1 " + chordCell(0, chords::Triad) + " p=0.60\nup 2.4 1\nend 3.0\n"));
        const double lowChamber = bandEnergyShare(monoOf(loud), 1.0, 100.0, 420.0);
        const double lowSynth = bandEnergyShare(monoOf(synthStr), 1.0, 100.0, 420.0);
        const double cSynth = centroidHz(monoOf(synthStr), 1.0);
        qInfo("CHAMBER vs STRINGS: chamber lowMid=%.3f cent=%.0f Hz | synth strings lowMid=%.3f cent=%.0f Hz",
              lowChamber, cLoud, lowSynth, cSynth);
        QVERIFY2(lowChamber > lowSynth * 1.5 || cLoud < cSynth * 0.78,
                 "CHAMBER strings must be acoustically warmer than the 80s STRINGS string machine");
    }

    void stressAndAudioHygiene() {
        // Rapid multi-finger chord progression on CHAMBER with flat finger (6 notes = 12 bowed strings!).
        const std::string prog =
            onChordsStyle(kChordsChamber,
                          "down 0.2 1 " + chordCell(0, chords::Seventh) + " p=0.95 size=2.2\n"
                          "down 1.0 2 " + chordCell(5, chords::Add9) + " p=0.85 size=2.2\n"
                          "up 1.1 1\n"
                          "down 1.8 3 " + chordCell(3, chords::Seventh) + " p=1.0 size=2.4\n"
                          "up 1.9 2\n"
                          "up 2.6 3\nend 3.4\n");
        const auto t = testkit::play(prog);
        QVERIFY(t.error.empty());
        QVERIFY(t.finite());
        QVERIFY2(t.peak() < 1.0, qPrintable(QStringLiteral("peak=%1").arg(t.peak())));
        QVERIFY(std::fabs(dcOf(monoOf(t), 0.3, 2.6)) < 0.002);
    }

    void extremeDynamicAndBowPositionStability() {
        // Fix 1 regression: across C2-A4 and extreme dynamic/bow-position corners
        // (including A4 mf_tasto, G2 ff_pont, C2 ff_ord, A4 ff_pont), the string
        // stays locked in clean Helmholtz motion within ±10 cents with HNR > 16 dB.
        struct Case {
            const char *label;
            float hz, press, bowPos;
        };
        const Case cases[] = {
            {"C2 ff_ord",   65.41f,  0.96f, 0.50f},
            {"G2 ff_pont",  98.00f,  0.96f, 0.96f},
            {"D3 pp_tasto", 146.83f, 0.12f, 0.04f},
            {"D3 ff_pont",  146.83f, 0.96f, 0.96f},
            {"A3 ff_pont",  220.00f, 0.96f, 0.96f},
            {"A4 pp_tasto", 440.00f, 0.12f, 0.04f},
            {"A4 mf_tasto", 440.00f, 0.55f, 0.04f},
            {"A4 ff_ord",   440.00f, 0.96f, 0.50f},
            {"A4 ff_pont",  440.00f, 0.96f, 0.96f},
        };
        for (const auto &cs : cases) {
            const auto x = renderSolo(cs.hz, cs.press, cs.bowPos, 1.3);
            const double got = peakHz(x, 0.45, 0.70, cs.hz, 120.0);
            const double err = centsDiff(got, cs.hz);
            // Check subharmonic rejection: strongest peak in [45 Hz .. 0.85*hz] must be well below fundamental.
            const double f0Db = levelAt(x, 0.45, 0.65, got);
            double subMax = -200.0;
            for (double f = 50.0; f < cs.hz * 0.82; f += 3.0)
                subMax = std::max(subMax, levelAt(x, 0.45, 0.50, f));
            const double hnr = hnrDb(x, 0.50, got, 16384);
            qInfo("extreme %-12s (%.1f Hz): got=%.2f Hz (%+.2fc), HNR=%.1f dB, subReF0=%.1f dB", cs.label, cs.hz, got,
                  err, hnr, subMax - f0Db);
            QVERIFY2(std::fabs(err) <= 10.0,
                     qPrintable(QStringLiteral("%1: pitch err %2c").arg(cs.label).arg(err)));
            QVERIFY2(hnr > 16.0, qPrintable(QStringLiteral("%1: HNR=%2 dB").arg(cs.label).arg(hnr)));
            QVERIFY2(subMax < f0Db - 10.0,
                     qPrintable(QStringLiteral("%1: subharmonic at %2 dB re f0").arg(cs.label).arg(subMax - f0Db)));
        }
    }

    void bowTurnIsSeamlessWithoutDropoutOrPitchGlitch() {
        // Fix 2 regression: holding a Lead Cello note past the 3.8 s bow reversal
        // dips <= 3 dB and produces zero pitch glitch.
        const std::string script =
            onLeadSound(kLeadCello, fmt("down 0.25 1 %.4f 0.50 p=0.60\nup 4.70 1\nend 5.00\n", cellX(7)));
        const auto take = testkit::play(script);
        QVERIFY(take.error.empty() && take.finite());
        const auto m = monoOf(take);
        const double refRms = rmsOf(m, 2.50, 3.40);
        double minWinRms = 1e9;
        double minPitch = 1e9, maxPitch = 0.0;
        for (double t = 3.75; t <= 4.35; t += 0.025) {
            minWinRms = std::min(minWinRms, rmsOf(m, t, t + 0.050));
            const double f = peakHz(m, t, 0.090, 220.0, 260.0);
            minPitch = std::min(minPitch, f);
            maxPitch = std::max(maxPitch, f);
        }
        const double dipDb = 20.0 * std::log10((minWinRms + 1e-12) / (refRms + 1e-12));
        const double maxDevCents = std::max(std::fabs(centsDiff(maxPitch, 220.0)), std::fabs(centsDiff(minPitch, 220.0)));
        qInfo("bow turn (3.8s): refRMS=%.4f, minWinRMS=%.4f (dip=%.2f dB), maxPitchDev=%.1f cents", refRms, minWinRms,
              dipDb, maxDevCents);
        QVERIFY2(dipDb >= -3.0, qPrintable(QStringLiteral("bow turn dropout %1 dB").arg(dipDb)));
        QVERIFY2(maxDevCents < 50.0, qPrintable(QStringLiteral("bow turn pitch glitch %1 c").arg(maxDevCents)));
    }

    void compassLevelEvennessAndHighRegisterVocal() {
        // Fix 3 regression: C2-A4 sits within ±2.5 dB (<= 5 dB spread), E5/A5 stay
        // vocal within 4 dB of D3, and A4 pp_tasto retains 2nd harmonic warmth.
        const float coreNotes[] = {65.41f, 98.00f, 146.83f, 220.00f, 293.66f, 440.00f};
        double loDb = 1e9, hiDb = -1e9, d3Db = 0.0;
        for (float hz : coreNotes) {
            const auto x = renderSolo(hz, 0.55f, 0.50f, 1.1);
            const double db = 20.0 * std::log10(rmsOf(x, 0.45, 0.95) + 1e-12);
            qInfo("compass mf_ord %.1f Hz: %.2f dB", hz, db);
            loDb = std::min(loDb, db);
            hiDb = std::max(hiDb, db);
            if (std::fabs(hz - 146.83f) < 1.0f)
                d3Db = db;
        }
        const auto e5 = renderSolo(659.25f, 0.55f, 0.50f, 1.1);
        const auto a5 = renderSolo(880.00f, 0.55f, 0.50f, 1.1);
        const double e5Db = 20.0 * std::log10(rmsOf(e5, 0.45, 0.95) + 1e-12);
        const double a5Db = 20.0 * std::log10(rmsOf(a5, 0.45, 0.95) + 1e-12);
        const auto d4PpTasto = renderSolo(293.66f, 0.12f, 0.04f, 1.1);
        const auto a4PpTasto = renderSolo(440.0f, 0.12f, 0.04f, 1.1);
        const double d4PpDb = 20.0 * std::log10(rmsOf(d4PpTasto, 0.45, 0.95) + 1e-12);
        const double a4PpDb = 20.0 * std::log10(rmsOf(a4PpTasto, 0.45, 0.95) + 1e-12);
        const double a4H1 = levelAt(a4PpTasto, 0.5, 0.45, 440.0);
        const double a4H2 = levelAt(a4PpTasto, 0.5, 0.45, 880.0);
        // Also verify low G2/C2 ff_pont stay in tune (<= 8c) and controlled (peak <= 0.75).
        const auto g2FfPont = renderSolo(98.0f, 0.96f, 0.96f, 1.2);
        const auto c2FfPont = renderSolo(65.41f, 0.96f, 0.96f, 1.2);
        const double g2PontErr = centsDiff(peakHz(g2FfPont, 0.45, 0.70, 98.0, 120.0), 98.0);
        const double c2PontErr = centsDiff(peakHz(c2FfPont, 0.45, 0.70, 65.41, 120.0), 65.41);
        qInfo("compass spread C2-A4=%.2f dB | E5=%.2f dB (re D3 %+.2f) | A5=%.2f dB (re D3 %+.2f) | "
              "D4/A4 pp_tasto=%.2f/%.2f dB | A4 pp_tasto h2-h1=%.1f dB | G2/C2 ff_pont=%+.2fc/%+.2fc",
              hiDb - loDb, e5Db, e5Db - d3Db, a5Db, a5Db - d3Db, d4PpDb, a4PpDb, a4H2 - a4H1, g2PontErr, c2PontErr);
        QVERIFY2(hiDb - loDb <= 5.0, qPrintable(QStringLiteral("C2-A4 spread %1 dB").arg(hiDb - loDb)));
        QVERIFY2(std::fabs(e5Db - d3Db) <= 4.0, qPrintable(QStringLiteral("E5 re D3 %1 dB").arg(e5Db - d3Db)));
        QVERIFY2(std::fabs(a5Db - d3Db) <= 4.0, qPrintable(QStringLiteral("A5 re D3 %1 dB").arg(a5Db - d3Db)));
        QVERIFY2(std::fabs(d4PpDb - a4PpDb) <= 5.5,
                 qPrintable(QStringLiteral("D4 pp_tasto (%1 dB) uneven vs A4 (%2 dB)").arg(d4PpDb).arg(a4PpDb)));
        QVERIFY2(a4H2 > a4H1 - 24.0, qPrintable(QStringLiteral("A4 pp_tasto h2 muffled (%1 dB re h1)").arg(a4H2 - a4H1)));
        QVERIFY2(std::fabs(g2PontErr) <= 8.0 && std::fabs(c2PontErr) <= 8.0,
                 qPrintable(QStringLiteral("low ff_pont err G2=%1c C2=%2c").arg(g2PontErr).arg(c2PontErr)));
    }

    void chamberWarmthMonotonicCentroidFastAttackAndWidth() {
        // Round 2 regression: CHAMBER swells monotonically in BOTH magnitude and power
        // centroid from dark warm pp to lush ff, keeps rich 80-250 Hz cello bass,
        // achieves responsive t90 (<= 260 ms against long 0.9-3.5 s steady RMS),
        // zero ultrasonic 8-24 kHz leakage (<= -40 dB), balanced |L-R| <= 1.0 dB,
        // and natural stereo width (~0.45-0.60).
        const auto pp = testkit::play(
            onChordsStyle(kChordsChamber, "down 0.30 1 " + chordCell(0, chords::Triad) + " p=0.18\nup 3.6 1\nend 4.0\n"));
        const auto mf = testkit::play(
            onChordsStyle(kChordsChamber, "down 0.30 1 " + chordCell(0, chords::Triad) + " p=0.55\nup 3.6 1\nend 4.0\n"));
        const auto ff = testkit::play(
            onChordsStyle(kChordsChamber, "down 0.30 1 " + chordCell(0, chords::Triad) + " p=0.92\nup 3.6 1\nend 4.0\n"));
        QVERIFY(pp.finite() && mf.finite() && ff.finite());
        const auto mPp = monoOf(pp), mMf = monoOf(mf), mFf = monoOf(ff);
        const double cmPp = centroidHz(mPp, 1.0, 8192), cmMf = centroidHz(mMf, 1.0, 8192), cmFf = centroidHz(mFf, 1.0, 8192);
        const double cpPp = powerCentroidHz(mPp, 1.0, 8192), cpMf = powerCentroidHz(mMf, 1.0, 8192),
                     cpFf = powerCentroidHz(mFf, 1.0, 8192);
        const double bassPpDb = 10.0 * std::log10(bandEnergyShare(mPp, 1.0, 80.0, 250.0) + 1e-12);
        const double bassMfDb = 10.0 * std::log10(bandEnergyShare(mMf, 1.0, 80.0, 250.0) + 1e-12);
        const double ultraFfDb = 10.0 * std::log10(bandEnergyShare(mFf, 1.2, 8000.0, 23900.0) + 1e-12);
        // t90 attack time on mf and ff triads measured against full steady RMS (0.9..3.5 s).
        auto measureT90 = [&](const std::vector<float> &m) {
            const double steady = rmsOf(m, 0.9, 3.5);
            for (double dt = 0.01; dt <= 1.2; dt += 0.005)
                if (rmsOf(m, 0.30 + dt, 0.30 + dt + 0.03) >= 0.90 * steady)
                    return dt * 1000.0;
            return 999.0;
        };
        const double t90MfMs = measureT90(mMf);
        const double t90FfMs = measureT90(mFf);
        auto lrSkewDb = [&](const testkit::Take &tk) {
            const double lRms = rmsOf(tk.left, 0.9, 3.5);
            const double rRms = rmsOf(tk.right, 0.9, 3.5);
            return 20.0 * std::log10((lRms + 1e-12) / (rRms + 1e-12));
        };
        const double skewPp = lrSkewDb(pp), skewMf = lrSkewDb(mf), skewFf = lrSkewDb(ff);
        double diffE = 0.0, sumE = 1e-12;
        for (size_t i = size_t(0.9 * kRate); i < size_t(3.5 * kRate); ++i) {
            const double d = double(mf.left[i]) - double(mf.right[i]);
            const double s = double(mf.left[i]) + double(mf.right[i]);
            diffE += d * d;
            sumE += s * s;
        }
        const double width = std::sqrt(diffE / sumE);
        qInfo("CHAMBER audit: cent_mag pp=%.0f mf=%.0f ff=%.0f | cent_pwr pp=%.0f mf=%.0f ff=%.0f | "
              "bass80-250 pp=%.1fdB mf=%.1fdB | ultra8-24k ff=%.1fdB | t90 mf=%.0fms ff=%.0fms | "
              "L-R pp=%+.2f mf=%+.2f ff=%+.2f dB | width=%.3f",
              cmPp, cmMf, cmFf, cpPp, cpMf, cpFf, bassPpDb, bassMfDb, ultraFfDb, t90MfMs, t90FfMs, skewPp, skewMf,
              skewFf, width);
        QVERIFY2(cmPp < 1250.0, qPrintable(QStringLiteral("pp cent_mag too bright: %1").arg(cmPp)));
        QVERIFY2(cmMf > cmPp && cmFf > cmMf, "magnitude centroid must rise pp < mf < ff");
        QVERIFY2(cpMf > cpPp && cpFf > cpMf, "power centroid must rise pp < mf < ff (not inverted)");
        QVERIFY2(bassPpDb > -10.0 && bassMfDb > -10.0,
                 qPrintable(QStringLiteral("cello bass thin: pp=%1 dB mf=%2 dB").arg(bassPpDb).arg(bassMfDb)));
        QVERIFY2(ultraFfDb <= -40.0,
                 qPrintable(QStringLiteral("CHAMBER ff 8-24kHz leakage %1 dB (need <= -40 dB)").arg(ultraFfDb)));
        QVERIFY2(t90MfMs >= 110.0 && t90MfMs <= 260.0 && t90FfMs >= 110.0 && t90FfMs <= 260.0,
                 qPrintable(QStringLiteral("t90 mf=%1ms ff=%2ms").arg(t90MfMs).arg(t90FfMs)));
        QVERIFY2(std::fabs(skewPp) <= 1.0 && std::fabs(skewMf) <= 1.0 && std::fabs(skewFf) <= 1.0,
                 qPrintable(QStringLiteral("L-R skew pp=%1 mf=%2 ff=%3 dB").arg(skewPp).arg(skewMf).arg(skewFf)));
        QVERIFY2(width >= 0.45 && width <= 0.65, qPrintable(QStringLiteral("width=%1").arg(width)));
    }

    void levelBalanceAndHeadroomAtFortissimo() {
        // Fix 5 + Round 2 regression: single ff Solo Cello note (including low ff_pont)
        // and ff CHAMBER triad stay safely below the -1 dBFS limiter (peak <= 0.75),
        // mf Solo Cello sits around ~-13.5 dBFS, and CHAMBER p=0.60 progression sits
        // around -19.5..-20.0 dBFS (within ±2.5 dB of STRINGS/PAD).
        const auto soloMf = testkit::play(
            onLeadSound(kLeadCello, fmt("down 0.30 1 %.4f 0.50 p=0.55\nup 1.50 1\nend 1.80\n", cellX(7))));
        const auto soloFf = testkit::play(
            onLeadSound(kLeadCello, fmt("down 0.30 1 %.4f 0.50 p=0.95\nup 1.50 1\nend 1.80\n", cellX(7))));
        const auto soloLowPont = testkit::play(
            onLeadSound(kLeadCello, fmt("down 0.30 1 %.4f 0.96 p=0.96\nup 1.50 1\nend 1.80\n", cellX(0))));
        const auto chamProg = testkit::play(onChordsStyle(
            kChordsChamber,
            "down 0.25 1 " + chordCell(0, chords::Triad) + " p=0.60\n"
            "move 1.75 1 " + chordCell(3, chords::Triad) + " p=0.60\n"
            "move 3.25 1 " + chordCell(5, chords::Triad) + " p=0.60\n"
            "move 4.75 1 " + chordCell(4, chords::Triad) + " p=0.60\n"
            "up 6.25 1\nend 6.80\n"));
        const auto chamFf = testkit::play(
            onChordsStyle(kChordsChamber, "down 0.30 1 " + chordCell(0, chords::Triad) + " p=0.95\nup 2.0 1\nend 2.4\n"));
        const double soloMfDbfs = 20.0 * std::log10(soloMf.rms(0.6, 1.35) + 1e-12);
        const double soloFfDbfs = 20.0 * std::log10(soloFf.rms(0.6, 1.35) + 1e-12);
        const double chamProgDbfs = 20.0 * std::log10(chamProg.rms(0.5, 6.2) + 1e-12);
        qInfo("headroom: Solo Cello mf=%.2f dBFS (pk=%.3f), ff=%.2f dBFS (pk=%.3f), low ff_pont pk=%.3f | "
              "CHAMBER p=0.60 prog=%.2f dBFS (pk=%.3f), ff pk=%.3f",
              soloMfDbfs, soloMf.peak(), soloFfDbfs, soloFf.peak(), soloLowPont.peak(), chamProgDbfs, chamProg.peak(),
              chamFf.peak());
        QVERIFY2(soloMfDbfs >= -15.5 && soloMfDbfs <= -11.5,
                 qPrintable(QStringLiteral("Solo Cello mf=%1 dBFS").arg(soloMfDbfs)));
        QVERIFY2(soloFf.peak() <= 0.72, qPrintable(QStringLiteral("Solo Cello ff peak=%1").arg(soloFf.peak())));
        QVERIFY2(soloLowPont.peak() <= 0.75,
                 qPrintable(QStringLiteral("Solo Cello low ff_pont peak=%1").arg(soloLowPont.peak())));
        QVERIFY2(chamProgDbfs >= -21.5 && chamProgDbfs <= -17.5,
                 qPrintable(QStringLiteral("CHAMBER p=0.60 progression=%1 dBFS").arg(chamProgDbfs)));
        QVERIFY2(chamFf.peak() <= 0.74, qPrintable(QStringLiteral("CHAMBER ff peak=%1").arg(chamFf.peak())));
    }

    void nanImmunityAndDeepDeclickHygiene() {
        // Fix 6 regression: NaN/Inf control inputs never poison SoloCello,
        // ChamberDesk, or ChamberHall, and stealing a low C2 Lead Cello voice
        // declicks cleanly through the 38 Hz deep path.
        const float qnan = std::numeric_limits<float>::quiet_NaN();
        const float inf = std::numeric_limits<float>::infinity();

        cello::SoloCello sc;
        sc.init(kRate, 0xCE110u);
        float l[kBlock] = {}, r[kBlock] = {};
        cello::SoloCello::Control bad;
        bad.hz = qnan;
        bad.press = qnan;
        bad.bowPos = inf;
        bad.vel = -inf;
        bad.fat = qnan;
        bad.bowDir = qnan;
        bad.strokeArc = qnan;
        bad.gate = true;
        sc.render(l, r, kBlock, bad, qnan);
        for (int i = 0; i < kBlock; ++i)
            QVERIFY(std::isfinite(l[i]) && std::isfinite(r[i]));
        // Must recover cleanly to valid audible output on subsequent normal blocks.
        cello::SoloCello::Control ok;
        ok.hz = 220.0f;
        ok.press = 0.55f;
        ok.bowPos = 0.5f;
        ok.vel = 0.8f;
        ok.gate = true;
        double recEnergy = 0.0;
        for (int b = 0; b < 60; ++b) {
            std::fill(l, l + kBlock, 0.0f);
            std::fill(r, r + kBlock, 0.0f);
            sc.render(l, r, kBlock, ok, 1.0f);
            for (int i = 0; i < kBlock; ++i) {
                QVERIFY(std::isfinite(l[i]) && std::isfinite(r[i]));
                recEnergy += double(l[i]) * double(l[i]) + double(r[i]) * double(r[i]);
            }
        }
        QVERIFY2(recEnergy > 0.05, "SoloCello must recover cleanly after NaN control inputs");

        cello::ChamberDesk desk;
        desk.init(kRate, 0x1234u);
        desk.startFresh(0);
        std::fill(l, l + kBlock, 0.0f);
        std::fill(r, r + kBlock, 0.0f);
        desk.render(l, r, 0, kBlock, qnan, qnan, inf, -inf, true, 0, qnan);
        for (int i = 0; i < kBlock; ++i)
            QVERIFY(std::isfinite(l[i]) && std::isfinite(r[i]));

        cello::ChamberHall hall;
        hall.init(kRate);
        float inL[kBlock], inR[kBlock];
        std::fill(inL, inL + kBlock, qnan);
        std::fill(inR, inR + kBlock, inf);
        std::fill(l, l + kBlock, 0.0f);
        std::fill(r, r + kBlock, 0.0f);
        hall.process(inL, inR, l, r, kBlock);
        for (int i = 0; i < kBlock; ++i)
            QVERIFY(std::isfinite(l[i]) && std::isfinite(r[i]));

        // Rapid low-C2 re-triggers exercising Lead Cello voice stealing & deep declick.
        std::string steal = onLeadSound(kLeadCello, "key 0.26 Down\n");
        for (int k = 0; k < 12; ++k) {
            const double t0 = 0.30 + 0.06 * k;
            steal += fmt("down %.3f %d %.4f 0.45 p=0.75\nup %.3f %d\n", t0, k + 1, cellX(k % 4), t0 + 0.04, k + 1);
        }
        steal += "end 1.30\n";
        const auto st = testkit::play(steal);
        QVERIFY(st.error.empty() && st.finite());
        QVERIFY(st.peak() < 0.95);
    }

    void cpuBudgetSoloAndChamber() {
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
            // Budget per 384-sample block at 48 kHz = 8.0 ms.
            const double avgMs = (totalNs / std::max(ticks, 1)) * 1e-6;
            return avgMs / 8.0 * 100.0; // % of real-time single core
        };

        const double soloPct = bench(onLeadSound(
            kLeadCello,
            fmt("down 0.25 11 0.08 0.58 p=0.8\ndown 0.25 12 0.15 0.70 p=0.8\n"
                "down 0.3 1 %.4f 0.6 p=0.75\nglide 0.6 1.5 1 %.4f 0.4 p=0.8\nend 1.8\n",
                cellX(2), cellX(10))));
        const double chamberPct = bench(onChordsStyle(
            kChordsChamber,
            "down 0.3 1 " + chordCell(0, chords::Seventh) + " p=0.8 size=2.0\n"
            "down 1.1 2 " + chordCell(4, chords::Add9) + " p=0.85 size=2.0\n"
            "up 1.2 1\nend 2.0\n"));
        qInfo("CPU load (%% of 8ms realtime block): Solo Cello (3 voices)=%.2f%%, Chamber Strings (6 notes / 12 bowed strings)=%.2f%%",
              soloPct, chamberPct);
        QVERIFY2(soloPct < 25.0, qPrintable(QStringLiteral("Solo Cello CPU %1%").arg(soloPct)));
        QVERIFY2(chamberPct < 45.0, qPrintable(QStringLiteral("Chamber Strings CPU %1%").arg(chamberPct)));
    }
};

TESTKIT_REGISTER(CelloTests)

#include "cello_tests.moc"
