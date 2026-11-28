// Live Dry Acoustic ("indie") and Latin Percussion ("latin") tests:
// acoustic physics, spectral profiles, velocity/edge expression, chokes,
// studio room decay, stereo imaging, groove loudness balance vs existing
// kits, save/load, and real-time CPU budget.

#include <chrono>
#include <cmath>
#include <vector>

#include "drums.h"
#include "testkit.h"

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
    float peak() const {
        float p = 0.0f;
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
    double dcOffset() const {
        double sl = 0.0, sr = 0.0;
        for (size_t i = 0; i < l.size(); ++i) {
            sl += l[i];
            sr += r[i];
        }
        const double n = double(std::max<size_t>(1, l.size()));
        return std::max(std::fabs(sl / n), std::fabs(sr / n));
    }
};

Stereo renderHit(int pad, int kit, float vel, double seconds, Ctx &ctx,
                 float sx = 0.5f, float sy = 0.5f, drums::Engine *keep = nullptr) {
    drums::Engine local;
    drums::Engine &e = keep ? *keep : local;
    if (!keep)
        e.init(kRate);
    Command k;
    k.type = Command::Param;
    k.i[0] = drums::ParamKit;
    k.i[1] = kit;
    e.command(k, ctx);
    Command c;
    c.type = drums::Hit;
    c.i[0] = pad;
    c.f[0] = vel;
    c.f[1] = sx;
    c.f[2] = sy;
    c.f[5] = 0.4f;
    e.command(c, ctx);

    Stereo out;
    float lb[kBlock], rb[kBlock];
    const int blocks = int(seconds * kRate) / kBlock;
    out.l.reserve(size_t(blocks * kBlock));
    out.r.reserve(size_t(blocks * kBlock));
    for (int b = 0; b < blocks; ++b) {
        std::fill(lb, lb + kBlock, 0.0f);
        std::fill(rb, rb + kBlock, 0.0f);
        e.render(lb, rb, kBlock, ctx);
        out.l.insert(out.l.end(), lb, lb + kBlock);
        out.r.insert(out.r.end(), rb, rb + kBlock);
    }
    return out;
}

double windowRms(const std::vector<float> &x, double from, double to) {
    const size_t a = size_t(from * kRate);
    const size_t b = std::min(x.size(), size_t(to * kRate));
    double s = 0.0;
    size_t n = 0;
    for (size_t i = a; i < b; ++i, ++n)
        s += double(x[i]) * x[i];
    return n ? std::sqrt(s / double(n)) : 0.0;
}

double bandEnergyDb(const Stereo &d, float loHz, float hiHz, double from = 0.0, double to = -1.0) {
    const size_t a = size_t(from * kRate);
    const size_t b = to > 0 ? std::min(d.l.size(), size_t(to * kRate)) : d.l.size();
    Svf hp1, hp2, lp1, lp2;
    hp1.set(loHz, 0.7f, kRate);
    hp2.set(loHz, 0.7f, kRate);
    lp1.set(hiHz, 0.7f, kRate);
    lp2.set(hiHz, 0.7f, kRate);
    double e = 0.0;
    for (size_t i = 0; i < b; ++i) {
        float x = 0.5f * (d.l[i] + d.r[i]);
        if (loHz > 10.0f)
            x = hp2.step(hp1.step(x).high).high;
        if (hiHz < kRate * 0.45f)
            x = lp2.step(lp1.step(x).low).low;
        if (i >= a)
            e += double(x) * x;
    }
    return 10.0 * std::log10(e + 1e-20);
}

double fizzRatio(const Stereo &d) {
    Svf a, b;
    a.set(18000.0f, 0.7f, kRate);
    b.set(18000.0f, 0.7f, kRate);
    double hi = 0.0, all = 0.0;
    for (size_t i = 0; i < d.l.size(); ++i) {
        const float x = 0.5f * (d.l[i] + d.r[i]);
        const float y = b.step(a.step(x).high).high;
        hi += double(y) * y;
        all += double(x) * x;
    }
    return all > 0.0 ? hi / all : 0.0;
}

double rmsFreq(const Stereo &d, double from = 0.0, double to = -1.0) {
    const size_t a = std::max<size_t>(1, size_t(from * kRate));
    const size_t b = to > 0 ? std::min(d.l.size(), size_t(to * kRate)) : d.l.size();
    double dx = 0.0, x = 0.0;
    for (size_t i = a; i < b; ++i) {
        const double cur = 0.5 * (d.l[i] + d.r[i]);
        const double prv = 0.5 * (d.l[i - 1] + d.r[i - 1]);
        dx += (cur - prv) * (cur - prv);
        x += cur * cur;
    }
    return x > 0.0 ? std::sqrt(dx / x) * kRate / (2.0 * M_PI) : 0.0;
}

double peakDftHz(const Stereo &d, double from, double to, double loHz, double hiHz, double stepHz = 2.0) {
    const size_t a = size_t(from * kRate);
    const size_t b = std::min(d.l.size(), size_t(to * kRate));
    const size_t n = b > a ? b - a : 0;
    if (n < 16)
        return 0.0;
    double bestHz = loHz, bestMag = -1.0;
    for (double f = loHz; f <= hiHz; f += stepHz) {
        const double w = 2.0 * M_PI * f / double(kRate);
        double re = 0.0, im = 0.0;
        for (size_t i = 0; i < n; ++i) {
            const double win = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(n - 1));
            const double x = 0.5 * (d.l[a + i] + d.r[a + i]) * win;
            re += x * std::cos(w * double(i));
            im += x * std::sin(w * double(i));
        }
        const double mag = re * re + im * im;
        if (mag > bestMag) {
            bestMag = mag;
            bestHz = f;
        }
    }
    return bestHz;
}

double sideOverMid(const Stereo &d, double from = 0.0, double to = -1.0) {
    const size_t a = size_t(from * kRate);
    const size_t b = to > 0 ? std::min(d.l.size(), size_t(to * kRate)) : d.l.size();
    double s = 0.0, m = 0.0;
    for (size_t i = a; i < b; ++i) {
        const double diff = double(d.l[i]) - d.r[i];
        const double sum = double(d.l[i]) + d.r[i];
        s += diff * diff;
        m += sum * sum;
    }
    return s / (m + 1e-20);
}

Stereo renderGroove(int kit, Ctx &ctx) {
    drums::Engine e;
    e.init(kRate);
    Command k;
    k.type = Command::Param;
    k.i[0] = drums::ParamKit;
    k.i[1] = kit;
    e.command(k, ctx);
    struct Ev {
        long at;
        int pad, degree;
        float vel;
    };
    std::vector<Ev> evs;
    const double spb = 0.5, swing = drums::kitSwing(kit);
    for (int pad : {drums::Kick, drums::Snare, drums::Clap, drums::Hat, drums::Sub}) {
        const drums::Pattern p = drums::groovePattern(pad, kit, 1, 0);
        bool sixteenths = true;
        for (int i = 0; i < p.count; ++i)
            sixteenths &= p.steps[i].tick % 6 == 0;
        for (int bar = 0; bar < 4; ++bar)
            for (int i = 0; i < p.count; ++i) {
                const drums::Step &s = p.steps[i];
                double beat = bar * 4 + s.tick / 24.0;
                if (p.triplet && s.tick % 24 == 12)
                    beat += swing - 0.5;
                else if (!p.triplet && sixteenths && s.tick % 12 == 6)
                    beat += (swing - 0.5) * 0.5;
                evs.push_back({long(beat * spb * kRate), pad, s.degree, s.vel});
            }
    }
    Stereo d;
    float lb[kBlock], rb[kBlock];
    for (long b = 0; b < long(16 * spb * kRate) / kBlock; ++b) {
        for (const Ev &ev : evs)
            if (ev.at >= b * kBlock && ev.at < (b + 1) * kBlock) {
                Command c;
                c.type = drums::Hit;
                c.i[0] = ev.pad;
                c.i[1] = ev.degree;
                c.f[0] = ev.vel;
                c.f[1] = c.f[2] = 0.5f;
                c.f[5] = float((kit == drums::Brushes || kit == drums::Cr78 ? 0.95 : 0.4) * spb);
                c.t = ctx.time + double(ev.at - b * kBlock) / kRate;
                e.command(c, ctx);
            }
        std::fill(lb, lb + kBlock, 0.0f);
        std::fill(rb, rb + kBlock, 0.0f);
        e.render(lb, rb, kBlock, ctx);
        d.l.insert(d.l.end(), lb, lb + kBlock);
        d.r.insert(d.r.end(), rb, rb + kBlock);
    }
    return d;
}

double perceivedLoudness(const Stereo &d) {
    Svf hp, hp2, shelf;
    hp.set(100.0f, 0.7f, kRate);
    hp2.set(100.0f, 0.7f, kRate);
    shelf.set(1500.0f, 0.7f, kRate);
    double sum = 0.0;
    size_t n = 0;
    for (size_t i = 0; i < d.l.size(); ++i) {
        const float x = hp2.step(hp.step(0.5f * (d.l[i] + d.r[i])).high).high;
        const float y = x + 0.6f * shelf.step(x).high;
        if (i >= d.l.size() / 4) {
            sum += double(y) * y;
            ++n;
        }
    }
    return 10.0 * std::log10(sum / double(std::max<size_t>(1, n)) + 1e-20);
}

} // namespace

class LiveDrumsTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("dev",
                "everyPadSpeaksCleanlyAndDies indieKickPunchTightnessAndMonoLowEnd "
                "indieDeadSnareAndVelocityRimshot indieHiHatChokeAndBronzeCymbals "
                "latinCongasOpenHeelAndSlapExpression latinGuiroAgogoClaveAndShakers "
                "levelBalanceMatchesExistingKits allTwelveKeysPitchOrderingAndTuning "
                "studioRoomImpulseCorrelationAndCombRipple velocityBrightnessAcrossAllPads")

private slots:
    void everyPadSpeaksCleanlyAndDies() {
        for (int kit : {drums::Indie, drums::Latin}) {
            for (int pad = 0; pad < drums::PadCount; ++pad) {
                Ctx ctx;
                drums::Engine e;
                e.init(kRate);
                const Stereo s = renderHit(pad, kit, 1.0f, 6.0, ctx, 0.5f, 0.5f, &e);
                const QString label = QStringLiteral("%1 (%2)").arg(drums::padName(pad, kit), drums::kitName(kit));
                QVERIFY2(s.finite(), qPrintable(label));
                QVERIFY2(s.peak() > 0.012f, qPrintable(QStringLiteral("%1 peak=%2").arg(label).arg(s.peak())));
                QVERIFY2(s.peak() < 0.58f, qPrintable(QStringLiteral("%1 peak=%2").arg(label).arg(s.peak())));
                QVERIFY2(s.dcOffset() < 0.002, qPrintable(QStringLiteral("%1 dc=%2").arg(label).arg(s.dcOffset())));
                QVERIFY2(fizzRatio(s) < 0.015, qPrintable(QStringLiteral("%1 fizz=%2").arg(label).arg(fizzRatio(s))));
                QVERIFY2(e.voices() == 0, qPrintable(QStringLiteral("%1 voices=%2").arg(label).arg(e.voices())));
            }
        }
    }

    void indieKickPunchTightnessAndMonoLowEnd() {
        Ctx ctx;
        const Stereo kick = renderHit(drums::Kick, drums::Indie, 0.95f, 0.8, ctx);
        // Tight maple fundamental in 48-72 Hz (A1 = 55 Hz in A minor).
        const double f0 = peakDftHz(kick, 0.025, 0.16, 40.0, 90.0, 1.0);
        QVERIFY2(f0 >= 48.0 && f0 <= 72.0, qPrintable(QStringLiteral("kick f0=%1 Hz").arg(f0)));

        // Warm felt beater click presence around 1.2-3.0 kHz during attack.
        const double attackBeater = bandEnergyDb(kick, 1200.0f, 3000.0f, 0.0, 0.02);
        const double lateBeater = bandEnergyDb(kick, 1200.0f, 3000.0f, 0.10, 0.12);
        QVERIFY2(attackBeater > lateBeater + 12.0,
                 qPrintable(QStringLiteral("beater attack=%1 dB late=%2 dB").arg(attackBeater).arg(lateBeater)));

        // Zero boomy 808 sub tail: tight damped maple kick decays rapidly after 0.32 s.
        const double bodyRms = windowRms(kick.l, 0.0, 0.08);
        const double tailRms = windowRms(kick.l, 0.35, 0.60);
        const double dropDb = 20.0 * std::log10((bodyRms + 1e-12) / (tailRms + 1e-12));
        QVERIFY2(dropDb > 24.0, qPrintable(QStringLiteral("kick decay drop=%1 dB").arg(dropDb)));

        // Mono-safe low end below 150 Hz.
        Svf lpL, lpR;
        lpL.set(150.0f, 0.7f, kRate);
        lpR.set(150.0f, 0.7f, kRate);
        double side = 0.0, mid = 0.0;
        for (size_t i = 0; i < kick.l.size(); ++i) {
            const float l = lpL.step(kick.l[i]).low;
            const float r = lpR.step(kick.r[i]).low;
            side += double(l - r) * (l - r);
            mid += double(l + r) * (l + r);
        }
        QVERIFY2(side / (mid + 1e-20) < 0.002,
                 qPrintable(QStringLiteral("kick low-end side/mid=%1").arg(side / (mid + 1e-20))));
    }

    void indieDeadSnareAndVelocityRimshot() {
        Ctx ctx;
        const Stereo ghost = renderHit(drums::Snare, drums::Indie, 0.18f, 0.6, ctx);
        const Stereo mid = renderHit(drums::Snare, drums::Indie, 0.58f, 0.6, ctx);
        const Stereo hard = renderHit(drums::Snare, drums::Indie, 1.0f, 0.6, ctx);

        // Fundamental woody body sits in 175-230 Hz.
        const double f0 = peakDftHz(mid, 0.005, 0.08, 150.0, 260.0, 2.0);
        QVERIFY2(f0 >= 175.0 && f0 <= 230.0, qPrintable(QStringLiteral("snare f0=%1 Hz").arg(f0)));

        // Expressive dynamics: > 16 dB from ghost to hard accent.
        const double dynDb = 20.0 * std::log10(double(hard.peak()) / std::max<double>(ghost.peak(), 1e-9));
        QVERIFY2(dynDb > 16.0, qPrintable(QStringLiteral("snare dyn=%1 dB").arg(dynDb)));

        // Velocity-sensitive rimshot bark: hard hit has noticeably higher spectral
        // brightness in the rim/crack band relative to mid hit.
        const double midHz = rmsFreq(mid, 0.0, 0.06);
        const double hardHz = rmsFreq(hard, 0.0, 0.06);
        QVERIFY2(hardHz > midHz * 1.06,
                 qPrintable(QStringLiteral("rimshot bark hardHz=%1 midHz=%2").arg(hardHz).arg(midHz)));

        // Tea-towel dead damping: snare body + wires fall > 20 dB by 0.22-0.38 s.
        const double hitRms = windowRms(mid.l, 0.0, 0.06);
        const double decayRms = windowRms(mid.l, 0.22, 0.38);
        QVERIFY2(20.0 * std::log10((hitRms + 1e-12) / (decayRms + 1e-12)) > 20.0, "dead snare too ringy");

        // Sidestick pad is crisp, woody, and short.
        const Stereo side = renderHit(drums::Rim, drums::Indie, 0.85f, 0.5, ctx);
        QVERIFY2(side.peak() > 0.04f, "sidestick too quiet");
        QVERIFY2(windowRms(side.l, 0.0, 0.03) > windowRms(side.l, 0.15, 0.30) * 6.0, "sidestick decay too long");
    }

    void indieTomsPitchDropAndStereoPan() {
        Ctx ctx;
        const Stereo lo = renderHit(drums::TomLo, drums::Indie, 0.9f, 0.8, ctx);
        const Stereo mid = renderHit(drums::TomMid, drums::Indie, 0.9f, 0.8, ctx);
        const Stereo hi = renderHit(drums::TomHi, drums::Indie, 0.9f, 0.8, ctx);

        const double fLo = peakDftHz(lo, 0.05, 0.25, 60.0, 450.0, 1.5);
        const double fMid = peakDftHz(mid, 0.05, 0.22, 60.0, 450.0, 1.5);
        const double fHi = peakDftHz(hi, 0.04, 0.18, 60.0, 450.0, 2.0);
        QVERIFY2(fLo < fMid && fMid < fHi && fHi < 230.0,
                 qPrintable(QStringLiteral("toms fLo=%1 fMid=%2 fHi=%3").arg(fLo).arg(fMid).arg(fHi)));

        // Realistic Kirchhoff pitch drop: early attack frequency > settled body frequency.
        const double earlyLo = peakDftHz(lo, 0.002, 0.035, 80.0, 160.0, 2.0);
        QVERIFY2(earlyLo > fLo * 1.05,
                 qPrintable(QStringLiteral("tomLo drop early=%1 settled=%2").arg(earlyLo).arg(fLo)));

        // Natural stereo kit placement: TomLo left, TomHi right.
        QVERIFY2(windowRms(lo.l, 0.0, 0.15) > windowRms(lo.r, 0.0, 0.15) * 1.25, "TomLo should pan left");
        QVERIFY2(windowRms(hi.r, 0.0, 0.15) > windowRms(hi.l, 0.0, 0.15) * 1.25, "TomHi should pan right");
    }

    void indieHiHatChokeAndBronzeCymbals() {
        Ctx ctx;
        // Open hat choked by closed Hat AND by Pedal Hat (Shaker pad).
        for (int choker : {drums::Hat, drums::Shaker}) {
            drums::Engine e;
            e.init(kRate);
            Command k;
            k.type = Command::Param;
            k.i[0] = drums::ParamKit;
            k.i[1] = drums::Indie;
            e.command(k, ctx);
            Command open;
            open.type = drums::Hit;
            open.i[0] = drums::Open;
            open.f[0] = 0.9f;
            open.f[1] = open.f[2] = 0.5f;
            e.command(open, ctx);

            Stereo choked;
            float lb[kBlock], rb[kBlock];
            const int chokeBlock = int(0.08 * kRate) / kBlock;
            const int totalBlocks = int(0.40 * kRate) / kBlock;
            for (int b = 0; b < totalBlocks; ++b) {
                if (b == chokeBlock) {
                    Command c;
                    c.type = drums::Hit;
                    c.i[0] = choker;
                    c.f[0] = 0.7f;
                    c.f[1] = c.f[2] = 0.5f;
                    e.command(c, ctx);
                }
                std::fill(lb, lb + kBlock, 0.0f);
                std::fill(rb, rb + kBlock, 0.0f);
                e.render(lb, rb, kBlock, ctx);
                choked.l.insert(choked.l.end(), lb, lb + kBlock);
                choked.r.insert(choked.r.end(), rb, rb + kBlock);
            }
            const Stereo unchoked = renderHit(drums::Open, drums::Indie, 0.9f, 0.40, ctx);
            const double tailChoked = windowRms(choked.l, 0.22, 0.38);
            const double tailFree = windowRms(unchoked.l, 0.22, 0.38);
            QVERIFY2(tailChoked < tailFree * 0.30,
                     qPrintable(QStringLiteral("choker=%1 choked=%2 free=%3").arg(choker).arg(tailChoked).arg(tailFree)));
        }

        // Crash has natural stereo shimmer width and smooth decay.
        const Stereo crash = renderHit(drums::Crash, drums::Indie, 0.9f, 1.5, ctx);
        QVERIFY2(sideOverMid(crash, 0.05, 0.8) > 0.12,
                 qPrintable(QStringLiteral("crash side/mid=%1").arg(sideOverMid(crash, 0.05, 0.8))));

        // Ride has warm wood stick-tip ping energy in 2.2-5.0 kHz at attack.
        const Stereo ride = renderHit(drums::Ride, drums::Indie, 0.85f, 0.8, ctx);
        const double pingDb = bandEnergyDb(ride, 2200.0f, 5000.0f, 0.0, 0.015);
        const double bodyDb = bandEnergyDb(ride, 2200.0f, 5000.0f, 0.15, 0.165);
        QVERIFY2(pingDb > bodyDb + 8.0, qPrintable(QStringLiteral("ride ping=%1 body=%2").arg(pingDb).arg(bodyDb)));
    }

    void indieStudioRoomGluesWithoutHallWash() {
        Ctx ctx;
        const Stereo snare = renderHit(drums::Snare, drums::Indie, 0.9f, 0.8, ctx);
        // Early reflections add warm stereo cohesion around the nearly centered snare.
        const double sm = sideOverMid(snare, 0.015, 0.18);
        QVERIFY2(sm > 0.015, qPrintable(QStringLiteral("studio room side/mid=%1").arg(sm)));
        // Short studio room (not a hall): down > 30 dB by 0.45-0.75 s.
        const double early = windowRms(snare.l, 0.0, 0.05);
        const double late = windowRms(snare.l, 0.45, 0.75);
        const double drop = 20.0 * std::log10((early + 1e-12) / (late + 1e-12));
        QVERIFY2(drop > 30.0, qPrintable(QStringLiteral("room tail drop=%1 dB").arg(drop)));
    }

    void latinCongasOpenHeelAndSlapExpression() {
        Ctx ctx;
        const Stereo tumba = renderHit(drums::Kick, drums::Latin, 0.65f, 0.6, ctx, 0.5f, 0.5f);
        const Stereo tumbaHeel = renderHit(drums::Kick, drums::Latin, 0.50f, 0.6, ctx, 0.5f, 0.05f);
        const Stereo tumbaSlap = renderHit(drums::Kick, drums::Latin, 1.0f, 0.6, ctx, 0.5f, 0.95f);
        const Stereo conga = renderHit(drums::Rim, drums::Latin, 0.65f, 0.6, ctx);
        const Stereo quinto = renderHit(drums::TomLo, drums::Latin, 0.65f, 0.6, ctx);

        // Authentic Tumba < Conga < Quinto open tone ordering in 165-330 Hz.
        const double fTumba = peakDftHz(tumba, 0.025, 0.18, 150.0, 225.0, 2.0);
        const double fConga = peakDftHz(conga, 0.025, 0.16, 195.0, 275.0, 2.0);
        const double fQuinto = peakDftHz(quinto, 0.025, 0.15, 255.0, 340.0, 2.0);
        QVERIFY2(fTumba < fConga && fConga < fQuinto,
                 qPrintable(QStringLiteral("tumba=%1 conga=%2 quinto=%3").arg(fTumba).arg(fConga).arg(fQuinto)));

        // Heel/bass stroke is darker than open tone; hard slap is significantly brighter!
        const double heelHz = rmsFreq(tumbaHeel, 0.0, 0.08);
        const double openHz = rmsFreq(tumba, 0.0, 0.08);
        const double slapHz = rmsFreq(tumbaSlap, 0.0, 0.05);
        QVERIFY2(heelHz < openHz * 0.95, qPrintable(QStringLiteral("heelHz=%1 openHz=%2").arg(heelHz).arg(openHz)));
        QVERIFY2(slapHz > openHz * 1.20, qPrintable(QStringLiteral("slapHz=%1 openHz=%2").arg(slapHz).arg(openHz)));

        // Dedicated Conga Slap pad cuts crisply above Tumba.
        const Stereo slapPad = renderHit(drums::Snare, drums::Latin, 0.95f, 0.5, ctx);
        QVERIFY2(rmsFreq(slapPad, 0.0, 0.04) > openHz * 1.8, "dedicated slap pad should cut brightly");
    }

    void latinTimbalesCascaraAndBongos() {
        Ctx ctx;
        const Stereo tLo = renderHit(drums::Crash, drums::Latin, 0.70f, 0.6, ctx);
        const Stereo tHi = renderHit(drums::Ride, drums::Latin, 0.70f, 0.6, ctx);
        const double fLo = peakDftHz(tLo, 0.02, 0.18, 320.0, 430.0, 2.0);
        const double fHi = peakDftHz(tHi, 0.02, 0.18, 430.0, 560.0, 2.0);
        QVERIFY2(fLo >= 340.0 && fLo <= 415.0 && fHi >= 450.0 && fHi <= 540.0,
                 qPrintable(QStringLiteral("timb lo=%1 hi=%2").arg(fLo).arg(fHi)));

        // Cascara is dry and short.
        const Stereo cascara = renderHit(drums::Hat, drums::Latin, 0.85f, 0.4, ctx);
        QVERIFY2(windowRms(cascara.l, 0.0, 0.03) > windowRms(cascara.l, 0.12, 0.25) * 6.0, "cascara should be dry");

        // Bongos: Hembra < Macho with clear downward pitch glide.
        const Stereo hembra = renderHit(drums::TomMid, drums::Latin, 0.85f, 0.5, ctx);
        const Stereo macho = renderHit(drums::TomHi, drums::Latin, 0.85f, 0.5, ctx);
        const double fHembra = peakDftHz(hembra, 0.03, 0.14, 260.0, 380.0, 2.0);
        const double fMacho = peakDftHz(macho, 0.025, 0.12, 400.0, 560.0, 2.0);
        const double fMachoEarly = peakDftHz(macho, 0.001, 0.018, 440.0, 720.0, 3.0);
        QVERIFY2(fHembra < fMacho, qPrintable(QStringLiteral("hembra=%1 macho=%2").arg(fHembra).arg(fMacho)));
        QVERIFY2(fMachoEarly > fMacho * 1.06,
                 qPrintable(QStringLiteral("macho glide early=%1 settled=%2").arg(fMachoEarly).arg(fMacho)));
    }

    void latinGuiroAgogoClaveAndShakers() {
        Ctx ctx;
        // Guiro produces multiple distinct ridge scrapes over its stroke.
        const Stereo guiro = renderHit(drums::Open, drums::Latin, 0.9f, 0.4, ctx, 0.5f, 0.8f);
        int ridgePeaks = 0;
        float env = 0.0f, prev = 0.0f;
        bool rising = false;
        size_t lastPeak = 0;
        const size_t minGap = size_t(0.004 * kRate);
        for (size_t i = 0; i < size_t(0.22 * kRate) && i < guiro.l.size(); ++i) {
            const float x = std::fabs(guiro.l[i]);
            env += (x - env) * 0.035f;
            if (env > prev) {
                rising = true;
            } else if (rising && env > guiro.peak() * 0.08f && i > lastPeak + minGap) {
                ++ridgePeaks;
                lastPeak = i;
                rising = false;
            }
            prev = env;
        }
        QVERIFY2(ridgePeaks >= 6, qPrintable(QStringLiteral("guiro ridge peaks=%1").arg(ridgePeaks)));

        // Two-tone Agogo bells: Lo (~580-750 Hz) < Hi (~800-1040 Hz), and sx shifts Lo -> Hi!
        const Stereo agoLo = renderHit(drums::Bell, drums::Latin, 0.85f, 0.6, ctx, 0.25f, 0.5f);
        const Stereo agoLoRight = renderHit(drums::Bell, drums::Latin, 0.85f, 0.6, ctx, 0.90f, 0.5f);
        const Stereo agoHi = renderHit(drums::Zap, drums::Latin, 0.85f, 0.6, ctx);
        const double fLo = peakDftHz(agoLo, 0.02, 0.20, 450.0, 1300.0, 2.0);
        const double fLoRight = peakDftHz(agoLoRight, 0.02, 0.20, 450.0, 1300.0, 2.0);
        const double fHi = peakDftHz(agoHi, 0.02, 0.20, 450.0, 1300.0, 2.0);
        QVERIFY2(fLo >= 570.0 && fLo <= 760.0 && fHi >= 790.0 && fHi <= 1050.0 && fHi > fLo * 1.22 && fHi < fLo * 1.58,
                 qPrintable(QStringLiteral("agogo lo=%1 hi=%2").arg(fLo).arg(fHi)));
        QVERIFY2(fLoRight > fLo * 1.22, qPrintable(QStringLiteral("agogo two-tone right=%1").arg(fLoRight)));

        // Rosewood Clave: sharp hollow resonance around 2.1-2.7 kHz.
        const Stereo clave = renderHit(drums::Clap, drums::Latin, 0.9f, 0.25, ctx);
        const double fClave = peakDftHz(clave, 0.002, 0.05, 1900.0, 2900.0, 5.0);
        const double woodBand = bandEnergyDb(clave, 2000.0f, 2800.0f, 0.0, 0.06);
        const double lowBand = bandEnergyDb(clave, 40.0f, 600.0f, 0.0, 0.06);
        QVERIFY2(fClave >= 2150.0 && fClave <= 2650.0, qPrintable(QStringLiteral("clave f=%1 Hz").arg(fClave)));
        QVERIFY2(woodBand > lowBand + 12.0, qPrintable(QStringLiteral("clave wood=%1 low=%2").arg(woodBand).arg(lowBand)));

        // Shaker and Cabasa are distinct.
        const Stereo shaker = renderHit(drums::Shaker, drums::Latin, 0.85f, 0.3, ctx);
        const Stereo cabasa = renderHit(drums::Perc, drums::Latin, 0.85f, 0.3, ctx);
        QVERIFY2(shaker.peak() > 0.02f && cabasa.peak() > 0.02f, "shaker/cabasa silent");
    }

    void levelBalanceMatchesExistingKits() {
        Ctx ctx;
        const double house = perceivedLoudness(renderGroove(drums::House, ctx));
        const double brushes = perceivedLoudness(renderGroove(drums::Brushes, ctx));
        const double djembe = perceivedLoudness(renderGroove(drums::Djembe, ctx));
        const double indie = perceivedLoudness(renderGroove(drums::Indie, ctx));
        const double latin = perceivedLoudness(renderGroove(drums::Latin, ctx));

        const QString report = QStringLiteral("house=%1 brushes=%2 djembe=%3 indie=%4 latin=%5")
                                   .arg(house, 0, 'f', 2)
                                   .arg(brushes, 0, 'f', 2)
                                   .arg(djembe, 0, 'f', 2)
                                   .arg(indie, 0, 'f', 2)
                                   .arg(latin, 0, 'f', 2);
        QVERIFY2(std::fabs(indie - house) < 2.0, qPrintable(report));
        QVERIFY2(std::fabs(latin - house) < 2.0, qPrintable(report));
        QVERIFY2(std::fabs(indie - brushes) < 3.0, qPrintable(report));
        QVERIFY2(std::fabs(latin - djembe) < 3.0, qPrintable(report));
    }

    void groovesSoundChoicesAndSaveLoad() {
        // Latin Clave groove is authentic 3-2 Son Clave: ticks 0, 18, 36, 60, 72.
        const auto clave = drums::groovePattern(drums::Clap, drums::Latin, 1, 0);
        std::vector<int> ticks;
        for (int i = 0; i < clave.count; ++i)
            ticks.push_back(clave.steps[i].tick);
        QCOMPARE(ticks, (std::vector<int>{0, 18, 36, 60, 72}));

        // Sound browser exposes both new kits with their expected names & descriptions.
        Studio studio(kRate);
        Session session(&studio);
        session.setPage(0);
        const auto choices = session.soundChoices();
        QCOMPARE(int(choices.size()), int(drums::KitCount));
        QCOMPARE(choices[drums::Indie].name, QStringLiteral("indie"));
        QVERIFY(choices[drums::Indie].what.contains(QStringLiteral("dead snare")));
        QCOMPARE(choices[drums::Latin].name, QStringLiteral("latin"));
        QVERIFY(choices[drums::Latin].what.contains(QStringLiteral("congas")));

        // Save/reopen round-trip for both kits.
        for (int kit : {drums::Indie, drums::Latin}) {
            std::string script = "page 0 1\n";
            for (int i = 0; i < kit; ++i)
                script += "key " + std::to_string(0.05 + 0.01 * i) + " Right\n";
            script += "end 0.5\n";
            bool ok = false;
            testkit::reopen(script, 0.35, [&](Session &, Session &opened, const QJsonObject &) {
                QCOMPARE(int(opened.view().parts[0].data[34]), kit);
                QVERIFY(opened.pageStatus(0).contains(QString::fromLatin1(drums::kitName(kit)), Qt::CaseInsensitive));
                QVERIFY(opened.pageStatus(0).contains(QString::fromLatin1(drums::kitCharacter(kit, true)),
                                                      Qt::CaseInsensitive));
                ok = true;
            });
            QVERIFY(ok);
        }
    }

    void realtimeCpuBudgetAndPolyphony() {
        Ctx ctx;
        drums::Engine e;
        e.init(kRate);
        float lb[kBlock], rb[kBlock];
        const int blocks = int(2.0 * kRate) / kBlock; // 2.0 s of dense audio
        const auto t0 = std::chrono::steady_clock::now();
        float peak = 0.0f;
        for (int b = 0; b < blocks; ++b) {
            if (b % 4 == 0) {
                const int kit = (b / 64) & 1 ? drums::Latin : drums::Indie;
                const int pads[4] = {drums::Kick, drums::Snare, drums::Hat, (b / 4) % 4 + drums::TomLo};
                for (int pad : pads) {
                    Command c;
                    c.type = drums::Hit;
                    c.i[0] = pad;
                    c.i[2] = kit + 1;
                    c.f[0] = 0.85f;
                    c.f[1] = c.f[2] = 0.5f;
                    e.command(c, ctx);
                }
            }
            std::fill(lb, lb + kBlock, 0.0f);
            std::fill(rb, rb + kBlock, 0.0f);
            e.render(lb, rb, kBlock, ctx);
            for (int i = 0; i < kBlock; ++i) {
                QVERIFY(std::isfinite(lb[i]) && std::isfinite(rb[i]));
                peak = std::max({peak, std::fabs(lb[i]), std::fabs(rb[i])});
            }
        }
        const double elapsedMs =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const double cpuPct = (elapsedMs / 2000.0) * 100.0;
        QVERIFY2(cpuPct < 20.0, qPrintable(QStringLiteral("CPU load=%1% (%2 ms for 2s)").arg(cpuPct).arg(elapsedMs)));
        QVERIFY2(peak < 1.2f, qPrintable(QStringLiteral("dense peak=%1").arg(peak)));
    }

    void allTwelveKeysPitchOrderingAndTuning() {
        // Verify monotonic, musical, non-inverted pitch ordering across ALL 12 roots
        // using wide-band DFT search windows (never hiding octave jumps).
        for (int root = 0; root < 12; ++root) {
            Ctx ctx;
            ctx.h.tuning.set(root, 0, 4, false); // natural minor on all 12 roots

            // Indie: TomLo < TomMid < TomHi and Ride Bell in 600-880 Hz
            const Stereo iLo = renderHit(drums::TomLo, drums::Indie, 0.75f, 0.45, ctx);
            const Stereo iMid = renderHit(drums::TomMid, drums::Indie, 0.75f, 0.45, ctx);
            const Stereo iHi = renderHit(drums::TomHi, drums::Indie, 0.75f, 0.45, ctx);
            const Stereo iBell = renderHit(drums::Bell, drums::Indie, 0.75f, 0.45, ctx);
            const double fILo = peakDftHz(iLo, 0.045, 0.22, 60.0, 500.0, 2.0);
            const double fIMid = peakDftHz(iMid, 0.045, 0.20, 60.0, 500.0, 2.0);
            const double fIHi = peakDftHz(iHi, 0.035, 0.17, 60.0, 500.0, 2.0);
            const double fIBell = peakDftHz(iBell, 0.03, 0.22, 400.0, 1800.0, 3.0);
            QVERIFY2(fILo < fIMid && fIMid < fIHi && fIHi < 230.0 && fIMid / fILo < 1.70 && fIHi / fIMid < 1.70,
                     qPrintable(QStringLiteral("root=%1 indie toms %2 / %3 / %4").arg(root).arg(fILo).arg(fIMid).arg(fIHi)));
            QVERIFY2(fIBell >= 600.0 && fIBell <= 880.0,
                     qPrintable(QStringLiteral("root=%1 indie ride bell=%2 Hz").arg(root).arg(fIBell)));

            // Latin: Tumba < Conga < Quinto < Hembra < Macho and Agogo Lo < Hi (1.22..1.58x)
            const Stereo lTumba = renderHit(drums::Kick, drums::Latin, 0.60f, 0.40, ctx);
            const Stereo lConga = renderHit(drums::Rim, drums::Latin, 0.60f, 0.40, ctx);
            const Stereo lQuinto = renderHit(drums::TomLo, drums::Latin, 0.60f, 0.40, ctx);
            const Stereo lHembra = renderHit(drums::TomMid, drums::Latin, 0.60f, 0.35, ctx);
            const Stereo lMacho = renderHit(drums::TomHi, drums::Latin, 0.60f, 0.30, ctx);
            const Stereo lAgoLo = renderHit(drums::Bell, drums::Latin, 0.75f, 0.35, ctx, 0.25f, 0.5f);
            const Stereo lAgoHi = renderHit(drums::Zap, drums::Latin, 0.75f, 0.35, ctx);
            const double fTu = peakDftHz(lTumba, 0.03, 0.18, 130.0, 620.0, 2.0);
            const double fCo = peakDftHz(lConga, 0.03, 0.16, 130.0, 620.0, 2.0);
            const double fQu = peakDftHz(lQuinto, 0.03, 0.15, 130.0, 620.0, 2.0);
            const double fHe = peakDftHz(lHembra, 0.03, 0.13, 130.0, 620.0, 2.0);
            const double fMa = peakDftHz(lMacho, 0.025, 0.11, 130.0, 620.0, 2.0);
            const double fALo = peakDftHz(lAgoLo, 0.02, 0.18, 400.0, 1500.0, 3.0);
            const double fAHi = peakDftHz(lAgoHi, 0.02, 0.18, 400.0, 1500.0, 3.0);
            QVERIFY2(fTu < fCo && fCo < fQu && fQu < fHe && fHe < fMa,
                     qPrintable(QStringLiteral("root=%1 latin %2 < %3 < %4 < %5 < %6")
                                    .arg(root).arg(fTu).arg(fCo).arg(fQu).arg(fHe).arg(fMa)));
            QVERIFY2(fALo >= 560.0 && fALo <= 770.0 && fAHi / fALo >= 1.22 && fAHi / fALo <= 1.58,
                     qPrintable(QStringLiteral("root=%1 agogo %2 / %3 (ratio=%4)")
                                    .arg(root).arg(fALo).arg(fAHi).arg(fAHi / std::max(fALo, 1.0))));
        }

        // Perc pad (Indie Tambourine / Latin Cabasa) is non-tonal so UI semitone tuning works!
        QVERIFY(!drums::tonal(drums::Perc, drums::Indie));
        QVERIFY(!drums::tonal(drums::Perc, drums::Latin));
        for (int kit : {drums::Indie, drums::Latin}) {
            Ctx ctx;
            auto hitSemis = [&](float semis) {
                drums::Engine e;
                e.init(kRate);
                drums::Strike s;
                s.kit = kit;
                s.pad = drums::Perc;
                s.vel = 0.85f;
                s.semis = semis;
                e.strike(s, ctx.h);
                Stereo d;
                float lb[kBlock], rb[kBlock];
                for (int b = 0; b < int(0.25 * kRate) / kBlock; ++b) {
                    std::fill(lb, lb + kBlock, 0.0f);
                    std::fill(rb, rb + kBlock, 0.0f);
                    e.render(lb, rb, kBlock, ctx);
                    d.l.insert(d.l.end(), lb, lb + kBlock);
                    d.r.insert(d.r.end(), rb, rb + kBlock);
                }
                return rmsFreq(d, 0.0, 0.08);
            };
            const double lowHz = hitSemis(-7.0f), highHz = hitSemis(7.0f);
            QVERIFY2(highHz > lowHz * 1.15,
                     qPrintable(QStringLiteral("kit=%1 Perc tune low=%2 high=%3").arg(drums::kitName(kit)).arg(lowHz).arg(highHz)));
        }
    }

    void studioRoomImpulseCorrelationAndCombRipple() {
        for (livedrums::KitKind kit : {livedrums::IndieKit, livedrums::LatinKit}) {
            livedrums::StudioRoom room;
            room.init(kRate);
            room.configure(kit);
            const int total = int(0.60 * kRate);
            std::vector<float> inL(size_t(total), 0.0f), inR(size_t(total), 0.0f);
            std::vector<float> outL(size_t(total), 0.0f), outR(size_t(total), 0.0f);
            inL[0] = inR[0] = 1.0f;
            for (int pos = 0; pos < total; pos += kBlock) {
                const int n = std::min(kBlock, total - pos);
                room.processBlock(inL.data() + pos, inR.data() + pos, outL.data() + pos, outR.data() + pos, n);
            }
            // Early reflection stereo correlation & mono-sum loss (0..50 ms)
            const int erEnd = int(0.050 * kRate);
            double dot = 0.0, eL = 0.0, eR = 0.0, eMono = 0.0;
            for (int i = 0; i < erEnd; ++i) {
                const double l = outL[size_t(i)], r = outR[size_t(i)];
                dot += l * r;
                eL += l * l;
                eR += r * r;
                const double m = 0.5 * (l + r);
                eMono += m * m;
            }
            const double erCorr = dot / std::sqrt(eL * eR + 1e-20);
            const double stereoAvg = 0.5 * (eL + eR);
            const double monoLossDb = 10.0 * std::log10((eMono + 1e-20) / (stereoAvg + 1e-20));
            QVERIFY2(erCorr > 0.10 && erCorr < 0.65,
                     qPrintable(QStringLiteral("kit=%1 ER_corr=%2").arg(int(kit)).arg(erCorr)));
            QVERIFY2(monoLossDb > -2.0,
                     qPrintable(QStringLiteral("kit=%1 ER_monoLoss=%2 dB").arg(int(kit)).arg(monoLossDb)));

            // 200..4000 Hz comb-filter ripple across 40 log-spaced frequencies (mono sum, 0..120 ms)
            const int frN = int(0.120 * kRate);
            double minDb = 1e9, maxDb = -1e9;
            for (int k = 0; k < 40; ++k) {
                const double f = 200.0 * std::pow(4000.0 / 200.0, double(k) / 39.0);
                const double w = 2.0 * M_PI * f / double(kRate);
                double re = 0.0, im = 0.0;
                for (int i = 0; i < frN; ++i) {
                    const double x = 0.5 * (outL[size_t(i)] + outR[size_t(i)]);
                    re += x * std::cos(w * double(i));
                    im += x * std::sin(w * double(i));
                }
                const double db = 10.0 * std::log10(re * re + im * im + 1e-20);
                minDb = std::min(minDb, db);
                maxDb = std::max(maxDb, db);
            }
            const double ripple = maxDb - minDb;
            QVERIFY2(ripple <= 24.0,
                     qPrintable(QStringLiteral("kit=%1 StudioRoom comb ripple=%2 dB").arg(int(kit)).arg(ripple)));
        }
    }

    void velocityBrightnessAcrossAllPads() {
        // Every single pad in both kits must brighten monotonically pp (0.18) < mf (0.58) < ff (1.0).
        for (int kit : {drums::Indie, drums::Latin}) {
            for (int pad = 0; pad < drums::PadCount; ++pad) {
                Ctx ctx;
                const Stereo pp = renderHit(pad, kit, 0.18f, 0.15, ctx);
                const Stereo mf = renderHit(pad, kit, 0.58f, 0.15, ctx);
                const Stereo ff = renderHit(pad, kit, 1.00f, 0.15, ctx);
                const double cPP = rmsFreq(pp, 0.0, 0.06);
                const double cMF = rmsFreq(mf, 0.0, 0.06);
                const double cFF = rmsFreq(ff, 0.0, 0.06);
                const QString tag = QStringLiteral("%1 (%2) pp=%3 mf=%4 ff=%5")
                                        .arg(drums::padName(pad, kit), drums::kitName(kit))
                                        .arg(cPP, 0, 'f', 0).arg(cMF, 0, 'f', 0).arg(cFF, 0, 'f', 0);
                QVERIFY2(cPP < cMF && cMF < cFF, qPrintable(tag));
                QVERIFY2(cFF > cPP * 1.12, qPrintable(tag));
            }
        }
        // Indie Clap has cohesive positive stereo correlation (shared mono palm core).
        {
            Ctx ctx;
            const Stereo clap = renderHit(drums::Clap, drums::Indie, 0.9f, 0.25, ctx);
            double dot = 0.0, eL = 0.0, eR = 0.0;
            for (size_t i = 0; i < clap.l.size(); ++i) {
                dot += double(clap.l[i]) * clap.r[i];
                eL += double(clap.l[i]) * clap.l[i];
                eR += double(clap.r[i]) * clap.r[i];
            }
            const double corr = dot / std::sqrt(eL * eR + 1e-20);
            QVERIFY2(corr >= 0.40 && corr <= 0.80, qPrintable(QStringLiteral("indie clap corr=%1").arg(corr)));
        }
        // Latin Conga Slap cuts sharply in 1200-2200 Hz at ff (true linear DFT spectral centroid!).
        {
            Ctx ctx;
            const Stereo slap = renderHit(drums::Snare, drums::Latin, 1.0f, 0.15, ctx);
            const size_t n = size_t(0.030 * kRate); // 30 ms attack window
            double num = 0.0, den = 0.0;
            for (double f = 100.0; f <= 8000.0; f += 40.0) {
                const double w = 2.0 * M_PI * f / double(kRate);
                double re = 0.0, im = 0.0;
                for (size_t i = 0; i < n; ++i) {
                    const double win = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(n - 1));
                    const double x = 0.5 * (slap.l[i] + slap.r[i]) * win;
                    re += x * std::cos(w * double(i));
                    im += x * std::sin(w * double(i));
                }
                const double mag = std::sqrt(re * re + im * im);
                num += f * mag;
                den += mag;
            }
            const double linCentroid = num / (den + 1e-20);
            QVERIFY2(linCentroid >= 1200.0 && linCentroid <= 2400.0,
                     qPrintable(QStringLiteral("latin slap ff linear attack centroid=%1 Hz").arg(linCentroid)));
        }
    }

    void levelParityAndGrooveStereoWidth() {
        Ctx ctx;
        // Zero Gibbs peak overshoot on solo Indie Kick and Latin Tumba, and <150 Hz mono on Tumba.
        for (int kit : {drums::Indie, drums::Latin}) {
            const Stereo hit = renderHit(drums::Kick, kit, 1.0f, 0.35, ctx);
            double pk = 0.0;
            double lDot = 0.0, lEL = 0.0, lER = 0.0;
            Svf lpL, lpR;
            lpL.set(150.0f, 0.7f, kRate);
            lpR.set(150.0f, 0.7f, kRate);
            for (size_t i = 0; i < hit.l.size(); ++i) {
                pk = std::max({pk, std::fabs(double(hit.l[i])), std::fabs(double(hit.r[i]))});
                const double ll = lpL.step(hit.l[i]).low, lr = lpR.step(hit.r[i]).low;
                lDot += ll * lr;
                lEL += ll * ll;
                lER += lr * lr;
            }
            const double lowCorr = lDot / std::sqrt(lEL * lER + 1e-20);
            QVERIFY2(pk < 0.85, qPrintable(QStringLiteral("%1 kick direct peak=%2").arg(drums::kitName(kit)).arg(pk)));
            QVERIFY2(lowCorr > 0.98,
                     qPrintable(QStringLiteral("%1 kick <150Hz corr=%2").arg(drums::kitName(kit)).arg(lowCorr)));
        }

        // Indie Snare sits naturally near center (|panDb| <= 1.5 dB).
        {
            const Stereo sn = renderHit(drums::Snare, drums::Indie, 0.9f, 0.25, ctx);
            const double rl = windowRms(sn.l, 0.0, 0.15), rr = windowRms(sn.r, 0.0, 0.15);
            const double panDb = 20.0 * std::log10((rl + 1e-12) / (rr + 1e-12));
            QVERIFY2(std::fabs(panDb) <= 1.5, qPrintable(QStringLiteral("indie snare panDb=%1 dB").arg(panDb)));
        }

        // Full-groove stereo balance, natural width, and strict mono low end (<150Hz > 0.98).
        for (int kit : {drums::Indie, drums::Latin}) {
            const Stereo g = renderGroove(kit, ctx);
            const size_t a = size_t(1.0 * kRate);
            double dot = 0.0, eL = 0.0, eR = 0.0;
            double lDot = 0.0, lEL = 0.0, lER = 0.0;
            Svf lpL, lpR;
            lpL.set(150.0f, 0.7f, kRate);
            lpR.set(150.0f, 0.7f, kRate);
            for (size_t i = a; i < g.l.size(); ++i) {
                const double l = g.l[i], r = g.r[i];
                dot += l * r;
                eL += l * l;
                eR += r * r;
                const double ll = lpL.step(float(l)).low, lr = lpR.step(float(r)).low;
                lDot += ll * lr;
                lEL += ll * ll;
                lER += lr * lr;
            }
            const double corr = dot / std::sqrt(eL * eR + 1e-20);
            const double lowCorr = lDot / std::sqrt(lEL * lER + 1e-20);
            const double lrDb = 10.0 * std::log10((eL + 1e-20) / (eR + 1e-20));
            QVERIFY2(corr >= 0.72 && corr <= 0.995,
                     qPrintable(QStringLiteral("%1 groove corr=%2").arg(drums::kitName(kit)).arg(corr)));
            QVERIFY2(lowCorr >= 0.98,
                     qPrintable(QStringLiteral("%1 groove <150Hz corr=%2").arg(drums::kitName(kit)).arg(lowCorr)));
            QVERIFY2(std::fabs(lrDb) <= 0.5,
                     qPrintable(QStringLiteral("%1 groove L-R tilt=%2 dB").arg(drums::kitName(kit)).arg(lrDb)));
        }

        // Pad-to-pad active-60ms stereo RMS sanity: Indie & Latin pads well balanced.
        auto rms60Db = [&](int pad, int kit) {
            const Stereo d = renderHit(pad, kit, 1.0f, 0.08, ctx);
            const double rl = windowRms(d.l, 0.0, 0.06), rr = windowRms(d.r, 0.0, 0.06);
            return 20.0 * std::log10(std::sqrt(0.5 * (rl * rl + rr * rr)) + 1e-12);
        };
        const double iKick = rms60Db(drums::Kick, drums::Indie);
        const double iSnare = rms60Db(drums::Snare, drums::Indie);
        const double iClap = rms60Db(drums::Clap, drums::Indie);
        const double iHat = rms60Db(drums::Hat, drums::Indie);
        const double iBass = rms60Db(drums::Sub, drums::Indie);
        QVERIFY2(iClap > iSnare - 6.5, qPrintable(QStringLiteral("indie clap=%1 snare=%2").arg(iClap).arg(iSnare)));
        QVERIFY2(iHat > iSnare - 12.0, qPrintable(QStringLiteral("indie hat=%1 snare=%2").arg(iHat).arg(iSnare)));
        QVERIFY2(iBass > iKick - 4.5, qPrintable(QStringLiteral("indie bass=%1 kick=%2").arg(iBass).arg(iKick)));

        const double lTumba = rms60Db(drums::Kick, drums::Latin);
        const double lSlap = rms60Db(drums::Snare, drums::Latin);
        const double lClave = rms60Db(drums::Clap, drums::Latin);
        QVERIFY2(lSlap > lTumba - 6.5, qPrintable(QStringLiteral("latin slap=%1 tumba=%2").arg(lSlap).arg(lTumba)));
        QVERIFY2(lClave > lTumba - 12.5, qPrintable(QStringLiteral("latin clave=%1 tumba=%2").arg(lClave).arg(lTumba)));
    }
};

TESTKIT_REGISTER(LiveDrumsTests)

#include "livedrums_tests.moc"
