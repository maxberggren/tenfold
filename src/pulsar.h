#pragma once

// Pulsar: a note that dissolves into rhythm.
//
// The sound is a stream of tiny plucked pings, and one number says what is
// heard: how many a second. At the note's own frequency they fuse into a
// tone whose pitch is the rate itself; slower, they come apart into a buzz,
// a flutter and then single hits, and the last stretch of the way down they
// are drawn onto the studio's beat, so the tone lands as a figure in time
// with the drums. Each ping rings at the note (an octave or two up, where a
// pluck speaks), so the hits of the rhythm still play it, and once they are
// separate they walk a chord of the key.
//
//   press   firm: the tone. Easing off lets it come apart; a light finger is
//           all rhythm
//   height  what it lands on: quarters, eighths, triplets or sixteenths (and
//           the edge of the tone)
//   fat     how long each hit rings: dry ticks to ringing plucks

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "dsp.h"

namespace tf::pulsar {

// The press at and above which it is all tone, and at and below which it is
// all rhythm.
constexpr float kPressTone = 0.48f;
constexpr float kPressRhythm = 0.15f;
// How far into the dissolve the beat starts drawing the hits to itself.
constexpr float kLockFrom = 0.86f;
// Hits a second under which they are heard one at a time.
constexpr float kSeparate = 22.0f;
constexpr int kArpSteps = 8;
constexpr int kGrains = 40;

inline float safeClamp(float v, float lo, float hi, float fallback) {
    return std::isfinite(v) ? clampf(v, lo, hi) : fallback;
}

// Hits to a beat, for a height on the pad.
inline int hitsPerBeat(float height) { return height < 0.25f ? 1 : height < 0.5f ? 2 : height < 0.75f ? 3 : 4; }

class PulsarVoice {
public:
    struct Control {
        float hz = 440.0f;
        float press = 0.55f;
        float height = 0.50f;
        float fat = 0.30f;
        float vel = 0.70f;
        bool gate = false;
        // The studio's clock at the block's first sample (a stopped clock,
        // beatsPerSample 0, lets the rhythm run free at the tempo).
        double beat = 0.0;
        double beatsPerSample = 0.0;
        double bpm = 120.0;
        // What the separate hits play, in semitones over the note, a step a
        // hit.
        float arp[kArpSteps] = {};
    };

    void init(float rate, uint32_t seed = 0x9015A2u) {
        m_rate = rate;
        (void)seed;
        m_dcL.r = m_dcR.r = std::exp(-kTwoPi * 16.0f / rate);
        silence();
    }

    void silence() {
        for (auto &g : m_grains)
            g.amp = 0.0f;
        m_dcL = DcBlock{0.0f, 0.0f, m_dcL.r};
        m_dcR = DcBlock{0.0f, 0.0f, m_dcR.r};
        m_env = 0.0f;
        m_phase = 1.0;
        m_dissolve = 0.0f;
        m_hitRate = 0.0f;
        m_count = 0;
        m_peak = 0.0f;
        m_quiet = 0;
        m_fresh = true;
        m_sleeping = true;
    }

    bool active() const { return !m_sleeping; }
    float peakLevel() const { return m_peak; }
    // Hits a second, now.
    float hitRate() const { return m_hitRate; }
    // 0: a tone, 1: a rhythm.
    float dissolve() const { return m_dissolve; }

    void render(float *outL, float *outR, int n, const Control &in, float gain = 1.0f) {
        const float hz = safeClamp(in.hz, 30.0f, m_rate * 0.2f, 440.0f);
        const float press = safeClamp(in.press, 0.0f, 1.0f, 0.5f);
        const float height = safeClamp(in.height, 0.0f, 1.0f, 0.5f);
        const float fat = safeClamp(in.fat, 0.0f, 1.0f, 0.3f);
        const float vel = safeClamp(in.vel, 0.05f, 1.0f, 0.7f);
        const bool gate = in.gate;
        const double bps = std::isfinite(in.beatsPerSample) && in.beatsPerSample > 0 ? in.beatsPerSample : 0.0;
        const double beat0 = std::isfinite(in.beat) ? in.beat : 0.0;
        const float bpm = safeClamp(float(in.bpm), 30.0f, 300.0f, 120.0f);

        if (gate && m_sleeping) {
            m_sleeping = false;
            m_quiet = 0;
        }
        if (m_sleeping) {
            std::fill(outL, outL + n, 0.0f);
            std::fill(outR, outR + n, 0.0f);
            return;
        }

        // How far it has come apart, for the press.
        const float u = clampf((kPressTone - press) / (kPressTone - kPressRhythm), 0.0f, 1.0f);
        const float wantDissolve = u * u * (3.0f - 2.0f * u);
        if (m_fresh) {
            m_dissolve = wantDissolve;
            m_phase = 1.0; // the first ping at once
            m_count = 0;
            m_fresh = false;
        }

        const int per = hitsPerBeat(height);
        const float gridRate = float(per) * bpm / 60.0f;
        const float aDissolve = 1.0f - std::exp(-1.0f / (0.14f * m_rate));
        const float aEnv = 1.0f - std::exp(-1.0f / ((gate ? 0.012f : 0.10f) * m_rate));
        const float aPull = 1.0f - std::exp(-1.0f / (0.045f * m_rate));
        const float logHz = std::log(hz), logGrid = std::log(gridRate);
        const float ringMax = lerpf(0.06f, 0.42f, fat);
        // Where a ping rings: the note, put up by octaves into the range a
        // pluck speaks in.
        float ringHz = hz;
        while (ringHz < 470.0f)
            ringHz *= 2.0f;
        const float bright = lerpf(0.10f, 0.50f, height);
        const float touch = 0.55f + 0.45f * vel;
        float blockPeak = 0.0f;

        for (int i = 0; i < n; ++i) {
            m_dissolve += (wantDissolve - m_dissolve) * aDissolve;
            m_env += ((gate ? 1.0f : 0.0f) - m_env) * aEnv;

            const float lock = bps > 0 ? clampf((m_dissolve - kLockFrom) / (1.0f - kLockFrom), 0.0f, 1.0f) : 0.0f;
            const float rate = std::exp(logHz + (logGrid - logHz) * m_dissolve);
            m_hitRate = rate;
            const double inc = double(rate) / double(m_rate);
            m_phase += inc;
            const double grid = (beat0 + double(i) * bps) * double(per);
            if (lock > 0.0f) {
                // Drawn onto the beat: the nearer to all rhythm, the harder.
                double err = (grid - std::floor(grid)) - (m_phase - std::floor(m_phase));
                err -= std::floor(err + 0.5);
                m_phase += double(lock * aPull) * err;
            }

            if (m_phase >= 1.0) {
                m_phase -= 1.0;
                if (m_env > 0.01f) {
                    const float apart = clampf((40.0f - rate) / (40.0f - kSeparate), 0.0f, 1.0f); // 0: fused, 1: single hits
                    // Which hit this is: its place on the beat while it is
                    // held there, or just the next one.
                    const long long idx = lock > 0.5f ? std::llround(grid) : m_count;
                    ++m_count;
                    float accent = 1.0f;
                    float semis = 0.0f;
                    if (apart > 0.0f) {
                        const long long inBeat = ((idx % per) + per) % per;
                        const long long beatNo = (idx - inBeat) / per;
                        const float a = inBeat == 0 ? (((beatNo % 4) + 4) % 4 == 0 ? 1.0f : 0.86f)
                                        : (per == 4 && inBeat == 2) ? 0.66f
                                                                    : 0.50f;
                        accent = lerpf(1.0f, a, apart);
                        if (apart > 0.5f)
                            semis = safeClamp(in.arp[((idx % kArpSteps) + kArpSteps) % kArpSteps], -24.0f, 36.0f, 0.0f);
                    }
                    // Fused, each ping is one of many stacked up; apart, it
                    // stands alone, so it is struck harder.
                    const float amp = m_env * touch * accent * lerpf(0.16f, 0.62f, apart);
                    const float tau = clampf(1.6f / rate, 0.0012f, ringMax);
                    const float pan = apart * 0.30f * std::sin(2.4f * float(idx % 64));
                    spawn(ringHz * std::exp2(semis / 12.0f), amp, tau, bright, pan, float(m_phase / inc));
                }
            }

            float sumL = 0.0f, sumR = 0.0f;
            for (auto &g : m_grains) {
                if (g.amp <= 0.0f)
                    continue;
                const float re = g.re * g.c - g.im * g.s;
                const float im = g.re * g.s + g.im * g.c;
                g.re = re;
                g.im = im;
                g.rise = std::min(1.0f, g.rise + g.riseInc);
                const float v = g.rise * (g.amp * im + g.amp2 * 2.0f * re * im);
                g.amp *= g.dec;
                g.amp2 *= g.dec2;
                if (g.amp < 2e-4f)
                    g.amp = 0.0f;
                sumL += v * g.gl;
                sumR += v * g.gr;
            }

            const float yL = fastTanh(m_dcL.step(sumL) * gain);
            const float yR = fastTanh(m_dcR.step(sumR) * gain);
            outL[i] = yL;
            outR[i] = yR;
            blockPeak = std::max(blockPeak, std::max(std::fabs(yL), std::fabs(yR)));
        }

        m_peak = std::max(blockPeak, m_peak * std::exp(-float(n) / (0.06f * m_rate)));
        if (!gate && blockPeak < 1.5e-4f && m_env < 1e-2f) {
            m_quiet += n;
            if (m_quiet > int(0.10f * m_rate))
                silence();
        } else {
            m_quiet = 0;
        }
    }

private:
    struct Grain {
        float re = 1, im = 0, c = 1, s = 0;
        float amp = 0, amp2 = 0, dec = 0, dec2 = 0;
        float rise = 0, riseInc = 0;
        float gl = 0.7071f, gr = 0.7071f;
    };

    // A ping: a sine from its zero, with its octave over it dying sooner.
    // `late` is how much of a sample ago it was due, so a tone's pings are
    // not held to whole samples.
    void spawn(float hz, float amp, float tau, float bright, float pan, float late) {
        Grain *g = &m_grains[0];
        for (auto &c : m_grains) {
            if (c.amp <= 0.0f) {
                g = &c;
                break;
            }
            if (c.amp < g->amp)
                g = &c;
        }
        hz = clampf(hz, 40.0f, m_rate * 0.22f);
        const float w = kTwoPi * hz / m_rate;
        late = clampf(late, 0.0f, 1.0f);
        g->c = std::cos(w);
        g->s = std::sin(w);
        g->re = std::cos(w * late);
        g->im = std::sin(w * late);
        g->dec = std::exp(-1.0f / (tau * m_rate));
        g->dec2 = std::exp(-1.0f / (0.45f * tau * m_rate));
        g->amp = amp;
        g->amp2 = amp * bright;
        g->riseInc = 2.0f * hz / m_rate;
        g->rise = g->riseInc * late;
        g->gl = std::sqrt(0.5f * (1.0f - pan));
        g->gr = std::sqrt(0.5f * (1.0f + pan));
    }

    float m_rate = 48000.0f;
    Grain m_grains[kGrains];
    DcBlock m_dcL, m_dcR;
    double m_phase = 1.0;
    float m_env = 0.0f;
    float m_dissolve = 0.0f;
    float m_hitRate = 0.0f;
    float m_peak = 0.0f;
    long long m_count = 0;
    int m_quiet = 0;
    bool m_fresh = true;
    bool m_sleeping = true;
};

} // namespace tf::pulsar
