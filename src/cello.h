#pragma once

// A bowed cello and a chamber string section, as physics.
//
//   the string   a two-segment velocity waveguide running at twice the audio
//                rate (decimated through a 15-tap Blackman-sinc halfband),
//                split at the bow's contact point β (from sul tasto near the
//                fingerboard to sul ponticello near the bridge). Bridge
//                reflection combines frequency-dependent wound-core damping
//                (one-pole lowpass) with string stiffness dispersion (first-
//                order allpass), with exact phase-delay compensation so every
//                note from low C2 (65.4 Hz) to A5 (880 Hz) stays in tune to
//                within a few cents across slides and vibrato.
//   the bow      exact hyperbolic stick-slip friction with hysteresis (Smith &
//                Woodhouse 2000): rosin static friction μ_s holds the string
//                until the transverse force breaks free onto the dynamic curve
//                μ_d + (μ_s − μ_d)·v0/(v0 + u), producing true Helmholtz
//                motion. Subtle rosin grain modulates sliding friction and
//                feeds a quiet band-limited bow-hair air path. Pressure
//                sweeps smoothly from airy pianissimo flautando through
//                singing cantabile to rosiny fortissimo bite; bow onset sets
//                weight ahead of velocity (Guettler's principle) for an
//                organic 50–90 ms bloom with zero click.
//   the body     a ten-mode stereo cello body resonator modelled on measured
//                bridge radiativity: Helmholtz f-hole air mode A0 (~65.5 Hz),
//                main wood modes B1− (~130 Hz) and B1+ (~184 Hz), warm chest
//                formants (~285 & ~430 Hz), mid wood (~700 Hz), cello bridge
//                hill (~1.12 & ~1.48 kHz), spruce shimmer (~2.35 kHz) and
//                upper bridge sheen (~3.35 kHz), plus direct plate path and
//                wooden top roll-off.
//   chamber      a multi-player bowed chamber desk (two independent bowed
//                strings per chord tone, voiced by register as cello, viola,
//                or violin) with staggered bow attacks, slow human intonation
//                micro-drift, independent delayed vibrato, and a shared warm
//                wooden recital-hall bus (early reflections + diffused tail).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include "dsp.h"

namespace tf::cello {

// 15-tap Blackman-windowed sinc halfband filter (2x -> 1x). Every odd tap
// away from the centre is zero, so reading costs 5 multiplies.
struct Halfband15 {
    static constexpr int N = 15;
    static constexpr int kLen = 16;
    float h[N] = {};
    float x[kLen] = {};
    int pos = 0;

    Halfband15() {
        const int c = N / 2;
        float sum = 0.0f;
        for (int i = 0; i < N; ++i) {
            const int n = i - c;
            const float sinc = n == 0 ? 0.5f : std::sin(kPi * 0.5f * float(n)) / (kPi * float(n));
            const float w = 0.42f - 0.5f * std::cos(kTwoPi * float(i) / float(N - 1)) +
                            0.08f * std::cos(2.0f * kTwoPi * float(i) / float(N - 1));
            h[i] = sinc * w;
            sum += h[i];
        }
        for (float &v : h)
            v /= sum;
    }

    inline void push(float v) {
        x[pos] = v;
        pos = (pos + 1) & (kLen - 1);
    }

    inline float read() const {
        float acc = h[7] * x[(pos - 1 - 7) & (kLen - 1)];
        acc += h[0] * (x[(pos - 1 - 0) & (kLen - 1)] + x[(pos - 1 - 14) & (kLen - 1)]);
        acc += h[2] * (x[(pos - 1 - 2) & (kLen - 1)] + x[(pos - 1 - 12) & (kLen - 1)]);
        acc += h[4] * (x[(pos - 1 - 4) & (kLen - 1)] + x[(pos - 1 - 10) & (kLen - 1)]);
        acc += h[6] * (x[(pos - 1 - 6) & (kLen - 1)] + x[(pos - 1 - 8) & (kLen - 1)]);
        return acc;
    }

    void clear() {
        std::fill(std::begin(x), std::end(x), 0.0f);
        pos = 0;
    }
};

// Cubic Hermite fractional delay weights (safe for d >= 2.0).
struct Frac {
    uint32_t i = 2;
    float w0 = 0.0f, w1 = 1.0f, w2 = 0.0f, w3 = 0.0f;

    inline void set(float d) {
        d = std::max(d, 2.0f);
        const float fl = std::floor(d), t = d - fl, t2 = t * t, t3 = t2 * t;
        i = uint32_t(fl);
        w0 = -0.5f * t + t2 - 0.5f * t3;
        w1 = 1.0f - 2.5f * t2 + 1.5f * t3;
        w2 = 0.5f * t + 2.0f * t2 - 1.5f * t3;
        w3 = -0.5f * t2 + 0.5f * t3;
    }

    inline float read(const Delay &dl) const {
        const uint32_t m = dl.mask, b = dl.w - i;
        return w0 * dl.buf[(b + 1) & m] + w1 * dl.buf[b & m] + w2 * dl.buf[(b - 1) & m] + w3 * dl.buf[(b - 2) & m];
    }
};

// Physical constants of cello string & rosin friction (normalised Z = 1).
struct Physics {
    static constexpr float kMuS = 0.85f;       // static rosin friction
    static constexpr float kMuD = 0.30f;       // dynamic sliding friction
    static constexpr float kV0 = 0.14f;        // friction transition velocity scale
    static constexpr float kGrain = 0.018f;    // subtle rosin crystal micro-roughness during slip
    static constexpr float kNutRefl = 0.9985f; // subtle left-hand finger-pad loss
    static constexpr float kLossHz = 3000.0f;
};

// Schelleng's maximum bow force (normalised Z = 1) for clean Helmholtz motion
// at bow velocity `speed` and relative bow-to-bridge position `beta`.
inline float maxForce(float speed, float beta) {
    return 2.0f * std::fabs(speed) / ((Physics::kMuS - Physics::kMuD) * std::max(beta, 0.03f));
}

// --- bowed string waveguide (2x oversampled) --------------------------------

class BowedString {
public:
    // minHz sets the delay-line capacity (24 Hz for solo cello, 45 Hz for chamber).
    void init(float rate, float minHz = 28.0f, uint32_t seed = 0xCE110u) {
        m_rate = rate;
        m_rate2 = 2.0f * rate;
        const size_t maxPeriod = size_t(std::ceil(m_rate2 / std::max(minHz, 20.0f))) + 16;
        m_nut.init(maxPeriod);
        m_bridge.init(maxPeriod / 2 + 16);
        m_maxNut = float(m_nut.buf.size()) - 6.0f;
        m_maxBridge = float(m_bridge.buf.size()) - 6.0f;
        m_rng = Rng(seed);
        m_dc.r = std::exp(-kTwoPi * 18.0f / rate);
        silence();
    }

    void silence() {
        if (!m_clean) {
            m_nut.clear();
            m_bridge.clear();
        }
        m_clean = true;
        m_lpY = 0.0f;
        m_apX = m_apY = 0.0f;
        m_grainLp = 0.0f;
        m_down.clear();
        m_dc = DcBlock{0.0f, 0.0f, m_dc.r};
        m_stick = false;
        m_force = m_speed = 0.0f;
        m_beta = 0.125f;
        m_hz = 220.0f;
        m_fresh = true;
        m_sleeping = true;
        m_quiet = 0;
        m_peakEnv = 0.0f;
        resetCounts();
    }

    void resetCounts() {
        m_slips = 0;
        m_slipSamples = 0;
        m_bowSamples = 0;
    }

    float slipsPerSecond() const { return m_bowSamples > 0 ? float(m_slips) * m_rate2 / float(m_bowSamples) : 0.0f; }
    float slipShare() const { return m_bowSamples > 0 ? float(m_slipSamples) / float(m_bowSamples) : 0.0f; }
    bool active() const { return !m_sleeping; }
    float peakLevel() const { return m_peakEnv; }

    struct Params {
        float hz = 220.0f;       // fundamental frequency (Hz)
        float force = 0.0f;      // bow normal force (0 = bow off string)
        float speed = 0.0f;      // signed bow velocity
        float beta = 0.125f;     // bow position: 0.05 sul ponticello .. 0.22 sul tasto
        float brightness = 0.5f; // string damping brightness (0 dark cello .. 1 bright violin)
        float stiffness = 0.20f; // dispersion allpass strength (0..0.35)
        float grain = 1.0f;      // rosin grain multiplier
    };

    // Renders n samples of normalised bridge-force velocity wave into `bridgeOut`
    // and sliding-slip rosin excitation into `hairOut` (optional).
    void render(float *bridgeOut, float *hairOut, int n, const Params &p) {
        const float targetHz = std::isfinite(p.hz) ? clampf(p.hz, 32.0f, m_rate * 0.22f) : 220.0f;
        const float targetForce = std::isfinite(p.force) ? clampf(p.force, 0.0f, 25.0f) : 0.0f;
        const float targetSpeed = std::isfinite(p.speed) ? clampf(p.speed, -1.5f, 1.5f) : 0.0f;
        const float targetBeta = std::isfinite(p.beta) ? clampf(p.beta, 0.045f, 0.28f) : 0.125f;

        if (targetForce > 1e-4f && m_sleeping) {
            m_sleeping = false;
            m_quiet = 0;
        }
        if (m_sleeping) {
            std::fill(bridgeOut, bridgeOut + n, 0.0f);
            if (hairOut)
                std::fill(hairOut, hairOut + n, 0.0f);
            return;
        }
        m_clean = false;

        if (m_fresh) {
            m_hz = targetHz;
            m_beta = targetBeta;
            m_force = 0.0f;
            m_speed = 0.0f;
            m_fresh = false;
        }

        // Register-dependent string reflection losses: keep lpP modest enough that
        // low C2/G2 strings lock cleanly into single-slip Helmholtz motion while
        // still damping extreme highs organically.
        const float reg = clampf((std::log2(targetHz / 65.4f)) / 3.5f, 0.0f, 1.0f);
        const float bright = clampf(p.brightness, 0.0f, 1.0f);
        const float t60Low = targetForce > 1e-4f ? lerpf(3.8f, 1.6f, reg) : lerpf(0.40f, 0.22f, reg);
        const float t60High =
            (targetForce > 1e-4f ? lerpf(0.22f, 0.65f, bright) : 0.07f) * lerpf(1.35f, 0.65f, reg);

        const float g0 = std::min(std::exp(-6.9078f / (t60Low * targetHz)), 0.9975f);
        const float gh = std::min(std::exp(-6.9078f / (t60High * targetHz)), g0 * 0.994f);
        const float wl = kTwoPi * Physics::kLossHz / m_rate2;
        float lpP = 0.25f;
        {
            const float q = (gh / std::max(g0, 1e-5f)) * (gh / std::max(g0, 1e-5f));
            const float cw = std::cos(wl);
            const float A = 1.0f - q;
            const float B = -2.0f * (1.0f - q * cw);
            const float disc = std::max(B * B - 4.0f * A * A, 0.0f);
            lpP = A > 1e-6f ? clampf((-B - std::sqrt(disc)) / (2.0f * A), 0.05f, 0.62f) : 0.08f;
        }
        const float lpGain = g0 * (1.0f - lpP);

        // Gentle stiffness dispersion allpass (a < 0) gives realistic wound-string
        // corner rounding while preserving clean 1-slip-per-period Helmholtz lock.
        const float apA = -clampf(p.stiffness * lerpf(0.55f, 0.45f, reg), 0.0f, 0.12f);

        // Compute exact phase delay of loss filter + dispersion allpass at f0.
        auto loopDelays = [&](float hz, float beta, float &dBridge, float &dNut) {
            const float w = kTwoPi * hz / m_rate2;
            const float sw = std::sin(w), cw = std::cos(w);
            const float tauLp = std::atan2(lpP * sw, 1.0f - lpP * cw) / std::max(w, 1e-6f);
            const float tauAp = 1.0f - 2.0f * std::atan2(apA * sw, 1.0f + apA * cw) / std::max(w, 1e-6f);
            const float tauTotal = tauLp + tauAp;
            const float T0 = m_rate2 / hz;
            const float Dloop = clampf(T0 - tauTotal, 6.0f, m_maxNut + m_maxBridge - 4.0f);
            const float maxB = std::min(m_maxBridge, std::max(2.0f, Dloop - 2.5f));
            dBridge = clampf(beta * T0 - tauTotal, 2.0f, maxB);
            dNut = clampf(Dloop - dBridge, 2.0f, m_maxNut);
        };

        float dB0, dN0, dB1, dN1;
        loopDelays(m_hz, m_beta, dB0, dN0);
        loopDelays(targetHz, targetBeta, dB1, dN1);

        const int steps = n * 2;
        const float invSteps = 1.0f / float(steps);
        const float ddB = (dB1 - dB0) * invSteps;
        const float ddN = (dN1 - dN0) * invSteps;
        const float dForce = (targetForce - m_force) * invSteps;
        const float dSpeed = (targetSpeed - m_speed) * invSteps;

        float dB = dB0, dN = dN0;
        float force = m_force, speed = m_speed;
        m_hz = targetHz;
        m_beta = targetBeta;
        m_force = targetForce;
        m_speed = targetSpeed;

        const bool moving = std::fabs(ddB) > 1e-6f || std::fabs(ddN) > 1e-6f;
        const float grainAmt = Physics::kGrain * clampf(p.grain, 0.0f, 2.5f);
        Frac fB, fN;
        float blockPeak = 0.0f;

        for (int i = 0; i < n; ++i) {
            float hairAcc = 0.0f;
            for (int o = 0; o < 2; ++o) {
                dB += ddB;
                dN += ddN;
                force += dForce;
                speed += dSpeed;

                if (moving || (i == 0 && o == 0)) {
                    fB.set(dB);
                    fN.set(dN);
                }

                // Incoming velocity wave at bridge, then reflection (loss + stiffness dispersion).
                const float vBridgeIn = fB.read(m_bridge);
                m_lpY = lpGain * vBridgeIn + lpP * m_lpY;
                const float apOut = apA * (m_lpY - m_apY) + m_apX;
                m_apX = m_lpY;
                m_apY = apOut;
                const float vBridgeRefl = -apOut;

                // Incoming velocity wave from fingerboard/nut.
                const float vNutRefl = -Physics::kNutRefl * fN.read(m_nut);

                // Free string velocity at the bow contact point.
                const float vh = vBridgeRefl + vNutRefl;
                float v = vh;

                if (force > 1e-5f) {
                    const float delta = speed - vh;
                    const float A = std::fabs(delta);
                    const float nz = m_rng.bipolar();
                    // Smooth rosin texture slightly (~10 kHz) so hair grain never causes
                    // spurious micro-re-stick chatter inside a single Helmholtz slip.
                    m_grainLp += 0.35f * (nz - m_grainLp);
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
                        } else {
                            slip = !canStick;
                        }
                        if (!canStick)
                            u = std::max(u, 0.0f);
                    }
                    if (slip) {
                        v = speed - (delta >= 0.0f ? u : -u);
                        if (m_stick && m_stickRun >= 4)
                            ++m_slips;
                        m_stickRun = 0;
                        ++m_slipSamples;
                        // Rosin slip noise proportional to slip speed & normal weight.
                        hairAcc += nz * std::min(u, 1.2f) * std::sqrt(std::min(force, 4.0f)) * 0.5f;
                    } else {
                        ++m_stickRun;
                        // Tiny sub-audible hair micro-texture keeps Helmholtz capture
                        // organic on very quiet starts without adding audible hiss.
                        v = speed + nz * 8.0e-5f * std::fabs(speed);
                    }
                    m_stick = !slip;
                    ++m_bowSamples;
                } else {
                    m_stick = false;
                    m_stickRun = 0;
                }

                // Scatter waves back toward nut and bridge.
                const float toNut = clampf(v - vNutRefl, -8.0f, 8.0f);
                const float toBridge = clampf(v - vBridgeRefl, -8.0f, 8.0f);
                m_nut.push(toNut);
                m_bridge.push(toBridge);

                // Bridge transverse force is proportional to incoming + reflected wave
                // difference (~2 * vBridgeIn); feed into 2x->1x halfband decimator.
                m_down.push(vBridgeIn);
                blockPeak = std::max(blockPeak, std::fabs(vBridgeIn));
            }
            const float out = m_dc.step(m_down.read());
            bridgeOut[i] = out;
            if (hairOut)
                hairOut[i] = hairAcc;
        }

        if (!std::isfinite(m_lpY) || !std::isfinite(m_apY) || !std::isfinite(blockPeak)) {
            silence();
            std::fill(bridgeOut, bridgeOut + n, 0.0f);
            if (hairOut)
                std::fill(hairOut, hairOut + n, 0.0f);
            return;
        }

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
    float m_maxNut = 2000.0f, m_maxBridge = 1000.0f;
    float m_lpY = 0.0f, m_apX = 0.0f, m_apY = 0.0f, m_grainLp = 0.0f;
    Halfband15 m_down;
    DcBlock m_dc;
    Rng m_rng;
    bool m_stick = false;
    int m_stickRun = 0;
    bool m_clean = true, m_fresh = true, m_sleeping = true;
    int m_quiet = 0;
    float m_hz = 220.0f, m_beta = 0.125f, m_force = 0.0f, m_speed = 0.0f;
    float m_peakEnv = 0.0f;
    uint64_t m_slips = 0, m_slipSamples = 0, m_bowSamples = 0;
};

// --- cello body acoustic resonator ------------------------------------------

// Measured-inspired cello body radiation modes (bridge radiativity):
//   0: A0  (65.5 Hz)  Helmholtz f-hole air resonance
//   1: B1- (130 Hz)   main lower wood back/top mode
//   2: B1+ (184 Hz)   main upper wood top-plate mode
//   3: Chest 1 (285 Hz) lower bout singing warmth
//   4: Chest 2 (430 Hz) baritone human-voice formant
//   5: Mid wood (700 Hz) woody midrange transition
//   6: Bridge hill 1 (1120 Hz) primary cello bridge projection
//   7: Bridge hill 2 (1480 Hz) cello singing focus & bow articulation
//   8: Spruce brilliance (2350 Hz) upper spruce plate wood shimmer
//   9: Upper wood air (3350 Hz) subtle bridge-edge / ponticello sheen
struct Body {
    static constexpr int kModes = 10;

    struct ModeSpec {
        float hz;
        float q;
        float gain; // peak linear gain at resonance
        float sign; // acoustic phase polarity
        float panL;
        float panR;
    };

    static constexpr ModeSpec kCelloModes[kModes] = {
        {65.5f,   7.5f, 1.68f,  1.0f, 0.94f, 1.06f}, // A0 Helmholtz air
        {130.0f,  6.2f, 1.75f, -1.0f, 1.08f, 0.92f}, // B1- main wood lower
        {184.0f,  6.4f, 1.68f,  1.0f, 0.91f, 1.09f}, // B1+ main wood upper
        {285.0f,  4.4f, 1.38f, -1.0f, 1.11f, 0.89f}, // Chest lower
        {430.0f,  3.9f, 1.30f,  1.0f, 0.88f, 1.12f}, // Chest singing formant
        {695.0f,  3.3f, 0.60f, -1.0f, 1.09f, 0.91f}, // Mid wood
        {1120.0f, 3.5f, 1.12f,  1.0f, 0.86f, 1.14f}, // Bridge hill 1 (projection)
        {1480.0f, 3.6f, 0.78f, -1.0f, 1.14f, 0.86f}, // Bridge hill 2 (focus)
        {2350.0f, 3.0f, 0.42f,  1.0f, 0.87f, 1.13f}, // Spruce shimmer
        {3350.0f, 2.8f, 0.20f, -1.0f, 1.12f, 0.88f}, // Upper bridge sheen
    };

    // Balanced multi-instrument chamber ensemble body (cello A0/B1 warmth +
    // viola singing chest + violin upper-plate silkiness).
    static constexpr ModeSpec kChamberModes[kModes] = {
        {68.0f,   6.0f, 1.15f,  1.0f, 0.96f, 1.04f}, // Cello A0 air warmth
        {134.0f,  5.0f, 1.25f, -1.0f, 1.04f, 0.96f}, // Cello B1- wood
        {192.0f,  5.0f, 1.28f,  1.0f, 0.96f, 1.04f}, // Cello/viola B1+
        {305.0f,  3.8f, 1.30f, -1.0f, 1.05f, 0.95f}, // Warm ensemble chest
        {480.0f,  3.5f, 1.26f,  1.0f, 0.95f, 1.05f}, // Viola/violin A0-B1 vocal core
        {820.0f,  3.0f, 0.78f, -1.0f, 1.05f, 0.95f}, // Woody midrange glue
        {1220.0f, 3.2f, 1.12f,  1.0f, 0.94f, 1.06f}, // Cello/viola bridge hill
        {1850.0f, 3.2f, 0.88f, -1.0f, 1.06f, 0.94f}, // Violin singing presence
        {2650.0f, 2.8f, 0.68f,  1.0f, 0.94f, 1.06f}, // Violin bridge hill / silk
        {3800.0f, 2.6f, 0.34f, -1.0f, 1.05f, 0.95f}, // Ensemble spruce air
    };

    Svf modes[kModes];
    Svf directLp;
    Svf topLpL, topLpR;
    Svf hairBp;
    float modeScaleL[kModes] = {};
    float modeScaleR[kModes] = {};
    float rate = 48000.0f;
    float lastTopHz = 5600.0f;

    // freqScale = 1.0 for cello, ~1.35 for viola, ~1.85 for violin.
    void init(float r, float freqScale = 1.0f, bool chamberEnsemble = false) {
        rate = r;
        const ModeSpec *specs = chamberEnsemble ? kChamberModes : kCelloModes;
        for (int k = 0; k < kModes; ++k) {
            const ModeSpec &m = specs[k];
            const float f = std::min(m.hz * freqScale, r * 0.42f);
            modes[k].set(f, m.q, r);
            // SVF bandpass peak gain equals Q, so dividing by Q normalises peak to m.gain.
            const float g = (m.gain / m.q) * m.sign;
            modeScaleL[k] = g * m.panL;
            modeScaleR[k] = g * m.panR;
        }
        directLp.set(std::min(2800.0f * freqScale, r * 0.42f), 0.707f, r);
        lastTopHz = std::min(5200.0f * std::sqrt(freqScale), r * 0.42f);
        topLpL.set(lastTopHz, 0.68f, r);
        topLpR.set(lastTopHz, 0.68f, r);
        hairBp.set(std::min(2650.0f * std::sqrt(freqScale), r * 0.40f), 1.55f, r);
        reset();
    }

    void reset() {
        for (auto &m : modes)
            m.reset();
        directLp.reset();
        topLpL.reset();
        topLpR.reset();
        hairBp.reset();
    }

    void setTopHz(float hz) {
        hz = clampf(hz, 900.0f, rate * 0.42f);
        if (std::fabs(hz - lastTopHz) > 20.0f) {
            lastTopHz = hz;
            topLpL.set(hz, 0.68f, rate);
            topLpR.set(hz, 0.68f, rate);
        }
    }

    inline void step(float bridgeIn, float hairIn, float hairLevel, float &outL, float &outR,
                     float bridgeBite = 0.0f) {
        float ml = 0.0f, mr = 0.0f;
        for (int k = 0; k < kModes; ++k) {
            const float b = modes[k].step(bridgeIn).band;
            // Near the bridge (sul ponticello) or at ff bite, the bridge-hill and
            // upper spruce modes radiate much more prominently, while sul tasto
            // emphasises the warm lower wood & chest modes.
            float lift = 1.0f;
            if (k >= 6) {
                const float w = k == 6 ? 0.60f : k == 7 ? 1.00f : k == 8 ? 1.85f : 2.75f;
                lift = 1.0f + bridgeBite * w;
            }
            ml += b * modeScaleL[k] * lift;
            mr += b * modeScaleR[k] * lift;
        }
        const float dir = directLp.step(bridgeIn).low * (0.17f + 0.22f * bridgeBite);
        const float air = hairBp.step(hairIn).band * hairLevel;
        outL = topLpL.step(ml + dir).low + air;
        outR = topLpR.step(mr + dir).low + air;
    }
};

// --- playable solo cello voice ----------------------------------------------

class SoloCello {
public:
    struct Control {
        float hz = 220.0f;       // target sounding pitch (Hz), including vibrato & glide
        float press = 0.55f;     // bow pressure / weight 0..1 (pp flautando -> mf cantabile -> ff bite)
        float bowPos = 0.5f;     // Y: 0 sul tasto .. 0.5 ordinario .. 1 sul ponticello
        float vel = 0.75f;       // note attack velocity 0..1
        float fat = 0.0f;        // finger contact width 0..1 (warmer ribbon / deeper chest)
        bool gate = false;       // true while bowed, false on release
        float bowDir = 1.0f;     // +1 down-bow, -1 up-bow
        float strokeArc = 1.0f;  // subtle bow-stroke arc weight (~0.85..1.10)
    };

    void init(float rate, uint32_t seed = 0xCE1101u) {
        m_rate = rate;
        m_str.init(rate, 26.0f, seed);
        m_body.init(rate, 1.0f);
        m_ribbonLp.set(1600.0f, 0.65f, rate);
        m_dcL.r = m_dcR.r = std::exp(-kTwoPi * 18.0f / rate);
        silence();
    }

    void silence() {
        m_str.silence();
        m_body.reset();
        m_ribbonLp.reset();
        m_dcL = DcBlock{0.0f, 0.0f, m_dcL.r};
        m_dcR = DcBlock{0.0f, 0.0f, m_dcR.r};
        m_weightEnv = 0.0f;
        m_speedEnv = 0.0f;
        m_dirSm = 1.0f;
        m_pressSm = 0.5f;
        m_bowPosSm = 0.5f;
        m_tailEnv = 0.0f;
        m_changeBurst = 0.0f;
        m_lastDir = 1.0f;
    }

    // Re-articulates the bow (e.g., on a detached note re-bowing) smoothly.
    void changeBow() { m_changeBurst = 1.0f; }

    bool active() const { return m_str.active() || m_tailEnv > 2e-5f; }
    const BowedString &string() const { return m_str; }
    void resetCounts() { m_str.resetCounts(); }

    // Adds stereo solo cello sound (scaled by gain) to l[0..n) and r[0..n).
    void render(float *l, float *r, int n, const Control &c, float gain = 1.0f) {
        if (!c.gate && !active())
            return;

        const float dt = float(n) / m_rate;
        const float press = clampf(c.press, 0.0f, 1.0f);
        const float bowPos = clampf(c.bowPos, 0.0f, 1.0f);
        const float vel = clampf(c.vel, 0.05f, 1.0f);
        const float fat = clampf(c.fat, 0.0f, 1.0f);

        // Smooth expressive controls so rapid pad moves never click.
        const float ctrlAlpha = 1.0f - std::exp(-dt / 0.015f);
        m_pressSm += (press - m_pressSm) * ctrlAlpha;
        m_bowPosSm += (bowPos - m_bowPosSm) * ctrlAlpha;

        // Detect bow direction reversal for brief natural rosin catch.
        if (c.bowDir * m_lastDir < 0.0f) {
            m_changeBurst = 1.0f;
            m_lastDir = c.bowDir;
        }
        m_changeBurst *= std::exp(-dt / 0.045f);

        // Guettler-inspired organic attack: weight lands ahead of velocity
        // (~12 ms) while bow speed blooms smoothly over ~55-90 ms (quicker
        // under firm velocity/pressure, gentler on soft lyrical entries).
        const float speedTau = c.gate ? lerpf(0.088f, 0.048f, clampf(0.5f * vel + 0.5f * m_pressSm, 0.0f, 1.0f)) : 0.032f;
        const float weightTau = c.gate ? 0.012f : 0.026f;
        const float targetGate = c.gate ? 1.0f : 0.0f;
        m_weightEnv += (targetGate - m_weightEnv) * (1.0f - std::exp(-dt / weightTau));
        m_speedEnv += (targetGate - m_speedEnv) * (1.0f - std::exp(-dt / speedTau));
        m_dirSm += (c.bowDir - m_dirSm) * (1.0f - std::exp(-dt / 0.016f));

        // S-curve shaping on bow velocity bloom gives a velvet onset with zero click.
        const float spU = clampf(m_speedEnv, 0.0f, 1.0f);
        const float bloom = spU * spU * (3.0f - 2.0f * spU);

        // Bow contact point beta:
        //   bowPos = 0.0 -> sul tasto (~0.22, warm flute-like near fingerboard)
        //   bowPos = 0.5 -> ordinario (~0.125, rich singing cantabile)
        //   bowPos = 1.0 -> sul ponticello (~0.052, bright glassy near bridge)
        // Very light pressure also shifts subtly toward the fingerboard (flautando).
        const float flautShift = 0.035f * clampf((0.30f - m_pressSm) / 0.30f, 0.0f, 1.0f);
        const float beta = clampf(lerpf(0.215f, 0.052f, m_bowPosSm) + flautShift, 0.048f, 0.25f);

        // Keep bow speed inside the optimal single-slip Helmholtz-lock window
        // relative to kV0 across all dynamics; acoustic bridge-coupling weight
        // below completes the ~16 dB pp-to-ff dynamic span.
        const float baseSpeed = (0.11f + 0.25f * std::pow(m_pressSm, 0.90f)) * (0.82f + 0.26f * vel) * c.strokeArc;
        const float speed = baseSpeed * bloom * m_dirSm;

        // Bow force as a fraction of Schelleng's maxForce:
        //   low press (~0.1): ~0.16..0.24 of F_max -> soft, airy flautando
        //   mid press (~0.5): ~0.46..0.58 of F_max -> singing cantabile Helmholtz
        //   high press (~0.95): ~0.84..0.96 of F_max -> gritty rosiny fortissimo bite
        // Pitch compensation keeps high notes firmly inside Schelleng's window.
        const float hz = clampf(c.hz, 40.0f, 2000.0f);
        const float hiComp = clampf((hz - 220.0f) / 440.0f, 0.0f, 1.0f);
        const float share = clampf(0.18f + 0.72f * std::pow(m_pressSm, 1.05f) + 0.06f * hiComp, 0.14f, 0.96f);
        const float refSpeed = std::max(baseSpeed, 0.08f);
        const float fMax = maxForce(refSpeed, beta);
        const float force = m_weightEnv > 0.002f ? share * fMax * m_weightEnv : 0.0f;

        // Brightness, bow-ribbon corner rounding, and bridge-wing presence respond
        // physically to both bow contact point (sul tasto -> sul ponticello) and
        // bow weight (flautando -> cantabile -> fortissimo bite).
        const float timbrePos = clampf(0.58f * m_bowPosSm + 0.42f * m_pressSm - 0.08f * fat, 0.0f, 1.0f);
        const float strBright = clampf(0.15f + 0.55f * m_bowPosSm + 0.28f * m_pressSm - 0.08f * fat, 0.10f, 0.95f);
        // Smooth exponential ribbon cutoff: ~340 Hz at pp/sul tasto -> ~1480 Hz at ord mf -> ~6800 Hz at pont/ff
        const float ribbonHz = 330.0f * std::pow(20.0f, timbrePos);
        m_ribbonLp.set(clampf(ribbonHz, 330.0f, 7000.0f), 0.65f + 0.30f * m_bowPosSm, m_rate);
        const float bodyTopHz = lerpf(1350.0f, 7000.0f, timbrePos);
        m_body.setTopHz(bodyTopHz);
        // Direct bridge-wing radiation rises smoothly as bow nears the bridge or digs in at ff.
        const float pontLift = clampf((m_bowPosSm - 0.48f) / 0.52f, 0.0f, 1.0f);
        const float ffLift = clampf((m_pressSm - 0.54f) / 0.46f, 0.0f, 1.0f);
        const float bridgeBite = clampf(1.35f * pontLift * pontLift + 0.75f * ffLift * ffLift, 0.0f, 1.90f);

        BowedString::Params sp;
        sp.hz = hz;
        sp.force = force;
        sp.speed = speed;
        sp.beta = beta;
        sp.brightness = strBright;
        sp.stiffness = lerpf(0.14f, 0.08f, clampf((hz - 65.0f) / 300.0f, 0.0f, 1.0f));
        sp.grain = (0.55f + 1.25f * m_pressSm) * (1.0f + 0.9f * m_changeBurst);

        float bridgeBuf[256];
        float hairBuf[256];
        const float betaNorm = std::pow(beta / 0.125f, 0.58f);
        const float regNorm = std::pow(clampf(hz / 180.0f, 0.55f, 2.5f), -0.16f);
        // Compensate gentle warmth attenuation at sul tasto so levels stay balanced,
        // and couple bow-weight projection for full ~16 dB pp->ff dynamic range.
        const float tastoWarmComp = 1.0f + 0.28f * (1.0f - m_bowPosSm);
        const float pressDyn = 0.52f + 0.62f * std::pow(m_pressSm, 0.95f);
        const float bodyDrive = 0.48f * betaNorm * regNorm * tastoWarmComp * pressDyn;

        // Subtle bow-hair rosin air: delicate airy whisper at flautando, tactile
        // rosin bite at ff/ponticello and bow changes, never synthetic white hiss.
        const float flautAir = 0.0012f * clampf((0.30f - m_pressSm) / 0.30f, 0.0f, 1.0f);
        const float ffAir = 0.017f * clampf((m_pressSm - 0.52f) / 0.48f, 0.0f, 1.0f);
        const float pontAir = 0.015f * pontLift;
        const float hairLevel = (0.0025f + flautAir + ffAir + pontAir + 0.016f * m_changeBurst) * bloom;

        float peak = 0.0f;
        for (int off = 0; off < n; off += 256) {
            const int chunk = std::min(n - off, 256);
            m_str.render(bridgeBuf, hairBuf, chunk, sp);
            for (int i = 0; i < chunk; ++i) {
                const float br = m_ribbonLp.step(bridgeBuf[i] * bodyDrive).low;
                float ol = 0.0f, orr = 0.0f;
                m_body.step(br, hairBuf[i], hairLevel, ol, orr, bridgeBite);
                ol = m_dcL.step(ol) * gain;
                orr = m_dcR.step(orr) * gain;
                l[off + i] += ol;
                r[off + i] += orr;
                peak = std::max(peak, std::max(std::fabs(ol), std::fabs(orr)));
            }
        }
        m_tailEnv = std::max(peak, m_tailEnv * std::exp(-dt / 0.08f));
    }

private:
    float m_rate = 48000.0f;
    BowedString m_str;
    Body m_body;
    Svf m_ribbonLp;
    DcBlock m_dcL, m_dcR;
    float m_weightEnv = 0.0f, m_speedEnv = 0.0f;
    float m_dirSm = 1.0f, m_lastDir = 1.0f;
    float m_pressSm = 0.5f, m_bowPosSm = 0.5f;
    float m_tailEnv = 0.0f, m_changeBurst = 0.0f;
};

// --- chamber string ensemble desk (2 bowed players per chord voice) ---------

// A two-player bowed chamber desk for one chord note. Automatically voices its
// damping and stereo placement by register:
//   < E3 (MIDI 52): cello desk (deep, warm, right-of-centre)
//   E3 .. E4:       viola / upper cello desk (centred-right)
//   > E4 (MIDI 64): violin desk (silky, left-of-centre)
// Two slightly staggered players with independent slow intonation drift and
// delayed human vibrato create intimate, living chamber ensemble motion.
class ChamberDesk {
public:
    static constexpr int kPlayers = 2;

    void init(float rate, uint32_t seed) {
        m_rate = rate;
        m_rng = Rng(seed);
        for (int p = 0; p < kPlayers; ++p) {
            m_str[p].init(rate, 44.0f, seed + uint32_t(p + 1) * 2654435761u);
            m_warmLp[p].set(1500.0f, rate);
        }
        reset();
    }

    void reset() {
        for (int p = 0; p < kPlayers; ++p) {
            m_str[p].silence();
            m_warmLp[p].y = 0.0f;
            m_weight[p] = 0.0f;
            m_speed[p] = 0.0f;
            m_lagLeft[p] = 0.0f;
            m_vibPhase[p] = m_rng.unit();
            m_vibRate[p] = 4.7f + 0.8f * m_rng.unit();
            m_drift[p] = 0.0f;
            m_driftTarget[p] = (p == 0 ? -1.0f : 1.0f) * (2.5f + 3.0f * m_rng.unit());
            m_driftTimer[p] = 0.4f + 0.8f * m_rng.unit();
            m_bowDir[p] = (p == 0) ? 1.0f : -1.0f;
            m_bowPosT[p] = 0.8f * float(p);
            m_dirSm[p] = m_bowDir[p];
        }
        m_held = 0.0f;
        m_lastMidi = -100.0f;
    }

    // Call when a fresh note starts on this desk to stagger the two players' bow entries.
    void startFresh(int voiceRank) {
        m_held = 0.0f;
        for (int p = 0; p < kPlayers; ++p) {
            m_str[p].silence();
            m_weight[p] = 0.0f;
            m_speed[p] = 0.0f;
            // Gentle human stagger (0..55 ms) so the chamber chord blooms like live players.
            m_lagLeft[p] = 0.008f * float(voiceRank) + (p == 1 ? 0.022f + 0.022f * m_rng.unit() : 0.0f);
            m_bowPosT[p] = 0.7f * float(p) + 0.3f * m_rng.unit();
            m_bowDir[p] = ((voiceRank + p) & 1) ? -1.0f : 1.0f;
            m_dirSm[p] = m_bowDir[p];
            m_vibPhase[p] = m_rng.unit();
        }
    }

    // Subtle bow re-articulation on legato chord change.
    void breathe() {
        for (int p = 0; p < kPlayers; ++p)
            m_speed[p] *= 0.72f;
    }

    bool active() const { return m_str[0].active() || m_str[1].active(); }

    // Renders this desk's stereo contribution into outL[start..n), outR[start..n).
    void render(float *outL, float *outR, int start, int n, float midi, float press, float filterKnob, float vel,
                bool gate, int voiceRank, float width) {
        const int len = n - start;
        if (len <= 0)
            return;
        const float dt = float(len) / m_rate;
        if (gate)
            m_held += dt;

        // Register character: 0 = deep cello, 0.5 = viola, 1 = violin.
        const float reg = clampf((midi - 46.0f) / 26.0f, 0.0f, 1.0f);

        // Chamber seating: violins lean left, violas centre, cellos warm right-of-centre.
        const float basePan = lerpf(0.56f, -0.58f, reg) * width;
        const float deskSpread = 0.32f * width;

        // Pressure swells organically from pp sul tasto whisper to rich mf/ff chamber bloom.
        const float p = clampf(press, 0.0f, 1.0f);
        const float filt = clampf(filterKnob, 0.0f, 1.0f);
        const float betaBase = clampf(lerpf(0.215f, 0.080f, clampf(0.52f * p + 0.48f * filt, 0.0f, 1.0f)), 0.070f, 0.235f);

        // Vibrato arrives organically after ~0.35s, gently deeper under pressure.
        const float vibFade = clampf((m_held - 0.32f) / 0.65f, 0.0f, 1.0f);
        const float vibDepthCents = vibFade * (7.5f + 9.5f * p) * lerpf(0.85f, 1.15f, reg);

        float bBuf[256];
        float hBuf[256];

        for (int pl = 0; pl < kPlayers; ++pl) {
            if (gate && m_lagLeft[pl] > 0.0f) {
                m_lagLeft[pl] = std::max(0.0f, m_lagLeft[pl] - dt);
                if (m_lagLeft[pl] > 0.0f && !m_str[pl].active())
                    continue;
            }

            // Slow human intonation drift (±3..6 cents, independent per player).
            m_driftTimer[pl] -= dt;
            if (m_driftTimer[pl] <= 0.0f) {
                const float sign = (pl == 0 ? -1.0f : 1.0f);
                m_driftTarget[pl] = sign * (2.5f + 4.0f * m_rng.unit());
                m_driftTimer[pl] = 0.7f + 1.1f * m_rng.unit();
            }
            m_drift[pl] += (m_driftTarget[pl] - m_drift[pl]) * (1.0f - std::exp(-dt / 0.45f));

            // Independent natural bow turns (staggered so the section sounds continuous!).
            if (gate) {
                m_bowPosT[pl] += dt;
                const float strokeLen = 3.6f + 0.55f * float(pl) + 0.25f * float(voiceRank & 3);
                if (m_bowPosT[pl] >= strokeLen) {
                    m_bowPosT[pl] = 0.0f;
                    m_bowDir[pl] = -m_bowDir[pl];
                }
            }
            m_dirSm[pl] += (m_bowDir[pl] - m_dirSm[pl]) * (1.0f - std::exp(-dt / 0.035f));

            // Smooth organic bow bloom (100..165 ms attack, warm 65 ms release lift).
            const float on = gate && m_lagLeft[pl] <= 0.0f ? 1.0f : 0.0f;
            const float spTau = on > 0.5f ? lerpf(0.155f, 0.090f, clampf(0.5f * vel + 0.5f * p, 0.0f, 1.0f)) + 0.025f * float(pl)
                                          : 0.065f;
            const float wtTau = on > 0.5f ? 0.016f : 0.050f;
            m_weight[pl] += (on - m_weight[pl]) * (1.0f - std::exp(-dt / wtTau));
            m_speed[pl] += (on - m_speed[pl]) * (1.0f - std::exp(-dt / spTau));

            const float su = clampf(m_speed[pl], 0.0f, 1.0f);
            const float bloom = su * su * (3.0f - 2.0f * su);

            // Independent delayed vibrato phase.
            m_vibPhase[pl] += m_vibRate[pl] * dt;
            m_vibPhase[pl] -= std::floor(m_vibPhase[pl]);
            const float vibCents = vibDepthCents * std::sin(kTwoPi * m_vibPhase[pl]);
            const float cents = m_drift[pl] + vibCents;
            const float hz = clampf(midiToHz(double(midi) + double(cents) / 100.0), 48.0f, 2200.0f);

            const float beta = clampf(betaBase + (pl == 0 ? -0.012f : 0.014f), 0.06f, 0.24f);
            const float baseSpeed = (0.095f + 0.215f * std::pow(p, 0.95f)) * (0.85f + 0.22f * vel);
            const float speed = baseSpeed * bloom * m_dirSm[pl];
            // Keep bass cellos reliably in Helmholtz lock even at soft pp swells.
            const float share = clampf(0.28f + 0.54f * p + 0.06f * reg, 0.24f, 0.86f);
            const float force = m_weight[pl] > 0.002f ? share * maxForce(std::max(baseSpeed, 0.08f), beta) * m_weight[pl] : 0.0f;

            BowedString::Params sp;
            sp.hz = hz;
            sp.force = force;
            sp.speed = speed;
            sp.beta = beta;
            sp.brightness = clampf(0.16f + 0.30f * reg + 0.24f * filt + 0.24f * p, 0.10f, 0.86f);
            sp.stiffness = lerpf(0.15f, 0.07f, reg);
            sp.grain = 0.50f + 0.70f * p;

            // Register-aware bow-ribbon warmth: cellos stay warm & woody while
            // violas & violins open smoothly into silky upper harmonics with pressure.
            const float ribbonLow = lerpf(550.0f, 1100.0f, reg);
            const float ribbonHigh = lerpf(2400.0f, 5200.0f, reg);
            const float ribbonHz = clampf(lerpf(ribbonLow, ribbonHigh, clampf(0.58f * p + 0.42f * filt, 0.0f, 1.0f)),
                                          520.0f, 5600.0f);
            m_warmLp[pl].set(ribbonHz, m_rate);

            const float betaNorm = std::pow(beta / 0.13f, 0.54f);
            // Balance ensemble voicing so cello bass anchors warmly while viola
            // and violin inner/top voices sing with equal clarity.
            const float regBalance = lerpf(0.95f, 1.08f, reg);
            const float pressDyn = 0.65f + 0.50f * p;
            const float playerGain = 0.36f * betaNorm * regBalance * pressDyn;

            const float pan = clampf(basePan + (pl == 0 ? -deskSpread : deskSpread), -0.92f, 0.92f);
            const float gl = std::sqrt(0.5f * (1.0f - pan)) * playerGain;
            const float gr = std::sqrt(0.5f * (1.0f + pan)) * playerGain;
            const float hairMix = (0.004f + 0.011f * p) * bloom;
            for (int off = 0; off < len; off += 256) {
                const int chunk = std::min(len - off, 256);
                m_str[pl].render(bBuf, hBuf, chunk, sp);
                for (int i = 0; i < chunk; ++i) {
                    const float x = m_warmLp[pl].step(bBuf[i]) + hairMix * hBuf[i];
                    outL[start + off + i] += x * gl;
                    outR[start + off + i] += x * gr;
                }
            }
        }
        m_lastMidi = midi;
    }

private:
    float m_rate = 48000.0f;
    BowedString m_str[kPlayers];
    OnePoleLp m_warmLp[kPlayers];
    Rng m_rng;
    float m_weight[kPlayers] = {}, m_speed[kPlayers] = {};
    float m_lagLeft[kPlayers] = {};
    float m_vibPhase[kPlayers] = {}, m_vibRate[kPlayers] = {4.9f, 5.3f};
    float m_drift[kPlayers] = {}, m_driftTarget[kPlayers] = {}, m_driftTimer[kPlayers] = {};
    float m_bowDir[kPlayers] = {1.0f, -1.0f}, m_dirSm[kPlayers] = {1.0f, -1.0f};
    float m_bowPosT[kPlayers] = {};
    float m_held = 0.0f, m_lastMidi = -100.0f;
};

// --- shared chamber hall & ensemble body bus --------------------------------

// Shared bus processor for Chords' CHAMBER style:
//   1. Ensemble woody body resonances (cello A0/B1-/B1+, viola/violin chest &
//      bridge warmth, natural top silkiness).
//   2. Warm intimate recital-hall ambience (stereo early reflections + 4-line
//      damped Hadamard feedback delay network with silky air absorption).
struct ChamberHall {
    static constexpr int kFdn = 4;

    Body bodyL; // matched left & right wooden ensemble bodies (phase-coherent in mono)
    Body bodyR;
    Delay erL, erR;
    Delay fdn[kFdn];
    OnePoleLp damp[kFdn];
    Svf hallHpL, hallHpR;
    DcBlock dcL, dcR;
    float fdnLen[kFdn] = {};
    float erTap[4] = {};
    float rate = 48000.0f;
    int idle = 1 << 30;

    void init(float r) {
        rate = r;
        // Balanced multi-instrument chamber ensemble body (cello A0/B1 warmth +
        // viola singing chest + violin upper-plate silkiness), matched L & R so
        // mono sums stay phase-coherent while stereo seating shines.
        bodyL.init(r, 1.0f, true);
        bodyR.init(r, 1.0f, true);
        bodyL.setTopHz(6400.0f);
        bodyR.setTopHz(6400.0f);

        erL.init(size_t(0.050f * r));
        erR.init(size_t(0.050f * r));
        erTap[0] = 0.0113f * r;
        erTap[1] = 0.0197f * r;
        erTap[2] = 0.0289f * r;
        erTap[3] = 0.0391f * r;

        // Mutually prime warm wooden recital-hall delay lengths (ms).
        const float ms[kFdn] = {0.0373f, 0.0479f, 0.0617f, 0.0791f};
        for (int k = 0; k < kFdn; ++k) {
            fdnLen[k] = ms[k] * r;
            fdn[k].init(size_t(ms[k] * r) + 16);
            damp[k].set(3600.0f - 280.0f * float(k), r);
            damp[k].y = 0.0f;
        }
        hallHpL.set(105.0f, 0.65f, r);
        hallHpR.set(105.0f, 0.65f, r);
        dcL.r = dcR.r = std::exp(-kTwoPi * 18.0f / r);
        idle = 1 << 30;
    }

    void clear() {
        bodyL.reset();
        bodyR.reset();
        erL.clear();
        erR.clear();
        for (int k = 0; k < kFdn; ++k) {
            fdn[k].clear();
            damp[k].y = 0.0f;
        }
        hallHpL.reset();
        hallHpR.reset();
        dcL = DcBlock{0.0f, 0.0f, dcL.r};
        dcR = DcBlock{0.0f, 0.0f, dcR.r};
        idle = 1 << 30;
    }

    // Adds the chamber-body-shaped strings + intimate recital hall to outL/outR.
    void process(const float *inL, const float *inR, float *outL, float *outR, int n) {
        float energy = 0.0f;
        for (int i = 0; i < n; ++i)
            energy += std::fabs(inL[i]) + std::fabs(inR[i]);
        idle = energy > 1e-7f ? 0 : idle + n;
        if (idle > int(5.5f * rate))
            return;

        constexpr float kFb = 0.845f; // ~2.1s warm wooden recital-hall bloom
        constexpr float kErWet = 0.28f;
        constexpr float kHallWet = 0.44f;

        for (int i = 0; i < n; ++i) {
            // Matched stereo wooden ensemble body preserves phase coherence in mono
            // and true left-to-right chamber seating (violins left, cellos right).
            float bLL = 0.0f, bLR = 0.0f, bRL = 0.0f, bRR = 0.0f;
            bodyL.step(inL[i], 0.0f, 0.0f, bLL, bLR, 0.12f);
            bodyR.step(inR[i], 0.0f, 0.0f, bRL, bRR, 0.12f);

            const float dryL = 0.86f * (0.5f * (bLL + bLR)) + 0.16f * inL[i];
            const float dryR = 0.86f * (0.5f * (bRL + bRR)) + 0.16f * inR[i];

            // Early reflections (warm wooden chamber walls, natural stereo cross-feed).
            erL.push(dryL);
            erR.push(dryR);
            const float eL = 0.46f * erL.read(erTap[0]) + 0.30f * erR.read(erTap[1]) - 0.24f * erL.read(erTap[2]);
            const float eR = 0.46f * erR.read(erTap[1]) + 0.30f * erL.read(erTap[0]) - 0.24f * erR.read(erTap[3]);

            // 4-channel Hadamard FDN tail with gentle wooden air damping.
            float d[kFdn];
            for (int k = 0; k < kFdn; ++k)
                d[k] = damp[k].step(fdn[k].read(fdnLen[k])) * kFb;
            const float s0 = 0.5f * (d[0] + d[1] + d[2] + d[3]);
            const float s1 = 0.5f * (d[0] - d[1] + d[2] - d[3]);
            const float s2 = 0.5f * (d[0] + d[1] - d[2] - d[3]);
            const float s3 = 0.5f * (d[0] - d[1] - d[2] + d[3]);

            const float sendL = dryL + 0.38f * eL;
            const float sendR = dryR + 0.38f * eR;
            fdn[0].push(s0 + 0.48f * sendL);
            fdn[1].push(s1 + 0.48f * sendR);
            fdn[2].push(s2 + 0.48f * sendL);
            fdn[3].push(s3 - 0.48f * sendR);

            const float tailL = hallHpL.step(d[0] + d[2]).high;
            const float tailR = hallHpR.step(d[1] - d[3]).high;

            outL[i] += dcL.step(dryL + kErWet * eL + kHallWet * tailL);
            outR[i] += dcR.step(dryR + kErWet * eR + kHallWet * tailR);
        }
    }
};

} // namespace tf::cello
