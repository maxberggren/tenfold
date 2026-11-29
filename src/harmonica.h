#pragma once

// A ten-hole diatonic harmonica (the blues harp), as physics. The survey
// behind it is docs/harmonica-research.md; how it is played and what each
// constant stands for is docs/harmonica.md.
//
//   the harp     Richter-tuned, ten channels, each with two brass reeds: the
//                blow reed inside the top plate (blown into its slot by blown
//                air: a closing reed) and the draw reed outside the bottom
//                plate (drawn into its slot by drawn air). For the other
//                direction each reed is an opening reed, blown away from its
//                slot. The harp is in the key a fourth above the page's
//                (second position, cross harp), so the page's root is 2 draw
//                and the draw side of holes 1-4 is its dominant seventh.
//   a note       found as a player finds it: on a hole's blow or draw reed
//                where it is native, otherwise by a bend (holes 1-6 draw,
//                7-10 blow, down to a semitone short of the hole's other
//                reed), otherwise by an overblow (holes 1-6, the draw reed
//                sounding open a semitone over its note) or an overdraw
//                (holes 7-10). Nearby holes are preferred, so a line moves
//                along the harp as a mouth does.
//   the reeds    a free reed's tongue swings almost as a sine (its Q is in
//                the hundreds); what makes the sound is the aperture it
//                opens: only the side clearance while the tip is inside its
//                slot, opening as the tip leaves it upstream, and again, at
//                a large swing, as it passes out of the slot downstream.
//                The flow through it is that aperture times the square root
//                of the breath, and the harp radiates as a small monopole,
//                the time derivative of the flow. So a soft note is one
//                rounded pulse a cycle and a loud one two sharp ones: the
//                harp brightens as it is blown harder. The swing starts from
//                rest above a threshold breath and grows exponentially to
//                where the breath holds it: a soft note speaks late.
//   a bend       the player's tract tuned onto the note makes both reeds of
//                the hole swing at one pitch between theirs: the closing reed
//                pulled flat, its partner (an opening reed) taking over as the
//                bend deepens. The tract's resonance sits on the note, so a
//                bent note is darker and fuller; it needs more breath, and its
//                pitch rides on the breath, so the throat vibrato moves it.
//                A note that is only reachable bent falls into its pitch from
//                the reed's own (the blues dip).
//   an overblow  the closing reed chokes; the partner sounds open, swinging
//                mostly outside its slot, so the flow is smoother: thinner,
//                airier, a pop into pitch and a less steady tone.
//   the player   breath (the pad's press) through a throat vibrato that comes
//                in on a held note (a pulse of breath: loudness and colour,
//                and pitch on a bent note), the hands cupped round the harp
//                (the finger's height: shut, a muffled low-pass; open, the
//                full tone; between, the wah), and a flatter finger opens the
//                tongue off the neighbouring holes (tongue-block chords).

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "brass.h"
#include "dsp.h"

namespace tf::harp {

constexpr int kHoles = 10;
// The closing reed's tip at rest, over the slot's depth, and how far a full
// breath pushes it in (est.).
constexpr float kSetC = 0.05f, kPushC = 0.6f;
// Sounding pitch of each reed of a C harp, semitones over hole 1 blow (C4).
constexpr int kBlow[kHoles] = {0, 4, 7, 12, 16, 19, 24, 28, 31, 36};
constexpr int kDraw[kHoles] = {2, 7, 11, 14, 17, 21, 23, 26, 29, 33};

enum Action : int { Blow = 0, Draw, Overblow, Overdraw, kActions };

// The harp to use for a song: second position, the harp a fourth above the
// key, its hole 1 blow (MIDI) put where 2 draw lands on the page's root
// note, in the range of real harps: the standard ones (G3 to F♯4) and the
// low-tuned ones an octave under them.
inline float harpBaseFor(float rootMidi) {
    float base = rootMidi - 7.0f;
    while (base > 66.5f)
        base -= 12.0f;
    while (base < 42.5f)
        base += 12.0f;
    return base;
}

// One way of sounding a note: a hole, a breath, and the range of pitch it
// reaches (semitones over hole 1 blow, the bend's depth from the reed's own
// pitch included).
struct Option {
    int hole = 1;
    int action = Draw;
    float natural = 7; // the reed's own pitch (an overblow's: a semitone over its draw note)
    float lo = 7, hi = 7;
    float depth = 0;   // the deepest bend, semitones (0: unbendable)
    bool valid = false;
};

inline Option optionOf(int hole, int action) {
    Option o;
    o.hole = hole;
    o.action = action;
    const float b = float(kBlow[hole]), d = float(kDraw[hole]);
    // A semitone short of the partner reed, and a little further continuous
    // (a player leans past the tempered step); a semitone apart, only a
    // quarter tone or so.
    auto bendDepth = [](float interval) { return interval > 1.5f ? interval - 1.0f + 0.2f : 0.45f; };
    switch (action) {
    case Blow:
        o.natural = b;
        o.depth = hole >= 6 ? bendDepth(b - d) : 0.0f;
        o.lo = b - (hole >= 6 ? o.depth : 0.22f);
        o.hi = b + 0.12f;
        o.valid = true;
        break;
    case Draw:
        o.natural = d;
        o.depth = hole < 6 ? bendDepth(d - b) : 0.0f;
        o.lo = d - (hole < 6 ? o.depth : 0.22f);
        o.hi = d + 0.12f;
        o.valid = true;
        break;
    case Overblow:
        o.natural = d + 1.0f;
        o.lo = d + 0.7f;
        o.hi = d + 1.6f; // an overblow bends up a little
        o.valid = hole < 6;
        break;
    case Overdraw:
        o.natural = b + 1.0f;
        o.lo = b + 0.7f;
        o.hi = b + 1.6f;
        o.valid = hole >= 6;
        break;
    default:
        break;
    }
    return o;
}

// The player's choice for a note (semitones over hole 1 blow, a whole
// number): native first, then a bend, then an overblow, nearer the hole the
// mouth is on. Draw wins a tie (2 draw over 3 blow: the cross harp's root).
inline Option choose(int note, int nearHole) {
    Option best;
    float bestCost = 1e9f;
    for (int h = 0; h < kHoles; ++h)
        for (int a = 0; a < kActions; ++a) {
            const Option o = optionOf(h, a);
            if (!o.valid || float(note) < o.lo - 0.01f || float(note) > o.hi + 0.01f)
                continue;
            const float off = o.natural - float(note);
            float cost;
            if (a == Overblow || a == Overdraw) {
                if (std::fabs(off) > 0.01f)
                    continue;
                // (2 overblow and 8 overdraw are the hard ones.)
                cost = 2.2f + (h == 1 || h == 7 ? 1.0f : 0.0f);
            } else if (std::fabs(off) < 0.01f) {
                cost = a == Draw ? -0.05f : 0.0f;
            } else {
                if (off < 0.0f)
                    continue;
                cost = 1.0f + 0.25f * off;
            }
            if (nearHole >= 0)
                cost += 0.2f * float(std::abs(h - nearHole));
            if (cost < bestCost) {
                bestCost = cost;
                best = o;
            }
        }
    return best;
}

// Area of a reed's passage over its tip's height (in units of the slot's
// depth; 0 the plate's upstream face, −1 its downstream one): the side
// clearance, and the tip out of the slot either side. Out of the slot the
// passage is the tip's edge (growing with the height) and the two side gaps
// along the length of tongue that stands out of the slot (growing with it
// too): so the area grows as h·(1 + kSide·h). Past the slot on the far side
// the jet is partly guided by the slot's walls (est.: 0.2 of it). The
// corners are rounded by w (a real tip is no knife edge), which also keeps
// the flow's pulses inside the band.
constexpr float kSide = 2.5f, kClear = 0.035f, kDown = 0.2f;
inline float aperture(float x, float w) {
    const float w2 = w * w;
    const float up = 0.5f * (x + std::sqrt(x * x + w2));
    const float y = -1.0f - x;
    const float down = 0.5f * (y + std::sqrt(y * y + w2));
    return kClear + up * (1.0f + kSide * up) + kDown * down * (1.0f + kSide * down);
}

class Harmonica {
public:
    struct Control {
        float hz = 440.0f;      // the pitch asked for (bends, slides and vibrato in it)
        float noteHz = 440.0f;  // the note itself, without the twist and bend
        float harpBase = 60.0f; // hole 1 blow of the harp in use (MIDI)
        float press = 0.55f;    // breath 0..1
        float hands = 0.6f;     // 0 cupped shut .. 1 open
        float vel = 0.8f;       // how sharply the note is articulated
        float fat = 0.0f;       // 0 one hole .. 1 the tongue off the neighbours
        bool gate = false;
    };

    void init(float rate, uint32_t seed = 0x4A2Bu) {
        m_rate = rate;
        m_rng = Rng(seed);
        m_room.init(size_t(0.03f * rate));
        m_tap1 = 0.0071f * rate;
        m_tap2 = 0.0133f * rate;
        m_tap3 = 0.0191f * rate;
        m_roomLp.set(3800.0f, rate);
        m_plate.setPeak(3000.0f, 1.0f, 5.0f, rate);
        m_top1.setLowPass(9500.0f, 0.541f, rate);
        m_top2.setLowPass(9500.0f, 1.307f, rate);
        m_dc.r = std::exp(-kTwoPi * 25.0f / rate);
        m_leak = std::exp(-kTwoPi * 30.0f / rate);
        silence();
    }

    void silence() {
        for (auto &s : m_slot)
            s = Slot{};
        m_cur = 0;
        m_lastNote = -1000;
        m_tract.reset();
        m_hands.reset();
        m_hands2.reset();
        m_bentLp.y = 0;
        m_os.clear();
        m_flow = 0;
        m_air.reset();
        m_plate.reset();
        m_top1.reset();
        m_top2.reset();
        m_room.clear();
        m_roomLp.y = 0;
        m_dc = DcBlock{0, 0, m_dc.r};
        m_handsSm = -1;
        m_pressSm = -1;
        m_fatSm = 0;
        m_held = 0;
        m_vibPhase = 0;
        m_vibRateJ = 1;
        m_tail = 0;
        m_wasGate = false;
        m_articulate = 0;
    }

    // A new note articulated (a breath or a "ta" on the reed), not a slur.
    void tongue(float vel) { m_articulate = std::max(m_articulate, 0.35f + 0.65f * clampf(vel, 0.0f, 1.0f)); }

    bool active() const {
        return m_tail > 2e-4f || (m_slot[0].live && m_slot[0].p > 1e-3f) || (m_slot[1].live && m_slot[1].p > 1e-3f);
    }

    // Where the mouth is: the hole and the breath (for the page and the tests).
    int hole() const { return m_slot[m_cur].live ? m_slot[m_cur].opt.hole + 1 : 0; }
    int action() const { return m_slot[m_cur].opt.action; }
    // How far the note is bent, 0 (open) .. 1 (the deepest the hole bends).
    float bend() const { return m_slot[m_cur].beta; }

    void render(float *l, float *r, int n, const Control &c, float gain = 1.0f) {
        if (n <= 0)
            return;
        const float dt = float(n) / m_rate;
        // Asleep once it has died away: nothing to add, nothing left to decay.
        if (!c.gate && !active()) {
            if (!m_asleep)
                silence();
            m_asleep = true;
            return;
        }
        m_asleep = false;
        const float press = brass::safeClamp(c.press, 0.0f, 1.0f, 0.55f);
        const float hands = brass::safeClamp(c.hands, 0.0f, 1.0f, 0.6f);
        const float vel = brass::safeClamp(c.vel, 0.05f, 1.0f, 0.8f);
        const float fat = brass::safeClamp(c.fat, 0.0f, 1.0f, 0.0f);
        const float hz = brass::safeClamp(c.hz, 30.0f, 4000.0f, 440.0f);
        const float noteHz = brass::safeClamp(c.noteHz, 30.0f, 4000.0f, hz);
        const float base = brass::safeClamp(c.harpBase, 30.0f, 90.0f, 60.0f);
        const float g = brass::safeClamp(gain, 0.0f, 8.0f, 1.0f);

        const bool fresh = c.gate && !m_wasGate;
        if (fresh || m_pressSm < 0) {
            m_pressSm = press;
            m_handsSm = hands;
        }
        if (fresh) {
            m_held = 0;
            m_articulate = std::max(m_articulate, 0.35f + 0.65f * vel);
        }
        m_wasGate = c.gate;
        const float ctl = 1.0f - std::exp(-dt / 0.012f);
        m_pressSm += (press - m_pressSm) * ctl;
        m_handsSm += (hands - m_handsSm) * (1.0f - std::exp(-dt / 0.02f));
        m_fatSm += (fat - m_fatSm) * (1.0f - std::exp(-dt / 0.03f));
        if (c.gate)
            m_held += dt;

        // --- which hole, which breath ---------------------------------------------------------------
        const float want0 = 12.0f * std::log2(hz / 440.0f) + 69.0f - base;
        const float note0 = 12.0f * std::log2(noteHz / 440.0f) + 69.0f - base;
        // Out of the harp's three octaves, an octave in.
        float fold = 0;
        while (note0 + fold < -0.5f)
            fold += 12.0f;
        while (note0 + fold > 37.5f)
            fold -= 12.0f;
        const float want = want0 + fold;
        const int note = int(std::lround(note0 + fold));
        Slot &cur0 = m_slot[m_cur];
        if (c.gate) {
            const int near = cur0.live ? cur0.opt.hole : -1;
            if (!cur0.live || note != m_lastNote || m_articulate > 0.0f) {
                // A new note: where the player finds it, from where the mouth is.
                const Option o = choose(note, near);
                if (o.valid)
                    moveTo(o, fresh || m_articulate > 0.0f, vel, float(note));
            } else if (want < cur0.opt.lo - 0.35f || want > cur0.opt.hi + 0.35f) {
                // Bent past what this hole reaches: on to one that does.
                const Option o = choose(int(std::lround(want)), near);
                if (o.valid && (o.hole != cur0.opt.hole || o.action != cur0.opt.action))
                    moveTo(o, false, vel, clampf(want, o.lo, o.hi));
            }
            m_lastNote = note;
        }
        m_articulate = 0;

        // --- the throat vibrato: a pulse of breath on a held note -------------------------------------
        const float vibRate = 5.6f * m_vibRateJ;
        const float vibGrow = brass::smoothStep(0.5f, 1.2f, m_held);
        const float vibDepth = 0.4f * vibGrow * (0.6f + 0.4f * m_pressSm);
        const float vph0 = m_vibPhase;
        m_vibPhase += vibRate * dt;
        if (m_vibPhase >= 1.0f) {
            m_vibPhase -= std::floor(m_vibPhase);
            m_vibRateJ = 1.0f + 0.06f * m_rng.bipolar();
        }

        // The breath: from a whisper just over the reeds' threshold to a hard
        // draw (normalised to the hardest).
        const float breath = 0.2f + 0.8f * std::pow(m_pressSm, 0.9f);

        // Per-slot control, at the block's rate.
        float hzS[2] = {}, pS[2] = {}, pA[2] = {};
        for (int k = 0; k < 2; ++k) {
            Slot &s = m_slot[k];
            if (!s.live)
                continue;
            const bool current = k == m_cur && c.gate;
            const float target = current ? breath : 0.0f;
            const float tau = current ? (s.p < 0.6f * breath ? lerpf(0.03f, 0.006f, vel) : 0.012f)
                                      : (k == m_cur ? 0.035f : 0.008f);
            s.p += (target - s.p) * (1.0f - std::exp(-dt / tau));
            if (!current && s.p < 1e-4f && s.aC < 1e-3f) {
                s.live = false;
                continue;
            }
            // The sounding pitch: what is asked, inside what the hole reaches,
            // the bend falling in from the reed's own pitch at the tract's pace.
            const float sounding = k == m_cur ? clampf(want, s.opt.lo, s.opt.hi) : s.pitch;
            const float depthT = std::max(s.opt.natural - sounding, 0.0f);
            s.depthSm += (depthT - s.depthSm) * (1.0f - std::exp(-dt / 0.1f));
            s.pop *= std::exp(-dt / 0.02f);
            float pitch = sounding + (depthT - s.depthSm) - 1.0f * s.pop;
            const bool over = s.opt.action == Overblow || s.opt.action == Overdraw;
            s.beta = s.opt.depth > 0 ? clampf(s.depthSm / s.opt.depth, 0.0f, 1.0f) : 0.0f;
            // Bent notes and overblows waver with the breath.
            const float vib = std::sin(kTwoPi * vph0);
            pitch += vib * vibDepth * (0.05f + 0.5f * s.beta + 0.5f * (over ? 1.0f : 0.0f));
            if (over)
                s.wobble += (m_rng.bipolar() * 1.8f - s.wobble) * (1.0f - std::exp(-dt / 0.06f)); // (a wander of ten cents or so)
            pitch += over ? s.wobble : 0.0f;
            s.pitch = sounding;
            hzS[k] = midiToHz(double(pitch + base - fold));
            pS[k] = s.p * (1.0f + vibDepth * vib);
            pA[k] = s.first ? pS[k] : s.p0;
            s.p0 = pS[k];

            // The swings: from rest above the threshold, exponentially, to
            // where the breath holds them.
            const float th = 0.1f + 0.14f * s.beta + (over ? 0.22f : 0.0f);
            const float excess = std::max(pS[k] - th, 0.0f) / (1.0f - th);
            const float aMax = 1.5f * std::sqrt(excess);
            const float lambda = kTwoPi * hzS[k] * 0.16f * std::max(pS[k] - th, 0.0f) + 25.0f;
            auto grow = [&](float &a, float target, float seed) {
                if (target <= 1e-4f) {
                    a *= std::exp(-dt / 0.012f);
                    return;
                }
                a = std::max(a, seed);
                if (a < target) {
                    const float q = a / target;
                    a += dt * lambda * a * (1.0f - q * q);
                    a = std::min(a, target);
                } else {
                    a += (target - a) * (1.0f - std::exp(-dt / 0.02f));
                }
            };
            const float seed = pS[k] > th ? 0.004f + 0.05f * s.kick : 0.0f;
            s.kick *= std::exp(-dt / 0.02f);
            s.wJit += (1.0f + 0.25f * m_rng.bipolar() - s.wJit) * (1.0f - std::exp(-dt / 0.02f));
            float tC, tO;
            if (over) {
                tC = 0.06f * aMax; // choked
                tO = 0.4f * aMax;
            } else {
                tC = aMax * (1.0f - 0.45f * s.beta);
                tO = aMax * (0.07f + 0.35f * s.beta);
            }
            s.aC0 = s.aC;
            s.aO0 = s.aO;
            grow(s.aC, tC, over ? 0.0f : seed);
            grow(s.aO, tO, over ? seed : 0.25f * seed);
            // Tongue-block: the neighbouring holes' reeds, same breath, their own pitch.
            const float nb = current ? brass::smoothStep(0.25f, 0.85f, m_fatSm) : 0.0f;
            for (int j = 0; j < 2; ++j) {
                const int h = s.opt.hole + (j == 0 ? -1 : 1);
                s.nb0[j] = s.nbA[j];
                if (h < 0 || h >= kHoles || over) {
                    s.nbA[j] *= std::exp(-dt / 0.01f);
                    continue;
                }
                const bool blowSide = s.opt.action == Blow;
                const float semi = float(blowSide ? kBlow[h] : kDraw[h]);
                s.nbInc[j] = midiToHz(double(semi + base - fold)) / m_rate;
                grow(s.nbA[j], aMax * 0.85f * nb, nb > 0.01f ? 0.004f : 0.0f);
            }
        }

        // --- the tract, the hands, the plates ----------------------------------------------------------
        Slot &cs = m_slot[m_cur];
        const float tractHz = cs.live ? hzS[m_cur] : 400.0f;
        const bool overNow = cs.live && (cs.opt.action == Overblow || cs.opt.action == Overdraw);
        const float tractW = cs.live ? 0.4f * cs.beta + (overNow ? 0.2f : 0.0f) : 0.0f;
        m_tract.set(std::max(tractHz, 60.0f), 3.2f, m_rate);
        m_bentLp.set(std::max(tractHz * lerpf(10.0f, 4.0f, cs.live ? std::sqrt(cs.beta) : 0.0f), 300.0f), m_rate);
        const float bentMix = cs.live ? 0.5f * std::sqrt(cs.beta) : 0.0f;
        // The hands: shut, a cavity that passes little over half a kilohertz;
        // open, nothing in the way.
        const float handHz = 350.0f * std::exp2(5.2f * m_handsSm);
        m_hands.set(std::min(handHz, 0.45f * m_rate), lerpf(1.3f, 0.54f, m_handsSm), m_rate);
        m_hands2.set(std::min(handHz, 0.45f * m_rate), 1.31f, m_rate);
        const float handsOpen = brass::smoothStep(0.8f, 1.0f, m_handsSm);
        // The leak through the opening reed's slot and the jet's turbulence.
        m_air.set(3400.0f, 0.7f, m_rate);

        // Level: dU/dt rises with the pitch; even the compass out, and the
        // cupped hands' loss of highs partly made up (a cupped harp is held
        // closer to the mouth and the ear).
        kChamber = std::min(kTwoPi * 2.5f * tractHz / m_rate, 0.9f);
        const float noteNorm = std::pow(clampf(tractHz / 440.0f, 0.25f, 4.0f), -0.8f);
        const float handComp = lerpf(1.25f, 1.0f, std::sqrt(m_handsSm));
        const float out = 0.06f * noteNorm * handComp * (0.35f + 0.85f * m_pressSm) *
                          (1.0f - 0.65f * (cs.live ? cs.beta : 0.0f)) * (overNow ? 0.35f : 1.0f) * g; // (a deep bend, an overblow: quieter)

        float peak = 0;
        for (int i = 0; i < n; ++i) {
            float leak = 0;
            // The reeds at twice the rate: their flow's pulses are sharp.
            for (int sub = 0; sub < 2; ++sub) {
                const float t = (float(i) + 0.5f * float(sub + 1)) / float(n);
                float flowDiff = 0;
                for (int k = 0; k < 2; ++k) {
                    Slot &s = m_slot[k];
                    if (!s.live)
                        continue;
                    const float inc = 0.5f * hzS[k] / m_rate;
                    s.ph += inc;
                    s.ph -= std::floor(s.ph);
                    const float pNow = lerpf(pA[k], pS[k], t);
                    const float sq = std::sqrt(std::max(pNow, 0.0f));
                    const float aC = lerpf(s.aC0, s.aC, t), aO = lerpf(s.aO0, s.aO, t);
                    // The closing reed rests a little out of its slot and is
                    // blown into it; the opening one is held out of its own.
                    const float cC = kSetC - kPushC * pNow;
                    // (An overblow's opening reed swings through its slot: its
                    // flow still comes in pulses, thin but edgy.)
                    const bool overS = s.opt.action >= Overblow;
                    const float cO = overS ? 0.6f * aO + 0.04f : 0.3f + 0.55f * pNow;
                    const float w = clampf((0.02f + 3.0f * inc * (aC + aO + 0.1f)) * s.wJit, 0.02f, 0.5f);
                    const float xC = cC + aC * brass::fastSin2Pi(s.ph);
                    float ph2 = s.ph + 0.31f + 0.15f * s.beta; // (the partner lags further as it takes over)
                    ph2 -= std::floor(ph2);
                    const float xO = cO + aO * brass::fastSin2Pi(ph2);
                    const float apO = aperture(xO, w);
                    float u = sq * (aperture(xC, w) + apO);
                    for (int j = 0; j < 2; ++j) {
                        const float an = lerpf(s.nb0[j], s.nbA[j], t);
                        if (an < 1e-4f)
                            continue;
                        s.nbPh[j] += 0.5f * s.nbInc[j];
                        s.nbPh[j] -= std::floor(s.nbPh[j]);
                        u += sq * (aperture(cC + an * brass::fastSin2Pi(s.nbPh[j]),
                                            clampf(0.02f + 3.0f * s.nbInc[j] * an, 0.02f, 0.5f)) -
                                   0.035f);
                    }
                    if (s.first) {
                        s.u1 = u;
                        s.first = false;
                    }
                    flowDiff += u - s.u1;
                    s.u1 = u;
                    // (An overblow's opening reed stands out of its slot: the
                    // channel leaks freely past it.)
                    if (sub == 1)
                        leak += sq * (apO - 0.035f) * (s.opt.action >= Overblow ? 1.6f : 0.4f) + 0.15f * sq * aC;
                }
                m_os.push(flowDiff);
            }
            const float flowDiff = m_os.read();
            // dU/dt (per sample; the rate cancels in the level), and the flow
            // itself under a few times the note: the comb, the cover plates
            // and the hands make a small chamber in front of the reeds whose
            // air the low harmonics push as a whole (est.).
            m_flow = m_flow * m_leak + flowDiff;
            float y = (flowDiff + kChamber * m_flow) * (m_rate / 48000.0f) * 12.0f;
            // The bend: the tract's resonance on the note, the highs drawn off.
            const float tr = m_tract.step(y).band;
            const float bl = m_bentLp.step(y);
            y = y + (bl - y) * bentMix + tr * tractW * (0.5f / 3.2f);
            // Air.
            y += m_air.step(m_rng.bipolar()).band * leak * 0.35f;
            // The plates and comb, the hands round them.
            y = m_plate.step(y);
            const float hy = m_hands2.step(m_hands.step(y).low).low;
            // (Cupped hands leak: the buzz is muffled, never gone.)
            y = hy + (y - hy) * std::max(handsOpen, 0.12f);
            y = m_top2.step(m_top1.step(y));
            float mono = m_dc.step(y * out);
            mono = fastTanh(mono * 1.4f) * (1.0f / 1.4f);
            // A small room around it.
            m_room.push(mono);
            const float rv = m_roomLp.step(0.5f * m_room.read(m_tap1) - 0.33f * m_room.read(m_tap2) + 0.22f * m_room.read(m_tap3));
            const float ol = mono + 0.1f * rv, orr = mono - 0.06f * rv + 0.05f * m_room.read(m_tap2);
            if (!std::isfinite(ol) || !std::isfinite(orr)) {
                silence();
                return;
            }
            l[i] += ol;
            r[i] += orr;
            peak = std::max(peak, std::fabs(ol));
        }
        m_tail = std::max(peak, m_tail * std::exp(-dt / 0.05f));
        if (m_tail < 1e-7f)
            m_tail = 0;
    }

private:
    struct Slot {
        bool live = false;
        Option opt;
        float p = 0;          // the breath in this hole
        float ph = 0;         // the reeds' phase
        float aC = 0, aO = 0; // the closing and opening reeds' swings
        float aC0 = 0, aO0 = 0;
        float depthSm = 0;    // the bend as the tract has it
        float beta = 0;       // and as a share of the deepest
        float pitch = 0;      // the sounding pitch (semitones over hole 1 blow)
        float pop = 0;        // an overblow's jump into pitch
        float wobble = 0;     // an overblow's unsteadiness
        float kick = 0;       // an articulation's push on the reed
        float u1 = 0;         // the last flow
        float wJit = 1;       // the tip's edge, never quite the same cycle to cycle
        bool first = true;
        float p0 = 0;         // the breath at the last block's end, for the ramp
        float nbA[2] = {}, nb0[2] = {}, nbPh[2] = {}, nbInc[2] = {};
    };

    void moveTo(const Option &o, bool articulated, float vel, float target) {
        Slot &cur = m_slot[m_cur];
        const bool same = cur.live && cur.opt.hole == o.hole && cur.opt.action == o.action;
        if (same) {
            if (articulated) {
                cur.kick = std::max(cur.kick, vel);
                // A re-articulated bent note dips again.
                cur.depthSm *= 0.4f;
            }
            return;
        }
        const bool sameBreath = cur.live && (cur.opt.action == o.action ||
                                             (cur.opt.action == Overblow && o.action == Blow) ||
                                             (cur.opt.action == Blow && o.action == Overblow) ||
                                             (cur.opt.action == Overdraw && o.action == Draw) ||
                                             (cur.opt.action == Draw && o.action == Overdraw));
        const float carried = cur.live ? cur.p : 0.0f;
        const int next = 1 - m_cur;
        Slot &s = m_slot[next];
        s = Slot{};
        s.live = true;
        s.opt = o;
        s.first = true; // its flow starts from what it is, not from a step
        // Sliding the harp along with the same breath: the air keeps going.
        // Turning the breath round passes through nothing.
        s.p = sameBreath && !articulated ? 0.6f * carried : 0.0f;
        s.kick = articulated ? vel : 0.3f;
        s.ph = m_rng.unit();
        // Reached only bent: the bend falls in from the reed's own pitch (a
        // sharp attack already halfway there: the tract set before the breath).
        s.depthSm = std::max(o.natural - target, 0.0f) * (articulated && vel > 0.6f ? 0.12f : 0.0f);
        s.pitch = o.natural;
        s.pop = (o.action == Overblow || o.action == Overdraw) ? 1.0f : 0.0f;
        m_cur = next;
    }

    float m_rate = 48000;
    Rng m_rng;
    Slot m_slot[2];
    int m_cur = 0;
    int m_lastNote = -1000;
    Svf m_tract, m_hands, m_hands2, m_air;
    OnePoleLp m_bentLp;
    brass::Halfband15 m_os;
    float m_flow = 0, m_leak = 0.995f, kChamber = 0.2f;
    brass::Biquad m_plate, m_top1, m_top2;
    Delay m_room;
    OnePoleLp m_roomLp;
    float m_tap1 = 300, m_tap2 = 600, m_tap3 = 900;
    DcBlock m_dc;
    float m_handsSm = -1, m_pressSm = -1, m_fatSm = 0;
    float m_held = 0, m_vibPhase = 0, m_vibRateJ = 1;
    float m_tail = 0;
    float m_articulate = 0;
    bool m_wasGate = false;
    bool m_asleep = false;
};

} // namespace tf::harp
