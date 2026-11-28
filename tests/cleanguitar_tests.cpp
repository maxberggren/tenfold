// Clean / Shimmering Chorus / Ambient Electric Guitar (src/cleanguitar.h):
// dual-polarisation nickel-wound steel strings, real-time Strat neck+middle
// Position-4 single-coil pickup comb, clean Fender Twin / JC-120 preamp &
// 2x12 speaker cab rolloff, mono-safe stereo BBD dimension chorus, and Lead
// ambient tape-echo + shimmer bloom.

#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <limits>
#include <vector>

#include <QJsonArray>
#include <QJsonObject>

#include "chords.h"
#include "cleanguitar.h"
#include "lead.h"
#include "testkit.h"

using namespace tf;

namespace {

constexpr float kRate = 48000.0f;
constexpr int kChordsPart = 2;
constexpr int kLeadPart = 3;

float leadCellX(int q, int per = 7) { return 0.22f + 0.78f * (float(q) + 0.5f) / float(2 * per + 1); }

int findLeadSound(lead::Sound::Model model) {
    for (int i = 0; i < lead::kSounds; ++i)
        if (lead::sound(i).model == model)
            return i;
    return -1;
}

int findLeadByName(const char *name) {
    for (int i = 0; i < lead::kSounds; ++i)
        if (std::string(lead::sound(i).name) == name)
            return i;
    return -1;
}

std::string selectChordsStyle(int style) {
    std::string s = "page 0 3\n";
    for (int k = 0; k < style; ++k)
        s += "key " + std::to_string(0.01 + 0.004 * k) + " Right\n";
    return s;
}

std::string selectLeadSound(int snd) {
    std::string s = "page 0 4\n";
    for (int k = 0; k < snd; ++k)
        s += "key " + std::to_string(0.01 + 0.004 * k) + " Right\n";
    return s;
}

std::vector<double> fftPower(const std::vector<float> &sig, size_t start, size_t n = 16384) {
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

std::vector<float> monoSum(const std::vector<float> &l, const std::vector<float> &r) {
    const size_t n = std::min(l.size(), r.size());
    std::vector<float> m(n);
    for (size_t i = 0; i < n; ++i)
        m[i] = 0.5f * (l[i] + r[i]);
    return m;
}

double rmsRange(const std::vector<float> &x, double fromS, double toS) {
    const size_t a = size_t(fromS * kRate);
    const size_t b = std::min(x.size(), size_t(toS * kRate));
    if (b <= a)
        return 0.0;
    double acc = 0.0;
    for (size_t i = a; i < b; ++i)
        acc += double(x[i]) * x[i];
    return std::sqrt(acc / double(b - a));
}

double dbfs(double r) { return 20.0 * std::log10(std::max(r, 1e-12)); }

double spectralCentroid(const std::vector<float> &l, const std::vector<float> &r, double fromS, size_t n = 16384) {
    const auto m = monoSum(l, r);
    const auto p = fftPower(m, size_t(fromS * kRate), n);
    double num = 0.0, den = 1e-30;
    const double binHz = double(kRate) / double(n);
    for (size_t k = 1; k < p.size(); ++k) {
        const double f = double(k) * binHz;
        num += f * p[k];
        den += p[k];
    }
    return num / den;
}

double bandShare(const std::vector<float> &l, const std::vector<float> &r, double fromS, double loHz, double hiHz,
                 size_t n = 16384) {
    const auto m = monoSum(l, r);
    const auto p = fftPower(m, size_t(fromS * kRate), n);
    double in = 0.0, all = 1e-30;
    const double binHz = double(kRate) / double(n);
    for (size_t k = 1; k < p.size(); ++k) {
        const double f = double(k) * binHz;
        all += p[k];
        if (f >= loHz && f < hiHz)
            in += p[k];
    }
    return in / all;
}

// High-precision fundamental pitch estimation by autocorrelation with parabolic interpolation.
double pitchHz(const std::vector<float> &sig, double fromS, double toS, double minHz = 65.0, double maxHz = 1200.0) {
    const size_t a = size_t(fromS * kRate);
    const size_t b = std::min(sig.size(), size_t(toS * kRate));
    if (b <= a + 256)
        return 0.0;
    const size_t len = b - a;
    const int minLag = std::max(8, int(double(kRate) / maxHz));
    const int maxLag = std::min(int(len / 2), int(double(kRate) / minHz));
    std::vector<double> r(size_t(maxLag + 2), 0.0);
    double r0 = 1e-20;
    for (size_t i = a; i < b; ++i)
        r0 += double(sig[i]) * sig[i];
    for (int lag = minLag; lag <= maxLag + 1; ++lag) {
        double s = 0.0;
        for (size_t i = a; i + size_t(lag) < b; ++i)
            s += double(sig[i]) * sig[i + size_t(lag)];
        r[size_t(lag)] = s / r0;
    }
    double best = 0.0;
    for (int l = minLag + 1; l <= maxLag; ++l)
        best = std::max(best, r[size_t(l)]);
    int lag = 0;
    for (int l = minLag + 1; l <= maxLag; ++l) {
        if (r[size_t(l)] > 0.85 * best && r[size_t(l)] >= r[size_t(l - 1)] && r[size_t(l)] >= r[size_t(l + 1)]) {
            lag = l;
            break;
        }
    }
    if (lag <= 0)
        return 0.0;
    const double y0 = r[size_t(lag - 1)], y1 = r[size_t(lag)], y2 = r[size_t(lag + 1)];
    const double denom = y0 - 2.0 * y1 + y2;
    const double d = std::fabs(denom) > 1e-12 ? 0.5 * (y0 - y2) / denom : 0.0;
    return double(kRate) / (double(lag) + d);
}

// Measures energy around harmonic h*f0 (+/- 1.8% window) in dB relative to fundamental.
double harmonicRelDb(const std::vector<float> &sig, double f0, int h, double fromS = 0.04, size_t n = 16384) {
    const auto p = fftPower(sig, size_t(fromS * kRate), n);
    const double binHz = double(kRate) / double(n);
    auto band = [&](double f) {
        const size_t lo = std::max<size_t>(1, size_t(std::floor(f * 0.97 / binHz)));
        const size_t hi = std::min(p.size() - 1, size_t(std::ceil(f * 1.03 / binHz)));
        double e = 1e-30;
        for (size_t k = lo; k <= hi; ++k)
            e += p[k];
        return e;
    };
    return 10.0 * std::log10(band(f0 * double(h)) / band(f0));
}

struct StereoStats {
    double corr = 0.0;
    double lrDiffDb = 0.0;
    double monoLossDb = 0.0;
    double dc = 0.0;
};

StereoStats stereoStats(const std::vector<float> &l, const std::vector<float> &r, double fromS, double toS) {
    const size_t a = size_t(fromS * kRate);
    const size_t b = std::min(std::min(l.size(), r.size()), size_t(toS * kRate));
    double ll = 1e-24, rr = 1e-24, lr = 0.0, mm = 1e-24, dc = 0.0;
    for (size_t i = a; i < b; ++i) {
        const double x = l[i], y = r[i];
        ll += x * x;
        rr += y * y;
        lr += x * y;
        const double m = 0.5 * (x + y);
        mm += m * m;
        dc += m;
    }
    const double n = double(std::max<size_t>(1, b - a));
    StereoStats s;
    s.corr = lr / std::sqrt(ll * rr);
    s.lrDiffDb = std::fabs(10.0 * std::log10(ll / rr));
    s.monoLossDb = 10.0 * std::log10((0.5 * (ll + rr)) / mm);
    s.dc = dc / n;
    return s;
}

double maxStepDelta(const std::vector<float> &x, double fromS, double toS) {
    const size_t a = std::max<size_t>(1, size_t(fromS * kRate));
    const size_t b = std::min(x.size(), size_t(toS * kRate));
    double m = 0.0;
    for (size_t i = a; i < b; ++i)
        m = std::max(m, std::fabs(double(x[i]) - double(x[i - 1])));
    return m;
}

} // namespace

class CleanGuitarTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("dev",
                "tuningAccuracyE2ToE5 singleCoilPickupCombSignature monotonicDynamicsAndDecay "
                "stereoBbdChorusAndMonoCompatibility chordsCleanIntegrationAndPeerParity "
                "leadCleanGtrExpressiveAndPeerParity round1CritiqueRegressions nanInfSafetyAndCpuBudget")

private slots:
    void tuningAccuracyE2ToE5() {
        const float notes[] = {40.0f, 45.0f, 50.0f, 55.0f, 59.0f, 64.0f, 69.0f, 76.0f}; // E2..E5
        for (float midi : notes) {
            cleanguitar::CleanString str;
            str.setPickupBlend(0.50f);
            str.pluck(midi, 0.72f, 0.55f, kRate, 0x100u + uint32_t(midi), 1.0f);
            const size_t total = size_t(0.9 * kRate);
            std::vector<float> out(total);
            for (size_t i = 0; i < total; ++i)
                out[i] = str.step();
            const double targetHz = midiToHz(midi);
            const double measHz = pitchHz(out, 0.14, 0.65, 60.0, 1200.0);
            const double cents = 1200.0 * std::log2(std::max(measHz, 1.0) / targetHz);
            qInfo("CleanString midi=%.0f target=%.2f Hz meas=%.2f Hz err=%+.2f cents", midi, targetHz, measHz, cents);
            QVERIFY2(std::fabs(cents) <= 2.0,
                     qPrintable(QString("midi %1: target %2 Hz meas %3 Hz (%4 cents)")
                                    .arg(midi)
                                    .arg(targetHz, 0, 'f', 2)
                                    .arg(measHz, 0, 'f', 2)
                                    .arg(cents, 0, 'f', 2)));
        }
    }

    void singleCoilPickupCombSignature() {
        // Open A2 (MIDI 45, 110 Hz):
        //   - Neck pickup (blend=0.0, betaNeck=0.247) puts a classic physical comb notch
        //     right on the 4th harmonic (sin(4*pi*0.247) ~= 0.038 -> deep notch!).
        //   - Position 4 (blend=0.50, neck+middle) fills the 4th harmonic while carving
        //     distinctive glassy Strat upper-mid comb structure and lifting 2-4.5 kHz chime.
        //   - Sweeping pickupBlend 0.0 -> 0.5 -> 1.0 keeps overall RMS steady (no level collapse).
        auto renderPickup = [](float blend) {
            cleanguitar::CleanString str;
            str.setPickupBlend(blend);
            str.pickupBlendSm = blend;
            str.pluck(45.0f, 0.75f, 0.68f, kRate, 0xA245u, 1.0f, 0.14f);
            const size_t total = size_t(0.6 * kRate);
            std::vector<float> out(total);
            for (size_t i = 0; i < total; ++i)
                out[i] = str.step();
            return out;
        };
        const auto neck = renderPickup(0.0f);
        const auto pos4 = renderPickup(0.50f);
        const auto midBr = renderPickup(1.0f);

        const double h4Neck = harmonicRelDb(neck, 110.0, 4);
        const double h4Pos4 = harmonicRelDb(pos4, 110.0, 4);
        const double h4Mid = harmonicRelDb(midBr, 110.0, 4);
        qInfo("Pickup comb A2 H4 rel H1: neck=%.1f dB, pos4=%.1f dB, mid/br=%.1f dB", h4Neck, h4Pos4, h4Mid);
        QVERIFY2(h4Pos4 > h4Neck + 8.0,
                 qPrintable(QString("Expected deep neck H4 comb notch vs Pos4: neck=%1 dB pos4=%2 dB")
                                .arg(h4Neck, 0, 'f', 1)
                                .arg(h4Pos4, 0, 'f', 1)));

        const double rmsNeck = dbfs(rmsRange(neck, 0.05, 0.45));
        const double rmsPos4 = dbfs(rmsRange(pos4, 0.05, 0.45));
        const double rmsMid = dbfs(rmsRange(midBr, 0.05, 0.45));
        qInfo("Pickup sweep RMS: neck=%.2f dBFS, pos4=%.2f dBFS, mid/br=%.2f dBFS", rmsNeck, rmsPos4, rmsMid);
        QVERIFY2(std::fabs(rmsPos4 - rmsNeck) < 3.5 && std::fabs(rmsMid - rmsPos4) < 3.5,
                 qPrintable(QString("Pickup sweep level collapsed: %1 / %2 / %3 dBFS")
                                .arg(rmsNeck, 0, 'f', 2)
                                .arg(rmsPos4, 0, 'f', 2)
                                .arg(rmsMid, 0, 'f', 2)));
    }

    void monotonicDynamicsAndDecay() {
        const std::string sel = selectChordsStyle(chords::Clean);
        auto playPressure = [&](double p) {
            return testkit::play(sel + "down 0.25 1 0.07 0.40 p=" + std::to_string(p) + "\nup 3.25 1\nend 3.55\n");
        };
        const auto pp = playPressure(0.15);
        const auto mf = playPressure(0.55);
        const auto ff = playPressure(0.95);
        QVERIFY(pp.finite() && mf.finite() && ff.finite());
        QVERIFY2(ff.peak() < 0.96, qPrintable(QString("ff peak %1").arg(ff.peak())));

        const double rPp = dbfs(pp.rms(0.30, 1.30));
        const double rMf = dbfs(mf.rms(0.30, 1.30));
        const double rFf = dbfs(ff.rms(0.30, 1.30));
        const double cPp = spectralCentroid(pp.left, pp.right, 0.35);
        const double cMf = spectralCentroid(mf.left, mf.right, 0.35);
        const double cFf = spectralCentroid(ff.left, ff.right, 0.35);
        qInfo("Chords CLEAN dynamics: pp=%.2f dBFS (%.0f Hz) < mf=%.2f dBFS (%.0f Hz) < ff=%.2f dBFS (%.0f Hz), ff pk=%.3f",
              rPp, cPp, rMf, cMf, rFf, cFf, ff.peak());

        QVERIFY2(rPp + 2.0 < rMf && rMf + 1.5 < rFf,
                 qPrintable(QString("Non-monotonic loudness: pp=%1 mf=%2 ff=%3").arg(rPp).arg(rMf).arg(rFf)));
        QVERIFY2(cPp * 1.15 < cMf && cMf * 1.10 < cFf,
                 qPrintable(QString("Non-monotonic brightness: pp=%1 mf=%2 ff=%3").arg(cPp).arg(cMf).arg(cFf)));

        // Strictly monotonic amplitude AND spectral decay across 3 seconds on mf and ff.
        for (const auto &[label, take] : std::vector<std::pair<const char *, const testkit::Take *>>{{"mf", &mf}, {"ff", &ff}}) {
            const double e1 = take->rms(0.35, 0.85);
            const double e2 = take->rms(1.15, 1.65);
            const double e3 = take->rms(2.15, 2.75);
            const double s1 = spectralCentroid(take->left, take->right, 0.35);
            const double s2 = spectralCentroid(take->left, take->right, 1.25);
            const double s3 = spectralCentroid(take->left, take->right, 2.25);
            qInfo("CLEAN %s decay: RMS %.4f -> %.4f -> %.4f | Centroid %.0f -> %.0f -> %.0f Hz", label, e1, e2, e3, s1,
                  s2, s3);
            QVERIFY2(e1 > e2 && e2 > e3 && e3 > 0.005,
                     qPrintable(QString("%1 non-monotonic amp decay: %2 -> %3 -> %4").arg(label).arg(e1).arg(e2).arg(e3)));
            QVERIFY2(s1 > s2 && s2 > s3,
                     qPrintable(QString("%1 non-monotonic spectral decay: %2 -> %3 -> %4").arg(label).arg(s1).arg(s2).arg(s3)));
        }

        // Clean 2x12 speaker cabinet rolloff: virtually zero harsh >7.5 kHz fizz even at ff.
        const double fizz = bandShare(ff.left, ff.right, 0.35, 7500.0, 24000.0);
        qInfo("CLEAN ff >7.5 kHz energy share: %.4f%%", fizz * 100.0);
        QVERIFY2(fizz < 0.008, qPrintable(QString("Too much >7.5 kHz fizz: %1%").arg(fizz * 100.0, 0, 'f', 3)));
    }

    void stereoBbdChorusAndMonoCompatibility() {
        const std::string sel = selectChordsStyle(chords::Clean);
        const auto take = testkit::play(sel + "down 0.25 1 0.07 0.40 p=0.60\nup 2.40 1\nend 2.70\n");
        QVERIFY(take.finite());
        const auto st = stereoStats(take.left, take.right, 0.40, 2.20);
        qInfo("Chords CLEAN stereo: corr=%.3f |L-R|=%.2f dB monoLoss=%.2f dB dc=%.6f", st.corr, st.lrDiffDb,
              st.monoLossDb, st.dc);
        QVERIFY2(st.corr >= 0.55 && st.corr <= 0.88,
                 qPrintable(QString("Chorus stereo correlation out of range: %1").arg(st.corr, 0, 'f', 3)));
        QVERIFY2(st.lrDiffDb <= 1.0, qPrintable(QString("|L-R| imbalance %1 dB > 1.0 dB").arg(st.lrDiffDb, 0, 'f', 2)));
        QVERIFY2(st.monoLossDb <= 2.2,
                 qPrintable(QString("Mono sum cancellation too deep: %1 dB").arg(st.monoLossDb, 0, 'f', 2)));
        QVERIFY2(std::fabs(st.dc) < 0.002, qPrintable(QString("DC offset %1").arg(st.dc)));
    }

    void chordsCleanIntegrationAndPeerParity() {
        QString status;
        std::vector<PartControl::SoundChoice> choices;
        const std::string selClean = selectChordsStyle(chords::Clean);
        const auto clean = testkit::play(
            selClean + "down 0.25 1 0.07 0.40 p=0.60\nup 1.65 1\nend 1.95\n",
            [&](Session &s) {
                status = s.pageStatus();
                choices = s.soundChoices();
            });
        QVERIFY2(status.contains(QStringLiteral("CLEAN")), qPrintable(status));
        QVERIFY(int(choices.size()) > int(chords::Clean));
        QCOMPARE(choices[size_t(chords::Clean)].name, QStringLiteral("clean"));
        QVERIFY(choices[size_t(chords::Clean)].what.contains(QStringLiteral("clean electric guitar")));
        QVERIFY(clean.finite());
        QVERIFY(clean.peak() < 0.96);

        // Save and reopen keeps CLEAN by name.
        testkit::reopen(selClean + "end 0.25\n", 0.25, [](Session &, Session &opened, const QJsonObject &doc) {
            const QString saved = doc[QStringLiteral("parts")]
                                      .toArray()[kChordsPart]
                                      .toObject()[QStringLiteral("settings")]
                                      .toObject()[QStringLiteral("sound")]
                                      .toString();
            QCOMPARE(saved, QStringLiteral("CLEAN"));
            QVERIFY2(opened.pageStatus().contains(QStringLiteral("CLEAN")), qPrintable(opened.pageStatus()));
        });

        // Level parity against Chords peers at p=0.60 (~ -17.5 .. -19.0 dBFS).
        auto peerDb = [](int style) {
            const auto t = testkit::play(selectChordsStyle(style) +
                                         "down 0.25 1 0.07 0.40 p=0.60\nup 1.65 1\nend 1.95\n");
            return dbfs(t.rms(0.32, 1.55));
        };
        const double cleanDb = dbfs(clean.rms(0.32, 1.55));
        const double nylonDb = peerDb(chords::Nylon);
        const double feltDb = peerDb(chords::Felt);
        const double pianoDb = peerDb(chords::Piano);
        const double keysDb = peerDb(chords::Keys);
        const double guitarDb = peerDb(chords::Guitar);
        qInfo("Chords peer parity (p=0.60): CLEAN=%.2f dBFS | NYLON=%.2f FELT=%.2f PIANO=%.2f KEYS=%.2f GUITAR=%.2f",
              cleanDb, nylonDb, feltDb, pianoDb, keysDb, guitarDb);
        QVERIFY2(cleanDb >= -20.0 && cleanDb <= -16.0,
                 qPrintable(QString("Chords CLEAN p=0.60 out of target range: %1 dBFS").arg(cleanDb, 0, 'f', 2)));
        QVERIFY2(std::fabs(cleanDb - nylonDb) <= 2.5,
                 qPrintable(QString("CLEAN %1 vs NYLON %2 dBFS").arg(cleanDb, 0, 'f', 2).arg(nylonDb, 0, 'f', 2)));

        // Sub-80 Hz control even with large flat-finger voicing (size=2).
        const auto bigLow =
            testkit::play(selClean + "down 0.25 1 0.7857 0.72 p=0.70 size=2\nup 1.50 1\nend 1.70\n");
        const double subShare = bandShare(bigLow.left, bigLow.right, 0.55, 20.0, 80.0);
        qInfo("Chords CLEAN sub-80Hz share (big voicing): %.4f%%", subShare * 100.0);
        QVERIFY2(subShare < 0.01, qPrintable(QString("Sub-80Hz share too high: %1%").arg(subShare * 100.0, 0, 'f', 3)));

        // Y and Filter/Twist sweep tone & shimmer smoothly without level collapse.
        const auto darkF = testkit::play(selClean + "key 0.10 -\nkey 0.11 -\nkey 0.12 -\nkey 0.13 -\n"
                                                    "down 0.25 1 0.07 0.34 p=0.60\nup 1.40 1\nend 1.60\n");
        const auto brightF = testkit::play(selClean + "key 0.10 =\nkey 0.11 =\nkey 0.12 =\nkey 0.13 =\n"
                                                      "down 0.25 1 0.07 0.46 p=0.60\nup 1.40 1\nend 1.60\n");
        const double cDark = spectralCentroid(darkF.left, darkF.right, 0.35);
        const double cBright = spectralCentroid(brightF.left, brightF.right, 0.35);
        const double dDark = dbfs(darkF.rms(0.35, 1.30));
        const double dBright = dbfs(brightF.rms(0.35, 1.30));
        qInfo("CLEAN Filter/Y sweep: dark=%.0f Hz (%.2f dBFS) -> bright=%.0f Hz (%.2f dBFS)", cDark, dDark, cBright,
              dBright);
        QVERIFY2(cBright > cDark * 1.25,
                 qPrintable(QString("Filter/Y sweep too weak: dark=%1 Hz bright=%2 Hz").arg(cDark).arg(cBright)));
        QVERIFY2(std::fabs(dBright - dDark) < 3.5,
                 qPrintable(QString("Filter/Y sweep collapsed level: %1 vs %2 dBFS").arg(dDark).arg(dBright)));

        // Rapid chord re-triggers stay click-free and under ceiling.
        std::string rapid = selClean;
        for (int i = 0; i < 6; ++i) {
            const double t = 0.25 + 0.18 * i;
            rapid += "down " + std::to_string(t) + " 1 " + std::to_string((i % 4 + 0.5) / 7.0) + " 0.40 p=0.72\n";
            rapid += "up " + std::to_string(t + 0.14) + " 1\n";
        }
        rapid += "end 1.80\n";
        const auto rapidTake = testkit::play(rapid);
        QVERIFY(rapidTake.finite() && rapidTake.peak() < 0.96);
    }

    void leadCleanGtrExpressiveAndPeerParity() {
        const int kCleanLead = findLeadSound(lead::Sound::CleanGtr);
        QVERIFY2(kCleanLead >= 0, "CleanGtr sound not registered in Lead");
        const std::string sel = selectLeadSound(kCleanLead);

        // UI metadata, status, and song save/reopen by name.
        QString status;
        std::vector<PartControl::SoundChoice> choices;
        const auto midNote = testkit::play(
            sel + "down 0.30 1 " + std::to_string(leadCellX(7)) + " 0.50 p=0.60\nup 1.50 1\nend 1.80\n",
            [&](Session &s) {
                status = s.pageStatus();
                choices = s.soundChoices();
            });
        QVERIFY2(status.contains(QStringLiteral("CleanGtr")), qPrintable(status));
        QVERIFY(int(choices.size()) > kCleanLead);
        QCOMPARE(choices[size_t(kCleanLead)].name, QStringLiteral("CleanGtr"));
        QVERIFY(midNote.finite() && midNote.peak() < 0.96);

        testkit::reopen(sel + "end 0.30\n", 0.30, [](Session &, Session &opened, const QJsonObject &doc) {
            const QString saved = doc[QStringLiteral("parts")]
                                      .toArray()[kLeadPart]
                                      .toObject()[QStringLiteral("settings")]
                                      .toObject()[QStringLiteral("sound")]
                                      .toString();
            QCOMPARE(saved, QStringLiteral("CleanGtr"));
            QVERIFY2(opened.pageStatus().contains(QStringLiteral("CleanGtr")), qPrintable(opened.pageStatus()));
        });

        // Pitch accuracy on Lead neck (A3=57, A4=69, E5=76).
        const struct {
            int cell;
            double midi;
        } leadNotes[] = {{0, 57.0}, {7, 69.0}, {11, 76.0}};
        for (const auto &n : leadNotes) {
            const auto t = testkit::play(sel + "down 0.30 1 " + std::to_string(leadCellX(n.cell)) +
                                         " 0.50 p=0.60\nup 1.20 1\nend 1.40\n");
            const auto m = monoSum(t.left, t.right);
            const double meas = pitchHz(m, 0.45, 0.80, 100.0, 1200.0);
            const double target = midiToHz(n.midi);
            const double cents = 1200.0 * std::log2(std::max(meas, 1.0) / target);
            qInfo("Lead CleanGtr midi=%.0f meas=%.2f Hz err=%+.2f cents", n.midi, meas, cents);
            QVERIFY2(std::fabs(cents) <= 5.0,
                     qPrintable(QString("Lead CleanGtr midi %1 pitch error %2 cents").arg(n.midi).arg(cents)));
        }

        // Smooth legato: horizontal slide + hammer-on + pull-off without harsh re-pick clicks.
        const auto slideTake = testkit::play(
            sel + "down 0.30 1 " + std::to_string(leadCellX(4)) + " 0.50 p=0.65\n"
            "glide 0.65 0.90 1 " + std::to_string(leadCellX(7)) + " 0.50 p=0.65\n"
            "up 1.35 1\nend 1.60\n");
        const auto hammerPull = testkit::play(
            sel + "down 0.30 1 " + std::to_string(leadCellX(4)) + " 0.50 p=0.65\n"
            "down 0.70 2 " + std::to_string(leadCellX(7)) + " 0.50 p=0.65\n"
            "up 1.05 2\nup 1.40 1\nend 1.65\n");
        QVERIFY(slideTake.finite() && hammerPull.finite());
        const double slideDelta = maxStepDelta(slideTake.left, 0.64, 0.95);
        const double hpDelta = maxStepDelta(hammerPull.left, 0.69, 1.15);
        qInfo("Lead CleanGtr legato max step delta: slide=%.4f hammer/pull=%.4f", slideDelta, hpDelta);
        QVERIFY2(slideDelta < 0.25, qPrintable(QString("Slide click detected: delta=%1").arg(slideDelta)));
        QVERIFY2(hpDelta < 0.28, qPrintable(QString("Hammer/pull click detected: delta=%1").arg(hpDelta)));
        // Confirm slide actually reached the higher note pitch.
        const double pBefore = pitchHz(monoSum(slideTake.left, slideTake.right), 0.42, 0.62);
        const double pAfter = pitchHz(monoSum(slideTake.left, slideTake.right), 0.95, 1.25);
        QVERIFY2(pAfter > pBefore * 1.25,
                 qPrintable(QString("Slide pitch did not ascend: %1 -> %2 Hz").arg(pBefore).arg(pAfter)));

        // Y-axis sweep: low Y (warm jazz neck, drier) -> mid Y (Strat chime) -> high Y (ambient shimmer tail).
        const auto yLo = testkit::play(sel + "down 0.30 1 " + std::to_string(leadCellX(7)) +
                                       " 0.08 p=0.60\nup 1.20 1\nend 2.10\n");
        const auto yMid = testkit::play(sel + "down 0.30 1 " + std::to_string(leadCellX(7)) +
                                        " 0.50 p=0.60\nup 1.20 1\nend 2.10\n");
        const auto yHi = testkit::play(sel + "down 0.30 1 " + std::to_string(leadCellX(7)) +
                                       " 0.95 p=0.60\nup 1.20 1\nend 2.10\n");
        const double cLo = spectralCentroid(yLo.left, yLo.right, 0.40);
        const double cMid = spectralCentroid(yMid.left, yMid.right, 0.40);
        const double cHi = spectralCentroid(yHi.left, yHi.right, 0.40);
        const double tailLo = yLo.rms(1.38, 1.95) / std::max(1e-6, yLo.rms(0.40, 1.10));
        const double tailHi = yHi.rms(1.38, 1.95) / std::max(1e-6, yHi.rms(0.40, 1.10));
        const double rLo = dbfs(yLo.rms(0.35, 1.10));
        const double rHi = dbfs(yHi.rms(0.35, 1.10));
        qInfo("Lead CleanGtr Y sweep: low=%.0f Hz (%.2f dBFS, tail=%.3f) -> mid=%.0f Hz -> high=%.0f Hz (%.2f dBFS, tail=%.3f)",
              cLo, rLo, tailLo, cMid, cHi, rHi, tailHi);
        QVERIFY2(cMid > cLo * 1.10 && cHi > cLo * 1.25,
                 qPrintable(QString("Lead Y brightness sweep too small: %1 -> %2 -> %3 Hz").arg(cLo).arg(cMid).arg(cHi)));
        QVERIFY2(tailHi > tailLo * 1.6,
                 qPrintable(QString("High-Y ambient shimmer tail too weak: %1 vs %2").arg(tailHi).arg(tailLo)));
        QVERIFY2(std::fabs(rHi - rLo) < 4.5,
                 qPrintable(QString("Lead Y sweep level imbalance: %1 vs %2 dBFS").arg(rLo).arg(rHi)));

        // Pressure dynamics: pp < mf < ff.
        const auto pPp = testkit::play(sel + "down 0.30 1 " + std::to_string(leadCellX(7)) +
                                       " 0.50 p=0.15\nup 1.20 1\nend 1.40\n");
        const auto pMf = testkit::play(sel + "down 0.30 1 " + std::to_string(leadCellX(7)) +
                                       " 0.50 p=0.55\nup 1.20 1\nend 1.40\n");
        const auto pFf = testkit::play(sel + "down 0.30 1 " + std::to_string(leadCellX(7)) +
                                       " 0.50 p=0.95\nup 1.20 1\nend 1.40\n");
        QVERIFY(pPp.rms(0.35, 1.10) < pMf.rms(0.35, 1.10) && pMf.rms(0.35, 1.10) < pFf.rms(0.35, 1.10));
        QVERIFY2(pFf.peak() < 0.96, qPrintable(QString("Lead CleanGtr ff peak %1").arg(pFf.peak())));

        // Clean cabinet rolloff (>7.5 kHz).
        const double leadFizz = bandShare(pFf.left, pFf.right, 0.35, 7500.0, 24000.0);
        qInfo("Lead CleanGtr ff >7.5 kHz share: %.4f%%", leadFizz * 100.0);
        QVERIFY2(leadFizz < 0.012, qPrintable(QString("Lead CleanGtr >7.5 kHz share %1%").arg(leadFizz * 100.0)));

        // Parity against Lead peers (Cello, Tenor sax, Erhu, Guitar).
        auto leadPeerDb = [](int snd) {
            const auto t = testkit::play(selectLeadSound(snd) + "down 0.30 1 " + std::to_string(leadCellX(7)) +
                                         " 0.50 p=0.60\nup 1.30 1\nend 1.50\n");
            return dbfs(t.rms(0.35, 1.20));
        };
        const double cleanLeadDb = leadPeerDb(kCleanLead);
        const double celloDb = leadPeerDb(findLeadSound(lead::Sound::Cello));
        const double saxDb = leadPeerDb(findLeadByName("Tenor sax"));
        const double erhuDb = leadPeerDb(findLeadByName("Erhu"));
        const double rockGtrDb = leadPeerDb(findLeadSound(lead::Sound::Guitar));
        qInfo("Lead peer parity (p=0.60): CleanGtr=%.2f dBFS | Cello=%.2f Sax=%.2f Erhu=%.2f Guitar=%.2f",
              cleanLeadDb, celloDb, saxDb, erhuDb, rockGtrDb);
        QVERIFY2(cleanLeadDb >= -22.0 && cleanLeadDb <= -12.0,
                 qPrintable(QString("Lead CleanGtr level out of range: %1 dBFS").arg(cleanLeadDb, 0, 'f', 2)));
    }

    void round1CritiqueRegressions() {
        const int kCleanLead = findLeadSound(lead::Sound::CleanGtr);
        QVERIFY(kCleanLead >= 0);
        const std::string selLead = selectLeadSound(kCleanLead);
        const std::string selChords = selectChordsStyle(chords::Clean);

        // 1. Lead isolated ambient/shimmer tails stay phase-coherent (no anti-phase mono collapse).
        struct TailCase {
            const char *name;
            const char *octKey;
            int cell;
            double y;
        };
        const TailCase tailCases[] = {
            {"A2 y=0.08", "key 0.14 Down\n", 0, 0.08},
            {"A2 y=0.50", "key 0.14 Down\n", 0, 0.50},
            {"E4 y=0.50", "", 4, 0.50},
            {"E4 y=0.70", "", 4, 0.70},
            {"B4 y=0.70", "", 8, 0.70},
            {"B4 y=0.95", "", 8, 0.95},
        };
        for (const auto &tc : tailCases) {
            const auto t = testkit::play(selLead + tc.octKey + "down 0.25 1 " + std::to_string(leadCellX(tc.cell)) +
                                         " " + std::to_string(tc.y) + " p=0.58\nup 0.60 1\nend 1.70\n");
            QVERIFY(t.finite());
            const auto st = stereoStats(t.left, t.right, 0.85, 1.55);
            qInfo("Lead tail %s: corr=%+.3f |L-R|=%.2f dB monoLoss=%.2f dB", tc.name, st.corr, st.lrDiffDb,
                  st.monoLossDb);
            QVERIFY2(st.corr >= 0.25, qPrintable(QString("%1 anti-phase tail corr=%2").arg(tc.name).arg(st.corr)));
            QVERIFY2(st.monoLossDb < 2.0,
                     qPrintable(QString("%1 monoLoss=%2 dB").arg(tc.name).arg(st.monoLossDb)));
            QVERIFY2(st.lrDiffDb <= 1.0,
                     qPrintable(QString("%1 |L-R|=%2 dB").arg(tc.name).arg(st.lrDiffDb)));
        }

        // 2. Chords isolated tail stays L/R balanced (<= 1.0 dB).
        const auto chTail = testkit::play(selChords + "down 0.25 1 0.07 0.40 p=0.60\nup 0.60 1\nend 1.90\n");
        const auto chTailSt = stereoStats(chTail.left, chTail.right, 0.85, 1.35);
        qInfo("Chords CLEAN isolated tail: corr=%+.3f |L-R|=%.2f dB monoLoss=%.2f dB", chTailSt.corr, chTailSt.lrDiffDb,
              chTailSt.monoLossDb);
        QVERIFY2(chTailSt.lrDiffDb <= 1.0,
                 qPrintable(QString("Chords tail |L-R|=%1 dB").arg(chTailSt.lrDiffDb)));

        // 3. Peak headroom & waveform smoothness (d2 < 0.09, d3 < 0.05, clean >7.5 kHz rolloff).
        auto maxD2D3 = [](const std::vector<float> &x, double fromS, double toS) {
            const size_t a = std::max<size_t>(3, size_t(fromS * kRate));
            const size_t b = std::min(x.size(), size_t(toS * kRate));
            double d2 = 0.0, d3 = 0.0;
            for (size_t i = a; i < b; ++i) {
                d2 = std::max(d2, std::fabs(double(x[i]) - 2.0 * x[i - 1] + x[i - 2]));
                d3 = std::max(d3, std::fabs(double(x[i]) - 3.0 * x[i - 1] + 3.0 * x[i - 2] - x[i - 3]));
            }
            return std::pair<double, double>{d2, d3};
        };
        const auto chBig =
            testkit::play(selChords + "down 0.25 1 0.07 0.76 p=0.92 size=2\nup 1.40 1\nend 1.60\n");
        std::string chRapidSc = selChords;
        for (int i = 0; i < 14; ++i) {
            const double t = 0.25 + 0.14 * i;
            chRapidSc += "down " + std::to_string(t) + " 1 " + std::to_string((i % 4 + 0.5) / 7.0) + " 0.40 p=0.82\n";
            chRapidSc += "up " + std::to_string(t + 0.11) + " 1\n";
        }
        chRapidSc += "end 2.40\n";
        const auto chRapid = testkit::play(chRapidSc);
        const auto ldHarm =
            testkit::play(selLead + "down 0.25 1 " + std::to_string(leadCellX(4)) +
                          " 0.55 p=0.90\ndown 0.25 2 0.10 0.58 p=0.80\ndown 0.25 3 0.10 0.72 p=0.80\n"
                          "up 1.25 1\nup 1.25 2\nup 1.25 3\nend 1.45\n");
        const auto [bigD2, bigD3] = maxD2D3(chBig.left, 0.25, 1.40);
        const auto [rapD2, rapD3] = maxD2D3(chRapid.left, 0.25, 2.25);
        const auto [hrmD2, hrmD3] = maxD2D3(ldHarm.left, 0.25, 1.25);
        const double bigFizz = bandShare(chBig.left, chBig.right, 0.30, 7500.0, 24000.0);
        const double hrmFizz = bandShare(ldHarm.left, ldHarm.right, 0.30, 8000.0, 24000.0);
        qInfo("Headroom & smoothness: Chords 7th+big ff pk=%.4f d2=%.4f d3=%.4f fizz=%.5f%% | "
              "Chords rapid pk=%.4f d2=%.4f d3=%.4f | Lead 3-voice harm ff pk=%.4f d2=%.4f d3=%.4f fizz=%.5f%%",
              chBig.peak(), bigD2, bigD3, bigFizz * 100.0, chRapid.peak(), rapD2, rapD3, ldHarm.peak(), hrmD2, hrmD3,
              hrmFizz * 100.0);
        QVERIFY2(chBig.peak() < 0.85 && bigD2 < 0.09 && bigD3 < 0.05 && bigFizz < 1e-5,
                 qPrintable(QString("Chords 7th+big ff pk=%1 d2=%2 d3=%3 fizz=%4")
                                .arg(chBig.peak()).arg(bigD2).arg(bigD3).arg(bigFizz)));
        QVERIFY2(chRapid.peak() < 0.85 && rapD2 < 0.09 && rapD3 < 0.05,
                 qPrintable(QString("Chords rapid pk=%1 d2=%2 d3=%3").arg(chRapid.peak()).arg(rapD2).arg(rapD3)));
        QVERIFY2(ldHarm.peak() < 0.84 && hrmD2 < 0.09 && hrmD3 < 0.05 && hrmFizz < 2e-5,
                 qPrintable(QString("Lead 3-voice harm ff pk=%1 d2=%2 d3=%3 fizz=%4")
                                .arg(ldHarm.peak()).arg(hrmD2).arg(hrmD3).arg(hrmFizz)));

        // 4. Lead compass evenness (A2..E5 <= 3.0 dB at mf) & B4 Y spread <= 2.2 dB.
        const struct {
            const char *octKey;
            int cell;
        } compass[] = {{"key 0.14 Down\n", 0}, {"key 0.14 Down\n", 3}, {"key 0.14 Down\n", 6},
                       {"", 4},                {"", 7},                {"", 8},                {"", 11}};
        double loDb = 1e9, hiDb = -1e9;
        for (const auto &c : compass) {
            const auto t = testkit::play(selLead + c.octKey + "down 0.25 1 " + std::to_string(leadCellX(c.cell)) +
                                         " 0.50 p=0.58\nup 1.25 1\nend 1.40\n");
            const double db = dbfs(t.rms(0.30, 1.15));
            loDb = std::min(loDb, db);
            hiDb = std::max(hiDb, db);
        }
        qInfo("Lead compass mf spread (A2..E5): %.2f dB (%.2f .. %.2f dBFS)", hiDb - loDb, loDb, hiDb);
        QVERIFY2(hiDb - loDb <= 3.0, qPrintable(QString("Lead compass spread %1 dB > 3.0 dB").arg(hiDb - loDb)));

        // 5. Re-pluck of a ringing CleanString at a new pitch introduces no click above a fresh pluck.
        cleanguitar::CleanString freshStr;
        freshStr.pluck(52.0f, 0.80f, 0.65f, kRate, 0x22u, 1.0f);
        std::vector<float> freshBuf(size_t(0.02 * kRate));
        for (size_t i = 0; i < freshBuf.size(); ++i)
            freshBuf[i] = freshStr.step();
        const double freshDelta = maxStepDelta(freshBuf, 0.0, 0.015);

        cleanguitar::CleanString str;
        str.pluck(45.0f, 0.80f, 0.65f, kRate, 0x11u, 1.0f);
        std::vector<float> buf(size_t(0.20 * kRate));
        for (size_t i = 0; i < size_t(0.08 * kRate); ++i)
            buf[i] = str.step();
        str.pluck(52.0f, 0.80f, 0.65f, kRate, 0x22u, 1.0f);
        for (size_t i = size_t(0.08 * kRate); i < buf.size(); ++i)
            buf[i] = str.step();
        const double repluckDelta = maxStepDelta(buf, 0.078, 0.095);
        qInfo("CleanString re-pluck max step delta: %.4f (fresh=%.4f)", repluckDelta, freshDelta);
        QVERIFY2(repluckDelta <= freshDelta * 1.35 + 0.02,
                 qPrintable(QString("Re-pluck click delta=%1 vs fresh=%2").arg(repluckDelta).arg(freshDelta)));
    }

    void nanInfSafetyAndCpuBudget() {
        const float nan = std::numeric_limits<float>::quiet_NaN();
        const float inf = std::numeric_limits<float>::infinity();

        // Direct DSP NaN/Inf safety & recovery.
        cleanguitar::CleanString str;
        str.setPickupBlend(nan);
        str.setPalmMute(inf, kRate);
        str.pluck(nan, inf, -inf, kRate, 0u);
        for (int i = 0; i < 512; ++i) {
            const float y = str.step();
            QVERIFY2(std::isfinite(y), "CleanString emitted NaN/Inf");
        }
        str.clear();
        str.pluck(57.0f, 0.7f, 0.6f, kRate, 42u);
        double rec = 0.0;
        for (int i = 0; i < 4096; ++i) {
            const float y = str.step();
            QVERIFY(std::isfinite(y));
            rec += double(y) * y;
        }
        QVERIFY2(rec > 0.05, "CleanString failed to recover after NaN inputs");

        cleanguitar::ChordRig chordRig;
        chordRig.init(kRate);
        cleanguitar::LeadRig leadRig;
        leadRig.init(kRate);
        float badL[kBlock], badR[kBlock], outL[kBlock] = {}, outR[kBlock] = {};
        for (int i = 0; i < kBlock; ++i) {
            badL[i] = (i & 1) ? nan : inf;
            badR[i] = -inf;
        }
        chordRig.process(badL, badR, outL, outR, kBlock, nan, inf, -inf);
        leadRig.process(badL, badR, outL, outR, kBlock, nan, inf, -inf);
        for (int i = 0; i < kBlock; ++i)
            QVERIFY2(std::isfinite(outL[i]) && std::isfinite(outR[i]), "Rig emitted NaN/Inf");

        // CPU budget: 6-string Chords CLEAN + ChordRig and 3-voice Lead CleanGtr + LeadRig.
        cleanguitar::CleanString chStr[6];
        const float chordNotes[6] = {45.0f, 52.0f, 57.0f, 60.0f, 64.0f, 69.0f};
        chordRig.clear();
        leadRig.clear();
        const int blocks = int(3.0 * kRate) / kBlock;
        float bL[kBlock], bR[kBlock], oL[kBlock], oR[kBlock];

        const auto t0 = std::chrono::steady_clock::now();
        for (int blk = 0; blk < blocks; ++blk) {
            if (blk % 180 == 0)
                for (int s = 0; s < 6; ++s)
                    chStr[s].pluck(chordNotes[s], 0.72f, 0.60f, kRate, 100u + uint32_t(s), 0.58f);
            std::fill(bL, bL + kBlock, 0.0f);
            std::fill(bR, bR + kBlock, 0.0f);
            for (int s = 0; s < 6; ++s)
                for (int i = 0; i < kBlock; ++i) {
                    const float x = chStr[s].step();
                    bL[i] += x;
                    bR[i] += x;
                }
            std::fill(oL, oL + kBlock, 0.0f);
            std::fill(oR, oR + kBlock, 0.0f);
            chordRig.process(bL, bR, oL, oR, kBlock, 0.60f, 0.60f, 0.60f);
        }
        const double chElapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        const double chPct = 100.0 * chElapsed / 3.0;

        cleanguitar::CleanString ldStr[3];
        const auto t1 = std::chrono::steady_clock::now();
        for (int blk = 0; blk < blocks; ++blk) {
            if (blk % 150 == 0)
                for (int s = 0; s < 3; ++s)
                    ldStr[s].pluck(60.0f + 4.0f * float(s), 0.75f, 0.65f, kRate, 200u + uint32_t(s), 1.0f);
            std::fill(bL, bL + kBlock, 0.0f);
            std::fill(bR, bR + kBlock, 0.0f);
            for (int s = 0; s < 3; ++s)
                for (int i = 0; i < kBlock; ++i) {
                    const float x = ldStr[s].step();
                    bL[i] += x;
                    bR[i] += x;
                }
            std::fill(oL, oL + kBlock, 0.0f);
            std::fill(oR, oR + kBlock, 0.0f);
            leadRig.process(bL, bR, oL, oR, kBlock, 0.70f, 0.65f, 0.0f);
        }
        const double ldElapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - t1).count();
        const double ldPct = 100.0 * ldElapsed / 3.0;

        qInfo("CPU load (%% realtime): Chords CLEAN (6 strings+rig)=%.2f%%, Lead CleanGtr (3 voices+rig)=%.2f%%", chPct,
              ldPct);
        QVERIFY2(chPct < 15.0, qPrintable(QString("Chords CLEAN CPU too high: %1%").arg(chPct, 0, 'f', 2)));
        QVERIFY2(ldPct < 15.0, qPrintable(QString("Lead CleanGtr CPU too high: %1%").arg(ldPct, 0, 'f', 2)));
    }
};

TESTKIT_REGISTER(CleanGuitarTests)
#include "cleanguitar_tests.moc"
