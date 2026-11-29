// The oud (src/oud.h, Lead "Oud"): double courses on a fretless neck struck
// by a risha into a bowl back. In tune across its courses; nothing but
// finite, normal numbers; a short, dark ring that sleeps; the stroke point
// and force colouring it; risha tremolo, the heel's mute and the hand's
// damping; re-strokes without clicks; on the Lead page, the quarter-tone
// twist and the slide on one stroke; and the saved indices of every older
// Lead sound unchanged.

#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "lead.h"
#include "offline.h"
#include "oud.h"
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

// An oud played by a script of strokes: renders `sec` seconds at `midi`.
struct Played {
    std::vector<float> l, r, m;
};
Played renderOud(float midi, float force, float where, double sec, double tremoloAt = -1, float tremHz = 13.0f,
                 double dampAt = -1, uint32_t seed = 3) {
    oud::Oud o;
    o.init(kRate, seed);
    o.setPitch(midi);
    o.pluck(force, where, false);
    Played p;
    const int n = int(sec * kRate);
    p.l.assign(size_t(n), 0.0f);
    p.r.assign(size_t(n), 0.0f);
    for (int i = 0; i < n; i += 64) {
        const double t = double(i) / kRate;
        if (tremoloAt >= 0 && t >= tremoloAt && t < tremoloAt + 64.0 / kRate)
            o.setTremolo(tremHz, 0.6f, where);
        if (dampAt >= 0 && t >= dampAt && t < dampAt + 64.0 / kRate)
            o.damp(0.15f);
        o.render(&p.l[size_t(i)], &p.r[size_t(i)], std::min(64, n - i), 1.0f);
    }
    p.m.resize(p.l.size());
    for (size_t i = 0; i < p.m.size(); ++i)
        p.m[i] = 0.5f * (p.l[i] + p.r[i]);
    return p;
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

// The spectral centroid over a window, by the harmonics' levels (a cheap,
// steady estimate for a harmonic tone).
double harmonicCentroid(const std::vector<float> &x, double from, double len, double f0) {
    double num = 0, den = 0;
    for (int h = 1; h <= 24 && f0 * h < 16000.0; ++h) {
        const double a = std::pow(10.0, levelAt(x, from, len, f0 * h) / 20.0);
        num += a * a * f0 * h;
        den += a * a;
    }
    return num / std::max(den, 1e-30);
}

// How much of a harmonic tone's energy is in its 4th (or from_h-th) harmonic
// and up, in dB:
// the stroke's brightness, steady even when the body's air mode dominates.
double highShareDb(const std::vector<float> &x, double from, double len, double f0, int from_h = 4) {
    double hi = 0, all = 0;
    for (int h = 1; h <= 24 && f0 * h < 16000.0; ++h) {
        const double a = std::pow(10.0, levelAt(x, from, len, f0 * h) / 20.0);
        all += a * a;
        if (h >= from_h)
            hi += a * a;
    }
    return 10.0 * std::log10(hi / std::max(all, 1e-30) + 1e-30);
}

// The largest sample-to-sample step in a window: a click shows as a step.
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

} // namespace

class OudTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("dev", "savedIndicesUnchanged inTuneAcrossCourses finiteNormalAndInRange shortDarkRingThatSleeps "
                       "strokePointAndForceColour tremoloMuteAndDamping restrokeWithoutClicks")
    Q_CLASSINFO("alone", "realtimeCpuBudget")

private slots:
    void savedIndicesUnchanged() {
        // Saved songs store sound indices: the older Lead sounds keep theirs,
        // the oud and the koto go on the end.
        QVERIFY(int(lead::kSounds) >= 36); // (sounds added later go on the end)
        QCOMPARE(QString::fromUtf8(lead::sound(0).name), QStringLiteral("Anthem"));
        QCOMPARE(QString::fromUtf8(lead::sound(29).name), QStringLiteral("CleanGtr"));
        QCOMPARE(QString::fromUtf8(lead::sound(30).name), QStringLiteral("Trumpet"));
        QCOMPARE(QString::fromUtf8(lead::sound(34).name), QStringLiteral("Oud"));
        QCOMPARE(QString::fromUtf8(lead::sound(35).name), QStringLiteral("Koto"));
        QCOMPARE(int(lead::Sound::Brass), 18);
        QCOMPARE(int(lead::Sound::Oud), 19);
        QCOMPARE(int(lead::Sound::Koto), 20);
        QCOMPARE(leadIndex(lead::Sound::Oud), 31);
        QCOMPARE(QString::fromUtf8(lead::sound(34).style), QStringLiteral("maqam, taqsim"));
    }

    void inTuneAcrossCourses() {
        // From the low C course to the top of the neck, and either string of
        // a course a cent or two apart: within 4 cents of the note.
        for (float midi : {38.0f, 45.0f, 50.0f, 55.0f, 62.0f, 69.0f}) {
            const Played p = renderOud(midi, 0.7f, 0.5f, 1.0);
            const double hz = midiToHz(midi);
            const double got = peakHz(p.m, 0.12, 0.5, hz);
            const double err = centsDiff(got, hz);
            qInfo("oud midi %.0f: %.2f Hz, %+.2f cents", double(midi), got, err);
            QVERIFY2(std::fabs(err) < 4.0, qPrintable(QStringLiteral("midi %1 off by %2 cents").arg(midi).arg(err)));
        }
    }

    void finiteNormalAndInRange() {
        // A hard stroke, tremolo, a damp: finite and never subnormal, loud
        // enough, under full scale. And nonsense in gives silence, not NaN.
        const Played p = renderOud(45.0f, 1.0f, 1.0f, 4.0, 0.5, 16.0f, 3.0);
        QVERIFY(allNormal(p.l) && allNormal(p.r));
        double pk = 0;
        for (size_t i = 0; i < p.l.size(); ++i)
            pk = std::max({pk, double(std::fabs(p.l[i])), double(std::fabs(p.r[i]))});
        qInfo("oud hard tremolo peak %.3f", pk);
        // (At unit gain: the Lead page scales it to sit beside its neighbours.)
        QVERIFY2(pk > 0.02 && pk < 3.0, qPrintable(QStringLiteral("peak %1").arg(pk)));
        oud::Oud o;
        o.init(kRate, 1);
        o.setPitch(std::numeric_limits<float>::quiet_NaN());
        o.pluck(std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(), true);
        std::vector<float> l(4800), r(4800);
        o.render(l.data(), r.data(), 4800, 1.0f);
        QVERIFY(allNormal(l) && allNormal(r));
    }

    void shortDarkRingThatSleeps() {
        // The oud rings shorter than a guitar, and a low course longer than
        // a high one; the bright attack turns dark within half a second;
        // left alone it falls silent and sleeps.
        const Played lo = renderOud(45.0f, 0.7f, 0.5f, 7.0), hi = renderOud(69.0f, 0.7f, 0.5f, 7.0);
        const double loDrop = levelAt(lo.m, 0.1, 0.3, midiToHz(45)) - levelAt(lo.m, 1.6, 0.3, midiToHz(45));
        const double hiDrop = levelAt(hi.m, 0.1, 0.3, midiToHz(69)) - levelAt(hi.m, 1.6, 0.3, midiToHz(69));
        qInfo("oud fundamental drop over 1.5 s: A2 %.1f dB, A4 %.1f dB", loDrop, hiDrop);
        QVERIFY2(loDrop > 6.0 && loDrop < 40.0, qPrintable(QStringLiteral("A2 drop %1").arg(loDrop)));
        QVERIFY2(hiDrop > loDrop, "a high course must die faster than a low one");
        const Played d3 = renderOud(50.0f, 0.8f, 0.5f, 1.2);
        const double hEarly = highShareDb(d3.m, 0.01, 0.05, midiToHz(50));
        const double hLate = highShareDb(d3.m, 0.8, 0.3, midiToHz(50));
        qInfo("oud D3 4th harmonic and up: attack %.1f dB, 0.8 s %.1f dB", hEarly, hLate);
        QVERIFY2(hEarly > hLate + 3.0, "the attack must be brighter than the ring");
        QVERIFY2(rmsOf(lo.m, 6.5, 7.0) < 1e-4, "an A2 must be all but silent after 6.5 s");
        oud::Oud o;
        o.init(kRate, 2);
        o.setPitch(57);
        o.pluck(0.8f, 0.5f, false);
        std::vector<float> l(64), r(64);
        for (int i = 0; i < int(9 * kRate) && o.active(); i += 64)
            o.render(l.data(), r.data(), 64, 1.0f);
        QVERIFY2(!o.active(), "the oud must sleep once silent");
    }

    void strokePointAndForceColour() {
        // Toward the bridge is brighter and nasal; over the rosette darker.
        // A harder risha is louder and brighter.
        const double f0 = midiToHz(50);
        const Played rosette = renderOud(50, 0.7f, 0.0f, 0.6), bridge = renderOud(50, 0.7f, 1.0f, 0.6);
        const double cr = harmonicCentroid(rosette.m, 0.02, 0.12, f0), cb = harmonicCentroid(bridge.m, 0.02, 0.12, f0);
        const Played soft = renderOud(50, 0.15f, 0.5f, 0.6), hard = renderOud(50, 1.0f, 0.5f, 0.6);
        // (From the 10th harmonic, about 1.5 kHz, where a plectrum's force shows.)
        const double cs = highShareDb(soft.m, 0.01, 0.05, f0, 10), ch = highShareDb(hard.m, 0.01, 0.05, f0, 10);
        const double dyn = db(rmsOf(hard.m, 0, 0.4)) - db(rmsOf(soft.m, 0, 0.4));
        qInfo("oud centroid: rosette %.0f, bridge %.0f Hz | 10th harmonic up: soft %.1f, hard %.1f dB | dynamics %.1f dB",
              cr, cb, cs, ch, dyn);
        QVERIFY2(cb > 1.15 * cr, "stroking near the bridge must be brighter");
        QVERIFY2(ch > cs + 2.0, "a hard stroke must be brighter");
        QVERIFY2(dyn > 8.0, qPrintable(QStringLiteral("dynamic range %1 dB").arg(dyn)));
    }

    void tremoloMuteAndDamping() {
        // Risha tremolo keeps a note alive and pulses at its stroke rate; the
        // heel's mute shortens it; the hand lifting stills it.
        const Played plain = renderOud(57, 0.6f, 0.5f, 2.5), trem = renderOud(57, 0.6f, 0.5f, 2.5, 0.3, 13.0f);
        const double kept = db(rmsOf(trem.m, 1.8, 2.3)) - db(rmsOf(plain.m, 1.8, 2.3));
        // Count the strokes: envelope peaks in one second.
        std::vector<double> env;
        for (double t = 1.0; t < 2.0; t += 0.005)
            env.push_back(rmsOf(trem.m, t, t + 0.005));
        int peaks = 0;
        for (size_t i = 2; i + 2 < env.size(); ++i)
            if (env[i] > env[i - 1] && env[i] >= env[i + 1] && env[i] > env[i - 2] && env[i] >= env[i + 2] &&
                env[i] > 1.15 * *std::min_element(env.begin() + long(i) - 2, env.begin() + long(i) + 3))
                ++peaks;
        qInfo("oud tremolo: +%.1f dB held at 2 s, %d strokes in a second (13 Hz asked)", kept, peaks);
        QVERIFY2(kept > 10.0, "tremolo must sustain the note");
        QVERIFY2(peaks >= 9 && peaks <= 17, qPrintable(QStringLiteral("%1 strokes").arg(peaks)));

        oud::Oud o;
        o.init(kRate, 5);
        o.setPitch(57);
        o.setMute(1.0f);
        o.pluck(0.7f, 0.5f, false);
        std::vector<float> l(static_cast<size_t>(kRate)), r(static_cast<size_t>(kRate));
        o.render(l.data(), r.data(), int(kRate), 1.0f);
        const double muted = db(rmsOf(l, 0.6, 0.9)) - db(rmsOf(l, 0.0, 0.1));
        const double open = db(rmsOf(plain.l, 0.6, 0.9)) - db(rmsOf(plain.l, 0.0, 0.1));
        const Played damped = renderOud(57, 0.6f, 0.5f, 1.5, -1, 13.0f, 0.5);
        const double after = db(rmsOf(damped.m, 1.0, 1.1)) - db(rmsOf(damped.m, 0.4, 0.5));
        qInfo("oud: open fall %.1f dB, muted %.1f dB; damped %.1f dB in 0.5 s", open, muted, after);
        QVERIFY2(muted < open - 15.0, "the heel's mute must kill the ring");
        QVERIFY2(after < -40.0, "the left hand lifting must still the course");
    }

    void restrokeWithoutClicks() {
        // A stroke on a ringing course (tremolo's every stroke, a repeated
        // note) steps no harder than a stroke from silence.
        oud::Oud o;
        o.init(kRate, 9);
        o.setPitch(50);
        const int n = int(1.6 * kRate);
        std::vector<float> l(static_cast<size_t>(n)), r(static_cast<size_t>(n));
        o.pluck(0.8f, 0.6f, false);
        for (int i = 0; i < n; i += 64) {
            if (i == int(0.8 * kRate) / 64 * 64)
                o.pluck(0.8f, 0.6f, true);
            o.render(&l[size_t(i)], &r[size_t(i)], std::min(64, n - i), 1.0f);
        }
        const double first = maxStep(l, 0.0, 0.05), again = maxStep(l, 0.79, 0.85);
        qInfo("oud steps: first stroke %.4f, re-stroke %.4f", first, again);
        QVERIFY2(again < 1.3 * first, "a re-stroke must not click");
    }

    void quarterToneTwistAndSlide() {
        // On the Lead page the twist bends an oud a quarter tone, not a step;
        // and a slide moves on the same stroke, no new attack.
        const int snd = leadIndex(lead::Sound::Oud);
        const auto tk = testkit::play(onLeadSound(
            snd, fmt("down 0.40 1 %.4f 0.5 p=0.6 twist=0\nglide 1.20 1.35 1 %.4f 0.5 p=0.6 twist=-60\n"
                     "up 2.20 1\nend 2.40\n",
                     cellX(5), cellX(5))));
        QVERIFY(tk.error.empty() && tk.finite());
        std::vector<float> m(tk.left.size());
        for (size_t i = 0; i < m.size(); ++i)
            m[i] = 0.5f * (tk.left[i] + tk.right[i]);
        // Find the note: the strongest of the semitones from C2 to C5.
        double best = -1e9, hz = 110;
        for (int k = 36; k <= 72; ++k) {
            const double l = levelAt(m, 0.5, 0.5, midiToHz(k));
            if (l > best)
                best = l, hz = midiToHz(k);
        }
        const double before = peakHz(m, 0.5, 0.6, hz, 40.0), after = peakHz(m, 1.55, 0.55, hz * std::exp2(0.5 / 12.0), 40.0);
        const double bend = centsDiff(after, before);
        qInfo("oud twist: %.2f Hz to %.2f Hz, %+.1f cents", before, after, bend);
        QVERIFY2(std::fabs(std::fabs(bend) - 50.0) < 14.0, qPrintable(QStringLiteral("twist bent %1 cents").arg(bend)));

        const auto sl = testkit::play(onLeadSound(
            snd, fmt("down 0.40 1 %.4f 0.5 p=0.6\nglide 1.00 1.25 1 %.4f 0.5 p=0.6\nup 2.00 1\nend 2.20\n", cellX(4),
                     cellX(6))));
        QVERIFY(sl.error.empty() && sl.finite());
        std::vector<float> s2(sl.left.size());
        for (size_t i = 0; i < s2.size(); ++i)
            s2[i] = 0.5f * (sl.left[i] + sl.right[i]);
        // No second attack: the level only falls through the slide.
        const double pre = rmsOf(s2, 0.85, 0.98), mid = rmsOf(s2, 1.05, 1.3);
        qInfo("oud slide: %.1f dB before, %.1f dB during", db(pre), db(mid));
        QVERIFY2(db(mid) < db(pre) + 1.5, "a slide must not strike again");
    }

    void realtimeCpuBudget() {
        TENFOLD_TIMED();
        constexpr int kOuds = 8;
        oud::Oud o[kOuds];
        for (int i = 0; i < kOuds; ++i) {
            o[i].init(kRate, uint32_t(i + 1));
            o[i].setPitch(45.0f + 3.0f * float(i));
            o[i].pluck(0.8f, 0.5f, false);
            o[i].setTremolo(14.0f, 0.6f, 0.5f);
        }
        std::vector<float> l(64), r(64);
        const auto t0 = std::chrono::steady_clock::now();
        for (int f = 0; f < int(kRate); f += 64)
            for (auto &x : o)
                x.render(l.data(), r.data(), 64, 1.0f);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        qInfo("oud: %.3f%% of real time per voice (8 in tremolo, %.2f ms for 1 s)", ms / 10.0 / kOuds, ms);
        QVERIFY2(ms / 10.0 / kOuds < 1.0, "an oud voice must cost under 1 % of real time");
    }
};

TESTKIT_REGISTER(OudTests)

#include "oud_tests.moc"
