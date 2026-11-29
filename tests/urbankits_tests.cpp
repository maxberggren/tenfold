// The dembow and drill kits (urbankits.h): the TR-808's circuits as
// circuits (the bass drum's ring, jump and sigh, the snare's two
// resonators, the six squares of its metal, the clap's three bursts), the
// drill 808 sliding with its tail intact, the timbales and the güira, the
// grooves the genres play, the levels, the saved kit indices, re-trigger
// hygiene, and the cost.

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <vector>

#include "drums.h"
#include "testkit.h"
#include "wav.h"

using namespace tf;

namespace {

constexpr float kRate = 48000.0f;

struct Ctx : AudioContext {
    Transport tr;
    Harmony h;
    float duckBuf[kBlock] = {};
    double time = 1.0;
    Ctx() { h.tuning.set(9, 0, 4, false); } // A minor
    const Transport &transport() const override { return tr; }
    const Harmony &harmony() const override { return h; }
    double now() const override { return time; }
    int offsetOf(double, int) const override { return 0; }
    void pump(int, float) override {}
    void setChord(int, const int *, int) override {}
    const float *duck() const override { return duckBuf; }
};

struct Stereo {
    std::vector<float> l, r;
    float peak(double from = 0.0, double to = 1e9) const {
        float p = 0.0f;
        const size_t a = size_t(from * kRate), b = std::min(l.size(), size_t(std::min(to, 1e4) * kRate));
        for (size_t i = a; i < b; ++i)
            p = std::max({p, std::fabs(l[i]), std::fabs(r[i])});
        return p;
    }
    bool finite() const {
        for (size_t i = 0; i < l.size(); ++i)
            if (!std::isfinite(l[i]) || !std::isfinite(r[i]))
                return false;
        return true;
    }
    // No sample is a denormal: either exactly zero or a normal float.
    bool normal() const {
        for (size_t i = 0; i < l.size(); ++i)
            for (float x : {l[i], r[i]})
                if (x != 0.0f && std::fabs(x) < 1.1754944e-38f)
                    return false;
        return true;
    }
    float mono(size_t i) const { return 0.5f * (l[i] + r[i]); }
};

drums::Engine &prepared(drums::Engine &e, Ctx &ctx) {
    e.init(kRate);
    (void)ctx;
    return e;
}

void hit(drums::Engine &e, Ctx &ctx, int pad, int kit, float vel, float sx = 0.5f, float sy = 0.5f, int degree = 0,
         float hold = 0.4f) {
    Command c;
    c.type = drums::Hit;
    c.i[0] = pad;
    c.i[1] = degree;
    c.i[2] = kit + 1;
    c.f[0] = vel;
    c.f[1] = sx;
    c.f[2] = sy;
    c.f[5] = hold;
    e.command(c, ctx);
}

void setKit(drums::Engine &e, Ctx &ctx, int kit) {
    Command k;
    k.type = Command::Param;
    k.i[0] = drums::ParamKit;
    k.i[1] = kit;
    e.command(k, ctx);
}

void run(drums::Engine &e, Ctx &ctx, double seconds, Stereo &out) {
    float lb[kBlock], rb[kBlock];
    const int blocks = int(seconds * kRate) / kBlock;
    for (int b = 0; b < blocks; ++b) {
        std::fill(lb, lb + kBlock, 0.0f);
        std::fill(rb, rb + kBlock, 0.0f);
        e.render(lb, rb, kBlock, ctx);
        out.l.insert(out.l.end(), lb, lb + kBlock);
        out.r.insert(out.r.end(), rb, rb + kBlock);
    }
}

Stereo strike(int pad, int kit, float vel, double seconds, float sx = 0.5f, float sy = 0.5f, int degree = 0,
              float hold = 0.4f) {
    Ctx ctx;
    drums::Engine e;
    prepared(e, ctx);
    setKit(e, ctx, kit);
    hit(e, ctx, pad, kit, vel, sx, sy, degree, hold);
    Stereo d;
    run(e, ctx, seconds, d);
    return d;
}

double rms(const Stereo &d, double from, double to) {
    const size_t a = size_t(from * kRate), b = std::min(d.l.size(), size_t(to * kRate));
    double s = 0.0;
    for (size_t i = a; i < b; ++i)
        s += double(d.mono(i)) * d.mono(i);
    return b > a ? std::sqrt(s / double(b - a)) : 0.0;
}

double db(double x) { return 20.0 * std::log10(x + 1e-12); }

// The strongest frequency between lo and hi in a Hann-windowed stretch.
double peakHz(const Stereo &d, double from, double to, double lo, double hi, double step = 0.5) {
    const size_t a = size_t(from * kRate), b = std::min(d.l.size(), size_t(to * kRate));
    const size_t n = b > a ? b - a : 0;
    double best = lo, bestMag = -1.0;
    for (double f = lo; f <= hi; f += step) {
        const double w = 2.0 * M_PI * f / kRate;
        double re = 0.0, im = 0.0;
        for (size_t i = 0; i < n; ++i) {
            const double x = d.mono(a + i) * (0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(n - 1)));
            re += x * std::cos(w * double(i));
            im += x * std::sin(w * double(i));
        }
        if (re * re + im * im > bestMag) {
            bestMag = re * re + im * im;
            best = f;
        }
    }
    return best;
}

// The level of one frequency in a stretch (a single Hann-windowed DFT bin).
double binDb(const Stereo &d, double from, double to, double hz) {
    const size_t a = size_t(from * kRate), b = std::min(d.l.size(), size_t(to * kRate));
    const size_t n = b > a ? b - a : 0;
    const double w = 2.0 * M_PI * hz / kRate;
    double re = 0.0, im = 0.0;
    for (size_t i = 0; i < n; ++i) {
        const double x = d.mono(a + i) * (0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(n - 1)));
        re += x * std::cos(w * double(i));
        im += x * std::sin(w * double(i));
    }
    return 10.0 * std::log10((re * re + im * im) / double(std::max<size_t>(1, n * n)) + 1e-30);
}

// The energy (dB) in a band, by two band-limiting biquads each side.
double bandDb(const Stereo &d, float lo, float hi, double from = 0.0, double to = 1e9) {
    Svf h1, h2, l1, l2;
    h1.set(lo, 0.7f, kRate);
    h2.set(lo, 0.7f, kRate);
    l1.set(hi, 0.7f, kRate);
    l2.set(hi, 0.7f, kRate);
    const size_t a = size_t(from * kRate), b = std::min(d.l.size(), size_t(std::min(to, 1e4) * kRate));
    double e = 0.0;
    for (size_t i = 0; i < b; ++i) {
        float x = d.mono(i);
        x = h2.step(h1.step(x).high).high;
        if (hi < kRate * 0.45f)
            x = l2.step(l1.step(x).low).low;
        if (i >= a)
            e += double(x) * x;
    }
    return 10.0 * std::log10(e + 1e-20);
}

// Pitch by zero crossings (upward), over a stretch: for the 808's sine.
double crossingHz(const Stereo &d, double from, double to) {
    const size_t a = size_t(from * kRate) + 1, b = std::min(d.l.size(), size_t(to * kRate));
    double first = -1, last = -1;
    int count = 0;
    for (size_t i = a; i < b; ++i) {
        const float p = d.mono(i - 1), c = d.mono(i);
        if (p < 0.0f && c >= 0.0f) {
            const double t = double(i - 1) + p / (p - c);
            if (first < 0)
                first = t;
            last = t;
            ++count;
        }
    }
    return count > 1 ? (count - 1) * kRate / (last - first) : 0.0;
}

// How long it takes to fall 30 dB below its loudest 5 ms.
double fallSeconds(const Stereo &d) {
    const size_t w = size_t(0.005 * kRate);
    std::vector<double> env;
    for (size_t i = 0; i + w <= d.l.size(); i += w) {
        double s = 0.0;
        for (size_t j = i; j < i + w; ++j)
            s += double(d.mono(j)) * d.mono(j);
        env.push_back(std::sqrt(s / double(w)));
    }
    size_t top = 0;
    for (size_t i = 0; i < env.size(); ++i)
        if (env[i] > env[top])
            top = i;
    for (size_t i = top; i < env.size(); ++i)
        if (env[i] < env[top] * 0.0316)
            return double(i - top) * 0.005;
    return double(env.size() - top) * 0.005;
}

// The biggest step between two samples, relative to the take's peak: a
// click shows as a step far larger than the waveform's own slope.
double maxStep(const Stereo &d, double from, double to) {
    const size_t a = std::max<size_t>(1, size_t(from * kRate)), b = std::min(d.l.size(), size_t(to * kRate));
    double s = 0.0;
    for (size_t i = a; i < b; ++i)
        s = std::max(s, double(std::fabs(d.l[i] - d.l[i - 1])));
    return s;
}

const int kKits[2] = {drums::Dembow, drums::Drill};

void dump(const char *name, const Stereo &d) {
    const QByteArray dir = qgetenv("TENFOLD_URBAN_DUMP");
    if (dir.isEmpty())
        return;
    WavWriter w;
    if (!w.open((dir + "/" + name + ".wav").toStdString(), int(kRate)))
        return;
    std::vector<float> inter(d.l.size() * 2);
    for (size_t i = 0; i < d.l.size(); ++i) {
        inter[2 * i] = d.l[i];
        inter[2 * i + 1] = d.r[i];
    }
    w.write(inter.data(), d.l.size());
}

} // namespace

class UrbanKitsTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("dev", "everyPadSpeaksCleanlyAndDies theKitsKeepTheirPlaces theBassDrumRingsJumpsAndSighs "
                       "drillsEightOhEightSlidesWithItsTailIntact grooves")

private slots:
    void everyPadSpeaksCleanlyAndDies() {
        // Every pad of both kits, hard and soft: finite, no denormals, under
        // the page's ceiling for one drum, audible, nothing fizzing above
        // 18 kHz, and silent again (and the voice freed) once its sound is
        // over. (Every problem is listed, not just the first.)
        QString problems;
        for (int kit : kKits)
            for (int pad = 0; pad < drums::PadCount; ++pad)
                for (float vel : {1.0f, 0.3f}) {
                    Ctx ctx;
                    drums::Engine e;
                    prepared(e, ctx);
                    setKit(e, ctx, kit);
                    hit(e, ctx, pad, kit, vel);
                    Stereo d;
                    run(e, ctx, 9.0, d);
                    const QString what = QStringLiteral("%1 %2 at %3").arg(drums::padName(pad, kit), drums::kitName(kit)).arg(vel);
                    QVERIFY2(d.finite(), qPrintable(what));
                    QVERIFY2(d.normal(), qPrintable(what + " denormal"));
                    if (d.peak() >= 0.6f)
                        problems += what + QStringLiteral(" peaks %1; ").arg(d.peak());
                    if (vel > 0.5f) {
                        Svf a, b;
                        a.set(18000.0f, 0.7f, kRate);
                        b.set(18000.0f, 0.7f, kRate);
                        double hi = 0.0, all = 0.0;
                        for (size_t i = 0; i < size_t(kRate); ++i) {
                            const float y = b.step(a.step(d.mono(i)).high).high;
                            hi += double(y) * y;
                            all += double(d.mono(i)) * d.mono(i);
                        }
                        if (hi / all >= 0.02)
                            problems += what + QStringLiteral(" fizzes %1%; ").arg(100.0 * hi / all);
                    }
                    QVERIFY2(d.peak() > (vel > 0.5f ? 0.02f : 0.002f), qPrintable(what + QStringLiteral(" silent %1").arg(d.peak())));
                    QVERIFY2(d.peak(8.0, 9.0) < 1e-4f, qPrintable(what + QStringLiteral(" still sounds %1").arg(d.peak(8.0, 9.0))));
                    QVERIFY2(e.urbanEnsemble().voices() == 0, qPrintable(what + " holds a voice"));
                    if (vel > 0.5f)
                        dump(qPrintable(QStringLiteral("%1-%2").arg(drums::kitName(kit), drums::padName(pad, kit)).replace(' ', '_')), d);
                }
        QVERIFY2(problems.isEmpty(), qPrintable(problems));
    }

    void theKitsKeepTheirPlaces() {
        // Songs save a kit by its name and clips by its index: every kit
        // before these two is where it was, and the two come last.
        static const char *const before[] = {"house",    "techno",  "trap",      "breaks", "garage", "boom bap", "jungle",
                                             "linn",     "cr-78",   "brushes",   "amapiano", "tabla", "gamelan", "chiptune",
                                             "djembe",   "hang",    "slit drum", "pipes",  "khishba", "udu",    "tabla pair",
                                             "cuica",    "indie",   "latin"};
        for (int k = 0; k < int(std::size(before)); ++k)
            QCOMPARE(QString::fromUtf8(drums::kitName(k)), QString::fromUtf8(before[k]));
        QCOMPARE(int(drums::Latin), 23);
        QCOMPARE(int(drums::Orchestral), 24);
        QCOMPARE(int(drums::Dembow), 25);
        QCOMPARE(int(drums::Drill), 26);
        QVERIFY(int(drums::KitCount) >= 27); // (sounds added later go on the end)
        QCOMPARE(QString::fromUtf8(drums::kitName(drums::Dembow)), QStringLiteral("dembow"));
        QCOMPARE(QString::fromUtf8(drums::kitName(drums::Drill)), QStringLiteral("drill"));
        // Their own pads, named as the genres name them.
        QCOMPARE(QString::fromUtf8(drums::padName(drums::Hat, drums::Dembow)), QStringLiteral("guira"));
        QCOMPARE(QString::fromUtf8(drums::padName(drums::TomLo, drums::Dembow)), QStringLiteral("timbal lo"));
        QCOMPARE(QString::fromUtf8(drums::padName(drums::Sub, drums::Drill)), QStringLiteral("808"));
        QCOMPARE(QString::fromUtf8(drums::padName(drums::Zap, drums::Drill)), QStringLiteral("dive"));
        // The trap kit still plays its own voices, not these.
        QCOMPARE(QString::fromUtf8(drums::padName(drums::Hat, drums::Trap)), QString::fromUtf8(drums::padName(drums::Hat)));
    }

    void theBassDrumRingsJumpsAndSighs() {
        // The 808's bass drum is a bridged-T struck by a pulse: it rings at
        // the key's kick note, starts higher (the jump while the pulse is
        // high), drifts a little lower as it rings (the sigh), and dies
        // away exponentially at its own Q.
        Ctx ctx;
        for (int kit : kKits) {
            const float want = drums::kickHz(ctx.h, 0, kit == drums::Drill ? 50.0f : 52.0f);
            const Stereo d = strike(drums::Kick, kit, 0.9f, 1.5);
            // (drill's is a short punch, its sweep longer: measured earlier)
            const bool drill = kit == drums::Drill;
            const double body = drill ? crossingHz(d, 0.05, 0.09) : crossingHz(d, 0.03, 0.12),
                         late = drill ? crossingHz(d, 0.1, 0.2) : crossingHz(d, 0.2, 0.45), early = crossingHz(d, 0.0, 0.012);
            const QString what = QStringLiteral("%1: want %2, body %3, late %4, early %5")
                                     .arg(drums::kitName(kit)).arg(want).arg(body).arg(late).arg(early);
            QVERIFY2(std::fabs(std::log2(body / want)) < 0.06, qPrintable(what)); // within a semitone of the note
            QVERIFY2(late < body && late > body * 0.94, qPrintable(what));       // the sigh: down, by a few percent
            // The jump: the first half cycle is shorter than the body's.
            size_t first = 0;
            for (size_t i = 8; i < d.l.size(); ++i)
                if (d.mono(i - 1) > 0.0f && d.mono(i) <= 0.0f && i > size_t(0.002 * kRate)) {
                    first = i;
                    break;
                }
            QVERIFY2(first > 0 && double(first) / kRate < 0.5 / body, qPrintable(what + QStringLiteral(" first half %1 s").arg(double(first) / kRate)));
            // An exponential decay: equal drops in equal times.
            const double a = drill ? db(rms(d, 0.05, 0.08)) : db(rms(d, 0.05, 0.1)),
                         b = drill ? db(rms(d, 0.1, 0.13)) : db(rms(d, 0.15, 0.2)),
                         c = drill ? db(rms(d, 0.15, 0.18)) : db(rms(d, 0.25, 0.3));
            QVERIFY2(a > b && b > c && std::fabs((a - b) - (b - c)) < 3.0,
                     qPrintable(what + QStringLiteral(" decay %1 %2 %3").arg(a).arg(b).arg(c)));
        }
        // Dembow's kick carries on longer than drill's (drill's 808 pad does
        // the long notes).
        QVERIFY(fallSeconds(strike(drums::Kick, drums::Dembow, 0.9f, 1.5)) > fallSeconds(strike(drums::Kick, drums::Drill, 0.9f, 1.5)));
    }

    void drillsEightOhEightSlidesWithItsTailIntact() {
        // A note played while the last one rings is not struck again: the
        // ringing 808 is retuned, so its pitch travels there and its level
        // goes on falling, with no new attack and no step.
        Ctx ctx;
        drums::Engine e;
        prepared(e, ctx);
        setKit(e, ctx, drums::Drill);
        hit(e, ctx, drums::Sub, drums::Drill, 0.9f, 0.5f, 0.5f, 0, 2.0f);
        Stereo d;
        run(e, ctx, 0.5, d);
        // Up a fourth (degree 3 of A minor: D).
        hit(e, ctx, drums::Sub, drums::Drill, 0.9f, 0.5f, 0.5f, 3, 2.0f);
        run(e, ctx, 1.0, d);
        dump("drill-808-slide", d);
        const double from = crossingHz(d, 0.2, 0.48), to = crossingHz(d, 0.85, 1.2);
        const double travel = 12.0 * std::log2(to / from);
        QVERIFY2(std::fabs(travel - 5.0) < 0.6, qPrintable(QStringLiteral("slid %1 semitones (%2 to %3 Hz)").arg(travel).arg(from).arg(to)));
        // On the way: somewhere between the two.
        const double mid = crossingHz(d, 0.53, 0.6);
        QVERIFY2(mid > from * 1.03 && mid < to * 0.995, qPrintable(QStringLiteral("mid-slide %1").arg(mid)));
        // No new attack: the level just after the slide is no higher than just before.
        const double before = rms(d, 0.44, 0.5), after = rms(d, 0.5, 0.56);
        QVERIFY2(after < before * 1.12, qPrintable(QStringLiteral("before %1 after %2").arg(before).arg(after)));
        // And no click: no step bigger than the ringing wave's own.
        QVERIFY2(maxStep(d, 0.49, 0.6) < 1.3 * maxStep(d, 0.3, 0.49), qPrintable(QStringLiteral("step %1 vs %2").arg(maxStep(d, 0.49, 0.6)).arg(maxStep(d, 0.3, 0.49))));

        // Dembow's 808 is struck afresh: a new attack, the same note again
        // and no glide.
        drums::Engine e2;
        prepared(e2, ctx);
        setKit(e2, ctx, drums::Dembow);
        hit(e2, ctx, drums::Sub, drums::Dembow, 0.9f, 0.5f, 0.5f, 0, 2.0f);
        Stereo b;
        run(e2, ctx, 0.5, b);
        hit(e2, ctx, drums::Sub, drums::Dembow, 0.9f, 0.5f, 0.5f, 3, 2.0f);
        run(e2, ctx, 0.5, b);
        dump("dembow-808-restrike", b);
        const double fromB = crossingHz(b, 0.1, 0.45), toB = crossingHz(b, 0.52, 0.7);
        QVERIFY2(std::fabs(12.0 * std::log2(toB / fromB) - 5.0) < 0.6, qPrintable(QStringLiteral("dembow %1 to %2").arg(fromB).arg(toB)));
        QVERIFY2(rms(b, 0.5, 0.56) > 1.5 * rms(b, 0.44, 0.5), "dembow's 808 is struck again");
        // (no steeper than a fresh strike's own attack)
        const Stereo fresh = strike(drums::Sub, drums::Dembow, 0.9f, 0.3, 0.5f, 0.5f, 3, 2.0f);
        QVERIFY2(maxStep(b, 0.49, 0.6) < 1.4 * maxStep(fresh, 0.0, 0.3), "and its retrigger doesn't click");
    }

    void theDrillEightOhEightIsDistortedTheWayDrillDrivesIt() {
        // Drill's 808 is driven: its 2nd and 3rd harmonics stand well up
        // (they carry it on a phone); dembow's is rounder.
        auto harmonics = [](int kit) {
            const Stereo d = strike(drums::Sub, kit, 0.9f, 0.6, 0.5f, 0.5f, 0, 0.6f);
            const double f = crossingHz(d, 0.1, 0.4);
            return binDb(d, 0.1, 0.4, 2.0 * f) - binDb(d, 0.1, 0.4, f) + 0.5 * (binDb(d, 0.1, 0.4, 3.0 * f) - binDb(d, 0.1, 0.4, f));
        };
        dump("drill-808-held", strike(drums::Sub, drums::Drill, 0.9f, 0.6, 0.5f, 0.5f, 0, 0.6f));
        const double drill = harmonics(drums::Drill), dembow = harmonics(drums::Dembow);
        QVERIFY2(drill > dembow + 3.0 && drill > -30.0, qPrintable(QStringLiteral("drill %1 dembow %2").arg(drill).arg(dembow)));
        // And it rings long while held, the way a drill 808 holds under a bar.
        const Stereo held = strike(drums::Sub, drums::Drill, 0.9f, 3.0, 0.5f, 0.5f, 0, 2.5f);
        // (and still falls away, buzzing: not a fuzz organ)
        const double fall = db(rms(held, 1.5, 1.7)) - db(rms(held, 0.05, 0.25));
        QVERIFY2(fall > -24.0 && fall < -4.0, qPrintable(QStringLiteral("drill's 808 held falls %1 dB in 1.5 s").arg(fall)));
    }

    void drillIsNotTrap() {
        // Both are half-time at 140 on an 808, but they are other sounds:
        // the kick, the snare, the hat and the 808 each differ from the
        // trap kit's in brightness or length.
        int differ = 0;
        QString why;
        for (int pad : {drums::Kick, drums::Snare, drums::Hat, drums::Sub, drums::Clap, drums::Perc, drums::Zap}) {
            const Stereo a = strike(pad, drums::Drill, 1.0f, 2.5), b = strike(pad, drums::Trap, 1.0f, 2.5);
            const double ha = peakHz(a, 0.0, 0.3, 20, 12000, 25), hb = peakHz(b, 0.0, 0.3, 20, 12000, 25);
            const double fa = fallSeconds(a), fb = fallSeconds(b);
            const bool d = std::fabs(std::log2(ha / hb)) > 0.2 || std::fabs(std::log2(fa / fb)) > 0.3;
            differ += d;
            why += QStringLiteral(" %1:%2/%3Hz %4/%5s").arg(drums::padName(pad)).arg(ha).arg(hb).arg(fa).arg(fb);
        }
        QVERIFY2(differ >= 5, qPrintable(why));
        // And the grooves: drill's hats break into triplets and its snare
        // leaves the sixteenths' grid; trap's do neither in that way.
        const drums::Pattern hats = drums::groovePattern(drums::Hat, drums::Drill, 1, 0);
        int triplets = 0;
        for (int i = 0; i < hats.count; ++i)
            triplets += hats.steps[i].tick % 6 != 0;
        QVERIFY2(triplets >= 3, qPrintable(QString::number(triplets)));
    }

    void theSnaresAreTwoResonatorsAndSnappy() {
        // The 808 snare: its body is two bridged-Ts about an octave apart
        // (units measure 1.8 to 2.0; dembow's is tuned a little wider),
        // under high-passed noise. Drill's is tuned up and brighter;
        // dembow's has more body.
        const Stereo dem = strike(drums::Snare, drums::Dembow, 0.9f, 0.6), dri = strike(drums::Snare, drums::Drill, 0.9f, 0.6);
        dump("snare-dembow", dem);
        const double demBody = peakHz(dem, 0.005, 0.08, 150, 300, 1), driBody = peakHz(dri, 0.005, 0.08, 200, 340, 1);
        QVERIFY2(std::fabs(demBody - 205.0) < 15.0, qPrintable(QString::number(demBody)));
        QVERIFY2(std::fabs(driBody - 262.0) < 18.0, qPrintable(QString::number(driBody)));
        const double demOct = peakHz(dem, 0.005, 0.06, 330, 460, 1), driOct = peakHz(dri, 0.005, 0.06, 420, 580, 1);
        QVERIFY2(demOct / demBody > 1.7 && demOct / demBody < 2.3, qPrintable(QString::number(demOct)));
        QVERIFY2(driOct / driBody > 1.7 && driOct / driBody < 2.3, qPrintable(QString::number(driOct)));
        // Snappy: the noise is above 1.5 kHz, and lasts longer than the
        // body's ring in the bands where it lives.
        QVERIFY2(bandDb(dri, 2000, 12000) - bandDb(dri, 100, 1000) > bandDb(dem, 2000, 12000) - bandDb(dem, 100, 1000),
                 "drill's snare is the brighter");
        QVERIFY(fallSeconds(dri) < fallSeconds(dem));
    }

    void theMetalIsSixSquares() {
        // Hats: the six squares through band-passes, all of it above 3 kHz,
        // closed short and open long, the closed choking the open.
        for (int kit : kKits) {
            const Stereo open = strike(drums::Open, kit, 0.9f, 1.5);
            QVERIFY2(bandDb(open, 3000, 16000) - bandDb(open, 20, 2000) > 15.0, drums::kitName(kit));
            QVERIFY(fallSeconds(open) > 0.15);
        }
        const Stereo closed = strike(drums::Hat, drums::Drill, 0.9f, 0.5);
        QVERIFY2(fallSeconds(closed) < 0.08, qPrintable(QString::number(fallSeconds(closed))));
        QVERIFY(bandDb(closed, 3000, 16000) - bandDb(closed, 20, 2000) > 15.0);
        {
            Ctx ctx;
            drums::Engine e;
            prepared(e, ctx);
            setKit(e, ctx, drums::Drill);
            hit(e, ctx, drums::Open, drums::Drill, 0.9f);
            Stereo d;
            run(e, ctx, 0.1, d);
            hit(e, ctx, drums::Hat, drums::Drill, 0.9f);
            run(e, ctx, 0.4, d);
            const Stereo alone = strike(drums::Open, drums::Drill, 0.9f, 0.5);
            QVERIFY2(rms(d, 0.3, 0.45) < 0.2 * rms(alone, 0.3, 0.45), "the closed hat chokes the open one");
        }
        // The cowbell: only the 540 and the 800 Hz squares: those two stand
        // over everything between 300 and 1000 Hz.
        const Stereo bell = strike(drums::Bell, drums::Drill, 0.9f, 0.6);
        dump("cowbell", bell);
        const double a = binDb(bell, 0.0, 0.2, 540), b = binDb(bell, 0.0, 0.2, 800), gap = binDb(bell, 0.0, 0.2, 670);
        QVERIFY2(a > gap + 15.0 && b > gap + 15.0, qPrintable(QStringLiteral("%1 %2 %3").arg(a).arg(b).arg(gap)));
        // Its two-stage envelope: a fast first drop, then a slow tail.
        const double d0 = db(rms(bell, 0.0, 0.01)), d1 = db(rms(bell, 0.04, 0.05)), d2 = db(rms(bell, 0.2, 0.21));
        QVERIFY2(d0 - d1 > 5.0 && (d1 - d2) / 0.16 < (d0 - d1) / 0.04, qPrintable(QStringLiteral("%1 %2 %3").arg(d0).arg(d1).arg(d2)));
    }

    void theClapIsThreeBurstsAndATail() {
        const Stereo d = strike(drums::Clap, drums::Drill, 0.9f, 0.6);
        // The envelope in 1 ms steps: three peaks about 10 ms apart before 30 ms.
        std::vector<double> env;
        for (int i = 0; i < 40; ++i)
            env.push_back(rms(d, i * 0.001, (i + 1) * 0.001));
        int peaks = 0;
        for (int i = 1; i < 39; ++i)
            peaks += env[size_t(i)] > env[size_t(i - 1)] && env[size_t(i)] >= env[size_t(i + 1)] && env[size_t(i)] > 0.3 * env[1] &&
                     (i < 3 || env[size_t(i)] > 1.3 * env[size_t(i - 3)]);
        QVERIFY2(peaks >= 3, qPrintable(QString::number(peaks)));
        // The reverb's tail, after them, a different noise in each ear.
        QVERIFY(rms(d, 0.06, 0.12) > 0.05 * rms(d, 0.0, 0.03));
        double lr = 0.0, ll = 0.0, rr = 0.0;
        for (size_t i = size_t(0.05 * kRate); i < size_t(0.15 * kRate); ++i) {
            lr += double(d.l[i]) * d.r[i];
            ll += double(d.l[i]) * d.l[i];
            rr += double(d.r[i]) * d.r[i];
        }
        QVERIFY2(lr / std::sqrt(ll * rr) < 0.9, qPrintable(QString::number(lr / std::sqrt(ll * rr))));
    }

    void theTimbalesRingAndCrack() {
        Ctx ctx;
        // Hembra under macho, each on the key's chord near where timbales are tuned.
        const Stereo lo = strike(drums::TomLo, drums::Dembow, 0.8f, 1.0), hi = strike(drums::TomMid, drums::Dembow, 0.8f, 1.0);
        const double loHz = peakHz(lo, 0.01, 0.3, 180, 340, 0.5), hiHz = peakHz(hi, 0.01, 0.3, 280, 500, 0.5);
        QVERIFY2(loHz > 200 && loHz < 320 && hiHz > loHz * 1.2, qPrintable(QStringLiteral("%1 %2").arg(loHz).arg(hiHz)));
        // A rimshot: louder, and the steel shell rings out in the kHz.
        const Stereo rim = strike(drums::TomHi, drums::Dembow, 0.8f, 1.0);
        dump("timbal-rimshot", rim);
        QVERIFY2(bandDb(rim, 2500, 8000) - bandDb(hi, 2500, 8000) > 6.0, "the rimshot cries out in the shell");
        QVERIFY(rim.peak() > hi.peak());
        // The paila (the shell alone) has no head under it.
        const Stereo paila = strike(drums::Perc, drums::Dembow, 0.8f, 0.6);
        QVERIFY2(bandDb(paila, 1000, 9000) - bandDb(paila, 100, 700) > 15.0, "the paila is all shell");
        // A hand plays them: two strokes are never quite the same.
        Stereo a, b;
        {
            drums::Engine e;
            prepared(e, ctx);
            setKit(e, ctx, drums::Dembow);
            hit(e, ctx, drums::TomLo, drums::Dembow, 0.8f);
            run(e, ctx, 0.5, a);
            hit(e, ctx, drums::TomLo, drums::Dembow, 0.8f);
            run(e, ctx, 0.5, b);
        }
        double diff = 0.0;
        for (size_t i = 0; i < b.l.size(); ++i)
            diff += std::fabs(b.l[i] - a.l[i]);
        QVERIFY(diff > 0.01);
    }

    void theGuiraScrapes() {
        // A short stroke, a "tk", and a long down-scrape: a train of the
        // comb's catches, many of them, all of it up in the metal's kHz.
        const Stereo tk = strike(drums::Hat, drums::Dembow, 0.8f, 0.5), scrape = strike(drums::Shaker, drums::Dembow, 0.8f, 0.6);
        dump("guira-scrape", scrape);
        QVERIFY2(fallSeconds(tk) < 0.06 && fallSeconds(scrape) > 0.09,
                 qPrintable(QStringLiteral("%1 %2").arg(fallSeconds(tk)).arg(fallSeconds(scrape))));
        for (const Stereo *d : {&tk, &scrape})
            QVERIFY2(bandDb(*d, 2500, 14000) - bandDb(*d, 20, 1500) > 15.0, "the güira is metal");
        // The catches: the scrape's fine envelope (in 1 ms windows) is grainy,
        // far from a smooth noise burst's.
        int ups = 0;
        double last = 0.0;
        for (int i = 0; i < 120; ++i) {
            const double r = rms(scrape, i * 0.001, (i + 1) * 0.001);
            ups += r > last * 1.5 && r > 1e-4;
            last = r;
        }
        QVERIFY2(ups >= 8, qPrintable(QString::number(ups)));
    }

    void thePitchedPadsFollowTheKey() {
        // In every key the timbales and the congas sit on its chord, in
        // order, near where they are tuned; the kick near 50 Hz.
        for (int root = 0; root < 12; ++root) {
            Ctx ctx;
            ctx.h.tuning.set(root, 0, 4, false);
            drums::Engine e;
            prepared(e, ctx);
            auto pitchOf = [&](int pad, int kit, double lo, double hi) {
                drums::Engine x;
                prepared(x, ctx);
                setKit(x, ctx, kit);
                hit(x, ctx, pad, kit, 0.8f);
                Stereo d;
                run(x, ctx, 0.4, d);
                return peakHz(d, 0.02, 0.25, lo, hi, 1.0);
            };
            const double c1 = pitchOf(drums::TomLo, drums::Drill, 120, 260), c2 = pitchOf(drums::TomMid, drums::Drill, 180, 360),
                         c3 = pitchOf(drums::TomHi, drums::Drill, 280, 540);
            QVERIFY2(c1 < c2 && c2 < c3, qPrintable(QStringLiteral("key %1: %2 %3 %4").arg(root).arg(c1).arg(c2).arg(c3)));
            const double t1 = pitchOf(drums::TomLo, drums::Dembow, 190, 340), t2 = pitchOf(drums::TomMid, drums::Dembow, 260, 520);
            QVERIFY2(t2 > t1 * 1.2, qPrintable(QStringLiteral("key %1: %2 %3").arg(root).arg(t1).arg(t2)));
            // Each on a note of the key (within 30 cents of one).
            for (double f : {c1, c2, c3, t1, t2}) {
                const double semis = 12.0 * std::log2(f / 440.0) + 69.0 - root;
                const double cents = 100.0 * std::fabs(semis - std::round(semis));
                QVERIFY2(cents < 30.0, qPrintable(QStringLiteral("key %1: %2 Hz off by %3 cents").arg(root).arg(f).arg(cents)));
            }
        }
    }

    void grooves() {
        using drums::groovePattern;
        // Dembow: kick on every beat, the snare's boom-ch-boom-chick on the
        // a of one, the and of two, the a of three, the and of four.
        const drums::Pattern kick = groovePattern(drums::Kick, drums::Dembow, 1, 0);
        QCOMPARE(kick.count, 4);
        for (int i = 0; i < 4; ++i)
            QCOMPARE(int(kick.steps[i].tick), i * 24);
        const drums::Pattern snare = groovePattern(drums::Snare, drums::Dembow, 1, 0);
        QCOMPARE(snare.count, 4);
        const int dembow[4] = {18, 36, 66, 84};
        for (int i = 0; i < 4; ++i)
            QCOMPARE(int(snare.steps[i].tick), dembow[i]);
        // The güira's long stroke on the beat, its short ones after (two pads).
        const drums::Pattern scrape = groovePattern(drums::Shaker, drums::Dembow, 1, 0), tk = groovePattern(drums::Hat, drums::Dembow, 1, 0);
        for (int i = 0; i < scrape.count; ++i)
            QVERIFY(scrape.steps[i].tick % 24 == 0);
        for (int i = 0; i < tk.count; ++i)
            QVERIFY(tk.steps[i].tick % 24 != 0);
        // The timbales fill into the next bar: their groove is in its last beat.
        for (int d = 0; d < 3; ++d) {
            const drums::Pattern lo = groovePattern(drums::TomLo, drums::Dembow, d, 0);
            QVERIFY(lo.count > 0 && lo.steps[lo.count - 1].tick >= 72);
        }
        // Drill: the snare on three, and the skip off the grid.
        for (int d = 0; d < 3; ++d) {
            const drums::Pattern s = groovePattern(drums::Snare, drums::Drill, d, 0);
            bool three = false, off = false;
            for (int i = 0; i < s.count; ++i) {
                three |= s.steps[i].tick == 48 && s.steps[i].vel > 0.9f;
                off |= s.steps[i].tick % 6 != 0;
            }
            QVERIFY(three);
            QVERIFY(off);
        }
        // The drill 808 slides: its riff's notes are held into the next one.
        const drums::Pattern bass = groovePattern(drums::Sub, drums::Drill, 1, 0);
        QVERIFY(bass.count >= 3);
        bool leaps = false;
        for (int i = 0; i < bass.count; ++i)
            leaps |= bass.steps[i].degree >= 7;
        QVERIFY(leaps);
        // Its hats roll in triplets.
        const drums::Pattern roll = groovePattern(drums::Hat, drums::Drill, 3, 0);
        QVERIFY(roll.count == 24);
    }

    void retriggersNeverClick() {
        // Struck again fast while it rings, a drum's new hit never steps:
        // no jump between samples much larger than a fresh strike's own.
        // (The snare's and the hat's noise steps at random from sample to
        // sample, and two bursts overlapping step further: for them, only
        // that the overlap stays in bounds.)
        for (int kit : kKits)
            for (int pad : {drums::Kick, drums::Snare, drums::TomLo, drums::Open, drums::Zap}) {
                const Stereo one = strike(pad, kit, 0.9f, 0.3);
                const double own = maxStep(one, 0.0, 0.3);
                Ctx ctx;
                drums::Engine e;
                prepared(e, ctx);
                setKit(e, ctx, kit);
                Stereo d;
                for (int k = 0; k < 6; ++k) {
                    hit(e, ctx, pad, kit, 0.9f);
                    run(e, ctx, 0.047 + 0.011 * k, d);
                }
                run(e, ctx, 0.3, d);
                dump(qPrintable(QStringLiteral("retrigger-%1-%2").arg(drums::kitName(kit), drums::padName(pad, kit)).replace(' ', '_')), d);
                QVERIFY2(d.finite() && d.peak() < 0.95f, drums::padName(pad, kit));
                const bool noise = pad == drums::Snare || pad == drums::Open;
                QVERIFY2(maxStep(d, 0.0, 1e9) < (noise ? 2.5 : 1.6) * own,
                         qPrintable(QStringLiteral("%1 %2: %3 vs %4").arg(drums::kitName(kit), drums::padName(pad, kit)).arg(maxStep(d, 0, 1e9)).arg(own)));
            }
    }

    void levelsSitWithTheirNeighbours() {
        // The groove's balance: the kick and the snare lead, the hats sit
        // well under them, the 808 holds its own against the kick.
        for (int kit : kKits) {
            const double kick = db(rms(strike(drums::Kick, kit, 1.0f, 0.1), 0.0, 0.06));
            const double snare = db(rms(strike(drums::Snare, kit, 1.0f, 0.1), 0.0, 0.06));
            const double hat = db(rms(strike(drums::Hat, kit, 1.0f, 0.1), 0.0, 0.03));
            const double sub = db(rms(strike(drums::Sub, kit, 1.0f, 0.2), 0.0, 0.1));
            const QString what = QStringLiteral("%1: kick %2 snare %3 hat %4 808 %5").arg(drums::kitName(kit)).arg(kick).arg(snare).arg(hat).arg(sub);
            QVERIFY2(std::fabs(snare - kick) < 6.0, qPrintable(what));
            QVERIFY2(hat < snare - 3.0 && hat > snare - 20.0, qPrintable(what));
            QVERIFY2(std::fabs(sub - kick) < 6.0, qPrintable(what));
            // Hard is louder than soft, by a drum machine's range.
            const double soft = db(rms(strike(drums::Snare, kit, 0.3f, 0.1), 0.0, 0.06));
            QVERIFY2(snare - soft > 8.0 && snare - soft < 30.0, qPrintable(what + QStringLiteral(" soft %1").arg(soft)));
        }
    }

    void costsLikeTheOtherKits() {
        TENFOLD_TIMED();
        // The cost of a voice: a dense passage of both kits, every pad hit
        // over and over, timed, divided by the voices that rang.
        Ctx ctx;
        drums::Engine e;
        prepared(e, ctx);
        float lb[kBlock], rb[kBlock];
        const int blocks = int(4.0 * kRate) / kBlock;
        double voiceBlocks = 0.0;
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b) {
            if (b % 6 == 0)
                for (int k = 0; k < 4; ++k)
                    hit(e, ctx, (b / 6 * 4 + k) % drums::PadCount, (b / 96) & 1 ? drums::Drill : drums::Dembow, 0.8f);
            std::fill(lb, lb + kBlock, 0.0f);
            std::fill(rb, rb + kBlock, 0.0f);
            e.render(lb, rb, kBlock, ctx);
            voiceBlocks += e.urbanEnsemble().voices() + (e.voices() - e.urbanEnsemble().voices());
        }
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        const double audio = double(blocks * kBlock) / kRate;
        const double perVoice = 100.0 * seconds / audio / (voiceBlocks / blocks);
        std::fprintf(stderr, "urbankits: %.3f%% of one core per voice, %.1f voices on average, %.2f%% in all\n", perVoice,
                     voiceBlocks / blocks, 100.0 * seconds / audio);
        QVERIFY2(perVoice < 0.5, qPrintable(QString::number(perVoice)));
    }
};

TESTKIT_REGISTER(UrbanKitsTests)

#include "urbankits_tests.moc"
