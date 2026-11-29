// The koto (src/koto.h, Arp "koto" and Lead "Koto"): a silk string plucked
// by a tsume by its fixed bridge, its back part ringing behind the movable
// bridge, into a paulownia box. In tune; finite and normal; a bright attack
// that the silk turns round, a long ring that sleeps; oshide pressing the
// note up a semitone or a whole tone with a hand's lag, and yuri rising only;
// re-plucks without clicks; on the Lead page, ato-oshi by pressing harder;
// on the Arp page, OSHI and OPEN; and the saved indices unchanged.

#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "arp.h"
#include "koto.h"
#include "lead.h"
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

int leadIndex(int model) {
    for (int i = 0; i < lead::kSounds; ++i)
        if (lead::sound(i).model == model)
            return i;
    return -1;
}
float cellX(int q) { return 0.22f + 0.78f * (float(q) + 0.5f) / 15.0f; }
std::string onLeadSound(int snd, const std::string &rest) {
    std::string s = "page 0 4\n";
    for (int k = 0; k < snd; ++k)
        s += fmt("key %.3f Right\n", 0.005 + 0.008 * k);
    return s + rest;
}
std::string onArpSound(int snd, const std::string &rest) {
    std::string s = "tempo 0 84\npage 0.05 5\n";
    for (int k = 0; k < snd; ++k)
        s += fmt("key %.3f Right\n", 0.1 + 0.01 * k);
    return s + rest;
}

// A koto note through its own box; `press(t)` is the left hand, semitones.
template <typename Press>
std::vector<float> renderKoto(float midi, float force, float where, double sec, Press press, double replAt = -1) {
    koto::Solo k;
    k.init(kRate);
    k.string().pluck(midi, force, where, 21u);
    const int n = int(sec * kRate);
    std::vector<float> l(size_t(n), 0.0f), r(size_t(n), 0.0f);
    for (int i = 0; i < n; i += 32) {
        const double t = double(i) / kRate;
        if (replAt >= 0 && i == int(replAt * kRate) / 32 * 32)
            k.string().pluck(midi, force, where, 22u);
        k.string().setPress(press(t));
        k.render(&l[size_t(i)], &r[size_t(i)], std::min(32, n - i), 1.0f, 0.0f);
    }
    for (size_t i = 0; i < l.size(); ++i)
        l[i] = 0.5f * (l[i] + r[i]);
    return l;
}
std::vector<float> renderKoto(float midi, float force, float where, double sec) {
    return renderKoto(midi, force, where, sec, [](double) { return 0.0f; });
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
// The power spectrum's centroid over a window, on a 50 Hz grid to 10 kHz:
// steady through the pluck's small pitch bloom, which smears single harmonics.
double spectralCentroid(const std::vector<float> &x, double from, double len) {
    double num = 0, den = 0;
    for (double f = 50.0; f <= 10000.0; f += 50.0) {
        const double a = std::pow(10.0, levelAt(x, from, len, f) / 20.0);
        num += a * a * f;
        den += a * a;
    }
    return num / std::max(den, 1e-30);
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
std::vector<float> monoOf(const testkit::Take &t) {
    std::vector<float> m(t.left.size());
    for (size_t i = 0; i < m.size(); ++i)
        m[i] = 0.5f * (t.left[i] + t.right[i]);
    return m;
}

} // namespace

class KotoTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("dev", "savedIndicesUnchanged inTuneAcrossRange finiteNormalAndInRange brightAttackLongRoundRing "
                       "oshidePressesUpWithAHandsLag yuriOnlyRises replucksWithoutClicks")
    Q_CLASSINFO("alone", "realtimeCpuBudget")

private slots:
    void savedIndicesUnchanged() {
        QCOMPARE(int(arp::Koto), 27);
        QCOMPARE(QString::fromUtf8(arp::soundName(arp::Koto)), QStringLiteral("koto"));
        QVERIFY(arp::hasSwitch(arp::Koto));
        QCOMPARE(QString::fromUtf8(arp::switchName(arp::Koto, false)), QStringLiteral("OSHI"));
        QCOMPARE(QString::fromUtf8(arp::switchName(arp::Koto, true)), QStringLiteral("OPEN"));
        QCOMPARE(leadIndex(lead::Sound::Koto), 35);
        QCOMPARE(QString::fromUtf8(lead::sound(35).style), QStringLiteral("Japanese, oshide"));
        QCOMPARE(QString::fromUtf8(lead::sound(30).name), QStringLiteral("Trumpet"));
    }

    void inTuneAcrossRange() {
        // Hirajoshi on D, from the lowest string to the top.
        for (float midi : {50.0f, 55.0f, 58.0f, 63.0f, 67.0f, 74.0f, 81.0f}) {
            const auto x = renderKoto(midi, 0.7f, 0.8f, 1.0);
            const double hz = midiToHz(midi), got = peakHz(x, 0.15, 0.5, hz), err = centsDiff(got, hz);
            qInfo("koto midi %.0f: %.2f Hz, %+.2f cents", double(midi), got, err);
            QVERIFY2(std::fabs(err) < 4.0, qPrintable(QStringLiteral("midi %1 off by %2 cents").arg(midi).arg(err)));
        }
    }

    void finiteNormalAndInRange() {
        const auto x = renderKoto(50.0f, 1.0f, 1.0f, 8.0, [](double t) { return t > 0.5 ? 2.0f : 0.0f; });
        QVERIFY(allNormal(x));
        double pk = 0;
        for (float v : x)
            pk = std::max(pk, double(std::fabs(v)));
        qInfo("koto D3 hard, pressed: peak %.3f", pk);
        // (At unit gain: the pages scale it to sit beside their neighbours.)
        QVERIFY2(pk > 0.03 && pk < 3.0, qPrintable(QStringLiteral("peak %1").arg(pk)));
        koto::String s;
        s.init(kRate);
        s.pluck(std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
                -std::numeric_limits<float>::infinity(), 1u);
        s.setPress(std::numeric_limits<float>::quiet_NaN());
        for (int i = 0; i < 4800; ++i)
            QVERIFY(std::isfinite(s.step()));
    }

    void brightAttackLongRoundRing() {
        // The tsume by the bridge speaks nearly every harmonic; silk takes
        // the upper ones within a few hundred ms; the fundamental rings on
        // for seconds, a low string longer; then it sleeps.
        const double f0 = midiToHz(62);
        const auto x = renderKoto(62.0f, 0.8f, 0.9f, 9.0);
        const double cA = spectralCentroid(x, 0.003, 0.04), cL = spectralCentroid(x, 1.0, 0.3);
        const double drop = levelAt(x, 0.1, 0.3, f0) - levelAt(x, 2.1, 0.3, f0);
        const auto lo = renderKoto(50.0f, 0.8f, 0.9f, 3.0);
        const double loDrop = levelAt(lo, 0.1, 0.3, midiToHz(50)) - levelAt(lo, 2.1, 0.3, midiToHz(50));
        qInfo("koto D4: centroid %.0f Hz at the pick, %.0f Hz at 1 s; fundamental -%.1f dB over 2 s (D3 -%.1f)", cA,
              cL, drop, loDrop);
        QVERIFY2(cA > 2.0 * cL, "the tsume's attack must be far brighter than the ring");
        QVERIFY2(cA > 3.0 * f0, "the pick by the bridge must light many harmonics");
        // (60 dB over a T60 of about 4 s at D4: some 30 dB in 2 s.)
        QVERIFY2(drop > 10.0 && drop < 42.0, qPrintable(QStringLiteral("fundamental drop %1 dB").arg(drop)));
        QVERIFY2(loDrop < drop, "a low string must ring longer");
        // Where: right at the end is brighter than toward the ji.
        const auto ji = renderKoto(62.0f, 0.8f, 0.0f, 0.4), end = renderKoto(62.0f, 0.8f, 1.0f, 0.4);
        QVERIFY2(spectralCentroid(end, 0.003, 0.04) > 1.2 * spectralCentroid(ji, 0.003, 0.04),
                 "plucking at the end must be brighter than toward the bridge");
        koto::String s;
        s.init(kRate);
        s.pluck(67.0f, 0.8f, 0.8f, 4u);
        for (int i = 0; i < int(12 * kRate) && s.active(); ++i)
            s.step();
        QVERIFY2(!s.active(), "a koto string must sleep once silent");
    }

    void oshidePressesUpWithAHandsLag() {
        // Ato-oshi: a semitone, then a whole tone, pushed up after the pluck;
        // the hand takes a few tens of milliseconds, not an instant, nor ages.
        for (float semis : {1.0f, 2.0f}) {
            const auto x = renderKoto(62.0f, 0.8f, 0.8f, 1.6, [&](double t) { return t >= 0.5 ? semis : 0.0f; });
            const double hz = midiToHz(62), want = hz * std::exp2(semis / 12.0);
            const double before = peakHz(x, 0.2, 0.28, hz, 30.0), after = peakHz(x, 0.9, 0.5, want, 40.0);
            // When does it get 90 % of the way?
            double reach = -1;
            for (double t = 0.5; t < 1.0; t += 0.01) {
                const double f = peakHz(x, t, 0.04, hz * std::exp2(0.5 * semis / 12.0), 160.0);
                if (centsDiff(f, hz) > 0.9 * 100.0 * semis) {
                    reach = t - 0.5;
                    break;
                }
            }
            qInfo("koto oshide %.0f: %+.1f cents before, %+.1f after; 90 %% in %.0f ms", double(semis),
                  centsDiff(before, hz), centsDiff(after, hz), reach * 1000.0);
            QVERIFY2(std::fabs(centsDiff(before, hz)) < 5.0, "in tune before the press");
            QVERIFY2(std::fabs(centsDiff(after, want)) < 8.0, "pressed onto the note above");
            QVERIFY2(reach > 0.02 && reach < 0.25, qPrintable(QStringLiteral("press took %1 s").arg(reach)));
        }
    }

    void yuriOnlyRises() {
        // Yuri is the press rocked: the pitch swings above the note, never under.
        const double hz = midiToHz(64);
        const auto x = renderKoto(64.0f, 0.8f, 0.8f, 2.5, [](double t) {
            return t < 0.5 ? 0.0f : float(0.3 * (0.5 - 0.5 * std::cos(2.0 * M_PI * 5.0 * (t - 0.5))));
        });
        double lo = 1e9, hi = -1e9;
        for (double t = 0.8; t < 2.2; t += 0.02) {
            const double c = centsDiff(peakHz(x, t, 0.05, hz * std::exp2(0.15 / 12.0), 80.0), hz);
            lo = std::min(lo, c);
            hi = std::max(hi, c);
        }
        qInfo("koto yuri: from %+.1f to %+.1f cents", lo, hi);
        QVERIFY2(lo > -8.0, "yuri must not dip under the note");
        QVERIFY2(hi > 12.0, "yuri must rise audibly");
    }

    void replucksWithoutClicks() {
        const auto x = renderKoto(62.0f, 0.8f, 0.8f, 1.4, [](double) { return 0.0f; }, 0.7);
        const double first = maxStep(x, 0.0, 0.05), again = maxStep(x, 0.69, 0.76);
        qInfo("koto steps: first pluck %.4f, re-pluck %.4f", first, again);
        QVERIFY2(again < 1.3 * first, "a re-pluck of a ringing string must not click");
    }

    void atoOshiOnTheLeadPage() {
        // Pressing harder after the pluck bends the note up, as much as a
        // whole tone; easing off lets it back down.
        const int snd = leadIndex(lead::Sound::Koto);
        const auto tk = testkit::play(onLeadSound(
            snd, fmt("down 0.40 1 %.4f 0.7 p=0.45\nglide 1.00 1.20 1 %.4f 0.7 p=0.90\n"
                     "glide 2.00 2.20 1 %.4f 0.7 p=0.45\nup 3.00 1\nend 3.20\n",
                     cellX(6), cellX(6), cellX(6))));
        QVERIFY(tk.error.empty() && tk.finite());
        const auto m = monoOf(tk);
        double best = -1e9, hz = 220;
        for (int k = 48; k <= 84; ++k) {
            const double l = levelAt(m, 0.6, 0.3, midiToHz(k));
            if (l > best)
                best = l, hz = midiToHz(k);
        }
        const double a = peakHz(m, 0.55, 0.4, hz, 40.0);
        const double b = peakHz(m, 1.45, 0.45, hz * std::exp2(2.0 / 12.0), 60.0);
        const double c = peakHz(m, 2.45, 0.45, hz, 60.0);
        qInfo("koto lead ato-oshi: %.1f Hz, pressed %+.0f cents, released %+.0f cents", a, centsDiff(b, a),
              centsDiff(c, a));
        QVERIFY2(centsDiff(b, a) > 150.0 && centsDiff(b, a) < 215.0, "pressing harder must bend up toward a whole tone");
        QVERIFY2(std::fabs(centsDiff(c, a)) < 15.0, "easing off must come back to the note");
        QVERIFY2(tk.peak() < 1.0, "in range");
    }

    void oshiAndOpenOnTheArpPage() {
        // OSHI (the default) and OPEN both play in range at a level beside
        // the harp; the switch says which.
        const std::string body =
            "tap 0.300 0.7480 0.7120\ntap 0.350 0.6995 0.01\ndown 0.500 1 0.0362 0.3200 p=0.6\n"
            "down 0.520 2 0.0900 0.3200 p=0.6\ndown 0.540 3 0.1400 0.3200 p=0.6\nup 5.000 1\nup 5.000 2\n"
            "up 5.000 3\nend 5.5\n";
        const auto koto = testkit::play(onArpSound(arp::Koto, body));
        const auto harp = testkit::play(onArpSound(arp::Harp, body));
        QVERIFY(koto.error.empty() && koto.finite() && harp.finite());
        const double kDb = db(rmsOf(monoOf(koto), 1.0, 4.8)), hDb = db(rmsOf(monoOf(harp), 1.0, 4.8));
        qInfo("arp levels: koto %.1f dB, harp %.1f dB; koto peak %.3f", kDb, hDb, koto.peak());
        QVERIFY2(koto.peak() < 1.0, "in range");
        QVERIFY2(std::fabs(kDb - hDb) < 5.0, "the koto must sit beside the harp");
        testkit::play(onArpSound(arp::Koto, "down 0.500 1 0.0362 0.3200 p=0.6\nup 0.9 1\nend 1.0\n"),
                      [](Session &s) {
                          QVERIFY2(s.pageStatus().contains(QStringLiteral("oshide")), qPrintable(s.pageStatus()));
                      });
        testkit::play(onArpSound(arp::Koto, "key 0.4 /\ndown 0.500 1 0.0362 0.3200 p=0.6\nup 0.9 1\nend 1.0\n"),
                      [](Session &s) {
                          QVERIFY2(s.pageStatus().contains(QStringLiteral("open")), qPrintable(s.pageStatus()));
                      });
    }

    void realtimeCpuBudget() {
        TENFOLD_TIMED();
        constexpr int kN = 8;
        koto::Solo k[kN];
        for (int i = 0; i < kN; ++i) {
            k[i].init(kRate);
            k[i].string().pluck(50.0f + 3.0f * float(i), 0.9f, 0.8f, uint32_t(i + 1));
            k[i].string().setPress(1.0f);
        }
        std::vector<float> l(64), r(64);
        const auto t0 = std::chrono::steady_clock::now();
        for (int f = 0; f < int(kRate); f += 64)
            for (auto &x : k)
                x.render(l.data(), r.data(), 64, 1.0f, 0.0f);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        qInfo("koto: %.3f%% of real time per voice (string, back string, box; %.2f ms for 1 s)", ms / 10.0 / kN, ms);
        QVERIFY2(ms / 10.0 / kN < 1.0, "a koto voice must cost under 1 % of real time");
    }
};

TESTKIT_REGISTER(KotoTests)

#include "koto_tests.moc"
