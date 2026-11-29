#pragma once

// The Arabic oud, as physics (Lead "Oud"):
//   the courses  five double courses of gut-like nylon (wound basses, plain
//                trebles) on a short fretless neck, tuned C2 F2 A2 D3 G3 C4
//                (the Arabic tuning, a fourth apart with one third). Each note
//                sounds on a course: two strings a cent or two apart, each its
//                own waveguide loop with a frequency-dependent loss filter
//                fitted to the course's measured-by-ear decay (the oud's short,
//                dry ring next to a guitar's: low tension, light top, gut-like
//                damping of the upper partials). The two strings of a course
//                beat slowly against each other, and the risha catches them a
//                fraction of a millisecond apart.
//   the risha    the long plectrum (eagle feather once, now horn or plastic):
//                a triangular displacement released at the stroke point, the
//                corner rounded by the quill's width (its comb notches are the
//                stroke position's), a down stroke and an up stroke of
//                opposite polarity and slightly different weight, and the
//                quill's own release tick. A held, firmly pressed note is
//                played in risha tremolo: alternating strokes at 9–17 Hz on
//                the still-ringing course, each stroke briefly stopping the
//                string it catches, as the quill does.
//   the hand     fretless: the pitch follows the finger continuously, so a
//                legato note is a slide on the same stroke; the twist bends by
//                quarter tones (maqam's neutral steps); a flat finger is the
//                heel of the right hand resting on the strings (muted "kitm").
//   the body     a bowl back of thin glued staves with a light, three-barred
//                spruce top and rosettes: a strong Helmholtz air mode (A0
//                ~125 Hz) and the top's breathing mode (T1 ~215 Hz, opposite
//                polarity, so the two leave a dip between them), then the
//                dense, lightly damped top and bowl modes that give the oud its
//                dark, woody, nasal middle, and little radiation above ~3 kHz.
//
// Header-only, allocation-free, fixed-size buffers; sleeps when silent.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "dsp.h"
#include "plucked.h"

namespace tf::oud {

using plucked::Loop;
using plucked::Stroke;
using plucked::Mode;

// The bowl-back body: Helmholtz air mode, the top's breathing mode in
// opposite phase, then the top and bowl modes that colour the middle.
struct Body {
    static constexpr int kModes = 10;
    Mode m[kModes];
    OnePoleLp directLp, directLpB;
    float dHp = 0, dHp1 = 0, eHp = 0, eHp1 = 0;
    void init(float rate, uint32_t seed) {
        Rng r(seed | 1u);
        // hz, Q, gain, pan: A0, T1, then top / bowl modes (see docs/oud-research.md).
        static const float spec[kModes][4] = {
            {124.0f, 8.0f, 1.10f, 0.0f},  {214.0f, 9.0f, -0.80f, 0.0f}, {298.0f, 10.0f, 0.42f, -0.5f},
            {405.0f, 21.0f, 0.36f, 0.35f},  {548.0f, 23.0f, -0.30f, -0.3f}, {742.0f, 24.0f, 0.24f, 0.35f},
            {1010.0f, 22.0f, -0.30f, -0.35f}, {1430.0f, 20.0f, 0.24f, 0.3f}, {2050.0f, 16.0f, -0.10f, -0.3f},
            {2900.0f, 11.0f, 0.06f, 0.3f},
        };
        for (int i = 0; i < kModes; ++i) {
            const float jit = 1.0f + 0.025f * r.bipolar();
            m[i].set(spec[i][0] * jit, spec[i][1], spec[i][2], spec[i][3], rate);
        }
        directLp.set(4500.0f, rate);
        directLpB.set(4500.0f, rate);
    }
    void clear() {
        for (auto &x : m)
            x.f.reset();
        directLp.y = directLpB.y = 0;
        dHp = dHp1 = eHp = eHp1 = 0;
    }
    // The two strings of the course push the bridge at slightly different
    // places: the modes hear their sum, the top's direct radiation each
    // a little to its own side.
    inline void step(float forceA, float forceB, float &l, float &r) {
        const float force = forceA + forceB;
        float sl = 0, sr = 0;
        for (auto &x : m) {
            const float b = x.f.step(force).band * x.k;
            sl += b * x.gl;
            sr += b * x.gr;
        }
        // The top's own radiation of the bridge, above the modes: high-passed,
        // and falling past 3 kHz (a light top behind a rosette).
        const float la = directLp.step(forceA), lb = directLpB.step(forceB);
        dHp = 0.985f * (dHp + la - dHp1);
        dHp1 = la;
        eHp = 0.985f * (eHp + lb - eHp1);
        eHp1 = lb;
        l = sl + 0.55f * dHp + 0.40f * eHp;
        r = sr + 0.40f * dHp + 0.55f * eHp;
    }
};

// A course's open string and its losses, by pitch: wound basses below G3.
struct CourseSpec {
    float t60, t60hi, hiHz, detuneCents;
};
inline CourseSpec courseFor(float midi) {
    const float hz = midiToHz(midi);
    CourseSpec s;
    // The oud rings shorter than a guitar: about 3 s at 100 Hz, under a
    // second and a half by C5; gut-like nylon loses its upper partials fast.
    s.t60 = clampf(3.0f * std::pow(100.0f / hz, 0.45f), 0.75f, 4.2f);
    const bool wound = midi < 55.0f;
    s.t60hi = wound ? 0.55f : 0.65f;
    s.hiHz = 2500.0f;
    s.detuneCents = wound ? 2.8f : 3.6f;
    return s;
}

// One player's oud: the course a note falls on, the risha, the right hand,
// the body. A Lead bank owns one.
class Oud {
public:
    void init(float rate, uint32_t seed) {
        m_rate = rate;
        m_rng = Rng(seed | 1u);
        m_body.init(rate, seed * 2654435761u + 17u);
        m_dGlide = 1.0f - std::exp(-1.0f / (0.0025f * rate));
        m_gGlide = 1.0f - std::exp(-1.0f / (0.004f * rate));
        m_clickHp.set(2600.0f, 0.7f, rate);
        m_clickFall = std::exp(-1.0f / (0.0007f * rate));
        silence();
    }
    void silence() {
        for (auto &s : m_str)
            s.clear();
        for (auto &k : m_stroke)
            k = Stroke{};
        m_body.clear();
        m_env = 0;
        m_live = false;
        m_click = 0;
        m_tremHz = 0;
        m_tremPhase = 0;
        m_prev[0] = m_prev[1] = 0;
        m_mute = m_damp = 0;
        m_designMidi = -100;
        m_clickHp.reset();
    }
    // Where the finger is on the neck (semitones, continuous).
    void setPitch(float midi) {
        if (!std::isfinite(midi))
            return;
        midi = clampf(midi, 30.0f, 96.0f);
        m_midi = midi;
        if (std::fabs(midi - m_designMidi) > 1.0f) {
            const CourseSpec cs = courseFor(midi);
            m_detune = cs.detuneCents * (0.75f + 0.5f * m_detuneJ);
            for (int i = 0; i < 2; ++i)
                m_str[i].design(hzFor(i), m_rate, cs.t60 * (i ? 0.92f : 1.0f), cs.t60hi, cs.hiHz);
            m_designMidi = midi;
        } else {
            for (int i = 0; i < 2; ++i)
                m_str[i].retune(hzFor(i), m_rate);
        }
        applyDamping();
    }
    // A risha stroke: force 0..1, where 0 (over the rosette, mellow) to 1
    // (near the bridge, bright and nasal); up = the returning stroke.
    void pluck(float force, float where, bool up) {
        force = std::isfinite(force) ? clampf(force, 0.0f, 1.0f) : 0.5f;
        where = std::isfinite(where) ? clampf(where, 0.0f, 1.0f) : 0.5f;
        const bool fresh = !m_live;
        if (fresh) {
            m_detuneJ = m_rng.unit();
            m_designMidi = -100;
            setPitch(m_midi);
            for (auto &s : m_str)
                s.snap();
        }
        m_live = true;
        m_up = up;
        // The quill on the string stops what rings there for a moment.
        if (!fresh)
            for (auto &s : m_str)
                s.grab(0.43f, 0.0012f, m_rate);
        const float beta = lerpf(0.22f, 0.075f, where) * (up ? 0.94f : 1.0f) * (0.96f + 0.08f * m_rng.unit());
        // (The heel on the strings rounds the stroke and swallows the tick.)
        const float quill = 700.0f * std::exp2(5.2f * (0.3f * where + 0.7f * force)) * (up ? 1.12f : 1.0f) *
                            (1.0f - 0.7f * m_mute);
        const float amp = (0.25f + 0.75f * force) * (up ? -0.86f : 1.0f);
        const int lag = int((0.00025f + 0.0006f * m_rng.unit()) * m_rate);
        for (int i = 0; i < 2; ++i) {
            const float period = m_rate / m_str[i].hz;
            m_stroke[i].start(period, beta * (i ? 1.07f : 1.0f), amp * (i ? 0.9f : 1.0f), quill, m_rate,
                              i ? lag : 0);
        }
        m_click = (0.05f * force * force + 0.008f) * (1.0f - m_mute);
        m_damp = 0;
        applyDamping();
    }
    // The right hand's heel on the strings: 0 open, 1 fully muted.
    void setMute(float m) {
        m_mute = clampf(m, 0.0f, 1.0f);
        applyDamping();
    }
    // The finger lifted: the left hand stills the course over `seconds`.
    void damp(float seconds) {
        m_damp = std::max(seconds, 0.02f);
        m_tremHz = 0;
        applyDamping();
    }
    // Risha tremolo: alternating strokes this many a second (0: off).
    void setTremolo(float hz, float force, float where) {
        if (hz > 0 && m_tremHz <= 0)
            m_tremPhase = 0.0f;
        m_tremHz = hz;
        m_tremForce = force;
        m_tremWhere = where;
    }
    bool active() const { return m_live; }
    float level() const { return m_env; }

    // Adds the oud's sound into l/r.
    void render(float *l, float *r, int n, float gain) {
        if (!m_live)
            return;
        float peak = 0;
        for (int i = 0; i < n; ++i) {
            if (m_tremHz > 0) {
                // Down strokes a little longer than up ones: the hand's swing.
                m_tremPhase += m_tremHz / m_rate * (m_up ? 0.9f : 1.1f);
                if (m_tremPhase >= 1.0f) {
                    m_tremPhase -= 1.0f;
                    const float f = m_tremForce * (0.82f + 0.18f * m_rng.unit()) * (m_up ? 1.0f : 0.9f);
                    pluck(f, m_tremWhere, !m_up);
                    m_tremPhase += 0.06f * m_rng.bipolar();
                }
            }
            float forces[2] = {0, 0};
            for (int s = 0; s < 2; ++s) {
                Loop &L = m_str[s];
                const float x = L.tick(m_stroke[s].next(), m_dGlide, m_gGlide);
                // The bridge feels the string's slope at it: the difference.
                forces[s] = (x - m_prev[s]) * (L.d * 0.12f);
                m_prev[s] = x;
            }
            float bl, br;
            m_body.step(forces[0], forces[1], bl, br);
            float click = 0;
            if (m_click > 1e-5f) {
                click = m_clickHp.step(m_rng.bipolar()).high * m_click;
                m_click *= m_clickFall;
            }
            const float ol = (bl + click) * gain, orr = (br + click) * gain;
            l[i] += ol;
            r[i] += orr;
            peak = std::max(peak, std::fabs(ol) + std::fabs(orr));
        }
        m_env = std::max(peak, m_env * std::exp(-float(n) / (0.05f * m_rate)));
        bool busy = m_tremHz > 0;
        for (auto &k : m_stroke)
            busy |= k.busy();
        if (!busy && m_env < 2e-5f) {
            silence();
        }
    }

private:
    float hzFor(int i) const {
        // The two strings either side of the note, so the course sounds on it.
        return midiToHz(m_midi + (i ? 0.005f : -0.005f) * m_detune);
    }
    // The right hand's heel and the left hand lifting, as a shorter decay of
    // every round trip (smoothed in the loop, so it never clicks).
    void applyDamping() {
        for (auto &s : m_str) {
            float mul = 1.0f;
            if (m_mute > 0.01f) {
                const float t = lerpf(3.0f, 0.06f, std::sqrt(m_mute));
                mul *= std::pow(10.0f, -3.0f / (t * s.hz));
            }
            if (m_damp > 0)
                mul *= std::pow(10.0f, -3.0f / (m_damp * s.hz));
            s.gScaleTarget = mul;
        }
    }

    float m_rate = 48000;
    Rng m_rng;
    Loop m_str[2];
    Stroke m_stroke[2];
    Body m_body;
    Svf m_clickHp;
    float m_prev[2] = {0, 0};
    float m_midi = 57, m_designMidi = -100, m_detune = 1.5f, m_detuneJ = 0.5f;
    float m_dGlide = 0.01f, m_gGlide = 0.01f;
    float m_env = 0, m_click = 0, m_clickFall = 0.96f;
    float m_mute = 0, m_damp = 0;
    float m_tremHz = 0, m_tremPhase = 0, m_tremForce = 0.6f, m_tremWhere = 0.5f;
    bool m_live = false, m_up = false;
};

} // namespace tf::oud
