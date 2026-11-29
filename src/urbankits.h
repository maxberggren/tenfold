#pragma once

// Two kits from the street's own machines: reggaeton's dembow and drill
// (UK and New York). Neither is played on a drum kit. Both are programmed
// on a Roland TR-808, or on sample packs taken from one, plus, for dembow,
// sampled Latin percussion. So "true to the instrument" here means true to
// the 808's circuits (Werner, Abel & Smith's analysis of the bass drum, the
// service notes for the rest) and to the timbales and güira themselves.
// docs/urban-kits-research.md has the numbers, docs/urban-kits.md how to
// play them.
//
// Every 808 voice is its circuit:
//
//   bass drum  a bridged-T, a band-pass that rings when the trigger's 1 ms
//              pulse strikes it and dies away at its own Q; during the
//              pulse its tuning jumps up (the attack), and leakage through
//              the retrigger path makes it sigh down a little as it rings.
//              The pulse also leaks through the TONE low-pass: the click.
//              Driven into saturation, as hip-hop and drill drive it.
//   snare      two bridged-Ts about an octave apart, and "snappy": white
//              noise high-passed through its own, shorter envelope.
//   rim        bridged-Ts at 455 Hz and 1.67 kHz through a VCA that
//              half-wave clips them: a "tock" of ten milliseconds.
//   clap       noise band-passed near 1 kHz, struck three times ten
//              milliseconds apart by a sawtooth envelope, then a "reverb"
//              envelope's tail, different in each ear.
//   metal      six band-limited square waves at 205.3, 304.4, 369.6,
//              522.7, 540 and 800 Hz: through two band-passes for the
//              hats, three bands for the cymbal, and the 540 and 800 alone
//              through a band-pass with a two-stage envelope for the
//              cowbell.
//   clave, toms and congas: one bridged-T each, the toms and congas
//              bending down onto their note.
//   maracas    white noise high-passed, a few hundredths of a second.
//
// Dembow adds the percussion its riddims were cut from:
//
//   timbales   two thin heads (the ideal membrane's modes, a little air-
//              loaded) on ringing steel shells: open, rimshot (head and rim
//              together, the shell crying out), and the paila, the stick
//              on the shell.
//   campana    a hand-held mambo bell: a thin steel box's six modes.
//   güira      a punched sheet-metal cylinder scraped with a comb of steel
//              tines: a dense train of tiny catches and releases (faster
//              as the stroke speeds up), each ringing the shell's thin-
//              metal modes; a quick "tk" or a long down-scrape.
//   horn       a dancehall air horn: three reed-driven horns in a major
//              triad through their bells.
//
// And drill bends the 808 the way its producers do: the 808 pad slides
// from note to note while its tail goes on ringing (the resonator retuned
// as it rings, never struck again), a dive falls an octave, the snare is
// tuned up, layered with the rim and clipped, and a reversed cymbal swells
// into the bar.
//
// Everything is allocation-free after init() and deterministic but for the
// machines' own noise. A drum machine plays every hit the same, so unlike
// the acoustic kits nothing here is humanised; the timbales and the güira,
// played by hands, are.

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "dsp.h"

namespace tf::urbankits {

// Mirrors drums::Pad, so this header stands alone.
enum PadId : int {
    Kick = 0, Snare, Clap, Hat,
    Sub, Rim, Shaker, Open,
    TomLo, TomMid, TomHi, Perc,
    Crash, Ride, Bell, Zap,
    PadCount
};

enum KitKind : int { DembowKit = 0, DrillKit = 1 };

struct HitSpec {
    KitKind kit = DembowKit;
    int pad = Kick;
    float vel = 0.8f;
    float sx = 0.5f, sy = 0.5f;
    float semis = 0.0f;  // the pad's own tuning, from shaping it
    float decay = 0.0f;  // octaves longer (+) or shorter (−)
    float tone = 0.0f;   // −1 … 1
    float trim = 1.0f;
    float ratio = 1.0f;  // the scale steps a finger slid sideways, as a ratio
    float kickHz = 52.0f;
    float tomHz[3] = {260.0f, 360.0f, 360.0f}; // timbal lo, hi (dembow); conga lo, mid, hi (drill)
    float bellHz = 700.0f;                    // the campana
    float hornHz = 330.0f;
    float beat = 0.4286f; // seconds a beat lasts, at the song's tempo
};

inline float decayCoeff(float seconds, float rate) { return std::exp(-1.0f / (std::max(seconds, 0.0004f) * rate)); }

// The coefficient of a magic-circle resonator ringing at w radians a
// sample: 2·sin(w/2), as a polynomial so it can follow a glide every
// sample (good to a part in 10⁴ up to a third of the sample rate).
inline float circleCoeff(float w) {
    const float h = 0.5f * w, h2 = h * h;
    return 2.0f * h * (1.0f - h2 * (1.0f / 6.0f - h2 * (1.0f / 120.0f)));
}

// A bridged-T: a band-pass that rings when struck, its two states (the
// capacitor voltages, near enough) turning round each other each sample.
// It can be retuned while it rings without a step: the amplitude goes on,
// only the speed changes.
struct BridgedT {
    float x = 0.0f, y = 0.0f, f = 0.0f, r = 1.0f;
    void reset() { x = y = 0.0f; }
    void tune(float hz, float rate) { f = circleCoeff(kTwoPi * std::min(hz, rate * 0.3f) / rate); }
    void decay(float tau, float rate) { r = decayCoeff(tau, rate); }
    inline float step(float in) {
        x += in - f * y;
        y += f * x;
        x *= r;
        y *= r;
        return y;
    }
};

// The 808's bass drum (see the top). Its pitch is passed in each sample, so
// it may glide; its decay too, so a held 808 can ring and a released one
// die away.
struct Bd808 {
    BridgedT res;
    float rate = 48000.0f;
    float amp = 0.0f;
    float jump = 0.0f, jumpEnv = 0.0f, jumpMul = 1.0f;
    float sigh = 0.0f, sighEnv = 1.0f, sighMul = 1.0f;
    int pulseLeft = 0;
    float pulseIn = 0.0f, choke = 1.0f;
    int chokeLeft = 0;
    float comp = 1.0f; // the drain the pulse's share is yet to go through, undone
    OnePoleLp toneLp, toneLp2, slowLp;
    float clickGain = 0.0f;
    float drive = 1.0f, asym = 0.0f, norm = 1.0f, biasOut = 0.0f;
    bool follow = false;
    DcBlock dc;

    struct Shape {
        float jump = 0.6f, jumpTau = 0.003f; // the tuning's jump during the pulse
        float sigh = 0.035f, sighTau = 0.3f; // and its drift down as it rings
        float toneHz = 2500.0f, click = 0.25f;
        float drive = 1.5f, asym = 0.1f;
        bool follow = false; // the drive rises as the ring falls (a held, driven 808)
    };

    // Strikes it with the trigger: amp is the ring's level. Struck again
    // while it rings, the old ring is drained (to a quarter over four
    // milliseconds, as the pulse discharges the network), so a retrigger
    // never doubles up or clicks.
    void strike(float a, const Shape &s, float rate_) {
        rate = rate_;
        const int samples = std::max(8, int(0.001f * rate));
        const bool ringing = std::fabs(res.x) + std::fabs(res.y) > 1e-4f;
        const float was = ring();
        chokeLeft = ringing ? int(0.004f * rate) : 0;
        choke = ringing ? std::exp(std::log(0.25f) / float(chokeLeft)) : 1.0f;
        comp = ringing ? 4.0f : 1.0f;
        pulseLeft = samples;
        pulseIn = a / float(samples);
        amp = a;
        // (on a loud ring the jump is mostly spent draining it)
        jump = s.jump * (1.0f - 0.8f * std::min(1.0f, ringing ? was : 0.0f));
        jumpEnv = 1.0f;
        jumpMul = decayCoeff(s.jumpTau, rate);
        sigh = s.sigh;
        sighEnv = 1.0f;
        sighMul = decayCoeff(s.sighTau, rate);
        toneLp.set(s.toneHz, rate);
        toneLp2.set(s.toneHz * 1.5f, rate);
        slowLp.set(1500.0f, rate); // (what it keeps is taken away: only the pulse's edges are left)
        clickGain = s.click * float(samples);
        drive = s.drive;
        asym = s.asym;
        follow = s.follow;
        biasOut = fastTanh(asym);
        norm = 1.0f / fastTanh(drive);
    }
    void clear() {
        res.reset();
        pulseLeft = chokeLeft = 0;
        toneLp.y = toneLp2.y = slowLp.y = 0.0f;
        dc = DcBlock{};
        amp = 0.0f;
    }
    // How loud it still rings, as a fraction of the strike.
    float ring() const { return amp > 0.0f ? std::sqrt(res.x * res.x + res.y * res.y) / amp : 0.0f; }

    inline float step(float hz, float r) {
        if (chokeLeft > 0) {
            --chokeLeft;
            res.x *= choke;
            res.y *= choke;
            comp *= choke;
        }
        float in = 0.0f, pulse = 0.0f;
        if (pulseLeft > 0) {
            --pulseLeft;
            pulse = pulseIn;
            in = pulseIn * comp;
            // (the jump holds while the pulse is high, then lets go)
        } else {
            jumpEnv *= jumpMul;
        }
        sighEnv *= sighMul;
        const float now = hz * (1.0f + jump * jumpEnv) * (1.0f - sigh * (1.0f - sighEnv));
        res.f = circleCoeff(kTwoPi * std::min(now, rate * 0.3f) / rate);
        res.r = r;
        const float y = res.step(in);
        // The pulse through the TONE low-pass (and the op-amp's own roll-
        // off, so its edges rise, never step), less what a slower one
        // keeps: the click, both of the pulse's edges.
        // It leaks to the output, past the drive (the circuit has no clipper:
        // the drive stands for the mixer and what a producer puts after it).
        const float c1 = toneLp2.step(toneLp.step(pulse)), c2 = slowLp.step(c1);
        const float click = 3.2f * clickGain * (c1 - c2);
        const float v = y;
        // (biased, the clipper squares off one half of the wave sooner
        // than the other: the 2nd harmonic, and a DC the blocker takes away)
        if (follow) {
            // (up to twice the drive as the ring falls to a half: the tail
            // stays buzzy and still falls away)
            // The level then follows the ring (to the 0.7th power) after the
            // clip: a clip this hard would otherwise flatten the decay into
            // a drone. The harmonics stay; the note still falls away.
            const float ringNow = clampf((std::fabs(res.x) + std::fabs(res.y)) / std::max(amp, 1e-6f), 1e-6f, 1.0f);
            const float d = drive * clampf(1.0f / ringNow, 1.0f, 2.0f);
            const float level = std::exp(0.7f * std::log(ringNow));
            return dc.step((fastTanh(d * v + asym) - biasOut) * norm) * level + click;
        }
        return dc.step((fastTanh(drive * v + asym) - biasOut) * norm) + click;
    }
};

// A band-limited square (PolyBLEP), for the 808's metal.
inline float blep(float t, float dt) {
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

// The six Schmitt-trigger oscillators every 808 metal sound shares.
struct Metal {
    static constexpr float kHz[6] = {205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f};
    float ph[6] = {}, dt[6] = {};
    int from = 0, to = 6;
    void set(float ratio, float rate, int first = 0, int last = 6) {
        from = first;
        to = last;
        for (int i = 0; i < 6; ++i) {
            dt[i] = std::min(0.45f, kHz[i] * ratio / rate);
            ph[i] = 0.13f * float(i); // the oscillators run free; they are never in step
        }
    }
    inline float step() {
        float s = 0.0f;
        for (int i = from; i < to; ++i) {
            float &p = ph[i];
            p += dt[i];
            if (p >= 1.0f)
                p -= 1.0f;
            float q = p + 0.5f;
            if (q >= 1.0f)
                q -= 1.0f;
            s += (p < 0.5f ? 1.0f : -1.0f) + blep(p, dt[i]) - blep(q, dt[i]);
        }
        return s;
    }
};

// A damped sine by rotation, for the timbales' and the bells' modes.
struct Mode {
    float y1 = 0.0f, y2 = 0.0f, c = 0.0f, g = 0.0f, w = 0.0f, r = 0.0f;
    void set(float hz, float a, float tau, float rate) {
        if (hz >= rate * 0.42f || a <= 0.0f) {
            y1 = y2 = c = g = w = r = 0.0f;
            return;
        }
        r = decayCoeff(tau, rate);
        w = kTwoPi * hz / rate;
        c = 2.0f * r * std::cos(w);
        g = r * r;
        y1 = a * std::sin(w) * r;
        y2 = 0.0f;
    }
    // Tuned by a factor while it rings (a head's tension rising and
    // falling under the stick).
    void retune(float k) { c = 2.0f * r * std::cos(w * k); }
    inline float step() {
        const float y = c * y1 - g * y2;
        y2 = y1;
        y1 = y;
        return y2;
    }
};

// One hit of either kit.
struct Voice {
    enum Kind : uint8_t {
        BassDrum, SnareDrum, Rimshot, HandClap, Hats, Cymbal, Cowbell, Clave, Maracas, Tom, Reverse, Dive,
        Timbale, Paila, Campana, Guira, Horn
    };
    static constexpr int kModes = 10;

    bool active = false;
    KitKind kit = DembowKit;
    Kind kind = BassDrum;
    int pad = Kick;
    int delay = 0;
    uint32_t serial = 0;
    float rate = 48000.0f;
    int t = 0, length = 0; // samples played, and how long it may last at most
    float gain = 1.0f, gl = 0.707f, gr = 0.707f, send = 0.1f;
    float gNow = 0.0f, gEase = 1.0f; // the gain heard, eased to gain on a re-strike
    float fade = 1.0f, fadeMul = 1.0f;
    float level = 0.0f;

    // The circuits and the bodies (each kind uses what it needs).
    Bd808 bd;
    float hz = 50.0f, hz2 = 0.0f, bdR = 1.0f;
    BridgedT t1, t2, t3;
    float bend = 0.0f, bendMul = 1.0f;
    Metal metal;
    Mode modes[kModes];
    int numModes = 0;
    Svf f1, f2, f3, f4, f5;
    float e1 = 0.0f, m1 = 1.0f, e2 = 0.0f, m2 = 1.0f, e3 = 0.0f, m3 = 1.0f;
    float a1 = 0.0f, a2 = 0.0f, a3 = 0.0f, a4 = 0.0f;
    float drive = 1.0f, norm = 1.0f;
    float ph[3] = {}, inc[3] = {};
    float scrape = 0.0f, scrapeRate = 0.0f, scrapeTo = 0.0f, scrapeLen = 1.0f;
    OnePoleLp lpL, lpR;
    DcBlock dcL, dcR;
    Rng rng, rng2;
    bool keep = false; // struck again on its own ringing circuit

    void release(float seconds) { fadeMul = std::min(fadeMul, decayCoeff(seconds, rate)); }

    // keepRing: the kick struck again on its own circuit (the machine has
    // one bass drum), the old ring drained by the new trigger rather than
    // left to fade under a second voice.
    void start(const HitSpec &s, float rate_, int delaySamples, uint32_t seed, bool keepRing = false) {
        keepRing = keepRing && active && (kind == BassDrum || kind == Tom) && delay == 0;
        keep = keepRing;
        rate = rate_;
        active = true;
        kit = s.kit;
        pad = s.pad;
        delay = delaySamples;
        serial = seed;
        t = 0;
        fade = 1.0f;
        fadeMul = 1.0f;
        level = 0.0f;
        numModes = 0;
        e1 = e2 = e3 = 0.0f;
        m1 = m2 = m3 = 1.0f;
        a1 = a2 = a3 = a4 = 0.0f;
        bend = 0.0f;
        bendMul = 1.0f;
        drive = 1.0f;
        norm = 1.0f;
        f1.reset();
        f2.reset();
        f3.reset();
        f4.reset();
        f5.reset();
        if (!keepRing) {
            t1.reset();
            bd.clear();
        }
        t2.reset();
        lpL.y = lpR.y = 0.0f;
        dcL = DcBlock{};
        dcR = DcBlock{};
        rng = Rng(0x808u + seed * 2654435761u);
        rng2 = Rng(0x1234u + seed * 2246822519u);
        const float vel = clampf(s.vel, 0.02f, 1.0f);
        gain = 0.05f + 0.95f * std::pow(vel, 1.45f);
        const float pan = s.kit == DembowKit ? startDembow(s, vel) : startDrill(s, vel);
        gain *= s.trim;
        if (!keepRing)
            gNow = gain;
        gEase = 1.0f - decayCoeff(0.002f, rate);
        const float p = clampf(pan, -0.85f, 0.85f);
        gl = std::sqrt(0.5f * (1.0f - p));
        gr = std::sqrt(0.5f * (1.0f + p));
    }

    // ---- the circuits, set up -------------------------------------------

    float scale(const HitSpec &s) const { return std::exp2(clampf(s.decay, -3.0f, 3.0f)); }
    float tuneRatio(const HitSpec &s) const { return std::exp2(clampf(s.semis, -24.0f, 24.0f) / 12.0f) * s.ratio; }

    void bassDrum(const HitSpec &s, float vel, float hzIn, float tau, Bd808::Shape sh, float level_) {
        kind = BassDrum;
        hz = hzIn * std::exp2(clampf(s.semis, -24.0f, 24.0f) / 12.0f);
        bdR = decayCoeff(tau * scale(s), rate);
        // The TONE knob, and an accent's harder pulse, brighten the click.
        sh.toneHz *= std::exp2(1.2f * clampf(s.tone, -1.0f, 1.0f)) * (0.7f + 0.5f * vel);
        bd.strike(1.0f, sh, rate);
        gain *= level_;
        length = int((tau * scale(s) * 7.0f + 0.05f) * rate);
    }

    // The 808 snare: two bridged-Ts, a touch of bend on the strike, and
    // snappy. Drill's is tuned up, tighter, clipped hard.
    void snareDrum(const HitSpec &s, float vel, bool drill) {
        kind = SnareDrum;
        const float rr = tuneRatio(s);
        const float tone = clampf(s.tone, -1.0f, 1.0f);
        hz = (drill ? 262.0f : 205.0f) * rr;
        hz2 = (drill ? 498.0f : 450.0f) * rr;
        t1.decay((drill ? 0.055f : 0.085f) * scale(s), rate);
        t2.decay((drill ? 0.032f : 0.05f) * scale(s), rate);
        // The tone knob crossfades the two resonators (as on the machine).
        const float lowAmt = 0.62f - 0.22f * tone, highAmt = 0.38f + 0.22f * tone;
        t1.x = lowAmt;
        t2.x = highAmt;
        bend = drill ? 0.22f : 0.15f;
        bendMul = decayCoeff(0.006f, rate);
        // Snappy: noise high-passed, through its own envelope.
        f1.set(drill ? 2400.0f : 1700.0f, 0.7f, rate);
        f2.set(drill ? 6200.0f : 4800.0f, 1.1f, rate);
        f4.set(drill ? 10500.0f : 9000.0f, 0.6f, rate); // the noise source's own roll-off
        e1 = drill ? 1.05f : 0.85f;
        m1 = decayCoeff((drill ? 0.075f : 0.12f) * scale(s), rate);
        // A crack in the 1–2 kHz the body leaves open: drill layers the
        // rim's, dembow a darker one.
        f3.set((drill ? 1667.0f : 1400.0f) * rr, 3.0f, rate);
        e2 = 1.0f;
        m2 = decayCoeff(drill ? 0.02f : 0.016f, rate);
        a1 = drill ? 4.5f : 2.0f;
        // and a struck ping there, after the clip, so the drive can't
        // squash it: the stick's crack on the head and rim.
        t3.reset();
        t3.tune((drill ? 1667.0f : 1400.0f) * rr, rate);
        t3.decay(0.015f, rate);
        t3.x = 0.5f * (0.6f + 0.4f * vel);
        drive = drill ? 2.6f + 1.4f * vel : 1.4f + 0.6f * vel;
        norm = 1.0f / fastTanh(drive);
        gain *= drill ? 0.62f : 0.58f;
        length = int(0.6f * scale(s) * rate);
    }

    void rimshot(const HitSpec &s, float level_) {
        kind = Rimshot;
        const float rr = tuneRatio(s);
        t1.tune(455.0f * rr, rate);
        t2.tune(1667.0f * rr, rate);
        t1.decay(0.011f * scale(s), rate);
        t2.decay(0.008f * scale(s), rate);
        t1.x = 0.6f;
        t2.x = 1.0f;
        f1.set(120.0f, 0.7f, rate);
        gain *= level_;
        length = int(0.15f * scale(s) * rate);
    }

    void handClap(const HitSpec &s, float bpHz, float tail, float level_) {
        kind = HandClap;
        f1.set(bpHz * tuneRatio(s), 1.6f, rate);
        f2.set(bpHz * tuneRatio(s) * 1.07f, 1.6f, rate);
        f3.set(bpHz * tuneRatio(s) * 0.94f, 1.6f, rate);
        m1 = decayCoeff(0.0045f, rate);                 // each burst's sawtooth
        m2 = decayCoeff(tail * scale(s), rate);         // the reverb envelope
        a1 = 0.0f;                                     // samples to the next burst
        a2 = 0.0f;                                     // bursts fired
        gain *= level_;
        length = int((0.05f + tail * scale(s) * 7.0f) * rate);
    }

    void hats(const HitSpec &s, float tau, float hpHz, float level_) {
        kind = Hats;
        const float tone = clampf(s.tone, -1.0f, 1.0f);
        metal.set(tuneRatio(s), rate);
        f1.set(3440.0f * tuneRatio(s), 3.2f, rate);
        f2.set(7100.0f * tuneRatio(s), 2.6f, rate);
        f3.set(hpHz * std::exp2(0.5f * tone), 0.7f, rate);
        e1 = 1.0f;
        m1 = decayCoeff(tau * scale(s), rate);
        gain *= level_;
        length = int((tau * scale(s) * 8.0f + 0.02f) * rate);
    }

    void cymbal(const HitSpec &s, float level_, bool reversed) {
        kind = reversed ? Reverse : Cymbal;
        metal.set(tuneRatio(s), rate);
        f1.set(3440.0f * tuneRatio(s), 2.0f, rate);
        f2.set(7100.0f * tuneRatio(s), 2.0f, rate);
        f3.set(9500.0f * tuneRatio(s), 0.7f, rate);
        f4.set(2600.0f * tuneRatio(s), 0.7f, rate); // the output's high-pass: no squares' fundamentals
        f5.set(2600.0f * tuneRatio(s), 0.7f, rate);
        lpL.set(13000.0f, rate); // the top band's roll-off
        const float sc = scale(s);
        e1 = e2 = e3 = 1.0f;
        m1 = decayCoeff(0.18f * sc, rate);
        m2 = decayCoeff(0.55f * sc, rate);
        m3 = decayCoeff(1.1f * sc, rate);
        if (reversed) {
            // A crash played backwards: its tail swells for a beat and stops
            // dead on the next one.
            a1 = s.beat * sc * rate; // samples of swell: a beat, at the song's tempo
            length = int(a1) + int(0.02f * rate);
        } else {
            length = int(1.1f * sc * 7.0f * rate);
        }
        gain *= level_;
    }

    void cowbell(const HitSpec &s, float level_) {
        kind = Cowbell;
        metal.set(tuneRatio(s), rate, 4, 6); // the 540 and the 800 alone
        f1.set(860.0f * tuneRatio(s), 1.3f, rate);
        f2.set(2640.0f * tuneRatio(s), 1.0f, rate);
        e1 = 0.75f;
        m1 = decayCoeff(0.012f, rate); // the fast first stage
        e2 = 0.25f;
        m2 = decayCoeff(0.22f * scale(s), rate);
        gain *= level_;
        length = int(1.6f * scale(s) * rate);
    }

    void clave(const HitSpec &s, float hzIn, float level_) {
        kind = Clave;
        t1.tune(hzIn * tuneRatio(s), rate);
        t1.decay(0.022f * scale(s), rate);
        t1.x = 1.0f;
        gain *= level_;
        length = int(0.2f * scale(s) * rate);
    }

    void maracas(const HitSpec &s, float level_) {
        kind = Maracas;
        f1.set(5200.0f * tuneRatio(s), 0.8f, rate);
        f2.set(std::min(11000.0f * tuneRatio(s), rate * 0.3f), 0.6f, rate);
        e1 = 0.0f;                             // the attack's rise
        m1 = decayCoeff(0.0015f, rate);
        e2 = 1.0f;
        m2 = decayCoeff(0.022f * scale(s), rate);
        gain *= level_;
        length = int(0.25f * scale(s) * rate);
    }

    // 808 toms (with their pink noise) and congas (without), bending down
    // onto the note.
    void tom(const HitSpec &s, float hzIn, float tau, float bendAmt, float noise, float level_) {
        kind = Tom;
        hz = hzIn * tuneRatio(s);
        t1.decay(tau * scale(s), rate);
        // (struck again while it rings, the trigger adds to what the
        // circuit holds, half of which the pulse drains)
        t1.x = keep ? 0.5f * t1.x + 1.0f : 1.0f;
        bend = bendAmt;
        bendMul = decayCoeff(0.018f, rate);
        a1 = noise;
        f1.set(1800.0f, 0.6f, rate);
        e1 = noise > 0.0f ? 1.0f : 0.0f;
        m1 = decayCoeff(0.05f * scale(s), rate);
        gain *= level_;
        length = int(tau * scale(s) * 7.0f * rate);
    }

    void dive(const HitSpec &s, float hzIn, float level_) {
        kind = Dive;
        hz = hzIn * std::exp2(clampf(s.semis, -24.0f, 24.0f) / 12.0f);
        bdR = decayCoeff(0.55f * scale(s), rate);
        Bd808::Shape sh;
        sh.jump = 0.3f;
        sh.sigh = 0.0f;
        sh.click = 0.15f;
        sh.drive = 3.2f;
        sh.asym = 0.18f;
        bd.strike(1.0f, sh, rate);
        bend = 1.0f;                       // an octave above, falling
        bendMul = decayCoeff(0.16f, rate); // most of the way in half a second
        gain *= level_;
        length = int(0.55f * scale(s) * 7.0f * rate);
    }

    // A timbal: the head's membrane modes (ideal ratios, the lowest air-
    // loaded flat) on a ringing steel shell, struck open in the head's
    // middle or as a rimshot (head and rim together: louder, the shell
    // crying out, a crack on top).
    void timbale(const HitSpec &s, float vel, float hzIn, bool rimshot, float pan) {
        kind = Timbale;
        const float sc = scale(s);
        const float rr = std::exp2(clampf(s.semis, -24.0f, 24.0f) / 12.0f);
        // A hand on the stick: a few cents and a little level from stroke to stroke.
        const float micro = std::exp2(4.0f * rng2.bipolar() / 1200.0f);
        hz = hzIn * rr * micro;
        static const float ratio[6] = {1.0f, 1.56f, 2.12f, 2.30f, 2.65f, 2.92f};
        static const float tau[6] = {0.32f, 0.2f, 0.16f, 0.14f, 0.11f, 0.09f};
        // Where the stick lands: the far edge of the pad nearer the rim,
        // where the higher modes speak.
        const float edge = clampf(s.sy, 0.0f, 1.0f);
        const float bright = 0.6f + 0.6f * edge + 0.3f * clampf(s.tone, -1.0f, 1.0f) + 0.4f * vel;
        static const float amp[6] = {1.0f, 0.75f, 0.5f, 0.42f, 0.3f, 0.22f};
        numModes = 0;
        for (int i = 0; i < 6; ++i) {
            const float a = amp[i] * (i == 0 ? 1.0f : std::min(1.4f, bright * (rimshot ? 1.3f : 1.0f)));
            modes[numModes++].set(hz * ratio[i], a, tau[i] * sc, rate);
        }
        // The shell's own ring: a thin steel cylinder, its bending modes high
        // and close, the same on every stroke.
        static const float shell[4] = {2870.0f, 3940.0f, 5310.0f, 6920.0f};
        const float shellAmt = rimshot ? 0.55f : 0.12f;
        const float shellScale = hzIn > 300.0f ? 1.09f : 1.0f; // the macho's smaller shell
        for (int i = 0; i < 4; ++i)
            modes[numModes++].set(shell[i] * shellScale, shellAmt * (1.0f - 0.18f * float(i)), (0.28f - 0.04f * float(i)) * sc, rate);
        // The head's tension rising under the stick, then letting go.
        bend = (rimshot ? 0.05f : 0.035f) * (0.5f + vel);
        bendMul = decayCoeff(0.03f, rate);
        // The stick's click, and a rimshot's crack.
        f1.set(rimshot ? 3200.0f : 4200.0f, rimshot ? 1.2f : 0.9f, rate);
        e1 = rimshot ? 1.3f : 0.5f;
        m1 = decayCoeff(rimshot ? 0.005f : 0.0025f, rate);
        gain *= rimshot ? 0.08f : 0.07f;
        a1 = pan;
        length = int(0.4f * sc * 7.0f * rate);
    }

    // The paila: the stick on a timbal's shell, the cáscara.
    void paila(const HitSpec &s, float vel) {
        kind = Paila;
        const float sc = scale(s), rr = tuneRatio(s);
        static const float shell[5] = {1480.0f, 2870.0f, 3940.0f, 5310.0f, 6920.0f};
        static const float amp[5] = {0.5f, 1.0f, 0.8f, 0.6f, 0.4f};
        numModes = 0;
        for (int i = 0; i < 5; ++i)
            modes[numModes++].set(shell[i] * rr, amp[i] * (0.7f + 0.4f * vel), (0.09f - 0.01f * float(i)) * sc, rate);
        f1.set(5200.0f, 0.9f, rate);
        e1 = 0.8f;
        m1 = decayCoeff(0.002f, rate);
        gain *= 0.32f;
        length = int(0.6f * sc * rate);
    }

    // A mambo bell held in the hand: a thin steel box's modes, its mouth
    // (the pad's far edge) brighter and clankier than its body.
    void campana(const HitSpec &s, float vel, float hzIn) {
        kind = Campana;
        const float sc = scale(s);
        hz = hzIn * std::exp2(clampf(s.semis, -24.0f, 24.0f) / 12.0f);
        static const float ratio[6] = {1.0f, 1.49f, 2.08f, 2.67f, 3.59f, 4.43f};
        static const float amp[6] = {1.0f, 0.62f, 0.55f, 0.38f, 0.3f, 0.2f};
        const float mouth = clampf(s.sy, 0.0f, 1.0f);
        numModes = 0;
        for (int i = 0; i < 6; ++i)
            modes[numModes++].set(hz * ratio[i], amp[i] * (i == 0 ? 1.0f : 0.6f + 0.7f * mouth + 0.3f * vel),
                                  (0.2f - 0.022f * float(i)) * sc, rate);
        f1.set(3800.0f, 1.0f, rate);
        e1 = 0.6f;
        m1 = decayCoeff(0.002f, rate);
        gain *= 0.3f;
        length = int(0.25f * sc * 7.0f * rate);
    }

    // The güira: the comb's tines catching and letting go of the burrs,
    // each a tiny impulse ringing the shell's thin metal; a short stroke is
    // a quick "tk", a long one a down-scrape that speeds up as the arm
    // swings and fades as the comb runs out of cylinder.
    void guira(const HitSpec &s, float vel, bool longStroke) {
        kind = Guira;
        const float sc = scale(s);
        const float rr = tuneRatio(s);
        const float jitter = 1.0f + 0.08f * rng2.bipolar(); // played by a hand
        scrapeLen = (longStroke ? 0.2f : 0.05f) * sc * jitter * rate;
        scrapeRate = (longStroke ? 900.0f : 1700.0f) / rate;
        scrapeTo = (longStroke ? 2300.0f : 2100.0f) / rate;
        scrape = 0.0f;
        // The cylinder's ring: thin metal, damped by the hand holding it.
        f1.set(3150.0f * rr, 9.0f, rate);
        f2.set(4650.0f * rr, 10.0f, rate);
        f3.set(6300.0f * rr, 10.0f, rate);
        f4.set(8400.0f * rr, 9.0f, rate);
        f5.set(2400.0f * rr, 0.7f, rate); // the tines' own scratch, high-passed
        a1 = 0.5f + 0.5f * vel;           // how hard the comb bites
        a2 = longStroke ? 1.0f : 0.0f;
        gain *= longStroke ? 0.16f : 0.26f;
        length = int(scrapeLen + 0.05f * rate);
    }

    // The air horn: three reed-driven horns tuned to a major triad, each a
    // band-limited pulse of air, flattened as the diaphragm first opens and
    // settling into pitch, through the bells' formant.
    void horn(const HitSpec &s, float hzIn) {
        kind = Horn;
        const float rr = std::exp2(clampf(s.semis, -24.0f, 24.0f) / 12.0f);
        static const float chord[3] = {1.0f, 1.2599f, 1.4983f};
        for (int i = 0; i < 3; ++i) {
            inc[i] = hzIn * rr * chord[i] * (1.0f + 0.004f * float(i - 1)) / rate;
            ph[i] = 0.31f * float(i);
        }
        hz = hzIn * rr;
        bend = -0.06f; // a semitone flat as the air first gets through
        bendMul = decayCoeff(0.04f, rate);
        f1.set(1350.0f * std::exp2(0.5f * clampf(s.tone, -1.0f, 1.0f)), 1.3f, rate);
        f2.set(4200.0f, 0.7f, rate);
        a1 = 0.55f * scale(s) * rate; // samples it blows
        e1 = 0.0f;
        m1 = 1.0f - decayCoeff(0.012f, rate); // its rise
        m2 = decayCoeff(0.06f, rate);         // and its fall
        drive = 2.2f;
        norm = 1.0f / fastTanh(drive);
        gain *= 0.5f;
        length = int(a1 + 0.5f * rate);
    }

    // ---- the kits --------------------------------------------------------

    float startDembow(const HitSpec &s, float vel) {
        switch (s.pad) {
        case Kick: {
            // Deep and round, short enough for a kick on every beat: the
            // 808's bass drum, tuned low, its click harder.
            Bd808::Shape sh;
            sh.jump = 0.85f;
            sh.jumpTau = 0.004f;
            sh.sigh = 0.025f;
            sh.sighTau = 0.25f;
            sh.toneHz = 5000.0f;
            sh.click = 1.0f; // a four-on-the-floor kick has to cut through

            sh.drive = 1.7f + 0.5f * vel;
            sh.asym = 0.12f;
            bassDrum(s, vel, s.kickHz, 0.18f, sh, 0.82f);
            send = 0.05f;
            return 0.0f;
        }
        case Snare: snareDrum(s, vel, false); send = 0.18f; return 0.04f;
        case Clap: handClap(s, 1050.0f, 0.075f, 0.95f); send = 0.22f; return 0.0f;
        case Hat: guira(s, vel, false); send = 0.1f; return 0.28f;
        case Rim: rimshot(s, 0.62f); send = 0.14f; return -0.06f;
        case Shaker: guira(s, vel, true); send = 0.12f; return 0.28f;
        case Open: hats(s, 0.24f, 6200.0f, 0.36f); send = 0.12f; return -0.22f;
        case TomLo: timbale(s, vel, s.tomHz[0] * s.ratio, false, -0.35f); send = 0.12f; return -0.35f;
        case TomMid: timbale(s, vel, s.tomHz[1] * s.ratio, false, 0.35f); send = 0.12f; return 0.35f;
        case TomHi: timbale(s, vel, s.tomHz[1] * s.ratio, true, 0.35f); send = 0.14f; return 0.35f;
        case Perc: paila(s, vel); send = 0.16f; return 0.42f;
        case Crash: cymbal(s, 0.3f, false); send = 0.2f; return -0.3f;
        case Ride: campana(s, vel, s.bellHz * s.ratio); send = 0.15f; return -0.4f;
        case Bell: cowbell(s, 0.42f); send = 0.12f; return 0.2f;
        case Zap: default: horn(s, s.hornHz * s.ratio); send = 0.25f; return 0.0f;
        }
    }

    float startDrill(const HitSpec &s, float vel) {
        switch (s.pad) {
        case Kick: {
            // The 808's bass drum, decayed short: a punch the 808 pad's
            // long note can slide out of.
            Bd808::Shape sh;
            sh.jump = 1.8f;
            sh.jumpTau = 0.012f; // a real sweep down, from near 150 Hz
            sh.sigh = 0.02f;
            sh.sighTau = 0.1f;
            sh.toneHz = 5000.0f;
            sh.click = 0.9f;
            sh.drive = 2.6f + 0.8f * vel;
            sh.asym = 0.16f;
            bassDrum(s, vel, s.kickHz, 0.07f, sh, 0.85f);
            send = 0.04f;
            return 0.0f;
        }
        case Snare: snareDrum(s, vel, true); send = 0.24f; return 0.0f;
        case Clap: handClap(s, 1350.0f, 0.11f, 0.85f); send = 0.3f; return 0.0f;
        case Hat: hats(s, 0.019f, 7800.0f, 0.42f); send = 0.06f; return 0.18f;
        case Rim: rimshot(s, 0.6f); send = 0.2f; return -0.2f;
        case Shaker: maracas(s, 0.5f); send = 0.1f; return 0.32f;
        case Open: hats(s, 0.3f, 7000.0f, 0.34f); send = 0.12f; return 0.18f;
        case TomLo: tom(s, s.tomHz[0] * s.ratio, 0.16f, 0.12f, 0.0f, 0.62f); send = 0.2f; return -0.38f;
        case TomMid: tom(s, s.tomHz[1] * s.ratio, 0.13f, 0.12f, 0.0f, 0.58f); send = 0.2f; return 0.05f;
        case TomHi: tom(s, s.tomHz[2] * s.ratio, 0.1f, 0.12f, 0.0f, 0.54f); send = 0.2f; return 0.4f;
        case Perc: clave(s, 2500.0f, 0.5f); send = 0.2f; return -0.3f;
        case Crash: cymbal(s, 0.3f, false); send = 0.22f; return 0.25f;
        case Ride: cymbal(s, 0.3f, true); send = 0.2f; return -0.2f;
        case Bell: cowbell(s, 0.42f); send = 0.14f; return 0.3f;
        case Zap: default: dive(s, s.kickHz * s.ratio, 0.7f); send = 0.06f; return 0.0f;
        }
    }

    // ---- the circuits, run ----------------------------------------------

    inline void step(float &L, float &R) {
        switch (kind) {
        case BassDrum: {
            const float y = bd.step(hz, bdR);
            L = R = y;
            return;
        }
        case Dive: {
            bend *= bendMul;
            const float y = bd.step(hz * (1.0f + bend), bdR);
            L = R = y;
            return;
        }
        case SnareDrum: {
            bend *= bendMul;
            t1.tune(hz * (1.0f + bend), rate);
            t2.tune(hz2 * (1.0f + bend), rate);
            const float body = t1.step(0.0f) + t2.step(0.0f);
            e1 *= m1;
            const float n = f4.step(rng.bipolar()).low;
            const float hp = f1.step(n).high;
            const float snappy = (hp + 0.6f * f2.step(n).band) * e1;
            float crack = 0.0f;
            if (e2 > 1e-5f) {
                e2 *= m2;
                const float c = f3.step(n).band;
                crack = a1 * std::max(0.0f, c) * e2;
            }
            const float y = fastTanh(drive * (body + 0.55f * snappy + crack)) * norm + t3.step(0.0f);
            L = R = y;
            return;
        }
        case Rimshot: {
            const float v = t1.step(0.0f) + t2.step(0.0f);
            // The swing VCA passes one half of the wave and squashes the other.
            const float clipped = v > 0.0f ? v : 0.15f * v;
            const float y = 1.6f * f1.step(clipped).high;
            L = R = y;
            return;
        }
        case HandClap: {
            // Three bursts ten milliseconds apart, a fourth just after,
            // then the reverb.
            if (a2 < 4.0f) {
                a1 -= 1.0f;
                if (a1 <= 0.0f) {
                    e1 = a2 < 3.0f ? 1.0f : 0.8f;
                    a2 += 1.0f;
                    a1 = (a2 < 3.0f ? 0.0102f : 0.0081f) * rate;
                    if (a2 >= 4.0f)
                        e2 = 0.55f;
                }
            }
            e1 *= m1;
            e2 *= m2;
            const float nl = rng.bipolar(), nr = rng2.bipolar();
            // The bursts are one noise, in the middle; the reverb's tail is
            // a noise of its own in each ear.
            const float burst = e1 * f1.step(nl).band;
            L = 2.4f * (burst + e2 * f3.step(nr).band);
            R = 2.4f * (burst + e2 * f2.step(rng.bipolar()).band);
            return;
        }
        case Hats: {
            const float m = metal.step();
            const float b = f1.step(m).band + 0.8f * f2.step(m).band;
            e1 *= m1;
            const float y = f3.step(b * e1).high * 0.6f;
            L = R = y;
            return;
        }
        case Cymbal:
        case Reverse: {
            const float m = metal.step();
            float lo = f1.step(m).band, mid = f2.step(m).band, hi = f3.step(m).high;
            float env1, env2, env3;
            if (kind == Reverse) {
                // The envelope, played backwards: from the far end of the
                // tail up to the strike.
                // The three bands' decays scaled to the swell's length, so
                // the top band starts 36 dB down and the lower ones further,
                // with a 20 ms fade-in so even that start is soft.
                const float left = std::max(0.0f, a1 - float(t));
                const float k = 1.0f / (a1 / (1.1f * 4.1f)); // per sample, per second of tau
                env1 = std::exp(-left * k / 0.18f);
                env2 = std::exp(-left * k / 0.55f);
                env3 = std::exp(-left * k / 1.1f);
                const float in = std::min(1.0f, float(t) / (0.02f * rate));
                env1 *= in;
                env2 *= in;
                env3 *= in;
                if (left <= 0.0f) {
                    e1 *= decayCoeff(0.004f, rate);
                    env1 = env2 = env3 = e1;
                }
            } else {
                e1 *= m1;
                e2 *= m2;
                e3 *= m3;
                env1 = e1;
                env2 = e2;
                env3 = e3;
            }
            const float y = f5.step(f4.step(0.35f * lo * env1 + 0.4f * mid * env2).high).high + 0.55f * lpL.step(hi) * env3;
            // The machine is mono; the room spreads it, a little more of the
            // high band to the right.
            L = y;
            R = y + 0.15f * hi * env3;
            return;
        }
        case Cowbell: {
            const float m = metal.step();
            e1 *= m1;
            e2 *= m2;
            const float y = (f1.step(m).band + 0.35f * f2.step(m).band) * (e1 + e2) * 0.9f;
            L = R = y;
            return;
        }
        case Clave: {
            const float y = t1.step(0.0f);
            L = R = y;
            return;
        }
        case Maracas: {
            e1 += (1.0f - e1) * (1.0f - m1);
            e2 *= m2;
            const float n = rng.bipolar();
            const float y = f2.step(f1.step(n).high).low * e1 * e2 * 1.6f;
            L = R = y;
            return;
        }
        case Tom: {
            bend *= bendMul;
            t1.tune(hz * (1.0f + bend), rate);
            float y = t1.step(0.0f);
            if (e1 > 1e-5f) {
                e1 *= m1;
                y += a1 * e1 * f1.step(rng.bipolar()).low;
            }
            L = R = y;
            return;
        }
        case Timbale:
        case Paila:
        case Campana: {
            float y = 0.0f;
            for (int i = 0; i < numModes; ++i)
                y += modes[i].step();
            if (kind == Timbale && bend > 1e-4f) {
                // The head's tension, up under the stick and letting go:
                // its six modes turn a touch faster for a few hundredths.
                bend *= bendMul;
                if ((t & 15) == 0)
                    for (int i = 0; i < 6; ++i)
                        modes[i].retune(1.0f + bend);
            }
            e1 *= m1;
            const float click = f1.step(rng.bipolar()).band * e1;
            const float v = y + click;
            L = R = v;
            return;
        }
        case Guira: {
            float imp = 0.0f;
            if (float(t) < scrapeLen) {
                // The stroke's speed: up as the arm swings, the catches
                // coming faster; the comb's bite swells and fades.
                const float x = float(t) / scrapeLen;
                const float speed = scrapeRate + (scrapeTo - scrapeRate) * x;
                scrape += speed * (0.6f + 0.8f * rng2.unit());
                if (scrape >= 1.0f) {
                    scrape -= 1.0f;
                    const float swell = a2 > 0.5f ? std::sin(kPi * std::sqrt(x)) : (1.0f - x) * (1.0f - x);
                    imp = a1 * swell * (0.4f + 0.6f * rng.unit()) * (rng.next() & 1u ? 1.0f : -1.0f);
                }
            }
            const float ring = f1.step(imp).band + 0.9f * f2.step(imp).band + 0.8f * f3.step(imp).band +
                               0.6f * f4.step(imp).band;
            const float scratch = f5.step(imp).high;
            const float y = 3.0f * ring + 0.5f * scratch;
            // Held in one hand, scraped by the other: a little wider than a point.
            L = y;
            R = 0.85f * y + 0.15f * ring;
            return;
        }
        case Horn: {
            bend *= bendMul;
            if (float(t) < a1)
                e1 += (1.0f - e1) * m1;
            else
                e1 *= m2;
            float s = 0.0f;
            for (int i = 0; i < 3; ++i) {
                const float d = inc[i] * (1.0f + bend);
                ph[i] += d;
                if (ph[i] >= 1.0f)
                    ph[i] -= 1.0f;
                // The reed lets a puff through a third of each cycle: a
                // band-limited pulse (two saws, one shifted).
                float q = ph[i] + 0.33f;
                if (q >= 1.0f)
                    q -= 1.0f;
                s += (ph[i] - blep(ph[i], d)) - (q - blep(q, d));
            }
            const float voiced = f1.step(s).band * 1.6f + 0.35f * s;
            const float y = fastTanh(drive * f2.step(voiced).low * e1) * norm;
            L = R = y;
            return;
        }
        }
        L = R = 0.0f;
    }

    void render(float *l, float *r, float *room, int n) {
        int from = 0;
        if (delay > 0) {
            if (delay >= n) {
                delay -= n;
                return;
            }
            from = delay;
            delay = 0;
        }
        float peak = 0.0f;
        for (int i = from; i < n; ++i) {
            float L, R;
            step(L, R);
            fade *= fadeMul;
            gNow += (gain - gNow) * gEase;
            const float g = gNow * fade;
            const float yl = L * g * gl * 1.41421356f, yr = R * g * gr * 1.41421356f;
            l[i] += yl;
            r[i] += yr;
            room[i] += send * 0.5f * (yl + yr);
            peak = std::max(peak, std::max(std::fabs(yl), std::fabs(yr)));
            ++t;
        }
        level = std::max(level * 0.8f, peak);
        if (t > length || fade < 1e-4f || (t > int(0.03f * rate) && peak < 2e-6f && quiet()))
            active = false;
    }

    // Whether nothing it holds will sound again (a scrape mid-stroke, a
    // horn still blowing or a swell still rising will).
    bool quiet() const {
        if (kind == Guira)
            return float(t) >= scrapeLen;
        if (kind == Horn || kind == Reverse)
            return float(t) >= a1;
        return true;
    }
};

// The voices of the two kits, and how many of one drum ring at once.
class Ensemble {
public:
    static constexpr int kVoices = 24;

    void init(float rate) {
        m_rate = rate;
        silence();
    }

    void strike(const HitSpec &s, int delaySamples) {
        // Drill's closed hat chokes its open one, as on the 808. (Dembow's
        // güira is in a hand, not on a pedal.)
        if (s.kit == DrillKit && s.pad == Hat)
            for (auto &v : m_voices)
                if (v.active && v.pad == Open && v.kit == s.kit)
                    v.release(0.008f);
        // A kick cuts the dive, as one 808 channel would.
        if (s.kit == DrillKit && (s.pad == Kick || s.pad == Zap))
            for (auto &v : m_voices)
                if (v.active && v.kit == DrillKit && (v.pad == Kick || v.pad == Zap) && v.pad != s.pad)
                    v.release(0.01f);
        // One circuit for the kick and for each of the 808's congas: struck
        // again, it is the same circuit struck again.
        const bool circuit = s.pad == Kick || (s.kit == DrillKit && (s.pad == TomLo || s.pad == TomMid || s.pad == TomHi));
        if (circuit && delaySamples == 0)
            for (auto &v : m_voices)
                if (v.active && v.kit == s.kit && v.pad == s.pad && v.fadeMul >= 1.0f) {
                    v.start(s, m_rate, 0, ++m_serial, true);
                    return;
                }
        const int most = polyphony(s.pad);
        int count = 0;
        Voice *oldest = nullptr;
        for (auto &v : m_voices)
            if (v.active && v.pad == s.pad && v.kit == s.kit && v.fadeMul >= 1.0f) {
                ++count;
                if (!oldest || v.serial < oldest->serial)
                    oldest = &v;
            }
        if (oldest && count >= most)
            oldest->release(0.006f);
        Voice *slot = nullptr;
        for (auto &v : m_voices)
            if (!v.active) {
                slot = &v;
                break;
            }
        if (!slot) {
            slot = &m_voices[0];
            for (auto &v : m_voices)
                if (v.level < slot->level)
                    slot = &v;
        }
        slot->start(s, m_rate, delaySamples, ++m_serial);
    }

    // Adds the kits' sound to l and r, and their room's share to room.
    void render(float *l, float *r, float *room, int n) {
        for (auto &v : m_voices)
            if (v.active)
                v.render(l, r, room, n);
    }

    int voices() const {
        int c = 0;
        for (const auto &v : m_voices)
            c += v.active ? 1 : 0;
        return c;
    }
    bool active() const { return voices() > 0; }
    void silence() {
        for (auto &v : m_voices)
            v.active = false;
    }
    void mute(float seconds) {
        for (auto &v : m_voices)
            if (v.active)
                v.release(seconds);
    }
    const Voice *voice(int i) const { return &m_voices[std::clamp(i, 0, kVoices - 1)]; }

private:
    static int polyphony(int pad) {
        // One kick, one hat, one 808 channel each: the machine's way. The
        // cymbals and the hand percussion can ring over themselves.
        if (pad == Kick || pad == Hat || pad == Open || pad == Zap || pad == Shaker)
            return 1;
        if (pad == Crash || pad == TomLo || pad == TomMid || pad == TomHi)
            return 3;
        return 2;
    }

    float m_rate = 48000.0f;
    uint32_t m_serial = 0;
    Voice m_voices[kVoices];
};

// The 808 pad of the two kits: the bass drum's circuit held as a bass.
// Dembow's is struck afresh on every note, short and round under the
// tresillo. Drill's slides: a note played while the last still rings is
// not struck at all; the ringing resonator is retuned (Sub808 glides its
// degree), so the tail goes on, falling and rising between notes, the way
// a drill producer's slid 808 sample does. Held, it rings long; let go, it
// dies in a tenth of a second.
struct Bass808 {
    Bd808 bd;
    float lastHz = 0.0f;
    float rate = 48000.0f;
    float g = 0.0f; // the level, eased so a slide played softer never steps

    void strike(KitKind kit, float vel, float toneEdit, float rate_) {
        rate = rate_;
        Bd808::Shape sh;
        const float tone = clampf(toneEdit, -1.0f, 1.0f);
        if (kit == DrillKit) {
            sh.jump = 0.7f;
            sh.jumpTau = 0.003f;
            // (the sigh only in the attack: a held 808 is tuned to the key
            // by its sustained pitch)
            sh.sigh = 0.006f;
            sh.sighTau = 0.06f;
            sh.toneHz = 3000.0f * std::exp2(tone);
            sh.click = 0.3f;
            // Distorted, as drill drives it: the 2nd and 3rd harmonics
            // carry the note where a phone can't play its fundamental, and
            // the drive follows the ring down, so the tail stays buzzy.
            sh.drive = (4.5f + 1.5f * vel) * std::exp2(0.8f * tone);
            sh.asym = 0.55f;
            sh.follow = true;
        } else {
            sh.jump = 0.5f;
            sh.jumpTau = 0.003f;
            sh.sigh = 0.006f;
            sh.sighTau = 0.06f;
            sh.toneHz = 1800.0f * std::exp2(tone);
            sh.click = 0.2f;
            sh.drive = (2.4f + 0.6f * vel) * std::exp2(0.8f * tone);
            sh.asym = 0.25f;
        }
        bd.strike(1.0f, sh, rate);
    }

    // hz: where Sub808's glide has the note now (it moves block by block;
    // here it moves sample by sample, so a slide never steps).
    void render(KitKind kit, float hz, float vel, float decayEdit, float trim, int from, int n, float *l, float *r,
                float &env, bool &held, float &autoOff, bool &active, float &level) {
        const float scale = std::exp2(clampf(decayEdit, -3.0f, 3.0f));
        const float holdR = decayCoeff((kit == DrillKit ? 1.5f : 0.42f) * scale, rate);
        const float relR = decayCoeff(kit == DrillKit ? 0.1f : 0.07f, rate);
        const float gain = vel * (kit == DrillKit ? 0.5f : 0.58f) * trim;
        if (lastHz <= 0.0f) {
            lastHz = hz;
            g = gain;
        }
        const float ease = 1.0f - decayCoeff(0.006f, rate);
        const float span = float(std::max(1, n - from));
        float peak = 0.0f;
        for (int i = from; i < n; ++i) {
            if (autoOff > 0.0f) {
                autoOff -= 1.0f;
                if (autoOff <= 0.0f)
                    held = false;
            }
            const float now = lastHz + (hz - lastHz) * float(i - from + 1) / span;
            g += (gain - g) * ease;
            const float y = bd.step(now, held ? holdR : relR) * g;
            l[i] += y;
            r[i] += y;
            peak = std::max(peak, std::fabs(y));
        }
        lastHz = hz;
        env = bd.ring();
        level = std::max(level * 0.8f, peak);
        if (!held && env < 1e-4f && bd.pulseLeft == 0) {
            active = false;
            bd.clear();
            lastHz = 0.0f;
        }
    }
};

} // namespace tf::urbankits
