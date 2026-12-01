// fm.h: tenfold's six-operator FM engine.
//
// Written in the clean room from docs/fm-cleanroom-spec.md alone (see
// docs/fm.md for the design, its choices and the clean-room statement).
// No emulator code and no Yamaha patch data went into it.
//
// The engine, top to bottom:
//   * Patch / Op: the voice program, in the panel's 0–99 units.
//   * Voice: six sine operators, one of 32 algorithms with its feedback
//     loop, six 4-rate/4-level envelopes on a dB scale, a pitch EG and an
//     LFO. It renders one control tick (≈ 6 kHz) at a time.
//   * Pool<N>: N voices, the allocation and the click-free steal, the
//     core-rate sum and the way down to the host rate: a 2× oversampled
//     core and a halfband decimator (clean), or the hardware's own 49,096 Hz
//     with no band-limiting, resampled (vintage).
//   * Output: the 16 kHz low-pass of the hardware's output stage.
//   * Key, EpRig, Bass: what the Chords and Bass pages play.
//
// Real-time safety: nothing here allocates, locks or does I/O after init().
// The sine table is built by init() (on the control thread).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>

namespace fm {

constexpr int kOps = 6;
constexpr float kHardwareRate = 49096.0f; // the OPS's sample rate [SH-5; SM p.16]
constexpr float kPi = 3.14159265358979f;

// ---------------------------------------------------------------------------
// The 32 algorithms, transcribed from the spec's table (§2.1). Op indices are
// 0-based here (OP1 = 0). mods[i] has bit j set when OP(j+1) modulates
// OP(i+1); carriers has bit i set when OP(i+1) goes to the output; the
// feedback loop runs from fbFrom's output into fbTo's phase.

struct Algorithm {
    uint8_t mods[kOps] = {};
    uint8_t carriers = 0;
    int8_t fbFrom = 5, fbTo = 5;
    int8_t nCarriers = 0;
};

// "ab ab …" edges (a modulates b), carrier digits, and "ft" (feedback from f into t).
constexpr Algorithm makeAlgorithm(const char *edges, const char *carriers, const char *fb) {
    Algorithm a{};
    for (const char *p = edges; *p; ++p) {
        if (*p == ' ')
            continue;
        const int src = p[0] - '1', dst = p[1] - '1';
        a.mods[dst] = uint8_t(a.mods[dst] | (1u << src));
        ++p;
    }
    for (const char *p = carriers; *p; ++p) {
        a.carriers = uint8_t(a.carriers | (1u << (*p - '1')));
        ++a.nCarriers;
    }
    a.fbFrom = int8_t(fb[0] - '1');
    a.fbTo = int8_t(fb[1] - '1');
    return a;
}

inline constexpr std::array<Algorithm, 32> kAlgorithms = {
    makeAlgorithm("21 65 54 43", "13", "66"),     //  1
    makeAlgorithm("21 65 54 43", "13", "22"),     //  2
    makeAlgorithm("32 21 65 54", "14", "66"),     //  3
    makeAlgorithm("32 21 65 54", "14", "46"),     //  4
    makeAlgorithm("21 43 65", "135", "66"),       //  5
    makeAlgorithm("21 43 65", "135", "56"),       //  6
    makeAlgorithm("21 43 53 65", "13", "66"),     //  7
    makeAlgorithm("21 43 53 65", "13", "44"),     //  8
    makeAlgorithm("21 43 53 65", "13", "22"),     //  9
    makeAlgorithm("32 21 54 64", "14", "33"),     // 10
    makeAlgorithm("32 21 54 64", "14", "66"),     // 11
    makeAlgorithm("21 43 53 63", "13", "22"),     // 12
    makeAlgorithm("21 43 53 63", "13", "66"),     // 13
    makeAlgorithm("21 43 54 64", "13", "66"),     // 14
    makeAlgorithm("21 43 54 64", "13", "22"),     // 15
    makeAlgorithm("21 31 51 43 65", "1", "66"),   // 16
    makeAlgorithm("21 31 51 43 65", "1", "22"),   // 17
    makeAlgorithm("21 31 41 54 65", "1", "33"),   // 18
    makeAlgorithm("32 21 64 65", "145", "66"),    // 19
    makeAlgorithm("31 32 54 64", "124", "33"),    // 20
    makeAlgorithm("31 32 64 65", "1245", "33"),   // 21
    makeAlgorithm("21 63 64 65", "1345", "66"),   // 22
    makeAlgorithm("32 64 65", "1245", "66"),      // 23
    makeAlgorithm("63 64 65", "12345", "66"),     // 24
    makeAlgorithm("64 65", "12345", "66"),        // 25
    makeAlgorithm("32 54 64", "124", "66"),       // 26
    makeAlgorithm("32 54 64", "124", "33"),       // 27
    makeAlgorithm("21 54 43", "136", "55"),       // 28
    makeAlgorithm("43 65", "1235", "66"),         // 29
    makeAlgorithm("54 43", "1236", "55"),         // 30
    makeAlgorithm("65", "12345", "66"),           // 31
    makeAlgorithm("", "123456", "66"),            // 32
};

// The table's own checks (§2.1): only a higher-numbered operator modulates,
// and the carrier counts match the die's COM field.
constexpr bool algorithmsWellFormed() {
    constexpr int carriers[32] = {2, 2, 2, 2, 3, 3, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1,
                                  1, 1, 3, 3, 4, 4, 4, 5, 5, 3, 3, 3, 4, 4, 5, 6};
    for (int a = 0; a < 32; ++a) {
        if (kAlgorithms[size_t(a)].nCarriers != carriers[a])
            return false;
        for (int i = 0; i < kOps; ++i)
            if (kAlgorithms[size_t(a)].mods[i] & ((2u << i) - 1u))
                return false;
    }
    return true;
}
static_assert(algorithmsWellFormed(), "the algorithm table");

// ---------------------------------------------------------------------------
// The voice program, in panel units (0–99 unless noted).

struct Op {
    uint8_t rate[4] = {99, 99, 99, 99};
    uint8_t level[4] = {99, 99, 99, 0};
    uint8_t outLevel = 0;
    uint8_t velSens = 0;    // 0–7
    uint8_t ampModSens = 0; // 0–3
    uint8_t rateScale = 0;  // 0–7
    uint8_t breakPoint = 39; // 0 = A-1 (MIDI 21) … 99 = C8 (MIDI 120); 39 = C3 (MIDI 60)
    uint8_t leftCurve = 0, rightCurve = 0; // 0 −LIN, 1 −EXP, 2 +EXP, 3 +LIN
    uint8_t leftDepth = 0, rightDepth = 0;
    bool fixed = false;
    uint8_t coarse = 1, fine = 0;
    int8_t detune = 0; // −7..+7
    // [ours] How many level steps full brilliance (+1) adds to this
    // operator (−1 takes as many away). The pages' tone gestures.
    int8_t brilliance = 0;
};

struct Patch {
    const char *name = "INIT";
    Op op[kOps];
    uint8_t algorithm = 1; // 1–32
    uint8_t feedback = 0;  // 0–7
    uint8_t pitchRate[4] = {99, 99, 99, 99};
    uint8_t pitchLevel[4] = {50, 50, 50, 50};
    uint8_t lfoSpeed = 35, lfoDelay = 0, lfoPmd = 0, lfoAmd = 0;
    uint8_t lfoWave = 0; // 0 triangle, 1 saw down, 2 saw up, 3 square, 4 sine, 5 sample & hold
    bool lfoSync = true;
    uint8_t pms = 0; // 0–7
    bool keySync = true;
    int8_t transpose = 0; // semitones
    uint8_t portamento = 0; // mono glide time, 0 = none, 99 slowest
    // [ours] Output character: run the operators at the hardware's
    // 49,096 Hz with no band-limiting (vintage), and/or quantise each
    // voice to the DAC's sign + 11-bit mantissa + 2-bit exponent.
    bool vintage = false;
    bool dac = false;
};

// The INIT voice (§9.1.1): algorithm 1, OP1 at 99, the others off.
inline Patch initVoice() {
    Patch p;
    p.op[0].outLevel = 99;
    return p;
}

// ---------------------------------------------------------------------------
// The laws of the spec, each a plain function so the tests can check them.

// Level (EG or output level) → attenuation in dB (§3.2) [ours].
inline float levelToAtt(float L) {
    L = std::clamp(L, 0.0f, 99.0f);
    return L >= 20.0f ? 0.75f * (99.0f - L) : 59.25f + (20.0f - L) * 1.8375f;
}
constexpr float kFloorDb = 96.0f; // the OPS's 16-doubling range: silence

// A falling segment's speed in dB/s at (effective) rate R (§3.3) [ours].
inline float fallSpeed(float R) { return (96.0f / 180.0f) * std::exp2(R / 6.0f); }
// [ours, changed] The attack's exponential approach in dB runs toward an
// offset 9 dB above full scale (the spec proposes 6). With 9 a rise is faster
// than a fall of the same rate over *every* distance, as the manual says
// (§3.1, test 9.2.3); with 6 the last dB or so under the top were slower.
constexpr float kAttackOffsetDb = 9.0f;
// The attack's time constant: a full 96 dB rise takes 0.22 × the full fall.
inline float riseTau(float R) {
    const float tAtt = 0.22f * 96.0f / fallSpeed(R);
    return tAtt / std::log((96.0f + kAttackOffsetDb) / kAttackOffsetDb);
}

// Keyboard rate scaling (§3.7) [ours]: rate steps added at a key.
inline float rateScaleOffset(int rs, int key) {
    const int k = std::min(key, 102) - 21;
    return float(rs) / 7.0f * 0.70f * float(std::max(0, k) / 3);
}

// Keyboard level scaling (§3.5) [ours]: dB of attenuation (negative = boost).
inline float levelScaleAtt(const Op &o, int key) {
    const int bp = int(o.breakPoint) + 21;
    if (key == bp)
        return 0.0f;
    const bool left = key < bp;
    const int curve = left ? o.leftCurve : o.rightCurve;
    const float depth = float(left ? o.leftDepth : o.rightDepth) / 99.0f;
    const float d = float(std::abs(key - bp)) / 12.0f;
    const bool exp = curve == 1 || curve == 2;
    float db = depth * 22.0f * (exp ? std::exp2(d) - 1.0f : d);
    db = std::min(db, kFloorDb);
    return curve >= 2 ? -db : db;
}

// Velocity (§3.6) [ours]: dB added to the level (≤ 0, or ≤ +4 at sensitivity 7).
inline float velocityDb(int sens, float vel) {
    if (sens <= 0)
        return 0.0f;
    const float v = std::clamp(vel, 1.0f / 127.0f, 1.0f);
    const float full = 40.0f * std::log10(v) + 4.0f;
    return sens >= 7 ? full : std::min(0.0f, float(sens) / 7.0f * full);
}

// Frequency (§1.3–1.5): ratio mode multiplier, fixed mode Hz.
inline float ratioOf(int coarse, int fine) {
    const float c = coarse <= 0 ? 0.5f : float(std::min(coarse, 31));
    return c * (1.0f + float(std::clamp(fine, 0, 99)) / 100.0f);
}
inline float fixedHzOf(int coarse, int fine) {
    static constexpr float base[4] = {1.0f, 10.0f, 100.0f, 1000.0f};
    return base[coarse & 3] * std::pow(10.0f, float(std::clamp(fine, 0, 99)) / 100.0f);
}
// Detune in cents at a key (§1.5) [ours].
inline float detuneCents(int detune, float key) {
    return float(std::clamp(detune, -7, 7)) * 0.25f * std::exp2(-(key - 60.0f) / 24.0f);
}

// Feedback depth β in radians (§4) [ours]: π/2 at level 7, halving per step.
inline float feedbackBeta(int fbl) { return fbl <= 0 ? 0.0f : 0.5f * kPi * std::exp2(float(std::min(fbl, 7) - 7)); }

// Pitch EG level → octaves (§5.1) [ours]: ±4 octaves at the ends, flatter
// round 50 (square law) so the levels near 50 are a few cents a step.
inline float pitchLevelOct(float L) {
    const float x = L <= 50.0f ? (L - 50.0f) / 50.0f : (L - 50.0f) / 49.0f;
    return 4.0f * x * std::fabs(x);
}
// Pitch EG time constant in seconds at rate R [ours, changed from the
// spec's constant speed]: each segment is an exponential approach to its
// level, as a plucked string's pitch settles. τ halves every 6 rate steps
// from 4.3 s at R = 0, so a full 8-octave sweep at R = 0 gets within a cent
// in ~40 s (the spec's anchor), R ≈ 30 settles a small drop in a few
// hundred ms, and R = 99 is a jump. (A constant speed in octaves would make
// every small drop near-instant at any rate.)
inline float pitchTau(float R) { return 4.3f * std::exp2(-R / 6.0f); }

// LFO (§5.2) [ours]: speed in Hz, delay in seconds, PMS and AMS factors.
inline float lfoHz(int speed) { return 0.06f * std::pow(50.0f / 0.06f, float(std::clamp(speed, 0, 99)) / 99.0f); }
inline float lfoDelaySeconds(int delay) {
    const float d = float(std::clamp(delay, 0, 99)) / 99.0f;
    return 3.0f * d * d;
}
inline float pmsFactor(int pms) {
    static constexpr float f[8] = {0.0f, 1.0f / 128, 1.0f / 64, 1.0f / 32, 1.0f / 16, 1.0f / 8, 1.0f / 4, 1.0f};
    return f[std::clamp(pms, 0, 7)];
}
inline float amsFactor(int ams) {
    static constexpr float f[4] = {0.0f, 0.10f, 0.35f, 1.0f};
    return f[std::clamp(ams, 0, 3)];
}

// ---------------------------------------------------------------------------
// The sine. A 4096-point table with linear interpolation: its worst error is
// 3e-7 of full scale (−130 dB), under the −100 dBFS of test 9.4.1.

struct SineTable {
    static constexpr int kBits = 12, kSize = 1 << kBits;
    float t[kSize + 1];
    SineTable() {
        for (int i = 0; i <= kSize; ++i)
            t[i] = float(std::sin(2.0 * 3.14159265358979323846 * double(i) / double(kSize)));
    }
};
inline const SineTable &sineTable() {
    static const SineTable table;
    return table;
}

// sin(2π(phase + mod)), the phase a 32-bit fraction of a cycle and the
// modulation in cycles (|mod| < 32). The modulation goes into the phase
// before the lookup: phase modulation [SH-4; P857].
inline float sine(const float *tab, uint32_t phase, float modCycles) {
    const uint32_t p = phase + (uint32_t(int32_t(modCycles * 67108864.0f)) << 6);
    const uint32_t i = p >> (32 - SineTable::kBits);
    const float f = float(p & ((1u << (32 - SineTable::kBits)) - 1u)) * (1.0f / float(1u << (32 - SineTable::kBits)));
    const float a = tab[i];
    return a + (tab[i + 1] - a) * f;
}

// A fast 2^x for the control rate (relative error < 2e-5 over |x| < 30).
inline float exp2Fast(float x) {
    x = std::clamp(x, -60.0f, 60.0f);
    const float fl = std::floor(x);
    const float f = x - fl;
    // A degree-5 fit of 2^f on [0, 1): the series, its last term raised so
    // that it reaches 2 at 1. (With the series' own last term it stopped
    // 8.5e-5 short there, 0.15 cents, and a sum that rounds to just under a
    // whole number of octaves on one compiler and onto it on another gave
    // two pitches.)
    const float p = 1.0f + f * (0.69314720f + f * (0.24022652f + f * (0.05550411f + f * (0.00961813f + f * 0.00150404f))));
    int32_t e;
    std::memcpy(&e, &p, 4);
    e += int32_t(fl) << 23;
    float r;
    std::memcpy(&r, &e, 4);
    return r;
}
// dB of attenuation → linear gain; 0 at or past the floor.
inline float attToGain(float db) { return db >= kFloorDb ? 0.0f : exp2Fast(db * (-1.0f / 6.0205999f)); }

// The DAC (§7.1) [SH-5]: sign + 11-bit mantissa, shifted 0–3 bits by the
// leading zeros. The step is 2^−11 of full scale from half scale up, and
// halves with each halving of the level down to 2^−14 under an eighth.
// [ours] Rounded to nearest (the hardware truncates, which only adds DC).
inline float dacQuantise(float x) {
    const float a = std::fabs(x);
    const float inv = a >= 0.5f ? 2048.0f : a >= 0.25f ? 4096.0f : a >= 0.125f ? 8192.0f : 16384.0f;
    const float s = x * inv;
    const float r = float(int32_t(s + (s >= 0.0f ? 0.5f : -0.5f)));
    return std::clamp(r / inv, -1.0f, 1.0f);
}

struct Rand {
    uint32_t s = 0x9E3779B9u;
    uint32_t next() {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }
    float unit() { return float(next() >> 8) * (1.0f / 16777216.0f); }
};

// ---------------------------------------------------------------------------
// The voice.

class Voice {
public:
    static constexpr int kMaxTick = 16;

    // The core's sample rate and the control tick, in core samples.
    void init(float coreRate, int tick, uint32_t seed) {
        m_rate = coreRate;
        m_tick = std::clamp(tick, 1, kMaxTick);
        m_dt = float(m_tick) / coreRate;
        m_rand.s = seed ? seed : 1u;
        reset();
        for (int i = 0; i < kOps; ++i)
            m_phase[i] = m_rand.next(); // free-running oscillators start anywhere
    }
    void reset() {
        m_active = m_keyDown = false;
        for (int i = 0; i < kOps; ++i) {
            m_gain[i] = m_dgain[i] = 0;
            m_att[i] = kFloorDb;
            m_stage[i] = 5;
        }
        m_fb0 = m_fb1 = 0;
        m_pegOct = 0;
        m_pegStage = 5;
        m_bri = m_briTarget = 0;
        m_lfoTime = 0;
    }

    bool active() const { return m_active; }
    bool keyDown() const { return m_keyDown; }
    float note() const { return m_note; }
    const Patch *patch() const { return m_patch; }
    // The loudest carrier's gain, a level for meters and for stealing.
    float level() const {
        float g = 0;
        for (int i = 0; i < kOps; ++i)
            if (m_alg.carriers & (1u << i))
                g = std::max(g, m_gain[i]);
        return g;
    }

    // A key strikes. retrigger: the voice is sounding the same note and
    // carries on from where its envelopes are (§6.4); otherwise it starts
    // fresh, from L4, its phases reset if the patch syncs them (§1.6).
    void noteOn(const Patch &p, float midi, float vel, float bri, bool retrigger) {
        const bool wasActive = m_active;
        m_patch = &p;
        m_alg = kAlgorithms[size_t(std::clamp(int(p.algorithm), 1, 32) - 1)];
        m_run = runFor(p.algorithm, p.dac);
        m_note = midi + float(p.transpose);
        m_vel = vel;
        m_key = int(std::lround(m_note));
        m_fbScale = feedbackBeta(p.feedback) / (2.0f * kPi) * 0.5f; // cycles, and the ½ of the average
        const float comp = 20.0f * std::log10(float(std::max<int>(1, m_alg.nCarriers)));
        for (int i = 0; i < kOps; ++i) {
            const Op &o = p.op[i];
            // Output level + keyboard scaling, never past level 99 (§3.4);
            // then velocity, which only sensitivity 7 takes past it (§3.6).
            float att = levelToAtt(o.outLevel) + (o.outLevel == 0 ? kFloorDb : 0.0f);
            att = std::max(0.0f, att + levelScaleAtt(o, m_key));
            att -= velocityDb(o.velSens, vel);
            if (m_alg.carriers & (1u << i))
                att += comp; // carrier compensation, exact 1/N (§2.2)
            m_static[i] = att;
            m_briWeight[i] = -0.75f * float(o.brilliance);
            const float dR = rateScaleOffset(o.rateScale, m_key);
            for (int s = 0; s < 4; ++s) {
                const float R = std::clamp(float(o.rate[s]) + dR, 0.0f, 99.0f);
                m_target[i][s] = levelToAtt(o.level[s]) + (o.level[s] == 0 ? 4.0f : 0.0f);
                m_fall[i][s] = fallSpeed(R) * m_dt;
                m_riseMul[i][s] = std::exp(-m_dt / riseTau(R));
            }
            m_ratio[i] = o.fixed ? fixedHzOf(o.coarse, o.fine) : ratioOf(o.coarse, o.fine);
            m_detune[i] = std::exp2(detuneCents(o.detune, m_note) / 1200.0f);
            if (!retrigger || !wasActive) {
                m_att[i] = m_target[i][3];
                m_gain[i] = 0;
                if (p.keySync)
                    m_phase[i] = 0;
            }
            m_stage[i] = 0;
        }
        if (!retrigger || !wasActive) {
            m_fb0 = m_fb1 = 0;
            m_pegOct = pitchLevelOct(p.pitchLevel[3]);
            m_bri = bri;
        }
        m_briTarget = bri;
        m_pegStage = 0;
        if (p.lfoSync || !wasActive) {
            m_lfoPhase = p.lfoSync ? 0.25f : m_rand.unit(); // sync restarts it at 90° [DX1 p.29]
            m_lfoTime = 0;
            m_sh = m_rand.unit() * 2.0f - 1.0f;
        }
        m_glideTo = m_note;
        m_glide = 0;
        m_keyDown = true;
        m_active = true;
    }
    void noteOff() {
        if (!m_active || !m_keyDown)
            return;
        m_keyDown = false;
        m_relTicks = 0;
        for (int i = 0; i < kOps; ++i)
            m_stage[i] = 4;
        m_pegStage = 4;
    }
    // The pitch moves, the envelopes go on (legato, bends, slides). glide
    // > 0: semitones per second toward it [ours: linear in pitch].
    void setPitch(float midi, float glide = 0) {
        const float n = midi + (m_patch ? float(m_patch->transpose) : 0.0f);
        m_glide = glide;
        if (glide <= 0)
            m_note = n;
        m_glideTo = n;
    }
    void setBrilliance(float b) { m_briTarget = std::clamp(b, -1.0f, 1.0f); }

    // Adds n ≤ kMaxTick core samples, one control tick of them. The pool
    // calls tick() first.
    void run(float *out, int n) { m_run(*this, out, n); }
    int tickLength() const { return m_tick; }

    // One control tick: the envelopes, pitch and LFO move on, and the gains
    // ramp over the tick toward where they are at its end.
    void tick() {
        const Patch &p = *m_patch;
        const float dt = m_dt;
        // Glide.
        if (m_note != m_glideTo) {
            const float step = m_glide * dt;
            m_note = m_glide <= 0 || std::fabs(m_glideTo - m_note) <= step
                         ? m_glideTo
                         : m_note + std::copysign(step, m_glideTo - m_note);
        }
        // LFO: one value for the tick, and how far it has faded in.
        float lfo = 0, lfoUni = 0, lfoFade = 1;
        if (p.lfoPmd > 0 || p.lfoAmd > 0) {
            const float delay = lfoDelaySeconds(p.lfoDelay);
            m_lfoTime += dt;
            lfoFade = delay <= 0 ? 1.0f : std::clamp((m_lfoTime - delay) / (0.5f * delay), 0.0f, 1.0f);
            m_lfoPhase += lfoHz(p.lfoSpeed) * dt;
            if (m_lfoPhase >= 1.0f) {
                m_lfoPhase -= std::floor(m_lfoPhase);
                m_sh = m_rand.unit() * 2.0f - 1.0f;
            }
            const float ph = m_lfoPhase;
            switch (p.lfoWave) {
            case 0: lfo = ph < 0.25f ? 4.0f * ph : ph < 0.75f ? 2.0f - 4.0f * ph : 4.0f * ph - 4.0f; break;
            case 1: lfo = 1.0f - 2.0f * ph; break;
            case 2: lfo = 2.0f * ph - 1.0f; break;
            case 3: lfo = ph < 0.5f ? 1.0f : -1.0f; break;
            case 4: lfo = std::sin(2.0f * kPi * ph); break;
            default: lfo = m_sh; break;
            }
            lfoUni = 0.5f * (1.0f + lfo);
        }
        // Pitch EG: an exponential approach toward each level; a segment is
        // done within a fiftieth of a cent.
        if (m_pegStage < 5) {
            const int s = m_pegStage == 4 ? 3 : m_pegStage;
            const float target = pitchLevelOct(p.pitchLevel[s]);
            m_pegOct = target + (m_pegOct - target) * std::exp(-dt / pitchTau(p.pitchRate[s]));
            if (std::fabs(target - m_pegOct) <= 2e-5f) {
                m_pegOct = target;
                if (m_pegStage < 3)
                    ++m_pegStage; // stage 3 holds L3
                else if (m_pegStage == 4)
                    m_pegStage = 5;
            }
        }
        // Pitch: key, pitch EG, vibrato.
        const float vibOct = pmsFactor(p.pms) * float(p.lfoPmd) / 99.0f * lfo * lfoFade; // ±1 octave at PMS 7, PMD 99
        const float modOct = m_pegOct + vibOct;
        const float keyHz = 440.0f * exp2Fast((m_note - 69.0f) / 12.0f + modOct);
        const float modMul = exp2Fast(modOct);
        const float toInc = 4294967296.0f / m_rate;
        // Brilliance moves over about 20 ms.
        m_bri += (m_briTarget - m_bri) * std::min(1.0f, dt / 0.02f);
        const float amDb = amsFactorDb(p) * lfoUni * lfoFade;
        bool sounding = false;
        for (int i = 0; i < kOps; ++i) {
            const Op &o = p.op[i];
            const float hz = (o.fixed ? m_ratio[i] * modMul : keyHz * m_ratio[i]) * m_detune[i];
            m_inc[i] = uint32_t(int64_t(std::min(hz, 0.49f * m_rate) * toInc));
            advanceEg(i);
            float att = m_att[i] + m_static[i] + m_bri * m_briWeight[i] + amsFactor(o.ampModSens) * amDb;
            att = std::max(att, -6.0f);
            const float g = attToGain(att);
            m_dgain[i] = (g - m_gain[i]) / float(m_tick);
            if ((m_alg.carriers & (1u << i)) && (g > 0 || m_gain[i] > 0))
                sounding = true;
        }
        if (!m_keyDown && m_relTicks < kReleaseEase)
            ++m_relTicks;
        // Silent and let go: the voice is free (§6.3). Held at a silent
        // sustain it costs only its control ticks.
        m_silent = !sounding;
        if (!sounding && !m_keyDown) {
            m_active = false;
            for (int i = 0; i < kOps; ++i)
                m_gain[i] = m_dgain[i] = 0;
        }
    }
    bool silent() const { return m_silent; }

    // The state, for the tests.
    uint32_t increment(int op) const { return m_inc[op]; }
    uint32_t phase(int op) const { return m_phase[op]; }
    float gain(int op) const { return m_gain[op]; }
    float gainStep(int op) const { return m_dgain[op]; }
    float sampleRate() const { return m_rate; }
    float envelopeDb(int op) const { return m_att[op]; }
    int envelopeStage(int op) const { return m_stage[op]; }
    float pitchEgOctaves() const { return m_pegOct; }

private:
    using RunFn = void (*)(Voice &, float *, int);

    static float amsFactorDb(const Patch &p) { return 42.0f * float(p.lfoAmd) / 99.0f; }

    // One envelope over a tick (§3.1–3.3). Stages 0–2 go toward L1–L3,
    // 3 holds L3, 4 goes toward L4 after key-off, 5 rests at L4.
    void advanceEg(int i) {
        int &st = m_stage[i];
        if (st == 3 || st == 5)
            return;
        const int s = st == 4 ? 3 : st;
        const float target = m_target[i][s];
        float &a = m_att[i];
        if (target < a) { // rising: an exponential approach in dB
            a = (a + kAttackOffsetDb) * m_riseMul[i][s] - kAttackOffsetDb;
            if (a > target)
                return;
        } else if (target > a) { // falling: linear in dB
            // [ours] Key-off eases into its fall over ~3 ms, so the
            // envelope has no corner there to splash a tick of high
            // frequencies (a fast release from a held level).
            float step = m_fall[i][s];
            if (st == 4 && m_relTicks < kReleaseEase)
                step *= float(m_relTicks + 1) / float(kReleaseEase + 1);
            a += step;
            if (a < target)
                return;
        }
        a = target;
        st = st == 4 ? 5 : st + 1;
    }

    // The operator network over n core samples, the algorithm and the DAC
    // known when it compiles so every routing is unrolled.
    template <int A, bool Dac>
    static void runImpl(Voice &v, float *out, int n) {
        constexpr Algorithm al = kAlgorithms[A];
        const float *tab = sineTable().t;
        float g[kOps], dg[kOps];
        uint32_t ph[kOps], inc[kOps];
        for (int i = 0; i < kOps; ++i) {
            g[i] = v.m_gain[i];
            dg[i] = v.m_dgain[i];
            ph[i] = v.m_phase[i];
            inc[i] = v.m_inc[i];
        }
        float fb0 = v.m_fb0, fb1 = v.m_fb1;
        const float fbScale = v.m_fbScale;
        // An operator at zero all tick long (most of a note's life, for
        // the bells and bursts) is skipped.
        uint8_t live[kOps];
        for (int i = 0; i < kOps; ++i)
            live[i] = g[i] != 0.0f || dg[i] != 0.0f;
        for (int s = 0; s < n; ++s) {
            float o[kOps];
            float sum = 0;
            // OP6 first, OP1 last: every modulator is ready, same sample (§2.3).
            for (int i = kOps - 1; i >= 0; --i) {
                if (live[i] == 0) { // a silent operator: nothing to look up
                    o[i] = 0;
                    ph[i] += inc[i];
                    continue;
                }
                float m = 0;
                for (int j = i + 1; j < kOps; ++j)
                    if (al.mods[i] & (1u << j))
                        m += o[j];
                m *= 2.0f; // a full-scale modulator swings ±2 cycles, ±4π (§2.4) [ours]
                if (i == al.fbTo)
                    m += fbScale * (fb0 + fb1); // the average of the last two outputs (§4)
                o[i] = g[i] * sine(tab, ph[i], m);
                ph[i] += inc[i];
                g[i] += dg[i];
                if (al.carriers & (1u << i))
                    sum += o[i];
            }
            fb1 = fb0;
            fb0 = o[al.fbFrom];
            if constexpr (Dac)
                sum = dacQuantise(sum);
            out[s] += sum;
        }
        for (int i = 0; i < kOps; ++i) {
            v.m_gain[i] = g[i];
            v.m_phase[i] = ph[i];
        }
        v.m_fb0 = fb0;
        v.m_fb1 = fb1;
    }
    template <size_t... I>
    static RunFn runFor(int alg, bool dac, std::index_sequence<I...>) {
        static constexpr RunFn plain[] = {&runImpl<int(I), false>...};
        static constexpr RunFn quant[] = {&runImpl<int(I), true>...};
        // (Not std::clamp: gcc 12 and 13 bind its references to the two
        // constants as null beside these tables, and every algorithm ran as
        // whatever that read.)
        const int a = alg < 1 ? 0 : alg > 32 ? 31 : alg - 1;
        return (dac ? quant : plain)[a];
    }
    static RunFn runFor(int alg, bool dac) { return runFor(alg, dac, std::make_index_sequence<32>{}); }

    const Patch *m_patch = nullptr;
    Algorithm m_alg{};
    RunFn m_run = nullptr;
    float m_rate = 96000, m_dt = 1.0f / 6000;
    int m_tick = 16;
    int m_relTicks = 0;
    static constexpr int kReleaseEase = 18; // control ticks, ≈ 3 ms
    bool m_active = false, m_keyDown = false, m_silent = true;
    float m_note = 60, m_vel = 1, m_glide = 0, m_glideTo = 60;
    int m_key = 60;
    uint32_t m_phase[kOps] = {}, m_inc[kOps] = {};
    float m_gain[kOps] = {}, m_dgain[kOps] = {};
    float m_att[kOps] = {}, m_static[kOps] = {}, m_briWeight[kOps] = {};
    int m_stage[kOps] = {};
    float m_target[kOps][4] = {}, m_fall[kOps][4] = {}, m_riseMul[kOps][4] = {};
    float m_ratio[kOps] = {}, m_detune[kOps] = {};
    float m_fb0 = 0, m_fb1 = 0, m_fbScale = 0;
    float m_pegOct = 0;
    int m_pegStage = 5;
    float m_bri = 0, m_briTarget = 0;
    float m_lfoPhase = 0, m_lfoTime = 0, m_sh = 0;
    Rand m_rand;
};

// ---------------------------------------------------------------------------
// From the core rate down to the host's.

// A 35-tap halfband (Kaiser, β = 8) for 2× decimation: flat to 0.17 fs
// (16 kHz of 96), −81 dB from 0.33 fs (32 kHz), so nothing the core makes
// past the host's band folds back under 16 kHz above −81 dB.
class Halfband {
public:
    void reset() {
        std::fill(std::begin(m_x), std::end(m_x), 0.0f);
        m_pos = 0;
    }
    // Two core samples in, one host sample out.
    float process(float a, float b) {
        push(a);
        push(b);
        // The newest sample is m_pos − 1; the centre tap sits 17 back.
        const float *x = m_x + m_pos + kLen - 1 - 17; // x[0] is the centre, x[±k] around it
        float y = kCentre * x[0];
        for (int k = 0; k < 9; ++k)
            y += kTaps[k] * (x[-(2 * k + 1)] + x[2 * k + 1]);
        return y;
    }

private:
    static constexpr int kLen = 64;
    static constexpr float kCentre = 0.5000125506f;
    static constexpr float kTaps[9] = {3.1422071438e-01f, -9.4356867256e-02f, 4.5751643391e-02f,
                                       -2.3469188177e-02f, 1.1453111265e-02f, -4.9833917843e-03f,
                                       1.7922243464e-03f, -4.5831510965e-04f, 4.3793621267e-05f};
    void push(float v) {
        // Written twice, so a window of the last kLen reads straight.
        m_x[m_pos] = m_x[m_pos + kLen] = v;
        m_pos = (m_pos + 1) & (kLen - 1);
    }
    float m_x[2 * kLen] = {};
    int m_pos = 0;
};

// The output stage (§7.2): a 16 kHz low-pass, fourth-order Butterworth, as
// the hardware's sharp Sallen-Key filter takes the top off. [ours: the
// order.] No DC block: sine carriers make next to no DC, and a DC block's
// slow tail turns a bass note's quick release into a thump.
class Output {
public:
    void init(float rate, float cutoff = 16000.0f) {
        const float fc = std::min(cutoff, 0.45f * rate);
        const float q[2] = {0.54119610f, 1.30656296f};
        for (int s = 0; s < 2; ++s) {
            const float w = 2.0f * kPi * fc / rate, c = std::cos(w), al = std::sin(w) / (2.0f * q[s]);
            const float a0 = 1.0f + al;
            m_b[s][0] = (1.0f - c) * 0.5f / a0;
            m_b[s][1] = (1.0f - c) / a0;
            m_b[s][2] = m_b[s][0];
            m_a[s][0] = -2.0f * c / a0;
            m_a[s][1] = (1.0f - al) / a0;
        }
        clear();
    }
    void clear() { std::memset(m_z, 0, sizeof m_z); }
    float step(float x) {
        for (int s = 0; s < 2; ++s) {
            const float y = m_b[s][0] * x + m_z[s][0];
            m_z[s][0] = m_b[s][1] * x - m_a[s][0] * y + m_z[s][1];
            m_z[s][1] = m_b[s][2] * x - m_a[s][1] * y;
            x = y;
        }
        return x;
    }
    // Called between blocks: a decayed state is zeroed, not left denormal.
    void flush() {
        for (auto &z : m_z)
            for (float &v : z)
                if (std::fabs(v) < 1e-20f)
                    v = 0;
    }

private:
    float m_b[2][3] = {}, m_a[2][2] = {}, m_z[2][2] = {};
};

// ---------------------------------------------------------------------------
// The voice pool.

template <int N>
class Pool {
public:
    static constexpr int kChunk = 8; // host samples rendered at a time

    void init(float hostRate, uint32_t seed = 1u, bool vintage = false) {
        (void)sineTable(); // built here, not on the audio thread
        m_host = hostRate;
        m_seed = seed ? seed : 1u;
        setMode(vintage);
    }
    bool vintage() const { return m_vintage; }
    float coreRate() const { return m_core; }

    // Clean (2× the host's rate, band-limited) or vintage (49,096 Hz).
    // Changing it silences the pool.
    void setMode(bool vintage) {
        m_vintage = vintage;
        m_core = vintage ? kHardwareRate : 2.0f * m_host;
        const int tick = vintage ? 8 : 16; // ≈ 6 kHz either way (§3.3)
        for (int i = 0; i < N; ++i)
            m_v[i].init(m_core, tick, m_seed * 2654435761u + uint32_t(i) * 0x9E3779B9u + 1u);
        m_step = m_core / m_host;
        clear();
    }
    void clear() {
        for (auto &v : m_v)
            v.reset();
        m_hb.reset();
        std::fill(std::begin(m_tail), std::end(m_tail), 0.0f);
        m_tailPos = 0;
        m_outPos = kChunk;
        m_frac = 0;
        std::fill(std::begin(m_hist), std::end(m_hist), 0.0f);
        m_fifoLen = m_fifoPos = 0;
        m_order = 0;
    }

    // A note (§6.3): the same note's voice if it still sounds (it carries on,
    // §6.4), else a free voice, else the one let go longest ago, else the one
    // struck longest ago (stolen: faded out in the tail, click-free).
    Voice &noteOn(const Patch &p, float midi, float vel, float bri = 0) {
        if (p.vintage != m_vintage && !active())
            setMode(p.vintage);
        int pick = -1;
        for (int i = 0; i < N && pick < 0; ++i)
            if (m_v[i].active() && std::fabs(m_v[i].note() - (midi + float(p.transpose))) < 0.01f &&
                m_v[i].patch() == &p)
                pick = i;
        bool retrigger = pick >= 0;
        if (pick < 0)
            for (int i = 0; i < N && pick < 0; ++i)
                if (!m_v[i].active())
                    pick = i;
        if (pick < 0) {
            uint64_t best = ~0ull;
            for (int i = 0; i < N; ++i)
                if (!m_v[i].keyDown() && m_releasedAt[i] < best)
                    best = m_releasedAt[i], pick = i;
            if (pick < 0)
                for (int i = 0; i < N; ++i)
                    if (m_startedAt[i] < best)
                        best = m_startedAt[i], pick = i;
            steal(pick);
        }
        m_v[pick].noteOn(p, midi, vel, bri, retrigger);
        m_startedAt[pick] = ++m_order;
        m_last = pick;
        return m_v[pick];
    }
    void noteOff(float midi) {
        for (int i = 0; i < N; ++i)
            if (m_v[i].active() && m_v[i].keyDown() &&
                std::fabs(m_v[i].note() - midi - float(m_v[i].patch()->transpose)) < 0.01f) {
                m_v[i].noteOff();
                m_releasedAt[i] = ++m_order;
            }
    }
    void allOff() {
        for (int i = 0; i < N; ++i)
            if (m_v[i].active() && m_v[i].keyDown()) {
                m_v[i].noteOff();
                m_releasedAt[i] = ++m_order;
            }
    }
    void releaseVoice(int i) {
        if (m_v[i].active() && m_v[i].keyDown()) {
            m_v[i].noteOff();
            m_releasedAt[i] = ++m_order;
        }
    }
    bool active() const {
        for (const auto &v : m_v)
            if (v.active())
                return true;
        return m_tailLeft > 0;
    }
    int sounding() const {
        int c = 0;
        for (const auto &v : m_v)
            c += v.active();
        return c;
    }
    Voice &voice(int i) { return m_v[i]; }
    const Voice &voice(int i) const { return m_v[i]; }
    int last() const { return m_last; }

    // One host sample.
    float step() {
        if (m_outPos >= kChunk)
            renderChunk();
        return m_out[m_outPos++];
    }
    // Adds n host samples.
    void render(float *out, int n) {
        for (int i = 0; i < n; ++i)
            out[i] += step();
    }

private:
    static constexpr int kTailLen = 1024; // core samples, a power of two

    // Renders one control tick of every voice into buf (core rate), with
    // the tail of a stolen voice under it.
    void coreTick(float *buf, int n) {
        std::fill(buf, buf + n, 0.0f);
        for (auto &v : m_v)
            if (v.active()) {
                v.tick();
                if (v.active() && !v.silent())
                    v.run(buf, n);
            }
        if (m_tailLeft > 0) {
            for (int i = 0; i < n; ++i) {
                buf[i] += m_tail[m_tailPos];
                m_tail[m_tailPos] = 0;
                m_tailPos = (m_tailPos + 1) & (kTailLen - 1);
            }
            m_tailLeft = std::max(0, m_tailLeft - n);
        }
    }

    void renderChunk() {
        if (!m_vintage) {
            // 16 core samples, one tick, are 8 host samples.
            float core[2 * kChunk];
            coreTick(core, 2 * kChunk);
            for (int i = 0; i < kChunk; ++i)
                m_out[i] = m_hb.process(core[2 * i], core[2 * i + 1]);
        } else {
            // The hardware's rate, read at the host's with a cubic
            // (Catmull-Rom) interpolator; no band-limiting, as the hardware.
            for (int i = 0; i < kChunk; ++i) {
                m_frac += m_step;
                while (m_frac >= 1.0f) {
                    m_frac -= 1.0f;
                    if (m_fifoPos >= m_fifoLen) {
                        coreTick(m_fifo, 8);
                        m_fifoLen = 8;
                        m_fifoPos = 0;
                    }
                    m_hist[0] = m_hist[1];
                    m_hist[1] = m_hist[2];
                    m_hist[2] = m_hist[3];
                    m_hist[3] = m_fifo[m_fifoPos++];
                }
                const float t = m_frac, y0 = m_hist[0], y1 = m_hist[1], y2 = m_hist[2], y3 = m_hist[3];
                m_out[i] = y1 + 0.5f * t * (y2 - y0 + t * (2.0f * y0 - 5.0f * y1 + 4.0f * y2 - y3 + t * (3.0f * (y1 - y2) + y3 - y0)));
            }
        }
        m_outPos = 0;
    }

    // A sounding voice is taken for a new note: its next 2 ms go to the
    // tail, fading out, and it starts again clean (§6.4) [ours].
    void steal(int i) {
        Voice &v = m_v[i];
        if (!v.active())
            return;
        const int len = std::min(int(0.002f * m_core), kTailLen - 64);
        float buf[Voice::kMaxTick];
        int done = 0;
        while (done < len && v.active()) {
            const int n = v.tickLength();
            v.tick();
            std::fill(buf, buf + n, 0.0f);
            if (v.active() && !v.silent())
                v.run(buf, n);
            for (int k = 0; k < n && done + k < len; ++k) {
                const float fade = 1.0f - float(done + k) / float(len);
                m_tail[(m_tailPos + done + k) & (kTailLen - 1)] += buf[k] * fade;
            }
            done += n;
        }
        m_tailLeft = std::max(m_tailLeft, len);
        v.reset();
    }

    Voice m_v[N];
    uint64_t m_startedAt[N] = {}, m_releasedAt[N] = {};
    uint64_t m_order = 0;
    int m_last = 0;
    float m_host = 48000, m_core = 96000, m_step = 2;
    bool m_vintage = false;
    uint32_t m_seed = 1;
    Halfband m_hb;
    float m_out[kChunk] = {};
    int m_outPos = kChunk;
    float m_tail[kTailLen] = {};
    int m_tailPos = 0, m_tailLeft = 0;
    float m_frac = 0, m_hist[4] = {}, m_fifo[8] = {};
    int m_fifoLen = 0, m_fifoPos = 0;
};

// ---------------------------------------------------------------------------
// The two patches, designed for tenfold (docs/fm.md tells how). Not from any
// cartridge: their numbers come from the spec's laws and §8's descriptions.

// "Glass Tine": a tine e-piano on algorithm 21. OP3, one bark modulator,
// drives two body carriers a few cents apart (OP1, OP2: the round tone and
// its slow chorus). OP6, a strike modulator, drives OP4 and OP5, carriers at
// a cantilever tine's second and third modes (6.24× and 17.5×: the bell and
// the glass); its first few milliseconds at full index are the hammer's tick.
inline const Patch &glassTine() {
    static const Patch p = [] {
        Patch p;
        p.name = "GLASS TINE";
        p.algorithm = 21;
        p.feedback = 5;
        // A struck tine starts some 8 cents sharp and settles over ~200 ms.
        p.pitchRate[0] = 99, p.pitchRate[1] = 35, p.pitchRate[2] = 99, p.pitchRate[3] = 99;
        p.pitchLevel[0] = 52, p.pitchLevel[1] = 50, p.pitchLevel[2] = 50, p.pitchLevel[3] = 50;
        Op body;
        body.rate[0] = 96, body.rate[1] = 14, body.rate[2] = 18, body.rate[3] = 52;
        body.level[0] = 99, body.level[1] = 88, body.level[2] = 0, body.level[3] = 0;
        body.velSens = 1;
        body.rateScale = 3;
        body.coarse = 1;
        Op &op1 = p.op[0];
        op1 = body;
        op1.outLevel = 99;
        op1.detune = -6;
        Op &op2 = p.op[1];
        op2 = body;
        op2.outLevel = 88;
        op2.detune = +6;
        Op &op3 = p.op[2]; // the bark
        op3.rate[0] = 96, op3.rate[1] = 26, op3.rate[2] = 17, op3.rate[3] = 52;
        op3.level[0] = 99, op3.level[1] = 86, op3.level[2] = 70, op3.level[3] = 0;
        op3.outLevel = 90;
        op3.velSens = 7;
        op3.rateScale = 3;
        op3.breakPoint = 39;
        op3.rightCurve = 1, op3.rightDepth = 40;
        op3.brilliance = 12;
        Op &op4 = p.op[3]; // the tine's second mode, 6.24×: the bell
        op4.rate[0] = 97, op4.rate[1] = 33, op4.rate[2] = 99, op4.rate[3] = 60;
        op4.level[0] = 99, op4.level[1] = 0, op4.level[2] = 0, op4.level[3] = 0;
        op4.outLevel = 91;
        op4.velSens = 7;
        op4.rateScale = 5;
        op4.coarse = 6, op4.fine = 4;
        op4.rightCurve = 0, op4.rightDepth = 30;
        op4.brilliance = 6;
        Op &op5 = p.op[4]; // the tine's third mode, 17.5×: the glass
        op5.rate[0] = 98, op5.rate[1] = 40, op5.rate[2] = 99, op5.rate[3] = 70;
        op5.level[0] = 99, op5.level[1] = 0, op5.level[2] = 0, op5.level[3] = 0;
        op5.outLevel = 78;
        op5.velSens = 7;
        op5.rateScale = 5;
        op5.coarse = 17, op5.fine = 3;
        op5.rightCurve = 1, op5.rightDepth = 60;
        op5.brilliance = 6;
        Op &op6 = p.op[5]; // the strike: a burst of index on both tine modes
        op6.rate[0] = 98, op6.rate[1] = 66, op6.rate[2] = 30, op6.rate[3] = 60;
        op6.level[0] = 99, op6.level[1] = 56, op6.level[2] = 0, op6.level[3] = 0;
        op6.outLevel = 76;
        op6.velSens = 7;
        op6.rateScale = 4;
        op6.brilliance = 8;
        return p;
    }();
    return p;
}

// "Knuckle": a slap bass on algorithm 16, one carrier and three branches.
// OP2, a burst of a fixed 1.6 kHz straight into the carrier, is the clank
// (only hard notes reach it, for a few milliseconds); OP3, driven by OP4 at
// 3×, is the pop: a rich modulator falling fast and steep in velocity, so a
// hard note opens wide and closes within a quarter second; OP6 (with the
// feedback, which at its level only roughens it) drives OP5, the growl: a
// little buzz of low harmonics under the whole note. Every index stays low
// enough in the sustain that the fundamental leads. Everything lets go
// within ~40 ms of the key.
inline const Patch &knuckle() {
    static const Patch p = [] {
        Patch p;
        p.name = "KNUCKLE";
        p.algorithm = 16;
        p.feedback = 7;
        Op &op1 = p.op[0]; // the body
        op1.rate[0] = 92, op1.rate[1] = 34, op1.rate[2] = 23, op1.rate[3] = 66;
        op1.level[0] = 99, op1.level[1] = 90, op1.level[2] = 72, op1.level[3] = 0;
        op1.outLevel = 99;
        op1.velSens = 3;
        op1.rateScale = 2;
        Op &op2 = p.op[1]; // the clank
        op2.rate[0] = 97, op2.rate[1] = 66, op2.rate[2] = 99, op2.rate[3] = 80;
        op2.level[0] = 99, op2.level[1] = 0, op2.level[2] = 0, op2.level[3] = 0;
        op2.outLevel = 80;
        op2.velSens = 7;
        op2.fixed = true, op2.coarse = 3, op2.fine = 20;
        op2.brilliance = 6;
        Op &op3 = p.op[2]; // the pop
        op3.rate[0] = 98, op3.rate[1] = 45, op3.rate[2] = 30, op3.rate[3] = 66;
        op3.level[0] = 99, op3.level[1] = 66, op3.level[2] = 55, op3.level[3] = 0;
        op3.outLevel = 90;
        op3.velSens = 7;
        op3.rateScale = 3;
        op3.breakPoint = 19;
        op3.rightCurve = 0, op3.rightDepth = 30;
        op3.brilliance = 12;
        Op &op4 = p.op[3];
        op4.rate[0] = 98, op4.rate[1] = 50, op4.rate[2] = 30, op4.rate[3] = 66;
        op4.level[0] = 99, op4.level[1] = 60, op4.level[2] = 40, op4.level[3] = 0;
        op4.outLevel = 84;
        op4.velSens = 5;
        op4.coarse = 3;
        op4.rateScale = 3;
        Op &op5 = p.op[4]; // the growl
        op5.rate[0] = 95, op5.rate[1] = 35, op5.rate[2] = 25, op5.rate[3] = 66;
        op5.level[0] = 99, op5.level[1] = 92, op5.level[2] = 86, op5.level[3] = 0;
        op5.outLevel = 72;
        op5.velSens = 3;
        op5.rateScale = 2;
        op5.breakPoint = 19;
        op5.rightCurve = 0, op5.rightDepth = 20;
        op5.brilliance = 6;
        Op &op6 = p.op[5]; // the growl's modulator
        op6.rate[0] = 95, op6.rate[1] = 99, op6.rate[2] = 99, op6.rate[3] = 66;
        op6.level[0] = 99, op6.level[1] = 99, op6.level[2] = 99, op6.level[3] = 0;
        op6.outLevel = 82;
        op6.velSens = 1;
        return p;
    }();
    return p;
}

// ---------------------------------------------------------------------------
// What the pages play.

// Chords' FM EP: one key of the piano a chord note. A key plays one note at
// a time; its voices let the last strike ring on (or fade, if stolen) while
// a new one sounds.
class Key {
public:
    void init(float rate, uint32_t seed) { m_pool.init(rate, seed); }
    void clear() { m_pool.clear(); }
    bool active() const { return m_pool.active(); }
    float note() const { return m_note; }
    void noteOn(const Patch &p, float midi, float vel, float bri) {
        // The key's last note lets go; the same key struck again carries on.
        for (int i = 0; i < kVoices; ++i)
            if (std::fabs(m_pool.voice(i).note() - midi - float(p.transpose)) > 0.01f)
                m_pool.releaseVoice(i);
        m_pool.noteOn(p, midi, vel, bri);
        m_note = midi;
    }
    void keyOff() { m_pool.allOff(); }
    // The held note moves (the chord changed under the finger).
    void setPitch(float midi) {
        Voice &v = m_pool.voice(m_pool.last());
        if (v.active())
            v.setPitch(midi);
        m_note = midi;
    }
    void setBrilliance(float b) {
        for (int i = 0; i < kVoices; ++i)
            m_pool.voice(i).setBrilliance(b);
    }
    float step() { return m_pool.step(); }

private:
    static constexpr int kVoices = 3;
    Pool<kVoices> m_pool;
    float m_note = 0;
};

// The EP's output stage, on the summed bus: the hardware's 16 kHz low-pass.
class EpRig {
public:
    void init(float rate) {
        m_l.init(rate);
        m_r.init(rate);
    }
    void clear() {
        m_l.clear();
        m_r.clear();
    }
    void process(const float *inL, const float *inR, float *outL, float *outR, int n) {
        for (int i = 0; i < n; ++i) {
            outL[i] += m_l.step(inL[i]);
            outR[i] += m_r.step(inR[i]);
        }
        m_l.flush();
        m_r.flush();
    }

private:
    Output m_l, m_r;
};

// The Bass page's FM bass: one voice, mono, plucked, its pitch moved by the
// page (slides, legato) while the envelopes go on.
class Bass {
public:
    void init(float rate, uint32_t seed) {
        m_pool.init(rate, seed);
        m_out.init(rate);
        m_level = 0;
    }
    void silence() {
        m_pool.clear();
        m_out.clear();
        m_level = 0;
    }
    bool active() const { return m_pool.active() || m_level > 1e-4f; }
    bool keyDown() const { return m_pool.voice(0).active() && m_pool.voice(0).keyDown(); }
    // A strike at hz: a sounding voice carries on from its envelopes' levels
    // (§6.4), its pitch where the pluck puts it.
    void pluck(float hz, float vel, float bri, const Patch &p = knuckle()) {
        Voice &v = m_pool.voice(0);
        if (v.active() && v.patch() == &p)
            v.noteOn(p, hzToMidi(hz), vel, bri, true);
        else
            m_pool.noteOn(p, hzToMidi(hz), vel, bri);
    }
    void keyOff() { m_pool.allOff(); }
    void setPitch(float hz) {
        Voice &v = m_pool.voice(0);
        if (v.active())
            v.setPitch(hzToMidi(hz));
    }
    void setBrilliance(float b) { m_pool.voice(0).setBrilliance(b); }
    float level() const { return m_level; }
    // Adds n samples.
    void render(float *buf, int n) {
        for (int i = 0; i < n; ++i) {
            const float y = m_out.step(m_pool.step());
            buf[i] += y;
            const float a = std::fabs(y);
            m_level = a > m_level ? a : m_level * 0.9995f;
        }
        if (m_level < 1e-6f)
            m_level = 0;
        m_out.flush();
    }

private:
    static float hzToMidi(float hz) { return 69.0f + 12.0f * std::log2(std::max(hz, 1.0f) / 440.0f); }
    Pool<1> m_pool;
    Output m_out;
    float m_level = 0;
};

} // namespace fm
