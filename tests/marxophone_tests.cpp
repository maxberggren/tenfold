// The Marxophone (src/marxophone.h, Lead "Marxophone"): lead hammers on
// spring steel bouncing on double courses. The tremolo is the collisions':
// its gaps as the recordings' (docs/marxophone-research.md), spreading out
// while the key is held lightly and crowding together when it is pressed
// deep; a tap is a stroke or two; in tune; finite at the extremes; undamped
// strings that still sleep; a slide that plays the keys it crosses.

#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "lead.h"
#include "marxophone.h"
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

int marxIndex() {
    for (int i = 0; i < lead::kSounds; ++i)
        if (lead::sound(i).model == lead::Sound::Marx)
            return i;
    return -1;
}

float cellX(int q) { return 0.22f + 0.78f * (float(q) + 0.5f) / 15.0f; }

std::string onMarx(const std::string &rest) {
    std::string s = "page 0 4\n";
    for (int k = 0; k < marxIndex(); ++k)
        s += fmt("key %.3f Right\n", 0.005 + 0.008 * k);
    return s + rest;
}

struct Played {
    std::vector<float> m;
    std::vector<double> at; // the bounces, in seconds (two strings met a moment apart are one)
    bool asleep = false;
};
Played play(float midi, float force, float depth, double hold, double total, uint32_t seed = 5, float where = 0.4f) {
    static marx::Key k;
    k.init(kRate, seed);
    k.press(midi, force, where, depth);
    const int n = int(total * kRate) / 16 * 16;
    std::vector<float> l(static_cast<size_t>(n)), r(static_cast<size_t>(n));
    Played p;
    int seen = 0;
    for (int i = 0; i < n; i += 16) {
        const double t = double(i) / kRate;
        if (t >= hold)
            k.course().lift();
        k.render(&l[size_t(i)], &r[size_t(i)], 16, 1.0f, 0.0f);
        if (k.course().strikes() != seen) {
            seen = k.course().strikes();
            if (seen > 0 && (p.at.empty() || t - p.at.back() > 0.012))
                p.at.push_back(t);
        }
    }
    p.asleep = !k.active();
    p.m.resize(l.size());
    for (size_t i = 0; i < l.size(); ++i)
        p.m[i] = 0.5f * (l[i] + r[i]);
    return p;
}

double rmsOf(const std::vector<float> &x, double from, double to) {
    const size_t a = size_t(from * kRate), b = std::min(x.size(), size_t(to * kRate));
    double s = 0;
    for (size_t i = a; i < b; ++i)
        s += double(x[i]) * double(x[i]);
    return b > a ? std::sqrt(s / double(b - a)) : 0.0;
}
double levelAt(const std::vector<float> &x, double from, double len, double hz) {
    const size_t a = size_t(from * kRate), n = size_t(len * kRate);
    double re = 0, im = 0;
    for (size_t i = 0; i < n && a + i < x.size(); ++i) {
        const double w = 0.5 - 0.5 * std::cos(2 * M_PI * double(i) / double(n - 1));
        re += w * x[a + i] * std::cos(2 * M_PI * hz / kRate * double(i));
        im += w * x[a + i] * std::sin(2 * M_PI * hz / kRate * double(i));
    }
    return std::sqrt(re * re + im * im) / double(n);
}
double peakHz(const std::vector<float> &x, double from, double len, double hz) {
    double best = hz, top = -1;
    for (double c = -40; c <= 40; c += 0.5) {
        const double f = hz * std::exp2(c / 1200.0), l = levelAt(x, from, len, f);
        if (l > top)
            top = l, best = f;
    }
    return best;
}
bool allNormal(const std::vector<float> &x) {
    for (float v : x)
        if (!std::isfinite(v))
            return false;
    return true;
}

} // namespace

class MarxophoneTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("dev", "savedIndicesUnchanged theBouncesSpreadOut pressedDeepTheyCrowd aKeyLeftDownRingsOn aTapIsAStrokeOrTwo inTune "
                       "finiteAtTheExtremes undampedButItSleeps slidingPlaysTheKeys")
    Q_CLASSINFO("alone", "realtimeCpuBudget")

private slots:
    void savedIndicesUnchanged() {
        QCOMPARE(marxIndex(), 36); // (after the koto; sounds added later go on the end)
        QCOMPARE(QString::fromUtf8(lead::sound(35).name), QStringLiteral("Koto"));
        QCOMPARE(int(lead::Sound::Marx), 24);
    }

    void theBouncesSpreadOut() {
        // Recordings: 70-85 ms apart at first, up to 110-125 as they die.
        for (float midi : {60.0f, 67.0f, 74.0f, 81.0f}) {
            const Played p = play(midi, 0.6f, 0.5f, 3.0, 3.0);
            QVERIFY2(p.at.size() >= 7, qPrintable(QString::number(p.at.size())));
            QVERIFY2(p.at[0] < 0.004, "the note must speak at once");
            const double first = p.at[1] - p.at[0], last = p.at[p.at.size() - 1] - p.at[p.at.size() - 2];
            qInfo("marx %.0f: %d bounces, %.0f ms to %.0f ms", double(midi), int(p.at.size()), 1e3 * first, 1e3 * last);
            QVERIFY2(first > 0.066 && first < 0.095, qPrintable(QString::number(first)));
            QVERIFY2(last > 1.2 * first && last < 0.145, qPrintable(QString::number(last)));
        }
    }

    void pressedDeepTheyCrowd() {
        const Played p = play(74.0f, 0.6f, 1.0f, 1.0, 1.0);
        QVERIFY(p.at.size() >= 8);
        const double first = p.at[1] - p.at[0], later = p.at[7] - p.at[6];
        qInfo("marx pressed deep: %.0f ms to %.0f ms", 1e3 * first, 1e3 * later);
        QVERIFY2(later < 0.8 * first, "pressed deep, the bounces must crowd together");
    }

    void aKeyLeftDownRingsOn() {
        // A hammer come to rest on or over the strings takes nothing more
        // from them: half a second after its last bounce a held note still
        // sounds about as it does let go.
        for (float depth : {0.5f, 0.85f}) {
            const Played held = play(72.0f, 0.7f, depth, 2.6, 2.6);
            double last = 0;
            for (double t : held.at)
                if (t < 1.6)
                    last = t;
            const Played free = play(72.0f, 0.7f, depth, last + 0.01, 2.6);
            const double down = 20 * std::log10(rmsOf(held.m, last + 0.5, last + 0.7) / rmsOf(free.m, last + 0.5, last + 0.7));
            qInfo("marx depth %.2f: held %+.1f dB against let go, 0.5 s after the last bounce", double(depth), down);
            QVERIFY2(down > -12.0, qPrintable(QString::number(down)));
        }
    }

    void aTapIsAStrokeOrTwo() {
        QCOMPARE(int(play(74.0f, 0.6f, 0.5f, 0.05, 1.0).at.size()), 1);
        const int longer = int(play(74.0f, 0.6f, 0.5f, 0.13, 1.0).at.size());
        QVERIFY2(longer == 2, qPrintable(QString::number(longer)));
    }

    void inTune() {
        for (float midi : {57.0f, 64.0f, 72.0f, 79.0f, 84.0f}) {
            const Played p = play(midi, 0.6f, 0.5f, 0.05, 1.2);
            // Stiff wire, tuned by ear: its strong third partial on its
            // place, the fundamental a couple of cents under.
            const double hz = midiToHz(midi);
            const double low = 1200 * std::log2(peakHz(p.m, 0.1, 1.0, hz) / hz);
            const double third = 1200 * std::log2(peakHz(p.m, 0.1, 1.0, 3 * hz) / (3 * hz));
            qInfo("marx midi %.0f: fundamental %+.1f cents, third partial %+.1f", double(midi), low, third);
            QVERIFY2(std::fabs(low) < 6.0, qPrintable(QString::number(low)));
            QVERIFY2(std::fabs(third) < 4.0, qPrintable(QString::number(third)));
        }
    }

    void finiteAtTheExtremes() {
        for (float midi : {36.0f, 60.0f, 103.0f})
            for (float depth : {0.0f, 1.0f})
                for (float where : {0.0f, 1.0f}) {
                    const Played p = play(midi, 1.0f, depth, 2.0, 2.5, 9, where);
                    QVERIFY(allNormal(p.m));
                    double pk = 0;
                    for (float v : p.m)
                        pk = std::max(pk, double(std::fabs(v)));
                    QVERIFY2(pk > 0.01 && pk < 6.0, qPrintable(QStringLiteral("%1: peak %2").arg(midi).arg(pk)));
                }
        const float nan = std::numeric_limits<float>::quiet_NaN();
        QVERIFY(allNormal(play(nan, nan, nan, 0.2, 0.4).m));
        // Struck over and over while it rings, the course doesn't run away.
        marx::Key k;
        k.init(kRate, 3);
        std::vector<float> l(4800), r(4800);
        double loud = 0;
        for (int i = 0; i < 60; ++i) {
            k.press(74.0f, 1.0f, 0.5f, 0.5f);
            std::fill(l.begin(), l.end(), 0.0f);
            k.render(l.data(), r.data(), 4800, 1.0f, 0.0f);
            for (float v : l)
                loud = std::max(loud, double(std::fabs(v)));
        }
        QVERIFY2(loud < 6.0, qPrintable(QString::number(loud)));
    }

    void undampedButItSleeps() {
        // The key up, the strings ring on for seconds; then it costs nothing.
        const Played p = play(72.0f, 0.6f, 0.5f, 0.1, 14.0);
        QVERIFY2(rmsOf(p.m, 1.0, 1.2) > 0.02 * rmsOf(p.m, 0.0, 0.1), "the strings must ring on");
        QVERIFY2(p.asleep, "the key must sleep once silent");
    }

    void slidingPlaysTheKeys() {
        // Held, against slid across six keys: each crossed is struck, so the
        // run is louder than the note dying.
        const auto held = testkit::play(onMarx(fmt("down 0.4 1 %.4f 0.5 p=0.55\nup 1.8 1\nend 2.0\n", cellX(4))));
        const auto slid = testkit::play(
            onMarx(fmt("down 0.4 1 %.4f 0.5 p=0.55\nglide 0.8 1.6 1 %.4f 0.5 p=0.55\nup 1.8 1\nend 2.0\n", cellX(4), cellX(10))));
        QVERIFY(held.error.empty() && slid.error.empty() && held.finite() && slid.finite());
        qInfo("marx held %.4f, slid %.4f", held.rms(1.4, 1.7), slid.rms(1.4, 1.7));
        QVERIFY(held.rms(0.4, 0.7) > 0.02);
        QVERIFY(slid.rms(1.4, 1.7) > 1.3 * held.rms(1.4, 1.7));
        QVERIFY(slid.peak() < 1.0);
    }

    void realtimeCpuBudget() {
        TENFOLD_TIMED();
        constexpr int kKeys = 8;
        static marx::Key k[kKeys];
        static marx::OpenStrings open;
        open.init(kRate);
        float midi[31];
        for (int i = 0; i < 31; ++i)
            midi[i] = 45.0f + float(i);
        open.tune(midi, 31);
        for (int i = 0; i < kKeys; ++i) {
            k[i].init(kRate, uint32_t(i + 1));
            k[i].press(57.0f + 3.0f * float(i), 0.9f, 0.5f, 0.5f);
        }
        std::vector<float> l(64), r(64);
        const auto t0 = std::chrono::steady_clock::now();
        for (int f = 0; f < int(kRate); f += 64) {
            for (auto &x : k)
                x.render(l.data(), r.data(), 64, 1.0f, 0.0f);
            open.render(l.data(), l.data(), r.data(), 64, 0.0f);
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        qInfo("marx: %.2f%% of real time, eight keys bouncing and the open strings", ms / 10.0);
        QVERIFY2(ms / 10.0 < 8.0, qPrintable(QString::number(ms)));
    }
};

TESTKIT_REGISTER(MarxophoneTests)

#include "marxophone_tests.moc"
