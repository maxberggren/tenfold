// Pulsar (src/pulsar.h, Lead "Pulsar"): a note that dissolves into rhythm.
// That it is in tune as a tone, that easing off takes the pings all the way
// down to the beat and they land on it at any tempo, that the separate hits
// walk their chord, and its level, hygiene and cost.

#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

#include "lead.h"
#include "offline.h"
#include "parts.h"
#include "pulsar.h"
#include "testkit.h"

using namespace tf;

namespace {

constexpr float kRate = 48000.0f;
constexpr int kLeadPulsar = 27;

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

struct Held {
    std::vector<float> mono;
    float hitRate = 0, dissolve = 0;
};

// A held note straight from the voice, over a running clock (or a stopped
// one: bpm as given, the beat standing still), its hits walking a minor
// chord or all on the note.
Held hold(float hz, float press, float height, double bpm, double seconds, bool running = true, float fat = 0.0f,
          bool chord = true) {
    pulsar::PulsarVoice v;
    v.init(kRate);
    pulsar::PulsarVoice::Control c;
    c.hz = hz;
    c.press = press;
    c.height = height;
    c.fat = fat;
    c.gate = true;
    c.bpm = bpm;
    c.beatsPerSample = running ? bpm / 60.0 / double(kRate) : 0.0;
    const float arp[pulsar::kArpSteps] = {0, 3, 7, 12, 7, 3, 0, -5};
    if (chord)
        std::copy(arp, arp + pulsar::kArpSteps, c.arp);
    Held h;
    float l[256], r[256];
    for (int done = 0, total = int(seconds * kRate); done < total; done += 256) {
        c.beat = double(done) * c.beatsPerSample;
        v.render(l, r, 256, c, 1.0f);
        for (int i = 0; i < 256; ++i)
            h.mono.push_back(0.5f * (l[i] + r[i]));
    }
    h.hitRate = v.hitRate();
    h.dissolve = v.dissolve();
    return h;
}

// When each hit starts, in seconds: where the level leaps (no two nearer
// than minGap).
std::vector<double> onsets(const std::vector<float> &x, double from, double minGap) {
    const int hop = int(kRate / 1000.0f);
    std::vector<float> env;
    float top = 0;
    for (size_t i = 0; i + size_t(hop) <= x.size(); i += size_t(hop)) {
        float m = 0;
        for (int k = 0; k < hop; ++k)
            m = std::max(m, std::fabs(x[i + size_t(k)]));
        env.push_back(m);
        top = std::max(top, m);
    }
    std::vector<double> at;
    int last = -1000;
    for (int i = 4; i < int(env.size()); ++i)
        if (env[size_t(i)] > 0.15f * top && env[size_t(i)] > 2.2f * env[size_t(i - 4)] && i - last > int(minGap * 1000.0)) {
            // Back to where the leap began.
            int j = i;
            while (j > i - 4 && env[size_t(j - 1)] < env[size_t(j)] * 0.7f)
                --j;
            last = i;
            if (j * 0.001 >= from)
                at.push_back(j * 0.001);
        }
    return at;
}

} // namespace

class PulsarTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("dev", "aFirmFingerIsATone theHitsLandOnTheBeat")
    Q_CLASSINFO("alone", "realtimeCpuBudget")

private slots:
    void aFirmFingerIsATone() {
        QCOMPARE(QString::fromUtf8(lead::sound(kLeadPulsar).name), QStringLiteral("Pulsar"));
        const struct {
            int cell;
            double hz;
        } cases[] = {{0, 220.0}, {7, 440.0}, {11, 659.255}};
        for (const auto &c : cases) {
            const auto take = testkit::play(
                onLeadSound(kLeadPulsar, fmt("down 0.30 1 %.4f 0.50 p=0.75\nup 1.60 1\nend 2.00\n", cellX(c.cell))));
            QVERIFY2(take.finite(), "non-finite sample");
            const auto m = monoOf(take);
            const double meas = peakHz(m, 0.6, 0.8, c.hz);
            // A tone, not hits: its level holds from one 20 ms to the next.
            double lo = 1e9, hi = 0;
            for (double t = 0.6; t < 1.4; t += 0.02) {
                const double r = take.rms(t, t + 0.02);
                lo = std::min(lo, r), hi = std::max(hi, r);
            }
            qInfo("Pulsar %.1f Hz: %.2f Hz (%.2f c), level %.4f..%.4f", c.hz, meas, cents(meas, c.hz), lo, hi);
            QVERIFY2(std::fabs(cents(meas, c.hz)) < 5.0, "out of tune");
            QVERIFY2(lo > 0.03 && hi < lo * 1.25, "a firm finger must give a steady tone");
        }
    }

    void easingOffTakesItDownToTheBeat() {
        const Held tone = hold(220.0f, 0.9f, 0.9f, 120.0, 1.5);
        const Held half = hold(220.0f, 0.5f * (pulsar::kPressTone + pulsar::kPressRhythm), 0.9f, 120.0, 1.5);
        const Held rhythm = hold(220.0f, 0.08f, 0.9f, 120.0, 1.5);
        qInfo("Pulsar hits a second: firm %.2f, between %.2f, light %.2f", double(tone.hitRate), double(half.hitRate),
              double(rhythm.hitRate));
        QVERIFY(std::fabs(tone.hitRate - 220.0f) < 0.01f);
        QVERIFY(half.hitRate > 20.0f && half.hitRate < 80.0f);
        QVERIFY(std::fabs(rhythm.hitRate - 8.0f) < 0.01f);
        // The height says what it lands on.
        QCOMPARE(pulsar::hitsPerBeat(0.1f), 1);
        QCOMPARE(pulsar::hitsPerBeat(0.4f), 2);
        QCOMPARE(pulsar::hitsPerBeat(0.6f), 3);
        QCOMPARE(pulsar::hitsPerBeat(0.9f), 4);
    }

    void theHitsLandOnTheBeat() {
        const struct {
            double bpm;
            float height;
            int per;
        } cases[] = {{120.0, 0.9f, 4}, {96.0, 0.6f, 3}, {150.0, 0.4f, 2}, {174.0, 0.9f, 4}, {84.0, 0.1f, 1}};
        for (const auto &c : cases) {
            const double seconds = 7.0, from = 1.5;
            // (All on the note, so that two hits ringing together do not beat.)
            const Held h = hold(330.0f, 0.08f, c.height, c.bpm, seconds, true, 0.0f, false);
            const double grid = 60.0 / c.bpm / double(c.per);
            const auto at = onsets(h.mono, from, 0.6 * grid);
            double worst = 0;
            for (double t : at)
                worst = std::max(worst, std::fabs(t - std::round(t / grid) * grid));
            const int expected = int((seconds - from) / grid);
            qInfo("Pulsar at %.0f BPM, %d a beat: %d hits (some %d due), the furthest from the beat %.2f ms", c.bpm, c.per,
                  int(at.size()), expected, worst * 1000.0);
            QVERIFY2(std::abs(int(at.size()) - expected) <= 1, "one hit for every place on the grid, no more");
            QVERIFY2(worst < 0.003, "every hit within 3 ms of the beat");
        }
        // A stopped clock: no beat to land on, but the rhythm still runs, at the tempo.
        const Held h = hold(330.0f, 0.08f, 0.9f, 120.0, 4.0, false, 0.0f, false);
        const auto at = onsets(h.mono, 1.0, 0.075);
        QVERIFY2(std::abs(int(at.size()) - 24) <= 1, qPrintable(QStringLiteral("%1 hits on a stopped clock").arg(at.size())));
    }

    void theSeparateHitsWalkAChord() {
        // As a tone there is only the note; as a rhythm, its third and fifth too.
        const float hz = 220.0f, ring = 880.0f; // the note, put up where a pluck speaks
        const Held tone = hold(hz, 0.9f, 0.9f, 120.0, 3.0), rhythm = hold(hz, 0.08f, 0.9f, 120.0, 3.0, true, 1.0f);
        const double third = ring * std::exp2(3.0 / 12.0), fifth = ring * std::exp2(7.0 / 12.0);
        const double toneRoot = ampAt(tone.mono, 1.0, 2.0, ring), toneThird = ampAt(tone.mono, 1.0, 2.0, third);
        const double root = ampAt(rhythm.mono, 1.0, 2.0, ring), th = ampAt(rhythm.mono, 1.0, 2.0, third),
                     fi = ampAt(rhythm.mono, 1.0, 2.0, fifth);
        qInfo("Pulsar chord: tone root %.4f third %.5f | rhythm root %.4f third %.4f fifth %.4f", toneRoot, toneThird, root,
              th, fi);
        QVERIFY2(toneThird < toneRoot * 0.02, "a tone is only its note");
        QVERIFY2(th > root * 0.15 && fi > root * 0.15, "the hits must walk the chord");
    }

    void theLevelHoldsAcrossTheDissolve() {
        double tonePeak = 0, hitPeak = 0, betweenPeak = 0;
        for (float s : hold(220.0f, 0.9f, 0.9f, 120.0, 2.0).mono)
            tonePeak = std::max(tonePeak, double(std::fabs(s)));
        for (float s : hold(220.0f, 0.3f, 0.9f, 120.0, 2.0).mono)
            betweenPeak = std::max(betweenPeak, double(std::fabs(s)));
        for (float s : hold(220.0f, 0.08f, 0.9f, 120.0, 2.0).mono)
            hitPeak = std::max(hitPeak, double(std::fabs(s)));
        qInfo("Pulsar peaks: tone %.3f, between %.3f, hits %.3f", tonePeak, betweenPeak, hitPeak);
        QVERIFY(hitPeak > tonePeak * 0.8 && hitPeak < tonePeak * 2.5);
        QVERIFY(betweenPeak > tonePeak * 0.5 && betweenPeak < tonePeak * 2.5);
    }

    void hygieneHeadroomAndNanSafety() {
        pulsar::PulsarVoice voice;
        voice.init(kRate);
        float l[128], r[128];
        pulsar::PulsarVoice::Control bad;
        bad.hz = std::numeric_limits<float>::quiet_NaN();
        bad.press = std::numeric_limits<float>::infinity();
        bad.height = -std::numeric_limits<float>::infinity();
        bad.fat = std::numeric_limits<float>::quiet_NaN();
        bad.vel = std::numeric_limits<float>::quiet_NaN();
        bad.beat = std::numeric_limits<double>::quiet_NaN();
        bad.beatsPerSample = std::numeric_limits<double>::infinity();
        bad.bpm = std::numeric_limits<double>::quiet_NaN();
        for (float &a : bad.arp)
            a = std::numeric_limits<float>::quiet_NaN();
        bad.gate = true;
        for (int blk = 0; blk < 200; ++blk) {
            voice.render(l, r, 128, bad, 1.0f);
            for (int i = 0; i < 128; ++i)
                QVERIFY(std::isfinite(l[i]) && std::isfinite(r[i]));
        }
        pulsar::PulsarVoice::Control off;
        for (int blk = 0; blk < 1500 && voice.active(); ++blk)
            voice.render(l, r, 128, off, 1.0f);
        QVERIFY2(!voice.active(), "a released voice must fall silent and sleep");

        const auto mf = testkit::play(
            onLeadSound(kLeadPulsar, fmt("down 0.30 1 %.4f 0.80 p=0.62\nup 2.40 1\nend 3.00\n", cellX(7))));
        const auto hits = testkit::play(
            onLeadSound(kLeadPulsar, fmt("down 0.30 1 %.4f 0.90 p=0.08 size=2.2\nup 2.40 1\nend 3.00\n", cellX(7))));
        const auto ff = testkit::play(
            onLeadSound(kLeadPulsar, fmt("down 0.30 1 %.4f 0.95 p=0.98 size=2.2\nup 2.40 1\nend 3.00\n", cellX(11))));
        QVERIFY(mf.finite() && hits.finite() && ff.finite());
        const double mfDbfs = 20.0 * std::log10(mf.rms(0.6, 2.3) + 1e-12);
        double dc = 0;
        const auto m = monoOf(ff);
        for (size_t i = size_t(0.6 * kRate); i < size_t(2.3 * kRate); ++i)
            dc += m[i];
        dc = std::fabs(dc / (1.7 * kRate));
        qInfo("Pulsar headroom: mf %.2f dBFS (peak %.3f), hits peak %.3f, ff peak %.3f, dc %.6f", mfDbfs, mf.peak(),
              hits.peak(), ff.peak(), dc);
        QVERIFY2(mfDbfs > -20.0 && mfDbfs < -11.0, qPrintable(QStringLiteral("mf=%1 dBFS").arg(mfDbfs)));
        QVERIFY2(ff.peak() < 0.85 && hits.peak() < 0.85, "headroom");
        QVERIFY2(hits.peak() > 0.12, "the hits must be heard");
        QVERIFY2(dc < 0.005, qPrintable(QStringLiteral("DC offset=%1").arg(dc)));
    }

    void realtimeCpuBudget() {
        TENFOLD_TIMED();
        pulsar::PulsarVoice voices[4];
        for (auto &v : voices)
            v.init(kRate);
        constexpr int kBlock = 384;
        constexpr int kBlocks = 400;
        float l[kBlock], r[kBlock];
        const float pitches[4] = {220.0f, 329.63f, 440.0f, 880.0f};
        pulsar::PulsarVoice::Control c;
        c.press = 0.8f;
        c.height = 0.9f;
        c.gate = true;
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < kBlocks; ++b)
            for (int i = 0; i < 4; ++i) {
                c.hz = pitches[i];
                voices[i].render(l, r, kBlock, c, 1.5f);
            }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const double pct = 100.0 * ms / (double(kBlocks * kBlock) / double(kRate) * 1000.0);
        qInfo("Pulsar 4-voice CPU load: %.2f%% of realtime", pct);
        QVERIFY2(pct < 20.0, qPrintable(QStringLiteral("CPU load %1%").arg(pct)));
    }
};

TESTKIT_REGISTER(PulsarTests)

#include "pulsar_tests.moc"
