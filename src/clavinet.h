#pragma once

// Hohner Clavinet D6 for Tenfold (Chords "CLAV", Arp "clav").
//
// A Clavinet is a keyboard of steel strings struck from below. Each key
// carries a hard rubber tangent; pressing it drives the tangent up into the
// string and holds the string against a brass anvil, so the tangent both
// strikes the string and becomes its end. The length between tangent and
// bridge rings; the other end of the string is wound with yarn, which damps
// it. When the key is let go the tangent drops away and the whole string,
// yarn and all, is free: the yarn stops it within a few tens of
// milliseconds, and the string, snapping back off the tangent, makes the
// short low "thwock" at the end of every staccato note that funk players
// count on. Two single-coil magnetic pickups lie under the strings, one
// close to the bridge (bright, brash) and one further along (warm), and the
// D6's two rocker switches choose neck only, bridge only, both in phase
// (full) or both out of phase (thin, the low harmonics cancelled). Pressing
// a held key harder pulls the string tighter against the anvil and bends it
// sharp, the instrument's own vibrato.
//
// The model, per string:
//   string    single-loop digital waveguide (delay line, one-pole loss
//             filter, 4-point Lagrange fractional read for exact tuning and
//             smooth pressure bends), pitch-dependent decay (A4 ~ 4 s to
//             -60 dB, the bass longer, the treble shorter).
//   tangent   the strike is a pulse injected at the string's end, through
//             two one-pole low-passes whose corner rises with velocity
//             (~0.9 kHz soft, ~10 kHz hard): velocity is brightness as well
//             as level.
//   pickups   each the string's velocity at its place, u(t + x) - u(t - x)
//             from the wave u arriving at the bridge, x = pL; p the pickup's
//             place along the speaking length (the strings shorten up the
//             keyboard, so the same pickup sits relatively further along in
//             the treble); the selector crossfades the four D6 positions over
//             ~25 ms (a switch, without the click).
//   release   the yarn: the loop's loss jumps to ~20 ms and its low-pass
//             closes; the snap off the tangent rings three heavily damped
//             partials at the whole string's lower pitch, with a dull knock
//             of the key mechanism under them.
//   mute      the D6's mute slider (foam on the strings): ~70 ms, darker.
// and per instrument (Rig): the pickups' coil resonance (~5 kHz), the
// D6's tone rockers as one sweep from Soft (dark) through Medium to
// Brilliant, and the preamp's mild grit.

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "dsp.h"

namespace tf::clavinet {

// The four pickup positions, in the order a Y sweep walks them.
enum Pickup : int { Neck, Both, Bridge, OutOfPhase, PickupCount };
inline const char *pickupName(int p) {
    static const char *n[] = {"neck", "both", "bridge", "out of phase"};
    return n[std::clamp(p, 0, PickupCount - 1)];
}
// A continuous control 0..1 onto a pickup position (four equal zones).
inline int pickupOf(float sel) { return std::clamp(int(clampf(sel, 0.0f, 0.9999f) * 4.0f), 0, PickupCount - 1); }

struct String {
    static constexpr int kLen = 2048; // F1 at 88.2 kHz fits; Chords and Arp never go lower
    static constexpr int kMask = kLen - 1;

    void init(float rate) {
        m_rate = rate;
        clear();
    }
    void clear() {
        std::fill(std::begin(m_buf), std::end(m_buf), 0.0f);
        m_w = 0;
        m_lp = m_neckLp = m_bothLp = 0;
        m_e1 = m_e2 = m_imp = 0;
        m_env = 0;
        m_active = m_released = false;
        for (int k = 0; k < 3; ++k)
            m_t1[k] = m_t2[k] = 0;
        m_thumpEnv = 0;
        m_knock = 0;
        m_knockLp = 0;
    }

    // Tangent strike: midi, velocity 0..~1.15, a seed (for the string's
    // small tuning error, the same for the same key), the mute slider.
    void strike(float midi, float vel, uint32_t seed, bool mute) {
        Rng rng(seed * 2654435761u + uint32_t(std::lround(midi * 4.0f)) * 0x85EBCA6Bu + 0xC1A7u);
        rng.next();
        m_noise = Rng(seed ^ 0x51A7u ^ uint32_t(std::lround(midi * 16.0f)));
        vel = clampf(vel, 0.02f, 1.15f);
        midi = clampf(midi, 12.0f, 120.0f);
        float f0 = midiToHz(double(midi)) * std::exp2(1.5f * rng.bipolar() / 1200.0f);
        // Never longer than the line: an octave up rather than wrap.
        while (m_rate / f0 > float(kLen - 8))
            f0 *= 2.0f;
        m_f0 = f0;
        m_vel = vel;
        m_mute = mute;
        // Speaking length (m): ~0.55 m at F1 shortening toward ~0.1 m at E6.
        const float len = 0.55f * std::exp2(-(midi - 29.0f) / 24.0f);
        m_pBridge = clampf(0.026f / len, 0.035f, 0.12f);
        m_pNeck = clampf(0.072f / len, 0.10f, 0.26f);
        // Pickup sensitivity: each comb's fundamental gain is 2·sin(πp);
        // make half of that up, so the bridge is thinner but not lost.
        m_gBridge = 1.0f / std::pow(2.0f * std::sin(kPi * m_pBridge), 0.25f);
        m_gNeck = 1.0f / std::pow(2.0f * std::sin(kPi * m_pNeck), 0.25f);
        m_gOut = 0.45f;
        m_gBridge *= 0.68f; // the bridge coil sits under less string swing
        m_neckA = 1.0f - std::exp(-kTwoPi * 2200.0f / m_rate);
        m_bothA = 1.0f - std::exp(-kTwoPi * 3000.0f / m_rate);
        m_neckLp = m_bothLp = 0;
        setLoss(false);
        m_bendCents = m_bendTo;
        retune();
        // The tangent's blow: a pulse through two low-passes.
        const float fc = 600.0f + 4400.0f * std::pow(clampf(vel, 0.0f, 1.0f), 1.6f);
        m_ea = 1.0f - std::exp(-kTwoPi * std::min(fc, 0.45f * m_rate) / m_rate);
        // The pulse's area sets every harmonic's level (2·area/N), so it
        // scales with the period: the same blow is as loud on every key.
        // (And a little stronger up the keyboard, where the short strings
        // would otherwise fall ~4 dB an octave.)
        m_imp = (0.10f + 0.95f * std::pow(vel, 1.25f)) * 0.5f * (m_rate / f0) *
                clampf(std::sqrt(f0 / 220.0f), 0.6f, 2.2f);
        m_e1 = m_e2 = 0;
        m_excLeft = int(0.004f * m_rate) + 8;
        m_env = 1.0f;
        m_active = true;
        m_released = false;
    }

    // The key let up: the tangent drops away and the yarn takes the string.
    void release(float fast = 0.0f) {
        if (!m_active || m_released)
            return;
        m_released = true;
        setLoss(true, fast);
        // The snap back off the tangent: the whole string's pitch, lower.
        const float full = m_f0 * 0.66f;
        const float amp = (0.45f + 0.6f * m_vel) * (fast > 0.0f ? 0.3f : 1.0f);
        const float taus[3] = {0.032f, 0.021f, 0.014f};
        const float share[3] = {1.0f, 0.55f, 0.3f};
        for (int k = 0; k < 3; ++k) {
            const float hz = full * float(k + 1);
            if (hz > 0.4f * m_rate) {
                m_tc[k] = m_tr2[k] = 0;
                continue;
            }
            const float w = kTwoPi * hz / m_rate;
            const float r = std::exp(-1.0f / (taus[k] * m_rate));
            m_tc[k] = 2.0f * r * std::cos(w);
            m_tr2[k] = r * r;
            m_t1[k] += amp * share[k] * std::sin(w);
        }
        m_thumpEnv = 1.0f;
        m_thumpMul = std::exp(-1.0f / (0.035f * m_rate));
        // The key's dull knock as the tangent leaves.
        m_knock = (0.08f + 0.12f * m_vel) * (fast > 0.0f ? 0.3f : 1.0f);
        m_knockMul = std::exp(-1.0f / (0.006f * m_rate));
        m_knockA = 1.0f - std::exp(-kTwoPi * 320.0f / m_rate);
    }

    // The pickup selector's weights (neck, bridge, in phase, out of phase).
    void setPickups(const float *w) {
        for (int k = 0; k < 4; ++k)
            m_pw[k] = w[k];
    }
    // Pressure on the key: cents sharp (moves smoothly).
    void setBend(float cents) { m_bendTo = clampf(cents, -5.0f, 60.0f); }
    void setMute(bool mute) {
        if (mute != m_mute) {
            m_mute = mute;
            if (!m_released)
                setLoss(false);
        }
    }

    bool active() const { return m_active; }
    bool released() const { return m_released; }
    float level() const { return m_env; }

    inline float step() {
        if (!m_active)
            return 0.0f;
        // Bends glide (~10 ms) and retune the line.
        if (std::fabs(m_bendTo - m_bendCents) > 0.01f) {
            m_bendCents += (m_bendTo - m_bendCents) * m_bendK;
            if ((++m_tuneTick & 15) == 0)
                retune();
        }
        // Loop: read the line one period back, lose a little, write.
        const float y = read(m_delay);
        m_lp += m_lpA * (y - m_lp);
        float in = m_lp * m_loss;
        if (m_excLeft > 0) {
            m_e1 += m_ea * (m_imp - m_e1);
            m_e2 += m_ea * (m_e1 - m_e2);
            m_imp = 0;
            in += m_e2;
            --m_excLeft;
        }
        m_buf[m_w] = in;
        m_w = (m_w + 1) & kMask;
        // The pickups. With u the wave arriving at the bridge, the string's
        // velocity x samples from it is u(t + x) − u(t − x): the wave on its
        // way in and its inverted reflection. Read both pickups against one
        // reference, the neck's x (x = p·N/2, the loop N being a round
        // trip), so their relative timing is the string's own and mode h is
        // heard as sin(π·h·p) at each, with the right sign between them.
        const float xn = 0.5f * m_pNeck * m_delay, xb = 0.5f * m_pBridge * m_delay;
        const float n0 = read(1.0f), n1 = read(1.0f + 2.0f * xn);
        const float b0 = read(1.0f + xn - xb), b1 = read(1.0f + xn + xb);
        const float cb = (b0 - b1) * m_gBridge, cnRaw = (n0 - n1) * m_gNeck;
        // A pickup senses a stretch of string, not a point: the neck coil,
        // where the short wavelengths have spread, hears them smeared (a
        // one-pole near 2.2 kHz), and the two together are a little
        // rounder than the bridge alone (near 3 kHz).
        m_neckLp += m_neckA * (cnRaw - m_neckLp);
        const float cn = m_neckLp;
        m_bothLp += m_bothA * (cn + cb - m_bothLp);
        float out = m_pw[0] * cn + m_pw[1] * cb + m_pw[2] * 0.62f * m_bothLp + m_pw[3] * m_gOut * (cnRaw / m_gNeck - cb / m_gBridge);
        // The release thump and the knock.
        if (m_thumpEnv > 1e-5f) {
            float t = 0;
            for (int k = 0; k < 3; ++k) {
                const float v = m_tc[k] * m_t1[k] - m_tr2[k] * m_t2[k];
                m_t2[k] = m_t1[k];
                m_t1[k] = v;
                t += v;
            }
            m_knockLp += m_knockA * (m_noise.bipolar() * m_knock - m_knockLp);
            m_knock *= m_knockMul;
            out += t + 2.5f * m_knockLp;
            m_thumpEnv *= m_thumpMul;
        }
        m_env *= m_envMul;
        if (m_env < 3e-5f && m_thumpEnv <= 1e-5f && m_excLeft <= 0) {
            m_active = false;
            std::fill(std::begin(m_buf), std::end(m_buf), 0.0f);
            m_lp = m_neckLp = m_bothLp = 0;
            for (int k = 0; k < 3; ++k)
                m_t1[k] = m_t2[k] = 0;
        }
        return out;
    }

private:
    // 4-point Lagrange read d samples behind the write head (d >= 1).
    inline float read(float d) const {
        const float pos = float(m_w) - d;
        const float fl = std::floor(pos);
        const float f = pos - fl;
        const int i = int(fl);
        const float xm1 = m_buf[(i - 1) & kMask], x0 = m_buf[i & kMask], x1 = m_buf[(i + 1) & kMask],
                    x2 = m_buf[(i + 2) & kMask];
        // Lagrange on (-1, 0, 1, 2) at f.
        const float c0 = -f * (f - 1.0f) * (f - 2.0f) / 6.0f;
        const float c1 = (f + 1.0f) * (f - 1.0f) * (f - 2.0f) / 2.0f;
        const float c2 = -(f + 1.0f) * f * (f - 2.0f) / 2.0f;
        const float c3 = (f + 1.0f) * f * (f - 1.0f) / 6.0f;
        return c0 * xm1 + c1 * x0 + c2 * x1 + c3 * x2;
    }

    void setLoss(bool released, float fast = 0.0f) {
        float tau, a;
        if (released) {
            tau = fast > 0.0f ? std::min(0.01f, fast) : 0.01f; // the yarn
            a = 0.45f;
        } else if (m_mute) {
            tau = 0.07f; // the foam of the mute slider
            a = 0.42f;
        } else {
            tau = clampf(0.62f * std::pow(440.0f / m_f0, 0.5f), 0.22f, 2.0f);
            // Steel loses its highs faster up the keyboard, but slowly.
            a = clampf(0.05f * std::pow(440.0f / m_f0, 0.3f), 0.02f, 0.1f);
        }
        m_lpA = 1.0f - a;
        m_loss = std::exp(-1.0f / (m_f0 * tau));
        m_envMul = std::exp(-1.0f / (tau * m_rate));
        m_bendK = 1.0f - std::exp(-1.0f / (0.01f * m_rate));
        retune();
    }

    // The line's length for the pitch, less the loss filter's phase delay.
    void retune() {
        const float f = m_f0 * std::exp2(m_bendCents / 1200.0f);
        const float w = kTwoPi * f / m_rate;
        // One-pole y += A·(x − y): H = A / (1 − (1−A)z⁻¹).
        const float b = 1.0f - m_lpA;
        const float ph = std::atan2(b * std::sin(w), 1.0f - b * std::cos(w));
        const float lpDelay = ph / w;
        m_delay = clampf(m_rate / f - lpDelay, 2.0f, float(kLen - 4));
    }

    float m_buf[kLen] = {};
    int m_w = 0, m_tuneTick = 0;
    float m_rate = 48000, m_f0 = 220, m_vel = 0.5f, m_delay = 100;
    float m_lp = 0, m_lpA = 0.9f, m_loss = 0.999f, m_env = 0, m_envMul = 1;
    float m_bendCents = 0, m_bendTo = 0, m_bendK = 0.002f;
    float m_pBridge = 0.06f, m_pNeck = 0.15f, m_gBridge = 1, m_gNeck = 1, m_gOut = 1;
    float m_pw[4] = {1, 0, 0, 0};
    float m_neckLp = 0, m_bothLp = 0, m_neckA = 0.25f, m_bothA = 0.33f;
    float m_e1 = 0, m_e2 = 0, m_imp = 0, m_ea = 0.5f;
    int m_excLeft = 0;
    float m_t1[3] = {}, m_t2[3] = {}, m_tc[3] = {}, m_tr2[3] = {};
    float m_thumpEnv = 0, m_thumpMul = 0.99f;
    float m_knock = 0, m_knockMul = 0.99f, m_knockLp = 0, m_knockA = 0.05f;
    Rng m_noise;
    bool m_active = false, m_released = false, m_mute = false;
};

// One key of the instrument as a page plays it: two strings it alternates
// between, so a key (or a chord note moving to the next key) struck again
// while the last still rings lets that one go with its own thump rather
// than cutting it off.
struct Key {
    void init(float rate) {
        m_rate = rate;
        for (auto &s : m_s)
            s.init(rate);
        m_cur = 0;
        setPickup(0.5f, true);
    }
    void clear() {
        for (auto &s : m_s)
            s.clear();
    }
    void strike(float midi, float vel, uint32_t seed, bool mute) {
        if (m_s[m_cur].active())
            m_s[m_cur].release(m_s[m_cur].released() ? 0.0f : 0.012f);
        m_cur ^= 1;
        if (m_s[m_cur].active())
            m_s[m_cur].clear();
        m_s[m_cur].setPickups(m_w);
        m_s[m_cur].setBend(m_bend);
        m_s[m_cur].strike(midi, vel, seed, mute);
    }
    void release(float fast = 0.0f) {
        for (auto &s : m_s)
            s.release(fast);
    }
    // The selector, 0..1 over the four positions; instant (on a strike) or
    // crossfaded over ~25 ms.
    void setPickup(float sel, bool now = false) {
        const int p = pickupOf(sel);
        m_target[0] = p == Neck, m_target[1] = p == Bridge, m_target[2] = p == Both, m_target[3] = p == OutOfPhase;
        if (now)
            for (int k = 0; k < 4; ++k)
                m_w[k] = m_target[k];
    }
    void setBend(float cents) {
        m_bend = cents;
        for (auto &s : m_s)
            s.setBend(cents);
    }
    void setMute(bool mute) {
        for (auto &s : m_s)
            s.setMute(mute);
    }
    bool active() const { return m_s[0].active() || m_s[1].active(); }
    bool held() const { return m_s[m_cur].active() && !m_s[m_cur].released(); }

    // Renders [from, to) added into out, scaled by g.
    void render(float *out, int from, int to, float g) {
        // The selector's crossfade, once a block.
        const float k = 1.0f - std::exp(-float(to - from) / (0.025f * m_rate));
        for (int j = 0; j < 4; ++j)
            m_w[j] += (m_target[j] - m_w[j]) * k;
        for (auto &s : m_s)
            if (s.active()) {
                s.setPickups(m_w);
                for (int i = from; i < to; ++i)
                    out[i] += g * s.step();
            }
    }
    inline float step() {
        float y = 0;
        for (auto &s : m_s)
            if (s.active())
                y += s.step();
        return y;
    }
    void tickSelector(int n) {
        const float k = 1.0f - std::exp(-float(n) / (0.025f * m_rate));
        for (int j = 0; j < 4; ++j)
            m_w[j] += (m_target[j] - m_w[j]) * k;
        for (auto &s : m_s)
            s.setPickups(m_w);
    }

    String m_s[2];
    int m_cur = 0;
    float m_rate = 48000, m_bend = 0;
    float m_w[4] = {0, 0, 1, 0}, m_target[4] = {0, 0, 1, 0};
};

// The D6's output: the coil resonance, the tone rockers and the preamp, for
// one channel. tone 0 = Soft (dark), 0.5 = Medium (flat), 1 = Brilliant.
struct Rig {
    void init(float rate) {
        m_rate = rate;
        m_coil.set(4200.0f, 1.2f, rate);
        m_lp7.set(7000.0f, 0.7f, rate);
        m_hp.set(55.0f, 0.7f, rate);
        m_bright.set(2400.0f, 0.7f, rate);
        m_tone = -1;
        set(0.5f, 0.3f);
        clear();
    }
    void clear() {
        for (Svf *f : {&m_coil, &m_lp7, &m_hp, &m_soft, &m_bright})
            f->reset();
        m_dc = DcBlock{};
        m_last = 0;
    }
    void set(float tone, float drive) {
        tone = clampf(tone, 0.0f, 1.0f);
        if (std::fabs(tone - m_tone) > 0.004f) {
            m_tone = tone;
            const float soft = clampf(tone * 2.0f, 0.0f, 1.0f);
            m_soft.set(1100.0f * std::exp2(3.6f * soft), 0.72f, m_rate);
            m_brill = 1.1f * clampf(tone * 2.0f - 1.0f, 0.0f, 1.0f);
        }
        m_drive = 1.0f + 0.5f * clampf(drive, 0.0f, 1.0f);
    }
    inline float process(float x) {
        // Silent in and out: rest the filters at zero rather than let their
        // states sink into denormals.
        if (x == 0.0f && std::fabs(m_last) < 1e-12f) {
            if (m_last != 0.0f)
                clear();
            m_last = 0.0f;
            return 0.0f;
        }
        float y = m_lp7.step(m_coil.step(x).low).low;
        y = m_soft.step(y).low;
        y += m_brill * m_bright.step(y).high;
        y = m_hp.step(y).high;
        // The preamp, AC-coupled out (clipped spikes leave no offset).
        m_last = m_dc.step(fastTanh(m_drive * y) / m_drive);
        return m_last;
    }
    float m_rate = 48000, m_tone = 0.5f, m_brill = 0, m_drive = 1, m_last = 0;
    Svf m_coil, m_lp7, m_hp, m_soft, m_bright;
    DcBlock m_dc;
};

} // namespace tf::clavinet
