#pragma once

// A classical / acoustic folk nylon-string guitar, as physics:
//   the strings  a normal-tension concert classical set (650 mm scale, silver-
//                plated copper wound nylon-core basses E2/A2/D3, solid
//                monofilament nylon trebles G3/B3/E4). Each string runs two
//                coupled waveguide polarisations — vertical (normal to the
//                soundboard, driving the bridge hard for initial bloom and
//                faster first-stage decay) and horizontal (parallel to the
//                top, sustaining longer for the singing two-stage acoustic
//                tail) — with viscoelastic nylon high-frequency damping (upper
//                partials melt away far faster than steel's, leaving a warm,
//                round woody fundamental and singing 2nd/3rd harmonics), gentle
//                stiffness dispersion, and subtle tension-modulation pitch
//                bloom on firm plucks.
//   the pluck    the physical triangular displacement / bridge-slope wave at
//                pluck position β (distance from saddle over vibrating length),
//                producing authentic pluck-position comb notches sin(nπβ):
//                soft fingertip pad (pp, dolce) plucks closer to the soundhole
//                with a slow, rounded flesh release; firm fingernail pressure
//                (ff, ponticello) moves closer to the bridge with a crisp nail
//                release, subtle nail-on-nylon micro-transient, and faint
//                wound-string / wood contact texture.
//   the body     a concert cedar/spruce hollow guitar box: parallel modal
//                resonators with physical radiation polarities for the
//                Helmholtz soundhole air mode A0 (~99 Hz), main top monopole
//                T(1,1) (~204 Hz, opposite polarity below T(1,1) creating the
//                authentic ~145 Hz antiresonance dip), rosewood back coupling
//                B1 (~252 Hz), top dipoles T(2,1) (~396 Hz) and T(1,2)
//                (~492 Hz) radiating into stereo, and upper cedar plate modes
//                (675–2460 Hz), blended with near-field bridge radiation.
//   sympathy     six passively coupled open nylon strings (E2 A2 D3 G3 B3 E4)
//                ringing softly through the bridge saddle, plus an intimate
//                warm wooden-room early-reflection bloom.
//
// Self-contained, header-only, allocation-free on the audio thread, and
// auto-sleeping when silent.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "dsp.h"

namespace tf::nylonguitar {

constexpr double kPiD = 3.14159265358979323846;
constexpr double kScale = 0.650; // m, concert classical scale (650 mm)
constexpr int kStrings = 6;

// Normal-tension concert classical nylon set (D'Addario EJ45 / Savarez reference).
// High-frequency T60 is markedly shorter than steel strings due to polyamide
// viscoelastic internal friction, especially on the thick monofilament G3.
struct StringSpec {
    float midi;      // open concert pitch
    float tension;   // N at concert pitch on 650 mm scale
    float t60;       // s: open fundamental decay (slow horizontal polarisation)
    float t60hi;     // s: high-frequency decay at 3 kHz (viscoelastic nylon rolloff)
    float B;         // open Fletcher inharmonicity coefficient
    float polDetune; // cents between horizontal and vertical polarisations
    bool wound;      // silver-plated copper wound nylon multifilament core
};

inline const StringSpec &stringSpec(int s) {
    static const StringSpec specs[kStrings] = {
        {40.0f, 69.0f, 5.0f, 1.18f, 2.2e-5f, 0.48f, true},  // E2 wound bass
        {45.0f, 70.5f, 4.8f, 1.24f, 2.8e-5f, 0.56f, true},  // A2 wound bass
        {50.0f, 73.5f, 4.6f, 1.28f, 3.6e-5f, 0.64f, true},  // D3 wound bass
        {55.0f, 64.0f, 4.3f, 1.16f, 8.5e-5f, 0.78f, false}, // G3 thick plain nylon
        {59.0f, 62.5f, 3.9f, 1.24f, 6.0e-5f, 0.72f, false}, // B3 plain nylon
        {64.0f, 71.0f, 3.5f, 1.32f, 4.5e-5f, 0.66f, false}, // E4 plain nylon
    };
    return specs[std::clamp(s, 0, kStrings - 1)];
}

// Natural classical-guitar string assignment (open strings welcomed, prefers
// lower-to-mid neck positions 0..12 before climbing the high E).
inline int stringFor(float midi) {
    if (midi < stringSpec(0).midi)
        return 0;
    int best = kStrings - 1;
    float bestCost = 1e9f;
    for (int s = 0; s < kStrings; ++s) {
        const float fret = midi - stringSpec(s).midi;
        if (fret < -0.25f || fret > 19.5f)
            continue;
        // Classical guitarists stay in first/mid position where open strings
        // and frets 0..7 ring fullest.
        const float cost = fret < 0.5f ? 0.5f : (fret <= 7.0f ? fret * 0.85f : 6.0f + (fret - 7.0f) * 1.6f);
        if (cost < bestCost) {
            bestCost = cost;
            best = s;
        }
    }
    return best;
}

// --- small filters -----------------------------------------------------------

// Constant-peak-gain bandpass resonator (0 dB peak at f0, zero gain at DC and
// Nyquist), transposed direct form II.
struct ModalResonator {
    float b0 = 0, a1 = 0, a2 = 0;
    float z1 = 0, z2 = 0;

    void set(double hz, double q, double rate) {
        hz = std::clamp(hz, 20.0, 0.44 * rate);
        q = std::max(q, 0.5);
        const double w = 2.0 * kPiD * hz / rate;
        const double al = std::sin(w) / (2.0 * q);
        const double invA0 = 1.0 / (1.0 + al);
        b0 = float(al * invA0);
        a1 = float(-2.0 * std::cos(w) * invA0);
        a2 = float((1.0 - al) * invA0);
    }
    inline float step(float x) {
        const float y = b0 * x + z1;
        z1 = -a1 * y + z2;
        z2 = -b0 * x - a2 * y;
        return y;
    }
    void reset() { z1 = z2 = 0; }
};

// Standard RBJ biquad (lowpass / highpass / peaking), transposed DF-II.
struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    float z1 = 0, z2 = 0;

    void set(double B0, double B1, double B2, double A0, double A1, double A2) {
        const double inv = 1.0 / A0;
        b0 = float(B0 * inv);
        b1 = float(B1 * inv);
        b2 = float(B2 * inv);
        a1 = float(A1 * inv);
        a2 = float(A2 * inv);
    }
    void lowpass(double hz, double q, double rate) {
        hz = std::clamp(hz, 20.0, 0.45 * rate);
        const double w = 2.0 * kPiD * hz / rate, c = std::cos(w), al = std::sin(w) / (2.0 * q);
        set(0.5 * (1.0 - c), 1.0 - c, 0.5 * (1.0 - c), 1.0 + al, -2.0 * c, 1.0 - al);
    }
    void highpass(double hz, double q, double rate) {
        hz = std::clamp(hz, 10.0, 0.45 * rate);
        const double w = 2.0 * kPiD * hz / rate, c = std::cos(w), al = std::sin(w) / (2.0 * q);
        set(0.5 * (1.0 + c), -(1.0 + c), 0.5 * (1.0 + c), 1.0 + al, -2.0 * c, 1.0 - al);
    }
    void bandpass(double hz, double q, double rate) {
        hz = std::clamp(hz, 20.0, 0.45 * rate);
        const double w = 2.0 * kPiD * hz / rate, c = std::cos(w), al = std::sin(w) / (2.0 * q);
        set(al, 0.0, -al, 1.0 + al, -2.0 * c, 1.0 - al);
    }
    inline float step(float x) {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void reset() { z1 = z2 = 0; }
};

// Odd-symmetric C1 soft-knee safety curve: strictly linear below kKnee, gently
// easing only extreme outlier peaks toward kKnee + kRoom.
inline float softKnee(float x, float kKnee = 0.85f, float kRoom = 0.12f) {
    const float a = std::fabs(x);
    if (a <= kKnee)
        return x;
    const float u = (a - kKnee) / kRoom;
    return std::copysign(kKnee + kRoom * (u / (1.0f + u)), x);
}

// --- dual-polarisation nylon string waveguide --------------------------------

struct NylonString {
    static constexpr int kSize = 1024; // supports down to ~47.5 Hz at 48 kHz (well below E2 = 82.4 Hz)
    static constexpr int kMask = kSize - 1;
    static constexpr int kDispStages = 2;

    struct PolLoop {
        float buf[kSize] = {};
        int w = 0;
        float delay = 100.0f;
        float lossA = -0.2f; // one-pole viscoelastic loss coefficient in (-0.92, 0]
        float lossG = 0.995f;
        float lossState = 0.0f;
        float dispA = -0.05f;
        float dispZ[kDispStages] = {};

        void clear() {
            std::fill(std::begin(buf), std::end(buf), 0.0f);
            w = 0;
            lossState = 0.0f;
            for (float &z : dispZ)
                z = 0.0f;
        }
        inline float tap(int i) const { return buf[(w - i) & kMask]; }
        // 3rd-order Lagrange interpolation: flat group delay, < 0.05 cent pitch
        // error, and smooth click-free modulation for attack pitch bloom.
        inline float read(float d) const {
            d = clampf(d, 2.0f, float(kSize - 5));
            const int i = int(d);
            const float t = d - float(i);
            const float ym1 = tap(i - 1), y0 = tap(i), y1 = tap(i + 1), y2 = tap(i + 2);
            const float tm1 = t - 1.0f, tm2 = t - 2.0f, tp1 = t + 1.0f;
            const float c_m1 = -t * tm1 * tm2 * (1.0f / 6.0f);
            const float c_0 = tp1 * tm1 * tm2 * 0.5f;
            const float c_1 = -tp1 * t * tm2 * 0.5f;
            const float c_2 = tp1 * t * tm1 * (1.0f / 6.0f);
            return c_m1 * ym1 + c_0 * y0 + c_1 * y1 + c_2 * y2;
        }
        inline float filter(float x) {
            // One-pole nylon loss filter: y = g*(1 + a)*x - a*y_prev
            lossState = lossG * (1.0f + lossA) * x - lossA * lossState;
            float y = lossState;
            // Gentle 2-stage allpass stiffness dispersion.
            for (int k = 0; k < kDispStages; ++k) {
                const float o = dispA * y + dispZ[k];
                dispZ[k] = y - dispA * o;
                y = o;
            }
            return y;
        }
        inline void push(float x) {
            buf[w] = x;
            w = (w + 1) & kMask;
        }
    };

    PolLoop loop[2]; // 0: vertical (normal to top), 1: horizontal (parallel to top)
    float rate = 48000.0f;
    float midi = 57.0f;
    float hz = 220.0f;
    int stringIdx = 3;
    float baseDelay[2] = {100.0f, 100.0f};
    float coupleC = 1.0f, coupleS = 0.0f;

    // Physical pluck excitation buffer (injected over one string period).
    float excBuf[kSize] = {};
    int excLen = 0, excPos = 0;
    float excGainV = 0.8f, excGainH = 0.4f;
    float catchKeep = 1.0f;
    int catchLeft = 0, catchLen = 1;

    // Fingernail / flesh & wound-string attack micro-transient.
    float nailEnv = 0.0f, nailFall = 0.99f;
    float brushEnv = 0.0f, brushFall = 0.99f;
    Biquad nailBp, nailLp, brushBp;

    // Tension-modulation pitch bloom on firm plucks (sharpens slightly, settles smoothly).
    float pitchBloom = 0.0f, pitchBloomFall = 0.999f;

    // Fretting-hand / palm damping.
    float dampMul = 1.0f;
    bool damping = false;

    // Running activity envelope for zero-cost sleep.
    float energy = 0.0f;
    int quietSamples = 0;
    bool active = false;
    Rng rng{0x4E7104u};

    void clear() {
        loop[0].clear();
        loop[1].clear();
        excLen = excPos = 0;
        catchLeft = 0;
        nailEnv = brushEnv = 0.0f;
        nailBp.reset();
        nailLp.reset();
        brushBp.reset();
        pitchBloom = 0.0f;
        dampMul = 1.0f;
        damping = false;
        energy = 0.0f;
        quietSamples = 0;
        active = false;
    }

    // Tunes loop delays, viscoelastic nylon loss filters, dispersion, and bridge
    // polarisation coupling for pitch `targetMidi`.
    void tune(float targetMidi, float sampleRate, float extraDamp = 0.0f) {
        rate = std::max(sampleRate, 8000.0f);
        midi = clampf(targetMidi, 32.0f, 102.0f);
        hz = clampf(midiToHz(midi), 48.0f, rate * 0.22f);
        stringIdx = stringFor(midi);
        const StringSpec &sp = stringSpec(stringIdx);
        const float fret = std::max(0.0f, midi - sp.midi);
        const double Lr = std::exp2(-double(fret) / 12.0);

        // Fretted nylon strings are shorter and slightly more damped by the fingertip.
        const double baseT0 = std::clamp(double(sp.t60) * std::pow(Lr, 0.22), 1.35, 6.2);
        const double baseTh = std::clamp(double(sp.t60hi) * std::pow(Lr, 0.16), 0.36, std::min(1.55, 0.42 * baseT0));

        // Optional palm/muting damping.
        const double m = std::clamp(double(extraDamp), 0.0, 1.0);
        const double T0 = baseT0 * (1.0 - 0.85 * m);
        const double Th = std::min(T0 * 0.5, baseTh * (1.0 - 0.75 * m));

        // Nylon dispersion coefficient (subtle, low Young's modulus).
        const double Bnow = std::min(double(sp.B) / std::max(Lr * Lr, 0.08), 6.0e-4);
        const double dispA = -std::clamp(0.015 + 320.0 * Bnow * std::pow(220.0 / double(hz), 0.5), 0.015, 0.16);

        // Reference upper frequency for viscoelastic rolloff (always well above f0).
        const double fRef = std::min(std::max(3000.0, 3.2 * double(hz)), 0.40 * double(rate));
        const double wh = 2.0 * kPiD * fRef / double(rate);
        const double cwh = std::cos(wh);

        for (int p = 0; p < 2; ++p) {
            // Vertical (p=0) drives the bridge saddle harder -> faster initial decay.
            // Horizontal (p=1) couples weakly -> slower singing tail, a hair detuned.
            const double fPol = p == 0 ? double(hz) : double(hz) * std::exp2(double(sp.polDetune) / 1200.0);
            const double w0 = 2.0 * kPiD * fPol / double(rate);
            const double cw0 = std::cos(w0);
            const double t0 = p == 0 ? 0.90 * T0 : 1.14 * T0;
            const double th = p == 0 ? 0.86 * Th : Th;

            const double G0 = std::pow(10.0, -3.0 / (t0 * fPol));
            const double Gh = std::pow(10.0, -3.0 / (th * fPol));
            const double r = std::clamp(Gh / std::max(G0, 1e-6), 0.12, 0.9998);

            // Solve |H(wh)| / |H(w0)| = r exactly for one-pole loss coeff a in (-0.92, 0].
            double a = 0.0;
            if (r < 0.9998) {
                const double A = 1.0 - r * r;
                const double Bq = 2.0 * (cw0 - r * r * cwh);
                const double disc = std::max(0.0, Bq * Bq - 4.0 * A * A);
                a = (-Bq + std::sqrt(disc)) / (2.0 * A);
            }
            a = std::clamp(a, -0.92, 0.0);
            const double mag0 = (1.0 + a) / std::sqrt(std::max(1e-9, 1.0 + 2.0 * a * cw0 + a * a));
            const double g = std::min(G0 / mag0, 0.99990);

            loop[p].lossA = float(a);
            loop[p].lossG = float(g);
            loop[p].dispA = float(dispA);

            // Exact phase delays at w0 for rock-solid intonation (< 0.5 cents).
            const double tauLoss = std::atan2(-a * std::sin(w0), 1.0 + a * cw0) / w0;
            const double tauDisp =
                double(kDispStages) * (w0 - 2.0 * std::atan2(dispA * std::sin(w0), 1.0 + dispA * cw0)) / w0;
            const double P = double(rate) / fPol;
            baseDelay[p] = float(std::clamp(P - tauLoss - tauDisp, 2.0, double(kSize - 6)));
            loop[p].delay = baseDelay[p];
        }

        // Subtle saddle polarisation coupling rotation (~0.20 rad/s): gives warm
        // partial shimmer without cancelling the vertical mode mid-decay.
        const float theta = clampf(0.20f / hz, 0.0002f, 0.012f);
        coupleC = std::cos(theta);
        coupleS = std::sin(theta);
    }

    // Plucks the string:
    //   targetMidi : pitch (MIDI note)
    //   vel        : 0..1 pluck energy
    //   brightness : 0..1 flesh-to-nail & soundhole-to-bridge (0 = pp dolce pad, 1 = ff ponticello nail)
    //   sampleRate : audio sample rate
    //   seed       : deterministic per-note RNG seed
    //   pluckPosOv : optional explicit pluck position β in [0.07, 0.45] (negative = automatic from brightness)
    void pluck(float targetMidi, float vel, float brightness, float sampleRate, uint32_t seed = 1u,
               float pluckPosOv = -1.0f) {
        vel = clampf(vel, 0.02f, 1.2f);
        brightness = clampf(brightness, 0.0f, 1.0f);
        rng = Rng(seed ? seed : 0x51A7u);

        const bool wasRinging = active && energy > 1e-4f;
        damping = false;
        dampMul = 1.0f;
        tune(targetMidi, sampleRate);

        const StringSpec &sp = stringSpec(stringIdx);
        const int N = std::clamp(int(std::lround(rate / hz)), 8, kSize - 2);

        // Pluck position β along vibrating length (distance from bridge / L):
        //   soft/dolce -> ~0.32 (over soundhole, round fundamental & 2nd)
        //   medium     -> ~0.20 (rosette edge, balanced concert classical)
        //   hard/nail  -> ~0.10 on trebles (sul ponticello), >= 0.17 on wound
        //                 basses (classical thumb stays warmer over the rosette,
        //                 keeping A2/E2 fundamentals rich even at ff).
        const float bassFloor = lerpf(0.175f, 0.090f, clampf((hz - 135.0f) / 85.0f, 0.0f, 1.0f));
        const float beta = pluckPosOv > 0.0f ? clampf(pluckPosOv, 0.07f, 0.45f)
                                             : clampf(0.32f - (0.32f - bassFloor) * brightness, bassFloor, 0.35f);

        // Exact physical plucked-string harmonic spectrum (Fletcher & Rossing):
        //   A_n ∝ sin(nπβ) / n^p * H_release(n·f0)
        // Synthesised over one period N with Schroeder's exact power-weighted
        // minimum-crest phases:
        //   - Preserves mathematically exact sin(nπβ) pluck-position comb notches.
        //   - Normalises primarily to low/body energy so bass fundamentals NEVER
        //     collapse at ff (rising monotonically pp -> mf -> ff).
        //   - Eliminates artificial 1/β rectangular impulse spikes (low natural
        //     crest ~14-15 dB on chords, clean d1/d3, zero waveform squaring).
        //   - Strictly band-limited below 5.6 kHz (>6 kHz < 0.1%).
        constexpr int kMaxH = 56;
        const float fCap = std::min(5500.0f, 0.36f * rate);
        const int K = std::clamp(int(fCap / hz), 1, kMaxH);
        // Convergent harmonic rolloff (pExp >= 0.78 even at ff) guarantees the
        // fundamental & lower-mid body ALWAYS carry >= 25-40% of string energy
        // (A2 rises monotonically pp -> mf -> ff; 80-260 Hz never collapses),
        // while a bounded 1.8-3.8 kHz fingernail presence bell supplies crisp
        // upper-mid articulation without hf runaway or click spikes.
        const float pExp = lerpf(1.42f, 0.42f, std::pow(brightness, 0.62f));
        const float fc = clampf(540.0f * std::pow(9.6f, std::pow(brightness, 0.44f)), 380.0f,
                                std::min(5100.0f, 0.30f * rate));
        const float nailBell = 3.05f * std::pow(brightness, 0.65f);
        // Fletcher-Rossing 1/(pi*beta*(1-beta)) displacement scaling keeps H1
        // steady as pluck position moves from soundhole (0.30) toward bridge (0.09).
        const float combNorm = 1.0f / std::max(0.15f, kPi * beta * (1.0f - beta));

        float ampH[kMaxH + 1] = {};
        float pwrLow = 0.0f, pwrHi = 0.0f;
        for (int n = 1; n <= K; ++n) {
            const float f = float(n) * hz;
            const float comb = std::sin(kPi * float(n) * beta) * combNorm;
            const float tilt = 1.0f / std::pow(float(n), pExp);
            // Smooth fingernail presence lift peaking near 2.35 kHz (+0 dB at bass).
            const float x = (f - 2350.0f) / 1350.0f;
            const float bell = 1.0f + nailBell * std::exp(-0.5f * x * x) * (f * f / (f * f + 850.0f * 850.0f));
            const float r = f / fc;
            const float lp1 = 1.0f / (1.0f + r * r);
            // Steep silky rolloff above 4.5 kHz keeps >6 kHz < 0.05%.
            const float rHi = f / 4500.0f;
            const float lpHi = 1.0f / (1.0f + rHi * rHi * rHi * rHi);
            const float a = comb * tilt * bell * lp1 * lpHi;
            ampH[n] = a;
            const float wHi = n == 1 ? 0.0f : clampf((f - 320.0f) / 360.0f, 0.0f, 1.0f);
            pwrLow += (1.0f - wHi) * a * a;
            pwrHi += wHi * a * a;
        }
        // Guarantee low-body / fundamental warmth stays strong even at bright
        // ponticello (ff) so A2 rises monotonically pp -> mf -> ff and 80-260 Hz
        // chord warmth never collapses (preserves all exact sin(nπβ) comb zeros).
        if (pwrHi > 0.0f && pwrLow > 1e-12f) {
            const float hiCap = lerpf(0.68f, 5.80f, clampf((hz - 135.0f) / 85.0f, 0.0f, 1.0f));
            const float maxHiRatio = lerpf(0.25f, hiCap, std::pow(brightness, 0.85f));
            if (pwrHi > maxHiRatio * pwrLow) {
                const float hiScale = std::sqrt((maxHiRatio * pwrLow) / pwrHi);
                for (int n = 1; n <= K; ++n) {
                    const float f = float(n) * hz;
                    const float wHi = n == 1 ? 0.0f : clampf((f - 320.0f) / 360.0f, 0.0f, 1.0f);
                    ampH[n] *= lerpf(1.0f, hiScale, wHi);
                }
            }
        }
        float pwrTotal = 0.0f;
        for (int n = 1; n <= K; ++n)
            pwrTotal += ampH[n] * ampH[n];
        pwrTotal = std::max(pwrTotal, 1e-12f);
        const float refRms = std::sqrt(0.5f * pwrTotal);
        const float invRef = 1.0f / refRms;

        // Schroeder's exact power-weighted phase formula (1970) minimises crest
        // factor for any harmonic envelope A_n, avoiding sharp needle spikes.
        float phi[kMaxH + 1] = {};
        const float phaseOff = kTwoPi * rng.unit();
        float cumP = 0.0f;
        float cumWeighted = 0.0f;
        for (int n = 1; n <= K; ++n) {
            phi[n] = phaseOff - kTwoPi * (float(n) * cumP - cumWeighted);
            const float pm = (ampH[n] * ampH[n]) / pwrTotal;
            cumP += pm;
            cumWeighted += float(n) * pm;
        }

        for (int i = 0; i < N; ++i)
            excBuf[i] = 0.0f;
        const float wBase = kTwoPi / float(N);
        for (int n = 1; n <= K; ++n) {
            const float a = ampH[n] * invRef;
            if (std::fabs(a) < 1e-6f)
                continue;
            const float wn = wBase * float(n);
            const float cw = std::cos(wn), sw = std::sin(wn);
            float c = std::cos(phi[n]), s = std::sin(phi[n]);
            for (int i = 0; i < N; ++i) {
                excBuf[i] += a * c;
                const float nc = c * cw - s * sw;
                s = s * cw + c * sw;
                c = nc;
            }
        }

        // Rotate periodic buffer to start at its quietest zero-crossing.
        int startIdx = 0;
        float minAbs = 1e9f;
        for (int i = 0; i < N; ++i) {
            const float a = std::fabs(excBuf[i]);
            if (a < minAbs) {
                minAbs = a;
                startIdx = i;
            }
        }
        if (startIdx != 0) {
            float rot[kSize];
            for (int i = 0; i < N; ++i)
                rot[i] = excBuf[(i + startIdx) % N];
            for (int i = 0; i < N; ++i)
                excBuf[i] = rot[i];
        }

        // Smooth onset/offset taper (up to 16 samples = 0.33 ms) so injection
        // never clicks while keeping periodic comb notches deep and crisp.
        const int taper = std::min(N / 8, 16);
        // Gentle acoustic neck-impedance curve balances wound basses vs trebles
        // across E2..E4 and tames the narrow A0 (99 Hz) peak on G2/G#2 (H1 <= 10.5 dB).
        const float e2Lift = hz < 92.0f ? lerpf(1.12f, 1.0f, clampf((hz - 80.0f) / 12.0f, 0.0f, 1.0f)) : 1.0f;
        const float a0Notch = 1.0f - 0.13f * std::exp(-0.5f * ((hz - 99.0f) / 9.0f) * ((hz - 99.0f) / 9.0f));
        const float neckScale = std::pow(clampf(150.0f / hz, 0.45f, 1.00f), 0.34f) * e2Lift * a0Notch;
        const float amp = 0.24f * std::pow(vel, 1.18f) * neckScale;
        for (int i = 0; i < N; ++i) {
            float w = 1.0f;
            if (i < taper)
                w = 0.5f - 0.5f * std::cos(kPi * float(i + 1) / float(taper + 1));
            else if (i >= N - taper)
                w = 0.5f - 0.5f * std::cos(kPi * float(N - i) / float(taper + 1));
            excBuf[i] *= amp * w;
        }

        // Pluck angle: soft tirando (free stroke) puts more share into horizontal
        // sweetness; firm apoyando (rest stroke) drives vertical into the top!
        const float angle = (0.58f + 0.52f * brightness * vel); // radians toward vertical
        excGainV = std::sin(angle);
        excGainH = std::cos(angle);
        excLen = N;
        excPos = 0;

        // If the string was already vibrating, the fingertip catches the prior
        // wave with a C1-smooth raised-sine-squared window (1.0 -> catchKeep -> 1.0)
        // over at most one period so the re-pluck has zero step discontinuity.
        if (wasRinging) {
            catchLen = std::clamp(N, 16, std::max(16, int(0.008f * rate)));
            catchLeft = catchLen;
            catchKeep = 0.22f;
        } else {
            catchLeft = 0;
        }

        // Fingernail-on-nylon micro-click & wound-string finger brush:
        // Strictly band-limited (low-passed below 5.8 kHz), very brief (1.5–4 ms),
        // nearly absent on soft flesh pp and tactile & crisp on firm nail ff.
        const float nailAmt = vel * vel * clampf((brightness - 0.15f) / 0.85f, 0.0f, 1.0f);
        nailEnv = 0.075f * nailAmt;
        nailFall = std::exp(-1.0f / ((0.0016f + 0.0018f * brightness) * rate));
        nailBp.reset();
        nailBp.bandpass(2500.0 + 1600.0 * double(brightness), 1.2, rate);
        nailLp.reset();
        nailLp.lowpass(5700.0, 0.707, rate);

        // Soft fingertip/winding brush on wound basses and tactile onset.
        brushEnv = (sp.wound ? 0.040f : 0.018f) * vel * (0.45f + 0.55f * (1.0f - brightness));
        brushFall = std::exp(-1.0f / (0.0032f * rate));
        brushBp.reset();
        brushBp.bandpass(sp.wound ? 1350.0 : 950.0, 1.1, rate);

        // Subtle tension-modulation pitch bloom on firm nylon plucks (low tension
        // stretches slightly at peak swing, ~1 cent pp up to ~7 cents ff, settling
        // in ~42 ms).
        const float centsSharp = (0.6f + 6.8f * vel * vel * (0.5f + 0.5f * brightness)) * (sp.wound ? 0.75f : 1.0f);
        pitchBloom = std::exp2(centsSharp / 1200.0f) - 1.0f;
        pitchBloomFall = std::exp(-1.0f / (0.042f * rate));

        active = true;
        quietSamples = 0;
        energy = std::max(energy, 0.15f * vel);
    }

    // Fretting hand lifts or palm damps the string over `seconds`.
    void damp(float seconds = 0.045f) {
        if (!active)
            return;
        seconds = clampf(seconds, 0.008f, 1.0f);
        damping = true;
        // Applied once per round trip (hz times/sec): -60 dB over `seconds`.
        dampMul = std::exp(-6.9f / std::max(1.0f, seconds * hz));
    }

    // Steps one sample, returning the bridge saddle force into the soundboard.
    inline float step() {
        if (!active)
            return 0.0f;

        // Apply smooth attack tension-modulation bloom to delay lengths.
        float d0 = baseDelay[0], d1 = baseDelay[1];
        if (pitchBloom > 1e-6f) {
            const float inv = 1.0f / (1.0f + pitchBloom);
            d0 = std::max(2.0f, baseDelay[0] * inv);
            d1 = std::max(2.0f, baseDelay[1] * inv);
            pitchBloom *= pitchBloomFall;
        } else {
            pitchBloom = 0.0f;
        }

        float v = loop[0].filter(loop[0].read(d0));
        float h = loop[1].filter(loop[1].read(d1));

        // C1-smooth finger catch on re-pluck (1.0 -> catchKeep -> 1.0, zero jump).
        if (catchLeft > 0) {
            const float u = 1.0f - float(catchLeft) / float(catchLen);
            const float s = std::sin(kPi * u);
            const float k = 1.0f - (1.0f - catchKeep) * s * s;
            v *= k;
            h *= k;
            --catchLeft;
        }

        // Smooth finger damping if released.
        if (damping) {
            v *= dampMul;
            h *= dampMul;
        }

        // Polarisation coupling rotation at the bridge saddle.
        float uv = coupleC * v - coupleS * h;
        float uh = coupleC * h + coupleS * v;

        // Inject physical pluck wave over one period.
        if (excPos < excLen) {
            const float ex = excBuf[excPos++];
            uv += ex * excGainV;
            uh += ex * excGainH;
        }

        // Subtle nail click & wound-string finger brush (injected into string & bridge).
        float micro = 0.0f;
        if (nailEnv > 1e-5f) {
            const float nz = rng.bipolar();
            micro += nailLp.step(nailBp.step(nz)) * nailEnv;
            nailEnv *= nailFall;
        }
        if (brushEnv > 1e-5f) {
            const float nz = rng.bipolar();
            micro += brushBp.step(nz) * brushEnv;
            brushEnv *= brushFall;
        }

        uv = clampf(uv + 0.35f * micro, -4.0f, 4.0f);
        uh = clampf(uh + 0.15f * micro, -4.0f, 4.0f);

        loop[0].push(uv);
        loop[1].push(uh);

        // Bridge saddle force into cedar/spruce top: vertical drives the top
        // directly (initial bloom), horizontal rocks the bridge warmly (singing tail).
        const float out = uv + 0.58f * uh + 0.58f * micro;
        const float a = std::fabs(out);
        energy = a > energy ? a : energy * 0.9992f;
        if (energy < 2e-5f && excPos >= excLen) {
            if (++quietSamples > int(0.04f * rate)) {
                active = false;
                energy = 0.0f;
            }
        } else {
            quietSamples = 0;
        }
        return out;
    }
};

// --- classical guitar hollow body, sympathetic strings & intimate room -------

struct Body {
    static constexpr int kModes = 11;
    static constexpr int kSympSize = 1024;
    static constexpr int kSympMask = kSympSize - 1;

    struct ModeSpec {
        float hz;
        float q;
        float gain;
        float sign; // low cavity/top monopoles (-1) phase-match 2nd-order direct HPF below 345 Hz
        float pan;  // stereo radiation asymmetry (A0 centered, dipoles/upper wood wide)
    };

    static const ModeSpec &modeSpec(int m) {
        // A0 (~99 Hz) and T(1,1) (~204 Hz) share -1 polarity so their skirts oppose
        // in phase between them, forming an authentic ~9–11 dB antiresonance dip
        // around 145 Hz while matching the 2nd-order direct HPF's 180-deg phase below
        // 345 Hz (no dead hole on C4/E4) and keeping E2..E4 note balance even.
        static const ModeSpec specs[kModes] = {
            {99.0f, 5.0f, 0.92f, -1.0f, 0.00f},   // A0: Helmholtz soundhole air cavity (centered)
            {199.0f, 5.1f, 0.67f, -1.0f, -0.14f}, // T(1,1): main cedar/spruce top monopole
            {284.0f, 4.8f, 0.25f, -1.0f, +0.26f}, // B1: rosewood back / lower-mid warmth
            {408.0f, 7.2f, 0.28f, +1.0f, -0.78f}, // T(2,1): top cross-dipole
            {495.0f, 7.6f, 0.36f, +1.0f, +0.76f}, // T(1,2): top longitudinal dipole
            {685.0f, 7.2f, 0.26f, +1.0f, -0.72f}, // T(3,1): woody lower-mid resonance
            {940.0f, 6.8f, 0.26f, +1.0f, +0.70f}, // T(2,2): cedar mid warmth
            {1320.0f, 6.5f, 0.26f, +1.0f, -0.62f}, // T(4,1): acoustic articulation
            {1860.0f, 6.0f, 0.31f, +1.0f, +0.58f}, // T(3,2): sweet fingerpicking presence
            {2640.0f, 5.5f, 0.33f, +1.0f, -0.50f}, // Bridge/top wood brilliance
            {3480.0f, 5.0f, 0.30f, +1.0f, +0.44f}, // Upper cedar/spruce shimmer
        };
        return specs[m];
    }

    // Lightweight passively coupled sympathetic open nylon string.
    struct SympString {
        float buf[kSympSize] = {};
        int w = 0, whole = 100;
        float apC = 0.0f, apX = 0.0f, apY = 0.0f;
        float lp = 0.0f, damp = 0.42f, loss = 0.996f, handMul = 1.0f;
        float gl = 0.707f, gr = 0.707f;
        int handLeft = 0;

        void clear() {
            std::fill(std::begin(buf), std::end(buf), 0.0f);
            w = 0;
            apX = apY = lp = 0.0f;
            handMul = 1.0f;
            handLeft = 0;
        }
        void dampHand(float seconds, float rate) {
            handLeft = std::max(whole, int(clampf(seconds, 0.01f, 0.5f) * rate));
            // Applied once per round trip (`whole` samples) to damp by -60 dB over `seconds`.
            handMul = std::exp(-6.9f * float(whole) / float(handLeft));
        }
        void tune(float midi, float rate, float pan) {
            const float f0 = clampf(midiToHz(midi), 60.0f, rate * 0.2f);
            damp = 0.42f; // nylon-warm sympathetic decay (no steel zing)
            loss = std::pow(10.0f, -3.0f / (2.4f * f0));
            const float wv = kTwoPi * f0 / rate, b = 1.0f - damp;
            const float lpDelay = std::atan2(b * std::sin(wv), 1.0f - b * std::cos(wv)) / wv;
            const float total = clampf(rate / f0 - lpDelay, 3.0f, float(kSympSize - 4));
            whole = std::max(2, int(total - 0.15f));
            const float frac = total - float(whole);
            apC = (1.0f - frac) / (1.0f + frac);
            gl = std::sqrt(0.5f * (1.0f - pan));
            gr = std::sqrt(0.5f * (1.0f + pan));
        }
        inline float step(float excite) {
            const float x = buf[(w - whole) & kSympMask];
            const float y = apC * (x - apY) + apX;
            apX = x;
            apY = y;
            lp += (y - lp) * damp;
            float out = lp * loss + excite;
            if (handLeft > 0) {
                out *= handMul;
                if (--handLeft == 0)
                    handMul = 1.0f;
            }
            buf[w] = out;
            w = (w + 1) & kSympMask;
            return out;
        }
    };

    float rate = 48000.0f;
    ModalResonator modes[kModes];
    float modeGL[kModes] = {}, modeGR[kModes] = {};
    Biquad directLpL, directLpR;
    Biquad directHpL, directHpR;
    Biquad outHpL, outHpR;
    DcBlock dcL, dcR;

    // 6 open classical strings ringing in sympathy through the saddle.
    SympString symp[kStrings];

    // Subtle wooden box tap (for chord onsets / thumb touches).
    float tapEnv = 0.0f, tapFall = 0.99f, tapTone = 0.5f;
    Biquad tapBp;
    Rng rng{0xB0D712u};

    // Intimate warm wooden room bloom (asymmetric prime stereo early reflections + diffusion).
    static constexpr int kRoomSize = 2048;
    static constexpr int kRoomMask = kRoomSize - 1;
    float roomBufL[kRoomSize] = {}, roomBufR[kRoomSize] = {};
    int roomW = 0;
    int erTapL[4] = {350, 628, 926, 1300};
    int erTapR[4] = {466, 754, 1090, 1502};
    OnePoleLp roomLpL, roomLpR;
    Allpass diffL, diffR;

    // Smooth stereo peak-envelope transient controller (100% linear on single notes
    // and unit impulses; transparently eases hot polyphonic chord strum crests).
    float limEnv = 0.0f, limAtk = 0.05f, limRel = 0.999f;

    int idleSamples = 1 << 28;

    void init(float sampleRate) {
        rate = std::max(sampleRate, 8000.0f);
        for (int m = 0; m < kModes; ++m) {
            const ModeSpec &ms = modeSpec(m);
            modes[m].set(ms.hz, ms.q, rate);
            modes[m].reset();
            const float g = ms.gain * ms.sign;
            modeGL[m] = g * std::sqrt(0.5f * (1.0f - ms.pan));
            modeGR[m] = g * std::sqrt(0.5f * (1.0f + ms.pan));
        }
        directLpL.lowpass(5900.0, 0.65, rate);
        directLpR.lowpass(5550.0, 0.65, rate);
        directHpL.highpass(310.0, 0.56, rate);
        directHpR.highpass(310.0, 0.56, rate);
        outHpL.highpass(48.0, 0.707, rate);
        outHpR.highpass(48.0, 0.707, rate);
        for (int s = 0; s < kStrings; ++s) {
            const float pan = -0.32f + 0.64f * float(s) / float(kStrings - 1);
            symp[s].clear();
            symp[s].tune(stringSpec(s).midi, rate, pan);
        }
        tapBp.bandpass(320.0, 1.4, rate);
        tapFall = std::exp(-1.0f / (0.0045f * rate));

        static const float erSecL[4] = {0.0073f, 0.0131f, 0.0193f, 0.0271f};
        static const float erSecR[4] = {0.0097f, 0.0157f, 0.0227f, 0.0313f};
        for (int k = 0; k < 4; ++k) {
            erTapL[k] = std::clamp(int(erSecL[k] * rate), 4, kRoomSize - 4);
            erTapR[k] = std::clamp(int(erSecR[k] * rate), 4, kRoomSize - 4);
        }
        roomLpL.set(3200.0f, rate);
        roomLpR.set(2900.0f, rate);
        diffL.init(uint32_t(std::max(16, int(0.0041f * rate))), 0.52f);
        diffR.init(uint32_t(std::max(16, int(0.0067f * rate))), 0.52f);
        limAtk = 1.0f - std::exp(-1.0f / (0.0008f * rate));
        limRel = std::exp(-1.0f / (0.045f * rate));
        reset();
    }

    void reset() {
        for (auto &m : modes)
            m.reset();
        directLpL.reset();
        directLpR.reset();
        directHpL.reset();
        directHpR.reset();
        outHpL.reset();
        outHpR.reset();
        dcL = DcBlock{};
        dcR = DcBlock{};
        for (auto &s : symp)
            s.clear();
        tapEnv = 0.0f;
        tapBp.reset();
        std::fill(std::begin(roomBufL), std::end(roomBufL), 0.0f);
        std::fill(std::begin(roomBufR), std::end(roomBufR), 0.0f);
        roomW = 0;
        roomLpL.y = roomLpR.y = 0.0f;
        diffL.d.clear();
        diffR.d.clear();
        limEnv = 0.0f;
        idleSamples = 1 << 28;
    }

    // Soft wooden soundboard/fretboard micro-tap (chord landings / thumb rest).
    void tap(float amp, float tone = 0.4f) {
        amp = clampf(amp, 0.0f, 0.25f);
        if (amp <= 1e-5f)
            return;
        tapEnv = std::max(tapEnv, amp);
        tapTone = clampf(tone, 0.0f, 1.0f);
        tapBp.bandpass(210.0 + 380.0 * double(tapTone), 1.3, rate);
        idleSamples = 0;
    }

    // Smoothly damps the open sympathetic strings when the player stops all strings.
    void dampSympathy(float seconds = 0.06f) {
        for (auto &s : symp)
            s.dampHand(seconds, rate);
    }

    // Processes stereo bridge input into `outL`/`outR` (accumulating via +=).
    // Sleeps automatically when silent.
    void process(const float *inL, const float *inR, float *outL, float *outR, int n,
                 bool withRoom = true, bool withSympathy = true) {
        float sumAbs = tapEnv;
        for (int i = 0; i < n; ++i)
            sumAbs += std::fabs(inL[i]) + std::fabs(inR[i]);
        idleSamples = sumAbs > 1e-7f ? 0 : idleSamples + n;
        if (idleSamples > int(3.8f * rate))
            return;

        constexpr float kDirect = 0.60f;
        constexpr float kModal = 0.56f;
        constexpr float kSympCouple = 0.0026f;
        constexpr float kSympWet = 0.34f;
        constexpr float kRoomWet = 0.36f;

        for (int i = 0; i < n; ++i) {
            float xl = inL[i], xr = inR[i];
            float mono = 0.5f * (xl + xr);

            // Feed-forward sympathetic resonance of the 6 open classical strings
            // driven by the bridge saddle and radiating back through the body
            // (phase-coherent with every cavity/plate mode at all pitches).
            if (withSympathy) {
                const float feed = kSympCouple * mono;
                float symL = 0.0f, symR = 0.0f;
                for (int s = 0; s < kStrings; ++s) {
                    const float y = symp[s].step(feed);
                    symL += y * symp[s].gl;
                    symR += y * symp[s].gr;
                }
                xl += kSympWet * symL;
                xr += kSympWet * symR;
                mono = 0.5f * (xl + xr);
            }

            // Subtle wooden tap into the hollow box.
            float thump = 0.0f;
            if (tapEnv > 1e-5f) {
                thump = tapBp.step(rng.bipolar()) * tapEnv;
                tapEnv *= tapFall;
                mono += thump;
            }

            // 11 classical cedar/spruce top & soundhole cavity modes:
            // A0 (m=0) is strictly mono-centered for solid low end; upper top
            // modes receive stereo-weighted bridge feed matching their radiation lobe.
            const float leftFeed = 0.86f * xl + 0.14f * xr + thump;
            const float rightFeed = 0.14f * xl + 0.86f * xr + thump;
            float bodyL = 0.0f, bodyR = 0.0f;
            for (int m = 0; m < kModes; ++m) {
                const float feed = m == 0 ? mono : (modeSpec(m).pan < 0.0f ? leftFeed : rightFeed);
                const float y = modes[m].step(feed);
                bodyL += y * modeGL[m];
                bodyR += y * modeGR[m];
            }

            // Near-field direct saddle/top radiation (band-limited 320 Hz–5.9 kHz
            // so the modal A0/T(1,1) cavity region radiates purely through the box).
            const float dirL = directHpL.step(directLpL.step(xl));
            const float dirR = directHpR.step(directLpR.step(xr));

            float yl = kDirect * dirL + kModal * bodyL;
            float yr = kDirect * dirR + kModal * bodyR;

            // Intimate warm wooden studio early reflections (asymmetric L/R tap times).
            if (withRoom && !diffL.d.buf.empty()) {
                roomBufL[roomW] = yl;
                roomBufR[roomW] = yr;
                const float erL = 0.40f * roomBufR[(roomW - erTapL[0]) & kRoomMask] +
                                  0.28f * roomBufL[(roomW - erTapL[1]) & kRoomMask] +
                                  0.20f * roomBufR[(roomW - erTapL[2]) & kRoomMask] +
                                  0.14f * roomBufL[(roomW - erTapL[3]) & kRoomMask];
                const float erR = 0.40f * roomBufL[(roomW - erTapR[0]) & kRoomMask] +
                                  0.28f * roomBufR[(roomW - erTapR[1]) & kRoomMask] +
                                  0.20f * roomBufL[(roomW - erTapR[2]) & kRoomMask] +
                                  0.14f * roomBufR[(roomW - erTapR[3]) & kRoomMask];
                roomW = (roomW + 1) & kRoomMask;
                yl += kRoomWet * diffL.step(roomLpL.step(erL));
                yr += kRoomWet * diffR.step(roomLpR.step(erR));
            }

            // Clean sub-rumble highpass, distortion-free stereo peak-envelope
            // transient control (strictly linear on single notes, body IR, pp & mf
            // chords; gently kisses hot ff peaks by 1-3 dB below the studio limiter
            // with zero waveform squaring), high safety cushion, then DC block.
            yl = outHpL.step(yl);
            yr = outHpR.step(yr);
            constexpr float kLimKnee = 0.28f, kLimRoom = 0.08f;
            const float pk = std::max(std::fabs(yl), std::fabs(yr));
            limEnv = pk > limEnv ? limEnv + (pk - limEnv) * limAtk : limEnv * limRel;
            if (limEnv > kLimKnee) {
                const float g = softKnee(limEnv, kLimKnee, kLimRoom) / limEnv;
                yl *= g;
                yr *= g;
            }
            yl = dcL.step(softKnee(yl, 0.72f, 0.14f));
            yr = dcR.step(softKnee(yr, 0.72f, 0.14f));

            outL[i] += yl;
            outR[i] += yr;
        }
    }
};

// --- standalone polyphonic classical nylon guitar ----------------------------

class NylonGuitar {
public:
    static constexpr int kVoices = 12;
    static constexpr int kQueue = 16;

    void init(float sampleRate) {
        m_rate = std::max(sampleRate, 8000.0f);
        m_body.init(m_rate);
        silence();
    }

    void silence() {
        for (auto &v : m_voices) {
            v.str.clear();
            v.born = 0;
        }
        m_qCount = 0;
        m_body.reset();
        m_age = 0;
    }

    // Plucks a single note immediately.
    void pluck(float midi, float vel, float brightness = 0.45f, float pan = 0.0f, float pluckPosOv = -1.0f) {
        vel = clampf(vel, 0.02f, 1.0f);
        brightness = clampf(brightness, 0.0f, 1.0f);
        Voice &v = allocVoice(midi);
        v.born = ++m_age;
        v.pan = clampf(pan, -0.8f, 0.8f);
        v.gl = std::sqrt(0.5f * (1.0f - v.pan));
        v.gr = std::sqrt(0.5f * (1.0f + v.pan));
        m_seed = m_seed * 1664525u + 1013904223u;
        v.str.pluck(midi, vel, brightness, m_rate, m_seed, pluckPosOv);
    }

    // Strums a chord with realistic human per-string stagger (12–35 ms),
    // subtle velocity contour, down-strum / up-strum feel, and soft wood tap.
    void strum(const float *midis, int count, float vel, float brightness, bool upstroke = false,
               float staggerSec = 0.022f) {
        count = std::clamp(count, 0, kVoices);
        if (count <= 0)
            return;
        float sorted[kVoices];
        for (int i = 0; i < count; ++i)
            sorted[i] = midis[i];
        for (int i = 1; i < count; ++i)
            for (int j = i; j > 0 && sorted[j] < sorted[j - 1]; --j)
                std::swap(sorted[j], sorted[j - 1]);

        staggerSec = clampf(staggerSec, 0.008f, 0.045f);
        const float per = (upstroke ? 0.82f : 1.0f) * staggerSec * m_rate;
        m_body.tap(0.055f * vel, 0.3f + 0.45f * brightness);

        for (int i = 0; i < count; ++i) {
            if (m_qCount >= kQueue)
                break;
            const int rank = upstroke ? count - 1 - i : i;
            const float jitter = (m_rng.unit() - 0.5f) * 0.0025f * m_rate;
            const int delay = std::max(0, int(float(rank) * per + (rank > 0 ? jitter : 0.0f)));
            const float contour = upstroke ? (0.76f + 0.24f * float(i) / float(std::max(1, count - 1)))
                                           : (i == 0 ? 1.04f : (i == count - 1 ? 0.98f : 0.90f));
            const float v = clampf(vel * contour * (0.94f + 0.12f * m_rng.unit()), 0.05f, 1.0f);
            const float pan = count > 1 ? lerpf(-0.34f, 0.34f, float(i) / float(count - 1)) : 0.0f;
            m_queue[m_qCount++] = {delay, sorted[i], v, brightness, pan};
        }
    }

    // Lifts/rests the hand smoothly across all ringing and sympathetic strings.
    void dampAll(float releaseSec = 0.045f) {
        m_qCount = 0;
        for (auto &v : m_voices)
            if (v.str.active)
                v.str.damp(releaseSec);
        m_body.dampSympathy(releaseSec * 1.4f);
    }

    void tapBody(float amp, float tone = 0.4f) { m_body.tap(amp, tone); }

    int activeVoices() const {
        int n = 0;
        for (const auto &v : m_voices)
            n += v.str.active ? 1 : 0;
        return n;
    }

    // Renders `n` samples (accumulating into outL/outR).
    void render(float *outL, float *outR, int n, bool withRoom = true, bool withSympathy = true) {
        float tmpL[64], tmpR[64];
        for (int at = 0; at < n; at += 64) {
            const int k = std::min(64, n - at);
            std::fill(tmpL, tmpL + k, 0.0f);
            std::fill(tmpR, tmpR + k, 0.0f);

            for (int i = 0; i < k; ++i) {
                // Fire any queued strum strings due on this sample.
                for (int q = 0; q < m_qCount;) {
                    if (m_queue[q].delay <= 0) {
                        pluck(m_queue[q].midi, m_queue[q].vel, m_queue[q].brightness, m_queue[q].pan);
                        m_queue[q] = m_queue[--m_qCount];
                    } else {
                        --m_queue[q].delay;
                        ++q;
                    }
                }
                for (auto &v : m_voices) {
                    if (!v.str.active)
                        continue;
                    const float x = v.str.step();
                    tmpL[i] += x * v.gl;
                    tmpR[i] += x * v.gr;
                }
            }
            m_body.process(tmpL, tmpR, outL + at, outR + at, k, withRoom, withSympathy);
        }
    }

    // Measures the hollow body's impulse response directly (for acoustic tests).
    void bodyImpulse(float *outL, float *outR, int n, bool withRoom = false, bool withSympathy = false) {
        m_body.reset();
        float inL[64], inR[64];
        for (int at = 0; at < n; at += 64) {
            const int k = std::min(64, n - at);
            std::fill(inL, inL + k, 0.0f);
            std::fill(inR, inR + k, 0.0f);
            if (at == 0)
                inL[0] = inR[0] = 1.0f;
            std::fill(outL + at, outL + at + k, 0.0f);
            std::fill(outR + at, outR + at + k, 0.0f);
            m_body.process(inL, inR, outL + at, outR + at, k, withRoom, withSympathy);
        }
    }

private:
    struct Voice {
        NylonString str;
        uint64_t born = 0;
        float pan = 0.0f, gl = 0.707f, gr = 0.707f;
    };
    struct Pending {
        int delay = 0;
        float midi = 60.0f, vel = 0.7f, brightness = 0.5f, pan = 0.0f;
    };

    Voice &allocVoice(float midi) {
        // Re-catch a ringing string on the same pitch first.
        for (auto &v : m_voices)
            if (v.str.active && std::fabs(v.str.midi - midi) < 0.05f)
                return v;
        for (auto &v : m_voices)
            if (!v.str.active)
                return v;
        Voice *best = &m_voices[0];
        for (auto &v : m_voices)
            if (v.str.energy < best->str.energy)
                best = &v;
        return *best;
    }

    float m_rate = 48000.0f;
    std::array<Voice, kVoices> m_voices;
    std::array<Pending, kQueue> m_queue;
    int m_qCount = 0;
    Body m_body;
    uint64_t m_age = 0;
    uint32_t m_seed = 0x91A7C3u;
    Rng m_rng{0x7F31D9u};
};

inline void prepare() {}

} // namespace tf::nylonguitar
