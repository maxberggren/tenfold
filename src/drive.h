#pragma once

// Distorted / high-gain rhythm electric guitar: the wall of power chords and
// palm-muted chugs of hard rock, metal and grunge. Used by Chords "DRIVE".
//
// Physical architecture (see docs/drive-research.md for the numbers):
//
//   the strings  25.5" (648 mm) scale steel electric strings, one waveguide
//                per string: 3rd-order Lagrange fractional delay (in tune to
//                well under a cent), exact one-pole steel loss fitted to the
//                fundamental's and 3 kHz's T60, one stiffness allpass with
//                its phase delay compensated, and the hard pick's tension
//                bloom (a few cents sharp, settling in ~40 ms).
//   the pick     A hard plectrum near the bridge: the plucked-string
//                triangle's harmonics sin(n*pi*beta)/n^2 (beta ~ 0.09-0.13,
//                nearer the bridge when palm muting), low-passed by the
//                pick's hardness, synthesised with rotating phasors (no
//                buffers), plus a short pick-scrape transient. A re-pick
//                first stops the old vibration (the pick catches the string)
//                before the new pluck speaks.
//   the palm     Palm mute: the heel of the hand on the strings at the
//                saddles. Recomputes the loss filter towards a ~0.2 s
//                fundamental and a ~15 ms treble decay, and darkens the pick:
//                the "chug". The fretting hand lifting damps the strings.
//   the pickup   Bridge humbucker, two coils in series at 32 mm and 50 mm from
//                the saddle: two spatial combs sin(n*pi*beta) summed, read as
//                string velocity (magnetic EMF), into the coil + cable RLC
//                resonance (hot humbucker ~2.4 kHz, Q ~1.6).
//   the amp      A Tube-Screamer-style boost in front (mid hump, low cut: the
//                "tight" trick), then three cascaded 12AX7 stages with
//                asymmetric clipping (grid conduction clips the top hard,
//                cutoff the bottom softly), grid-blocking bias shift, tight
//                interstage coupling and Miller low-passes; a TMB tone stack;
//                a push-pull power stage with presence, resonance and supply
//                sag. Everything nonlinear runs 4x oversampled through 8th-
//                order Butterworth filters: no aliasing fizz.
//   the cab      Closed-back 4x12 with Vintage-30-type speakers and a close
//                SM57: low-resonance thump, the 2.4 kHz presence peak, the
//                3.4 kHz cone-breakup notch and 4.6 kHz peak, and the steep
//                fall above ~5.5 kHz, as a cascade of biquads (an IR's
//                magnitude response, minimum phase).
//   the gate     A noise gate keyed from the guitar's own signal, as metal
//                players run one: stops land dead and the amp's hiss is never
//                heard between them.
//   the tracks   Double-tracking: every chord is played twice, two takes
//                with their own timing (a few ms apart, either one ahead),
//                pick strength, pick position and tuning, each through its
//                own amp (the second voiced a little differently) and panned
//                hard left and right: the wall of sound.
//
// Why power chords: through one distorting amp all strings intermodulate.
// Root, fifth and octave are 2:3:4, so every sum and difference tone lands
// on the harmonic series of the root an octave below: the chord just gets
// heavier. An equal-tempered third (14 cents sharp of 5:4) puts its
// difference tones between the notes, beating: mud. The DRIVE voicings
// therefore keep root-fifth-octave at the bottom and put the third up
// high (E-shape barre chords), and full chords are played with the guitar's
// volume knob rolled back (less gain), as players do.
//
// Header-only, zero heap allocation, no locks or I/O, NaN guarded, denormal
// safe, and every part sleeps when silent.

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "cleanguitar.h"
#include "dsp.h"

namespace tf::drive {

using cleanguitar::Biquad;
using cleanguitar::sanitize;
using cleanguitar::sanitizeClamp;

constexpr double kPiD = 3.14159265358979323846;
constexpr double kScale = 0.648;   // m: 25.5" superstrat scale
constexpr double kCoilNear = 0.032; // m from the saddle: bridge humbucker's bridge-side coil
constexpr double kCoilFar = 0.050;  // m: its neck-side coil (18 mm coil spacing)
constexpr int kOver = 4;            // oversampling of everything nonlinear

// A rational tanh that reaches exactly ±1 with zero slope at ±3: smooth
// clipping with no kink anywhere (a kink is aliasing).
inline float clip3(float x) {
    x = clampf(x, -3.0f, 3.0f);
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

// A 12AX7 common-cathode stage's transfer, around its operating point: the
// grid conducts on the positive swing and clips it hard at +1; the negative
// swing runs into cutoff later (1.6) and more softly. The asymmetry is what
// makes the even harmonics, and changes as the bias shifts.
inline float triode(float u) { return u >= 0.0f ? clip3(u) : 1.6f * clip3(u * (1.0f / 1.6f)); }

struct OnePole {
    float a = 1.0f, z = 0.0f;
    void set(double hz, double rate) { a = float(1.0 - std::exp(-2.0 * kPiD * hz / rate)); }
    inline float lp(float x) { return z += a * (x - z); }
    inline float hp(float x) { return x - lp(x); }
    void reset() { z = 0.0f; }
};

// --- the string --------------------------------------------------------------

struct DriveString {
    static constexpr int kSize = 2048; // E2 at up to 96 kHz, drop tunings at 48 kHz
    static constexpr int kMask = kSize - 1;
    static constexpr int kMaxH = 48;

    float buf[kSize] = {};
    int w = 0;
    float rate = 48000.0f, hz = 110.0f, midi = 45.0f;
    float baseDelay = 400.0f, curDelay = 400.0f;
    float lossA = -0.1f, lossG = 0.999f, lossS = 0.0f;
    float lossAt = -0.1f, lossGt = 0.999f; // targets: a palm landing glides the loss in ~2 ms
    float dispA = -0.05f, dispZ = 0.0f;
    float sinNear = 0.3f, sinFar = 0.4f, betaNear = 0.1f, betaFar = 0.15f, puNorm = 1.0f;
    float prevPu = 0.0f, velGain = 1.0f;
    // The pickup's geometry as heard: glides to a new fret's in a few ms,
    // so a re-pick on another note never jumps the readout.
    float curNear = 0.1f, curFar = 0.15f, curNorm = 1.0f, curVel = 1.0f;
    float mute = 0.0f;

    // The pluck, synthesised as it is injected: a phasor per harmonic.
    float exC[kMaxH] = {}, exS[kMaxH] = {}, exA[kMaxH] = {}, rC[kMaxH] = {}, rS[kMaxH] = {};
    int exK = 0, exN = 0, exPos = 0, exTaper = 8, exWait = 0;
    // The pick catching the ringing string: old vibration ramps to catchKeep.
    int catchLeft = 0, catchRamp = 1, catchLen = 1, catchD = 1;
    float catchKeep = 1.0f;
    // Pick scrape.
    float pickEnv = 0.0f, pickFall = 0.99f;
    Biquad pickBp;
    // Tension bloom: its target, falling, and what is heard, rising to it in
    // ~2 ms (a jump would be a jump in the read position: a click).
    float bloom = 0.0f, bloomFall = 0.999f, bloomSm = 0.0f, bloomRise = 0.01f;
    // A slow pitch wander (a fraction of a cent, set by the note each sample):
    // a hand's pressure on the frets, the neck settling. Fraction of the delay.
    float wander = 0.0f;
    // A hand damping the string.
    float dampMul = 1.0f, dampNow = 1.0f, dampRise = 0.02f;
    bool damping = false;

    float energy = 0.0f;
    int quiet = 0;
    bool active = false;
    Rng rng{0xD71E5u};

    void clear() {
        std::fill(std::begin(buf), std::end(buf), 0.0f);
        w = 0;
        lossS = dispZ = 0.0f;
        prevPu = 0.0f;
        exK = exN = exPos = exWait = 0;
        catchLeft = 0;
        pickEnv = 0.0f;
        pickBp.reset();
        bloom = bloomSm = 0.0f;
        dampMul = 1.0f;
        damping = false;
        energy = 0.0f;
        quiet = 0;
        active = false;
        mute = 0.0f;
    }

    inline float tap(int i) const { return buf[(w - i) & kMask]; }
    inline float read(float d) const {
        d = clampf(d, 2.0f, float(kSize - 5));
        const int i = int(d);
        const float t = d - float(i);
        const float ym1 = tap(i - 1), y0 = tap(i), y1 = tap(i + 1), y2 = tap(i + 2);
        const float tm1 = t - 1.0f, tm2 = t - 2.0f, tp1 = t + 1.0f;
        return -t * tm1 * tm2 * (1.0f / 6.0f) * ym1 + tp1 * tm1 * tm2 * 0.5f * y0 - tp1 * t * tm2 * 0.5f * y1 +
               tp1 * t * tm1 * (1.0f / 6.0f) * y2;
    }
    inline float readLin(float d) const {
        d = clampf(d, 1.0f, float(kSize - 3));
        const int i = int(d);
        const float t = d - float(i);
        return tap(i) + t * (tap(i + 1) - tap(i));
    }

    // Loss, stiffness and delay for a pitch and a palm mute (0 open .. 1 full).
    void tune(float targetMidi, float sampleRate, float palm) {
        rate = std::max(sanitize(sampleRate), 8000.0f);
        midi = sanitizeClamp(targetMidi, 28.0f, 100.0f);
        hz = clampf(midiToHz(midi), rate / float(kSize - 8), rate * 0.2f);
        mute = sanitizeClamp(palm, 0.0f, 1.0f);
        const cleanguitar::StringSpec &sp = cleanguitar::stringSpec(cleanguitar::stringFor(midi));
        const float fret = std::max(0.0f, midi - sp.midi);
        const double Lr = std::exp2(-double(fret) / 12.0);

        // Open: a solid-body steel string rings for seconds, its treble
        // falling faster. Palm-muted: ~0.2 s fundamental, ~15 ms treble.
        const double openT0 = std::clamp(double(sp.t60) * std::pow(Lr, 0.3), 1.2, 10.0);
        const double openTh = std::clamp(1.7 * double(sp.t60hi) * std::pow(Lr, 0.2), 0.5, 0.45 * openT0);
        const double m = std::pow(double(mute), 0.8);
        const double T0 = std::exp(std::log(openT0) + (std::log(0.20) - std::log(openT0)) * m);
        const double Th = std::min(0.45 * T0, std::exp(std::log(openTh) + (std::log(0.016) - std::log(openTh)) * m));

        const double Bnow = std::min(double(sp.B) / std::max(Lr * Lr, 0.08), 8.0e-4);
        const double dA = -std::clamp(0.02 + 240.0 * Bnow * std::pow(220.0 / double(hz), 0.45), 0.02, 0.14);
        const double fRef = std::min(std::max(3000.0, 3.0 * double(hz)), 0.40 * double(rate));
        const double w0 = 2.0 * kPiD * double(hz) / double(rate), cw0 = std::cos(w0);
        const double cwh = std::cos(2.0 * kPiD * fRef / double(rate));
        const double G0 = std::pow(10.0, -3.0 / (T0 * double(hz)));
        const double Gh = std::pow(10.0, -3.0 / (Th * double(hz)));
        const double r = std::clamp(Gh / std::max(G0, 1e-6), 0.05, 0.9998);
        double a = 0.0;
        if (r < 0.9998) {
            const double A = 1.0 - r * r;
            const double Bq = 2.0 * (cw0 - r * r * cwh);
            const double disc = std::max(0.0, Bq * Bq - 4.0 * A * A);
            a = (-Bq + std::sqrt(disc)) / (2.0 * A);
        }
        a = std::clamp(a, -0.93, 0.0);
        const double mag0 = (1.0 + a) / std::sqrt(std::max(1e-9, 1.0 + 2.0 * a * cw0 + a * a));
        lossAt = float(a);
        lossGt = float(std::min(G0 / mag0, 0.99995));
        dispA = float(dA);
        const double tauLoss = std::atan2(-a * std::sin(w0), 1.0 + a * cw0) / w0;
        const double tauDisp = (w0 - 2.0 * std::atan2(dA * std::sin(w0), 1.0 + dA * cw0)) / w0;
        baseDelay = float(std::clamp(double(rate) / double(hz) - tauLoss - tauDisp, 4.0, double(kSize - 8)));

        // The humbucker's coils on the vibrating length (the fretted string
        // is shorter, so the coils sit relatively further from its end).
        const double Lvib = kScale * Lr;
        betaNear = float(std::clamp(kCoilNear / Lvib, 0.03, 0.30));
        betaFar = float(std::clamp(kCoilFar / Lvib, 0.045, 0.40));
        sinNear = std::sin(kPi * betaNear);
        sinFar = std::sin(kPi * betaFar);
        puNorm = 1.0f / std::max(0.2f, 2.0f * (sinNear + sinFar));
        // The pickup reads velocity: normalised at 220 Hz, with the heavier
        // low strings' larger swing partly making up their lower EMF.
        velGain = 0.25f * float(double(rate) / (2.0 * kPiD * 220.0)) * std::pow(220.0f / hz, 0.5f);
    }

    // A pick stroke. vel 0..1.2 pick energy, bright 0..1 pick hardness/attack,
    // palm 0..1 palm mute.
    // fresh: the string was just damped by the fretting hand moving to a
    // new note; what is left of it (under -60 dB) is let go.
    void pluck(float targetMidi, float vel, float bright, float palm, float sampleRate, uint32_t seed,
               bool fresh = false) {
        vel = sanitizeClamp(vel, 0.02f, 1.25f);
        bright = sanitizeClamp(bright, 0.0f, 1.0f);
        palm = sanitizeClamp(palm, 0.0f, 1.0f);
        rng = Rng(seed ? seed : 0xD71E5u);
        if (fresh)
            clear();
        const bool ringing = active && energy > 1e-4f;
        damping = false;
        dampMul = 1.0f;
        tune(targetMidi, sampleRate, palm);
        if (!ringing) {
            lossA = lossAt;
            lossG = lossGt;
            curDelay = baseDelay;
            prevPu = 0.0f;
            curNear = betaNear;
            curFar = betaFar;
            curNorm = puNorm;
            curVel = velGain;
            bloomSm = 0.0f;
        }
        const int N = std::clamp(int(std::lround(rate / hz)), 8, kSize - 8);

        // Picked near the bridge (where rhythm players pick), nearer still
        // with the palm on the saddles; a little scatter, stroke to stroke.
        const float beta = clampf(0.125f - 0.035f * palm - 0.02f * bright + 0.012f * rng.bipolar(), 0.06f, 0.2f);
        // The pick's hardness and attack: a low-pass on the pluck's harmonics,
        // darker when palm-muted (the palm takes the top off at once).
        const float fc = clampf((1400.0f + 5200.0f * bright * bright) * (1.0f - 0.55f * palm), 700.0f, 0.3f * rate);
        const float fCap = std::min(7500.0f, 0.36f * rate);
        exK = std::clamp(int(fCap / hz), 1, kMaxH);
        float pwr = 0.0f;
        for (int n = 1; n <= exK; ++n) {
            const float f = float(n) * hz;
            const float q = f / fc;
            const float a = std::sin(kPi * float(n) * beta) / (float(n) * float(n)) / (1.0f + q * q);
            exA[n - 1] = a;
            pwr += a * a;
        }
        const float norm = 1.0f / std::sqrt(std::max(0.5f * pwr, 1e-12f));
        const float amp = 0.20f * std::pow(vel, 1.1f);
        const float wB = kTwoPi / float(N);
        for (int n = 1; n <= exK; ++n) {
            exA[n - 1] *= norm * amp;
            exC[n - 1] = 1.0f; // sin phase: state (cos, sin) = (1, 0)
            exS[n - 1] = 0.0f;
            rC[n - 1] = std::cos(wB * float(n));
            rS[n - 1] = std::sin(wB * float(n));
        }
        exN = N;
        exPos = 0;
        exTaper = std::clamp(N / 10, 4, 24);

        // The pick first stops what was ringing: over ~1 ms it falls to a
        // fraction (more of it with the palm down), held until the new
        // pluck comes round the loop.
        if (ringing) {
            // The old vibration is read for one more period (catchD), and
            // what the ramp let through comes round once more after it: the
            // catch covers both, so every old sample ends at catchKeep.
            catchRamp = std::clamp(int(0.0011f * rate), 8, std::max(8, N / 2));
            catchD = std::max(catchRamp + 1, int(std::lround(curDelay / (1.0f + bloomSm))));
            catchLen = catchD + catchRamp;
            catchLeft = catchLen;
            catchKeep = 0.18f - 0.12f * palm;
            exWait = catchRamp; // the pick's contact: the pluck leaves it a moment later
        } else {
            catchLeft = 0;
            exWait = 0;
        }

        // Pick scrape: a short band of noise as the plectrum's edge leaves
        // the winding (louder on wound strings and hard strokes).
        const bool wound = midi < 55.0f;
        pickEnv = (wound ? 0.045f : 0.026f) * vel * (0.2f + 0.8f * bright * bright) * (1.0f - 0.5f * palm);
        pickFall = std::exp(-1.0f / ((0.0012f - 0.0006f * bright) * rate));
        pickBp.reset();
        pickBp.bandpass(wound ? 2600.0 : 3600.0, 1.1, rate);

        // Tension bloom: a hard stroke stretches the string sharp for a moment.
        const float cents = (1.0f + 5.0f * vel * vel * (0.5f + 0.5f * bright)) * (wound ? 1.0f : 0.7f);
        bloom = std::exp2(cents / 1200.0f) - 1.0f;
        bloomFall = std::exp(-1.0f / (0.040f * rate));
        bloomRise = 1.0f - std::exp(-1.0f / (0.002f * rate));

        active = true;
        quiet = 0;
        energy = std::max(energy, 0.1f * vel);
    }

    // The fretting hand releasing, or the palm landing: damps in `seconds`.
    void damp(float seconds) {
        if (!active)
            return;
        seconds = clampf(sanitize(seconds), 0.004f, 1.0f);
        if (!damping)
            dampNow = 1.0f;
        damping = true;
        dampMul = std::exp(-6.9f / std::max(1.0f, seconds * hz));
        // A hand lands on the string over about a millisecond, not at once.
        dampRise = 1.0f - std::exp(-1.0f / (0.0012f * rate));
    }

    inline float step() {
        if (!active)
            return 0.0f;
        curDelay += (baseDelay - curDelay) * 0.02f;
        float d = curDelay;
        if (bloom > 1e-7f || bloomSm > 1e-7f) {
            bloomSm += (bloom - bloomSm) * bloomRise;
            d = std::max(4.0f, d / (1.0f + bloomSm));
            bloom *= bloomFall;
        } else {
            bloom = bloomSm = 0.0f;
        }
        d *= 1.0f - wander;
        float y = read(d);
        lossA += (lossAt - lossA) * 0.01f;
        lossG += (lossGt - lossG) * 0.01f;
        lossS = lossG * (1.0f + lossA) * y - lossA * lossS;
        const float o = dispA * lossS + dispZ;
        dispZ = lossS - dispA * o;
        y = o;
        if (catchLeft > 0) {
            auto ramp = [&](int u) {
                const float t = float(u) / float(catchRamp);
                return catchKeep + (1.0f - catchKeep) * (0.5f + 0.5f * std::cos(kPi * t));
            };
            const int u = catchLen - catchLeft;
            const float k = u < catchRamp ? ramp(u) : u < catchD ? catchKeep : catchKeep / ramp(u - catchD);
            y *= k;
            --catchLeft;
        }
        if (damping) {
            dampNow += (dampMul - dampNow) * dampRise;
            y *= dampNow;
        }
        // Inject the pluck.
        if (exWait > 0) {
            --exWait;
        } else if (exPos < exN) {
            float e = 0.0f;
            for (int k = 0; k < exK; ++k) {
                e += exA[k] * exS[k];
                const float c = exC[k] * rC[k] - exS[k] * rS[k];
                exS[k] = exS[k] * rC[k] + exC[k] * rS[k];
                exC[k] = c;
            }
            float tw = 1.0f;
            if (exPos < exTaper)
                tw = 0.5f - 0.5f * std::cos(kPi * float(exPos + 1) / float(exTaper + 1));
            else if (exPos >= exN - exTaper)
                tw = 0.5f - 0.5f * std::cos(kPi * float(exN - exPos) / float(exTaper + 1));
            y += e * tw;
            ++exPos;
        }
        y = sanitizeClamp(y, -4.0f, 4.0f);
        buf[w] = y;
        w = (w + 1) & kMask;

        // Bridge humbucker: both coils' spatial combs, in series.
        curNear += (betaNear - curNear) * 0.004f;
        curFar += (betaFar - curFar) * 0.004f;
        curNorm += (puNorm - curNorm) * 0.004f;
        curVel += (velGain - curVel) * 0.004f;
        const float P = std::max(curDelay, 8.0f);
        const float nA = std::max(1.0f, (0.25f - 0.5f * curNear) * P), nB = (0.25f + 0.5f * curNear) * P;
        const float fA = std::max(1.0f, (0.25f - 0.5f * curFar) * P), fB = (0.25f + 0.5f * curFar) * P;
        const float disp = (readLin(nA) - readLin(nB) + readLin(fA) - readLin(fB)) * curNorm;
        float out = (disp - prevPu) * curVel;
        prevPu = disp;
        if (pickEnv > 1e-6f) {
            out += pickBp.step(rng.bipolar()) * pickEnv;
            pickEnv *= pickFall;
        }
        const float a = std::fabs(out);
        energy = a > energy ? a : energy * 0.9995f;
        if (energy < 1e-5f && exPos >= exN) {
            if (++quiet > int(0.04f * rate)) {
                active = false;
                energy = 0.0f;
                std::fill(std::begin(buf), std::end(buf), 0.0f);
                lossS = dispZ = prevPu = 0.0f;
            }
        } else {
            quiet = 0;
        }
        return out;
    }
};

// --- one note played twice: the double-tracked takes ---------------------------

struct DriveNote {
    DriveString take[2];
    int pluckIn[2] = {-1, -1}, dampIn[2] = {-1, -1};
    int lag[2] = {0, 0};
    float midi = 45.0f, vel[2] = {0.7f, 0.7f}, bright[2] = {0.5f, 0.5f}, palm = 0.0f, dampSec = 0.03f;
    float cents[2] = {0.0f, 0.0f}, sounding[2] = {-1.0f, -1.0f};
    uint32_t seed[2] = {1u, 2u};
    bool fresh[2] = {false, false};
    // Each take's slow wander: a phasor at 0.3..1.5 Hz, up to ~0.8 cent, so
    // the two takes' phase drifts as two real performances do.
    float wc[2] = {1.0f, 1.0f}, ws[2] = {0.0f, 0.0f}, wrc[2] = {1.0f, 1.0f}, wrs[2] = {0.0f, 0.0f}, wDepth[2] = {};
    float wHz[2] = {0.5f, 0.5f}, wRate = 0.0f, intonation[2] = {0.0f, 0.0f};
    bool released = false;
    Rng rng{0xD0B1Eu};

    // Each take's guitar is tuned (and intonated) a hair differently.
    void init(uint32_t s) {
        rng = Rng(s ? s : 0xD0B1Eu);
        cents[0] = 2.2f * rng.bipolar();
        cents[1] = 2.2f * rng.bipolar();
        for (int t = 0; t < 2; ++t) {
            const float ph = kTwoPi * rng.unit();
            wHz[t] = 0.1f + 0.25f * rng.unit();
            wc[t] = std::cos(ph);
            ws[t] = std::sin(ph);
            wDepth[t] = (1.6f + 1.0f * rng.unit()) * 5.78e-4f; // cents -> fraction of the period
        }
        wRate = 0.0f;
    }
    void clear() {
        take[0].clear();
        take[1].clear();
        pluckIn[0] = pluckIn[1] = dampIn[0] = dampIn[1] = -1;
        sounding[0] = sounding[1] = -1.0f;
        released = false;
    }
    bool active() const {
        return take[0].active || take[1].active || pluckIn[0] >= 0 || pluckIn[1] >= 0;
    }
    // The two players' offsets for the next stroke (samples, >= 0).
    void setLags(int a, int b) {
        lag[0] = std::max(0, a);
        lag[1] = std::max(0, b);
    }
    void strike(float m, float v, float b, float p) {
        midi = m;
        palm = sanitizeClamp(p, 0.0f, 1.0f);
        for (int t = 0; t < 2; ++t) {
            vel[t] = sanitizeClamp(v * (0.93f + 0.14f * rng.unit()), 0.02f, 1.25f);
            bright[t] = sanitizeClamp(b + 0.08f * rng.bipolar(), 0.0f, 1.0f);
            seed[t] = rng.next();
            pluckIn[t] = lag[t];
            dampIn[t] = -1;
            fresh[t] = false;
            // Each stroke frets a hair differently (finger pressure, bend).
            intonation[t] = 1.5f * rng.bipolar();
            // Another note on a ringing string: the fretting hand moves,
            // damping it, and the stroke lands a moment later on the new fret.
            if (take[t].active && take[t].energy > 1e-3f && std::fabs(sounding[t] - m) > 0.3f) {
                take[t].damp(0.006f);
                // (At least a period and a third, so the damping has gone
                // round the whole string before what is left is let go.)
                pluckIn[t] = lag[t] + int(std::max(0.007f * take[t].rate, 1.35f * take[t].rate / take[t].hz));
                fresh[t] = true;
            }
        }
        released = false;
    }
    void damp(float seconds) {
        dampSec = seconds;
        for (int t = 0; t < 2; ++t) {
            // A stroke not yet played by this take is not played at all.
            if (pluckIn[t] >= 0 && pluckIn[t] > lag[t] / 2)
                pluckIn[t] = -1;
            dampIn[t] = lag[t];
        }
    }
    inline void step(float rate, float &a, float &b) {
        if (rate != wRate) {
            wRate = rate;
            for (int t = 0; t < 2; ++t) {
                wrc[t] = std::cos(kTwoPi * wHz[t] / rate);
                wrs[t] = std::sin(kTwoPi * wHz[t] / rate);
            }
        }
        for (int t = 0; t < 2; ++t) {
            if (pluckIn[t] >= 0 && pluckIn[t]-- == 0) {
                take[t].pluck(midi + (cents[t] + intonation[t]) * 0.01f, vel[t], bright[t], palm, rate, seed[t], fresh[t]);
                sounding[t] = midi;
            }
            if (dampIn[t] >= 0 && dampIn[t]-- == 0)
                take[t].damp(dampSec);
            if (take[t].active) {
                const float c = wc[t] * wrc[t] - ws[t] * wrs[t];
                ws[t] = ws[t] * wrc[t] + wc[t] * wrs[t];
                wc[t] = c;
                take[t].wander = wDepth[t] * ws[t];
            }
        }
        a = take[0].step();
        b = take[1].step();
    }
};

// --- the amp: boost, preamp, tone stack, power amp, cab, gate -----------------

struct DriveAmp {
    float rate = 48000.0f, orate = 192000.0f;
    int variant = 0;
    Biquad rlc;                     // humbucker + cable resonance
    OnePole tsHp, tsLp;             // the boost's low cut and its tone
    Biquad tsMid;                   // the boost's mid hump
    Biquad brightCap;               // the bright cap across the gain control: more treble the lower the gain
    Biquad up[4], down[4];          // 4x oversampling, 8th-order Butterworth each way
    OnePole c1Hp, c1Lp, c2Hp, c2Lp, c3Hp, c3Lp; // coupling caps and Miller low-passes
    float block = 0.0f, blockAtk = 0.01f, blockRel = 0.001f;
    Biquad bass, mid, treble, presence, resonance;
    float sag = 0.0f, sagAtk = 0.001f, sagRel = 0.0001f, sagDepth = 0.35f;
    Biquad cab[9];
    float key = 0.0f, keyFall = 0.99f, gate = 0.0f, gateAtk = 0.1f, gateRel = 0.001f;
    int hold = 0, holdLen = 1200;
    float knobSm = 1.0f, gainSm = 0.7f, smooth = 0.001f;
    float lastTone = -1.0f, lastKnob = -1.0f, lastGain = -1.0f, makeupT = 1.0f, makeupSm = 1.0f;
    float master = 0.45f, masterT = 0.45f; // the master volume: how hard the power amp is pushed
    // Gain staging: the boost's level and each stage's gain, from its value
    // at gain 0 (a crunch channel) to its value at gain 1 (full lead
    // channel). Stage 2 carries most of it, as on a real high-gain preamp.
    float boostLevel = 1.3f, g1lo = 0.45f, g1hi = 1.7f, g2lo = 1.5f, g2hi = 12.0f, g3lo = 2.2f, g3hi = 4.2f;
    Rng rng{0x4155u};

    void init(float sampleRate, int which) {
        rate = std::max(sanitize(sampleRate), 8000.0f);
        orate = rate * float(kOver);
        variant = which;
        rng = Rng(which ? 0x77A1u : 0x4155u);
        tsLp.set(6000.0, rate);
        static const double qs[4] = {0.50980, 0.60134, 0.89998, 2.56292};
        for (int k = 0; k < 4; ++k) {
            up[k].lowpass(std::min(20000.0, 0.42 * rate), qs[k], orate);
            down[k].lowpass(std::min(20000.0, 0.42 * rate), qs[k], orate);
        }
        c1Hp.set(30.0, orate);
        c1Lp.set(12000.0, orate);
        c2Lp.set(11000.0, orate);
        c3Hp.set(40.0, orate);
        c3Lp.set(11000.0, orate);
        blockAtk = float(1.0 - std::exp(-1.0 / (0.002 * orate)));
        blockRel = float(1.0 - std::exp(-1.0 / (0.080 * orate)));
        resonance.peak(98.0, 1.1, 2.5, orate);
        sagAtk = float(1.0 - std::exp(-1.0 / (0.008 * orate)));
        sagRel = float(1.0 - std::exp(-1.0 / (0.180 * orate)));
        // The cab: closed-back 4x12, V30-type cones, close mic.
        cab[0].highpass(72.0, 0.8, rate);
        cab[1].peak(112.0, 1.3, 4.0, rate);
        cab[2].peak(420.0, 0.9, -1.0, rate);
        cab[3].peak(which ? 3000.0 : 2750.0, 1.0, 6.0, rate);
        cab[4].peak(3600.0, 3.0, -1.5, rate);
        cab[5].peak(which ? 4900.0 : 4600.0, 2.5, 3.0, rate);
        cab[6].lowpass(6800.0, 0.54, rate);
        cab[7].lowpass(6800.0, 1.31, rate);
        cab[8].lowpass(11000.0, 0.71, rate);
        keyFall = std::exp(-1.0f / (0.006f * rate));
        gateAtk = 1.0f - std::exp(-1.0f / (0.0004f * rate));
        gateRel = 1.0f - std::exp(-1.0f / (0.180f * rate));
        holdLen = int(0.025f * rate);
        smooth = 1.0f - std::exp(-1.0f / (0.02f * rate));
        lastTone = lastKnob = lastGain = -1.0f;
        setTone(0.5f);
        setVoice(1.0f, 0.8f);
        makeupSm = makeupT;
        master = masterT;
        reset();
    }

    void reset() {
        rlc.reset();
        tsHp.reset();
        tsLp.reset();
        tsMid.reset();
        brightCap.reset();
        for (auto &f : up)
            f.reset();
        for (auto &f : down)
            f.reset();
        for (OnePole *p : {&c1Hp, &c1Lp, &c2Hp, &c2Lp, &c3Hp, &c3Lp})
            p->reset();
        block = sag = 0.0f;
        for (Biquad *b : {&bass, &mid, &treble, &presence, &resonance})
            b->reset();
        for (auto &f : cab)
            f.reset();
        key = gate = 0.0f;
        hold = 0;
    }

    // tone 0..1: dark and woolly .. bright and scooped (the amp's TMB and
    // presence together).
    void setTone(float tone) {
        tone = sanitizeClamp(tone, 0.0f, 1.0f);
        if (std::fabs(tone - lastTone) < 0.01f)
            return;
        lastTone = tone;
        const double t = tone;
        // (Centred: at 0.5 the stack's shelves are flat; its mid dip stays.)
        bass.lowshelf(110.0, 2.0 - 4.0 * (t - 0.5), orate);
        mid.peak(variant ? 560.0 : 500.0, 0.75, -0.5 - 2.0 * t, orate);
        treble.highshelf(2400.0, 6.0 * (t - 0.5) + 0.5, orate);
        presence.highshelf(4200.0, 4.0 * (t - 0.5), orate);
    }

    // The guitar's volume knob and the amp's channel gain, per block. A pot
    // rolled back is a higher source impedance into the cable: the pickup's
    // resonance drops and flattens (darker). The crunch channel runs the
    // boost's mid hump lower and its low cut and the tight interstage cap
    // wider (the boost is for saturating, so it's eased off with the gain).
    void setVoice(float knob, float gain) {
        knob = sanitizeClamp(knob, 0.05f, 1.0f);
        gain = sanitizeClamp(gain, 0.0f, 1.0f);
        if (std::fabs(knob - lastKnob) < 0.01f && std::fabs(gain - lastGain) < 0.01f)
            return;
        lastKnob = knob;
        lastGain = gain;
        const double k2 = double(knob) * knob, g = gain;
        // (With a treble bleed on the pot, as most superstrats have: the
        // resonance flattens a little, its frequency barely moves.)
        rlc.lowpass(2200.0 + 200.0 * k2, 1.1 + 0.5 * k2, rate);
        tsHp.set(30.0 + 88.0 * g, rate);
        tsMid.peak(variant ? 820.0 : 760.0, 0.6, 2.0 + 6.0 * g, rate);
        c2Hp.set(50.0 + 84.0 * g, orate); // the small interstage cap: the low end never floods the next stage
        // A bright cap bypasses the gain pot's track: the further the gain is
        // down, the more of the treble it lets past.
        const float crunch = clampf((0.85f - gain) / 0.45f, 0.0f, 1.0f);
        brightCap.highshelf(3700.0, 6.0 * crunch, rate);
        // Crunch keeps its sustain the way a pushed amp does: the supply sags
        // deeper and the blocked grid recovers slower.
        sagDepth = 0.35f + 0.2f * crunch;
        blockRel = float(1.0 - std::exp(-1.0 / ((0.08 + 0.14 * crunch) * orate)));
        // The crunch channel's master is up: its crunch is the power amp's.
        masterT = 0.45f + 0.35f * clampf((0.85f - gain) / 0.45f, 0.0f, 1.0f);
        const float vol = knob * knob * (0.3f + 0.7f * knob);
        // Full chords, the knob back on the crunch channel, come out quieter
        // (the amp less saturated); made up, as the engineer rides the fader.
        makeupT = std::pow(1.0f / std::max(vol, 0.05f), 0.08f) * std::pow(0.85f / std::max(gain, 0.2f), 0.05f);
    }

    // One sample of a take. knob 0..1 the guitar's volume knob; gain 0..1 the
    // amp's gain.
    inline float step(float x, float knob, float gainKnob) {
        x = sanitizeClamp(x, -8.0f, 8.0f);
        knobSm += (knob - knobSm) * smooth;
        gainSm += (gainKnob - gainSm) * smooth;
        const float pu = rlc.step(x);
        // The gate's key: the guitar's own signal.
        key = std::max(std::fabs(pu), key * keyFall);
        // Hysteresis: opens at 1.2e-3, stays open down to 4e-4.
        if (key > (gate > 0.5f ? 4e-4f : 1.2e-3f)) {
            hold = holdLen;
        } else if (hold > 0) {
            --hold;
        }
        gate += ((hold > 0 ? 1.0f : 0.0f) - gate) * (hold > 0 ? gateAtk : gateRel);
        if (gate < 3e-3f && hold == 0)
            gate = 0.0f; // shut (-50 dB on its way down): exactly nothing, never a denormal tail

        // The volume knob (a 500k audio taper: well rolled back still keeps
        // some level) and the boost.
        const float vol = knobSm * knobSm * (0.3f + 0.7f * knobSm) / 1.0f;
        float b = tsHp.hp(pu * vol);
        b = brightCap.step(tsLp.lp(tsMid.step(b))) * boostLevel;
        b += 2.0e-6f * rng.bipolar(); // the first tube's hiss

        const float g1 = g1lo + (g1hi - g1lo) * gainSm;
        const float g2 = g2lo + (g2hi - g2lo) * gainSm * gainSm;
        const float g3 = g3lo + (g3hi - g3lo) * gainSm;
        const float bias1 = variant ? 0.22f : 0.18f, bias2 = 0.30f, bias3 = 0.24f;
        float acc = 0.0f;
        for (int k = 0; k < kOver; ++k) {
            float s = k == 0 ? b * float(kOver) : 0.0f;
            for (auto &f : up)
                s = f.step(s);
            // Stage 1.
            s = -(triode(g1 * s + bias1) - triode(bias1));
            s = c1Lp.lp(c1Hp.hp(s));
            // Stage 2, its grid blocking: conduction charges the coupling cap
            // and drags the bias down, so hard notes bloom and then sit.
            const float u2 = g2 * s + bias2 - 0.5f * block;
            const float over = std::max(0.0f, u2 - 0.7f);
            block += (over - block) * (over > block ? blockAtk : blockRel);
            s = -(triode(u2) - triode(bias2 - 0.5f * block));
            s = c2Lp.lp(c2Hp.hp(s));
            // Stage 3 (and its cathode follower into the tone stack).
            s = -(triode(g3 * s + bias3) - triode(bias3));
            s = c3Lp.lp(c3Hp.hp(s));
            // Tone stack.
            s = treble.step(mid.step(bass.step(s)));
            // Power amp: presence and resonance from the feedback loop,
            // push-pull (symmetric) clipping with the supply sagging.
            s = resonance.step(presence.step(s)) * master;
            const float gp = 1.15f * (1.0f - sagDepth * sag);
            s = clip3(gp * s * 1.6f) * (1.0f / 1.0f);
            const float as = std::fabs(s);
            sag += (as - sag) * (as > sag ? sagAtk : sagRel);
            for (auto &f : down)
                s = f.step(s);
            if (k == 0)
                acc = s;
        }
        float y = acc;
        for (auto &f : cab)
            y = f.step(y);
        makeupSm += (makeupT - makeupSm) * smooth;
        master += (masterT - master) * smooth;
        if (gate == 0.0f)
            return 0.0f;
        return sanitize(y * gate * makeupSm);
    }
};

// --- the rig: two takes, two amps, hard left and right ------------------------

struct DriveRig {
    DriveAmp amp[2];
    float rate = 48000.0f;
    int idle = 0;
    float level = 0.10f;
    float knobSm = 1.0f, gainSm = 0.8f; // what the amps are told, eased block by block

    void init(float sampleRate) {
        rate = std::max(sanitize(sampleRate), 8000.0f);
        amp[0].init(rate, 0);
        amp[1].init(rate, 1);
        idle = int(10.0f * rate);
    }
    void clear() {
        amp[0].reset();
        amp[1].reset();
        idle = int(10.0f * rate);
    }

    // inL: take A's guitar, inR: take B's. tone 0..1, gain 0..1, knob 0..1
    // (the volume knob: 1 for power chords, rolled back for full chords).
    void process(const float *inL, const float *inR, float *outL, float *outR, int n, float tone, float gain,
                 float knob) {
        float e = 0.0f;
        for (int i = 0; i < n; ++i)
            e += std::fabs(inL[i]) + std::fabs(inR[i]);
        idle = e > 1e-9f || !std::isfinite(e) ? 0 : idle + n;
        if (idle > int(0.5f * rate) && amp[0].gate < 1e-6f && amp[1].gate < 1e-6f)
            return;
        tone = sanitizeClamp(tone, 0.0f, 1.0f);
        gain = sanitizeClamp(gain, 0.0f, 1.0f);
        knob = sanitizeClamp(knob, 0.05f, 1.0f);
        amp[0].setTone(tone);
        amp[1].setTone(clampf(tone + 0.04f, 0.0f, 1.0f));
        const float k = 1.0f - std::exp(-float(n) / (0.03f * rate));
        knobSm += (knob - knobSm) * k;
        gainSm += (gain - gainSm) * k;
        amp[0].setVoice(knobSm, gainSm);
        amp[1].setVoice(knobSm, gainSm * 0.94f);
        for (int i = 0; i < n; ++i) {
            const float a = amp[0].step(inL[i], knob, gain) * level;
            const float b = amp[1].step(inR[i], knob, gain * 0.94f) * level;
            outL[i] += cleanguitar::softKnee(a, 0.86f, 0.12f);
            outR[i] += cleanguitar::softKnee(b, 0.86f, 0.12f);
        }
    }
};

} // namespace tf::drive
