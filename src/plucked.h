#pragma once

// Waveguide primitives the plucked world strings share (oud.h, kora.h,
// koto.h): a string's round trip as one fractional delay loop with fitted
// losses, a pluck written into it as a released triangle, and a body mode.
// Each instrument has its own excitation, string data and body on top.
//
// Header-only, allocation-free, fixed-size buffers.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "dsp.h"

namespace tf::plucked {

// A plucked string's travelling wave as one delay loop: the round trip is a
// fractional delay read by cubic Hermite (so slides glide), and the losses of
// a round trip are a gain and a one-pole low-pass, fitted to how long the
// fundamental and an upper partial take to fall 60 dB.
struct Loop {
    static constexpr int kSize = 4096;
    static constexpr uint32_t kMask = kSize - 1;
    float buf[kSize] = {};
    uint32_t w = 0;
    float d = 100, dTarget = 100;
    float g = 0.99f, c = 0.2f, lp = 0;
    float gScale = 1.0f, gScaleTarget = 1.0f;
    float hz = 110.0f;
    float grabMul = 1.0f;
    int grabLeft = 0;

    void clear() {
        std::memset(buf, 0, sizeof buf);
        lp = 0;
        w = 0;
        grabLeft = 0;
    }
    inline float tap(uint32_t i) const { return buf[(w - i) & kMask]; }
    inline float read(float dd) const {
        const float fl = std::floor(dd);
        const float t = dd - fl;
        const uint32_t i = uint32_t(fl);
        const float y0 = tap(i - 1), y1 = tap(i), y2 = tap(i + 1), y3 = tap(i + 2);
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + y1;
    }
    static float mag(float cc, float wv) {
        return (1.0f - cc) / std::sqrt(std::max(1e-12f, 1.0f - 2.0f * cc * std::cos(wv) + cc * cc));
    }
    // Fit the losses: t60 of the fundamental, t60hi at hiHz.
    void design(float f, float rate, float t60, float t60hi, float hiHz) {
        hz = clampf(f, 20.0f, rate * 0.3f);
        hiHz = clampf(std::max(hiHz, 2.0f * hz), 2.0f * hz, 0.42f * rate);
        const float w0 = kTwoPi * hz / rate, wh = kTwoPi * hiHz / rate;
        const float a0 = std::pow(10.0f, -3.0f / (std::max(t60, 0.02f) * hz));
        const float ah = std::pow(10.0f, -3.0f / (std::max(std::min(t60hi, t60), 0.01f) * hz));
        const float want = clampf(ah / a0, 0.02f, 1.0f);
        float lo = 0.0f, hi = 0.97f;
        for (int it = 0; it < 22; ++it) {
            const float mid = 0.5f * (lo + hi);
            if (mag(mid, wh) / mag(mid, w0) > want)
                lo = mid;
            else
                hi = mid;
        }
        c = 0.5f * (lo + hi);
        g = std::min(a0 / mag(c, w0), 0.99995f);
        retune(hz, rate);
    }
    // A new pitch with the same losses (a slide): only the delay moves.
    void retune(float f, float rate) {
        hz = clampf(f, 20.0f, rate * 0.3f);
        const float w0 = kTwoPi * hz / rate;
        const float pd = std::atan2(c * std::sin(w0), 1.0f - c * std::cos(w0)) / w0;
        dTarget = clampf(rate / hz - pd, 3.0f, float(kSize - 8));
    }
    void snap() { d = dTarget; }
    // A finger, nail or quill landing on the ringing string stops what rings
    // there, to `depth` of it over `seconds`: spread out, so it never steps.
    void grab(float depth, float seconds, float rate) {
        grabLeft = std::max(1, int(seconds * rate));
        grabMul = std::pow(clampf(depth, 0.01f, 1.0f), 1.0f / float(grabLeft));
    }
    // One sample: returns the wave arriving at the bridge, feeds `in` back.
    inline float tick(float in, float dGlide, float gGlide) {
        d += dGlide * (dTarget - d);
        gScale += gGlide * (gScaleTarget - gScale);
        if (grabLeft > 0) {
            gScale *= grabMul;
            --grabLeft;
        }
        const float x = read(d);
        lp = (1.0f - c) * x + c * lp;
        buf[w] = g * gScale * lp + in;
        w = (w + 1) & kMask;
        return x;
    }
};

// A pluck or a plectrum stroke: the string pulled into a triangle whose
// corner is the plucking point and released, written into the loop over one period (so it
// adds to whatever still rings instead of replacing it), its corner rounded
// by the finger, nail or plectrum.
struct Stroke {
    float len = 0, apex = 0, amp = 0, a = 1, lp = 0, t = -1;
    int wait = 0;
    void start(float period, float beta, float force, float roundHz, float rate, int delaySamples) {
        len = std::max(period, 4.0f);
        apex = clampf(beta, 0.02f, 0.5f) * len;
        amp = force;
        a = 1.0f - std::exp(-kTwoPi * clampf(roundHz, 200.0f, 0.45f * rate) / rate);
        t = 0;
        wait = std::max(0, delaySamples);
    }
    inline float next() {
        float target = 0;
        if (t >= 0) {
            if (wait > 0) {
                --wait;
            } else {
                target = amp * (t < apex ? t / apex : (len - t) / (len - apex));
                t += 1.0f;
                if (t >= len)
                    t = -1;
            }
        }
        lp += a * (target - lp);
        return lp;
    }
    bool busy() const { return t >= 0 || std::fabs(lp) > 1e-7f; }
};

// One body mode: a resonator with unity peak gain.
struct Mode {
    Svf f;
    float k = 1, gl = 0, gr = 0;
    void set(float hz, float q, float gain, float pan, float rate) {
        f.set(hz, q, rate);
        k = 1.0f / q;
        gl = gain * (1.0f - 0.5f * pan);
        gr = gain * (1.0f + 0.5f * pan);
    }
};

} // namespace tf::plucked
