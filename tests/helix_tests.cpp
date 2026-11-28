// Helix (src/helix.h, Lead "Helix"): a note whose overtones are lit by a
// spiral of resonances that climbs forever while the note stays put. That
// it stays in tune as it climbs, that the climb really goes the way the
// finger says and holds still in the middle, that it never runs out, and
// its hygiene and cost.

#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

#include "helix.h"
#include "lead.h"
#include "offline.h"
#include "parts.h"
#include "testkit.h"

using namespace tf;

namespace {

constexpr float kRate = 48000.0f;
constexpr int kLeadHelix = 26;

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

// One frequency's amplitude over [from, from+len), Hann windowed.
double ampAt(const std::vector<float> &x, double from, double len, double hz) {
    const size_t a = size_t(from * kRate), n = size_t(len * kRate);
    double re = 0.0, im = 0.0;
    const double step = 2.0 * M_PI * hz / kRate;
    for (size_t i = 0; i < n && a + i < x.size(); ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(std::max<size_t>(n - 1, 1)));
        re += w * x[a + i] * std::cos(step * double(i));
        im -= w * x[a + i] * std::sin(step * double(i));
    }
    return std::sqrt(re * re + im * im) / (0.25 * double(std::max<size_t>(n, 1)));
}

double peakHz(const std::vector<float> &x, double from, double len, double hz, double cents = 60.0) {
    double best = hz, top = -1.0;
    const double lo = hz * std::exp2(-cents / 1200.0), hi = hz * std::exp2(cents / 1200.0);
    const double step = std::max(0.05, 0.25 / len);
    for (double f = lo; f <= hi; f += step) {
        const double l = ampAt(x, from, len, f);
        if (l > top)
            top = l, best = f;
    }
    const double c = best;
    for (double f = c - step; f <= c + step; f += step / 16.0) {
        const double l = ampAt(x, from, len, f);
        if (l > top)
            top = l, best = f;
    }
    return best;
}

double cents(double a, double b) { return 1200.0 * std::log2(std::max(a, 1e-6) / std::max(b, 1e-6)); }

// A held note straight from the voice, in mono, and how fast its spiral
// ended up turning.
struct Held {
    std::vector<float> mono;
    float speed = 0;
};

Held hold(float hz, float press, float height, float fat, double seconds) {
    helix::HelixVoice v;
    v.init(kRate, 0x51DEu);
    helix::HelixVoice::Control c;
    c.hz = hz;
    c.press = press;
    c.height = height;
    c.fat = fat;
    c.gate = true;
    Held h;
    float l[256], r[256];
    for (int done = 0, total = int(seconds * kRate); done < total; done += 256) {
        v.render(l, r, 256, c, 1.0f);
        for (int i = 0; i < 256; ++i)
            h.mono.push_back(0.5f * (l[i] + r[i]));
    }
    h.speed = v.speed();
    return h;
}

// A harmonic's level every 25 ms.
std::vector<double> envelope(const std::vector<float> &x, double hz, double from, double to) {
    std::vector<double> e;
    for (double t = from; t + 0.05 <= to; t += 0.025)
        e.push_back(ampAt(x, t, 0.05, hz));
    return e;
}

// How alike two envelopes are with the second read `lag` seconds later.
double lagged(const std::vector<double> &a, const std::vector<double> &b, double lag) {
    const int d = int(std::lround(lag / 0.025));
    double ma = 0, mb = 0;
    int n = 0;
    for (int i = 0; i < int(a.size()); ++i)
        if (i + d >= 0 && i + d < int(b.size()))
            ma += a[size_t(i)], mb += b[size_t(i + d)], ++n;
    if (n < 8)
        return 0.0;
    ma /= n, mb /= n;
    double sab = 0, saa = 0, sbb = 0;
    for (int i = 0; i < int(a.size()); ++i)
        if (i + d >= 0 && i + d < int(b.size())) {
            const double x = a[size_t(i)] - ma, y = b[size_t(i + d)] - mb;
            sab += x * y, saa += x * x, sbb += y * y;
        }
    return sab / std::sqrt(saa * sbb + 1e-30);
}

} // namespace

class HelixTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("dev", "theNoteStaysPutWhileItClimbs theSpiralGoesTheWayTheFingerSays")
    Q_CLASSINFO("alone", "realtimeCpuBudget")

private slots:
    void theNoteStaysPutWhileItClimbs() {
        QCOMPARE(QString::fromUtf8(lead::sound(kLeadHelix).name), QStringLiteral("Helix"));
        const struct {
            int cell;
            double hz;
        } cases[] = {{0, 220.0}, {7, 440.0}, {11, 659.255}};
        for (const auto &c : cases) {
            const auto take = testkit::play(
                onLeadSound(kLeadHelix, fmt("down 0.30 1 %.4f 0.92 p=0.75\nup 4.30 1\nend 5.00\n", cellX(c.cell))));
            QVERIFY2(take.finite(), "non-finite sample");
            const auto m = monoOf(take);
            // Before the vibrato comes in, and again seconds into the climb.
            const double early = peakHz(m, 0.45, 0.35, c.hz), late = peakHz(m, 3.2, 1.0, c.hz);
            const double first10 = take.rms(0.30, 0.31), steady = take.rms(1.0, 4.0);
            qInfo("Helix %.1f Hz: early %.2f Hz (%.2f c), late %.2f Hz (%.2f c), steady rms %.4f, first 10 ms %.5f", c.hz,
                  early, cents(early, c.hz), late, cents(late, c.hz), steady, first10);
            QVERIFY2(std::fabs(cents(early, c.hz)) < 6.0, "out of tune at the start");
            QVERIFY2(std::fabs(cents(late, c.hz)) < 6.0, "the note itself must not climb");
            QVERIFY2(steady > 0.03, "too quiet");
            QVERIFY2(first10 < steady * 0.45, "the onset should bloom, not click");
        }
    }

    void theSpiralGoesTheWayTheFingerSays() {
        // The 8th and 16th harmonics stand an octave apart: rising, whatever
        // lights the 8th lights the 16th an octave's travel later; sinking,
        // the other way round.
        const float hz = 110.0f;
        const Held up = hold(hz, 0.7f, 0.95f, 0.1f, 16.0);
        const Held down = hold(hz, 0.7f, 0.05f, 0.1f, 16.0);
        QVERIFY2(up.speed > 0.25f && down.speed < -0.25f, qPrintable(QStringLiteral("%1 %2").arg(up.speed).arg(down.speed)));
        const double travel = 1.0 / double(up.speed);
        const auto u8 = envelope(up.mono, 8.0 * hz, 1.0, 16.0), u16 = envelope(up.mono, 16.0 * hz, 1.0, 16.0);
        const auto d8 = envelope(down.mono, 8.0 * hz, 1.0, 16.0), d16 = envelope(down.mono, 16.0 * hz, 1.0, 16.0);
        const double upRight = lagged(u8, u16, travel), upWrong = lagged(u8, u16, -travel);
        const double downRight = lagged(d8, d16, -travel), downWrong = lagged(d8, d16, travel);
        qInfo("Helix spiral at %.2f oct/s: rising %.2f (against %.2f), sinking %.2f (against %.2f)", double(up.speed),
              upRight, upWrong, downRight, downWrong);
        QVERIFY2(upRight > 0.6 && upRight > upWrong + 0.4, "the top of the pad must send the light up the overtones");
        QVERIFY2(downRight > 0.6 && downRight > downWrong + 0.4, "the bottom of the pad must send it down");

        // And the overtones really are lit one at a time: each comes and goes.
        double lo = 1e9, hi = 0;
        for (double e : u8)
            lo = std::min(lo, e), hi = std::max(hi, e);
        qInfo("Helix 8th harmonic swings %.1f dB", 20.0 * std::log10(hi / std::max(lo, 1e-9)));
        QVERIFY2(hi > lo * 4.0, "a fingertip should pick single overtones out");
    }

    void theMiddleHoldsStillAndPressureTurnsItFaster() {
        const Held still = hold(220.0f, 0.7f, 0.5f, 0.3f, 3.0);
        const Held soft = hold(220.0f, 0.15f, 0.95f, 0.3f, 3.0);
        const Held hard = hold(220.0f, 0.95f, 0.95f, 0.3f, 3.0);
        qInfo("Helix speeds: middle %.3f, soft %.3f, hard %.3f oct/s", double(still.speed), double(soft.speed),
              double(hard.speed));
        QVERIFY(std::fabs(still.speed) < 0.005f);
        QVERIFY(soft.speed > 0.03f && soft.speed < 0.15f);
        QVERIFY(hard.speed > soft.speed * 4.0f && hard.speed < 1.0f);
    }

    void theClimbNeverRunsOut() {
        // Half a minute of climbing: the fundamental holds, there is always
        // light on the overtones, and the tone ends no brighter than it began.
        const float hz = 220.0f;
        const Held h = hold(hz, 0.8f, 0.95f, 0.3f, 32.0);
        static constexpr int kLit[] = {2, 3, 4, 6, 8, 9, 12, 16, 18, 24, 32};
        double f0Lo = 1e9, f0Hi = 0, litLo = 1e9, litHi = 0, brightLo = 1e9, brightHi = 0;
        for (double t = 1.0; t < 31.5; t += 0.25) {
            const double f0 = ampAt(h.mono, t, 0.25, hz);
            double lit = 0, weighted = 0;
            for (int k : kLit) {
                const double a = ampAt(h.mono, t, 0.25, hz * k);
                lit += a * a;
                weighted += a * a * std::log2(double(k));
            }
            f0Lo = std::min(f0Lo, f0), f0Hi = std::max(f0Hi, f0);
            litLo = std::min(litLo, lit), litHi = std::max(litHi, lit);
            const double bright = weighted / std::max(lit, 1e-18);
            brightLo = std::min(brightLo, bright), brightHi = std::max(brightHi, bright);
        }
        qInfo("Helix over 30 s: f0 within %.1f dB, overtone light within %.1f dB, brightness %.2f..%.2f octaves",
              20.0 * std::log10(f0Hi / f0Lo), 10.0 * std::log10(litHi / litLo), brightLo, brightHi);
        QVERIFY2(f0Hi < f0Lo * 1.5, "the fundamental must hold while the spiral turns");
        QVERIFY2(litHi < litLo * 16.0, "there must always be light on the overtones");
        QVERIFY2(brightHi < 4.2 && brightLo > 0.8, "the brightness must cycle, not run away");
    }

    void hygieneHeadroomAndNanSafety() {
        helix::HelixVoice voice;
        voice.init(kRate, 0x12345u);
        float l[128], r[128];
        helix::HelixVoice::Control bad;
        bad.hz = std::numeric_limits<float>::quiet_NaN();
        bad.press = std::numeric_limits<float>::infinity();
        bad.height = -std::numeric_limits<float>::infinity();
        bad.fat = std::numeric_limits<float>::quiet_NaN();
        bad.vel = std::numeric_limits<float>::quiet_NaN();
        bad.gate = true;
        voice.render(l, r, 128, bad, 1.0f);
        for (int i = 0; i < 128; ++i)
            QVERIFY(std::isfinite(l[i]) && std::isfinite(r[i]));

        // Let go, and it falls asleep.
        helix::HelixVoice::Control off;
        for (int blk = 0; blk < 1500 && voice.active(); ++blk)
            voice.render(l, r, 128, off, 1.0f);
        QVERIFY2(!voice.active(), "a released voice must fall silent and sleep");

        const auto mf = testkit::play(
            onLeadSound(kLeadHelix, fmt("down 0.30 1 %.4f 0.80 p=0.58\nup 2.40 1\nend 3.20\n", cellX(7))));
        const auto ff = testkit::play(
            onLeadSound(kLeadHelix, fmt("down 0.30 1 %.4f 0.95 p=0.98 size=2.2\nup 2.40 1\nend 3.20\n", cellX(11))));
        QVERIFY(mf.finite() && ff.finite());
        const double mfDbfs = 20.0 * std::log10(mf.rms(0.6, 2.3) + 1e-12);
        double dc = 0;
        const auto m = monoOf(ff);
        for (size_t i = size_t(0.6 * kRate); i < size_t(2.3 * kRate); ++i)
            dc += m[i];
        dc = std::fabs(dc / (1.7 * kRate));
        qInfo("Helix headroom: mf %.2f dBFS (peak %.3f), ff peak %.3f, dc %.6f", mfDbfs, mf.peak(), ff.peak(), dc);
        QVERIFY2(mfDbfs > -20.0 && mfDbfs < -11.0, qPrintable(QStringLiteral("mf=%1 dBFS").arg(mfDbfs)));
        QVERIFY2(ff.peak() < 0.85, qPrintable(QStringLiteral("ff peak=%1").arg(ff.peak())));
        QVERIFY2(dc < 0.005, qPrintable(QStringLiteral("DC offset=%1").arg(dc)));
    }

    void realtimeCpuBudget() {
        TENFOLD_TIMED();
        helix::HelixVoice voices[4];
        for (int i = 0; i < 4; ++i)
            voices[i].init(kRate, 0x4E1u + uint32_t(i) * 997u);
        constexpr int kBlock = 384;
        constexpr int kBlocks = 400;
        float l[kBlock], r[kBlock];
        const float pitches[4] = {110.0f, 164.81f, 220.0f, 261.63f};
        helix::HelixVoice::Control c;
        c.press = 0.8f;
        c.height = 0.9f;
        c.gate = true;
        for (int i = 0; i < 4; ++i) {
            c.hz = pitches[i];
            voices[i].render(l, r, kBlock, c, 1.5f);
        }
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < kBlocks; ++b)
            for (int i = 0; i < 4; ++i) {
                c.hz = pitches[i];
                voices[i].render(l, r, kBlock, c, 1.5f);
            }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const double pct = 100.0 * ms / (double(kBlocks * kBlock) / double(kRate) * 1000.0);
        qInfo("Helix 4-voice CPU load: %.2f%% of realtime", pct);
        QVERIFY2(pct < 20.0, qPrintable(QStringLiteral("CPU load %1%").arg(pct)));
    }
};

TESTKIT_REGISTER(HelixTests)

#include "helix_tests.moc"
