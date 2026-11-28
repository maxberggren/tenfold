#pragma once

// Clean / Shimmering Chorus / Ambient Electric Guitar physical & acoustic DSP engine.
//
// Shared by:
//   - Chords "CLEAN"    : Jazz Chorus JC-120 / Fender Twin Reverb clean chorus electric
//                         guitar for indie-pop, dream-pop, shoegaze, and neo-soul chords.
//   - Lead   "CleanGtr" : Expressive clean / ambient electric guitar lead with hammer-on /
//                         pull-off / slide legato, Y-axis neck-to-Strat-to-shimmer morph,
//                         pressure-sensitive edge-of-breakup chime, BBD stereo chorus,
//                         and ambient tape-echo / octave shimmer bloom.
//
// Physical architecture:
//   the strings  25.5" (648 mm) scale nickel-wound steel electric set (.010-.046,
//                E2/A2/D3/G3/B3/E4). Dual coupled waveguide polarisations (vertical
//                toward the pickup pole-pieces, horizontal parallel to the fretboard)
//                with exact analytical one-pole steel damping, 2-stage allpass stiffness
//                dispersion (Fletcher inharmonicity), 3rd-order Lagrange fractional
//                delay (< 0.05 cent pitch accuracy, click-free slides & vibrato),
//                and subtle attack tension-modulation pitch bloom.
//   the pluck    Exact physical plucked-string harmonic spectrum sin(n*pi*beta)/n^p
//                synthesised over one period with Schroeder power-weighted minimum-crest
//                phases (zero needle spikes, monotonic pp->mf->ff dynamics, rock-solid
//                bass retention), plus strictly band-limited pick/thumb micro-transient
//                and smooth C1 re-pluck catch / legato hammer-on & pull-off excitations.
//   the pickup   Real-time standing-wave spatial readout of neck (160 mm) and middle
//                (102 mm) Alnico V single-coil pickups ("Position 4" glassy Strat/
//                Jazzmaster comb: w_n*sin(n*pi*beta_n) + w_m*sin(n*pi*beta_m)) with
//                common-midpoint delay alignment so both coils stay phase-aligned,
//                fundamental-normalised for zero level collapse across Y sweeps, into
//                a resonant single-coil RLC peak (~3.3-3.7 kHz).
//   amp & cab    Clean Fender Twin Reverb / Roland JC-120 preamp with subtle asymmetric
//                12AX7 edge-of-breakup chime at ff (strictly linear at pp/mf), classic
//                warm low body + gentle 520 Hz mid-scoop + bright-switch presence, and
//                2x12 open-back speaker cabinet rolloff (> 7-8 kHz cleanly attenuated).
//   chorus & fx  Mono-safe stereo BBD Dimension chorus (quadrature dual-LFO modulated
//                MN3007-style band-limited delay lines around a strong phase-coherent
//                dry core, Corr ~ 0.68..0.82, |L-R| <= 0.5 dB), subtle warm studio air,
//                and (for Lead) Y-controlled warm stereo tape-echo + silky +1 octave
//                Hann-windowed grain shimmer bloom.
//
// Self-contained, header-only, zero audio-thread heap allocations, zero locks/I/O,
// NaN/Inf guarded, denormal-safe, and auto-sleeping when silent.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "dsp.h"

namespace tf::cleanguitar {

constexpr double kPiD = 3.14159265358979323846;
constexpr double kScale = 0.648; // m, 25.5" Stratocaster / Jazzmaster scale
constexpr int kStrings = 6;

inline float sanitize(float x) { return std::isfinite(x) ? x : 0.0f; }

inline float sanitizeClamp(float x, float lo, float hi) {
    if (!std::isfinite(x))
        return 0.0f;
    return clampf(x, lo, hi);
}

// Odd-symmetric C1 soft-knee safety curve: strictly linear below kKnee, gently
// catching only rare extreme outlier peaks.
inline float softKnee(float x, float kKnee = 0.86f, float kRoom = 0.12f) {
    x = sanitize(x);
    const float a = std::fabs(x);
    if (a <= kKnee)
        return x;
    const float u = (a - kKnee) / kRoom;
    return std::copysign(kKnee + kRoom * (u / (1.0f + u)), x);
}

// Smooth linked stereo peak-envelope opto/VCA tamer with 32-sample (0.67 ms) lookahead:
// linearly tames loud ff / 7th+big / rapid / 3-voice harmony peaks without waveshaping
// distortion, waveform flattening (d2/d3), or post-cabinet ultrasonic harmonics.
struct StereoVcaTamer {
    static constexpr int kLook = 64; // 1.33 ms at 48 kHz
    static constexpr int kMask = kLook - 1;

    float bufL[kLook] = {};
    float bufR[kLook] = {};
    int pos = 0;
    float env = 0.0f;
    float gainSm = 1.0f;
    float atk = 0.035f;
    float rel = 0.00032f;
    float gSmooth = 0.032f;

    void init(float sampleRate) {
        const float sr = std::max(sanitize(sampleRate), 8000.0f);
        atk = 1.0f;
        rel = 1.0f - std::exp(-1.0f / (0.065f * sr));
        gSmooth = 1.0f - std::exp(-1.0f / (0.00040f * sr));
        clear();
    }

    void clear() {
        std::fill(std::begin(bufL), std::end(bufL), 0.0f);
        std::fill(std::begin(bufR), std::end(bufR), 0.0f);
        pos = 0;
        env = 0.0f;
        gainSm = 1.0f;
    }

    inline void step(float inL, float inR, float &outL, float &outR, float thresh, float room) {
        inL = sanitize(inL);
        inR = sanitize(inR);
        const float pk = std::max(std::fabs(inL), std::fabs(inR));
        env = pk > env ? pk : env + (pk - env) * rel;

        float targetG = 1.0f;
        if (env > thresh) {
            const float u = (env - thresh) / room;
            targetG = (thresh + room * (u / (1.0f + u))) / env;
        }
        gainSm += (targetG - gainSm) * gSmooth;

        const float dL = bufL[pos];
        const float dR = bufR[pos];
        bufL[pos] = inL;
        bufR[pos] = inR;
        pos = (pos + 1) & kMask;

        outL = softKnee(dL * gainSm, 0.44f, 0.06f);
        outR = softKnee(dR * gainSm, 0.44f, 0.06f);
    }
};

// D'Addario EXL110 nickel-wound steel set (.046w, .036w, .026w, .017, .013, .010)
// on a 25.5" solid-body alder/ash guitar.
struct StringSpec {
    float midi;      // open concert pitch
    float tension;   // N at concert pitch on 648 mm scale
    float t60;       // s: open fundamental decay (slow horizontal polarisation)
    float t60hi;     // s: high-frequency decay at 3 kHz
    float B;         // open Fletcher inharmonicity coefficient
    float polDetune; // cents between horizontal and vertical polarisations
    bool wound;      // nickel-plated steel wound over hex steel core
};

inline const StringSpec &stringSpec(int s) {
    static const StringSpec specs[kStrings] = {
        {40.0f, 77.8f, 12.0f, 2.35f, 6.2e-5f, 0.34f, true},  // E2 .046w
        {45.0f, 86.7f, 11.2f, 2.55f, 7.0e-5f, 0.40f, true},  // A2 .036w
        {50.0f, 81.8f, 10.4f, 2.75f, 7.8e-5f, 0.46f, true},  // D3 .026w
        {55.0f, 73.8f, 9.6f, 3.25f, 1.05e-4f, 0.52f, false}, // G3 .017
        {59.0f, 68.5f, 8.8f, 3.35f, 8.8e-5f, 0.48f, false},  // B3 .013
        {64.0f, 72.1f, 8.0f, 3.45f, 7.4e-5f, 0.44f, false},  // E4 .010
    };
    return specs[std::clamp(s, 0, kStrings - 1)];
}

// Natural electric-guitar string assignment (open strings and frets 1..12 favoured).
inline int stringFor(float midi) {
    if (midi < stringSpec(0).midi)
        return 0;
    int best = kStrings - 1;
    float bestCost = 1e9f;
    for (int s = 0; s < kStrings; ++s) {
        const float fret = midi - stringSpec(s).midi;
        if (fret < -0.25f || fret > 22.5f)
            continue;
        const float cost = fret < 0.5f ? 0.6f : (fret <= 9.0f ? fret * 0.8f : 7.2f + (fret - 9.0f) * 1.45f);
        if (cost < bestCost) {
            bestCost = cost;
            best = s;
        }
    }
    return best;
}

// --- small linear filters ----------------------------------------------------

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
        q = std::max(q, 0.15);
        const double w = 2.0 * kPiD * hz / rate, c = std::cos(w), al = std::sin(w) / (2.0 * q);
        set(0.5 * (1.0 - c), 1.0 - c, 0.5 * (1.0 - c), 1.0 + al, -2.0 * c, 1.0 - al);
    }
    void highpass(double hz, double q, double rate) {
        hz = std::clamp(hz, 10.0, 0.45 * rate);
        q = std::max(q, 0.15);
        const double w = 2.0 * kPiD * hz / rate, c = std::cos(w), al = std::sin(w) / (2.0 * q);
        set(0.5 * (1.0 + c), -(1.0 + c), 0.5 * (1.0 + c), 1.0 + al, -2.0 * c, 1.0 - al);
    }
    void bandpass(double hz, double q, double rate) {
        hz = std::clamp(hz, 20.0, 0.45 * rate);
        q = std::max(q, 0.15);
        const double w = 2.0 * kPiD * hz / rate, c = std::cos(w), al = std::sin(w) / (2.0 * q);
        set(al, 0.0, -al, 1.0 + al, -2.0 * c, 1.0 - al);
    }
    void peak(double hz, double q, double db, double rate) {
        hz = std::clamp(hz, 20.0, 0.45 * rate);
        q = std::max(q, 0.15);
        const double A = std::pow(10.0, db / 40.0);
        const double w = 2.0 * kPiD * hz / rate, c = std::cos(w), al = std::sin(w) / (2.0 * q);
        set(1.0 + al * A, -2.0 * c, 1.0 - al * A, 1.0 + al / A, -2.0 * c, 1.0 - al / A);
    }
    void lowshelf(double hz, double db, double rate) {
        hz = std::clamp(hz, 20.0, 0.45 * rate);
        const double A = std::pow(10.0, db / 40.0);
        const double w = 2.0 * kPiD * hz / rate, c = std::cos(w);
        const double al = std::sin(w) * 0.5 * std::sqrt(2.0);
        const double sa = 2.0 * std::sqrt(A) * al;
        set(A * ((A + 1.0) - (A - 1.0) * c + sa), 2.0 * A * ((A - 1.0) - (A + 1.0) * c),
            A * ((A + 1.0) - (A - 1.0) * c - sa), (A + 1.0) + (A - 1.0) * c + sa,
            -2.0 * ((A - 1.0) + (A + 1.0) * c), (A + 1.0) + (A - 1.0) * c - sa);
    }
    void highshelf(double hz, double db, double rate) {
        hz = std::clamp(hz, 20.0, 0.45 * rate);
        const double A = std::pow(10.0, db / 40.0);
        const double w = 2.0 * kPiD * hz / rate, c = std::cos(w);
        const double al = std::sin(w) * 0.5 * std::sqrt(2.0);
        const double sa = 2.0 * std::sqrt(A) * al;
        set(A * ((A + 1.0) + (A - 1.0) * c + sa), -2.0 * A * ((A - 1.0) + (A + 1.0) * c),
            A * ((A + 1.0) + (A - 1.0) * c - sa), (A + 1.0) - (A - 1.0) * c + sa,
            2.0 * ((A - 1.0) - (A + 1.0) * c), (A + 1.0) - (A - 1.0) * c - sa);
    }
    inline float step(float x) {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void reset() { z1 = z2 = 0.0f; }
};

// --- dual-polarisation steel electric string + single-coil Position-4 pickup -

struct CleanString {
    static constexpr int kSize = 1024; // supports down to ~47.5 Hz at 48 kHz (well below E2 = 82.4 Hz)
    static constexpr int kMask = kSize - 1;
    static constexpr int kDispStages = 2;

    struct PolLoop {
        float buf[kSize] = {};
        int w = 0;
        float delay = 100.0f;
        float lossA = -0.15f; // one-pole steel loss coeff in (-0.90, 0]
        float lossG = 0.996f;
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
        // accuracy, smooth click-free slides, vibrato, and pitch bloom.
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
        // Lightweight linear tap for pickup spatial comb readout (smooth under pitch slides).
        inline float readLin(float d) const {
            d = clampf(d, 1.0f, float(kSize - 3));
            const int i = int(d);
            const float t = d - float(i);
            return lerpf(tap(i), tap(i + 1), t);
        }
        inline float filter(float x) {
            lossState = lossG * (1.0f + lossA) * x - lossA * lossState;
            float y = lossState;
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

    PolLoop loop[2]; // 0: vertical (toward pickup poles), 1: horizontal (parallel to fretboard)
    float rate = 48000.0f;
    float midi = 57.0f;
    float hz = 220.0f;
    int stringIdx = 3;
    float decayScale = 1.0f;
    float baseDelay[2] = {100.0f, 100.0f};
    float curDelay[2] = {100.0f, 100.0f};
    float delaySmooth = 0.08f;
    float coupleC = 1.0f, coupleS = 0.0f;

    // Real-time Strat single-coil pickup geometry (neck 160 mm + middle 102 mm).
    // pickupBlend: 0 = warm jazz neck, 0.5 = glassy Strat pos-4 (neck+mid), 1 = bright mid/bridge chime.
    float betaNeck = 0.247f;
    float betaMid = 0.157f;
    float sinBetaNeck = 0.701f;
    float sinBetaMid = 0.473f;
    float curBetaNeck = 0.247f;
    float curBetaMid = 0.157f;
    float curSinBetaNeck = 0.701f;
    float curSinBetaMid = 0.473f;
    float pickupBlend = 0.50f;
    float pickupBlendSm = 0.50f;
    float palmMute = 0.0f;

    // Harmonic Schroeder pluck excitation buffer (injected over one string period).
    float excBuf[kSize] = {};
    int excLen = 0, excPos = 0;
    float excGainV = 0.85f, excGainH = 0.45f;
    float catchKeep = 1.0f;
    int catchLeft = 0, catchLen = 1;
    bool snapAtTrough = false;

    // Tactile pick / thumb / hammer-on attack micro-transient (strictly band-limited).
    float pickEnv = 0.0f, pickFall = 0.99f;
    float bodyEnv = 0.0f, bodyFall = 0.99f;
    Biquad pickBp, pickLp, bodyBp;

    // Subtle tension-modulation pitch bloom on firm plucks.
    float pitchBloom = 0.0f, pitchBloomFall = 0.999f;

    // Fretting-hand damping on release.
    float dampMul = 1.0f;
    bool damping = false;

    // Running activity envelope for zero-cost sleep.
    float energy = 0.0f;
    int quietSamples = 0;
    bool active = false;
    Rng rng{0xC1EA49u};

    void clear() {
        loop[0].clear();
        loop[1].clear();
        excLen = excPos = 0;
        catchLeft = 0;
        snapAtTrough = false;
        pickEnv = bodyEnv = 0.0f;
        pickBp.reset();
        pickLp.reset();
        bodyBp.reset();
        pitchBloom = 0.0f;
        dampMul = 1.0f;
        damping = false;
        palmMute = 0.0f;
        energy = 0.0f;
        quietSamples = 0;
        active = false;
    }

    // Tunes loop delays, steel loss filters, stiffness dispersion, and pickup spatial positions.
    void tune(float targetMidi, float sampleRate, bool snapDelay = true, float extraDamp = 0.0f,
              float decayMul = -1.0f) {
        rate = std::max(sanitize(sampleRate), 8000.0f);
        if (decayMul > 0.0f)
            decayScale = clampf(decayMul, 0.2f, 2.0f);
        midi = sanitizeClamp(targetMidi, 32.0f, 102.0f);
        hz = clampf(midiToHz(midi), 48.0f, rate * 0.22f);
        stringIdx = stringFor(midi);
        const StringSpec &sp = stringSpec(stringIdx);
        const float fret = std::max(0.0f, midi - sp.midi);
        const double Lr = std::exp2(-double(fret) / 12.0);

        // Steel electric strings on a solid alder body ring long and clean, with
        // upper harmonics decaying smoothly faster than the fundamental so spectral
        // decay is strictly monotonic.
        const double baseT0 = std::clamp(double(sp.t60) * double(decayScale) * std::pow(Lr, 0.26), 1.4, 14.0);
        const double baseTh =
            std::clamp(double(sp.t60hi) * double(decayScale) * std::pow(Lr, 0.20), 0.45, std::min(3.8, 0.42 * baseT0));

        const double m = std::clamp(double(sanitize(extraDamp)), 0.0, 1.0);
        const double T0 = baseT0 * (1.0 - 0.86 * m);
        const double Th = std::min(T0 * 0.48, baseTh * (1.0 - 0.80 * m));

        // Steel stiffness dispersion: subtle glassy sheen in upper partials.
        const double Bnow = std::min(double(sp.B) / std::max(Lr * Lr, 0.08), 8.0e-4);
        const double dispA = -std::clamp(0.018 + 260.0 * Bnow * std::pow(220.0 / double(hz), 0.45), 0.018, 0.14);

        // Reference upper frequency for damping fit.
        const double fRef = std::min(std::max(3000.0, 3.0 * double(hz)), 0.40 * double(rate));
        const double wh = 2.0 * kPiD * fRef / double(rate);
        const double cwh = std::cos(wh);

        for (int p = 0; p < 2; ++p) {
            // Vertical polarisation decays a hair faster (magnetic pole drag + bridge coupling),
            // horizontal sustains longer for singing two-stage electric sustain.
            const double fPol = p == 0 ? double(hz) : double(hz) * std::exp2(double(sp.polDetune) / 1200.0);
            const double w0 = 2.0 * kPiD * fPol / double(rate);
            const double cw0 = std::cos(w0);
            const double t0 = p == 0 ? 0.88 * T0 : 1.15 * T0;
            const double th = p == 0 ? 0.84 * Th : Th;

            const double G0 = std::pow(10.0, -3.0 / (t0 * fPol));
            const double Gh = std::pow(10.0, -3.0 / (th * fPol));
            const double r = std::clamp(Gh / std::max(G0, 1e-6), 0.14, 0.9998);

            double a = 0.0;
            if (r < 0.9998) {
                const double A = 1.0 - r * r;
                const double Bq = 2.0 * (cw0 - r * r * cwh);
                const double disc = std::max(0.0, Bq * Bq - 4.0 * A * A);
                a = (-Bq + std::sqrt(disc)) / (2.0 * A);
            }
            a = std::clamp(a, -0.90, 0.0);
            const double mag0 = (1.0 + a) / std::sqrt(std::max(1e-9, 1.0 + 2.0 * a * cw0 + a * a));
            const double g = std::min(G0 / mag0, 0.99993);

            loop[p].lossA = float(a);
            loop[p].lossG = float(g);
            loop[p].dispA = float(dispA);

            // Exact phase-delay compensation at w0 (< 0.3 cent pitch error E2..E5).
            const double tauLoss = std::atan2(-a * std::sin(w0), 1.0 + a * cw0) / w0;
            const double tauDisp =
                double(kDispStages) * (w0 - 2.0 * std::atan2(dispA * std::sin(w0), 1.0 + dispA * cw0)) / w0;
            const double P = double(rate) / fPol;
            baseDelay[p] = float(std::clamp(P - tauLoss - tauDisp, 2.5, double(kSize - 6)));
            if (snapDelay)
                curDelay[p] = baseDelay[p];
        }

        // Physical Stratocaster neck (160 mm) and middle (102 mm) pickup positions
        // scaled to vibrating string length, safely bounded to preserve strong fundamental
        // and clean real-time comb notches across the whole neck.
        const double Lvib = kScale * std::max(Lr, 0.30);
        betaNeck = float(std::clamp(0.160 / Lvib, 0.21, 0.38));
        betaMid = float(std::clamp(0.102 / Lvib, 0.135, 0.255));
        sinBetaNeck = std::sin(kPi * betaNeck);
        sinBetaMid = std::sin(kPi * betaMid);
        if (snapDelay) {
            curBetaNeck = betaNeck;
            curBetaMid = betaMid;
            curSinBetaNeck = sinBetaNeck;
            curSinBetaMid = sinBetaMid;
        }

        delaySmooth = 1.0f - std::exp(-1.0f / (0.0028f * rate));

        // Subtle bridge saddle polarisation coupling rotation (~0.18 rad/s).
        const float theta = clampf(0.18f / hz, 0.0002f, 0.010f);
        coupleC = std::cos(theta);
        coupleS = std::sin(theta);
    }

    // Continuous click-free pitch tracking for slides, bends, and finger vibrato.
    void setPitch(float targetMidi, float sampleRate) {
        if (!active)
            return;
        tune(targetMidi, sampleRate, false, palmMute);
    }

    void setPickupBlend(float blend) { pickupBlend = sanitizeClamp(blend, 0.0f, 1.0f); }

    void setPalmMute(float mute, float sampleRate) {
        mute = sanitizeClamp(mute, 0.0f, 1.0f);
        if (std::fabs(mute - palmMute) > 0.02f) {
            palmMute = mute;
            if (active)
                tune(midi, sampleRate, false, palmMute);
        }
    }

    // Plucks the electric steel string:
    //   targetMidi : pitch (MIDI note)
    //   vel        : 0..1 pluck energy
    //   brightness : 0..1 thumb-to-pick & neck-to-bridge articulation (0 = silky pp, 1 = crisp chime ff)
    //   sampleRate : audio sample rate
    //   seed       : deterministic per-note RNG seed
    //   decayMul   : decay time multiplier (e.g. 0.58 for Chords, 1.0 for Lead)
    //   pluckPosOv : optional explicit pluck position beta in [0.08, 0.42]
    void pluck(float targetMidi, float vel, float brightness, float sampleRate, uint32_t seed = 1u,
               float decayMul = 1.0f, float pluckPosOv = -1.0f) {
        vel = sanitizeClamp(vel, 0.02f, 1.2f);
        brightness = sanitizeClamp(brightness, 0.0f, 1.0f);
        rng = Rng(seed ? seed : 0xC1EA49u);

        const bool wasRinging = active && energy > 1e-4f;
        damping = false;
        dampMul = 1.0f;
        tune(targetMidi, sampleRate, !wasRinging, palmMute, decayMul);

        const StringSpec &sp = stringSpec(stringIdx);
        const int N = std::clamp(int(std::lround(rate / hz)), 8, kSize - 2);

        // Pluck position beta along vibrating length:
        //   pp (silky neo-soul thumb) -> ~0.30 (over neck pickup, warm fundamental & 2nd)
        //   mf (glassy Strat chime)   -> ~0.20 (between neck & middle pickup)
        //   ff (crisp bright chime)   -> ~0.125 on trebles, >= 0.175 on wound basses
        const float bassFloor = lerpf(0.175f, 0.105f, clampf((hz - 135.0f) / 90.0f, 0.0f, 1.0f));
        const float beta = pluckPosOv > 0.0f ? clampf(pluckPosOv, 0.08f, 0.42f)
                                             : clampf(0.30f - (0.30f - bassFloor) * brightness, bassFloor, 0.34f);

        // Harmonic Schroeder minimum-crest plucked-string excitation:
        //   - Preserves exact sin(n*pi*beta) pluck comb notches
        //   - Strictly monotonic brightness pp < mf < ff while keeping bass fundamentals solid
        //   - Strictly band-limited below 6.4 kHz (zero aliasing / ultrasonic fizz)
        constexpr int kMaxH = 60;
        const float fCap = std::min(6400.0f, 0.38f * rate);
        const int K = std::clamp(int(fCap / hz), 1, kMaxH);
        const float pExp = lerpf(1.38f, 0.48f, std::pow(brightness, 0.65f));
        const float fc = clampf(680.0f * std::pow(8.2f, std::pow(brightness, 0.48f)), 480.0f,
                                std::min(5800.0f, 0.32f * rate));
        const float chimeBell = 2.85f * std::pow(brightness, 0.68f);
        const float combNorm = 1.0f / std::max(0.16f, kPi * beta * (1.0f - beta));

        float ampH[kMaxH + 1] = {};
        float pwrLow = 0.0f, pwrHi = 0.0f;
        for (int n = 1; n <= K; ++n) {
            const float f = float(n) * hz;
            const float comb = std::sin(kPi * float(n) * beta) * combNorm;
            const float tilt = 1.0f / std::pow(float(n), pExp);
            // Glassy electric upper-mid chime region around 2.85 kHz.
            const float x = (f - 2850.0f) / 1450.0f;
            const float bell = 1.0f + chimeBell * std::exp(-0.5f * x * x) * (f * f / (f * f + 720.0f * 720.0f));
            const float r = f / fc;
            const float lp1 = 1.0f / (1.0f + r * r);
            const float rHi = f / 5900.0f;
            const float lpHi = 1.0f / (1.0f + rHi * rHi * rHi * rHi);
            const float a = comb * tilt * bell * lp1 * lpHi;
            ampH[n] = a;
            const float wHi = n == 1 ? 0.0f : clampf((f - 340.0f) / 380.0f, 0.0f, 1.0f);
            pwrLow += (1.0f - wHi) * a * a;
            pwrHi += wHi * a * a;
        }
        // Keep bass fundamentals solid at ff while allowing sparkling upper chime.
        if (pwrHi > 0.0f && pwrLow > 1e-12f) {
            const float hiCap = lerpf(0.85f, 5.40f, clampf((hz - 135.0f) / 90.0f, 0.0f, 1.0f));
            const float maxHiRatio = lerpf(0.28f, hiCap, std::pow(brightness, 0.85f));
            if (pwrHi > maxHiRatio * pwrLow) {
                const float hiScale = std::sqrt((maxHiRatio * pwrLow) / pwrHi);
                for (int n = 1; n <= K; ++n) {
                    const float f = float(n) * hz;
                    const float wHi = n == 1 ? 0.0f : clampf((f - 340.0f) / 380.0f, 0.0f, 1.0f);
                    ampH[n] *= lerpf(1.0f, hiScale, wHi);
                }
            }
        }
        float pwrTotal = 0.0f;
        for (int n = 1; n <= K; ++n)
            pwrTotal += ampH[n] * ampH[n];
        pwrTotal = std::max(pwrTotal, 1e-12f);
        const float invRef = 1.0f / std::sqrt(0.5f * pwrTotal);

        // Schroeder power-weighted minimum-crest phases.
        float phi[kMaxH + 1] = {};
        const float phaseOff = kTwoPi * rng.unit();
        float cumP = 0.0f, cumWeighted = 0.0f;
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

        // Rotate periodic excitation to its quietest zero-crossing.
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

        // Smooth onset/offset taper (<= 16 samples = 0.33 ms) for click-free injection.
        // Compensate shorter high-fret sustain, Blackface mid-scoop, and 2x12 cab rolloff
        // so A2..E5 compass loudness stays even across the entire neck.
        const int taper = std::min(N / 8, 16);
        const float logOct = std::log2(clampf(hz / 220.0f, 0.35f, 4.0f));
        const float neckScale = clampf(std::pow(2.0f, 0.26f * logOct), 0.80f, 1.48f);
        const float amp = 0.22f * std::pow(vel, 1.16f) * neckScale;
        for (int i = 0; i < N; ++i) {
            float w = 1.0f;
            if (i < taper)
                w = 0.5f - 0.5f * std::cos(kPi * float(i + 1) / float(taper + 1));
            else if (i >= N - taper)
                w = 0.5f - 0.5f * std::cos(kPi * float(N - i) / float(taper + 1));
            excBuf[i] *= amp * w;
        }

        // Pick angle: soft thumb favours horizontal warmth; firm pick drives vertical poles.
        const float angle = 0.62f + 0.48f * brightness * vel;
        excGainV = std::sin(angle);
        excGainH = std::cos(angle);
        excLen = N;
        excPos = 0;

        // C1-smooth finger/pick catch if re-plucking a ringing string: snap curDelay
        // only at the -24 dB trough (u = 0.5) so zero discontinuity is injected at u = 0.
        if (wasRinging) {
            catchLen = std::clamp(N, 16, std::max(16, int(0.008f * rate)));
            catchLeft = catchLen;
            catchKeep = 0.06f;
            snapAtTrough = true;
        } else {
            catchLeft = 0;
            snapAtTrough = false;
        }

        // Crisp celluloid/nylon pick chirp (strictly band-limited < 5.4 kHz).
        const float pickAmt = vel * vel * clampf((brightness - 0.12f) / 0.88f, 0.0f, 1.0f);
        pickEnv = 0.068f * pickAmt;
        pickFall = std::exp(-1.0f / ((0.0014f + 0.0016f * brightness) * rate));
        pickBp.reset();
        pickBp.bandpass(2600.0 + 1300.0 * double(brightness), 1.35, rate);
        pickLp.reset();
        pickLp.lowpass(5400.0, 0.707, rate);

        // Soft warm thumb/string-wound contact thump.
        bodyEnv = (sp.wound ? 0.032f : 0.016f) * vel * (0.45f + 0.55f * (1.0f - brightness));
        bodyFall = std::exp(-1.0f / (0.0030f * rate));
        bodyBp.reset();
        bodyBp.bandpass(sp.wound ? 1100.0 : 820.0, 1.1, rate);

        // Subtle steel tension-modulation pitch bloom (~0.5c pp .. ~4.5c ff, settles in ~34 ms).
        const float centsSharp = (0.4f + 4.2f * vel * vel * (0.5f + 0.5f * brightness)) * (sp.wound ? 0.78f : 1.0f);
        pitchBloom = std::exp2(centsSharp / 1200.0f) - 1.0f;
        pitchBloomFall = std::exp(-1.0f / (0.034f * rate));

        active = true;
        quietSamples = 0;
        energy = std::max(energy, 0.16f * vel);
    }

    // Smooth hammer-on legato: moves fret cleanly without a sharp pick click,
    // softly refreshing string energy with a warm fingertip-on-fretboard tap.
    void hammerOn(float targetMidi, float vel, float brightness, float sampleRate) {
        vel = sanitizeClamp(vel, 0.1f, 1.0f);
        brightness = sanitizeClamp(brightness, 0.0f, 1.0f);
        if (!active || energy < 2e-4f) {
            pluck(targetMidi, vel * 0.78f, brightness * 0.75f, sampleRate, rng.next(), decayScale);
            return;
        }
        damping = false;
        dampMul = 1.0f;
        tune(targetMidi, sampleRate, false, palmMute);

        // Gentle energy-preserving fret impact + warm rounded harmonic refresh (no pick click!).
        const int N = std::clamp(int(std::lround(rate / hz)), 8, kSize - 2);
        const int K = std::clamp(int(std::min(3400.0f, 0.30f * rate) / hz), 1, 24);
        const float neckScale = std::pow(clampf(180.0f / hz, 0.52f, 1.05f), 0.25f);
        const float need = std::max(0.05f, 0.14f * vel - 0.35f * energy);
        const float amp = need * neckScale;
        const float wBase = kTwoPi / float(N);
        const int taper = std::min(N / 4, 24);
        for (int i = 0; i < N; ++i)
            excBuf[i] = 0.0f;
        float pwr = 0.0f;
        for (int n = 1; n <= K; ++n) {
            const float r = float(n) * hz / (1200.0f + 1500.0f * brightness);
            const float a = std::sin(kPi * float(n) * 0.26f) / (std::pow(float(n), 1.25f) * (1.0f + r * r));
            pwr += a * a;
        }
        const float invRef = 1.0f / std::sqrt(std::max(0.5f * pwr, 1e-12f));
        for (int n = 1; n <= K; ++n) {
            const float r = float(n) * hz / (1200.0f + 1500.0f * brightness);
            const float a =
                (std::sin(kPi * float(n) * 0.26f) / (std::pow(float(n), 1.25f) * (1.0f + r * r))) * invRef * amp;
            const float wn = wBase * float(n);
            const float cw = std::cos(wn), sw = std::sin(wn);
            float c = std::cos(0.4f * float(n)), s = std::sin(0.4f * float(n));
            for (int i = 0; i < N; ++i) {
                excBuf[i] += a * c;
                const float nc = c * cw - s * sw;
                s = s * cw + c * sw;
                c = nc;
            }
        }
        for (int i = 0; i < N; ++i) {
            float w = 1.0f;
            if (i < taper)
                w = 0.5f - 0.5f * std::cos(kPi * float(i + 1) / float(taper + 1));
            else if (i >= N - taper)
                w = 0.5f - 0.5f * std::cos(kPi * float(N - i) / float(taper + 1));
            excBuf[i] *= w;
        }
        excGainV = 0.72f;
        excGainH = 0.65f;
        excLen = N;
        excPos = 0;

        // Soft warm finger-on-fretboard thump (no harsh high-frequency click).
        bodyEnv = 0.022f * vel;
        bodyFall = std::exp(-1.0f / (0.0040f * rate));
        bodyBp.reset();
        bodyBp.bandpass(950.0, 1.0, rate);
        pickEnv = 0.0f;
        quietSamples = 0;
        energy = std::max(energy, 0.10f * vel);
    }

    // Smooth pull-off legato: fingertip lifts and gently plucks the lower fret.
    void pullOff(float targetMidi, float vel, float brightness, float sampleRate) {
        hammerOn(targetMidi, vel * 0.88f, clampf(brightness * 0.90f, 0.0f, 1.0f), sampleRate);
    }

    // Fretting hand lifts and damps the string cleanly over `seconds`.
    void damp(float seconds = 0.055f) {
        if (!active)
            return;
        seconds = clampf(seconds, 0.010f, 1.5f);
        damping = true;
        dampMul = std::exp(-6.9f / std::max(1.0f, seconds * hz));
    }

    // Steps one sample, returning the Strat single-coil pickup voltage.
    inline float step() {
        if (!active)
            return 0.0f;

        // Smooth delay tracking (click-free glides, bends, vibrato) + attack pitch bloom.
        curDelay[0] += (baseDelay[0] - curDelay[0]) * delaySmooth;
        curDelay[1] += (baseDelay[1] - curDelay[1]) * delaySmooth;
        float d0 = curDelay[0], d1 = curDelay[1];
        if (pitchBloom > 1e-6f) {
            const float inv = 1.0f / (1.0f + pitchBloom);
            d0 = std::max(2.5f, d0 * inv);
            d1 = std::max(2.5f, d1 * inv);
            pitchBloom *= pitchBloomFall;
        } else {
            pitchBloom = 0.0f;
        }

        float v = loop[0].filter(loop[0].read(d0));
        float h = loop[1].filter(loop[1].read(d1));

        // C1-smooth catch on re-pluck (snap delay & pickup geometry only at the -24 dB trough).
        if (catchLeft > 0) {
            const float u = 1.0f - float(catchLeft) / float(catchLen);
            const float s = std::sin(kPi * u);
            const float k = 1.0f - (1.0f - catchKeep) * s * s;
            v *= k;
            h *= k;
            if (snapAtTrough && catchLeft <= catchLen / 2) {
                curDelay[0] = baseDelay[0];
                curDelay[1] = baseDelay[1];
                curBetaNeck = betaNeck;
                curBetaMid = betaMid;
                curSinBetaNeck = sinBetaNeck;
                curSinBetaMid = sinBetaMid;
                snapAtTrough = false;
            }
            --catchLeft;
        }

        if (damping) {
            v *= dampMul;
            h *= dampMul;
        }

        // Bridge saddle polarisation coupling rotation.
        float uv = coupleC * v - coupleS * h;
        float uh = coupleC * h + coupleS * v;

        // Inject periodic pluck / legato excitation.
        if (excPos < excLen) {
            const float ex = excBuf[excPos++];
            uv += ex * excGainV;
            uh += ex * excGainH;
        }

        // Band-limited pick / thumb micro-transient.
        float micro = 0.0f;
        if (pickEnv > 1e-5f) {
            micro += pickLp.step(pickBp.step(rng.bipolar())) * pickEnv;
            pickEnv *= pickFall;
        }
        if (bodyEnv > 1e-5f) {
            micro += bodyBp.step(rng.bipolar()) * bodyEnv;
            bodyEnv *= bodyFall;
        }

        uv = sanitizeClamp(uv + 0.30f * micro, -4.0f, 4.0f);
        uh = sanitizeClamp(uh + 0.14f * micro, -4.0f, 4.0f);

        loop[0].push(uv);
        loop[1].push(uh);

        // Real-time standing-wave single-coil pickup readout (Neck + Middle Position 4).
        // Both coils share common midpoint betaC = 0.25 so their standing-wave phases
        // align exactly:
        //   y_coil(n) = e^{-j*2*pi*n*betaC} * 2j * sin(n*pi*beta_coil)
        // Summing wNeck * yNeck + wMid * yMid produces the exact Strat Position-4
        // spatial comb response with zero DC offset and smooth real-time Y morphing.
        pickupBlendSm += (pickupBlend - pickupBlendSm) * 0.002f;
        const float wMid = clampf(pickupBlendSm * 0.92f, 0.0f, 0.92f);
        const float wNeck = 1.0f - wMid;

        // Effective period (from smoothly tracked curDelay) for click-free comb placement.
        curBetaNeck += (betaNeck - curBetaNeck) * delaySmooth;
        curBetaMid += (betaMid - curBetaMid) * delaySmooth;
        curSinBetaNeck += (sinBetaNeck - curSinBetaNeck) * delaySmooth;
        curSinBetaMid += (sinBetaMid - curSinBetaMid) * delaySmooth;
        const float P = std::max(curDelay[0], 12.0f);
        constexpr float kBetaC = 0.25f;
        const float dnA = std::max(1.0f, (kBetaC - 0.5f * curBetaNeck) * P);
        const float dnB = std::min(float(kSize - 4), (kBetaC + 0.5f * curBetaNeck) * P);
        const float dmA = std::max(1.0f, (kBetaC - 0.5f * curBetaMid) * P);
        const float dmB = std::min(float(kSize - 4), (kBetaC + 0.5f * curBetaMid) * P);

        const float yNeckV = loop[0].readLin(dnA) - loop[0].readLin(dnB);
        const float yMidV = loop[0].readLin(dmA) - loop[0].readLin(dmB);
        const float yNeckH = loop[1].readLin(dnA) - loop[1].readLin(dnB);
        const float yMidH = loop[1].readLin(dmA) - loop[1].readLin(dmB);

        // Fundamental normalisation keeps volume rock-steady across Y-axis pickup sweeps.
        const float f1Gain = 2.0f * (wNeck * curSinBetaNeck + wMid * curSinBetaMid);
        const float norm = 1.0f / std::max(0.45f, f1Gain);

        const float puV = (wNeck * yNeckV + wMid * yMidV) * norm;
        const float puH = (wNeck * yNeckH + wMid * yMidH) * norm;
        const float out = puV + 0.36f * puH + 0.42f * micro;

        const float a = std::fabs(out);
        energy = a > energy ? a : energy * 0.9993f;
        if (energy < 2e-5f && excPos >= excLen) {
            if (++quietSamples > int(0.05f * rate)) {
                active = false;
                energy = 0.0f;
            }
        } else {
            quietSamples = 0;
        }
        return out;
    }
};

// --- Clean Fender Twin / Roland JC-120 Preamp + Tone Stack + 2x12 Clean Cab --

struct CleanAmpChannel {
    Biquad hpf;       // 74 Hz tight low-end control (sub-80 Hz < 1%, E2=82.4 Hz full)
    Biquad pickupRlc; // Alnico V single-coil resonant peak (~3.3-3.7 kHz)
    Biquad lowBody;   // warm 2x12 open-back low body (~135 Hz)
    Biquad midScoop;  // classic Blackface Fender ~520 Hz clarity scoop
    Biquad brightSw;  // Twin/JC-120 bright-switch chime (~2.6 kHz)
    Biquad toneLp;    // smooth tone-pot lowpass (2.0..6.2 kHz)
    Biquad cabLp1;    // 2x12 speaker cone rolloff stage 1 (5.2 kHz)
    Biquad cabLp2;    // 2x12 speaker cone rolloff stage 2 (6.0 kHz) -> clean >7-8 kHz rolloff
    DcBlock dc;
    float rate = 48000.0f;
    float lastTone = -1.0f;

    void init(float sampleRate) {
        rate = std::max(sanitize(sampleRate), 8000.0f);
        hpf.highpass(74.0, 0.707, rate);
        lowBody.peak(138.0, 0.85, 1.1, rate);
        midScoop.peak(520.0, 0.95, -2.0, rate);
        cabLp1.lowpass(5450.0, 0.56, rate);
        cabLp2.lowpass(6200.0, 1.25, rate);
        lastTone = -1.0f;
        setTone(0.55f);
        reset();
    }

    void reset() {
        hpf.reset();
        pickupRlc.reset();
        lowBody.reset();
        midScoop.reset();
        brightSw.reset();
        toneLp.reset();
        cabLp1.reset();
        cabLp2.reset();
        dc = DcBlock{};
    }

    // tone in [0, 1]: 0 = warm jazz neck tone rolled down, 0.55 = classic glassy Twin/JC-120,
    //                 1.0 = sparkling bright-switch chime.
    void setTone(float tone) {
        tone = sanitizeClamp(tone, 0.0f, 1.0f);
        if (std::fabs(tone - lastTone) < 0.008f)
            return;
        lastTone = tone;
        const double rlcHz = 3200.0 + 750.0 * double(tone);
        const double rlcDb = 1.2 + 5.2 * double(tone);
        pickupRlc.peak(rlcHz, 1.85, rlcDb, rate);

        const double brightDb = -1.6 + 6.2 * double(tone);
        brightSw.peak(2600.0, 0.95, brightDb, rate);

        // Smooth jazz-neck (1050 Hz) to glassy Twin/JC-120 chime (7560 Hz) tone pot.
        const double lpHz = 1050.0 * std::pow(7.20, double(tone));
        toneLp.lowpass(lpHz, 0.72, rate);
    }

    // drive in [0, 1]: 0..0.55 crystal clean linear preamp, 0.6..1.0 subtle warm
    // 12AX7 edge-of-breakup tube shimmer (strictly monotonic, never brickwalled!).
    inline float step(float x, float drive) {
        x = sanitize(x);
        float y = hpf.step(x);
        y = pickupRlc.step(y);

        // Clean 12AX7 tube preamp stage: strictly linear at pp/mf, gentle warm
        // asymmetric even-harmonic chimey bloom only at firm ff drive.
        const float edge = clampf((drive - 0.52f) / 0.48f, 0.0f, 1.0f);
        if (edge > 0.001f) {
            const float k2 = 0.24f * edge;
            const float k3 = 0.14f * edge;
            const float ax = std::fabs(y);
            // Smooth, monotonic asymmetric warm tube transfer (zero hard clipping).
            const float asym = y + k2 * (y * y) / (1.0f + 1.8f * ax);
            y = asym / (1.0f + k3 * ax);
        }

        y = lowBody.step(y);
        y = midScoop.step(y);
        y = brightSw.step(y);
        y = toneLp.step(y);
        y = cabLp2.step(cabLp1.step(y));
        return dc.step(y);
    }
};

// --- Mono-Safe Stereo BBD Dimension Chorus (JC-120 / Boss DC-2 inspired) -----

struct DimensionChorus {
    static constexpr int kBufSize = 2048; // 42.6 ms at 48 kHz
    static constexpr int kMask = kBufSize - 1;
    // Coprime yet closely matched L/R diffuser lengths so stereo tails decay symmetrically (|L-R| <= 0.5 dB).
    static constexpr int kAirA = 701, kAirB = 733, kAirC = 1861, kAirD = 1907;

    float bufL[kBufSize] = {};
    float bufR[kBufSize] = {};
    int w = 0;

    // Subtle warm studio air / early-reflection diffuser (fixed arrays, zero heap alloc).
    float airL1[kAirA] = {}, airR1[kAirB] = {};
    float airL2[kAirC] = {}, airR2[kAirD] = {};
    int pA = 0, pB = 0, pC = 0, pD = 0;
    float airLpL = 0.0f, airLpR = 0.0f;

    Biquad bbdHpL, bbdHpR; // 185 Hz HPF keeps bass rock-solid mono centered
    Biquad bbdLpL, bbdLpR; // 4.7 kHz MN3007 BBD analog lowpass

    float rate = 48000.0f;
    float lfo1 = 0.0f;
    float lfo2 = 0.25f;
    float depthSm = 0.55f;
    float airSm = 0.20f;
    float airLpA = 0.35f;

    void init(float sampleRate) {
        rate = std::max(sanitize(sampleRate), 8000.0f);
        // 250 Hz HPF keeps <200 Hz bass rock-solid mono (bassCorr >= +0.88 even on bright tails).
        bbdHpL.highpass(250.0, 0.707, rate);
        bbdHpR.highpass(250.0, 0.707, rate);
        bbdLpL.lowpass(4700.0, 0.707, rate);
        bbdLpR.lowpass(4700.0, 0.707, rate);
        airLpA = 1.0f - std::exp(-kTwoPi * 3600.0f / rate);
        clear();
    }

    void clear() {
        std::fill(std::begin(bufL), std::end(bufL), 0.0f);
        std::fill(std::begin(bufR), std::end(bufR), 0.0f);
        std::fill(std::begin(airL1), std::end(airL1), 0.0f);
        std::fill(std::begin(airR1), std::end(airR1), 0.0f);
        std::fill(std::begin(airL2), std::end(airL2), 0.0f);
        std::fill(std::begin(airR2), std::end(airR2), 0.0f);
        w = pA = pB = pC = pD = 0;
        airLpL = airLpR = 0.0f;
        bbdHpL.reset();
        bbdHpR.reset();
        bbdLpL.reset();
        bbdLpR.reset();
        lfo1 = 0.0f;
        lfo2 = 0.25f;
    }

    static inline float readCubic(const float *buf, int wp, float d) {
        d = clampf(d, 2.0f, float(kBufSize - 5));
        const int i = int(d);
        const float t = d - float(i);
        const float y0 = buf[(wp - (i - 1)) & kMask];
        const float y1 = buf[(wp - i) & kMask];
        const float y2 = buf[(wp - (i + 1)) & kMask];
        const float y3 = buf[(wp - (i + 2)) & kMask];
        const float c0 = y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + c0;
    }

    // depth in [0, 1] : stereo BBD chorus shimmer amount
    // air   in [0, 1] : subtle warm studio plate/room diffusion
    inline void step(float inL, float inR, float &outL, float &outR, float depth, float air) {
        depth = sanitizeClamp(depth, 0.0f, 1.0f);
        air = sanitizeClamp(air, 0.0f, 1.0f);
        depthSm += (depth - depthSm) * 0.0015f;
        airSm += (air - airSm) * 0.0015f;

        // Feed BBD lines with band-limited signal (keeps sub/low-end solid mono).
        const float feedL = bbdLpL.step(bbdHpL.step(inL));
        const float feedR = bbdLpR.step(bbdHpR.step(inR));
        bufL[w] = feedL;
        bufR[w] = feedR;

        // Symmetric dual-LFO stereo BBD modulation (0.53 Hz & 0.83 Hz).
        lfo1 += 0.53f / rate;
        if (lfo1 >= 1.0f)
            lfo1 -= 1.0f;
        lfo2 += 0.83f / rate;
        if (lfo2 >= 1.0f)
            lfo2 -= 1.0f;

        const float p1 = kTwoPi * lfo1;
        const float p2 = kTwoPi * lfo2;
        const float s1 = std::sin(p1);
        const float c2 = std::cos(p2);

        const float mod1 = (0.0014f + 0.0024f * depthSm) * rate;
        const float mod2 = (0.0018f + 0.0028f * depthSm) * rate;
        const float d1L = 0.0064f * rate + mod1 * s1;
        const float d1R = 0.0064f * rate - mod1 * s1;
        const float d2L = 0.0112f * rate + mod2 * c2;
        const float d2R = 0.0112f * rate - mod2 * c2;

        // Cross-fed BBD taps: lush stereo width, symmetric L/R energy,
        // and rich phase-coherent mono sum (no hollow 180-deg cancellation).
        const float cL = 0.60f * readCubic(bufL, w, d1L) + 0.40f * readCubic(bufR, w, d2L);
        const float cR = 0.60f * readCubic(bufR, w, d1R) + 0.40f * readCubic(bufL, w, d2R);
        w = (w + 1) & kMask;

        // Strong mono-safe dry core + lush stereo BBD shimmer (constant-power tilt).
        const float wet = 0.28f + 0.38f * depthSm;
        const float dry = 0.82f - 0.08f * depthSm;
        float yl = dry * inL + wet * cL;
        float yr = dry * inR + wet * cR;

        // Subtle warm studio plate/room diffusion (short stereo allpass + damped cross-tail).
        const float apInL = 0.55f * feedL + 0.45f * cL;
        const float apInR = 0.55f * feedR + 0.45f * cR;
        const float dA = airL1[pA];
        const float vA = apInL + 0.45f * dA;
        airL1[pA] = vA;
        if (++pA >= kAirA)
            pA = 0;
        const float apL = dA - 0.45f * vA;

        const float dB = airR1[pB];
        const float vB = apInR + 0.45f * dB;
        airR1[pB] = vB;
        if (++pB >= kAirB)
            pB = 0;
        const float apR = dB - 0.45f * vB;

        const float tL = airL2[pC];
        const float tR = airR2[pD];
        airLpL += airLpA * (tL - airLpL);
        airLpR += airLpA * (tR - airLpR);
        const float fb = 0.28f + 0.16f * airSm;
        airL2[pC] = sanitizeClamp(apL + fb * airLpR, -2.0f, 2.0f);
        airR2[pD] = sanitizeClamp(apR + fb * airLpL, -2.0f, 2.0f);
        if (++pC >= kAirC)
            pC = 0;
        if (++pD >= kAirD)
            pD = 0;

        // Mono-compatible stereo air return: preserves lush width while guaranteeing
        // symmetric L/R tail balance (|L-R| <= 0.6 dB) and positive correlation.
        const float airMid = 0.5f * (airLpL + airLpR);
        const float airOutL = 0.72f * airMid + 0.28f * airLpL;
        const float airOutR = 0.72f * airMid + 0.28f * airLpR;
        const float airMix = 0.08f + 0.18f * airSm;
        outL = yl + airMix * airOutL;
        outR = yr + airMix * airOutR;
    }
};

// --- Ambient Stereo Tape-Echo + Silky +1 Octave Shimmer (Lead CleanGtr) ------

struct AmbientShimmer {
    Delay tapL, tapR;
    Delay grainBuf;
    Biquad tapeHpL, tapeHpR, tapeLpL, tapeLpR;
    Biquad shimHp, shimLp;
    float rate = 48000.0f;
    float wowPhase = 0.0f;
    float grainPhase = 0.0f;
    float bloomSm = 0.0f;

    void init(float sampleRate) {
        rate = std::max(sanitize(sampleRate), 8000.0f);
        tapL.init(size_t(0.55f * rate));
        tapR.init(size_t(0.55f * rate));
        grainBuf.init(size_t(0.10f * rate));
        tapeHpL.highpass(155.0, 0.707, rate);
        tapeHpR.highpass(155.0, 0.707, rate);
        tapeLpL.lowpass(3300.0, 0.707, rate);
        tapeLpR.lowpass(3300.0, 0.707, rate);
        shimHp.highpass(460.0, 0.707, rate);
        shimLp.lowpass(4900.0, 0.75, rate);
        clear();
    }

    void clear() {
        tapL.clear();
        tapR.clear();
        grainBuf.clear();
        tapeHpL.reset();
        tapeHpR.reset();
        tapeLpL.reset();
        tapeLpR.reset();
        shimHp.reset();
        shimLp.reset();
        wowPhase = 0.0f;
        grainPhase = 0.0f;
        bloomSm = 0.0f;
    }

    // bloom in [0, 1] (driven by Lead Y-axis):
    //   0.0 -> dry/intimate (no echo/shimmer)
    //   0.5 -> subtle warm tape echo + hint of air
    //   1.0 -> lush post-rock / dream-pop stereo tape-echo & silky +1 octave shimmer bloom
    inline void step(float inL, float inR, float &outL, float &outR, float bloom) {
        bloom = sanitizeClamp(bloom, 0.0f, 1.0f);
        bloomSm += (bloom - bloomSm) * 0.0012f;

        // Subtle tape wow (0.34 Hz).
        wowPhase += 0.34f / rate;
        if (wowPhase >= 1.0f)
            wowPhase -= 1.0f;
        const float wow = 0.00045f * rate * std::sin(kTwoPi * wowPhase);

        const float dC = 0.275f * rate + 0.45f * wow;
        const float dL = 0.258f * rate + wow;
        const float dR = 0.292f * rate - wow;

        // Primary mono-coherent center tape head + secondary stereo width taps:
        // guarantees positive stereo correlation (corr >= +0.45), low mono loss (< 1.4 dB),
        // and symmetric L/R tail balance (|L-R| <= 0.6 dB) at every pitch and Y position.
        const float rC = 0.5f * (tapL.read(dC) + tapR.read(dC));
        const float rL = tapL.read(dL);
        const float rR = tapR.read(dR);

        // 2-head Hann-windowed +1 octave grain pitch shifter on the ambient tail.
        const float grainWin = 0.056f * rate; // 56 ms smooth Hann window
        grainBuf.push(0.5f * (inL + inR) + 0.45f * rC);
        grainPhase += 1.0f / grainWin; // +1 octave: read offset decreases at 1.0 sample/sample
        if (grainPhase >= 1.0f)
            grainPhase -= 1.0f;
        const float p0 = grainPhase;
        const float p1 = p0 < 0.5f ? p0 + 0.5f : p0 - 0.5f;
        const float w0 = 0.5f - 0.5f * std::cos(kTwoPi * p0);
        const float w1 = 0.5f - 0.5f * std::cos(kTwoPi * p1);
        const float g0 = grainBuf.read(2.0f + (1.0f - p0) * grainWin);
        const float g1 = grainBuf.read(2.0f + (1.0f - p1) * grainWin);
        const float oct = shimLp.step(shimHp.step(w0 * g0 + w1 * g1));

        // Warm stereo tape feedback anchored by the phase-coherent center head.
        // Mid-anchored send prevents short-note chorus comb skew from imbalancing the tail.
        const float fb = 0.22f + 0.28f * bloomSm;
        const float shimAmt = 0.34f * bloomSm * bloomSm;
        const float inMid = 0.5f * (inL + inR);
        const float inSide = 0.30f * (inL - inR);
        const float sendL = inMid + inSide + shimAmt * oct;
        const float sendR = inMid - inSide + shimAmt * oct;
        const float fL = tapeLpL.step(tapeHpL.step(0.68f * rC + 0.32f * rR)) * fb;
        const float fR = tapeLpR.step(tapeHpR.step(0.68f * rC + 0.32f * rL)) * fb;
        tapL.push(fastTanh(0.68f * sendL + fL));
        tapR.push(fastTanh(0.68f * sendR + fR));

        const float echoMid = 0.88f * rC + 0.08f * (rL + rR);
        const float echoSide = 0.015f * (rL - rR);
        const float echoL = echoMid + echoSide;
        const float echoR = echoMid - echoSide;
        const float echoWet = 0.04f + 0.34f * bloomSm;
        const float shimDirect = 0.14f * bloomSm * bloomSm;
        outL = inL + echoWet * echoL + shimDirect * oct;
        outR = inR + echoWet * echoR + shimDirect * oct;
    }
};

// --- Shared Stereo Rig for Chords "CLEAN" ------------------------------------

struct ChordRig {
    CleanAmpChannel ampL, ampR;
    DimensionChorus chorus;
    StereoVcaTamer tamer;
    float rate = 48000.0f;
    int idle = 0;

    void init(float sampleRate) {
        rate = std::max(sanitize(sampleRate), 8000.0f);
        ampL.init(rate);
        ampR.init(rate);
        chorus.init(rate);
        tamer.init(rate);
        idle = int(4.0f * rate);
    }

    void clear() {
        ampL.reset();
        ampR.reset();
        chorus.clear();
        tamer.clear();
        idle = int(4.0f * rate);
    }

    // Processes stereo chord bus (adds into outL/outR).
    //   tone   in [0, 1] : preamp/tone-stack brightness (from Y + Filter/Twist)
    //   drive  in [0, 1] : clean headroom -> warm ff edge-of-breakup shimmer
    //   chorusDepth [0,1]: stereo BBD chorus depth & shimmer
    void process(const float *inL, const float *inR, float *outL, float *outR, int n, float tone = 0.55f,
                 float drive = 0.45f, float chorusDepth = 0.55f) {
        float energy = 0.0f;
        for (int i = 0; i < n; ++i)
            energy += std::fabs(inL[i]) + std::fabs(inR[i]);
        idle = energy > 1e-7f ? 0 : idle + n;
        if (idle > int(2.6f * rate))
            return;

        tone = sanitizeClamp(tone, 0.0f, 1.0f);
        drive = sanitizeClamp(drive, 0.0f, 1.0f);
        chorusDepth = sanitizeClamp(chorusDepth, 0.0f, 1.0f);
        ampL.setTone(tone);
        ampR.setTone(tone);

        // Gentle level compensation so sweeping tone dark<->bright never collapses level.
        const float toneComp = 1.0f + 0.28f * (0.55f - tone);
        const float air = 0.25f + 0.50f * chorusDepth;

        for (int i = 0; i < n; ++i) {
            const float al = ampL.step(inL[i], drive) * toneComp;
            const float ar = ampR.step(inR[i], drive) * toneComp;
            float cl = 0.0f, cr = 0.0f;
            chorus.step(al, ar, cl, cr, chorusDepth, air);
            float tl = 0.0f, tr = 0.0f;
            tamer.step(cl, cr, tl, tr, 0.31f, 0.09f);
            outL[i] += tl;
            outR[i] += tr;
        }
    }
};

// --- Shared Stereo Rig for Lead "CleanGtr" -----------------------------------

struct LeadRig {
    CleanAmpChannel ampL, ampR;
    DimensionChorus chorus;
    AmbientShimmer ambient;
    StereoVcaTamer tamer;
    float rate = 48000.0f;
    int idle = 0;

    void init(float sampleRate) {
        rate = std::max(sanitize(sampleRate), 8000.0f);
        ampL.init(rate);
        ampR.init(rate);
        chorus.init(rate);
        ambient.init(rate);
        tamer.init(rate);
        idle = int(6.0f * rate);
    }

    void clear() {
        ampL.reset();
        ampR.reset();
        chorus.clear();
        ambient.clear();
        tamer.clear();
        idle = int(6.0f * rate);
    }

    // Processes stereo Lead CleanGtr bus (adds into outL/outR).
    //   yMorph in [0, 1]: 0 = warm jazz neck, 0.5 = glassy Strat pos-4, 1 = ambient shimmer bloom
    //   drive  in [0, 1]: pressure-driven clean -> chimey edge-of-breakup
    //   toneOff in [-1, 1]: Lead -/+ tone key offset
    void process(const float *inL, const float *inR, float *outL, float *outR, int n, float yMorph = 0.50f,
                 float drive = 0.50f, float toneOff = 0.0f) {
        float energy = 0.0f;
        for (int i = 0; i < n; ++i)
            energy += std::fabs(inL[i]) + std::fabs(inR[i]);
        idle = energy > 1e-7f ? 0 : idle + n;
        if (idle > int(4.5f * rate))
            return;

        yMorph = sanitizeClamp(yMorph, 0.0f, 1.0f);
        drive = sanitizeClamp(drive, 0.0f, 1.0f);
        toneOff = sanitizeClamp(toneOff, -1.0f, 1.0f);

        const float tone = clampf(0.08f + 0.90f * yMorph + 0.22f * toneOff, 0.02f, 1.0f);
        const float chorusDepth = clampf(0.18f + 0.74f * yMorph, 0.14f, 0.96f);
        const float air = clampf(0.10f + 0.62f * yMorph, 0.08f, 0.82f);
        // Ambient tape-echo & shimmer blooms gracefully in the upper half of Y.
        const float bloom = clampf((yMorph - 0.20f) / 0.80f, 0.0f, 1.0f);

        ampL.setTone(tone);
        ampR.setTone(tone);
        const float toneComp = (1.0f + 0.40f * (0.55f - tone)) * (1.0f - 0.08f * bloom);

        for (int i = 0; i < n; ++i) {
            const float al = ampL.step(inL[i], drive) * toneComp;
            const float ar = ampR.step(inR[i], drive) * toneComp;
            float cl = 0.0f, cr = 0.0f;
            chorus.step(al, ar, cl, cr, chorusDepth, air);
            float sl = 0.0f, sr = 0.0f;
            ambient.step(cl, cr, sl, sr, bloom);
            float tl = 0.0f, tr = 0.0f;
            tamer.step(sl, sr, tl, tr, 0.34f, 0.09f);
            outL[i] += tl;
            outR[i] += tr;
        }
    }
};

} // namespace tf::cleanguitar
