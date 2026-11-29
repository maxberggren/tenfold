#pragma once

// The Japanese koto, as physics (Arp "koto", Lead "Koto"):
//   the string   one of thirteen long (about 1.8 m in all) strings of silk, or
//                today tetron, at low tension over a movable bridge (ji): the
//                part right of the ji sounds the note, a waveguide loop whose
//                losses take the upper partials quickly (silk's internal
//                friction) while the fundamental rings for seconds. Its low
//                tension shows: a firm pluck starts a few cents sharp and
//                settles (tension modulation).
//   the back     the stretch of the same string left of the ji, to the far
//                bridge, is not stopped: it rings quietly at its own,
//                unrelated pitch, fed through the ji, a faint metallic halo
//                behind every note. The left hand pressing there damps it.
//   the tsume    ivory (now plastic) picks on the thumb, index and middle
//                finger, striking a couple of centimetres from the fixed
//                bridge (ryūkaku): a released triangle very near the end, so
//                nearly every harmonic speaks, its corner barely rounded by
//                the hard pick, and the pick's own sharp click.
//   the hand     oshide: the left hand pressing the string left of the ji
//                raises its tension and the note, by a semitone or a whole
//                tone, with the lag of a hand pushing a string; ato-oshi is
//                that press after the pluck (a bend up into the note), yuri
//                the press rocked to and fro (a vibrato that only rises).
//   the body     a long hollow box of paulownia (kiri), arched top, two holes
//                underneath: a light, soft wood, so a bright but lightly
//                coloured radiation, plank modes from about 100 Hz up and a
//                weaker air mode, no guitar-like boom.
//
// Header-only, allocation-free, fixed-size buffers; sleeps when silent.

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "dsp.h"
#include "plucked.h"

namespace tf::koto {

using plucked::Loop;
using plucked::Mode;
using plucked::Stroke;

// The kiri box. Shared by every string (Arp's bus) or one per player (Lead).
struct Body {
    static constexpr int kModes = 9;
    Mode m[kModes];
    OnePoleLp directLp;
    float dHp = 0, dHp1 = 0;
    void init(float rate) {
        // hz, Q, gain, pan (see docs/koto-research.md: inf from the box's size
        // and paulownia's stiffness; no published koto modal table).
        static const float spec[kModes][4] = {
            {108.0f, 9.0f, 0.40f, 0.0f},   {176.0f, 12.0f, 0.55f, -0.3f}, {262.0f, 14.0f, -0.45f, 0.4f},
            {371.0f, 16.0f, 0.42f, -0.5f}, {505.0f, 17.0f, -0.36f, 0.5f}, {690.0f, 17.0f, 0.32f, -0.4f},
            {960.0f, 15.0f, -0.24f, 0.4f}, {1380.0f, 12.0f, 0.18f, -0.3f}, {2250.0f, 8.0f, 0.12f, 0.3f},
        };
        for (int i = 0; i < kModes; ++i)
            m[i].set(spec[i][0], spec[i][1], spec[i][2], spec[i][3], rate);
        directLp.set(9000.0f, rate);
    }
    void clear() {
        for (auto &x : m)
            x.f.reset();
        directLp.y = 0;
        dHp = dHp1 = 0;
    }
    // The bridge's push in; the box's radiation out. A light, stiff-for-its-
    // weight plank radiates its bridge directly more than a guitar's top.
    inline void step(float inL, float inR, float &l, float &r) {
        const float mono = 0.5f * (inL + inR);
        float sl = 0, sr = 0;
        for (auto &x : m) {
            const float b = x.f.step(mono).band * x.k;
            sl += b * x.gl;
            sr += b * x.gr;
        }
        const float lpl = directLp.step(mono);
        dHp = 0.99f * (dHp + lpl - dHp1);
        dHp1 = lpl;
        l = sl + 0.8f * dHp + 0.25f * (inL - mono);
        r = sr + 0.8f * dHp + 0.25f * (inR - mono);
    }
    void process(const float *inL, const float *inR, float *outL, float *outR, int n) {
        for (int i = 0; i < n; ++i) {
            float l, r;
            step(inL[i], inR[i], l, r);
            outL[i] += l;
            outR[i] += r;
        }
    }
};

// One koto string, sounding part and back part, plucked by a tsume.
class String {
public:
    void init(float rate) {
        m_rate = rate;
        m_dGlide = 1.0f - std::exp(-1.0f / (0.0015f * rate));
        m_gGlide = 1.0f - std::exp(-1.0f / (0.004f * rate));
        m_clickBp.set(5200.0f, 1.4f, rate);
        m_clickFall = std::exp(-1.0f / (0.00045f * rate));
        m_bloomFall = std::exp(-1.0f / (0.11f * rate));
        m_envFall = std::exp(-1.0f / (0.03f * rate));
        // The hand's push on the string: a critically damped spring, about
        // 70 ms to get there.
        m_pressW = kTwoPi * 7.0f / rate;
        clear();
    }
    void clear() {
        m_main.clear();
        m_back.clear();
        m_stroke = Stroke{};
        m_live = false;
        m_env = 0;
        m_press = m_pressVel = m_pressTarget = 0;
        m_click = 0;
        m_bloom = 0;
        m_prev = 0;
        m_damp = 0;
        m_count = 0;
        m_quiet = 0;
        m_clickBp.reset();
    }
    // A tsume pluck at `midi`: force 0..1, where 0 (toward the ji, rounder)
    // to 1 (right at the fixed bridge, the bright classic tone).
    void pluck(float midi, float force, float where, uint32_t seed) {
        force = std::isfinite(force) ? clampf(force, 0.0f, 1.0f) : 0.5f;
        where = std::isfinite(where) ? clampf(where, 0.0f, 1.0f) : 0.5f;
        if (!std::isfinite(midi))
            midi = 62.0f;
        Rng r(seed | 1u);
        const bool fresh = !m_live;
        m_midi = clampf(midi, 33.0f, 100.0f);
        m_damp = 0;
        if (fresh) {
            m_press = m_pressVel = 0;
            // Where this string's ji stands sets the back part's pitch.
            m_backRatio = 1.55f + 1.1f * r.unit();
        }
        const float hz = midiToHz(m_midi);
        // Silk: long fundamental, fast upper partials.
        const float t60 = clampf(5.5f * std::pow(150.0f / hz, 0.5f), 1.2f, 7.0f);
        m_main.design(hz, m_rate, t60, 0.9f, 3000.0f);
        m_back.design(hz * m_backRatio, m_rate, 2.5f, 0.35f, 3000.0f);
        m_designMidi = m_midi;
        m_tilt = dbToGain(clampf(0.35f * (m_midi - 57.0f), 0.0f, 8.0f));
        m_bloom = 0.4f * force; // semitones sharp at the strike
        retune();
        if (fresh) {
            m_main.snap();
            m_back.snap();
        }
        m_main.gScaleTarget = m_back.gScaleTarget = 1.0f;
        // The pick lands on a ringing string: what rang is stopped there.
        if (!fresh)
            m_main.grab(0.55f, 0.0012f, m_rate);
        const float beta = lerpf(0.16f, 0.035f, where) * (0.95f + 0.1f * r.unit());
        const float pickHz = lerpf(3500.0f, 11000.0f, 0.45f * where + 0.55f * force);
        m_stroke.start(m_rate / hz, beta, 0.2f + 0.8f * force, pickHz, m_rate, 0);
        m_click = (0.03f + 0.09f * force) * (0.6f + 0.4f * where);
        m_live = true;
    }
    // The base pitch (Lead's neck, with its vibrato and bends), semitones.
    void setPitch(float midi) {
        if (!std::isfinite(midi))
            return;
        m_midi = clampf(midi, 33.0f, 100.0f);
        if (std::fabs(m_midi - m_designMidi) > 2.5f) {
            m_designMidi = m_midi;
            const float hz = midiToHz(m_midi);
            const float t60 = clampf(5.5f * std::pow(150.0f / hz, 0.5f), 1.2f, 7.0f);
            m_main.design(hz, m_rate, t60, 0.9f, 3000.0f);
            m_back.design(hz * m_backRatio, m_rate, 2.5f, 0.35f, 3000.0f);
        }
    }
    // Oshide: how far the left hand presses the note up, in semitones.
    void setPress(float semitones) { m_pressTarget = std::isfinite(semitones) ? clampf(semitones, -0.5f, 2.5f) : 0.0f; }
    float press() const { return m_press; }
    // The back string's share of the last sample (to place it apart).
    float lastBack() const { return m_lastBack; }
    // Let the note go: the hand stills the string over `seconds`.
    void damp(float seconds) {
        m_damp = std::max(seconds, 0.02f);
        m_main.gScaleTarget = std::pow(10.0f, -3.0f / (m_damp * m_main.hz));
        m_back.gScaleTarget = std::pow(10.0f, -3.0f / (m_damp * m_back.hz));
    }
    bool active() const { return m_live; }
    float level() const { return m_env; }

    // One sample of the bridge's push.
    inline float step() {
        if (!m_live)
            return 0.0f;
        // The press, a spring toward where the hand wants it.
        const float acc = m_pressW * m_pressW * (m_pressTarget - m_press) - 2.0f * m_pressW * m_pressVel;
        m_pressVel += acc;
        m_press += m_pressVel;
        m_bloom *= m_bloomFall;
        if ((++m_count & 15) == 0)
            retune();
        const float x = m_main.tick(m_stroke.next(), m_dGlide, m_gGlide);
        float out = (x - m_prev) * (m_main.d * 0.11f);
        m_prev = x;
        // The back part, fed through the ji; the pressing hand damps it.
        const float b = m_back.tick(0.05f * out, m_dGlide, m_gGlide);
        out += 0.5f * b;
        if (m_click > 1e-5f) {
            out += m_clickBp.step(m_noise.bipolar()).band * m_click;
            m_click *= m_clickFall;
        }
        // The upper strings speak as loud as the lower ones to the ear:
        // thinner-sounding but driving the box nearer its middle.
        out *= m_tilt;
        m_lastBack = 0.5f * b * m_tilt;
        const float a = std::fabs(out);
        m_env = a > m_env ? a : m_env * m_envFall;
        if (m_env < 1e-5f && !m_stroke.busy() && m_click < 1e-5f && (++m_quiet > 2048)) {
            clear();
            return out;
        }
        if (m_env >= 1e-5f)
            m_quiet = 0;
        return out;
    }

private:
    void retune() {
        const float p = m_midi + m_press + m_bloom;
        m_main.retune(midiToHz(p), m_rate);
        m_back.retune(midiToHz(p) * m_backRatio, m_rate);
        const float touch = clampf(std::fabs(m_press) / 0.3f, 0.0f, 1.0f);
        if (m_damp <= 0)
            m_back.gScaleTarget = 1.0f - 0.004f * touch;
    }

    float m_rate = 48000;
    Loop m_main, m_back;
    Stroke m_stroke;
    Svf m_clickBp;
    Rng m_noise{0x6b6f746fu};
    float m_midi = 62, m_designMidi = -100, m_backRatio = 2.0f;
    float m_dGlide = 0.01f, m_gGlide = 0.01f;
    float m_press = 0, m_pressVel = 0, m_pressTarget = 0, m_pressW = 0.001f;
    float m_bloom = 0, m_bloomFall = 0.999f;
    float m_click = 0, m_clickFall = 0.95f;
    float m_env = 0, m_envFall = 0.9997f;
    float m_prev = 0, m_damp = 0, m_tilt = 1.0f, m_lastBack = 0;
    uint32_t m_count = 0;
    int m_quiet = 0;
    bool m_live = false;
};

// One koto player for the Lead page: a string, and its own box.
class Solo {
public:
    void init(float rate) {
        m_str.init(rate);
        m_body.init(rate);
        m_rate = rate;
        silence();
    }
    void silence() {
        m_str.clear();
        m_body.clear();
        m_env = 0;
        m_tail = 0;
    }
    String &string() { return m_str; }
    bool active() const { return m_str.active() || m_tail > 0; }
    float level() const { return m_env; }
    void render(float *l, float *r, int n, float gain, float pan) {
        if (!active())
            return;
        const float gl = gain * (1.0f - 0.3f * pan), gr = gain * (1.0f + 0.3f * pan);
        float peak = 0;
        for (int i = 0; i < n; ++i) {
            const float x = m_str.step(), back = m_str.lastBack();
            float bl, br;
            // The sounding string a little right, its back part left of the
            // bridge a little left: where they lie on the box.
            m_body.step(x - 1.6f * back, x + 0.4f * back, bl, br);
            l[i] += bl * gl;
            r[i] += br * gr;
            peak = std::max(peak, std::fabs(bl) + std::fabs(br));
        }
        m_env = std::max(peak * gain, m_env * std::exp(-float(n) / (0.05f * m_rate)));
        // The box rings a moment after the string sleeps.
        if (m_str.active())
            m_tail = int(0.15f * m_rate);
        else
            m_tail = std::max(0, m_tail - n);
        if (!active())
            m_body.clear();
    }

private:
    String m_str;
    Body m_body;
    float m_rate = 48000, m_env = 0;
    int m_tail = 0;
};

} // namespace tf::koto
