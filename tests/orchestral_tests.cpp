// The orchestral kit (src/orchestral.h): air-loaded membranes in tune, the
// strike spot and the mallet's Hertz contact, tension glides, snare wires,
// real mallet rolls (and their swell and pedal glissando), cymbal bloom,
// tubular bells' strike note, the held braam, the hall, re-strikes that
// never click, levels, saved kit indices and the real-time budget.

#include <chrono>
#include <cmath>
#include <vector>

#include "drums.h"
#include "testkit.h"

using namespace tf;

namespace {

constexpr float kRate = 48000.0f;
constexpr int kKit = drums::Orchestral;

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

struct Take {
    std::vector<float> l, r;
    float peak() const {
        float p = 0;
        for (size_t i = 0; i < l.size(); ++i)
            p = std::max({p, std::fabs(l[i]), std::fabs(r[i])});
        return p;
    }
    bool finite() const {
        for (size_t i = 0; i < l.size(); ++i)
            if (!std::isfinite(l[i]) || !std::isfinite(r[i]))
                return false;
        return true;
    }
    bool denormalFree() const {
        for (size_t i = 0; i < l.size(); ++i)
            for (float x : {l[i], r[i]})
                if (x != 0.0f && std::fabs(x) < 1.17549435e-38f)
                    return false;
        return true;
    }
    double dc() const {
        double s = 0;
        for (size_t i = 0; i < l.size(); ++i)
            s += 0.5 * (l[i] + r[i]);
        return std::fabs(s / double(std::max<size_t>(1, l.size())));
    }
    float mono(size_t i) const { return 0.5f * (l[i] + r[i]); }
};

// Hits on the engine: (time, pad, vel, sx, sy, f[7] roll step, semis, degrees).
struct Ev {
    double t;
    int pad;
    float vel = 0.8f, sx = 0.5f, sy = 0.5f, roll = 0, semis = 0;
    int degrees = 0;
    int type = drums::Hit;
    int id = 0;
};

Take render(const std::vector<Ev> &evs, double seconds, drums::Engine *keep = nullptr, Ctx *ctxIn = nullptr) {
    Ctx local;
    Ctx &ctx = ctxIn ? *ctxIn : local;
    drums::Engine own;
    drums::Engine &e = keep ? *keep : own;
    if (!keep)
        e.init(kRate);
    Command k;
    k.type = Command::Param;
    k.i[0] = drums::ParamKit;
    k.i[1] = kKit;
    e.command(k, ctx);
    Take out;
    float lb[kBlock], rb[kBlock];
    const long blocks = long(seconds * kRate) / kBlock;
    size_t next = 0;
    for (long b = 0; b < blocks; ++b) {
        while (next < evs.size() && long(evs[next].t * kRate) < (b + 1) * kBlock) {
            const Ev &ev = evs[next++];
            Command c;
            c.type = uint16_t(ev.type);
            c.id = ev.id;
            c.i[0] = ev.pad;
            c.i[1] = ev.degrees;
            c.i[2] = kKit + 1;
            c.f[0] = ev.vel;
            c.f[1] = ev.sx;
            c.f[2] = ev.sy;
            c.f[3] = ev.semis;
            c.f[5] = 1.0f;
            c.f[7] = ev.roll;
            c.t = ctx.time + std::max(0.0, ev.t - double(b * kBlock) / kRate);
            e.command(c, ctx);
        }
        std::fill(lb, lb + kBlock, 0.0f);
        std::fill(rb, rb + kBlock, 0.0f);
        e.render(lb, rb, kBlock, ctx);
        out.l.insert(out.l.end(), lb, lb + kBlock);
        out.r.insert(out.r.end(), rb, rb + kBlock);
    }
    return out;
}

Take hit(int pad, float vel, double seconds, float sx = 0.5f, float sy = 0.5f, drums::Engine *keep = nullptr) {
    return render({{0.01, pad, vel, sx, sy}}, seconds, keep);
}

double rmsDb(const Take &d, double from, double to) {
    const size_t a = size_t(from * kRate), b = std::min(d.l.size(), size_t(to * kRate));
    double s = 0;
    for (size_t i = a; i < b; ++i)
        s += double(d.mono(i)) * d.mono(i);
    return 10.0 * std::log10(s / double(std::max<size_t>(1, b - a)) + 1e-20);
}

// Energy in a band (two 2-pole high-passes and low-passes), dB.
double bandDb(const Take &d, float lo, float hi, double from, double to) {
    Svf h1, h2, l1, l2;
    h1.set(lo, 0.7f, kRate);
    h2.set(lo, 0.7f, kRate);
    l1.set(hi, 0.7f, kRate);
    l2.set(hi, 0.7f, kRate);
    const size_t a = size_t(from * kRate), b = std::min(d.l.size(), size_t(to * kRate));
    double e = 0;
    for (size_t i = 0; i < b; ++i) {
        const float y = l2.step(l1.step(h2.step(h1.step(d.mono(i)).high).high).low).low;
        if (i >= a)
            e += double(y) * y;
    }
    return 10.0 * std::log10(e / double(std::max<size_t>(1, b - a)) + 1e-20);
}

// The strongest frequency between lo and hi, by a Hann-windowed DFT.
double peakHz(const Take &d, double from, double to, double lo, double hi, double step = 0.25) {
    const size_t a = size_t(from * kRate), b = std::min(d.l.size(), size_t(to * kRate));
    const size_t n = b - a;
    double best = lo, mag = -1;
    for (double f = lo; f <= hi; f += step) {
        const double w = 2.0 * M_PI * f / kRate;
        double re = 0, im = 0;
        for (size_t i = 0; i < n; i += 2) {
            const double win = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(n - 1));
            const double x = d.mono(a + i) * win;
            re += x * std::cos(w * double(i));
            im += x * std::sin(w * double(i));
        }
        if (re * re + im * im > mag) {
            mag = re * re + im * im;
            best = f;
        }
    }
    return best;
}

// The level of one frequency, by a Hann-windowed DFT, dB.
double dftDb(const Take &d, double from, double to, double f) {
    const size_t a = size_t(from * kRate), b = std::min(d.l.size(), size_t(to * kRate));
    const size_t n = b - a;
    const double w = 2.0 * M_PI * f / kRate;
    double re = 0, im = 0;
    for (size_t i = 0; i < n; ++i) {
        const double x = d.mono(a + i) * (0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(n - 1)));
        re += x * std::cos(w * double(i));
        im += x * std::sin(w * double(i));
    }
    return 10.0 * std::log10(re * re + im * im + 1e-30);
}

double centroid(const Take &d, double from, double to) {
    const size_t a = size_t(from * kRate), b = std::min(d.l.size(), size_t(to * kRate));
    double dx = 0, x = 0;
    for (size_t i = a + 1; i < b; ++i) {
        const double c = d.mono(i), p = d.mono(i - 1);
        dx += (c - p) * (c - p);
        x += c * c;
    }
    return x > 0 ? std::sqrt(dx / x) * kRate / (2.0 * M_PI) : 0.0;
}

// The largest jump between neighbouring samples, over the signal's rms
// around it: a click stands far out of a ringing drum.
double worstJump(const Take &d, double from, double to) {
    const size_t a = size_t(from * kRate), b = std::min(d.l.size(), size_t(to * kRate));
    double j = 0, s = 0;
    for (size_t i = a + 1; i < b; ++i) {
        j = std::max(j, double(std::fabs(d.mono(i) - d.mono(i - 1))));
        s += double(d.mono(i)) * d.mono(i);
    }
    const double rms = std::sqrt(s / double(std::max<size_t>(1, b - a)));
    return j / (rms + 1e-12);
}

std::vector<Ev> roll(int pad, double from, double to, double every, float vel0, float vel1 = -1,
                     float semis0 = 0, float semis1 = 0) {
    std::vector<Ev> evs{{from, pad, vel0}};
    for (double t = from + every; t < to; t += every) {
        const float u = float((t - from) / (to - from));
        Ev ev{t, pad, vel1 < 0 ? vel0 : vel0 + (vel1 - vel0) * u};
        ev.roll = float(every);
        ev.semis = semis0 + (semis1 - semis0) * u;
        evs.push_back(ev);
    }
    return evs;
}

const orchestral::Voice *voiceOf(const drums::Engine &e, int pad) { return e.section().voiceOf(pad); }

} // namespace

class OrchestralTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("dev",
                "everyInstrumentSpeaksCleanlyAndDies timpaniAreAirLoadedIntoAHarmonicSeries timpaniPlayInKey "
                "theMalletIsAHertzContact rollsAreRealMalletRolls savedKitsKeepTheirIndices")

private slots:
    void everyInstrumentSpeaksCleanlyAndDies() {
        for (int pad = 0; pad < drums::PadCount; ++pad) {
            drums::Engine e;
            e.init(kRate);
            const Take d = hit(pad, 1.0f, 16.0, 0.5f, 0.5f, &e);
            const char *name = drums::padName(pad, kKit);
            QVERIFY2(d.finite(), name);
            QVERIFY2(d.denormalFree(), name);
            QVERIFY2(d.peak() > 0.02f && d.peak() < 0.6f, qPrintable(QStringLiteral("%1 peaks at %2").arg(name).arg(d.peak())));
            QVERIFY2(d.dc() < 0.001, qPrintable(QStringLiteral("%1 dc %2").arg(name).arg(d.dc())));
            QVERIFY2(e.voices() == 0, qPrintable(QStringLiteral("%1 still rings").arg(name)));
            // A soft hit is far quieter than a full one.
            const Take soft = hit(pad, 0.15f, 1.0);
            QVERIFY2(soft.peak() < d.peak() * 0.4f, qPrintable(QStringLiteral("%1 soft %2 full %3").arg(name).arg(soft.peak()).arg(d.peak())));
        }
    }

    void timpaniAreAirLoadedIntoAHarmonicSeries() {
        // Ideal membrane: (1,1) (2,1) (3,1) (4,1) at 1 : 1.34 : 1.66 : 1.98.
        // On a kettle in air Rossing measured 1 : 1.50 : 1.98 : 2.44.
        for (int pad : {drums::TomLo, drums::TomMid, drums::TomHi}) {
            drums::Engine e;
            e.init(kRate);
            render({{0.01, pad, 0.8f}}, 0.1, &e);
            const orchestral::Voice *v = voiceOf(e, pad);
            QVERIFY(v);
            float f[6] = {};
            for (int k = 0; k < v->nGlide; ++k)
                if (v->shapeM[k] >= 1 && std::fabs(v->shapeJ[k] - orchestral::detail::kJ[int(v->shapeM[k])][0]) < 1e-3f &&
                    v->ww[k] == 0.0f && f[int(v->shapeM[k])] == 0.0f)
                    f[int(v->shapeM[k])] = v->baseHz[k];
            const float want[5] = {0, 1.0f, 1.50f, 1.98f, 2.44f};
            for (int m = 2; m <= 4; ++m)
                QVERIFY2(std::fabs(f[m] / f[1] / want[m] - 1.0f) < 0.03f,
                         qPrintable(QStringLiteral("%1: (%2,1)/(1,1) = %3").arg(drums::padName(pad, kKit)).arg(m).arg(f[m] / f[1])));
            // The (0,1) is a monopole and dies far sooner than the (1,1).
            float t01 = 0, t11 = 0;
            for (int k = 0; k < v->nGlide; ++k) {
                if (v->shapeM[k] == 0 && t01 == 0)
                    t01 = v->baseT60[k];
                if (v->shapeM[k] == 1 && t11 == 0)
                    t11 = v->baseT60[k];
            }
            QVERIFY2(t11 > 4.0f * t01, qPrintable(QStringLiteral("T60 (0,1) %1 (1,1) %2").arg(t01).arg(t11)));
            QVERIFY2(t11 > 1.5f && t11 < 4.2f, qPrintable(QString::number(t11)));
        }
    }

    void timpaniPlayInKey() {
        // In A minor: the low drum on A2, the middle on E3 (the fifth), the
        // high on A3; the heard pitch is the (1,1), measured once the strike
        // has settled.
        const struct {
            int pad;
            double hz;
        } drumsInKey[3] = {{drums::TomLo, 110.0}, {drums::TomMid, 164.81}, {drums::TomHi, 220.0}};
        for (const auto &t : drumsInKey) {
            const Take d = hit(t.pad, 0.6f, 1.2);
            const double f = peakHz(d, 0.4, 1.1, t.hz * 0.9, t.hz * 1.1);
            QVERIFY2(std::fabs(f / t.hz - 1.0) < 0.012, qPrintable(QStringLiteral("%1: %2 Hz").arg(drums::padName(t.pad, kKit)).arg(f)));
        }
        // A degree up walks the scale: B2 on the low drum.
        const Take up = render({{0.01, drums::TomLo, 0.6f, 0.5f, 0.5f, 0, 0, 1}}, 1.2);
        QVERIFY(std::fabs(peakHz(up, 0.4, 1.1, 110, 135) / 123.47 - 1.0) < 0.012);
        // The tubular bells: their 4th, 5th and 6th modes near 2 : 3 : 4,
        // the strike note (A4) an octave under the 4th.
        drums::Engine e;
        e.init(kRate);
        const Take bell = hit(drums::Bell, 0.7f, 2.0, 0.5f, 0.5f, &e);
        const double f4 = peakHz(bell, 0.3, 1.8, 820, 940);
        QVERIFY2(std::fabs(f4 / 880.0 - 1.0) < 0.012, qPrintable(QString::number(f4)));
        const double f5 = peakHz(bell, 0.3, 1.8, 1250, 1400), f6 = peakHz(bell, 0.3, 1.8, 1700, 1950);
        QVERIFY2(std::fabs(f5 / f4 - 1.5) < 0.04 && std::fabs(f6 / f4 - 2.08) < 0.06,
                 qPrintable(QStringLiteral("%1 %2 %3").arg(f4).arg(f5).arg(f6)));
    }

    void theStrikeSpotShapesTheTone() {
        // Struck in the middle a timpani's (0,n) modes ring and its note's
        // series is weak: duller. Near the rim: thinner, brighter.
        const Take middle = hit(drums::TomMid, 0.8f, 1.0, 0.5f, 0.0f);
        const Take usual = hit(drums::TomMid, 0.8f, 1.0, 0.5f, 0.5f);
        const Take rim = hit(drums::TomMid, 0.8f, 1.0, 0.5f, 1.0f);
        // At the usual spot the (1,1) has its series over it, the (2,1) a
        // fifth up nearly as strong; in the middle only the (0,n) are
        // struck, and the series is gone.
        auto series = [&](const Take &t) {
            double best = -1e9, note = -1e9;
            for (double f = 160; f <= 170; f += 0.5)
                note = std::max(note, dftDb(t, 0.05, 0.6, f));
            for (double f = 240; f <= 252; f += 0.5)
                best = std::max(best, dftDb(t, 0.05, 0.6, f));
            return best - note;
        };
        const double seriesUsual = series(usual), seriesMiddle = series(middle);
        QVERIFY2(seriesUsual > seriesMiddle + 6.0, qPrintable(QStringLiteral("%1 %2").arg(seriesUsual).arg(seriesMiddle)));
        QVERIFY(centroid(rim, 0.02, 0.3) > centroid(usual, 0.02, 0.3));
    }

    void theMalletIsAHertzContact() {
        // A harder stroke is a shorter contact: brighter, not only louder.
        for (int pad : {drums::TomLo, drums::Kick, drums::Shaker, drums::Ride}) {
            const Take soft = hit(pad, 0.25f, 0.6), hard = hit(pad, 1.0f, 0.6);
            const double cs = centroid(soft, 0.0, 0.15), ch = centroid(hard, 0.0, 0.15);
            QVERIFY2(ch > cs * 1.08, qPrintable(QStringLiteral("%1: %2 → %3 Hz").arg(drums::padName(pad, kKit)).arg(cs).arg(ch)));
            QVERIFY(rmsDb(hard, 0, 0.3) > rmsDb(soft, 0, 0.3) + 12.0);
        }
        // The tone knob is the mallet: a hard one brighter than a soft one.
        Take softer, harder;
        {
            drums::Engine e;
            e.init(kRate);
            Ctx ctx;
            Command c;
            c.type = drums::Hit;
            c.i[0] = drums::TomLo;
            c.i[2] = kKit + 1;
            c.f[0] = 0.8f;
            c.f[1] = c.f[2] = 0.5f;
            for (float tone : {-1.0f, 1.0f}) {
                drums::Engine e2;
                e2.init(kRate);
                Command k;
                k.type = Command::Param;
                k.i[0] = drums::ParamKit;
                k.i[1] = kKit;
                e2.command(k, ctx);
                c.f[6] = tone;
                e2.command(c, ctx);
                Take &t = tone < 0 ? softer : harder;
                float lb[kBlock], rb[kBlock];
                for (int b = 0; b < int(0.3 * kRate) / kBlock; ++b) {
                    std::fill(lb, lb + kBlock, 0.0f);
                    std::fill(rb, rb + kBlock, 0.0f);
                    e2.render(lb, rb, kBlock, ctx);
                    t.l.insert(t.l.end(), lb, lb + kBlock);
                    t.r.insert(t.r.end(), rb, rb + kBlock);
                }
            }
        }
        QVERIFY(centroid(harder, 0, 0.15) > centroid(softer, 0, 0.15) * 1.2);
    }

    void loudHitsStartSharpAndSettle() {
        // Kirchhoff-Carrier: the o-daiko's ff boom starts above where it
        // settles; a soft stroke barely moves.
        const Take ff = hit(drums::Open, 1.0f, 1.5), pp = hit(drums::Open, 0.2f, 1.5);
        const double early = peakHz(ff, 0.02, 0.14, 52, 66, 0.1), late = peakHz(ff, 0.8, 1.4, 52, 66, 0.1);
        QVERIFY2(early > late * 1.012, qPrintable(QStringLiteral("%1 → %2 Hz").arg(early).arg(late)));
        // (The soft stroke's raised tension, read off the drum: under a quarter of the loud one's.)
        auto raised = [](float vel) {
            drums::Engine e;
            e.init(kRate);
            render({{0.001, drums::Open, vel}}, 0.03, &e);
            return voiceOf(e, drums::Open)->glideNow - 1.0f;
        };
        QVERIFY2(raised(1.0f) > 0.025f && raised(0.2f) < 0.25f * raised(1.0f),
                 qPrintable(QStringLiteral("%1 %2").arg(raised(1.0f)).arg(raised(0.2f))));
    }

    void theSnaresBuzzAndCanBeThrownOff() {
        // Snares on: the wires' buzz, 2.5–10 kHz, for as long as the head moves.
        // (Heard dry: the hall would fill in what the head does.)
        drums::Engine eOn, eOff;
        eOn.init(kRate);
        eOff.init(kRate);
        eOn.section().hall = eOff.section().hall = false;
        const Take on = hit(drums::Snare, 0.8f, 0.6, 0.5f, 0.5f, &eOn), off = hit(drums::Clap, 0.8f, 0.6, 0.5f, 0.5f, &eOff);
        const double buzzOn = bandDb(on, 2500, 10000, 0.03, 0.15), buzzOff = bandDb(off, 2500, 10000, 0.03, 0.15);
        QVERIFY2(buzzOn > buzzOff + 10.0, qPrintable(QStringLiteral("on %1 off %2").arg(buzzOn).arg(buzzOff)));
        // Off, the snare head rings on, undamped by the wires.
        QVERIFY2(bandDb(off, 150, 700, 0.12, 0.3) > bandDb(on, 150, 700, 0.12, 0.3) + 3.0,
                 qPrintable(QStringLiteral("%1 %2").arg(bandDb(off, 150, 700, 0.12, 0.3)).arg(bandDb(on, 150, 700, 0.12, 0.3))));
    }

    void rollsAreRealMalletRolls() {
        // A held timpani roll stepped by the page in eighths at 120 BPM: the
        // drum rolls at its own speed (about ten strokes a second), as one
        // drum, without a gap, and stops soon after the steps do.
        drums::Engine e;
        e.init(kRate);
        const Take d = render(roll(drums::TomLo, 0.05, 2.05, 0.25, 0.6f), 3.5, &e);
        // (By the time the roll has rung out the voice is gone; count while it plays.)
        drums::Engine e2;
        e2.init(kRate);
        render(roll(drums::TomLo, 0.05, 2.05, 0.25, 0.6f), 2.0, &e2);
        const orchestral::Voice *v = voiceOf(e2, drums::TomLo);
        QVERIFY(v);
        QVERIFY2(v->strokes >= 17 && v->strokes <= 26, qPrintable(QString::number(v->strokes)));
        QCOMPARE(e2.voices(), 1);
        // Continuous: no 50 ms of it falls more than 6 dB under the roll's level.
        const double level = rmsDb(d, 0.5, 2.0);
        for (double t = 0.4; t < 2.0; t += 0.05)
            QVERIFY2(rmsDb(d, t, t + 0.05) > level - 6.0, qPrintable(QStringLiteral("dip at %1").arg(t)));
        // No stroke clicks into the ringing head.
        QVERIFY2(worstJump(d, 0.3, 2.0) < 1.5, qPrintable(QString::number(worstJump(d, 0.3, 2.0))));
        // It stops: a second after the last step it has fallen well away.
        QVERIFY2(rmsDb(d, 3.0, 3.4) < level - 8.0, qPrintable(QStringLiteral("%1 %2").arg(rmsDb(d, 3.0, 3.4)).arg(level)));
        QVERIFY(!voiceOf(e, drums::TomLo) || !voiceOf(e, drums::TomLo)->rolling);
        // The snare's buzz roll: each stroke bounces, so it is denser still.
        drums::Engine s;
        s.init(kRate);
        render(roll(drums::Snare, 0.05, 2.05, 0.25, 0.6f), 2.0, &s);
        QVERIFY(voiceOf(s, drums::Snare) && voiceOf(s, drums::Snare)->strokes >= 14);
        // A faster grid rolls a little faster, never slower than the drum's own.
        drums::Engine f;
        f.init(kRate);
        render(roll(drums::TomLo, 0.05, 2.05, 0.0625, 0.6f), 2.0, &f);
        QVERIFY(voiceOf(f, drums::TomLo)->strokes > v->strokes);
    }

    void rollsSwellAndTheTimpaniGlide() {
        // Pressure swells a roll: the steps' velocity rising from pp to ff.
        const Take swell = render(roll(drums::Kick, 0.05, 3.05, 0.125, 0.12f, 1.0f), 3.2);
        QVERIFY2(rmsDb(swell, 2.6, 3.0) > rmsDb(swell, 0.3, 0.7) + 12.0,
                 qPrintable(QStringLiteral("%1 → %2").arg(rmsDb(swell, 0.3, 0.7)).arg(rmsDb(swell, 2.6, 3.0))));
        // The suspended cymbal's swell roll: its shimmer grows faster than its hum.
        const Take cym = render(roll(drums::Ride, 0.05, 3.05, 0.125, 0.15f, 0.9f), 3.2);
        const double hiGain = bandDb(cym, 4000, 12000, 2.6, 3.0) - bandDb(cym, 4000, 12000, 0.4, 0.8);
        const double loGain = bandDb(cym, 150, 400, 2.6, 3.0) - bandDb(cym, 150, 400, 0.4, 0.8);
        QVERIFY2(hiGain > loGain + 2.0, qPrintable(QStringLiteral("hi %1 lo %2").arg(hiGain).arg(loGain)));
        // The pedal: rolled while the finger slides, the low timpani glides
        // up five semitones (A2 to D3).
        const Take gliss = render(roll(drums::TomLo, 0.05, 2.05, 0.125, 0.6f, 0.6f, 0.0f, 5.0f), 2.6);
        const double end = peakHz(gliss, 1.95, 2.45, 130, 160);
        QVERIFY2(std::fabs(end / 146.83 - 1.0) < 0.02, qPrintable(QString::number(end)));
        const double start = peakHz(gliss, 0.15, 0.4, 100, 125);
        QVERIFY2(start > 108.0 && start < 117.0, qPrintable(QString::number(start)));
    }

    void reStrikesNeverClick() {
        // The same drum struck again while it rings is the same drum: one voice.
        drums::Engine e;
        e.init(kRate);
        std::vector<Ev> evs;
        for (int i = 0; i < 8; ++i)
            evs.push_back({0.01 + 0.13 * i, drums::Shaker, i % 2 ? 0.5f : 1.0f});
        const Take d = render(evs, 1.2, &e);
        QCOMPARE(e.voices(), 1);
        // Each stroke's own attack is as sharp as the first one's, no sharper:
        // nothing is cut off or restarted under it.
        auto jump = [&](double from, double to) {
            float j = 0;
            for (size_t i = size_t(from * kRate) + 1; i < size_t(to * kRate); ++i)
                j = std::max(j, std::fabs(d.mono(i) - d.mono(i - 1)));
            return j;
        };
        QVERIFY2(jump(0.13, 1.1) < 1.4f * jump(0.0, 0.13), qPrintable(QStringLiteral("%1 %2").arg(jump(0.13, 1.1)).arg(jump(0.0, 0.13))));
        // Three notes on one timpani pad: the oldest is damped by the hand,
        // not cut off.
        const Take three = render({{0.01, drums::TomLo, 1.0f}, {0.5, drums::TomLo, 1.0f, 0.5f, 0.5f, 0, 0, 1},
                                   {1.0, drums::TomLo, 1.0f, 0.5f, 0.5f, 0, 0, 2}},
                                  1.6);
        QVERIFY2(worstJump(three, 0.95, 1.2) < 3.0, qPrintable(QString::number(worstJump(three, 0.95, 1.2))));
        QVERIFY(three.finite());
    }

    void cymbalsBloomAndTheCrashIsBright() {
        // A yarn mallet on the suspended cymbal: the shimmer comes after the
        // stroke, as the cascade carries the energy up.
        const Take sus = hit(drums::Ride, 0.8f, 1.0);
        const double hiEarly = bandDb(sus, 5000, 12000, 0.012, 0.03) - bandDb(sus, 150, 1000, 0.012, 0.03);
        const double hiLate = bandDb(sus, 5000, 12000, 0.12, 0.25) - bandDb(sus, 150, 1000, 0.12, 0.25);
        QVERIFY2(hiLate > hiEarly + 3.0, qPrintable(QStringLiteral("%1 → %2").arg(hiEarly).arg(hiLate)));
        // A loud crash is brighter than a soft one (the cascade's threshold).
        const Take soft = hit(drums::Crash, 0.3f, 1.0), loud = hit(drums::Crash, 1.0f, 1.0);
        QVERIFY2(centroid(loud, 0.1, 0.6) > centroid(soft, 0.1, 0.6) * 1.1,
                 qPrintable(QStringLiteral("%1 %2").arg(centroid(soft, 0.1, 0.6)).arg(centroid(loud, 0.1, 0.6))));
        // The clash cymbals: a pair, the second plate a few ms after the first.
        drums::Engine e;
        e.init(kRate);
        render({{0.01, drums::Zap, 0.9f}}, 0.05, &e);
        QVERIFY(voiceOf(e, drums::Zap) && voiceOf(e, drums::Zap)->strokes == 1);
    }

    void theBraamSustainsWhileHeld() {
        drums::Engine e;
        e.init(kRate);
        Ev on{0.01, drums::Sub, 0.9f};
        on.type = Command::On;
        on.id = 7;
        Ev off{3.0, drums::Sub, 0.0f};
        off.type = Command::Off;
        off.id = 7;
        const Take d = render({on, off}, 6.0, &e);
        QVERIFY(d.finite());
        const double body = rmsDb(d, 0.3, 0.6);
        QVERIFY2(rmsDb(d, 2.5, 2.9) > body - 10.0, qPrintable(QStringLiteral("%1 %2").arg(body).arg(rmsDb(d, 2.5, 2.9))));
        QVERIFY(rmsDb(d, 5.0, 6.0) < body - 40.0);
        QCOMPARE(e.voices(), 0);
        // On the key's root, round C2: A1 in A minor (55 Hz), its octave above.
        const double f = peakHz(d, 0.5, 2.5, 50, 60, 0.1);
        QVERIFY2(std::fabs(f / 55.0 - 1.0) < 0.02, qPrintable(QString::number(f)));
        // A tap still sounds a braam's whole shape.
        const Take tap = render({{0.01, drums::Sub, 0.9f}}, 1.0);
        QVERIFY(rmsDb(tap, 0.7, 0.9) > rmsDb(tap, 0.2, 0.4) - 12.0);
    }

    void theHallIsAScoringStage() {
        // A hit's tail rings on in the hall for seconds, in stereo.
        const Take d = hit(drums::Snare, 1.0f, 4.0);
        const double tail = rmsDb(d, 1.0, 1.5), later = rmsDb(d, 2.0, 2.5);
        QVERIFY2(tail > -75.0, qPrintable(QString::number(tail)));
        // From 1.25 s to 2.25 s it falls by about 60 dB per T60 of 2–3 s.
        const double t60 = 60.0 / std::max(1e-3, tail - later);
        QVERIFY2(t60 > 1.6 && t60 < 3.4, qPrintable(QString::number(t60)));
        double lr = 0, ll = 0, rr = 0;
        for (size_t i = size_t(1.0 * kRate); i < size_t(2.0 * kRate); ++i) {
            lr += double(d.l[i]) * d.r[i];
            ll += double(d.l[i]) * d.l[i];
            rr += double(d.r[i]) * d.r[i];
        }
        QVERIFY(std::fabs(lr / std::sqrt(ll * rr)) < 0.6);
    }

    void levelsSitWithTheOtherKits() {
        // The bass drum and o-daiko lead; the cymbals and the bells sit below.
        const float bass = hit(drums::Kick, 1.0f, 1.0).peak(), odaiko = hit(drums::Open, 1.0f, 1.0).peak();
        for (int pad : {drums::Hat, drums::Rim, drums::Crash, drums::Ride, drums::Bell, drums::Zap})
            QVERIFY2(hit(pad, 1.0f, 1.0).peak() < std::max(bass, odaiko),
                     qPrintable(drums::padName(pad, kKit)));
    }

    void savedKitsKeepTheirIndices() {
        // Songs store a kit's index (and name); the new kit is the last.
        static const char *names[] = {"house", "techno", "trap", "breaks", "garage", "boom bap", "jungle", "linn",
                                      "cr-78", "brushes", "amapiano", "tabla", "gamelan", "chiptune", "djembe", "hang",
                                      "slit drum", "pipes", "khishba", "udu", "tabla pair", "cuica", "indie", "latin",
                                      "orchestral"};
        // (Kits added after it may follow; the ones before keep their places.)
        QVERIFY(int(std::size(names)) <= int(drums::KitCount));
        for (int k = 0; k < int(std::size(names)); ++k)
            QCOMPARE(QString::fromLatin1(drums::kitName(k)), QString::fromLatin1(names[k]));
        QCOMPARE(int(drums::Orchestral), 24);
        QCOMPARE(int(drums::Latin), 23);
        // The section's instruments are the pads, in their order.
        QCOMPARE(QString::fromLatin1(drums::padName(drums::TomLo, kKit)), QStringLiteral("timp lo"));
        QCOMPARE(QString::fromLatin1(drums::padName(drums::Sub, kKit)), QStringLiteral("braam"));
        QCOMPARE(QString::fromLatin1(drums::padName(drums::Bell, kKit)), QStringLiteral("bells"));
        // In the browser, with its blurb; and a song saved on it opens on it.
        Studio studio(kRate);
        Session session(&studio);
        session.setPage(0);
        const auto choices = session.soundChoices();
        QCOMPARE(int(choices.size()), int(drums::KitCount));
        QCOMPARE(choices[drums::Orchestral].name, QStringLiteral("orchestral"));
        QVERIFY(choices[drums::Orchestral].what.contains(QStringLiteral("timpani")));
        bool ok = false;
        std::string back = "page 0 1\n"; // ← round from house, back past the kits after it
        for (int k = 0; k < drums::KitCount - int(drums::Orchestral); ++k)
            back += "key " + std::to_string(0.05 + 0.01 * k) + " Left\n";
        testkit::reopen(back + "end 0.5\n", 0.35, [&](Session &, Session &opened, const QJsonObject &) {
            QCOMPARE(int(opened.view().parts[0].data[34]), kKit);
            QVERIFY(opened.pageStatus(0).contains(QStringLiteral("film score"), Qt::CaseInsensitive));
            ok = true;
        });
        QVERIFY(ok);
    }

    void aHeldPadRollsOnThePage() {
        // On the page: hold the low timpani and it rolls; the steps carry
        // their roll (f[7]) and the drum keeps its mallets going.
        std::string script = "page 0 1\n"; // on the orchestral kit
        for (int k = 0; k < drums::KitCount - int(drums::Orchestral); ++k)
            script += "key " + std::to_string(0.05 + 0.01 * k) + " Left\n";
        const auto take = testkit::play(script + "down 0.5 1 0.12 0.62 p=0.5\nup 2.5 1\nend 4.0\n");
        QVERIFY(take.error.empty());
        QVERIFY(take.finite());
        QVERIFY(take.peak() < 1.0);
        QVERIFY(take.rms(1.2, 2.4) > take.rms(3.5, 4.0) * 1.6);
        QVERIFY(take.rms(1.2, 2.4) > 0.005);
    }

    void realtimeBudget() {
        // The whole section at once, rolling: sixteen instruments, the hall
        // and four drums rolling, for two seconds of audio.
        drums::Engine e;
        e.init(kRate);
        std::vector<Ev> evs;
        for (int pad = 0; pad < drums::PadCount; ++pad)
            evs.push_back({0.01 + 0.01 * pad, pad, 0.9f});
        for (int pad : {drums::Kick, drums::TomLo, drums::Ride, drums::Snare}) {
            auto r = roll(pad, 0.2, 2.0, 0.125, 0.7f);
            evs.insert(evs.end(), r.begin(), r.end());
        }
        std::sort(evs.begin(), evs.end(), [](const Ev &a, const Ev &b) { return a.t < b.t; });
        const auto t0 = std::chrono::steady_clock::now();
        const Take d = render(evs, 2.0, &e);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        QVERIFY(d.finite());
        QVERIFY2(ms < 2000.0 * 0.12, qPrintable(QStringLiteral("%1 ms for 2 s").arg(ms)));
        qInfo("orchestral: the whole section rolling costs %.1f%% of one core", ms / 20.0);
    }
};

TESTKIT_REGISTER(OrchestralTests)

#include "orchestral_tests.moc"
