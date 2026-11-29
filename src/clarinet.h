#pragma once

// A B♭ clarinet, as physics: a single cane reed beating on its mouthpiece,
// closing one end of a cylindrical bore whose other end the open tone holes
// make. The survey behind it is docs/clarinet-research.md; how it is played
// and what each constant stands for is docs/clarinet.md.
//
//   the bore     a cylinder, which is the one bore a pair of delay lines
//                represents exactly: a wave runs down to the open end, is
//                turned back there inverted (the open end's reflection, −H:
//                near −1 low down, falling away above the open tone-hole
//                lattice's cutoff, ~1.5 kHz, where the holes let the wave
//                out), and runs back to the reed, which, as a valve shut by
//                pressure, reflects it the right way up. A closed end and an
//                open one: the resonances stand at the odd multiples of the
//                first only, and the reed, locked on the first, makes a tone
//                whose odd harmonics dominate below the cutoff (the
//                chalumeau's hollow sound) and whose even ones come back above
//                it, where the bore no longer shapes the spectrum. What is
//                heard is what the open end lets out, (1 − H): the highs.
//   the reed     a mass on a spring with the lip's damping (2.4 kHz, Q 2),
//                closed by the pressure across it, beating shut against the
//                lay; the flow through the slit is Bernoulli's, w·h·√Δp,
//                which falls as the slit closes: the negative resistance that
//                feeds the bore. Solved with the bore each sample explicitly
//                (Guillemain, Kergomard & Voinier 2005): the reed's opening
//                comes from the last pressure, and the flow is then the root
//                of a quadratic. Kergomard's γ (the mouth pressure over the
//                reed's closing pressure) is the breath: from the threshold
//                (≈ 0.4, a near sine) through the square-wave mezzo forte to
//                a beating reed (from 0.5: the bright, edgy forte); ζ is the
//                embouchure (the lip's opening of the slit).
//   registers    the register key: a small vent a third of the way down the
//                chalumeau tube, near the pressure node of its second
//                resonance (3·f1), which it leaves alone while spoiling the
//                first. The reed then locks onto the twelfth: the clarion is
//                the chalumeau's tubes, overblown, and its colour changes
//                (its resonances now at 1/3, 5/3, 7/3 of the note). The vent
//                is a real shunt in the waveguide (the inertance of a hole
//                3 mm across in a chimney), so the break is the bore's
//                doing. Above B♭5 the altissimo: the vent a fifth of the way
//                down, the fifth mode.
//   tuning       the bore's length is found for each note from the very
//                filters and delays it is built of: the input reflectance at
//                the reed is computed, and the length set where its phase is
//                zero at the note (Newton's method), with the reed's own
//                volume added; so every note is in tune, gliding or not.
//   the player   breath (with its turbulence through the slit, which rises
//                with the flow), the tongue (the reed held shut while the
//                breath comes up, then let go: the crisp attack; a breath
//                attack, unarticulated, speaks from nothing), the lip (the
//                embouchure, and a lip bend), a jaw vibrato that a jazz or
//                klezmer player leans into and a classical one leaves out.

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>

#include "brass.h"
#include "dsp.h"

namespace tf::clar {

using cf = std::complex<double>;

// The register the note is played in: the mode of the tube the reed locks onto.
enum Register : int { Chalumeau = 0, Clarion, Altissimo, kRegisters };
constexpr int kMode[kRegisters] = {1, 3, 5};
// The lowest note (written E3 on a B♭ clarinet, sounding D3), the first
// clarion note (written B4, sounding A4) and the first altissimo played on
// the fifth mode (sounding F♯6; from B5 up to F6 the throat and short
// fingerings take the register key, a twelfth up, as G4 + key gives D6).
constexpr float kLowMidi = 50.0f;
constexpr float kClarionMidi = 69.0f;
constexpr float kAltissimoMidi = 200.0f; // (off: see docs/clarinet.md, open points)
// The throat tones (sounding F4 to A♭4): a short tube vented through the
// throat keys, weaker and stuffier.
constexpr float kThroatMidi = 65.0f;

// The vent (register key): a hole 4.8 mm across in a chimney 10 mm long
// (its end corrections in), on a bore 14.8 mm across, as an inertance over
// the bore's characteristic impedance. A real register hole is smaller
// (about 3 mm in a 13 mm tube) but also juts into the bore; at the real size
// this bore's first mode survives above E5 and steals the note (est.: sized
// so the twelfth holds from A4 to F6, docs/clarinet.md).
constexpr double kBoreR = 0.0074, kVentR = 0.0024, kVentL = 0.010, kC = 345.0;
// The reed's equivalent length (see tuneBore).
constexpr double kReedL = 0.0022;
// The breath, as γ: from just over the note's threshold to a hard, beating forte.
constexpr float kGammaHi = 0.78f;

inline Register registerFor(float midi, Register was) {
    // A little hysteresis, so a vibrato on the break doesn't flip it.
    const float h = 0.3f;
    const float up1 = kClarionMidi - 0.5f + (was >= Clarion ? -h : h);
    const float up2 = kAltissimoMidi - 0.5f + (was >= Altissimo ? -h : h);
    return midi >= up2 ? Altissimo : midi >= up1 ? Clarion : Chalumeau;
}

// The bore as the waveguide has it, for the tuning: the delay to the vent
// and on from it (samples, one way), the open end's reflection, the vent.
struct BoreSpec {
    double d1 = 50, d2 = 100;
    double endG = 0.97;               // the open end's reflection at DC (wall losses in)
    double b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0; // its low-pass: a fourth-order Butterworth,
    double c0 = 1, c1 = 0, c2 = 0, e1 = 0, e2 = 0; // as two sections
    double ventM = 50, ventR = 0.2;   // the vent: inertance and resistance (over Z_c, samples)
    bool vent = false;
    double reedV = 0;                 // the reed's equivalent length, samples (one way)
};

inline cf endReflection(const BoreSpec &b, double w) {
    const cf z1 = std::polar(1.0, -w), z2 = std::polar(1.0, -2.0 * w);
    const cf h = (b.b0 + b.b1 * z1 + b.b2 * z2) / (1.0 + b.a1 * z1 + b.a2 * z2) *
                 (b.c0 + b.c1 * z1 + b.c2 * z2) / (1.0 + b.e1 * z1 + b.e2 * z2);
    return -b.endG * h;
}

// The input reflectance seen from the reed (the wave sent down, as it comes back).
inline cf inputReflectance(const BoreSpec &b, double w) {
    const cf r2 = endReflection(b, w) * std::polar(1.0, -2.0 * w * b.d2);
    cf r1 = r2;
    if (b.vent) {
        // The load past the vent, in parallel with the vent's own impedance
        // (as the waveguide integrates it: M·(e^{jω} − 1) + R).
        const cf z2 = (1.0 + r2) / (1.0 - r2);
        const cf zh = b.ventM * (std::polar(1.0, w) - 1.0) + b.ventR;
        const cf zl = z2 * zh / (z2 + zh);
        r1 = (zl - 1.0) / (zl + 1.0);
    }
    return r1 * std::polar(1.0, -2.0 * w * (b.d1 + b.reedV));
}

class Clarinet {
public:
    struct Control {
        float hz = 293.66f;  // the note (the lip bend and vibrato in it)
        float press = 0.55f; // breath 0..1
        float lip = 0.5f;    // embouchure 0 (a loose, dark, woody lip) .. 1 (firm, bright: jazz)
        float vel = 0.8f;    // the tongue
        float air = 0.0f;    // breathiness 0..1 (a slacker lip, more air through the slit)
        bool gate = false;
    };

    void init(float rate, uint32_t seed = 0xC1A2u) {
        m_rate = rate;
        m_scale = double(rate) / 48000.0;
        m_rng = Rng(seed);
        // One way down the longest tube (D3 on the chalumeau, 147 Hz, and a
        // margin for a lip bend), the vent anywhere along it.
        const size_t len = size_t(rate / (4.0f * 120.0f)) + 16;
        for (auto &d : m_line)
            d.init(len);
        m_maxD = float(len) - 6.0f;
        m_room.init(size_t(0.03f * rate));
        m_tap1 = 0.0083f * rate;
        m_tap2 = 0.0149f * rate;
        m_tap3 = 0.0227f * rate;
        m_roomLp.set(3200.0f, rate);
        m_noiseBp.set(2600.0f, 0.6f, rate);
        m_airBp.set(3000.0f, 0.7f, rate);
        m_body.setPeak(2200.0f, 0.9f, 2.0f, rate);
        m_top1.setLowPass(9000.0f, 0.541f, rate);
        m_top2.setLowPass(9000.0f, 1.307f, rate);
        m_dc.r = std::exp(-kTwoPi * 20.0f / rate);
        m_releaseInc = 1.0f / (0.0015f * rate);
        // What the ear starts from: the clarion's twelfths a little flat,
        // more so up high (measured on this bore, mezzo forte).
        for (int k = 0; k < kEarSlots; ++k) {
            const float m = kLowMidi + float(k);
            m_earMem[k] = m >= kClarionMidi ? 3.0f + 0.7f * (m - kClarionMidi) + (m > 87.0f ? 8.0f : 0.0f) : 0.0f;
        }
        silence();
    }

    void silence() {
        for (auto &d : m_line)
            d.clear();
        m_h = m_h1 = 1.0f;
        m_uh = 0;
        m_end1 = m_end2 = m_endY1 = m_endY2 = m_endZ1 = m_endZ2 = m_endW1 = m_endW2 = 0;
        m_gamma = 0;
        m_breath = 0;
        m_tongue = 0;
        m_tongueHold = 0;
        m_out1 = 0;
        m_reg = Chalumeau;
        m_haveBore = false;
        m_held = 0;
        m_vibPhase = 0;
        m_energy = 0;
        m_tail = 0;
        m_lift = 0;
        m_earC = 0;
        m_earSlot = -1;
        m_earBp.reset();
        m_earPrev = 0;
        m_earLast = -1e9f;
        m_earSum = 0;
        m_earN = 0;
        m_earDt = 0;
        m_wasGate = false;
        m_room.clear();
        m_roomLp.y = 0;
        m_noiseBp.reset();
        m_airBp.reset();
        m_body.reset();
        m_top1.reset();
        m_top2.reset();
        m_dc = DcBlock{0, 0, m_dc.r};
        m_pressSm = -1;
        m_lipSm = 0.5f;
        m_ventOpen = 0;
        m_breakT = 0;
    }

    // A tongued note: the tongue on the reed, then off it.
    void tongue(float vel) {
        const float v = clampf(vel, 0.0f, 1.0f);
        m_tongue = 1.0f;
        // Held a little shorter the sharper the attack.
        m_tongueHold = lerpf(0.022f, 0.009f, v);
        m_tongueVel = v;
    }

    bool active() const { return m_breath > 1e-3f || m_tail > 2e-4f; }

    Register reg() const { return m_reg; }
    // The bore's one-way length for the note, in seconds (for the tests).
    float boreSeconds() const { return float((m_spec.d1 + m_spec.d2) / (48000.0 * m_scale)); }
    float gamma() const { return m_gamma; }
    float reedOpening() const { return m_h; }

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
        const float lip = brass::safeClamp(c.lip, 0.0f, 1.0f, 0.5f);
        const float vel = brass::safeClamp(c.vel, 0.05f, 1.0f, 0.8f);
        const float airK = brass::safeClamp(c.air, 0.0f, 1.0f, 0.0f);
        float hz = brass::safeClamp(c.hz, 30.0f, 4000.0f, 293.66f);
        const float g = brass::safeClamp(gain, 0.0f, 8.0f, 1.0f);
        // Under the lowest note, an octave up (a B♭ clarinet has no lower).
        while (hz < midiToHz(kLowMidi - 0.6))
            hz *= 2.0f;
        // Over F♯6 (where this bore's twelfth stops holding), an octave down.
        while (hz > midiToHz(90.6))
            hz *= 0.5f;
        const float midi = 69.0f + 12.0f * std::log2(hz / 440.0f);

        const bool fresh = c.gate && !m_wasGate;
        if (fresh || m_pressSm < 0) {
            m_pressSm = press;
            m_lipSm = lip;
            m_held = 0;
            // (Always tongued: a slow breath entry from nothing lets this bore's
            // third mode speak first, a squeak a twelfth up; see the open points.)
            if (m_tongue <= 0.0f && m_breath < 0.05f)
                tongue(vel);
        }
        m_wasGate = c.gate;
        m_pressSm += (press - m_pressSm) * (1.0f - std::exp(-dt / 0.015f));
        m_lipSm += (lip - m_lipSm) * (1.0f - std::exp(-dt / 0.03f));
        if (c.gate)
            m_held += dt;

        // --- the bore for this note ---------------------------------------------------------------
        const Register reg = registerFor(midi, m_reg);
        if (reg != m_reg && m_haveBore)
            m_breakT = 1.0f; // the fingers and the register key, moving
        m_reg = reg;
        const bool throat = reg == Chalumeau && midi >= kThroatMidi;
        // The ear: the clarion's twelfths are lipped into tune (the register
        // vent puts them a little flat, more so up high), each note's
        // correction remembered from the last time it was played.
        const int slot = std::clamp(int(std::lround(midi - kLowMidi)), 0, kEarSlots - 1);
        if (slot != m_earSlot || fresh) {
            if (m_earSlot >= 0)
                m_earMem[m_earSlot] = m_earC;
            m_earC = m_earMem[slot];
            m_earSlot = slot;
            m_earWait = 0.09f; // (past the fingers' and the register key's transient)
        }
        tuneBore(hz * std::exp2(m_earC / 1200.0f), reg, throat);
        // (A loose lip plays a little flat, the ear content with it: up to 12 cents.)
        const float lipFlat = -24.0f * std::max(0.5f - m_lipSm, 0.0f);
        m_earBp.set(hz, 1.5f, m_rate);
        // The vent opens with the register key (a few milliseconds).
        const float ventT = reg == Chalumeau ? 0.0f : 1.0f;
        m_ventOpen += (ventT - m_ventOpen) * (1.0f - std::exp(-dt / 0.003f));
        const float ventInvM = float(m_ventOpen / m_spec.ventM);

        // --- the breath --------------------------------------------------------------------------
        // γ from just over the threshold (a soft, near-sine tone) to a beating
        // forte; a breath held at the top climbs a little further.
        // (From the note's own threshold, measured on this bore at an
        // ordinary lip: the throat tones' and the clarion's are higher, and
        // an ear that blows a note that won't speak a little harder.)
        const float th = (reg == Chalumeau ? (throat ? 0.455f : 0.383f + 0.0006f * (midi - kLowMidi)) : 0.432f) +
                         0.02f * (0.5f - m_lipSm) + m_lift;
        const float gTarget = c.gate ? th + 0.012f + (kGammaHi - th) * std::pow(m_pressSm, 1.15f) : 0.0f;
        const float attackTau = lerpf(0.05f, 0.012f, vel);
        m_breath += ((c.gate ? 1.0f : 0.0f) - m_breath) * (1.0f - std::exp(-dt / (c.gate ? attackTau : 0.028f)));
        // The jaw's vibrato on γ (and so on loudness) a held note grows; its
        // pitch part is the page's.
        m_vibPhase += 5.3f * dt;
        m_vibPhase -= std::floor(m_vibPhase);
        // A held note: the jaw's vibrato a little on the breath too, and the
        // breath's own slow drift (half a dB or so).
        const float vibOn = brass::smoothStep(0.45f, 1.1f, m_held);
        m_drift += (m_rng.bipolar() * 0.012f - m_drift) * (1.0f - std::exp(-dt / 0.35f));
        const float gMod = 1.0f + 0.015f * vibOn * brass::fastSin2Pi(m_vibPhase) + m_drift;
        const float gamma1 = gTarget * gMod * std::min(1.0f, m_breath * 1.15f);
        const float gamma0 = m_gamma;
        m_gamma = gamma1;
        // The embouchure: a firm lip (high on the pad) opens the slit a little
        // less but stiffens the reed (higher, brighter); a loose one, a
        // bigger, darker reed opening; ζ 0.26 .. 0.42.
        const float zeta = (0.38f - 0.06f * m_lipSm) * (0.82f + 0.9f * std::pow(m_pressSm, 1.3f)); // (a forte opens up)
        const float reedHz = 1500.0f + 1400.0f * m_lipSm;
        const float reedQ = 1.6f + 1.2f * m_lipSm;
        const double wr = kTwoPi * reedHz / m_rate;
        // h'' + (ωr/Q) h' + ωr² (h − 1 + Δp) = 0, central differences.
        const float cA = float(1.0 + wr / (2.0 * reedQ));
        const float k1 = float(2.0 - wr * wr) / cA, k2 = float(1.0 - wr / (2.0 * reedQ)) / cA, k3 = float(wr * wr) / cA;
        // Breath noise: the jet's turbulence, rising with the flow (and the slack lip).
        const float sigma = 0.012f + 0.03f * airK + 0.04f * (1.0f - m_lipSm) + 0.05f * m_breakT;
        m_noiseBp.set(lerpf(1800.0f, 3200.0f, m_lipSm), 0.6f, m_rate);

        // The tongue: on the reed while the breath comes up, then off.
        if (m_tongue > 0.0f) {
            m_tongueHold -= dt;
            if (m_tongueHold <= 0.0f)
                m_tongue = 0.0f;
        }
        const bool tongued = m_tongue > 0.0f;

        // Throat tones lose more; the break blurs briefly.
        m_breakT *= std::exp(-dt / 0.012f);

        const float d1 = float(m_spec.d1), d2 = float(m_spec.d2);
        const float d1a = float(m_d1Was), d2a = float(m_d2Was);
        m_d1Was = m_spec.d1;
        m_d2Was = m_spec.d2;
        const float eb0 = float(m_spec.b0 * m_spec.endG), eb1 = float(m_spec.b1 * m_spec.endG),
                    eb2 = float(m_spec.b2 * m_spec.endG), ea1 = float(m_spec.a1), ea2 = float(m_spec.a2);
        const float ec0 = float(m_spec.c0), ec1 = float(m_spec.c1), ec2 = float(m_spec.c2), ed1 = float(m_spec.e1),
                    ed2 = float(m_spec.e2);
        const float ventR = float(m_spec.ventR);
        // What the open end lets out, levelled across the compass.
        // (And with the breath: the reed's closing pressure, which these units
        // hide, rises with the lip's force a forte takes; est.)
        const float outK = 0.55f * g * std::pow(clampf(hz / 300.0f, 0.4f, 4.0f), -0.6f) * (0.3f + 1.0f * m_pressSm) * (throat ? 0.8f : 1.0f);

        float peak = 0, energy = 0;
        for (int i = 0; i < n; ++i) {
            const float t = (float(i) + 1.0f) / float(n);
            const float rd1 = std::min(lerpf(d1a, d1, t), m_maxD), rd2 = std::min(lerpf(d2a, d2, t), m_maxD);
            // Read every line first: each read is the wave pushed that many samples ago.
            const float pIn = m_line[3].read(rd1);   // arriving at the reed
            const float pa = m_line[0].read(rd1);    // at the vent, from the reed
            const float pc = m_line[2].read(rd2);    // at the vent, from the end
            const float pb = m_line[1].read(rd2);    // at the open end
            // The reed.
            const float gam = lerpf(gamma0, gamma1, t) *
                              (1.0f + sigma * m_noiseBp.step(m_rng.bipolar()).band * (0.3f + 2.0f * std::fabs(m_lastU)));
            float h = k1 * m_h - k2 * m_h1 - k3 * (m_lastDp) + k3;
            m_h1 = m_h;
            if (h < 0.0f) {
                h = 0.0f;                // beating on the lay
                m_h1 = 0.0f;
            }
            if (tongued) {
                h = 0.0f;                // the tongue on it
                m_h1 = 0.0f;
                m_release = 0.0f;
            } else if (m_release < 1.0f) {
                // The tongue leaves the reed over a millisecond or two, not at once.
                m_release = std::min(1.0f, m_release + m_releaseInc);
                h = std::min(h, m_release);
            }
            m_h = h;
            const float wv = gam - 2.0f * pIn;
            const float zh = zeta * h;
            const float sv = 0.5f * (-zh + std::sqrt(zh * zh + 4.0f * std::fabs(wv)));
            const float u = (wv >= 0.0f ? 1.0f : -1.0f) * zh * sv;
            const float p = 2.0f * pIn + u;
            m_lastDp = gam - p;
            m_lastU = u;
            const float pPlus = pIn + u;
            {
                const float e = m_earBp.step(p).band;
                if (m_earPrev < 0.0f && e >= 0.0f) {
                    const float at = float(i) + m_earPrev / (m_earPrev - e);
                    if (m_earLast > -1e8f) {
                        m_earSum += at - m_earLast;
                        ++m_earN;
                    }
                    m_earLast = at;
                }
                m_earPrev = e;
            }
            // The vent: a shunt, its air's inertia integrated.
            const float pj = pa + pc - 0.5f * m_uh;
            m_uh += (pj - ventR * m_uh) * ventInvM;
            if (m_ventOpen < 1e-3f)
                m_uh *= 0.995f;
            // The open end: back inverted, less what it lets out.
            const float e = eb0 * pb + eb1 * m_end1 + eb2 * m_end2 - ea1 * m_endY1 - ea2 * m_endY2;
            m_end2 = m_end1;
            m_end1 = pb;
            m_endY2 = m_endY1;
            m_endY1 = e;
            const float e2 = ec0 * e + ec1 * m_endZ1 + ec2 * m_endZ2 - ed1 * m_endW1 - ed2 * m_endW2;
            m_endZ2 = m_endZ1;
            m_endZ1 = e;
            m_endW2 = m_endW1;
            m_endW1 = e2;
            const float refl = -e2;
            m_line[0].push(pPlus);
            m_line[1].push(pj - pc);
            m_line[3].push(pj - pa);
            m_line[2].push(refl);
            // What radiates: the open end's transmitted wave (the tone holes),
            // and a little of the vent's.
            float y = (pb + refl) + 0.2f * m_uh * m_ventOpen;
            const float dy = y - m_out1;
            m_out1 = y;
            y = 0.35f * y + 0.65f * dy * 3.0f;
            // The air through the slit itself, heard at the mouthpiece.
            y += (0.01f + 0.05f * airK) * m_airBp.step(m_rng.bipolar()).band * std::sqrt(std::fabs(u) + 1e-6f) * m_breath;
            y = m_body.step(y);
            y = m_top2.step(m_top1.step(y));
            float mono = m_dc.step(y * outK);
            mono = fastTanh(mono * 1.3f) * (1.0f / 1.3f);
            energy += p * p;
            m_room.push(mono);
            const float rv = m_roomLp.step(0.5f * m_room.read(m_tap1) - 0.35f * m_room.read(m_tap2) + 0.2f * m_room.read(m_tap3));
            const float ol = mono + 0.1f * rv, orr = mono - 0.05f * rv + 0.06f * m_room.read(m_tap2);
            if (!std::isfinite(ol) || !std::isfinite(orr)) {
                silence();
                return;
            }
            l[i] += ol;
            r[i] += orr;
            peak = std::max(peak, std::fabs(ol));
        }
        m_energy = energy / float(n);
        m_earLast -= float(n);
        m_earWait -= dt;
        m_earDt += dt;
        // (Heard over a few periods, however short the blocks.)
        if (m_earN >= 3) {
            if (m_earWait <= 0.0f && m_energy > 2e-3f && c.gate) {
                const float heard = m_rate * float(m_earN) / m_earSum;
                const float err = 1200.0f * std::log2(heard / hz) - lipFlat;
                if (std::fabs(err) < 35.0f) // (a wilder reading is another mode, or a transient: not lipped)
                    m_earC = clampf(m_earC - err * (1.0f - std::exp(-m_earDt / 0.08f)), -60.0f, 60.0f);
            }
            m_earSum = 0;
            m_earN = 0;
            m_earDt = 0;
        }
        // The ear: blown and not speaking, a little more breath; speaking, it
        // eases back.
        if (c.gate && m_breath > 0.85f && !tongued) {
            if (m_energy < 2e-4f)
                m_lift = std::min(m_lift + 0.25f * dt, 0.08f);
            else if (m_energy > 2e-3f)
                m_lift *= std::exp(-dt / 3.0f);
        }
        m_tail = std::max(peak, m_tail * std::exp(-dt / 0.04f));
        if (m_tail < 1e-7f)
            m_tail = 0;
        if (!c.gate && m_breath < 1e-3f && m_tail < 2e-4f)
            m_breath = 0;
    }

private:
    // The bore's length for a note: the input reflectance's phase zero at
    // the note, found by Newton's method on the bore's own filters.
    void tuneBore(float hz, Register reg, bool throat) {
        const int mode = kMode[reg];
        BoreSpec b;
        const double fs = 48000.0 * m_scale;
        // The open end: the tone-hole lattice's cutoff, its reflection a
        // low-pass, fourth order in the clarion (under the cutoff the wave comes back, over it
        // the open holes let it out); lower on the throat tones' short vented tube.
        const double fc = reg == Chalumeau ? (throat ? 950.0 : 1150.0) : std::max(1600.0, 2.0 * double(hz));
        {
            auto lp = [&](double q, double &n0, double &n1, double &n2, double &m1, double &m2) {
                const double w0 = 2.0 * M_PI * fc / fs, cw = std::cos(w0), sw = std::sin(w0);
                const double al = sw / (2.0 * q), a0 = 1.0 + al;
                n0 = (1.0 - cw) / 2.0 / a0;
                n1 = (1.0 - cw) / a0;
                n2 = n0;
                m1 = -2.0 * cw / a0;
                m2 = (1.0 - al) / a0;
            };
            if (reg == Chalumeau) {
                // (Second order, softer: with a steeper cutoff this bore's third
                // mode loses too little and competes with the first near the
                // threshold, the low notes squeaking a twelfth up.)
                lp(0.55, b.b0, b.b1, b.b2, b.a1, b.a2);
            } else {
                lp(0.5412, b.b0, b.b1, b.b2, b.a1, b.a2);
                lp(1.3066, b.c0, b.c1, b.c2, b.e1, b.e2);
            }
        }
        // Wall losses (visco-thermal, at the tube's own fundamental): e^(−2αL).
        const double fTube = double(hz) / mode;
        const double L = kC / (4.0 * fTube);
        const double alpha = 2.96e-5 * std::sqrt(std::max(double(hz), 1.0)) / kBoreR;
        b.endG = std::exp(-2.0 * alpha * L) * (throat ? 0.95 : 1.0);
        // The vent: a third of the way down for the twelfth, a fifth for the
        // altissimo's fifth mode (its own pressure nodes nearest the reed).
        const double frac = reg == Altissimo ? 0.2 : 1.0 / 3.0;
        b.vent = reg != Chalumeau;
        b.ventM = (kBoreR * kBoreR) / (kVentR * kVentR) * (kVentL / kC) * fs;
        b.ventR = 0.25;
        // The reed's equivalent volume: the air its swing sweeps and its
        // compliance make the bore play longer, by about 2 mm here (measured
        // on this model: every chalumeau note ~0.3 samples at 48 kHz flat;
        // real clarinets' reeds add ~10 mm, of which the mouthpiece's own
        // volume, not modelled apart, is most).
        b.reedV = kReedL / kC * fs;
        const double w = 2.0 * M_PI * hz / fs;
        // A first guess from the ideal tube (round trip = mode half periods
        // less the end's phase), then Newton on the reflectance's phase.
        double total = (m_haveBore && m_lastMode == mode) ? (m_spec.d1 + m_spec.d2) : mode * fs / (4.0 * hz);
        for (int it = 0; it < 6; ++it) {
            b.d1 = frac * total;
            b.d2 = (1.0 - frac) * total;
            const double ph = std::arg(inputReflectance(b, w));
            // d(phase)/d(total) ≈ −2ω; aim at phase 0 (a pressure maximum at the reed).
            const double step = ph / (2.0 * w);
            total += step;
            if (std::fabs(step) < 1e-4)
                break;
        }
        total = std::clamp(total, 6.0, double(m_maxD) * 0.98);
        b.d1 = std::max(frac * total, 2.5);
        b.d2 = std::max((1.0 - frac) * total, 2.5);
        if (!m_haveBore) {
            m_d1Was = b.d1;
            m_d2Was = b.d2;
        }
        m_spec = b;
        m_lastMode = mode;
        m_haveBore = true;
    }

    float m_rate = 48000;
    double m_scale = 1;
    Rng m_rng;
    Delay m_line[4]; // reed→vent, vent→end, end→vent, vent→reed
    float m_maxD = 100;
    BoreSpec m_spec;
    double m_d1Was = 50, m_d2Was = 100;
    int m_lastMode = 1;
    bool m_haveBore = false;
    Register m_reg = Chalumeau;
    float m_h = 1, m_h1 = 1, m_lastDp = 0, m_lastU = 0;
    float m_uh = 0;
    float m_end1 = 0, m_end2 = 0, m_endY1 = 0, m_endY2 = 0, m_endZ1 = 0, m_endZ2 = 0, m_endW1 = 0, m_endW2 = 0;
    float m_gamma = 0, m_breath = 0;
    float m_tongue = 0, m_tongueHold = 0, m_tongueVel = 0.8f;
    float m_out1 = 0;
    float m_ventOpen = 0, m_breakT = 0;
    float m_held = 0, m_vibPhase = 0, m_drift = 0, m_release = 1, m_releaseInc = 0.014f;
    float m_pressSm = -1, m_lipSm = 0.5f;
    float m_energy = 0, m_tail = 0, m_lift = 0;
    static constexpr int kEarSlots = 48;
    float m_earMem[kEarSlots] = {}, m_earC = 0, m_earWait = 0;
    int m_earSlot = -1;
    Svf m_earBp;
    float m_earPrev = 0, m_earLast = -1e9f, m_earSum = 0, m_earDt = 0;
    int m_earN = 0;
    bool m_wasGate = false;
    bool m_asleep = false;
    Delay m_room;
    OnePoleLp m_roomLp;
    float m_tap1 = 400, m_tap2 = 700, m_tap3 = 1100;
    Svf m_noiseBp, m_airBp;
    brass::Biquad m_body, m_top1, m_top2;
    DcBlock m_dc;
};

} // namespace tf::clar
