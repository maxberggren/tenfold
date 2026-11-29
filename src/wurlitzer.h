#pragma once

// Wurlitzer 200A electronic piano for Tenfold (Chords "WURLI", Arp "wurli").
//
// The 200A has no strings and no tines: each key throws a felt hammer at a
// flat steel reed, a cantilever clamped at one end and tuned by a blob of
// solder at its free tip. The tip swings inside a slot cut in a comb-shaped
// pickup plate held at about +170 V DC; reed and plate form a capacitor, and
// the charge current V·dC/dt is the signal. The capacitance is not linear in
// the tip's position (largest with the tip level with the plate, falling
// away on either side), so a gently struck reed comes out nearly sinusoidal
// and a hard-struck one, its tip swinging through the plate's plane, comes
// out with a strong second harmonic and a raw ladder of upper ones: the
// "bark". The signal goes through a small two-transistor preamp (the
// tremolo, an LED shining on an LDR at about 5.7 Hz, works there, mono) and a
// ~20 W amp into two small oval speakers in the plastic case.
//
// The model, per key:
//   reed      three modes of a tip-loaded cantilever (1, ~7.1, ~19.6 × f0),
//             each a two-pole resonator in double precision, driven by the
//             hammer's force: a raised-cosine pulse whose contact time
//             shortens with velocity (1.6 ms soft, 0.6 ms hard), so a hard
//             blow excites the upper modes (the metallic "ping" at the
//             front of a note) and a soft one barely does. Pitch-dependent
//             decay (A4 sustains ~3.5 s to -60 dB, the treble ~1.5 s, the
//             bass ~10 s); the damper felt takes it out in ~70 ms on release.
//   pickup    C(x) = 1 / (1 + u^2), u = x - u0: the reed rests u0 below the
//             plate's plane (voiced per key), its swing normalised to the
//             slot width. Past the plate the field falls off more slowly (u
//             is scaled by 0.65 there): out of the slot, the fringe field
//             spreads into open air.
//             That asymmetry makes the bark a smoothly falling ladder of
//             harmonics rather than a symmetric bump's notched one.
//             Output is the time derivative of C (the charge current),
//             normalised so the fundamental is key-independent.
// and per instrument (Amp):
//   preamp    asymmetric soft clip, pushed harder by drive (hard playing
//             and Tone push it into the 200A's grit),
//   tremolo   5.7 Hz LED→LDR shunt: the LED lights on one half of the
//             oscillator's swing, the LDR falls fast and recovers slowly, so
//             the dips are rounded and lopsided, not a sine; mono,
//   speakers  ~100 Hz high-pass (small ovals, no bass below), a plastic-lid
//             body bump near 240 Hz, cone presence around 2.2 kHz and a
//             steep roll-off above ~5 kHz.

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "dsp.h"

namespace tf::wurlitzer {

// One key: a reed, its hammer and its damper, read through its slot in the
// pickup plate. step() returns the pickup's charge current, normalised.
struct Reed {
    static constexpr int kModes = 3;

    void init(float rate) {
        m_rate = rate;
        clear();
    }

    void clear() {
        for (int k = 0; k < kModes; ++k)
            m_y1[k] = m_y2[k] = 0.0;
        m_prevC = 0;
        m_env = 0;
        m_pulseAt = m_pulseLen = 0;
        m_active = false;
        m_released = false;
        m_primed = false;
    }

    // A key struck at midi with velocity 0..~1.15. The key and the
    // instrument's seed voice the reed (its tuning error and its rest
    // position in the plate): the same key is always the same reed.
    void strike(float midi, float vel, uint32_t seed) {
        Rng rng(seed * 2654435761u + uint32_t(std::lround(midi * 4.0f)) * 0x9E3779B1u + 0x3A7u);
        rng.next();
        vel = clampf(vel, 0.02f, 1.15f);
        // Reed tuning by solder is never exact: ±2.5 cents per key.
        const float cents = 2.5f * rng.bipolar();
        const float f0 = midiToHz(double(midi)) * std::exp2(cents / 1200.0f);
        const bool retune = !m_active || std::fabs(f0 - m_f0) > 0.5f;
        const float oldAmp = m_amp1;
        m_f0 = f0;
        // The reed's modes: a cantilever's 6.27 and 17.55 pushed up by the
        // tip's solder mass, which lowers the first mode far more than the
        // others.
        const float ratio[kModes] = {1.0f, 6.9f + 0.45f * rng.unit(), 19.0f + 1.6f * rng.unit()};
        // Time constants (1/e). The reed sustains far less than a piano
        // string; the upper modes are gone within tens of milliseconds.
        const float tau1 = clampf(0.50f * std::pow(440.0f / f0, 0.82f), 0.14f, 2.6f);
        const float tau2 = clampf(0.085f * std::pow(440.0f / f0, 0.5f), 0.012f, 0.22f);
        const float tau[kModes] = {tau1, tau2, 0.4f * tau2};
        // The hammer: contact time shortens with velocity.
        const float tc = (1.6f - 0.95f * clampf(vel, 0.0f, 1.0f)) * 1e-3f;
        m_pulseLen = std::max(4, int(tc * m_rate));
        // The pulse's spectrum at each mode, against its value at f0, sets
        // how much of each mode the blow excites.
        auto pulseMag = [&](float hz) {
            const double w = 2.0 * M_PI * double(hz) / double(m_rate);
            double re = 0, im = 0;
            for (int i = 0; i < m_pulseLen; ++i) {
                const double f = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(m_pulseLen));
                re += f * std::cos(w * i);
                im -= f * std::sin(w * i);
            }
            return std::sqrt(re * re + im * im);
        };
        const double p1 = std::max(1e-9, pulseMag(f0));
        // How far the tip swings, against the slot (1 = a slot's half-width).
        // The treble reeds are short and stiff and never swing as far.
        const float reach = clampf(std::pow(700.0f / f0, 0.22f), 0.62f, 1.12f);
        m_amp1 = (0.02f + 1.36f * vel * vel) * reach;
        // Each mode's share at the tip: a force impulse moves mode k by
        // 1/ω_k for the same participation, and the pickup's derivative
        // gives that ω back; the participation of the upper modes falls.
        const float share[kModes] = {1.0f, 0.62f, 0.2f};
        for (int k = 0; k < kModes; ++k) {
            const float hz = f0 * ratio[k];
            if (hz > 0.45f * m_rate) {
                m_c[k] = m_r2[k] = m_b[k] = 0.0;
                m_rDamp[k] = 0.0;
                continue;
            }
            const double w = 2.0 * M_PI * double(hz) / double(m_rate);
            const double r = std::exp(-1.0 / (double(tau[k]) * double(m_rate)));
            m_c[k] = 2.0 * r * std::cos(w);
            m_r2[k] = r * r;
            m_w[k] = w;
            m_rUp[k] = r;
            // The damper felt: ~70 ms for the fundamental, faster above.
            m_rDamp[k] = std::exp(-1.0 / ((k == 0 ? 0.07 : 0.025) * double(m_rate)));
            // A unit impulse into y = c·y1 − r²·y2 + sin(w)·x rings at unit
            // amplitude; the pulse contributes |P(w)|.
            const double a = double(m_amp1) * double(share[k]) * (k == 0 ? 1.0 : double(ratio[0] / ratio[k]));
            m_b[k] = std::sin(w) * a / p1;
        }
        if (retune) {
            // A different key: the new reed starts at rest.
            for (int k = 0; k < kModes; ++k)
                m_y1[k] = m_y2[k] = 0.0;
            m_primed = false;
        }
        // Where the tip rests below the plate, in slot half-widths (voicing).
        m_u0 = 0.35f + 0.05f * rng.bipolar();
        const float slope = 2.0f * m_u0 / ((1.0f + m_u0 * m_u0) * (1.0f + m_u0 * m_u0));
        // The derivative of A·sin(ωn) per sample is ≈ 2·sin(ω/2)·A.
        m_norm = 1.0f / (slope * 2.0f * std::sin(float(M_PI) * f0 / m_rate));
        m_drag = 1.0f;
        m_dragTo = 1.0f - 0.3f * clampf(vel, 0.0f, 1.0f) * clampf(vel, 0.0f, 1.0f);
        m_dragK = 1.0f - std::exp(-1.0f / (0.15f * m_rate));
        m_tock = 0.9f * vel * vel;
        m_tockMul = std::exp(-1.0f / (0.0025f * m_rate));
        m_tockBp.set(1900.0f, 0.9f, m_rate);
        m_noise = Rng(seed ^ 0x70C4u ^ uint32_t(std::lround(midi * 4.0f)));
        m_pulseAt = 0;
        // (A reed struck again while it rings keeps what it had.)
        m_env = retune ? 1.0f : 1.0f + m_env * oldAmp / std::max(1e-6f, m_amp1);
        m_envMul = std::exp(-1.0f / (tau1 * m_rate));
        m_active = true;
        m_released = false;
        m_vel = vel;
    }

    // The key let up: the damper falls on the reed.
    void release(float fast = 0.0f) {
        if (!m_active)
            return;
        m_released = true;
        for (int k = 0; k < kModes; ++k) {
            double r = m_rDamp[k];
            if (fast > 0.0f)
                r = std::min(r, std::exp(-1.0 / (double(fast) * double(m_rate))));
            if (m_c[k] != 0.0) {
                m_c[k] = 2.0 * r * std::cos(m_w[k]);
                m_r2[k] = r * r;
            }
        }
        float tauEnv = 0.07f;
        if (fast > 0.0f)
            tauEnv = std::min(tauEnv, fast);
        m_envMul = std::min(m_envMul, std::exp(-1.0f / (tauEnv * m_rate)));
        m_pulseLen = std::min(m_pulseLen, m_pulseAt); // a hammer still in contact lifts
    }

    bool active() const { return m_active; }
    bool released() const { return m_released; }
    float level() const { return m_env * m_amp1; }
    float hz() const { return m_f0; }

    // One sample of pickup current.
    inline float step() {
        if (!m_active)
            return 0.0f;
        double force = 0.0;
        if (m_pulseAt < m_pulseLen) {
            force = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(m_pulseAt) / double(m_pulseLen));
            ++m_pulseAt;
        }
        double x = 0.0;
        for (int k = 0; k < kModes; ++k) {
            const double y = m_c[k] * m_y1[k] - m_r2[k] * m_y2[k] + m_b[k] * force;
            m_y2[k] = m_y1[k];
            m_y1[k] = y;
            x += y;
        }
        // The capacitance against the tip's place in the slot.
        // A hard-swung reed loses more to the air at first: its swing
        // settles ~3 dB within ~150 ms at ff (nothing at pp), so the bark
        // falls away quickly and the fundamental rings on.
        m_drag += (m_dragTo - m_drag) * m_dragK;
        float u = float(x) * m_drag - m_u0;
        if (u > 0.0f)
            u *= kFar;
        const float c = 1.0f / (1.0f + u * u);
        if (!m_primed) {
            m_prevC = 1.0f / (1.0f + m_u0 * m_u0);
            m_primed = true;
        }
        float out = (c - m_prevC) * m_norm;
        m_prevC = c;
        // The hammer's tock: the felt hitting steel, as the pickup hears the
        // reed's first jolt, a short burst in the 1–3 kHz band.
        if (m_tock > 1e-5f) {
            const float bp = m_tockBp.step(m_noise.bipolar()).band;
            out += bp * m_tock;
            m_tock *= m_tockMul;
        }
        m_env *= m_envMul;
        if (m_env < 2e-5f && m_pulseAt >= m_pulseLen) {
            m_active = false;
            for (int k = 0; k < kModes; ++k)
                m_y1[k] = m_y2[k] = 0.0;
            m_primed = false;
        }
        return out;
    }

    float m_rate = 48000;
    double m_y1[kModes] = {}, m_y2[kModes] = {}, m_c[kModes] = {}, m_r2[kModes] = {}, m_b[kModes] = {};
    double m_w[kModes] = {}, m_rUp[kModes] = {}, m_rDamp[kModes] = {};
    float m_f0 = 440, m_amp1 = 0.5f, m_u0 = 0.36f, m_norm = 1, m_prevC = 0;
    float m_env = 0, m_envMul = 1, m_vel = 0.5f, m_tock = 0, m_tockMul = 0.99f;
    static constexpr float kFar = 0.65f;
    float m_drag = 1, m_dragTo = 1, m_dragK = 0;
    Svf m_tockBp;
    Rng m_noise;
    int m_pulseAt = 0, m_pulseLen = 0;
    bool m_active = false, m_released = false, m_primed = false;
};

// One key as a page plays it: two reeds it alternates between, so a chord
// note moving to another key lets the last reed's damper fall (as the
// player's finger leaves it) while the new one is struck, and the same key
// struck again hits the same, still-ringing reed.
struct Key {
    void init(float rate) {
        for (auto &r : m_r)
            r.init(rate);
        m_cur = 0;
    }
    void clear() {
        for (auto &r : m_r)
            r.clear();
    }
    void strike(float midi, float vel, uint32_t seed) {
        Reed &cur = m_r[m_cur];
        if (cur.active() && std::fabs(cur.hz() - midiToHz(double(midi))) > 0.03f * cur.hz()) {
            cur.release();
            m_cur ^= 1;
            m_r[m_cur].clear();
        }
        m_r[m_cur].strike(midi, vel, seed);
    }
    void release(float fast = 0.0f) {
        for (auto &r : m_r)
            r.release(fast);
    }
    bool active() const { return m_r[0].active() || m_r[1].active(); }
    inline float step() {
        float y = 0;
        for (auto &r : m_r)
            if (r.active())
                y += r.step();
        return y;
    }
    Reed m_r[2];
    int m_cur = 0;
};

// The 200A's tremolo: an oscillator at ~5.7 Hz lighting an LED on one half
// of its swing, an LDR across the preamp's signal. Shared by every key (one
// per instrument), so the whole chord throbs together.
struct Tremolo {
    void init(float rate) {
        m_rate = rate;
        m_up = 1.0f - std::exp(-1.0f / (0.006f * rate));
        m_down = 1.0f - std::exp(-1.0f / (0.032f * rate));
        m_ldr = 0;
    }
    void setPhase(double seconds) {
        const double c = seconds * kHz;
        m_phase = float(c - std::floor(c));
        // Start the LDR about where it sits at this phase: a little behind
        // the LED, and never quite dark.
        float ph = m_phase - 0.035f;
        ph -= std::floor(ph);
        const float s = std::sin(kTwoPi * ph);
        m_ldr = s > 0.0f ? 0.9f * s : 0.25f * std::exp(-4.0f * (ph - 0.5f));
    }
    // Gain for depth 0..1 (the 200A's VIBRATO knob).
    inline float step(float depth) {
        stepLdr(m_phase);
        m_phase += kHz / m_rate;
        if (m_phase >= 1.0f)
            m_phase -= 1.0f;
        // Full depth dips ~ -13 dB at the LDR's lowest.
        return 1.0f - 0.78f * depth * m_ldr;
    }
    static constexpr float kHz = 5.7f;

private:
    inline void stepLdr(float ph) {
        const float s = std::sin(kTwoPi * ph);
        const float led = s > 0.0f ? s : 0.0f;
        m_ldr += (led - m_ldr) * (led > m_ldr ? m_up : m_down);
    }
    float m_rate = 48000, m_phase = 0, m_ldr = 0, m_up = 0.1f, m_down = 0.01f;
};

// The preamp, the power amp and the two oval speakers in the case, for one
// channel. drive 0..1 pushes the preamp (0.3 is a clean 200A); tone 0..1
// moves the listener from off-axis (dark) to on the cone (bright).
struct Amp {
    void init(float rate) {
        m_rate = rate;
        m_hp1.set(80.0f, 0.6f, rate);
        m_hp2.set(55.0f, 0.6f, rate);
        m_body.set(240.0f, 1.6f, rate);
        m_cone.set(2200.0f, 1.1f, rate);
        m_lpB.set(7600.0f, 0.62f, rate);
        m_tone = -1;
        set(0.3f, 0.5f);
        clear();
    }
    void clear() {
        for (Svf *f : {&m_hp1, &m_hp2, &m_body, &m_cone, &m_lpA, &m_lpB})
            f->reset();
        m_dc = DcBlock{};
        m_last = 0;
    }
    void set(float drive, float tone) {
        // (Pushed hard, the preamp turns the top of the dynamics into grit
        // rather than more level, as a 200A does.)
        const float d = clampf(drive, 0.0f, 1.0f);
        m_drive = 0.6f + 4.0f * d * d * d;
        tone = clampf(tone, 0.0f, 1.0f);
        if (std::fabs(tone - m_tone) > 0.004f) {
            m_tone = tone;
            m_lpA.set(3600.0f * std::exp2(1.05f * tone), 0.78f, m_rate);
            m_coneAmt = 0.18f + 0.34f * tone;
        }
    }
    // x: the summed pickup current; trem: the tremolo's gain.
    inline float process(float x, float trem) {
        // Silent in and out: rest the filters at zero (no denormal tails).
        if (x == 0.0f && std::fabs(m_last) < 1e-12f) {
            if (m_last != 0.0f)
                clear();
            m_last = 0.0f;
            return 0.0f;
        }
        // The preamp: a transistor stage, softer on one side than the other.
        const float d = m_drive;
        const float pre = (fastTanh(d * x + 0.22f) - kBias) / d;
        float y = m_dc.step(pre) * trem;
        // The speakers.
        y = m_hp2.step(m_hp1.step(y).high).high;
        y += 0.32f * m_body.step(y).band;
        y += m_coneAmt * m_cone.step(y).band;
        y = m_lpB.step(m_lpA.step(y).low).low;
        m_last = y;
        return y;
    }

    float m_rate = 48000, m_drive = 1, m_tone = 0.5f, m_coneAmt = 0.3f, m_last = 0;
    static constexpr float kBias = 0.21651806f; // tanh(0.22)
    Svf m_hp1, m_hp2, m_body, m_cone, m_lpA, m_lpB;
    DcBlock m_dc;
};

} // namespace tf::wurlitzer
