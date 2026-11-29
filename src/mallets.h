#pragma once

// Four tuned metal idiophones, as physics: the vibraphone, the
// glockenspiel, the celesta and the music box. They share one engine, a
// struck (or plucked) elastic bar whose vibration is a handful of modes,
// and differ in what the bar is, what strikes it and what it radiates
// through. (See docs/mallets.md and docs/mallets-research.md.)
//
//   the bar      each mode a complex one-pole resonator (a rotating phasor
//                r·e^{iω} per sample, exact in frequency, stable in float,
//                starting as a sine from zero so a strike never clicks).
//                The frequencies are the beam's:
//                  vibraphone   aluminium, undercut so the second bending
//                               mode sits two octaves up and the third
//                               three octaves and a major third: 1 : 4 : 10
//                               (plus an untuned fourth and a weak torsion)
//                  glockenspiel a plain steel bar, free-free, thick enough
//                               that shear lowers its overtones a little
//                               (Timoshenko): 1 : 2.71 : 5.15 : 8.43
//                  celesta      thinner steel plates: 1 : 2.76 : 5.40 : 8.93
//                  music box    a steel tine clamped at the comb (a
//                               cantilever): 1 : 6.27 : 17.55 : 34.4
//   the strike   a mallet's contact lasts τc (soft yarn ~1 ms, brass
//                ~0.1 ms, felt hammer 1–2 ms) and a force pulse that long
//                passes the modes under ~1/(2τc) and rolls off the rest as
//                1/f² (the half-sine's spectral envelope). Harder strokes
//                shorten the contact (Hertz: τc ∝ v^−0.2, felt ∝ v^−0.4),
//                so loud is brighter, not just louder. Where the mallet
//                lands sets each mode's share (mode shape at the strike
//                point: the vibraphone's second mode has a node at the
//                centre). The music box's pin lifts the tine and lets go:
//                a released displacement, the higher modes weak (1/ω²).
//   the decay    each mode its own T60, longest for the fundamental, the
//                upper ones losing energy faster (radiation, thermoelastic
//                and support losses rise with frequency).
//   radiation    vibraphone: a closed tube under each bar, a quarter wave
//                long, tuned to the fundamental: a second resonator driven
//                by the bar's first mode, which swells the fundamental in
//                over tens of milliseconds and radiates most of it. In the
//                tube's mouth, a disc on the motor's shaft: as it turns the
//                tube opens and closes, cos² of the shaft's angle, so the
//                fundamental pulses (the tremolo) and its phase wobbles a
//                few cents (the slight vibrato) while the upper partials,
//                radiated by the bar itself, hold steady. One shaft turns
//                every disc, so every note pulses together.
//                celesta: a wooden resonator box over each plate, tuned to
//                it (Helmholtz), lower Q: the plate's sweet, round bloom.
//                music box: the comb screwed to a small wooden box, three
//                broad wood/air resonances (≈0.5, 1.2, 2.6 kHz), more of
//                them with the box set on a table.
//   damping      the vibraphone's damper bar (a felt strip under every
//                bar, lifted by the pedal) and the celesta's dampers: felt
//                against the bar, which damps the upper modes faster. Half
//                pedal is a longer damping time.
//   mechanism    the music box's pin: a dry steel tick as it lets the tine
//                go; struck again while it still rings, the tine first
//                meets its damper spring, which chatters against it for a
//                few milliseconds (the buzz of a real comb). The glock's
//                brass mallet and the celesta's hammer action add their own
//                contact noise.
//
// Real-time safe: no allocation, no locks; a voice costs a few hundred
// multiplies a sample (measured in tests/mallets_tests.cpp).

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "dsp.h"

namespace tf::mallets {

enum Kind : int { Vibes, Glock, Celesta, MusicBox };

// One mode: z ← p·z + x, out = Im z. p = r·e^{iω}.
struct Mode {
    float zr = 0, zi = 0;
    float cw = 1, sw = 0;   // cos ω, sin ω
    float r = 0, rNat = 0;  // pole radius now, and undamped
    float pr = 0, pi = 0;   // r cos ω, r sin ω
    float tauNat = 1;       // its natural decay time constant (s)
    void tune(double hz, float tau, float rate) {
        const double w = 2.0 * 3.14159265358979323846 * hz / double(rate);
        cw = float(std::cos(w));
        sw = float(std::sin(w));
        tauNat = tau;
        rNat = std::exp(-1.0f / (std::max(tau, 1e-4f) * rate));
        setR(rNat);
    }
    void setR(float rr) {
        r = rr;
        pr = rr * cw;
        pi = rr * sw;
    }
    inline float step(float x) {
        const float nr = pr * zr - pi * zi + x;
        const float ni = pr * zi + pi * zr;
        zr = nr;
        zi = ni;
        return ni;
    }
    float energy() const { return zr * zr + zi * zi; }
    void clear() { zr = zi = 0; }
};

// What a stroke needs to know.
struct Strike {
    int kind = Vibes;
    float midi = 60;       // the bar's own pitch (as it sounds)
    float vel = 0.8f;      // 0..1.3, the mallet's speed
    float hardness = 0.5f; // 0 soft (yarn, plastic, thick felt) .. 1 hard (cord, brass, thin felt)
    float pan = 0;         // −1..1, where the bar sits
    float rate = 48000;
    uint32_t seed = 1;
    // Vibraphone: the motor (one shaft for every bar), its speed in
    // tremolo cycles a second, and the shaft's angle now (0..1 a cycle).
    bool motor = true;
    float motorHz = 4.0f;
    float motorPhase = 0;
    // Music box: how much of the box (and the table under it) speaks.
    float box = 0.5f;
};

// Natural pitch range of each instrument (sounding MIDI), for the pages to
// fold their notes into: the vibraphone F3–F6, the glockenspiel G5–C8, the
// celesta C4–C8, a music box comb C4–C8 (the big combs reach lower).
inline float lowestMidi(int k) { return k == Vibes ? 53.0f : k == Glock ? 79.0f : 60.0f; }
inline float highestMidi(int k) { return k == Vibes ? 89.0f : k == MusicBox ? 100.0f : 108.0f; }
inline float foldIntoRange(int kind, float midi) {
    const float lo = lowestMidi(kind), hi = highestMidi(kind);
    while (midi < lo)
        midi += 12.0f;
    while (midi > hi)
        midi -= 12.0f;
    return midi;
}

class Bar {
public:
    static constexpr int kModes = 5;

    // A fresh stroke on a still bar.
    void strike(const Strike &s) {
        clearState();
        setup(s);
        excite(s, 1.0f);
    }
    // The same bar struck again while it rings: the new stroke adds to the
    // vibration already there (the bar is linear), except the music box,
    // whose damper spring meets the tine first (see damperChatter).
    void restrike(const Strike &s) {
        if (!m_live || std::fabs(s.midi - m_midi) > 0.01f || s.kind != m_kind) {
            strike(s);
            return;
        }
        if (m_kind == MusicBox) {
            moveToGhost();
            setup(s);
        } else {
            undamp();
        }
        excite(s, 1.0f);
    }
    // Take over what still rings of another Bar on the same note (the Arp
    // hands a ringing bar to the voice that strikes it next): its modes,
    // its tube or box, its ghost; the same as restrike(), for two objects.
    void absorb(const Bar &o) {
        if (!o.m_live || o.m_kind != m_kind || std::fabs(o.m_midi - m_midi) > 0.01f)
            return;
        if (m_kind == MusicBox) {
            for (int k = 0; k < m_count; ++k) {
                m_ghost[k] = o.m_mode[k];
                m_ghost[k].zr += o.m_ghost[k].zr;
                m_ghost[k].zi += o.m_ghost[k].zi;
            }
            m_ghostCount = m_count;
            m_chatter = 1.0f;
            m_ghostLive = true;
            const float rg = std::exp(-1.0f / (0.006f * m_rate));
            for (int k = 0; k < m_ghostCount; ++k)
                m_ghost[k].setR(std::min(m_ghost[k].rNat, rg));
        } else {
            for (int k = 0; k < m_count; ++k) {
                m_mode[k].zr += o.m_mode[k].zr;
                m_mode[k].zi += o.m_mode[k].zi;
            }
            m_tube.zr += o.m_tube.zr;
            m_tube.zi += o.m_tube.zi;
        }
        for (int i = 0; i < 3; ++i) {
            m_box[i].ic1 += o.m_box[i].ic1;
            m_box[i].ic2 += o.m_box[i].ic2;
        }
        m_live = true;
    }

    // Felt against the bar (a damper, or the vibraphone's damper bar with
    // the pedal up): the fundamental gone in about tau, the upper modes
    // faster. Never lengthens a decay.
    void damp(float tau) {
        if (!m_live)
            return;
        for (int k = 0; k < m_count; ++k) {
            // tau is the time to −60 dB (a time constant of tau / 6.9).
            const float t = std::max(tau / (6.9078f * (1.0f + 0.8f * float(k))), 0.002f);
            const float rd = std::exp(-1.0f / (t * m_rate));
            m_mode[k].setR(std::min(m_mode[k].r, rd));
        }
        // The tube (or box) keeps its own Q: with nothing driving it, it
        // empties in its own few tens of milliseconds.
        m_damped = true;
    }
    // The damper lifted off again (pedal down, a new stroke).
    void undamp() {
        for (int k = 0; k < m_count; ++k)
            m_mode[k].setR(m_mode[k].rNat);
        m_damped = false;
    }

    // The vibraphone's motor, which may change while a bar rings (the
    // Chords page's twist). hz is tremolo cycles a second.
    void setMotor(bool on, float hz) {
        m_motor = on;
        m_motorInc = clampf(hz, 0.2f, 16.0f) / m_rate;
    }
    float motorPhase() const { return m_valve; }
    // The shaft's angle, from the page's one shaft (every bar in step).
    void setMotorPhase(float phase) { m_valve = phase - std::floor(phase); }

    // Adds one sample.
    inline void step(float &l, float &r) {
        if (!m_live)
            return;
        float direct = 0, first = 0;
        for (int k = 0; k < m_count; ++k) {
            const float y = m_mode[k].step(0.0f);
            if (k == 0)
                first = y;
            direct += m_out[k] * y;
        }
        float out = direct;
        if (m_kind == Vibes || m_kind == Celesta) {
            // The resonator, driven by the bar's first mode.
            // (Its real part: in phase with the bar at resonance.)
            m_tube.step(m_tubeIn * first);
            const float t = m_tube.zr;
            float open = 1.0f;
            if (m_kind == Vibes) {
                if (m_motor) {
                    m_valve += m_motorInc;
                    if (m_valve >= 1.0f)
                        m_valve -= 1.0f;
                }
                if ((++m_tick & 15) == 0)
                    retuneTube();
                // cos² of the disc's angle: a cycle of the tremolo is half
                // a turn of the shaft (the disc closes the tube twice a turn).
                if (m_motor) {
                    const float c = fastCos(kPi * m_valve);
                    open = c * c;
                }
                open = kValveFloor + (1.0f - kValveFloor) * open;
                // The discs have mass: switched off, they coast to a stop
                // and the player leaves them open; never a step.
                m_open += (m_motor ? m_openA : 0.06f * m_openA) * (open - m_open);
                open = m_open;
            }
            out += m_tubeOut * open * t;
        }
        if (m_noise > 1e-5f) {
            // Contact noise: the mallet's or the pin's tick, a band of noise
            // falling away within a millisecond or so.
            const float nz = m_rng.bipolar() * m_noise;
            m_noise *= m_noiseMul;
            out += m_tickGain * m_tickBp.step(nz).band;
        } else {
            m_noise = 0;
        }
        if (m_kind == MusicBox) {
            if (m_ghostLive) {
                // The damper spring chattering against the still-swinging
                // tine: a one-sided contact (only one swing direction hits
                // it), so the tine's own motion comes out rectified, full of
                // harmonics, for the few ms before it is stopped.
                float g = 0;
                for (int k = 0; k < m_ghostCount; ++k)
                    g += m_out[k] * m_ghost[k].step(0.0f);
                // Only one swing direction presses the spring: the contact
                // pressure gates a rattle (noise, the spring's chatter), in
                // proportion to the swing hitting it, heard as a thin buzz
                // in a band around 3.5 kHz.
                const float hit = std::max(g, 0.0f) * m_rng.bipolar();
                const float buzz = m_chatterBp.step(hit).band;
                out += m_chatterGain * m_chatter * buzz;
                m_chatter *= m_chatterMul;
            }
            // The box: its broad resonances, rung by the comb.
            const float b = m_boxGain[0] * m_box[0].step(out).band + m_boxGain[1] * m_box[1].step(out).band +
                            m_boxGain[2] * m_box[2].step(out).band;
            out = m_combDirect * out + b;
        }
        if (m_kind == Celesta) {
            // The case's knock from the hammer action: a soft low thud.
            out += m_box[0].step(m_rng.bipolar() * m_thud).band * 0.35f;
            m_thud = m_thud > 1e-5f ? m_thud * m_thudMul : 0.0f;
        }
        l += out * m_gl;
        r += out * m_gr;
        if (++m_check >= 64) {
            m_check = 0;
            settle();
        }
    }
    void render(float *l, float *r, int n) {
        for (int i = 0; i < n; ++i)
            step(l[i], r[i]);
    }

    bool active() const { return m_live; }
    int kind() const { return m_kind; }
    float midi() const { return m_midi; }
    float hz() const { return m_hz; }
    // The ratio of each mode to the fundamental (for the tests).
    float ratio(int k) const { return k < m_count ? m_ratio[k] : 0.0f; }
    int modes() const { return m_count; }
    float modeTau(int k) const { return k < m_count ? m_mode[k].tauNat : 0.0f; }
    void clear() {
        clearState();
        m_live = false;
    }

private:
    static constexpr float kValveFloor = 0.08f;

    static float fastCos(float x) {
        // x in [0, π]: a smooth cubic through cos's ends and middle, within 2%
        // (all the valve's shape needs).
        const float y = 1.0f - x * (2.0f / kPi);         // 1 .. −1 linear
        const float s = y * (1.5f - 0.5f * y * y);        // smooth cubic
        return s;
    }

    void clearState() {
        for (auto &m : m_mode)
            m.clear();
        for (auto &m : m_ghost)
            m.clear();
        m_tube.clear();
        for (auto &b : m_box)
            b.reset();
        m_tickBp.reset();
        m_chatterBp.reset();
        m_noise = m_thud = 0;
        m_chatter = 0;
        m_ghostLive = false;
        m_ghostCount = 0;
        m_damped = false;
        m_check = 0;
    }

    void moveToGhost() {
        for (int k = 0; k < m_count; ++k) {
            m_ghost[k].zr += m_mode[k].zr;
            m_ghost[k].zi += m_mode[k].zi;
            m_ghost[k].cw = m_mode[k].cw;
            m_ghost[k].sw = m_mode[k].sw;
            m_ghost[k].rNat = m_mode[k].rNat;
            m_mode[k].clear();
        }
        m_ghostCount = m_count;
        const float rg = std::exp(-1.0f / (0.006f * m_rate));
        for (int k = 0; k < m_ghostCount; ++k)
            m_ghost[k].setR(rg);
        m_chatter = 1.0f;
        m_ghostLive = true;
    }

    void retuneTube() {
        // Closing the tube's mouth lowers its effective end correction a
        // hair: it detunes by up to 0.3%, so the radiated fundamental's
        // phase wobbles with the disc (a few cents of vibrato).
        if (!m_motor)
            return;
        const float c = fastCos(kPi * m_valve);
        const float shut = 1.0f - c * c;
        const float w = m_tubeW * (1.0f + 0.003f * shut);
        const float r = m_tube.r;
        m_tube.cw = std::cos(w);
        m_tube.sw = std::sin(w);
        m_tube.setR(r);
    }

    // Everything a stroke sets from the instrument, the note and the
    // mallet: frequencies, decays, the radiation, the levels.
    void setup(const Strike &s) {
        m_kind = s.kind;
        m_rate = s.rate;
        m_midi = s.midi;
        m_hz = midiToHz(s.midi);
        m_rng = Rng(s.seed | 1u);
        const float hz = m_hz;
        const float pan = clampf(s.pan, -1.0f, 1.0f);
        m_gl = std::sqrt(0.5f * (1.0f - pan));
        m_gr = std::sqrt(0.5f * (1.0f + pan));
        float ratio[kModes] = {1, 1, 1, 1, 1};
        float t60[kModes] = {1, 1, 1, 1, 1};
        float out[kModes] = {0, 0, 0, 0, 0};
        int count = 4;
        switch (m_kind) {
        case Vibes: {
            // 1 : 4 : 10 from the undercut, the fourth bending mode left
            // where the arch puts it, and a torsional mode a strike off the
            // bar's midline sets going. Aluminium barely loses energy: a low
            // bar rings for tens of seconds with the pedal down (most of it
            // radiated by the tube), a high one a few.
            static const float rv[kModes] = {1.0f, 4.0f, 10.0f, 16.6f, 2.92f};
            count = 5;
            const float fund = clampf(16.0f * std::pow(175.0f / hz, 0.62f), 3.0f, 18.0f);
            const float t[kModes] = {fund, 0.30f * fund, 0.10f * fund, 0.04f * fund, 0.12f * fund};
            // Mode shapes at the strike point: a player hits near the
            // middle or the near edge; the second (antisymmetric) mode is
            // nil at the centre, strongest towards the end.
            const float off = 0.5f + 0.1f * m_rng.bipolar(); // 0 centre .. 1 over the node: a steady player
            const float o[kModes] = {1.0f, 2.2f * off, 1.1f, 0.25f, 0.5f * m_rng.unit()};
            for (int k = 0; k < kModes; ++k) {
                ratio[k] = rv[k];
                t60[k] = t[k];
                out[k] = o[k];
            }
            break;
        }
        case Glock: {
            static const float rg[kModes] = {1.0f, 2.71f, 5.15f, 8.43f, 12.3f};
            count = 5;
            const float fund = clampf(6.5f * std::pow(1047.0f / hz, 0.5f), 2.2f, 9.0f);
            const float t[kModes] = {fund, 0.42f * fund, 0.2f * fund, 0.09f * fund, 0.045f * fund};
            const float o[kModes] = {1.0f, 0.72f, 0.5f, 0.3f, 0.16f};
            for (int k = 0; k < kModes; ++k) {
                ratio[k] = rg[k];
                t60[k] = t[k];
                out[k] = o[k];
            }
            break;
        }
        case Celesta: {
            static const float rc[kModes] = {1.0f, 2.76f, 5.40f, 8.93f, 13.34f};
            count = 4;
            const float fund = clampf(1.6f * std::pow(523.0f / hz, 0.6f), 0.6f, 3.0f);
            const float t[kModes] = {fund, 0.45f * fund, 0.12f * fund, 0.06f * fund, 0.03f * fund};
            const float o[kModes] = {0.7f, 0.9f, 0.35f, 0.2f, 0.08f};
            for (int k = 0; k < kModes; ++k) {
                ratio[k] = rc[k];
                t60[k] = t[k];
                out[k] = o[k];
            }
            break;
        }
        case MusicBox: {
            // Cantilever (clamped-free) beam: βL = 1.875, 4.694, 7.855,
            // 10.996 → ratios (βL/1.875)². Two tines in a hundred are cut
            // a touch differently: a little scatter on the overtones.
            const float jitter = 1.0f + 0.006f * m_rng.bipolar();
            static const float rm[kModes] = {1.0f, 6.267f, 17.547f, 34.386f, 56.84f};
            count = 4;
            const float fund = clampf(4.2f * std::pow(523.0f / hz, 0.5f), 1.5f, 7.0f);
            const float t[kModes] = {fund, 0.11f * fund, 0.035f * fund, 0.015f * fund, 0.01f};
            const float o[kModes] = {1.0f, 0.46f, 0.2f, 0.09f, 0.0f};
            for (int k = 0; k < kModes; ++k) {
                ratio[k] = k ? rm[k] * jitter : 1.0f;
                t60[k] = t[k];
                out[k] = o[k];
            }
            break;
        }
        default:
            break;
        }
        m_count = 0;
        for (int k = 0; k < count; ++k) {
            const float f = hz * ratio[k];
            if (f > 0.42f * s.rate)
                break;
            // Partials near the top of the band are gently faded out, so a
            // mode crossing the limit as notes rise is never a step.
            const float edge = clampf((0.42f * s.rate - f) / (0.06f * s.rate), 0.0f, 1.0f);
            m_ratio[k] = ratio[k];
            m_mode[k].tune(double(f), t60[k] / 6.9078f, s.rate);
            m_out[k] = out[k] * edge;
            ++m_count;
        }
        // Radiation.
        m_tubeOut = 0;
        if (m_kind == Vibes || m_kind == Celesta) {
            // A closed quarter-wave tube (Q ≈ 25) or a wooden box (Q ≈ 12),
            // both on the fundamental. Its input is scaled by (1 − r) so it
            // follows the bar at about unity gain once it has filled.
            // (The low tubes a little broader: their onset firmer.)
            const float q = m_kind == Vibes ? 18.0f + 7.0f * clampf((m_midi - 60.0f) / 12.0f, 0.0f, 1.0f) : 12.0f;
            const float tau = q / (kPi * hz);
            m_tubeW = kTwoPi * hz / s.rate;
            m_tube.tune(double(hz), tau, s.rate);
            m_tubeIn = 2.0f * (1.0f - m_tube.rNat);
            m_tubeOut = m_kind == Vibes ? 1.35f : 1.4f;
            if (m_kind == Vibes)
                m_out[0] *= 0.7f; // the bar itself radiates its fundamental poorly (a dipole)
            else
                m_out[0] *= 0.6f;
        }
        m_motor = s.motor;
        m_motorInc = clampf(s.motorHz, 0.2f, 16.0f) / s.rate;
        m_valve = s.motorPhase - std::floor(s.motorPhase);
        m_tick = 0;
        m_openA = 1.0f - std::exp(-1.0f / (0.004f * s.rate));
        {
            const float c = fastCos(kPi * m_valve);
            m_open = m_motor ? kValveFloor + (1.0f - kValveFloor) * c * c : 1.0f;
        }
        // The music box's wooden box: a broad air mode and two wood modes.
        // More of it on the table (box → 1), and less of the bare comb.
        if (m_kind == MusicBox) {
            const float b = clampf(s.box, 0.0f, 1.0f);
            m_box[0].set(520.0f, 3.0f, s.rate);
            m_box[1].set(1180.0f, 4.0f, s.rate);
            m_box[2].set(2600.0f, 5.0f, s.rate);
            // (A band-pass's gain at its centre is its Q: divided out, so the
            // box colours the comb by a few dB, never a wah across it.)
            // At most about +3 dB at a resonance's peak, with the box on
            // the table: a voicing, not a wah.
            m_combDirect = 0.95f - 0.15f * b;
            m_boxGain[0] = m_combDirect * (0.12f + 0.3f * b) / 3.0f;
            m_boxGain[1] = m_combDirect * (0.12f + 0.22f * b) / 4.0f;
            m_boxGain[2] = m_combDirect * (0.1f + 0.15f * b) / 5.0f;
            m_chatterGain = 9.0f;
            m_chatterBp.set(3500.0f, 1.2f, s.rate);
            m_chatterMul = std::exp(-1.0f / (0.007f * s.rate));
        } else if (m_kind == Celesta) {
            m_box[0].set(260.0f, 1.6f, s.rate); // the case's knock
        }
        m_live = true;
        m_damped = false;
    }

    // The mallet (or pin) meets the bar.
    void excite(const Strike &s, float scale) {
        const float vel = clampf(s.vel, 0.02f, 1.3f);
        const float hard = clampf(s.hardness, 0.0f, 1.0f);
        // Contact time: the mallet's softness, shortened by speed.
        float tc = 0.001f;
        float tick = 0, tickHz = 4000, tickQ = 1.2f, tickTau = 0.0006f;
        switch (m_kind) {
        case Vibes:
            // Soft yarn 1.1 ms .. hard cord 0.25 ms.
            // (Shorter on the small high bars: the top octave keeps a
            // metallic attack.)
            tc = (1.1f - 0.85f * hard) * 1e-3f * std::pow(262.0f / m_hz, 0.35f) *
                 std::pow(std::max(vel, 0.1f), -0.2f);
            tick = 0.02f + 0.05f * hard;
            tickHz = 2500;
            break;
        case Glock:
            // Hard plastic 0.25 ms .. brass 0.05 ms.
            tc = (0.25f - 0.2f * hard) * 1e-3f * std::pow(std::max(vel, 0.1f), -0.2f);
            tick = 0.05f + 0.22f * hard;
            tickHz = 7000;
            tickQ = 1.5f;
            tickTau = 0.0004f;
            break;
        case Celesta:
            // Thick felt 0.9 ms .. a thin, hard felt 0.4 ms at C5, shorter on
            // the small high plates (their hammers are smaller and lighter);
            // felt stiffens steeply as it is squeezed (Hertz exponent ~3),
            // τc ∝ v^−0.4. Short enough that the 2.76 partial rings out as
            // the steel "ting" a celesta has, gone in a few tenths.
            tc = (0.9f - 0.5f * hard) * 1e-3f * std::pow(523.0f / m_hz, 0.6f) *
                 std::pow(std::max(vel, 0.1f), -0.4f);
            tick = 0.015f;
            tickHz = 3000;
            m_thud = 0.06f + 0.05f * vel;
            m_thudMul = std::exp(-1.0f / (0.006f * m_rate));
            break;
        case MusicBox:
            // The pin lets go in a few tens of microseconds; what it lets go
            // is the tine's static bend, which holds little of the upper
            // modes (the per-mode levels in setup() carry that).
            tc = 0.00006f;
            tick = 1.2f + 0.4f * hard;
            tickHz = 4500;
            tickQ = 0.7f;
            tickTau = 0.0008f;
            break;
        default:
            break;
        }
        tc = clampf(tc, 0.00004f, 0.003f);
        const float amp = scale * (m_kind == MusicBox ? 0.35f + 0.65f * std::min(vel, 1.0f) : vel);
        // The half-sine pulse's spectral envelope, taken relative to the
        // fundamental's: a small high bar is lighter and the mallet's contact
        // on it shorter, so its fundamental is not starved; only a little of
        // the roll-off is left on it (the top of a range does speak softer).
        auto contact = [&](float f) {
            const float x = 2.0f * f * tc;
            return 1.0f / std::sqrt(1.0f + x * x * x * x);
        };
        const float w0 = contact(m_hz);
        const float w0Keep = std::pow(w0, 0.2f);
        for (int k = 0; k < m_count; ++k) {
            const float f = m_hz * m_ratio[k];
            const float w = contact(f) / w0 * w0Keep;
            // Each stroke lands a hair differently: ±1 dB on the overtones.
            const float vary = k ? 1.0f + 0.12f * m_rng.bipolar() : 1.0f;
            const float a = amp * w * vary;
            // An impulse into Re z: the mode rings as a·r^n·sin(nω).
            // Its sign follows the mode shape at the strike point (the
            // bar's overtones alternate in phase), which shapes the attack.
            m_mode[k].zr += (k & 1 ? -a : a);
        }
        if (tick > 0) {
            m_tickBp.set(tickHz, tickQ, m_rate);
            m_noise = std::max(m_noise, tick * amp);
            m_noiseMul = std::exp(-1.0f / (tickTau * m_rate));
            m_tickGain = 1.0f;
        }
        m_live = true;
    }

    // Every 64 samples: has it all died away? Small states are flushed to
    // zero (never a denormal), and a bar that is silent stops costing.
    void settle() {
        float e = m_tube.energy();
        for (int k = 0; k < m_count; ++k)
            e += m_mode[k].energy() * (m_out[k] * m_out[k] + (k == 0 ? m_tubeOut * m_tubeOut : 0.0f));
        if (m_ghostLive) {
            float g = 0;
            for (int k = 0; k < m_ghostCount; ++k)
                g += m_ghost[k].energy();
            if (g < 1e-12f || m_chatter < 1e-4f) {
                for (auto &m : m_ghost)
                    m.clear();
                m_ghostLive = false;
            }
            e += g;
        }
        float boxE = 0;
        for (auto &b : m_box)
            boxE += b.ic1 * b.ic1 + b.ic2 * b.ic2;
        if (e < 1e-9f && m_noise < 1e-5f && m_thud < 1e-5f && boxE < 1e-10f) {
            clearState();
            m_live = false;
        }
    }

    Mode m_mode[kModes];
    Mode m_ghost[kModes];
    Mode m_tube;
    float m_out[kModes] = {};
    float m_ratio[kModes] = {};
    int m_count = 0, m_ghostCount = 0;
    int m_kind = Vibes;
    float m_rate = 48000, m_midi = 60, m_hz = 261.6f;
    float m_gl = 0.7071f, m_gr = 0.7071f;
    float m_tubeIn = 0, m_tubeOut = 0, m_tubeW = 0;
    bool m_motor = true;
    float m_motorInc = 0, m_valve = 0, m_open = 1, m_openA = 0.005f;
    unsigned m_tick = 0;
    Svf m_box[3];
    float m_boxGain[3] = {}, m_combDirect = 1;
    Svf m_tickBp;
    float m_noise = 0, m_noiseMul = 0, m_tickGain = 1;
    float m_thud = 0, m_thudMul = 0;
    float m_chatter = 0, m_chatterMul = 0, m_chatterGain = 1;
    Svf m_chatterBp;
    bool m_ghostLive = false, m_live = false, m_damped = false;
    int m_check = 0;
    Rng m_rng;
};

// The vibraphone as the Chords page plays it: four mallets on a chord's
// bars, each note its own bar. When the hand walks the chord to a new note
// the player half-lifts the pedal: the old bar is damped as the new one is
// struck, so the change rings clean without a gap. Let go of the chord and
// the pedal comes up: the damper bar stops every note within `release`.
struct ChordBar {
    Bar bar[2];
    int cur = 0;
    bool due = false;   // strike at the next render
    float dueVel = 0.8f;
    int dueDelay = 0;   // samples into the block (a rolled chord)
    bool held = true;

    void reset() {
        bar[0].clear();
        bar[1].clear();
        cur = 0;
        due = false;
        held = true;
    }
    void hit(float vel, int delaySamples = 0) {
        due = true;
        dueVel = vel;
        dueDelay = std::max(0, delaySamples);
    }
    bool active() const { return due || bar[0].active() || bar[1].active(); }

    // midi: the note; pressure (0..1) the mallets' hardness and weight;
    // motorOn/motorHz/motorPhase from the page's shared shaft; release the
    // pedal-up damping time.
    void render(float *l, float *r, int from, int n, float midi, float pressure, float hard, bool down,
                float release, bool motorOn, float motorHz, float motorPhase, float pan, float rate,
                uint32_t seed) {
        if (!down && held) {
            for (auto &b : bar)
                b.damp(release);
        }
        held = down;
        for (auto &b : bar)
            b.setMotor(motorOn, motorHz);
        int i = from;
        if (due) {
            const int at = std::min(n, from + dueDelay);
            for (; i < at; ++i)
                for (auto &b : bar)
                    b.step(l[i], r[i]);
            if (at < n) {
                dueDelay = 0;
                due = false;
                Strike s;
                s.kind = Vibes;
                s.midi = foldIntoRange(Vibes, midi);
                s.vel = clampf(dueVel * (0.55f + 0.6f * pressure), 0.05f, 1.25f);
                s.hardness = clampf(hard, 0.0f, 1.0f);
                s.pan = pan;
                s.rate = rate;
                s.seed = seed;
                s.motor = motorOn;
                s.motorHz = motorHz;
                s.motorPhase = motorPhase + motorHz * float(at - from) / rate;
                Bar &c = bar[cur];
                if (c.active() && std::fabs(c.midi() - s.midi) < 0.01f) {
                    c.restrike(s);
                } else {
                    if (c.active())
                        c.damp(0.2f);
                    cur ^= 1;
                    bar[cur].strike(s);
                }
                if (!down)
                    bar[cur].damp(release);
            } else {
                dueDelay -= n - from;
            }
        }
        for (; i < n; ++i)
            for (auto &b : bar)
                b.step(l[i], r[i]);
    }
};

}
