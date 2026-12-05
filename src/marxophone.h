#pragma once

// The Marxophone (Lead "Marxophone"), as physics: a fretless zither whose
// keys are strips of spring steel with a lead weight on the end, which
// bounce on a double course of steel strings for as long as they are held.
// (See docs/marxophone.md and docs/marxophone-research.md.)
//
//   the hammer   a mass on a spring (about 7.5 Hz). Pressing the key throws
//                it at the strings and moves where it would rest to a hair
//                above them, so every swing meets the course again: nothing
//                plays the tremolo, it is the collisions. A swing that small
//                rest height hardly matters to takes half the spring's
//                period (some 70 ms); as each bounce loses speed the hammer
//                takes nearer a whole one (some 120 ms), then no longer
//                reaches. Pressed deep, the strip rests past the strings
//                instead, and the bounces crowd together and die, as a
//                dropped ball's do. The finger's pressure is that depth.
//   the course   two steel strings a few cents apart, each a set of stiff
//                string modes, f_n = n f0 sqrt(1 + B n^2), with the decay
//                measured on recordings. The hammer feels the strings where
//                it lands and they feel it, sample by sample: a bounce on a
//                course already swinging is never the same twice.
//   the open     no string of a Marxophone has a damper. The rest of the
//   strings      zither, tuned to the key, rings with whatever is played.
//   the box      a shallow, light box on the table: little under 200 Hz, a
//                few broad modes, and a bright direct sound off the bridge.
//
// Header-only, allocation-free, fixed-size buffers; sleeps when silent.

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "dsp.h"

namespace tf::marx {

constexpr float kHammerHz = 7.45f; // the strip and its weight, swinging free

// Seconds a partial at `hz` takes to fall 60 dB: wire loses its top first.
inline float ringTime(float hz) { return 1.0f / (0.10f + 1.05e-4f * hz); }

// A double course and the hammer over it.
class Course {
public:
    static constexpr int kModes = 64; // per string
    static constexpr int kAll = 2 * kModes;

    void init(float rate, uint32_t seed) {
        m_rate = rate;
        m_dt = 1.0f / rate;
        m_rng = Rng(seed | 1u);
        silence();
    }
    void silence() {
        for (int i = 0; i < kAll; ++i)
            m_re[i] = m_im[i] = 0;
        m_live = m_held = false;
        m_x = kParked;
        m_v = 0;
        m_rest = m_restTo = kParked;
        m_env = 0;
        m_out[0] = m_out[1] = 0;
        m_top = kModes;
        m_designed = -100;
        m_mute = 0;
        m_grab = 0;
        m_strikes = 0;
        m_touch[0] = m_touch[1] = false;
    }

    // The key goes down on the course at `midi`. force 0..1; where 0 (the
    // hammer over the middle, round) to 1 (by the bridge, thin and wiry).
    void press(float midi, float force, float where, float depth) {
        if (!std::isfinite(midi))
            midi = 72.0f;
        force = std::isfinite(force) ? clampf(force, 0.0f, 1.0f) : 0.5f;
        where = std::isfinite(where) ? clampf(where, 0.0f, 1.0f) : 0.5f;
        m_midi = clampf(midi, 36.0f, 103.0f);
        m_beta = lerpf(0.205f, 0.155f, where);
        // Every strip is cut, bent and weighted by hand.
        m_w = kTwoPi * kHammerHz * (1.0f + 0.035f * m_rng.bipolar());
        if (!m_live)
            m_split = 2.2f + 1.8f * m_rng.unit();
        design();
        // Lead thrown at strings still swinging takes much of their swing.
        m_grab = 0;
        m_taken = true;
        if (m_live) {
            m_grab = kGrab;
            m_grabKeep = 1.0f - 0.75f / float(kGrab);
        }
        m_held = m_live = true;
        m_strikes = 0;
        m_clear = false;
        // The throw, from just over the strings so the note speaks at once.
        m_speed = 0.20f + 0.56f * force;
        // (Over their whole swing, if they still ring.)
        float swing = 0;
        for (int k = 0; k < kAll; ++k)
            swing = std::max(swing, std::sqrt(m_re[k] * m_re[k] + m_im[k] * m_im[k]));
        m_x = 1.2e-4f + std::min(1.6f * swing, 1.5e-3f);
        if (m_grab > 0) // what it takes, it takes before its own blow
            m_x = std::max(m_x, m_speed * 1.15f * float(kGrab) * m_dt);
        m_v = -m_speed;
        m_lean[0] = 4e-5f * m_rng.bipolar(); // one string of the pair always sits a hair proud
        m_lean[1] = -m_lean[0];
        setDepth(depth);
        m_rest = m_restTo;
    }
    // How deep the key is held, 0..1: the hammer's rest, above the strings
    // for a light or ordinary finger, past them for a hard one.
    void setDepth(float depth) {
        if (!m_held || !std::isfinite(depth))
            return;
        const float d = clampf((clampf(depth, 0.0f, 1.0f) - 0.35f) / 0.65f, -0.5f, 1.0f);
        const float a = d < 0.45f ? lerpf(0.30f, 0.16f, (d + 0.5f) / 0.95f) : lerpf(0.16f, -0.28f, (d - 0.45f) / 0.55f);
        m_restTo = a * kRefSpeed / m_w;
    }
    // The key comes up: the strip lifts the hammer clear; the strings ring on.
    void lift() { m_held = false; }
    // A finger or the palm on the strings, 0..1.
    void setMute(float m) {
        m = clampf(m, 0.0f, 1.0f);
        if (std::fabs(m - m_mute) > 0.02f || (m == 0.0f && m_mute != 0.0f)) {
            m_mute = m;
            design();
        }
    }
    void setPitch(float midi) {
        if (!std::isfinite(midi))
            return;
        midi = clampf(midi, 36.0f, 103.0f);
        if (std::fabs(midi - m_designed) < 0.002f)
            return;
        m_midi = midi;
        design();
    }
    float midi() const { return m_midi; }
    bool active() const { return m_live; }
    float level() const { return m_env; }
    int strikes() const { return m_strikes; }
    float hammer() const { return m_x; }

    // n samples of what each string does to the bridge, added, and of the
    // blows themselves (hit).
    void render(float *a, float *b, float *hit, int n) {
        if (!m_live)
            return;
        const float restGlide = 1.0f - std::exp(-m_dt / (m_held ? 0.018f : 0.010f));
        float peak = 0;
        // A string can only meet the hammer within its own swing of rest.
        float reach = 0;
        for (int i = 0; i < kAll; ++i)
            reach += std::fabs(m_im[i]) + std::fabs(m_re[i]);
        reach = std::min(reach, 2.5e-3f) + 2e-4f;
        for (int i = 0; i < n; ++i) {
            m_rest += restGlide * ((m_held ? m_restTo : kParked) - m_rest);
            // (Let go, the strip comes up against its stop and is still: the
            // stroke already on its way may land, no other.)
            m_v -= (m_w * m_w * (m_x - m_rest) + (m_held ? 0.9f : 95.0f) * m_v) * m_dt;
            m_x += m_v * m_dt;
            m_clear |= !m_held && m_v > 0 && m_x > reach;
            const bool near = m_x < reach && !m_clear;
            if (near)
                m_top = kModes;
            // So does every bounce, a little: the first stroke stays the
            // loudest however long the strings ring.
            if (m_v > 0)
                m_taken = false;
            else if (!m_taken && m_v < -0.06f && m_x < 1.5e-4f - m_v * float(kGrab) * m_dt) {
                m_taken = true;
                m_grab = kGrab;
                m_grabKeep = 1.0f - kTake / float(kGrab);
            }
            if (m_grab > 0) {
                --m_grab;
                for (int k = 0; k < kAll; ++k) {
                    m_re[k] *= m_grabKeep;
                    m_im[k] *= m_grabKeep;
                }
            }
            float y[2] = {0, 0}, o[2] = {0, 0};
            for (int s = 0; s < 2; ++s) {
                float *re = m_re + s * kModes, *im = m_im + s * kModes;
                const float *c = m_c + s * kModes, *d = m_s + s * kModes;
                const float *ph = m_phi + s * kModes, *br = m_bridge + s * kModes;
                float yy = 0, oo = 0;
                const int top = m_top;
                for (int k = 0; k < top; ++k) {
                    const float r = re[k] * c[k] - im[k] * d[k];
                    const float q = re[k] * d[k] + im[k] * c[k];
                    re[k] = r;
                    im[k] = q;
                    yy += ph[k] * q;
                    oo += br[k] * q;
                }
                y[s] = yy;
                o[s] = oo;
            }
            if (near)
                for (int s = 0; s < 2; ++s) {
                    const float p = y[s] + m_lean[s] - m_x;
                    if (p <= 0) {
                        m_touch[s] = false;
                        continue;
                    }
                    // Solved with what the force itself moves this sample, so
                    // hard metal on wire stays stable.
                    // Lead on a round wire: stiffer the deeper it bites.
                    const float stiff = kStiff * std::sqrt(p);
                    const float f = stiff * p / (1.0f + stiff * m_dt * m_dt * (m_give[s] + 1.0f / kMass));
                    hit[i] += f;
                    if (!m_touch[s]) {
                        m_touch[s] = true;
                        m_strikes += s == 0;
                    }
                    // Lead gives back less than it takes.
                    m_v += f * (m_v > 0 ? kBack : 1.0f) * m_dt / kMass;
                    const float kick = f * m_dt;
                    float *re = m_re + s * kModes;
                    const float *pu = m_push + s * kModes;
                    for (int k = 0; k < kModes; ++k)
                        re[k] -= pu[k] * kick;
                }
            a[i] += o[0];
            b[i] += o[1];
            peak = std::max(peak, std::fabs(o[0]) + std::fabs(o[1]));
        }
        m_env = std::max(peak, m_env * std::exp(-float(n) / (0.05f * m_rate)));
        // Modes that have died cost nothing until the next bounce.
        auto quiet = [this](int k) {
            const float e = m_re[k] * m_re[k] + m_im[k] * m_im[k];
            const float f = m_re[k + kModes] * m_re[k + kModes] + m_im[k + kModes] * m_im[k + kModes];
            const float g = m_bridge[k] * m_bridge[k];
            return (e + f) * g < kSilent * kSilent;
        };
        while (m_top > 4 && quiet(m_top - 1)) {
            --m_top;
            m_re[m_top] = m_im[m_top] = m_re[m_top + kModes] = m_im[m_top + kModes] = 0;
        }
        if (!m_held && m_x > 0.5f * kParked && m_env < 2.0f * kSilent)
            silence();
    }

private:
    static constexpr int kGrab = 60;          // samples
    static constexpr float kTake = 0.30f;     // of the strings' swing, what each bounce takes (as a log)
    static constexpr float kParked = 9e-3f;   // m: the hammer with no finger on its key
    static constexpr float kRefSpeed = 0.5f;  // m/s
    static constexpr float kMass = 6.0e-3f;   // kg
    static constexpr float kStiff = 4.0e7f;   // N/m^1.5: lead on wire
    static constexpr float kBack = 0.80f;     // of the push back, what the hammer keeps
    static constexpr float kSilent = 3e-6f;

    void design() {
        m_designed = m_midi;
        const float f0 = midiToHz(m_midi);
        // The zither's own wire: .028 in. at C4 to .014 at C6, sounding some
        // 40 cm to 18: half its mass (what each mode moves), its stiffness.
        const float up = clampf((m_midi - 60.0f) / 24.0f, -1.0f, 1.6f);
        const float gauge = 0.711e-3f * std::exp2(-up), length = 0.40f * std::exp2(-1.15f * up);
        const float mass = 0.5f * 7850.0f * 0.25f * kPi * gauge * gauge * length;
        const float stiff = 3.2e-4f * std::exp2(0.6f * up);
        // Tuned by ear: the strong third partial on its place, not the
        // faint fundamental, a couple of cents under it.
        const float norm = 1.0f / std::sqrt(1.0f + 9.0f * stiff);
        for (int s = 0; s < 2; ++s) {
            const float f = f0 * std::exp2((s ? 0.5f : -0.5f) * m_split / 1200.0f);
            float give = 0;
            for (int n = 1; n <= kModes; ++n) {
                const int k = s * kModes + n - 1;
                float hz = f * float(n) * std::sqrt(1.0f + stiff * (s ? 1.05f : 1.0f) * float(n * n)) * norm;
                if (hz > 0.42f * m_rate || hz > 18500.0f) {
                    m_c[k] = m_s[k] = m_phi[k] = m_push[k] = m_bridge[k] = 0;
                    m_re[k] = m_im[k] = 0;
                    continue;
                }
                // (No two wires are drawn alike: the second's partials each a
                // cent or so off, so the pair never beats in step.)
                if (s)
                    hz *= 1.0f + 7e-4f * std::sin(float(n * n) * 2.4f + 1.1f * float(n));
                const float w = kTwoPi * hz;
                float t60 = ringTime(hz) * (s ? 0.86f : 1.0f);
                if (m_mute > 0.01f)
                    t60 = 1.0f / (1.0f / t60 + m_mute * m_mute * (9.0f + 0.006f * hz));
                const float keep = std::exp(-6.9078f * m_dt / t60);
                m_c[k] = keep * std::cos(w * m_dt);
                m_s[k] = keep * std::sin(w * m_dt);
                m_phi[k] = std::sin(kPi * float(n) * m_beta);
                m_push[k] = m_phi[k] / (mass * w);
                m_bridge[k] = (n & 1 ? 1.0f : -1.0f) * float(n) * f0 * std::pow(hz / 2000.0f, 0.50f);
                give += m_phi[k] * m_phi[k] / mass;
            }
            m_give[s] = give;
        }
    }
    alignas(32) float m_re[kAll] = {}, m_im[kAll] = {};
    alignas(32) float m_c[kAll] = {}, m_s[kAll] = {};
    alignas(32) float m_phi[kAll] = {}, m_push[kAll] = {}, m_bridge[kAll] = {};
    float m_give[2] = {0, 0}, m_lean[2] = {0, 0}, m_out[2] = {0, 0};
    float m_rate = 48000, m_dt = 1.0f / 48000;
    Rng m_rng;
    float m_midi = 72, m_designed = -100, m_beta = 0.17f, m_split = 3.0f, m_mute = 0;
    float m_w = 47, m_x = kParked, m_v = 0, m_rest = kParked, m_restTo = kParked, m_speed = 0.5f;
    float m_env = 0, m_grabKeep = 1;
    int m_top = kModes, m_strikes = 0, m_grab = 0;
    bool m_live = false, m_held = false, m_touch[2] = {false, false}, m_taken = false, m_clear = false;
};

// The box: a shallow board on a table. Little of a string's fundamental gets
// out of it; the wire's middle and top do.
class Box {
public:
    void init(float rate) {
        // hz, Q, gain, pan
        static constexpr float spec[kModes][4] = {
            {236, 5, 0.27f, 0.0f},    {388, 7, 0.40f, -0.3f},   {531, 13, -0.14f, 0.4f},  {815, 7, 0.28f, -0.5f},
            {1012, 12, -0.34f, 0.5f}, {1391, 10, 0.50f, -0.4f}, {1822, 9, -0.48f, 0.5f},  {2340, 9, 0.48f, -0.5f},
            {3120, 8, -0.34f, 0.5f},  {4300, 6, 0.26f, -0.4f},  {5900, 5, -0.24f, 0.4f},  {8300, 3, 0.26f, -0.3f},
        };
        for (int i = 0; i < kModes; ++i) {
            m_f[i].set(spec[i][0], spec[i][1], rate);
            m_gl[i] = spec[i][2] / spec[i][1] * (1.0f - 0.6f * spec[i][3]);
            m_gr[i] = spec[i][2] / spec[i][1] * (1.0f + 0.6f * spec[i][3]);
        }
        m_hpA.set(950.0f, 0.62f, rate);
        m_hpB.set(950.0f, 0.62f, rate);
        // What a blow itself sets going: the board and the frame under the
        // hammers, and the strip's own steel.
        // hz, Q, gain, pan
        static constexpr float blow[kBlows][4] = {
            {187, 18, 0.08f, 0.2f},    {263, 22, 0.20f, -0.3f},   {390, 25, 1.4f, 0.3f},    {612, 28, 1.0f, -0.2f},
            {2310, 60, 0.10f, 0.5f},  {3470, 75, 0.12f, -0.6f}, {5190, 90, 0.14f, 0.6f},  {6420, 95, 0.14f, -0.5f},
            {7850, 100, 0.14f, 0.5f}, {9730, 100, 0.12f, -0.6f},
        };
        for (int i = 0; i < kBlows; ++i) {
            m_b[i].set(blow[i][0], blow[i][1], rate);
            m_bl[i] = kBlow * blow[i][2] * (1.0f - 0.6f * blow[i][3]);
            m_br[i] = kBlow * blow[i][2] * (1.0f + 0.6f * blow[i][3]);
        }
        m_rattle.set(7200.0f, 0.7f, rate);
        m_rattleFall = std::exp(-1.0f / (0.045f * rate));
        clear();
    }
    void clear() {
        for (auto &f : m_f)
            f.reset();
        m_hpA.reset();
        m_hpB.reset();
        for (auto &f : m_b)
            f.reset();
        m_rattle.reset();
        m_shake = m_lean = 0;
    }
    inline void step(float a, float b, float hit, float &l, float &r) {
        const float in = a + b;
        float sl = 0, sr = 0;
        for (int i = 0; i < kModes; ++i) {
            const float x = m_f[i].step(in).band;
            sl += x * m_gl[i];
            sr += x * m_gr[i];
        }
        for (int i = 0; i < kBlows; ++i) {
            const float x = m_b[i].step(hit).band;
            sl += x * m_bl[i];
            sr += x * m_br[i];
        }
        // Strips, pins and frame, loose in their slots, shaken a moment.
        // (By blows, not by a hammer left resting on the strings.)
        m_lean += 0.004f * (hit - m_lean);
        m_shake = std::max(m_shake * m_rattleFall, hit - m_lean);
        const float z = kRattle * m_rattle.step(m_rng.bipolar() * m_shake).band;
        sl += z;
        sr += z;
        const float ha = m_hpA.step(a).high, hb = m_hpB.step(b).high;
        l = sl + kDirect * (0.62f * ha + 0.38f * hb);
        r = sr + kDirect * (0.38f * ha + 0.62f * hb);
    }

private:
    static constexpr int kModes = 12;
    static constexpr int kBlows = 10;
    static constexpr float kDirect = 0.80f, kBlow = 0.006f, kRattle = 0.006f;
    Svf m_f[kModes], m_b[kBlows], m_hpA, m_hpB, m_rattle;
    float m_bl[kBlows] = {}, m_br[kBlows] = {};
    float m_gl[kModes] = {}, m_gr[kModes] = {};
    float m_shake = 0, m_lean = 0, m_rattleFall = 0.99f;
    Rng m_rng{0x6d617278u};
};

// One key of the zither: its course and hammer, heard through the box.
class Key {
public:
    void init(float rate, uint32_t seed) {
        m_rate = rate;
        m_course.init(rate, seed);
        m_box.init(rate);
        for (auto &f : m_hi)
            f.set(2600.0f, 0.6f, rate);
        m_toneGlide = 1.0f - std::exp(-1.0f / (0.004f * rate));
        m_tail = 0;
    }
    void silence() {
        m_course.silence();
        m_box.clear();
        for (auto &f : m_hi)
            f.reset();
        m_tail = 0;
    }
    Course &course() { return m_course; }
    void press(float midi, float force, float where, float depth) {
        if (!std::isfinite(midi))
            midi = 72.0f;
        force = std::isfinite(force) ? clampf(force, 0.0f, 1.0f) : 0.5f;
        depth = std::isfinite(depth) ? depth : 0.5f;
        m_course.press(midi, force, where, depth);
        // Harder and nearer the bridge are brighter: a hammer's blow set apart
        // from its bounces, which are as bright as they fall.
        // (A tilt, not a boost: what the top gains the whole gives back.)
        const float touch = kTouch * (force - 0.55f);
        const float place = kPlace * (clampf(std::isfinite(where) ? where : 0.5f, 0.0f, 1.0f) - 0.45f);
        m_toneTo = dbToGain(touch + place) - 1.0f;
        m_evenTo = dbToGain(-0.2f * touch - 0.2f * place);
        if (!active()) {
            m_tone = m_toneTo;
            m_even = m_evenTo;
        }
        m_pan = clampf((midi - 72.0f) / 40.0f, -0.35f, 0.35f); // where its strings lie
    }
    bool active() const { return m_course.active() || m_tail > 0; }
    void render(float *l, float *r, int n, float gain, float pan) {
        if (!active())
            return;
        float a[64], b[64], hit[64];
        const float p = clampf(pan + m_pan, -0.8f, 0.8f);
        gain *= dbToGain(-0.15f * std::max(0.0f, m_course.midi() - 73.0f)) / kScale; // as loud all the way up
        const float gl = gain * (1.0f - 0.5f * p), gr = gain * (1.0f + 0.5f * p);
        for (int at = 0; at < n; at += 64) {
            const int m = std::min(64, n - at);
            std::fill(a, a + m, 0.0f);
            std::fill(b, b + m, 0.0f);
            std::fill(hit, hit + m, 0.0f);
            m_course.render(a, b, hit, m);
            for (int i = 0; i < m; ++i) {
                float x, y;
                m_tone += m_toneGlide * (m_toneTo - m_tone);
                m_even += m_toneGlide * (m_evenTo - m_even);
                a[i] = m_even * (a[i] + m_tone * m_hi[0].step(a[i]).high);
                b[i] = m_even * (b[i] + m_tone * m_hi[1].step(b[i]).high);
                m_box.step(a[i], b[i], hit[i], x, y);
                l[at + i] += x * gl;
                r[at + i] += y * gr;
            }
        }
        m_tail = m_course.active() ? int(0.1f * m_rate) : std::max(0, m_tail - n);
        if (!active())
            m_box.clear();
    }

private:
    static constexpr float kScale = 0.1f; // the bridge's push of an ordinary note
    Course m_course;
    Box m_box;
    static constexpr float kTouch = 9.0f, kPlace = 11.0f; // dB over 2.6 kHz, softest to hardest, lowest to highest
    Svf m_hi[2];
    float m_tone = 0, m_toneTo = 0, m_even = 1, m_evenTo = 1, m_toneGlide = 0.005f;
    float m_rate = 48000, m_pan = 0;
    int m_tail = 0;
};

// Every other string of the zither, undamped: fifteen melody courses up the
// scale and four chords in the bass, ringing with what the bridge is given.
class OpenStrings {
public:
    static constexpr int kStrings = 31, kPartials = 16, kAll = 512;
    void init(float rate) {
        m_rate = rate;
        silence();
    }
    void silence() {
        for (int i = 0; i < kAll; ++i)
            m_re[i] = m_im[i] = 0;
        m_level = 0;
    }
    void tune(const float *midi, int count) {
        Rng rng(0x7a697468u);
        for (int i = 0; i < kAll; ++i)
            m_c[i] = m_s[i] = m_in[i] = m_l[i] = m_r[i] = 0;
        for (int s = 0; s < std::min(count, kStrings); ++s) {
            const float f0 = midiToHz(midi[s] + 0.03f * rng.bipolar());
            const float pan = 0.9f * rng.bipolar();
            for (int n = 1; n <= kPartials; ++n) {
                const int k = s * kPartials + n - 1;
                const float hz = f0 * float(n) * std::sqrt(1.0f + 3.5e-4f * float(n * n));
                if (hz > 0.4f * m_rate)
                    continue;
                const float keep = std::exp(-6.9078f / (ringTime(hz) * 1.15f * m_rate));
                m_c[k] = keep * std::cos(kTwoPi * hz / m_rate);
                m_s[k] = keep * std::sin(kTwoPi * hz / m_rate);
                m_in[k] = (1.0f - keep) * (rng.next() & 1 ? 1.0f : -1.0f);
                m_l[k] = 1.0f - 0.8f * pan;
                m_r[k] = 1.0f + 0.8f * pan;
            }
        }
    }
    bool ringing() const { return m_level > 1e-6f; }
    void render(const float *in, float *l, float *r, int n, float gain) {
        float peak = 0;
        for (int i = 0; i < n; ++i) {
            const float x = in[i];
            float sl = 0, sr = 0;
            for (int k = 0; k < kAll; ++k) {
                const float a = m_re[k] * m_c[k] - m_im[k] * m_s[k] + x * m_in[k];
                const float b = m_re[k] * m_s[k] + m_im[k] * m_c[k];
                m_re[k] = a;
                m_im[k] = b;
                sl += b * m_l[k];
                sr += b * m_r[k];
            }
            l[i] += sl * gain;
            r[i] += sr * gain;
            peak = std::max(peak, std::fabs(sl) + std::fabs(sr) + std::fabs(x));
        }
        m_level = std::max(peak, m_level * std::exp(-float(n) / (0.05f * m_rate)));
        if (!ringing())
            silence();
    }

private:
    alignas(32) float m_re[kAll] = {}, m_im[kAll] = {}, m_c[kAll] = {}, m_s[kAll] = {};
    alignas(32) float m_in[kAll] = {}, m_l[kAll] = {}, m_r[kAll] = {};
    float m_rate = 48000, m_level = 0;
};

} // namespace tf::marx
