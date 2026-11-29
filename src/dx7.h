#pragma once

// A Yamaha DX7, six operators of phase-modulation FM, for tenfold:
//   - Chords "FM EP": ROM1A voice 11, E.PIANO 1 (algorithm 5), the FM
//     Rhodes of every 1980s ballad, with its 14:1 tine bell, its velocity-
//     to-modulation-index bark and the detuned carriers' slow chorus.
//   - Bass "FM": ROM1A voice 15, BASS 1 (algorithm 16), the punchy FM slap /
//     synth bass of the Lately / Solid Bass family: a hollow half-ratio
//     carrier under a 5:1 and a 9:1 clank that velocity drives into slap.
//
// It is not a generic FM synth patched to sound like one: it runs the DX7's
// own voice data through the DX7's own arithmetic, as reverse-engineered for
// MSFA / Dexed (Raph Levien's "Music Synthesizer for Android", measured
// against hardware) and for the chips by Ken Shirriff (see
// docs/fm-research.md):
//   envelopes   four rate/level stages in the log domain (0.75 dB a step of
//               output level), decays linear in dB, attacks that jump to
//               -40 dB at once then close on the target exponentially, a
//               release from wherever the envelope is (a struck-again key
//               climbs from its current level, never from zero)
//   scaling     key velocity through the DX7's 64-entry velocity table into
//               each operator's level (so velocity is modulation index on a
//               modulator), keyboard rate scaling (higher keys decay faster),
//               keyboard level scaling around a breakpoint
//   operators   the 32 algorithms' bus routing, self-feedback averaged over
//               the last two samples (the DX7's anti-hunting trick), ratio
//               coarse 0 = 0.5, the detune curve measured from a DX7 (about
//               a cent a step at A4, two at the bottom)
//   DAC         the output as the DX7 drives its DAC: a sign, an 11-bit
//               mantissa and a 2-bit exponent (the BA9221 12-bit DAC behind a
//               divide-by-1/2/4/8 scaler), so the quantisation grit rides on
//               the signal's level, then a 2-pole analogue output filter.
//
// Real-time safe: fixed-size state, no allocation, locks or I/O. One voice
// is six table-lookup sines a sample, the envelopes ticking every 16.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "dsp.h"

namespace tf::dx7 {

// --- the voice data (the DX7's own parameters, 0..99) ----------------------

struct OpData {
    uint8_t r[4];      // EG rates 1..4
    uint8_t l[4];      // EG levels 1..4
    uint8_t bp;        // level-scaling break point (0 = A-1, 39 = C3)
    uint8_t ld, rd;    // left / right depth
    uint8_t lc, rc;    // curves: 0 -LIN, 1 -EXP, 2 +EXP, 3 +LIN
    uint8_t krs;       // keyboard rate scaling 0..7
    uint8_t vel;       // key velocity sensitivity 0..7
    uint8_t out;       // output level 0..99
    uint8_t mode;      // 0 ratio, 1 fixed
    uint8_t coarse;    // 0 = 0.5, 1..31
    uint8_t fine;      // 0..99
    int8_t det;        // detune -7..+7
};

struct Patch {
    const char *name;
    int algorithm;     // 1..32
    int feedback;      // 0..7
    bool keySync;      // oscillator key sync
    int transpose;     // semitones from C3
    OpData op[6];      // OP1..OP6
    // Master tuning, in cents for every operator alike: the DX7's master
    // tune knob, set so the detuned carriers' beating centres on the note
    // instead of sitting under it (the strongest carrier is OP5, -7).
    // Every beat between operators (the chorus) depends only on their
    // differences, which it leaves alone.
    float centreCents = 0;
};

// The factory voices, converted from the ROM1A cartridge (the voice data
// as distributed in the dx7-patches collection; see docs/fm-research.md).
// Pitch EGs are all at 50 (flat) and the LFO depths at 0 in these three,
// so neither is modelled.
// Fields: rates, levels, bp, ld, rd, lc, rc, krs, vel, out, mode, coarse, fine, det.
inline const Patch &ePiano1() {
    // ROM1A 11, E.PIANO 1: algorithm 5, feedback 6, osc key sync off, transpose C3.
    // Three two-operator stacks: OP2 at 14:1 over OP1 (the tine's bell, its
    // modulator the most velocity-sensitive), OP4 over OP3 1:1 (the body's
    // bark), OP6 with feedback over OP5 1:1 (the warm low partials). OP1
    // (+3), OP3 (0) and OP5 (-7) are detuned against each other: the chorus.
    static const Patch p = {"E.PIANO 1", 5, 6, false, 0, {
        {{96, 25, 25, 67}, {99, 75, 0, 0}, 0, 0, 0, 0, 0, 3, 2, 99, 0, 1, 0, 3},   // OP1
        {{95, 50, 35, 78}, {99, 75, 0, 0}, 0, 0, 0, 0, 0, 3, 7, 58, 0, 14, 0, 0},  // OP2
        {{95, 20, 20, 50}, {99, 95, 0, 0}, 0, 0, 0, 0, 0, 3, 2, 99, 0, 1, 0, 0},   // OP3
        {{95, 29, 20, 50}, {99, 95, 0, 0}, 0, 0, 0, 0, 0, 3, 6, 89, 0, 1, 0, 0},   // OP4
        {{95, 20, 20, 50}, {99, 95, 0, 0}, 0, 0, 0, 0, 0, 3, 0, 99, 0, 1, 0, -7},  // OP5
        {{95, 29, 20, 50}, {99, 95, 0, 0}, 41, 0, 19, 0, 0, 3, 6, 79, 0, 1, 0, 7}, // OP6
    }, 4.0f};
    return p;
}

inline const Patch &bass1() {
    // ROM1A 15, BASS 1: algorithm 16, feedback 7, osc key sync on, transpose C2.
    // One carrier (OP1, ratio 0.5) under three modulators: OP2 at 0.5, the
    // body (about 2.4 rad of 1:1 modulation, falling a few dB a second), OP3
    // at 0.5 driven by OP4 at 5:1 (the clank: OP4's velocity sensitivity 5,
    // hit harder and the note slaps), and OP5 at 0.5 driven by the feedback
    // OP6 at 9:1, which the cartridge scales away (left depth 75 under C#4)
    // across the whole bass register: in the bass range its pop is silent,
    // on the DX7 as here.
    static const Patch p = {"BASS 1", 16, 7, true, -12, {
        {{95, 62, 17, 58}, {99, 95, 32, 0}, 36, 57, 14, 3, 0, 7, 0, 99, 0, 0, 0, 0}, // OP1
        {{99, 20, 0, 0}, {99, 0, 0, 0}, 41, 0, 0, 0, 0, 7, 0, 80, 0, 0, 0, 0},       // OP2
        {{88, 96, 32, 30}, {79, 65, 0, 0}, 0, 0, 0, 0, 0, 6, 3, 99, 0, 0, 0, 0},     // OP3
        {{90, 42, 7, 55}, {90, 30, 0, 0}, 0, 0, 0, 0, 0, 5, 5, 93, 0, 5, 0, 0},      // OP4
        {{99, 0, 0, 0}, {99, 0, 0, 0}, 52, 75, 0, 0, 0, 7, 3, 62, 0, 0, 0, 0},       // OP5
        {{94, 56, 24, 55}, {93, 28, 0, 0}, 0, 0, 0, 0, 0, 1, 7, 85, 0, 9, 0, 0},     // OP6
    }};
    return p;
}

// The 32 algorithms as MSFA encodes them, one byte per operator in the
// order the chip computes them, OP6 first: bits 0-1 the bus it writes (0 the
// output, 1 or 2 a modulation bus), bit 2 add to that bus rather than
// replace it, bits 4-5 the bus it reads as its modulation, 0xc0 the
// operator that feeds back on itself.
inline const uint8_t *algorithm(int a) {
    static const uint8_t algs[32][6] = {
        {0xc1, 0x11, 0x11, 0x14, 0x01, 0x14}, {0x01, 0x11, 0x11, 0x14, 0xc1, 0x14}, {0xc1, 0x11, 0x14, 0x01, 0x11, 0x14},
        {0xc1, 0x11, 0x94, 0x01, 0x11, 0x14}, {0xc1, 0x14, 0x01, 0x14, 0x01, 0x14}, {0xc1, 0x94, 0x01, 0x14, 0x01, 0x14},
        {0xc1, 0x11, 0x05, 0x14, 0x01, 0x14}, {0x01, 0x11, 0xc5, 0x14, 0x01, 0x14}, {0x01, 0x11, 0x05, 0x14, 0xc1, 0x14},
        {0x01, 0x05, 0x14, 0xc1, 0x11, 0x14}, {0xc1, 0x05, 0x14, 0x01, 0x11, 0x14}, {0x01, 0x05, 0x05, 0x14, 0xc1, 0x14},
        {0xc1, 0x05, 0x05, 0x14, 0x01, 0x14}, {0xc1, 0x05, 0x11, 0x14, 0x01, 0x14}, {0x01, 0x05, 0x11, 0x14, 0xc1, 0x14},
        {0xc1, 0x11, 0x02, 0x25, 0x05, 0x14}, {0x01, 0x11, 0x02, 0x25, 0xc5, 0x14}, {0x01, 0x11, 0x11, 0xc5, 0x05, 0x14},
        {0xc1, 0x14, 0x14, 0x01, 0x11, 0x14}, {0x01, 0x05, 0x14, 0xc1, 0x14, 0x14}, {0x01, 0x14, 0x14, 0xc1, 0x14, 0x14},
        {0xc1, 0x14, 0x14, 0x14, 0x01, 0x14}, {0xc1, 0x14, 0x14, 0x01, 0x14, 0x04}, {0xc1, 0x14, 0x14, 0x14, 0x04, 0x04},
        {0xc1, 0x14, 0x14, 0x04, 0x04, 0x04}, {0xc1, 0x05, 0x14, 0x01, 0x14, 0x04}, {0x01, 0x05, 0x14, 0xc1, 0x14, 0x04},
        {0x04, 0xc1, 0x11, 0x14, 0x01, 0x14}, {0xc1, 0x14, 0x01, 0x14, 0x04, 0x04}, {0x04, 0xc1, 0x11, 0x14, 0x04, 0x04},
        {0xc1, 0x14, 0x04, 0x04, 0x04, 0x04}, {0xc4, 0x04, 0x04, 0x04, 0x04, 0x04},
    };
    return algs[std::clamp(a, 1, 32) - 1];
}

inline bool isCarrier(int alg, int opIndex /* 0 = OP1 */) {
    return (algorithm(alg)[5 - opIndex] & 7) == 4;
}

// --- the DX7's tables and scalings (as MSFA measured them) ------------------

// Output level 0..99 onto the chip's 0..127 attenuation scale.
inline int scaleOutLevel(int ol) {
    static const int lut[20] = {0, 5, 9, 13, 17, 20, 23, 25, 27, 29, 31, 33, 35, 37, 39, 41, 42, 43, 45, 46};
    ol = std::clamp(ol, 0, 99);
    return ol >= 20 ? 28 + ol : lut[ol];
}

// Key velocity 0..127 into level microsteps (32 a step of 0.75 dB).
inline int scaleVelocity(int velocity, int sensitivity) {
    static const uint8_t data[64] = {
        0,   70,  86,  97,  106, 114, 121, 126, 132, 138, 142, 148, 152, 156, 160, 163, 166, 170, 173, 174, 178, 181,
        184, 186, 189, 190, 194, 196, 198, 200, 202, 205, 206, 209, 211, 214, 216, 218, 220, 222, 224, 225, 227, 229,
        230, 232, 233, 235, 237, 238, 240, 241, 242, 243, 244, 246, 246, 248, 249, 250, 251, 252, 253, 254};
    const int v = data[std::clamp(velocity, 0, 127) >> 1] - 239;
    return ((sensitivity * v + 7) >> 3) << 4;
}

// Keyboard rate scaling: up to 7 quarter-octaves of rate across the keys.
inline int scaleRate(int note, int sensitivity) {
    const int x = std::min(31, std::max(0, note / 3 - 7));
    return (sensitivity * x) >> 3;
}

inline int scaleCurve(int group, int depth, int curve) {
    static const uint8_t expData[33] = {0,  1,  2,  3,  4,  5,  6,   7,   8,   9,   11,  14,  16,  19,  23,  27, 33,
                                        39, 47, 56, 66, 80, 94, 110, 126, 142, 158, 174, 190, 206, 222, 238, 250};
    int s = (curve == 0 || curve == 3) ? (group * depth * 329) >> 12
                                       : (expData[std::min(group, 32)] * depth * 329) >> 15;
    return curve < 2 ? -s : s;
}

inline int scaleLevel(int note, const OpData &o) {
    const int offset = note - int(o.bp) - 17;
    return offset >= 0 ? scaleCurve((offset + 1) / 3, o.rd, o.rc) : scaleCurve(-(offset - 1) / 3, o.ld, o.lc);
}

// One sine cycle, linearly interpolated (the chip's log-sine and exp ROMs
// are 12 and 10 bits; this is finer than either, the grit is the DAC's).
struct SineTable {
    static constexpr int kSize = 4096;
    float t[kSize + 1];
    SineTable() {
        for (int i = 0; i <= kSize; ++i)
            t[i] = float(std::sin(2.0 * 3.14159265358979323846 * double(i) / kSize));
    }
};
inline const SineTable &sineTable() {
    static const SineTable s;
    return s;
}
inline float sinCycles(const float *t, float ph) {
    const float x = (ph - std::floor(ph)) * float(SineTable::kSize);
    const int i = std::min(int(x), SineTable::kSize - 1);
    const float f = x - float(i);
    return t[i] + f * (t[i + 1] - t[i]);
}

// --- the envelope generator -------------------------------------------------
//
// Levels are Q24 log2 units (a unit is 6.02 dB) as in MSFA; the gain an
// operator gets is 2^(level - 14). Rates follow the chip: qrate = rate*41/64
// plus the keyboard's rate scaling, an increment of (4 + qrate%4) <<
// (qrate/4), timed (as MSFA is) for 44.1 kHz blocks of 64 and rescaled to
// this rate and this tick.
struct Env {
    static constexpr int kTick = 16;
    int rates[4] = {}, levels[4] = {};
    int outlevel = 0, rateScaling = 0;
    int32_t level = 0, target = 0, inc = 0;
    int ix = 4;
    bool rising = false, down = false;
    float srScale = 44100.0f / 48000.0f * float(kTick) / 64.0f;

    void setRate(float rate) { srScale = 44100.0f / rate * float(kTick) / 64.0f; }
    void setup(const OpData &o, int ol, int rs) {
        for (int i = 0; i < 4; ++i) {
            rates[i] = o.r[i];
            levels[i] = o.l[i];
        }
        outlevel = ol;
        rateScaling = rs;
    }
    // A key goes down: stage 1 from wherever the level is now.
    void keyOn() {
        down = true;
        advance(0);
    }
    void keyOff() {
        if (down) {
            down = false;
            advance(3);
        }
    }
    void clear() {
        level = target = inc = 0;
        ix = 4;
        down = rising = false;
    }
    void advance(int i) {
        ix = i;
        if (ix >= 4)
            return;
        int actual = scaleOutLevel(levels[ix]) >> 1;
        actual = (actual << 6) + outlevel - 4256;
        actual = actual < 16 ? 16 : actual;
        target = actual << 16;
        rising = target > level;
        int q = (rates[ix] * 41) >> 6;
        q = std::min(q + rateScaling, 63);
        const int64_t raw = int64_t(4 + (q & 3)) << (2 + 6 + (q >> 2));
        inc = int32_t(std::max<int64_t>(1, int64_t(double(raw) * double(srScale))));
    }
    // One tick: advance the level, return the gain.
    float tick() {
        if (ix < 3 || (ix < 4 && !down)) {
            if (rising) {
                constexpr int32_t jump = 1716 << 16; // attacks start at about -40 dB at once
                if (level < jump)
                    level = jump;
                level += int32_t(((int64_t(17) << 24) - level) >> 24) * inc;
                if (level >= target) {
                    level = target;
                    advance(ix + 1);
                }
            } else {
                level -= inc;
                if (level <= target) {
                    level = target;
                    advance(ix + 1);
                }
            }
        }
        return gainOf(level);
    }
    static float gainOf(int32_t lv) { return std::exp2(float(lv) * (1.0f / 16777216.0f) - 14.0f); }
    // Done: released and fallen to its floor (or never started).
    // (Stage 4 held, or a key held on a zero sustain, at its floor.)
    bool finished() const { return ix >= 3 && level <= (16 << 16) + inc; }
};

// --- one DX7 voice ----------------------------------------------------------

class Voice {
public:
    void init(float rate, uint32_t seed) {
        m_rate = rate;
        m_tbl = sineTable().t;
        uint32_t s = seed * 2654435761u + 0x9E3779B9u;
        for (auto &o : m_op) {
            o.env.setRate(rate);
            s = s * 1664525u + 1013904223u;
            o.phase = float(s >> 8) * (1.0f / 16777216.0f);
            o.gain = o.dgain = 0;
            o.y1 = o.y2 = 0;
            o.env.clear();
        }
        m_tickLeft = 0;
        m_peak = 0;
    }

    // Everything silent at once (a voice handed to another chord).
    void clear() {
        for (auto &o : m_op) {
            o.env.clear();
            o.gain = o.dgain = 0;
            o.y1 = o.y2 = 0;
        }
        m_peak = 0;
        m_on = false;
    }

    // A key struck: the note it sounds (MIDI, may be fractional), velocity
    // 0..1 (the DX7's 1..127) and brilliance (see setBrilliance).
    void noteOn(const Patch &p, float midi, float vel01, float brilliance = 0.0f) {
        m_patch = &p;
        m_alg = algorithm(p.algorithm);
        m_fbScale = p.feedback > 0 ? std::exp2(-float(8 - p.feedback + 1)) : 0.0f;
        m_note = midi;
        const int key = std::clamp(int(std::lround(midi)), 0, 127);
        m_vel = std::clamp(int(std::lround(vel01 * 127.0f)), 1, 127);
        // (Quiet: every carrier 60 dB down or more. A DX7's voice rotation
        // hands a new key a voice that has finished; this one may be the
        // tail of a release, and is taken as finished from here.)
        const bool silent = !active() || carrierGain() < 1e-3f;
        for (int k = 0; k < 6; ++k) {
            const OpData &d = p.op[k];
            int ol = scaleOutLevel(d.out) + scaleLevel(key, d);
            m_mod[k] = !isCarrier(p.algorithm, k);
            ol = std::min(127, std::max(0, ol)) << 5;
            ol = std::max(0, ol + scaleVelocity(m_vel, d.vel));
            Op &o = m_op[k];
            // A voice that is silent starts its envelope from nothing, as a
            // fresh DX7 voice does; one still sounding climbs from where it
            // is, as the chip's envelopes always do (no click).
            if (silent) {
                o.env.clear();
                o.gain = o.dgain = 0;
            }
            o.env.setup(d, ol, scaleRate(key, d.krs));
            o.env.keyOn();
            // Oscillator key sync: the phase starts at zero. (A Key hands a
            // new note a voice that is silent or nearly; one re-struck
            // while it still sounds runs on, so the jump is never heard.)
            if (p.keySync && silent) {
                o.phase = 0;
                o.y1 = o.y2 = 0;
            }
        }
        setBrilliance(brilliance);
        if (silent)
            m_bri = m_briTo;
        setPitch(midi);
        m_on = true;
        m_tickLeft = 0;
    }

    // Brilliance -1..1: every modulator's output level up or down by as
    // much as 10 steps (7.5 dB, 2.4 times the index), as a player turning
    // the DX7's output levels would; live, smoothed over a few ticks.
    void setBrilliance(float b) { m_briTo = clampf(std::isfinite(b) ? b : 0.0f, -1.0f, 1.0f); }

    void keyOff() {
        if (!m_on)
            return;
        for (auto &o : m_op)
            o.env.keyOff();
        m_on = false;
    }

    // The sounding note, live (a glide or a bend), as the DX7's oscillators
    // take it: ratio, fine and the measured detune curve, in log2 Hz.
    void setPitch(float midi) {
        if (!m_patch)
            return;
        m_note = midi;
        const float base = std::log2(440.0f) + (midi - 69.0f) / 12.0f;
        const float tune = m_patch->centreCents / 1200.0f;
        for (int k = 0; k < 6; ++k) {
            const OpData &d = m_patch->op[k];
            float lf;
            if (d.mode == 0) {
                lf = base + tune + 0.0209f * std::exp(-0.396f * base) / 7.0f * base * float(d.det);
                lf += d.coarse == 0 ? -1.0f : std::log2(float(d.coarse));
                if (d.fine)
                    lf += std::log2(1.0f + 0.01f * float(d.fine));
            } else {
                lf = std::log2(10.0f) * (float(d.coarse & 3) + 0.01f * float(d.fine));
            }
            // (An operator over Nyquist folds back, as on the DX7.)
            const float inc = std::exp2(lf) / m_rate;
            m_op[k].inc = inc - std::floor(inc);
        }
    }

    // One sample, the carriers' sum (about ±1 at the loudest).
    inline float step() {
        if (--m_tickLeft < 0)
            tick();
        float bus1 = 0, bus2 = 0, out = 0;
        for (int j = 0; j < 6; ++j) {
            const uint8_t f = m_alg[j];
            Op &o = m_op[5 - j];
            o.gain += o.dgain;
            float y = 0;
            if (o.gain > kThresh || o.dgain > 0) {
                const int in = (f >> 4) & 3;
                float mod = in == 1 ? bus1 : in == 2 ? bus2 : 0.0f;
                if ((f & 0xc0) == 0xc0 && in == 0)
                    mod = (o.y1 + o.y2) * m_fbScale;
                y = sinCycles(m_tbl, o.phase + mod) * o.gain * o.mul;
            }
            if ((f & 0xc0) == 0xc0) {
                o.y2 = o.y1;
                o.y1 = y;
            }
            o.phase += o.inc;
            if (o.phase >= 1.0f)
                o.phase -= 1.0f;
            const int ob = f & 3;
            const bool add = f & 4;
            if (ob == 0)
                out += y;
            else if (ob == 1)
                bus1 = add ? bus1 + y : y;
            else
                bus2 = add ? bus2 + y : y;
        }
        const float x = out * kOut;
        m_peak = std::max(std::fabs(x), m_peak * m_peakFall);
        return x;
    }

    bool active() const {
        if (!m_patch)
            return false;
        for (int k = 0; k < 6; ++k)
            if (isCarrier(m_patch->algorithm, k) && (!m_op[k].env.finished() || m_op[k].gain > kThresh))
                return true;
        return false;
    }
    bool keyDown() const { return m_on; }
    float level() const { return m_peak; }
    // The carriers' summed gain now (what reaches the output, before kOut).
    float carrierGain() const {
        if (!m_patch)
            return 0;
        float g = 0;
        for (int k = 0; k < 6; ++k)
            if (isCarrier(m_patch->algorithm, k))
                g += m_op[k].gain;
        return g;
    }
    float note() const { return m_note; }
    // An operator's current gain (2^(level - 14)): for the tests.
    float opGain(int k) const { return m_op[std::clamp(k, 0, 5)].gain; }

    static constexpr float kOut = 0.25f;     // three carriers at full level stay near ±1.5
    static constexpr float kThresh = 6.7e-5f; // MSFA's 1120 in Q24: an operator this quiet is skipped

private:
    struct Op {
        float phase = 0, inc = 0;
        float gain = 0, dgain = 0;
        float mul = 1; // the brilliance, on a modulator
        float y1 = 0, y2 = 0;
        Env env;
    };

    void tick() {
        m_tickLeft = Env::kTick - 1;
        m_bri += (m_briTo - m_bri) * 0.15f;
        const float mul = std::exp2(1.25f * m_bri);
        for (int k = 0; k < 6; ++k)
            m_op[k].mul = m_mod[k] ? mul : 1.0f;
        for (auto &o : m_op) {
            const float to = o.env.tick();
            o.dgain = (to - o.gain) * (1.0f / float(Env::kTick));
        }
    }

    Op m_op[6];
    const Patch *m_patch = nullptr;
    const uint8_t *m_alg = algorithm(1);
    const float *m_tbl = sineTable().t;
    float m_rate = 48000.0f;
    float m_fbScale = 0;
    float m_bri = 0, m_briTo = 0;
    bool m_mod[6] = {};
    float m_note = 60;
    float m_peak = 0, m_peakFall = 0.9995f;
    int m_vel = 100;
    int m_tickLeft = 0;
    bool m_on = false;
};

// --- the DAC and the output stage ------------------------------------------
//
// The DX7 hands its DAC a 12-bit word (sign and 11 bits) and a 2-bit
// exponent that sets a scaler after it to 1, 1/2, 1/4 or 1/8: a tiny float.
// Loud passages step in 1/2048ths of full scale, a quiet tail in 1/16384ths:
// over the top 18 dB the grit rides the signal, about 66 dB under it, and
// below an eighth of full scale it is a floor 1/16384 fine (about -95 dBFS
// of noise, correlated with the note: the DX7's tails sound grainy, not
// hissy). No dither (there was none).
inline float dacQuantize(float x) {
    constexpr float kFull = 1.0f - 1.0f / 2048.0f;
    x = clampf(x, -kFull, kFull);
    const float a = std::fabs(x);
    const float step = a < 0.125f ? 1.0f / 16384.0f : a < 0.25f ? 1.0f / 8192.0f : a < 0.5f ? 1.0f / 4096.0f
                                                                                      : 1.0f / 2048.0f;
    return std::floor(x / step + 0.5f) * step;
}

// The output: DAC, then the analogue side (a 2-pole low-pass, the sample-
// and-hold's and reconstruction filter's roll-off, and a DC block).
struct OutputStage {
    Svf lp;
    DcBlock dc;
    float drive = 1.0f; // signal level that meets the DAC's full scale

    void init(float rate, float fullScale) {
        lp.set(std::min(12000.0f, rate * 0.45f), 0.62f, rate);
        lp.reset();
        dc = DcBlock{};
        drive = 1.0f / fullScale;
    }
    inline float step(float x) {
        const float q = dacQuantize(x * drive) / drive;
        return dc.step(lp.step(q).low);
    }
    void clear() {
        lp.reset();
        dc = DcBlock{};
    }
};

// The Chords page's bus: every FM EP note is summed (one DX7 has one DAC),
// then through the output stage.
struct EpRig {
    OutputStage l, r;
    float rate = 48000.0f;
    int idle = 1 << 30;

    void init(float rt) {
        rate = rt;
        l.init(rt, kFullScale);
        r.init(rt, kFullScale);
        idle = 1 << 30;
    }
    void clear() {
        l.clear();
        r.clear();
        idle = 1 << 30;
    }
    void process(const float *inL, const float *inR, float *outL, float *outR, int n) {
        float e = 0;
        for (int i = 0; i < n; ++i)
            e += std::fabs(inL[i]) + std::fabs(inR[i]);
        idle = e > 1e-9f ? 0 : idle + n;
        if (idle > int(0.25f * rate))
            return;
        for (int i = 0; i < n; ++i) {
            const float xl = std::isfinite(inL[i]) ? inL[i] : 0.0f;
            const float xr = std::isfinite(inR[i]) ? inR[i] : 0.0f;
            outL[i] += l.step(xl);
            outR[i] += r.step(xr);
        }
    }
    // (Headroom for a full chord played hard, as a DX7 has for its 16
    // voices: the DAC never clips, the grit still rides the level.)
    static constexpr float kFullScale = 2.5f;
};

// --- a key: the DX7's voice rotation for one note ----------------------------
//
// A DX7 in poly mode gives each key-on a fresh voice and lets the last one
// finish its release: a chord changed after a short gap keeps the old
// chord's tails under the new one, and a key-synced bass starts every note
// from phase zero and silence (its punch, identical every time) while the
// last note's release dies away beside it. Two voices a key do that; the
// one struck last is the one played (key-off, pitch, brilliance). Four
// voices a key cover a sixteenth-note line whose releases overlap; a voice
// that has finished costs nothing.
class Key {
public:
    static constexpr int kVoices = 4;
    void init(float rate, uint32_t seed) {
        for (int k = 0; k < kVoices; ++k)
            m_v[k].init(rate, seed + uint32_t(k) * 747796405u + 2891336453u * uint32_t(k != 0));
        m_cur = 0;
    }
    void noteOn(const Patch &p, float midi, float vel01, float brilliance) {
        if (m_v[m_cur].active()) {
            m_v[m_cur].keyOff();
            // The next voice that has finished, else the quietest.
            int best = -1;
            float quiet = 1e30f;
            for (int j = 1; j <= kVoices; ++j) {
                const int k = (m_cur + j) % kVoices;
                if (!m_v[k].active()) {
                    best = k;
                    break;
                }
                if (k != m_cur && m_v[k].carrierGain() < quiet) {
                    quiet = m_v[k].carrierGain();
                    best = k;
                }
            }
            m_cur = best;
        }
        m_v[m_cur].noteOn(p, midi, vel01, brilliance);
    }
    void keyOff() {
        for (auto &v : m_v)
            v.keyOff();
    }
    void setPitch(float midi) { m_v[m_cur].setPitch(midi); }
    void setBrilliance(float b) {
        for (auto &v : m_v)
            v.setBrilliance(b);
    }
    void clear() {
        for (auto &v : m_v)
            v.clear();
    }
    inline float step() {
        float x = m_v[m_cur].step();
        for (int k = 0; k < kVoices; ++k)
            if (k != m_cur && m_v[k].active())
                x += m_v[k].step();
        return x;
    }
    bool active() const {
        for (const auto &v : m_v)
            if (v.active())
                return true;
        return false;
    }
    bool keyDown() const { return m_v[m_cur].keyDown(); }
    float note() const { return m_v[m_cur].note(); }
    float level() const {
        float l = 0;
        for (const auto &v : m_v)
            l = std::max(l, v.level());
        return l;
    }
    const Voice &voice() const { return m_v[m_cur]; }

private:
    Voice m_v[kVoices];
    int m_cur = 0;
};

// --- the Bass page's DX7: one key, played as a bassist plays it -------------

class Bass {
public:
    void init(float rate, uint32_t seed) {
        m_rate = rate;
        m_key.init(rate, seed);
        m_out.init(rate, kFullScale);
        m_hz = 55.0f;
    }

    // The patch sounds an octave under its key (ratio 0.5) and the
    // cartridge transposes it down another (C2): the note it plays is
    // given, the DX7 key that plays it is worked out for the scalings.
    void pluck(float hz, float vel01, float brilliance) {
        m_hz = clampf(hz, 16.0f, 2000.0f);
        m_key.noteOn(bass1(), keyNote(m_hz), vel01, brilliance);
    }
    // Legato: the DX7 in mono, fingered: the pitch moves, the envelopes go on.
    void setPitch(float hz) {
        if (std::fabs(hz - m_hz) < 1e-4f * m_hz)
            return;
        m_hz = clampf(hz, 16.0f, 2000.0f);
        m_key.setPitch(keyNote(m_hz));
    }
    void setBrilliance(float b) { m_key.setBrilliance(b); }
    void keyOff() { m_key.keyOff(); }
    void silence() {
        m_key.clear();
        m_out.clear();
    }
    void render(float *buf, int n) {
        if (!m_key.active()) {
            for (int i = 0; i < n; ++i)
                buf[i] += m_out.step(0.0f);
            return;
        }
        for (int i = 0; i < n; ++i)
            buf[i] += m_out.step(m_key.step());
    }
    bool active() const { return m_key.active(); }
    bool keyDown() const { return m_key.keyDown(); }
    float level() const { return m_key.level(); }
    const Voice &voice() const { return m_key.voice(); }

    static constexpr float kFullScale = 1.6f;

private:
    // The note fed to the oscillators: an octave over the sounding pitch
    // (the carrier's 0.5); the transpose only says which key that is.
    static float keyNote(float hz) { return 69.0f + 12.0f * std::log2(hz / 440.0f) + 12.0f; }

    Key m_key;
    OutputStage m_out;
    float m_rate = 48000.0f, m_hz = 55.0f;
};

} // namespace tf::dx7
