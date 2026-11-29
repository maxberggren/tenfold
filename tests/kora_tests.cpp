// The kora (src/kora.h, Arp "kora"): nylon strings on one bridge over a
// calabash and cowhide, with a nyenyemo buzzer. In tune; finite and normal;
// a low string ringing longer than a high one and sleeping; the thumb rounder
// than the nailed index; the buzz on firm notes only, and off with the
// switch; the scale's neighbours on alternate rows; re-plucks without clicks;
// on the Arp page, a kumbengo at a level beside its neighbours; and the
// saved indices of every older Arp sound unchanged.

#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "arp.h"
#include "kora.h"
#include "offline.h"
#include "parts.h"
#include "testkit.h"

using namespace tf;

namespace {

constexpr float kRate = 48000.0f;

template <typename... A>
std::string fmt(const char *f, A... a) {
    char buf[256];
    std::snprintf(buf, sizeof buf, f, a...);
    return buf;
}

// A kora note: one string through the shared body.
std::vector<float> renderKora(float midi, float force, float bright, bool buzz, double sec,
                              std::vector<float> *right = nullptr, double replAt = -1) {
    kora::String s;
    s.init(kRate);
    kora::Body b;
    b.init(kRate);
    b.setBuzz(buzz);
    s.pluck(midi, force, bright, 11u);
    const int n = int(sec * kRate);
    std::vector<float> l(size_t(n), 0.0f), r(size_t(n), 0.0f), il(64), ir(64);
    for (int i = 0; i < n; i += 64) {
        if (replAt >= 0 && i == int(replAt * kRate) / 64 * 64)
            s.pluck(midi, force, bright, 12u);
        const int m = std::min(64, n - i);
        for (int j = 0; j < m; ++j)
            il[size_t(j)] = ir[size_t(j)] = 0.5f * s.step();
        b.process(il.data(), ir.data(), &l[size_t(i)], &r[size_t(i)], m);
    }
    if (right)
        *right = r;
    return l;
}

double rmsOf(const std::vector<float> &x, double from, double to) {
    const size_t a = size_t(std::max(0.0, from) * kRate);
    const size_t b = std::min(x.size(), size_t(to * kRate));
    double s = 0.0;
    for (size_t i = a; i < b; ++i)
        s += double(x[i]) * double(x[i]);
    return b > a ? std::sqrt(s / double(b - a)) : 0.0;
}
double db(double v) { return 20.0 * std::log10(v + 1e-12); }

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
    const double lo = hz * std::exp2(-cents / 1200.0), hi = hz * std::exp2(cents / 1200.0);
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

// Energy above `hz`, by a second difference (a gentle high-pass), over the
// total: the buzz's sizzle.
double hiShare(const std::vector<float> &x, double from, double to) {
    const size_t a = std::max<size_t>(2, size_t(from * kRate)), b = std::min(x.size(), size_t(to * kRate));
    double hi = 0, all = 0;
    for (size_t i = a; i < b; ++i) {
        const double d = x[i] - 2.0 * x[i - 1] + x[i - 2];
        hi += d * d;
        all += double(x[i]) * x[i];
    }
    return hi / std::max(all, 1e-30);
}

double maxStep(const std::vector<float> &x, double from, double to) {
    const size_t a = std::max<size_t>(1, size_t(from * kRate)), b = std::min(x.size(), size_t(to * kRate));
    double s = 0;
    for (size_t i = a; i < b; ++i)
        s = std::max(s, double(std::fabs(x[i] - x[i - 1])));
    return s;
}

bool allNormal(const std::vector<float> &x) {
    for (float v : x)
        if (!std::isfinite(v) || std::fpclassify(v) == FP_SUBNORMAL)
            return false;
    return true;
}

std::string onArpSound(int snd, const std::string &rest) {
    std::string s = "tempo 0 104\npage 0.05 5\n";
    for (int k = 0; k < snd; ++k)
        s += fmt("key %.3f Right\n", 0.1 + 0.01 * k);
    return s + rest;
}

} // namespace

class KoraTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("dev", "savedIndicesUnchanged inTuneAcrossRange finiteNormalAndInRange lowRingsLongerAndSleeps "
                       "thumbRounderThanIndex buzzOnFirmNotesOnly rowsAlternate replucksWithoutClicks")
    Q_CLASSINFO("alone", "realtimeCpuBudget")

private slots:
    void savedIndicesUnchanged() {
        // Saved loops store the sound's index: the older Arp sounds keep
        // theirs, the kora and the koto go on the end.
        QVERIFY(int(arp::SoundCount) >= 28); // (sounds added later go on the end)
        QCOMPARE(int(arp::Pluck), 0);
        QCOMPARE(int(arp::Gamelan), 14);
        QCOMPARE(int(arp::Nylon), 15);
        QCOMPARE(int(arp::Felt), 16);
        QCOMPARE(int(arp::Chladni), 17);
        QCOMPARE(int(arp::Kora), 26);
        QCOMPARE(int(arp::Koto), 27);
        QCOMPARE(QString::fromUtf8(arp::soundName(arp::Chladni)), QStringLiteral("chladni"));
        QCOMPARE(QString::fromUtf8(arp::soundName(arp::Kora)), QStringLiteral("kora"));
        QCOMPARE(QString::fromUtf8(arp::soundShort(arp::Kora)), QStringLiteral("KORA"));
        QVERIFY(arp::hasSwitch(arp::Kora));
        QCOMPARE(QString::fromUtf8(arp::switchName(arp::Kora, false)), QStringLiteral("BUZZ"));
        QCOMPARE(QString::fromUtf8(arp::switchName(arp::Kora, true)), QStringLiteral("CLEAR"));
        // A loop's settings round-trip with the new sounds' indices.
        for (int snd : {int(arp::Chladni), int(arp::Kora), int(arp::Koto)}) {
            arp::Settings s;
            s.sound = snd;
            Command c;
            s.pack(c);
            arp::Settings t;
            t.unpack(c);
            QCOMPARE(t.sound, snd);
        }
    }

    void inTuneAcrossRange() {
        for (float midi : {41.0f, 48.0f, 55.0f, 62.0f, 69.0f, 76.0f, 81.0f}) {
            const auto x = renderKora(midi, 0.7f, 0.5f, false, 1.0);
            const double hz = midiToHz(midi), got = peakHz(x, 0.1, 0.5, hz), err = centsDiff(got, hz);
            qInfo("kora midi %.0f: %.2f Hz, %+.2f cents", double(midi), got, err);
            QVERIFY2(std::fabs(err) < 4.0, qPrintable(QStringLiteral("midi %1 off by %2 cents").arg(midi).arg(err)));
        }
    }

    void finiteNormalAndInRange() {
        std::vector<float> r;
        const auto l = renderKora(41.0f, 1.0f, 1.0f, true, 6.0, &r);
        QVERIFY(allNormal(l) && allNormal(r));
        double pk = 0;
        for (size_t i = 0; i < l.size(); ++i)
            pk = std::max({pk, double(std::fabs(l[i])), double(std::fabs(r[i]))});
        qInfo("kora F2 hard, buzzing: peak %.3f", pk);
        QVERIFY2(pk > 0.05 && pk < 1.0, qPrintable(QStringLiteral("peak %1").arg(pk)));
        kora::String s;
        s.init(kRate);
        s.pluck(std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
                -std::numeric_limits<float>::infinity(), 1u);
        for (int i = 0; i < 4800; ++i)
            QVERIFY(std::isfinite(s.step()));
    }

    void lowRingsLongerAndSleeps() {
        const auto lo = renderKora(43.0f, 0.7f, 0.5f, false, 8.0), hi = renderKora(79.0f, 0.7f, 0.5f, false, 8.0);
        const double loDrop = levelAt(lo, 0.1, 0.3, midiToHz(43)) - levelAt(lo, 1.6, 0.3, midiToHz(43));
        const double hiDrop = levelAt(hi, 0.1, 0.3, midiToHz(79)) - levelAt(hi, 1.6, 0.3, midiToHz(79));
        qInfo("kora fundamental drop over 1.5 s: G2 %.1f dB, G5 %.1f dB", loDrop, hiDrop);
        QVERIFY2(loDrop > 4.0 && loDrop < 35.0, qPrintable(QStringLiteral("G2 drop %1").arg(loDrop)));
        QVERIFY2(hiDrop > loDrop + 6.0, "a short treble string must die well before a bass string");
        kora::String s;
        s.init(kRate);
        s.pluck(60.0f, 0.8f, 0.5f, 3u);
        for (int i = 0; i < int(9 * kRate) && s.active(); ++i)
            s.step();
        QVERIFY2(!s.active(), "a kora string must sleep once silent");
    }

    void thumbRounderThanIndex() {
        // The colour moves from thumb flesh to index nail: brighter.
        const auto flesh = renderKora(64.0f, 0.7f, 0.0f, false, 0.5), nail = renderKora(64.0f, 0.7f, 1.0f, false, 0.5);
        const double f = hiShare(flesh, 0.0, 0.12), n = hiShare(nail, 0.0, 0.12);
        qInfo("kora attack high share: flesh %.5f, nail %.5f", f, n);
        QVERIFY2(n > 1.5 * f, "a nail pluck must be brighter than flesh");
    }

    void buzzOnFirmNotesOnly() {
        // The nyenyemo lifts only when the bridge swings hard: a firm low
        // note sizzles, a soft one hardly; with it off, nothing does.
        const auto firmOn = renderKora(48.0f, 1.0f, 0.5f, true, 1.0), firmOff = renderKora(48.0f, 1.0f, 0.5f, false, 1.0);
        const auto softOn = renderKora(48.0f, 0.15f, 0.5f, true, 1.0), softOff = renderKora(48.0f, 0.15f, 0.5f, false, 1.0);
        const double firm = 10.0 * std::log10(hiShare(firmOn, 0.02, 0.5) / hiShare(firmOff, 0.02, 0.5));
        const double soft = 10.0 * std::log10(hiShare(softOn, 0.02, 0.5) / hiShare(softOff, 0.02, 0.5));
        qInfo("kora buzz: firm +%.1f dB of sizzle, soft +%.1f dB", firm, soft);
        QVERIFY2(firm > 8.0, "a firm note must buzz on the nyenyemo");
        QVERIFY2(soft < firm - 6.0, "a soft note must buzz far less than a firm one");
    }

    void rowsAlternate() {
        // Up the scale (F major, the kora's silaba from F), each note is on
        // the other row from the last: a run ripples between the hands.
        const int scale[] = {41, 43, 45, 46, 48, 50, 52, 53, 55, 57, 58, 60, 62, 64, 65};
        for (size_t i = 1; i < sizeof scale / sizeof *scale; ++i)
            QVERIFY2(kora::leftRow(float(scale[i])) != kora::leftRow(float(scale[i - 1])),
                     qPrintable(QStringLiteral("midi %1 and %2 on one row").arg(scale[i - 1]).arg(scale[i])));
    }

    void replucksWithoutClicks() {
        const auto x = renderKora(57.0f, 0.8f, 0.6f, false, 1.4, nullptr, 0.7);
        const double first = maxStep(x, 0.0, 0.05), again = maxStep(x, 0.69, 0.76);
        qInfo("kora steps: first pluck %.4f, re-pluck %.4f", first, again);
        QVERIFY2(again < 1.3 * first, "a re-pluck of a ringing string must not click");
    }

    void kumbengoOnThePage() {
        // A held chord on the Arp page as a kora, accents every three: in
        // range, finite, about as loud as the harp and the nylon guitar; the
        // switch takes the buzzer off and says so.
        const std::string body =
            "tap 0.300 0.6705 0.01\ndown 0.500 1 0.0362 0.2200 p=0.6\ndown 0.520 2 0.0900 0.2200 p=0.6\n"
            "down 0.540 3 0.1400 0.2200 p=0.6\nup 4.000 1\nup 4.000 2\nup 4.000 3\nend 4.5\n";
        auto level = [&](int snd) {
            const auto tk = testkit::play(onArpSound(snd, body));
            return std::make_pair(tk, db(std::sqrt(0.5 * (std::pow(rmsOf(tk.left, 1.0, 3.8), 2) +
                                                          std::pow(rmsOf(tk.right, 1.0, 3.8), 2)))));
        };
        const auto [kora, kDb] = level(arp::Kora);
        const auto [harp, hDb] = level(arp::Harp);
        const auto [nylon, nDb] = level(arp::Nylon);
        qInfo("arp levels: kora %.1f dB, harp %.1f dB, nylon %.1f dB; kora peak %.3f", kDb, hDb, nDb, kora.peak());
        QVERIFY(kora.error.empty() && kora.finite());
        QVERIFY2(kora.peak() < 1.0 && kDb > -40.0, "kora level out of range");
        QVERIFY2(std::fabs(kDb - 0.5 * (hDb + nDb)) < 4.0, "the kora must sit beside the harp and the nylon");
        testkit::play(onArpSound(arp::Kora, "down 0.500 1 0.0362 0.2200 p=0.6\nkey 1.0 /\nup 1.400 1\nend 1.5\n"),
                      [](Session &s) {
                          QVERIFY2(s.pageStatus().contains(QStringLiteral("kora")), qPrintable(s.pageStatus()));
                          QVERIFY2(s.pageStatus().contains(QStringLiteral("no buzzer")), qPrintable(s.pageStatus()));
                      });
    }

    void realtimeCpuBudget() {
        TENFOLD_TIMED();
        constexpr int kN = 16;
        kora::String s[kN];
        kora::Body b;
        b.init(kRate);
        for (int i = 0; i < kN; ++i) {
            s[i].init(kRate);
            s[i].pluck(41.0f + 2.5f * float(i), 0.9f, 0.6f, uint32_t(i + 1));
        }
        std::vector<float> il(64), ir(64), l(64), r(64);
        const auto t0 = std::chrono::steady_clock::now();
        for (int f = 0; f < int(kRate); f += 64) {
            for (int j = 0; j < 64; ++j) {
                float acc = 0;
                for (auto &x : s)
                    acc += x.step();
                il[size_t(j)] = ir[size_t(j)] = acc;
            }
            b.process(il.data(), ir.data(), l.data(), r.data(), 64);
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        qInfo("kora: %.3f%% of real time per string (16 strings and the body, %.2f ms for 1 s)", ms / 10.0 / kN, ms);
        QVERIFY2(ms / 10.0 / kN < 0.5, "a kora string must cost under 0.5 % of real time");
    }
};

TESTKIT_REGISTER(KoraTests)

#include "kora_tests.moc"
