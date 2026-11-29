#pragma once

// A solo violin and pizzicato strings, as physics.
//
//   the string   a two-segment velocity waveguide at twice the audio rate,
//                split at the bow's contact point β, as the cello's
//                (cello.h: its halfband decimator, Hermite fractional reads
//                and Smith–Woodhouse hyperbolic stick-slip friction are
//                shared). What makes it a violin's: four strings of their
//                own (G wound and dark, D and A warm synthetic core, E plain
//                steel, bright and long-ringing), the note played on the
//                string a player in first position would choose, with
//                hysteresis so a phrase stays on its string; an open string
//                rings longer and brighter than a stopped one (no finger
//                pad at its end), and a lifted bow lets the string ring on.
//   the bow      three of Schelleng's parameters straight from the pad:
//                pressure is bow force, height is bow speed, and the
//                contact point follows them as a player's does (heavier
//                and slower draws toward the bridge). Force only partly
//                follows speed, so the Schelleng window is playable at its
//                edges: a slow, heavy bow crunches, a fast, light one
//                floats into a hollow surface sound. The bow is a real
//                stick: its travel is integrated from its speed, it turns
//                by itself at the frog and the tip (a short weight relief,
//                the speed passing through zero, Helmholtz motion
//                re-forming in the other direction), and weighs a little
//                less at the tip. Attacks follow Guettler: a hard touch is
//                a bitten martelé (weight first, a short force overshoot),
//                a soft one a slow bloom.
//   the left     legato is a finger falling on the string (a small knock,
//   hand         the length stepping in a few ms, the bow untouched); a
//                shift lightens the bow while the finger slides, as a
//                player does, so a portamento sings instead of scraping.
//                Vibrato is the finger rolling (Lead's vibrato, deeper
//                and quicker the harder the finger leans), and because the
//                body's modes are sharp, every partial's level swings as
//                its frequency sweeps across them: the violin's shimmer.
//   the body     a bridge with its rocking-mode "bridge hill" (~2.6 kHz),
//                into 26 radiating body modes after measured violins
//                (Bissinger, Jansson, Woodhouse): A0 f-hole air ~275 Hz,
//                CBR ~405 Hz, the B1−/B1+ corpus modes ~465/545 Hz, a
//                dense, peaky 0.6–2 kHz region with its nasal dip, the
//                bridge-hill cluster at 2–3.2 kHz and a roll-off past
//                4–5 kHz; each mode radiating to its own side
//                (Weinreich's directional tone colour). The G-string's
//                fundamental lies under A0, so the violin's lowest notes
//                are carried by their overtones, as a real one's are: this
//                is no pitched-up cello. Four open strings ring in sympathy
//                through the bridge.
//   pizzicato    a plucked violin-family string at the audio rate: the
//                finger's flesh a raised-cosine pulse, its place on the
//                string a comb, a pitch bloom on a hard pluck from the
//                string's tension, a short frequency-dependent decay (a
//                stopped string's finger pad eats the highs; an open one
//                rings longer), into the same body: violin from G3, viola
//                below, cello below C3. Solo, or a section of three players
//                a few cents and milliseconds apart.

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "cello.h"
#include "dsp.h"

namespace tf::violin {

using cello::Frac;
using cello::Halfband15;
using cello::safeClamp;

// Rosin friction (normalised string impedance Z = 1), as the cello's.
struct Physics {
    static constexpr float kMuS = 0.85f;
    static constexpr float kMuD = 0.30f;
    static constexpr float kV0 = 0.06f;
    static constexpr float kGrain = 0.016f;
    static constexpr float kLossHz = 4000.0f; // where the string's high loss is specified
};

// Schelleng's maximum bow force for clean Helmholtz motion.
inline float maxForce(float speed, float beta) {
    return 2.0f * std::fabs(speed) / ((Physics::kMuS - Physics::kMuD) * std::max(beta, 0.03f));
}

// --- the four strings ----------------------------------------------------------

struct StringSpec {
    const char *name;
    float openMidi;
    float t60Bowed;   // fundamental's loop decay while bowed (s)
    float t60Free;    // and ringing free, stopped by a finger (s)
    float t60High;    // at kLossHz, bowed (s)
    float t60HighFree;
    float stiffness;  // dispersion allpass strength
    float grain;      // rosin grain on this string
    float level;      // output trim (an E string projects, a G string is under A0)
};

// G3 wound on synthetic core, D4/A4 synthetic core, E5 plain steel.
constexpr int kStrings = 4;
inline const StringSpec &stringSpec(int s) {
    static const StringSpec specs[kStrings] = {
        {"G", 55.0f, 2.6f, 0.70f, 0.14f, 0.050f, 0.10f, 1.10f, 1.18f},
        {"D", 62.0f, 2.4f, 0.62f, 0.16f, 0.055f, 0.08f, 1.00f, 1.04f},
        {"A", 69.0f, 2.2f, 0.55f, 0.18f, 0.060f, 0.07f, 0.95f, 0.96f},
        {"E", 76.0f, 2.4f, 0.65f, 0.26f, 0.085f, 0.05f, 0.85f, 0.86f},
    };
    return specs[std::clamp(s, 0, kStrings - 1)];
}

// The string a player in first position takes for a note, staying on the one
// it is on while the note is within its reach (up to a fifth above its open pitch)
// and not below it. `cur` < 0: no string yet.
inline int stringFor(float midi, int cur) {
    if (cur >= 0 && cur < kStrings) {
        const float open = stringSpec(cur).openMidi;
        const bool top = cur == kStrings - 1;
        if (midi >= open - 0.4f && (top || midi <= open + 7.4f))
            return cur;
    }
    int s = 0;
    for (int k = 0; k < kStrings; ++k)
        if (midi >= stringSpec(k).openMidi - 0.4f)
            s = k;
    return s;
}

// --- bowed violin string (2x oversampled) --------------------------------------

class BowedString {
public:
    void init(float rate, float minHz = 80.0f, uint32_t seed = 0x51011Au) {
        m_rate = rate;
        m_rate2 = 2.0f * rate;
        const size_t maxPeriod = size_t(std::ceil(m_rate2 / std::max(minHz, 40.0f))) + 16;
        m_nut.init(maxPeriod);
        m_bridge.init(maxPeriod / 2 + 16);
        m_maxNut = float(m_nut.buf.size()) - 6.0f;
        m_maxBridge = float(m_bridge.buf.size()) - 6.0f;
        m_rng = Rng(seed);
        m_dc.r = std::exp(-kTwoPi * 20.0f / rate);
        silence();
    }

    void silence() {
        if (!m_clean) {
            m_nut.clear();
            m_bridge.clear();
        }
        m_clean = true;
        m_lpY = m_apX = m_apY = m_nutLp = m_grainLp = 0.0f;
        m_down.clear();
        m_dc = DcBlock{0.0f, 0.0f, m_dc.r};
        m_stick = false;
        m_stickRun = 0;
        m_force = m_speed = 0.0f;
        m_beta = 0.12f;
        m_hz = 440.0f;
        m_lpP = 0.2f;
        m_lpGain = 0.99f;
        m_apA = -0.05f;
        m_nutRefl = 0.995f;
        m_nutA = 0.1f;
        m_fresh = true;
        m_sleeping = true;
        m_quiet = 0;
        m_peakEnv = 0.0f;
        m_knock = 0.0f;
        m_double = 0.0f;
        m_sinceSlip = 1 << 20;
        resetCounts();
    }

    void resetCounts() {
        m_slips = 0;
        m_bowSamples = 0;
    }
    float slipsPerSecond() const { return m_bowSamples > 0 ? float(m_slips) * m_rate2 / float(m_bowSamples) : 0.0f; }
    // Of the last block's slips, the share that came a half period or less
    // after the one before: the string slipping twice a period.
    float doubleSlipping() const { return m_double; }
    bool active() const { return !m_sleeping; }
    float peakLevel() const { return m_peakEnv; }

    // A finger falling on the string: a small velocity knock at the next block.
    void knock(float amount) { m_knock = std::max(m_knock, clampf(amount, 0.0f, 0.2f)); }

    struct Params {
        float hz = 440.0f;
        float force = 0.0f;     // bow normal force (0 = bow off the string)
        float speed = 0.0f;     // signed bow velocity
        float beta = 0.12f;     // contact point, fraction of the string from the bridge
        float t60Low = 2.4f;    // loop decay of the fundamental (s)
        float t60High = 0.25f;  // and at kLossHz (s)
        float stiffness = 0.07f;
        float grain = 1.0f;
        float nutRefl = 0.995f; // reflection at the nut or the stopping finger
        float nutDamp = 0.1f;   // the finger pad's lowpass at the stopped end (0 open .. 0.5 soft)
    };

    void render(float *out, float *hairOut, int n, const Params &p) {
        const float targetHz = std::isfinite(p.hz) ? clampf(p.hz, 70.0f, m_rate * 0.2f) : 440.0f;
        const float targetForce = std::isfinite(p.force) ? clampf(p.force, 0.0f, 30.0f) : 0.0f;
        const float targetSpeed = std::isfinite(p.speed) ? clampf(p.speed, -1.5f, 1.5f) : 0.0f;
        const float targetBeta = std::isfinite(p.beta) ? clampf(p.beta, 0.04f, 0.24f) : 0.12f;
        if (targetForce > 1e-4f && m_sleeping) {
            m_sleeping = false;
            m_quiet = 0;
        }
        if (m_sleeping) {
            std::fill(out, out + n, 0.0f);
            if (hairOut)
                std::fill(hairOut, hairOut + n, 0.0f);
            return;
        }
        m_clean = false;
        if (m_fresh) {
            m_hz = targetHz;
            m_beta = targetBeta;
            m_force = m_speed = 0.0f;
            m_fresh = false;
        }

        // Loss: a one-pole lowpass whose DC gain gives the fundamental's
        // decay and whose gain at kLossHz gives the highs' (closed form).
        const float t60L = safeClamp(p.t60Low, 0.05f, 8.0f, 2.0f);
        const float t60H = std::min(safeClamp(p.t60High, 0.01f, 4.0f, 0.2f), t60L * 0.95f);
        const float g0 = std::min(std::exp(-6.9078f / (t60L * targetHz)), 0.9985f);
        const float gh = std::min(std::exp(-6.9078f / (t60H * targetHz)), g0 * 0.997f);
        const float wl = kTwoPi * Physics::kLossHz / m_rate2;
        float lpP;
        {
            const float q = (gh / std::max(g0, 1e-5f)) * (gh / std::max(g0, 1e-5f));
            const float cw = std::cos(wl);
            const float A = 1.0f - q;
            const float B = -2.0f * (1.0f - q * cw);
            const float disc = std::max(B * B - 4.0f * A * A, 0.0f);
            lpP = A > 1e-6f ? clampf((-B - std::sqrt(disc)) / (2.0f * A), 0.02f, 0.6f) : 0.05f;
        }
        // Parameters glide across the block (a string crossing, a lifted bow).
        const float lpP0 = m_lpP, lpG0 = m_lpGain;
        const float lpG1 = g0 * (1.0f - lpP);
        const float apA1 = -clampf(p.stiffness, 0.0f, 0.15f);
        const float apA0 = m_apA;
        const float nutR0 = m_nutRefl, nutR1 = safeClamp(p.nutRefl, 0.9f, 0.9995f, 0.995f);
        const float nutA0 = m_nutA, nutA1 = safeClamp(p.nutDamp, 0.0f, 0.6f, 0.1f);

        auto loopDelays = [&](float hz, float beta, float lpPole, float apA, float nutA, float &dB, float &dN) {
            const float w = kTwoPi * hz / m_rate2;
            const float sw = std::sin(w), cw = std::cos(w);
            const float iw = 1.0f / std::max(w, 1e-6f);
            const float tauLp = std::atan2(lpPole * sw, 1.0f - lpPole * cw) * iw;
            const float tauAp = 1.0f - 2.0f * std::atan2(apA * sw, 1.0f + apA * cw) * iw;
            const float tauNut = std::atan2(nutA * sw, 1.0f - nutA * cw) * iw;
            const float tauBridge = tauLp + tauAp;
            const float T0 = m_rate2 / hz;
            const float Dloop = clampf(T0 - tauBridge - tauNut, 6.0f, m_maxNut + m_maxBridge - 4.0f);
            const float maxB = std::min(m_maxBridge, std::max(2.0f, Dloop - 2.5f));
            dB = clampf(beta * T0 - tauBridge, 2.0f, maxB);
            dN = clampf(Dloop - dB, 2.0f, m_maxNut);
        };
        float dB0, dN0, dB1, dN1;
        loopDelays(m_hz, m_beta, lpP0, apA0, nutA0, dB0, dN0);
        loopDelays(targetHz, targetBeta, lpP, apA1, nutA1, dB1, dN1);

        const int steps = n * 2;
        const float inv = 1.0f / float(steps);
        const float ddB = (dB1 - dB0) * inv, ddN = (dN1 - dN0) * inv;
        const float dForce = (targetForce - m_force) * inv, dSpeed = (targetSpeed - m_speed) * inv;
        const float dLpP = (lpP - lpP0) * inv, dLpG = (lpG1 - lpG0) * inv, dAp = (apA1 - apA0) * inv;
        const float dNutR = (nutR1 - nutR0) * inv, dNutA = (nutA1 - nutA0) * inv;
        float dB = dB0, dN = dN0, force = m_force, speed = m_speed;
        float lpPole = lpP0, lpGain = lpG0, apA = apA0, nutR = nutR0, nutA = nutA0;
        m_hz = targetHz;
        m_beta = targetBeta;
        m_force = targetForce;
        m_speed = targetSpeed;
        m_lpP = lpP;
        m_lpGain = lpG1;
        m_apA = apA1;
        m_nutRefl = nutR1;
        m_nutA = nutA1;

        const float grainAmt = Physics::kGrain * clampf(p.grain, 0.0f, 2.5f);
        const int minStick = std::max(4, int(0.12f * m_rate2 / std::max(targetHz, 60.0f)));
        float knock = m_knock * std::fabs(targetSpeed) * 2.0f;
        m_knock = 0.0f;
        Frac fB, fN;
        float blockPeak = 0.0f;
        const int halfPeriod = int(0.7f * m_rate2 / targetHz);
        int slipsHere = 0, doubles = 0;

        for (int i = 0; i < n; ++i) {
            float hairAcc = 0.0f;
            for (int o = 0; o < 2; ++o) {
                dB += ddB;
                dN += ddN;
                force += dForce;
                speed += dSpeed;
                lpPole += dLpP;
                lpGain += dLpG;
                apA += dAp;
                nutR += dNutR;
                nutA += dNutA;
                fB.set(dB);
                fN.set(dN);

                // Bridge reflection: loss and stiffness dispersion.
                const float vBridgeIn = fB.read(m_bridge);
                m_lpY = lpGain * vBridgeIn + lpPole * m_lpY;
                const float apOut = apA * (m_lpY - m_apY) + m_apX;
                m_apX = m_lpY;
                m_apY = apOut;
                const float vBridgeRefl = -apOut;
                // Nut or finger reflection: a stopping finger's pad is a soft,
                // lossy termination; an open string's nut a hard one.
                const float vNutIn = fN.read(m_nut);
                m_nutLp = (1.0f - nutA) * vNutIn + nutA * m_nutLp;
                float vNutRefl = -nutR * m_nutLp;
                if (knock != 0.0f) {
                    vNutRefl += knock;
                    knock *= -0.55f;
                    if (std::fabs(knock) < 1e-5f)
                        knock = 0.0f;
                }

                const float vh = vBridgeRefl + vNutRefl;
                float v = vh;
                if (force > 1e-5f) {
                    const float delta = speed - vh;
                    const float A = std::fabs(delta);
                    const float nz = m_rng.bipolar();
                    m_grainLp += 0.4f * (nz - m_grainLp);
                    const float N = force * (m_stick ? 1.0f : std::max(0.4f, 1.0f + grainAmt * m_grainLp));
                    const bool canStick = 2.0f * A <= Physics::kMuS * N;
                    bool slip = !canStick;
                    float u = 0.0f;
                    if (!canStick || !m_stick) {
                        const float B = 2.0f * (A - Physics::kV0) - N * Physics::kMuD;
                        const float disc = B * B + 8.0f * Physics::kV0 * (2.0f * A - N * Physics::kMuS);
                        if (disc >= 0.0f) {
                            u = (B + std::sqrt(disc)) * 0.25f;
                            slip = u > 0.0f || !canStick;
                        }
                        if (!canStick)
                            u = std::max(u, 0.0f);
                    }
                    if (slip) {
                        v = speed - (delta >= 0.0f ? u : -u);
                        if (m_stick && m_stickRun >= minStick) {
                            ++m_slips;
                            ++slipsHere;
                            if (m_sinceSlip < halfPeriod)
                                ++doubles;
                            m_sinceSlip = 0;
                        }
                        m_stickRun = 0;
                        hairAcc += nz * std::min(u, 1.2f) * std::sqrt(std::min(force, 4.0f)) * 0.5f;
                    } else {
                        ++m_stickRun;
                        v = speed + nz * 6.0e-5f * std::fabs(speed);
                    }
                    m_stick = !slip;
                    ++m_bowSamples;
                } else {
                    m_stick = false;
                    m_stickRun = 0;
                }
                ++m_sinceSlip;
                m_nut.push(clampf(v - vNutRefl, -8.0f, 8.0f));
                m_bridge.push(clampf(v - vBridgeRefl, -8.0f, 8.0f));
                m_down.push(vBridgeIn);
                blockPeak = std::max(blockPeak, std::fabs(vBridgeIn));
            }
            out[i] = m_dc.step(m_down.read());
            if (hairOut)
                hairOut[i] = hairAcc;
        }

        if (!std::isfinite(m_lpY) || !std::isfinite(m_apY) || !std::isfinite(m_nutLp) || !std::isfinite(blockPeak)) {
            silence();
            std::fill(out, out + n, 0.0f);
            if (hairOut)
                std::fill(hairOut, hairOut + n, 0.0f);
            return;
        }
        m_double = slipsHere > 0 ? float(doubles) / float(slipsHere) : m_double * 0.5f;
        m_peakEnv = std::max(blockPeak, m_peakEnv * 0.92f);
        if (targetForce <= 1e-5f && blockPeak < 2e-5f && m_peakEnv < 2e-5f) {
            if (++m_quiet > int(0.06f * m_rate / float(std::max(n, 1))) + 2)
                silence();
        } else {
            m_quiet = 0;
        }
    }

private:
    float m_rate = 48000.0f, m_rate2 = 96000.0f;
    Delay m_nut, m_bridge;
    float m_maxNut = 1000.0f, m_maxBridge = 500.0f;
    float m_lpY = 0.0f, m_apX = 0.0f, m_apY = 0.0f, m_nutLp = 0.0f, m_grainLp = 0.0f;
    float m_lpP = 0.2f, m_lpGain = 0.99f, m_apA = -0.05f, m_nutRefl = 0.995f, m_nutA = 0.1f;
    Halfband15 m_down;
    DcBlock m_dc;
    Rng m_rng;
    bool m_stick = false;
    int m_stickRun = 0;
    bool m_clean = true, m_fresh = true, m_sleeping = true;
    int m_quiet = 0;
    float m_hz = 440.0f, m_beta = 0.12f, m_force = 0.0f, m_speed = 0.0f;
    float m_peakEnv = 0.0f, m_knock = 0.0f, m_double = 0.0f;
    int m_sinceSlip = 1 << 20;
    uint64_t m_slips = 0, m_bowSamples = 0;
};

// --- the violin's bridge and body ------------------------------------------------

// A violin-family body: the bridge's rocking-mode hill, then 22 radiating
// modes. `scale` 1 is a violin, ~0.84 a viola, ~0.40 a cello (every mode
// moves with the body's size; the bridge hill less, the bridge is not
// scaled with the box).
struct Body {
    static constexpr int kModes = 26;
    static constexpr float kDirect = 0.06f;

    struct ModeSpec {
        float hz, q, gain, sign, pan;
    };
    static const ModeSpec &mode(int k) {
        // Read off published violin radiativity / bridge admittance curves
        // (Bissinger's VIOCADEAS set, Jansson, Woodhouse's review); the gains
        // are the radiated level relative to the B1 modes.
        static const ModeSpec m[kModes] = {
            {275.0f, 16.0f, 0.36f, 1.0f, 0.00f},   // A0 f-hole Helmholtz air
            {405.0f, 20.0f, 0.14f, -1.0f, -0.20f}, // CBR (weak radiator)
            {468.0f, 17.0f, 0.60f, 1.0f, 0.18f},   // B1- corpus bending
            {548.0f, 17.0f, 0.65f, -1.0f, -0.12f}, // B1+ corpus breathing (strongest)
            {645.0f, 18.0f, 0.39f, 1.0f, 0.42f},
            {738.0f, 18.0f, 0.36f, -1.0f, -0.48f},
            {830.0f, 18.0f, 0.33f, 1.0f, 0.30f},
            {955.0f, 18.0f, 0.31f, -1.0f, -0.55f},
            {1085.0f, 30.0f, 0.48f, 1.0f, 0.60f},
            {1240.0f, 30.0f, 0.20f, -1.0f, -0.62f}, // the nasal region, kept low
            {1425.0f, 30.0f, 0.20f, 1.0f, 0.66f},
            {1620.0f, 30.0f, 0.36f, -1.0f, -0.70f},
            {1830.0f, 30.0f, 0.45f, 1.0f, 0.68f},
            {2060.0f, 26.0f, 0.34f, 1.0f, -0.72f}, // bridge-hill cluster
            {2330.0f, 26.0f, 0.38f, 1.0f, 0.70f},
            {2590.0f, 26.0f, 0.40f, 1.0f, -0.66f},
            {2880.0f, 26.0f, 0.37f, 1.0f, 0.74f},
            {3220.0f, 26.0f, 0.34f, 1.0f, -0.72f},
            {3650.0f, 26.0f, 0.50f, 1.0f, 0.70f},
            {4180.0f, 18.0f, 0.45f, -1.0f, -0.74f},
            {4820.0f, 18.0f, 0.38f, 1.0f, 0.70f},
            {5650.0f, 18.0f, 0.32f, -1.0f, -0.72f},
            {6600.0f, 9.0f, 0.26f, 1.0f, 0.66f},
            {7700.0f, 8.0f, 0.20f, -1.0f, -0.70f},
            {8900.0f, 7.0f, 0.15f, 1.0f, 0.62f},
            {10300.0f, 6.0f, 0.10f, -1.0f, -0.66f},
        };
        return m[std::clamp(k, 0, kModes - 1)];
    }

    // Above ~1 kHz a violin's modes crowd and overlap: the landmark modes
    // above are joined by a dense, statistical set (random place, sign and
    // side, gains following the bridge hill), fixed per body, as every
    // violin's high response is its own irregular landscape (Woodhouse).
    static constexpr int kDense = 32;
    static constexpr int kAll = kModes + kDense;
    Svf modes[kAll];
    float gl[kAll] = {}, gr[kAll] = {};
    Svf bridgeHill;
    float hillGain = 1.4f, hillNorm = 1.0f;
    Svf directLp, directHp, topL, topR, sideLp, sideHp;
    static constexpr float kSide = 1.6f;
    DcBlock dcL, dcR;
    float rate = 48000.0f;
    float scale = 1.0f;
    int idle = 1 << 28;

    // width: how far the modes radiate to their own sides (1 a violin heard
    // close; less for an instrument further off in the arp's mix).
    void init(float r, float sc = 1.0f, float width = 1.0f) {
        rate = r;
        scale = clampf(sc, 0.3f, 1.2f);
        const float wide = clampf(width, 0.0f, 1.0f);
        Rng rng(0xB0D1u + uint32_t(scale * 1000.0f));
        for (int k = kModes; k < kAll; ++k) {
            // Spread evenly in log frequency over 1–7.5 kHz, each jittered.
            const float u = (float(k - kModes) + 0.5f + 0.8f * rng.bipolar() * 0.5f) / float(kDense);
            const float hz = 1000.0f * std::pow(7.5f, clampf(u, 0.0f, 1.0f));
            const float oct = std::log2(hz / 2600.0f);
            const float env = 0.30f * std::exp(-0.5f * oct * oct / 0.8f) + 0.08f;
            const float g = env * (0.6f + 0.9f * rng.unit());
            const float q = 28.0f + 14.0f * rng.unit();
            const float f = std::min(hz * scale, r * 0.42f);
            modes[k].set(f, q, r);
            const float sign = rng.bipolar() < 0.0f ? -1.0f : 1.0f;
            const float pan = 0.9f * wide * rng.bipolar();
            gl[k] = g / q * sign * std::sqrt(1.0f - pan);
            gr[k] = g / q * sign * std::sqrt(1.0f + pan);
        }
        for (int k = 0; k < kModes; ++k) {
            const ModeSpec &m = mode(k);
            const float f = std::min(m.hz * scale, r * 0.42f);
            modes[k].set(f, m.q, r);
            // SVF band peak is Q: normalise to the spec's gain.
            const float g = m.gain / m.q * m.sign;
            // Above ~1 kHz every mode radiates its own way (Weinreich).
            const float spread = m.hz > 1000.0f ? 1.3f : 1.0f;
            const float pan = clampf(m.pan * spread * wide, -0.95f, 0.95f);
            gl[k] = g * std::sqrt(1.0f - pan);
            gr[k] = g * std::sqrt(1.0f + pan);
        }
        const float hillHz = std::min(2650.0f * std::pow(scale, 0.45f), r * 0.4f);
        bridgeHill.set(hillHz, 1.25f, r);
        hillNorm = 1.0f / 1.25f;
        hillGain = 2.2f;
        directLp.set(std::min(7500.0f * std::sqrt(scale), r * 0.42f), 0.6f, r);
        directHp.set(560.0f * scale, 0.7f, r);
        topL.set(std::min(12500.0f * std::sqrt(scale), r * 0.45f), 0.62f, r);
        sideLp.set(std::min(5000.0f * std::sqrt(scale), r * 0.42f), 0.6f, r);
        sideHp.set(250.0f * scale, 0.6f, r);
        topR.set(std::min(12000.0f * std::sqrt(scale), r * 0.45f), 0.62f, r);
        dcL.r = dcR.r = std::exp(-kTwoPi * 25.0f / r);
        reset();
    }

    void reset() {
        for (auto &m : modes)
            m.reset();
        bridgeHill.reset();
        directLp.reset();
        directHp.reset();
        sideLp.reset();
        sideHp.reset();
        topL.reset();
        topR.reset();
        dcL = DcBlock{0.0f, 0.0f, dcL.r};
        dcR = DcBlock{0.0f, 0.0f, dcR.r};
        idle = 1 << 28;
    }

    // One sample of bridge force in, the radiated sound out (stereo).
    inline void step(float in, float &outL, float &outR) {
        const float b = in + hillGain * hillNorm * bridgeHill.step(in).band;
        float ml = 0.0f, mr = 0.0f;
        for (int k = 0; k < kAll; ++k) {
            const float y = modes[k].step(b).band;
            ml += y * gl[k];
            mr += y * gr[k];
        }
        // The smooth part of the radiation (the modes' overlapping skirts
        // above ~1 kHz, falling away under A0), under the modes' peaks.
        const float dir = kDirect * directHp.step(directLp.step(b).low).high;
        outL = dcL.step(topL.step(ml + dir).low);
        outR = dcR.step(topR.step(mr + dir).low);
    }

    // A shared bus: adds the body's sound of (inL + inR) to outL/outR; sleeps
    // once it has been silent for a while.
    void process(const float *inL, const float *inR, float *outL, float *outR, int n, float gain = 1.0f) {
        float e = 0.0f;
        for (int i = 0; i < n; ++i)
            e += std::fabs(inL[i]) + std::fabs(inR[i]);
        idle = e > 1e-7f ? 0 : idle + n;
        if (idle > int(0.8f * rate))
            return;
        for (int i = 0; i < n; ++i) {
            const float xl = std::isfinite(inL[i]) ? clampf(inL[i], -8.0f, 8.0f) : 0.0f;
            const float xr = std::isfinite(inR[i]) ? clampf(inR[i], -8.0f, 8.0f) : 0.0f;
            float l, r;
            step(xl + xr, l, r);
            // Players spread across a section each radiate from where they
            // sit: their difference rides on the body's smooth radiation.
            const float side = kSide * sideHp.step(sideLp.step(xl - xr).low).high;
            l += side;
            r -= side;
            if (!std::isfinite(l) || !std::isfinite(r)) {
                reset();
                return;
            }
            outL[i] += l * gain;
            outR[i] += r * gain;
        }
    }
};

// --- open strings ringing in sympathy --------------------------------------------

struct Sympathy {
    static constexpr int kSize = 1024;
    struct Str {
        float buf[kSize] = {};
        int w = 0, whole = 100;
        float apC = 0.0f, apX = 0.0f, apY = 0.0f, lp = 0.0f, loss = 0.999f, damp = 0.3f;
        float mute = 1.0f, muteTo = 1.0f;
    };
    Str s[kStrings];
    float rate = 48000.0f;

    void init(float r) {
        rate = r;
        for (int k = 0; k < kStrings; ++k) {
            Str &st = s[k];
            const float f0 = midiToHz(stringSpec(k).openMidi);
            st.damp = 0.35f;
            st.loss = std::pow(10.0f, -3.0f / (1.6f * f0)); // ~1.6 s T60
            const float w = kTwoPi * f0 / r, b = 1.0f - st.damp;
            const float lpDelay = std::atan2(b * std::sin(w), 1.0f - b * std::cos(w)) / w;
            const float total = clampf(r / f0 - lpDelay, 3.0f, float(kSize - 4));
            st.whole = std::max(2, int(total - 0.15f));
            const float frac = total - float(st.whole);
            st.apC = (1.0f - frac) / (1.0f + frac);
        }
        clear();
    }
    void clear() {
        for (auto &st : s) {
            std::fill(std::begin(st.buf), std::end(st.buf), 0.0f);
            st.w = 0;
            st.apX = st.apY = st.lp = 0.0f;
            st.mute = st.muteTo = 1.0f;
        }
    }
    // The string being played is no sympathetic string: the bow and finger hold it.
    void playing(int str) {
        for (int k = 0; k < kStrings; ++k)
            s[k].muteTo = k == str ? 0.0f : 1.0f;
    }
    inline float step(float drive) {
        float out = 0.0f;
        for (auto &st : s) {
            st.mute += (st.muteTo - st.mute) * 0.002f;
            const float x = st.buf[(st.w - st.whole) & (kSize - 1)];
            const float y = st.apC * (x - st.apY) + st.apX;
            st.apX = x;
            st.apY = y;
            st.lp += (y - st.lp) * st.damp;
            const float v = st.lp * st.loss * (0.985f + 0.015f * st.mute) + drive * st.mute;
            st.buf[st.w] = v;
            st.w = (st.w + 1) & (kSize - 1);
            out += v * st.mute;
        }
        return out;
    }
};

// --- playable solo violin ----------------------------------------------------------

class SoloViolin {
public:
    struct Control {
        float hz = 440.0f;     // sounding pitch, glide and vibrato included
        float press = 0.5f;    // bow force 0..1
        float speed = 0.5f;    // bow speed 0..1 (the pad's height)
        float vel = 0.75f;     // the touch's attack
        float fat = 0.0f;      // a flatter finger: bow toward the fingerboard, more hair
        bool gate = false;     // bowing
    };

    void init(float rate, uint32_t seed = 0x51011Au) {
        m_rate = rate;
        m_str.init(rate, 80.0f, seed);
        m_body.init(rate, 1.0f);
        m_symp.init(rate);
        m_hairBp.set(std::min(5200.0f, rate * 0.4f), 0.9f, rate);
        m_rng = Rng(seed ^ 0x9E3779B9u);
        silence();
    }

    void silence() {
        m_str.silence();
        m_body.reset();
        m_symp.clear();
        m_hairBp.reset();
        m_corner.reset();
        m_weight = m_speedEnv = 0.0f;
        m_dir = m_dirSm = 1.0f;
        m_bowAt = 0.15f;
        m_pressSm = 0.5f;
        m_speedSm = 0.5f;
        m_fatSm = 0.0f;
        m_tail = 0.0f;
        m_bite = 0.0f;
        m_turn = 0.0f;
        m_shift = 0.0f;
        m_lastHz = 0.0f;
        m_fix = 0.0f;
        m_lastTarget = -1.0f;
        m_midiSlow = 69.0f;
        m_vibDev = 0.0f;
        m_shiftOff = 0.0f;
        m_shiftU = 1.0f;
        m_sinceTurn = 1.0f;
        m_string = -1;
        m_stringLevel = 1.0f;
        m_gateWas = false;
        m_turns = 0;
    }

    // A detached note on a sounding string: the bow changes direction.
    void changeBow() {
        m_dir = -m_dir;
        m_turn = 1.0f;
        m_sinceTurn = 0.0f;
        ++m_turns;
    }
    // A legato note: a finger falls (or lifts) on the same bow.
    void finger(float vel) { m_str.knock(0.04f + 0.05f * clampf(vel, 0.0f, 1.0f)); }

    bool active() const { return m_str.active() || m_tail > 2e-5f; }
    const BowedString &string() const { return m_str; }
    // Semitones over which a leap on one bow is a shift, not a finger.
    static constexpr float kShiftOver = 4.5f;
    float sounding() const { return m_lastTarget + m_shiftOff * (1.0f - shiftCurve(m_shiftU)); }
    void resetCounts() { m_str.resetCounts(); }
    int stringIndex() const { return m_string; }
    int bowTurns() const { return m_turns; }
    float bowDirection() const { return m_dir; }

    void render(float *l, float *r, int n, const Control &c, float gain = 1.0f) {
        if (n <= 0 || (!c.gate && !active()))
            return;
        const float dt = float(n) / m_rate;
        const float hz = safeClamp(c.hz, 70.0f, 4200.0f, 440.0f);
        const float press = safeClamp(c.press, 0.0f, 1.0f, m_pressSm);
        const float spd = safeClamp(c.speed, 0.0f, 1.0f, m_speedSm);
        const float vel = safeClamp(c.vel, 0.05f, 1.0f, 0.75f);
        const float fat = safeClamp(c.fat, 0.0f, 1.0f, 0.0f);
        const float outGain = safeClamp(gain, 0.0f, 8.0f, 1.0f);

        const float ca = 1.0f - std::exp(-dt / 0.02f);
        m_pressSm += (press - m_pressSm) * ca;
        m_speedSm += (spd - m_speedSm) * ca;
        m_fatSm += (fat - m_fatSm) * ca;

        // A fresh stroke: a hard touch bites (martelé), a soft one blooms.
        if (c.gate && !m_gateWas) {
            m_bite = vel * vel;
            m_fromRest = !m_str.active();
            if (m_fromRest) {
                m_bowAt = vel > 0.7f ? 0.08f : 0.15f; // a bitten stroke starts near the frog
                m_dir = 1.0f;
                m_dirSm = 1.0f;
                m_speedEnv = 0.0f;
                m_weight = 0.0f;
            }
        }
        m_gateWas = c.gate;
        m_bite *= std::exp(-dt / 0.015f);

        // The left hand. The pitch asked for arrives at once; a leap on the
        // same bow is a shift: the hand travels there in an S-shaped slide of
        // 100–140 ms (longer the further), landing exactly, the bow lighter
        // on the way. A step is a finger falling: instant. A leap across a
        // bow change is placed in the change's silence, unheard.
        float pitch = 69.0f + 12.0f * std::log2(hz / 440.0f);
        // Lifted, the finger stops rolling: the string rings on the note's
        // centre, not wherever the vibrato left it.
        if (!c.gate && m_lastTarget >= 0.0f)
            pitch = m_midiSlow;
        if (!m_str.active() || !m_gateWas || m_lastTarget < 0.0f) {
            m_lastTarget = pitch;
            m_midiSlow = pitch;
            m_shiftOff = 0.0f;
            m_shiftU = 1.0f;
        }
        const float jump = pitch - m_lastTarget;
        m_lastTarget = pitch;
        m_sinceTurn += dt;
        if (std::fabs(jump) > 0.6f) {
            const float now = m_shiftOff * (1.0f - shiftCurve(m_shiftU));
            m_midiSlow = pitch;
            // (A leap can arrive over a block or two: what comes while the
            // hand is already on its way joins the same shift.)
            const bool onTheWay = m_shiftU < 0.5f;
            if ((std::fabs(jump) > kShiftOver || onTheWay) && std::fabs(now - jump) > 0.6f && c.gate &&
                m_sinceTurn > 0.04f) {
                m_shiftOff = now - jump;
                m_shiftU = 0.0f;
                m_shiftDur = 0.05f + 0.025f * std::sqrt(std::fabs(m_shiftOff));
                nearEndTurn();
            } else {
                m_shiftOff = 0.0f;
                m_shiftU = 1.0f;
                if (c.gate && m_sinceTurn > 0.04f) {
                    finger(0.6f);
                    nearEndTurn();
                }
            }
        }
        if (m_shiftU < 1.0f)
            m_shiftU = std::min(1.0f, m_shiftU + dt / m_shiftDur);
        const float off = m_shiftOff * (1.0f - shiftCurve(m_shiftU));
        const float midi = pitch + off;
        const float hzNow = midiToHz(midi);
        m_shift = m_shiftU < 1.0f ? std::sin(kPi * m_shiftU) : 0.0f;
        // The note itself, without the vibrato (which swings round it): it
        // chooses the string, and whether the string is open. A note with
        // vibrato is stopped: an open string cannot be vibrated, so a player
        // takes it with the fourth finger.
        m_midiSlow += (pitch - m_midiSlow) * (1.0f - std::exp(-dt / 0.2f));
        m_vibDev += (std::fabs(pitch - m_midiSlow) - m_vibDev) * (1.0f - std::exp(-dt / 0.15f));
        const int str = stringFor(m_midiSlow, m_string);
        if (str != m_string) {
            m_string = str;
            m_symp.playing(str);
        }
        const StringSpec &ss = stringSpec(m_string);
        const bool open = std::fabs(m_midiSlow - ss.openMidi) < 0.25f && m_vibDev < 0.04f;
        m_stringLevel += (ss.level - m_stringLevel) * (1.0f - std::exp(-dt / 0.03f));


        // The bow: weight lands first, speed blooms; on release both lift.
        const float target = c.gate ? 1.0f : 0.0f;
        // (Lifted, the weight goes first and the bow keeps moving off the
        // string: a bow slowed while still on it would brake the string dead.)
        const float speedTau = c.gate ? lerpf(0.075f, 0.022f, vel) : 0.12f;
        const float weightTau = c.gate ? 0.010f : 0.008f;
        m_weight += (target - m_weight) * (1.0f - std::exp(-dt / weightTau));
        m_speedEnv += (target - m_speedEnv) * (1.0f - std::exp(-dt / speedTau));
        const float su = clampf(m_speedEnv, 0.0f, 1.0f);
        const float bloom = su * su * (3.0f - 2.0f * su);

        // Speed from the pad's height (normalised: 0.06 .. 0.42).
        // (Exponential, as the ear hears level: some 17 dB across the pad.)
        const float vBow = 0.06f * std::pow(7.0f, m_speedSm);
        // The bow's travel: it turns by itself at the frog and the tip.
        const float vMs = 0.05f + 0.9f * (vBow - 0.06f); // metres per second
        if (c.gate && m_weight > 0.3f) {
            m_bowAt += m_dir * vMs * bloom * dt / 0.62f; // 62 cm of usable hair
            if ((m_dir > 0.0f && m_bowAt >= 1.0f) || (m_dir < 0.0f && m_bowAt <= 0.0f)) {
                m_bowAt = clampf(m_bowAt, 0.0f, 1.0f);
                changeBow();
            }
        }
        // The turn: the speed passes through zero in ~12 ms, the weight eases.
        m_dirSm += (m_dir - m_dirSm) * (1.0f - std::exp(-dt / 0.006f));
        m_turn *= std::exp(-dt / 0.03f);

        // Contact point: heavier and slower toward the bridge, a flat finger
        // toward the fingerboard.
        // (Slowing draws toward the bridge only with the weight on: a light,
        // slowing bow drifts over the fingerboard, darker, as a diminuendo.)
        const float toward = clampf(0.65f * m_pressSm + 0.55f * (1.0f - m_speedSm) * m_pressSm, 0.0f, 1.0f);
        const float beta = clampf(lerpf(0.15f, 0.065f, toward) + 0.03f * m_fatSm, 0.06f, 0.18f);

        // Force: only partly following speed, so the Schelleng edges can be
        // reached; a bitten attack overshoots; the tip weighs less.
        // A heavier string needs more weight to hold it (its minimum force is
        // higher), and takes less before it crunches: the window narrows and
        // rises toward the G string.
        const float low = clampf((76.0f - midi) / 21.0f, 0.0f, 1.0f);
        const float shareLo = lerpf(0.16f, 0.48f, low) + (open ? 0.08f : 0.0f), shareHi = lerpf(0.92f, 0.84f, low);
        const float share = shareLo + (shareHi - shareLo) * std::pow(m_pressSm, 0.9f);
        const float vEff = std::pow(vBow, 0.8f) * std::pow(0.20f, 0.2f);
        const float tipLight = 1.04f - 0.10f * m_bowAt;
        const float turnRelief = 1.0f - 0.25f * (1.0f - std::fabs(m_dirSm)) - 0.12f * m_turn;
        const float shiftRelief = 1.0f - 0.35f * m_shift;

        // (Guettler: as the bow gathers speed the weight may lead it, but only so
        // far; held under the Schelleng limit of the speed reached, the string
        // is captured cleanly in one slip a period, not in two.)
        // (And through a bow turn, as the speed passes through zero.)
        const float vNow = vEff * std::max(bloom, 0.3f) * std::max(std::fabs(m_dirSm), 0.3f);
        // A bitten attack overshoots the weight, but never past ~0.88 of the
        // maximum (where it would crunch and sag) unless the touch already is.
        // (From rest the bow lands, then digs: the bite waits for its speed,
        // or the still string is pinched into a scratch.)
        const float biteNow = m_bite * (m_fromRest ? bloom : 1.0f);
        const float bitten = std::min(share * (1.0f + 0.6f * biteNow), std::max(share, 0.88f));
        const float force = m_weight > 0.002f
                                ? bitten * maxForce(vNow, beta) * m_weight * tipLight * turnRelief * shiftRelief
                                : 0.0f;
        const float speed = vBow * bloom * m_dirSm * (1.0f - 0.4f * m_shift);

        BowedString::Params sp;
        sp.hz = hzNow;
        sp.force = force;
        sp.speed = speed;
        sp.beta = beta;
        const bool bowed = c.gate || m_weight > 0.05f;
        const float hiBright = 0.75f + 0.5f * m_pressSm;
        sp.t60Low = (bowed ? ss.t60Bowed : ss.t60Free) * (open ? 2.4f : 1.0f);
        // (A bowed string's high loss is what keeps the Helmholtz corner from
        // ringing: too little and the ripple between bow and bridge piles up
        // a formant just under the 1/β notch.)
        sp.t60High = (bowed ? ss.t60High * hiBright : ss.t60HighFree) * (open ? 1.25f : 1.0f);
        sp.stiffness = ss.stiffness;
        sp.grain = ss.grain * (0.6f + 0.6f * m_pressSm) * (1.0f + 0.6f * m_bite);
        sp.nutRefl = open ? 0.999f : 0.994f;
        sp.nutDamp = open ? 0.02f : 0.16f;

        // Level: Helmholtz amplitude goes as v/β; part of that is evened out
        // so the dynamic range is a violin's (~30 dB), not the raw model's.
        // High notes thin out through the body's roll-off; a player (and the
        // ear) hears them carry, so they are lifted toward the top.
        const float regComp = std::pow(clampf(hzNow / 440.0f, 1.0f, 4.0f), 0.6f);
        const float drive = 0.41f * std::pow(beta / 0.12f, 0.5f) * (0.5f + 0.65f * m_pressSm) * m_stringLevel * regComp;
        const float hairLevel = (0.0035f + 0.010f * m_pressSm * m_pressSm + 0.008f * m_turn + 0.006f * m_bite) * bloom;
        const float sympLevel = 0.0045f;
        // Cremer's corner: the losses round the Helmholtz corner on every trip,
        // the bow sharpens it again each time it passes, the harder the
        // heavier the bow. The ideal friction here sharpens it fully at any
        // force, so the balance is set explicitly: the corner's width as a
        // lowpass on the bridge force, opening with the bow's weight (a light
        // bow is dark and airy, a heavy one bright and biting).
        const float weightShare = clampf(std::pow(m_pressSm, 0.9f) + 0.5f * m_bite, 0.0f, 1.3f);
        const float cornerHz = std::min(2600.0f * std::pow(5.0f, weightShare) * (open ? 1.15f : 1.0f), m_rate * 0.45f);
        m_corner.set(cornerHz, 0.62f, m_rate);

        float sbuf[256], hbuf[256];
        float peak = 0.0f;
        bool bad = false;
        for (int off = 0; off < n && !bad; off += 256) {
            const int chunk = std::min(n - off, 256);
            m_str.render(sbuf, hbuf, chunk, sp);
            for (int i = 0; i < chunk; ++i) {
                const float f = m_corner.step(sbuf[i]).low * drive;
                const float sy = m_symp.step(f * sympLevel);
                float ol, orr;
                m_body.step(f + sy, ol, orr);
                const float hair = m_hairBp.step(hbuf[i]).band * hairLevel;
                ol = fastTanh((ol + hair) * 1.3f) * (1.0f / 1.3f) * outGain;
                orr = fastTanh((orr + hair) * 1.3f) * (1.0f / 1.3f) * outGain;
                if (!std::isfinite(ol) || !std::isfinite(orr)) {
                    bad = true;
                    break;
                }
                l[off + i] += ol;
                r[off + i] += orr;
                peak = std::max(peak, std::max(std::fabs(ol), std::fabs(orr)));
            }
        }
        if (bad) {
            silence();
            return;
        }
        m_tail = std::max(peak, m_tail * std::exp(-dt / 0.12f));
    }

private:
    static float shiftCurve(float u) { return 0.5f - 0.5f * std::cos(kPi * clampf(u, 0.0f, 1.0f)); }
    // A player changes bow at a note when the hair is nearly spent, rather
    // than in the middle of the next one.
    void nearEndTurn() {
        const float left = m_dir > 0.0f ? 1.0f - m_bowAt : m_bowAt;
        if (left < 0.22f)
            changeBow();
    }

    float m_rate = 48000.0f;
    BowedString m_str;
    Body m_body;
    Sympathy m_symp;
    Svf m_hairBp, m_corner;
    Rng m_rng;
    float m_weight = 0.0f, m_speedEnv = 0.0f;
    float m_dir = 1.0f, m_dirSm = 1.0f, m_bowAt = 0.15f;
    float m_pressSm = 0.5f, m_speedSm = 0.5f, m_fatSm = 0.0f;
    float m_tail = 0.0f, m_bite = 0.0f, m_turn = 0.0f, m_shift = 0.0f, m_lastHz = 0.0f, m_fix = 0.0f;
    int m_string = -1;
    float m_stringLevel = 1.0f;
    bool m_gateWas = false;
    int m_turns = 0;
    float m_lastTarget = -1.0f, m_midiSlow = 69.0f, m_vibDev = 0.0f;
    bool m_fromRest = true;
    float m_shiftOff = 0.0f, m_shiftU = 1.0f, m_shiftDur = 0.1f, m_sinceTurn = 1.0f;
};

// --- pizzicato -----------------------------------------------------------------------

// Which instrument of the family plays a note: 0 violin (from G3), 1 viola
// (from C3), 2 cello (below).
inline int familyFor(float midi) { return midi >= 55.0f ? 0 : midi >= 48.0f ? 1 : 2; }
inline float familyBodyScale(int f) { return f == 0 ? 1.0f : f == 1 ? 0.84f : 0.40f; }
// Open strings of each, for the open-string ring.
inline bool isOpenString(int family, float midi) {
    static const float open[3][4] = {{55, 62, 69, 76}, {48, 55, 62, 69}, {36, 43, 50, 57}};
    for (float o : open[std::clamp(family, 0, 2)])
        if (std::fabs(midi - o) < 0.2f)
            return true;
    return false;
}

// One plucked string at the audio rate: a single loop with loss, dispersion
// and fractional delay; the pluck injected as a flesh pulse combed at the
// plucking point.
struct PizzString {
    static constexpr int kSize = 2048; // down to ~24 Hz at 48 kHz
    float buf[kSize] = {};
    int w = 0;
    float delay = 100.0f, hz = 440.0f, rate = 48000.0f;
    float lossG = 0.99f, lossP = 0.2f, lp = 0.0f;
    float apA = -0.05f, apX = 0.0f, apY = 0.0f;
    // The pluck: pulse length, comb delay, amplitude, samples elapsed, and
    // when it starts (a section player's lateness).
    int pulseLen = 60, combLen = 100, t = 0, wait = 0;
    float amp = 0.0f;
    float bloomCents = 0.0f, bloomMul = 0.999f;
    int bloomTick = 0;
    float energy = 0.0f;
    bool live = false;

    void clear() {
        std::fill(std::begin(buf), std::end(buf), 0.0f);
        w = 0;
        lp = apX = apY = 0.0f;
        energy = 0.0f;
        live = false;
        amp = 0.0f;
    }

    // midi: pitch; vel 0..1; color 0 soft flesh over the fingerboard .. 1
    // firm near the bridge; t60 the fundamental's decay; t60High at 3 kHz.
    void pluck(float midi, float vel, float color, float t60, float t60High, float detuneCents, int delaySamples,
               float r) {
        rate = r;
        clear();
        hz = clampf(midiToHz(double(midi) + double(detuneCents) / 100.0), 30.0f, rate * 0.3f);
        const float P = rate / hz;
        const float beta = lerpf(0.30f, 0.11f, clampf(color, 0.0f, 1.0f));
        combLen = std::max(1, int(beta * P + 0.5f));
        // The string leaves the finger: 0.9 ms off soft flesh .. 0.12 ms firm, never longer than ~a period.
        const float ms = lerpf(0.9f, 0.12f, clampf(color, 0.0f, 1.0f)) * (1.1f - 0.25f * std::min(vel, 1.0f));
        pulseLen = std::clamp(int(ms * 0.001f * rate), 4, std::max(4, int(P * 0.9f)));
        amp = (0.25f + 0.75f * vel) * std::sqrt(48.0f / float(pulseLen)) * 0.5f;
        vel = std::min(vel, 1.0f);
        t = 0;
        wait = std::max(0, delaySamples);
        // A hard pluck stretches the string: it starts sharp and settles.
        bloomCents = 4.0f + 14.0f * vel * vel;
        bloomMul = std::exp(-1.0f / (0.07f * rate));
        // Loss filter from the two decay times.
        const float g0 = std::min(std::exp(-6.9078f / (std::max(t60, 0.05f) * hz)), 0.9995f);
        const float gh = std::min(std::exp(-6.9078f / (clampf(t60High, 0.01f, t60) * hz)), g0 * 0.999f);
        const float wl = kTwoPi * 3000.0f / rate;
        const float q = (gh / g0) * (gh / g0);
        const float cw = std::cos(wl);
        const float A = 1.0f - q, B = -2.0f * (1.0f - q * cw);
        const float disc = std::max(B * B - 4.0f * A * A, 0.0f);
        lossP = A > 1e-6f ? clampf((-B - std::sqrt(disc)) / (2.0f * A), 0.0f, 0.85f) : 0.05f;
        lossG = g0 * (1.0f - lossP);
        apA = -clampf(0.04f + 0.04f * (hz / 1000.0f), 0.0f, 0.12f);
        live = true;
        tune();
    }

    void tune() {
        const float f = hz * std::exp2(bloomCents / 1200.0f);
        const float wv = kTwoPi * f / rate;
        const float sw = std::sin(wv), cw = std::cos(wv);
        const float tauLp = std::atan2(lossP * sw, 1.0f - lossP * cw) / wv;
        const float tauAp = 1.0f - 2.0f * std::atan2(apA * sw, 1.0f + apA * cw) / wv;
        delay = clampf(rate / f - tauLp - tauAp, 2.0f, float(kSize - 6));
    }

    // Damps the string (a finger laid on it) over `seconds`.
    void damp(float seconds) {
        const float g = std::exp(-6.9078f / (std::max(seconds, 0.005f) * hz));
        lossG = std::min(lossG, g * (1.0f - lossP));
    }

    inline float pulse(int i) const {
        if (i < 0 || i >= pulseLen)
            return 0.0f;
        const float x = (float(i) + 0.5f) / float(pulseLen);
        return 0.5f - 0.5f * std::cos(kTwoPi * x);
    }

    inline float step() {
        if (!live)
            return 0.0f;
        if (wait > 0) {
            --wait;
            return 0.0f;
        }
        float e = 0.0f;
        if (amp > 0.0f) {
            e = amp * (pulse(t) - pulse(t - combLen));
            if (++t > pulseLen + combLen)
                amp = 0.0f;
        }
        if (bloomCents > 0.05f) {
            bloomCents *= bloomMul;
            if ((++bloomTick & 15) == 0)
                tune();
        } else if (bloomCents > 0.0f) {
            bloomCents = 0.0f;
            tune();
        }
        // Hermite read at the fractional delay.
        const float fl = std::floor(delay);
        const float fr = delay - fl;
        const int i = int(fl);
        const float y0 = buf[(w - i + 1) & (kSize - 1)], y1 = buf[(w - i) & (kSize - 1)];
        const float y2 = buf[(w - i - 1) & (kSize - 1)], y3 = buf[(w - i - 2) & (kSize - 1)];
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        const float x = ((c3 * fr + c2) * fr + c1) * fr + y1;
        lp = lossG * x + lossP * lp;
        const float ap = apA * (lp - apY) + apX;
        apX = lp;
        apY = ap;
        const float v = ap + e;
        buf[w] = v;
        w = (w + 1) & (kSize - 1);
        energy = std::max(std::fabs(v), energy * 0.9995f);
        if (amp <= 0.0f && energy < 1e-5f)
            live = false;
        if (!std::isfinite(v)) {
            clear();
            return 0.0f;
        }
        return v;
    }
};

// A pizzicato note: one player (solo) or three (a section desk).
class Pizz {
public:
    static constexpr int kPlayers = 3;

    struct Pluck {
        float midi = 69.0f, vel = 0.8f, color = 0.4f, accent = 0.0f;
        bool section = false;
        float pan = 0.0f;
        uint32_t seed = 1u;
        float rate = 48000.0f;
    };

    void pluck(const Pluck &p) {
        Rng rng(p.seed | 1u);
        m_players = p.section ? kPlayers : 1;
        const float midi = clampf(p.midi, 24.0f, 108.0f);
        const int fam = familyFor(midi);
        const bool open = isOpenString(fam, midi);
        // Decay: a stopped string's finger pad eats it; low strings and
        // bigger instruments ring longer; an open string longest.
        const float hz = midiToHz(midi);
        const float famLen = fam == 0 ? 1.0f : fam == 1 ? 1.25f : 1.7f;
        float t60 = clampf(0.85f * std::pow(330.0f / hz, 0.45f) * famLen, 0.22f, 2.6f);
        float t60High = clampf(0.075f + 0.10f * p.color + 0.05f * p.accent, 0.05f, 0.3f) * (fam == 2 ? 1.3f : 1.0f);
        if (open) {
            t60 *= 2.2f;
            t60High *= 1.8f;
        }
        const float vel = clampf(p.vel * (1.0f + 0.45f * p.accent), 0.05f, 1.5f);
        const float color = clampf(p.color + 0.15f * p.accent, 0.0f, 1.0f);
        for (int k = 0; k < m_players; ++k) {
            float det = 0.0f;
            int late = 0;
            float c = color;
            if (p.section) {
                static const float base[kPlayers] = {0.0f, -4.5f, 5.0f};
                det = base[k] + 2.0f * rng.bipolar();
                late = k == 0 ? 0 : int((0.002f + 0.004f * rng.unit()) * p.rate * float(k));
                c = clampf(color + 0.12f * rng.bipolar(), 0.0f, 1.0f);
            }
            m_str[k].pluck(midi, vel * (p.section ? lerpf(1.0f, 0.82f, float(k) * 0.5f) : 1.0f), c, t60, t60High,
                           det, late, p.rate);
            const float pan = clampf(p.pan + (p.section ? (k == 0 ? 0.0f : k == 1 ? -0.38f : 0.38f) : 0.0f), -0.9f, 0.9f);
            m_gl[k] = std::sqrt(0.5f * (1.0f - pan));
            m_gr[k] = std::sqrt(0.5f * (1.0f + pan));
        }
        m_norm = p.section ? 0.85f : 1.0f;
        for (int k = m_players; k < kPlayers; ++k)
            m_str[k].clear();
    }

    void damp(float seconds) {
        for (int k = 0; k < m_players; ++k)
            m_str[k].damp(seconds);
    }

    bool active() const {
        for (int k = 0; k < m_players; ++k)
            if (m_str[k].live)
                return true;
        return false;
    }

    inline void step(float &l, float &r) {
        float sl = 0.0f, sr = 0.0f;
        for (int k = 0; k < m_players; ++k) {
            const float y = m_str[k].step();
            sl += y * m_gl[k];
            sr += y * m_gr[k];
        }
        l = sl * m_norm;
        r = sr * m_norm;
    }

    void clear() {
        for (auto &s : m_str)
            s.clear();
        m_players = 1;
    }

private:
    PizzString m_str[kPlayers];
    float m_gl[kPlayers] = {0.707f, 0.707f, 0.707f}, m_gr[kPlayers] = {0.707f, 0.707f, 0.707f};
    float m_norm = 1.0f;
    int m_players = 1;
};

} // namespace tf::violin
