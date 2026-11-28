#pragma once

// Helix: a note that rises forever without ever getting higher.
//
// The note itself is an ordinary one, in tune: a fundamental and a sparse
// lattice of its harmonics, every one a root, a fifth or a ninth (2^a 3^b),
// so that whichever of them rings out is at home in a major key and a minor
// one. What moves is the light on them. A spiral of narrow resonances, spaced
// a little over an octave apart, climbs through the lattice in log frequency
// and lights each harmonic as it passes; each resonance fades in at the
// bottom of a fixed window and out at the top, so there is always one
// arriving as one leaves, and the climb never ends: the Shepard-Risset
// illusion, played on a note's overtones rather than its pitch.
//
//   press   how fast the spiral turns (and how bright it burns)
//   height  which way: the upper half rises, the lower half sinks, the middle
//           holds still
//   fat     how wide each resonance is: a fingertip picks single overtones
//           out like a singer's, a flat finger smooths them into one long
//           brightening
//   a slide the spiral runs ahead while the pitch moves, so a note can feel
//           as though it climbs and still land lower
//
// Each resonance also carries a breath of noise at its own frequency, and
// leans to its own side, so the climb winds between the speakers.

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "aeolian.h"
#include "dsp.h"

namespace tf::helix {

struct PartialSpec {
    int h;        // harmonic number
    float lit;    // how much the spiral lights it (0: body only)
    float floor;  // its level with no light on it
};

// The lattice: roots, fifths and ninths, and under them a trace of the fifth
// and seventh harmonics for the warmth of a natural tone (never lit).
static constexpr PartialSpec kPartials[] = {
    {1, 0.30f, 1.000f},  {2, 1.0f, 0.300f},   {3, 1.0f, 0.130f},   {4, 1.0f, 0.085f},  {5, 0.0f, 0.040f},
    {6, 1.0f, 0.045f},   {7, 0.0f, 0.016f},   {8, 1.0f, 0.030f},   {9, 1.0f, 0.022f},  {12, 1.0f, 0.016f},
    {16, 1.0f, 0.011f},  {18, 1.0f, 0.009f},  {24, 1.0f, 0.006f},  {32, 1.0f, 0.004f}, {36, 1.0f, 0.0035f},
    {48, 1.0f, 0.0025f}, {64, 1.0f, 0.0018f}, {72, 1.0f, 0.0015f}, {96, 1.0f, 0.001f},
};
static constexpr int kPartialCount = int(sizeof kPartials / sizeof kPartials[0]);

// The spiral, in octaves above 100 Hz: the window the resonances cross, and
// how far apart they stand (not an octave, or every octave of the root would
// light at once and nothing would seem to climb).
constexpr float kRefHz = 100.0f;
constexpr float kWindowLo = 0.25f;   // ~119 Hz
constexpr float kWindowHi = 6.45f;   // ~8.7 kHz
constexpr float kSpacing = 1.37f;
constexpr int kPeaks = 6;

// How fast it turns, octaves a second, at the lightest and hardest press with
// the finger at the top or bottom of the pad, and how much a slide adds.
constexpr float kSpeedSoft = 0.045f;
constexpr float kSpeedHard = 0.80f;
constexpr float kSpeedGlide = 1.6f;

inline float safeClamp(float v, float lo, float hi, float fallback) {
    return std::isfinite(v) ? clampf(v, lo, hi) : fallback;
}

class HelixVoice {
public:
    struct Control {
        float hz = 440.0f;
        float press = 0.55f;
        float height = 0.50f;
        float fat = 0.30f;
        float vel = 0.70f;
        bool gate = false;
    };

    void init(float rate, uint32_t seed = 0x4E11Cu) {
        m_rate = rate;
        m_seed = seed ? seed : 1u;
        m_rng = Rng(m_seed);
        m_halo.init(rate);
        m_dcL.r = m_dcR.r = std::exp(-kTwoPi * 16.0f / rate);
        silence();
    }

    void silence() {
        for (int p = 0; p < kPartialCount; ++p) {
            m_re[p] = 1.0f;
            m_im[p] = 0.0f;
            m_ampL[p] = m_ampR[p] = 0.0f;
            m_tgtL[p] = m_tgtR[p] = 0.0f;
        }
        for (auto &f : m_air)
            f.reset();
        for (int k = 0; k < kPeaks; ++k)
            m_airL[k] = m_airR[k] = 0.0f;
        m_halo.clear();
        m_dcL = DcBlock{0.0f, 0.0f, m_dcL.r};
        m_dcR = DcBlock{0.0f, 0.0f, m_dcR.r};
        m_env = 0.0f;
        m_press = 0.0f;
        m_height = 0.5f;
        m_fat = 0.3f;
        m_speed = 0.0f;
        m_glide = 0.0f;
        m_onset = 0.0f;
        m_peak = 0.0f;
        m_quiet = 0;
        m_sub = 0;
        m_fresh = true;
        m_sleeping = true;
    }

    bool active() const { return !m_sleeping; }
    float peakLevel() const { return m_peak; }
    // The spiral's turning, octaves a second (positive: rising).
    float speed() const { return m_speed; }
    // Where the lowest resonance stands, octaves above kRefHz.
    float phase() const { return m_phase; }

    void render(float *outL, float *outR, int n, const Control &in, float gain = 1.0f) {
        const float targetHz = safeClamp(in.hz, 40.0f, m_rate * 0.24f, 440.0f);
        const float targetPress = safeClamp(in.press, 0.0f, 1.0f, 0.5f);
        const float targetHeight = safeClamp(in.height, 0.0f, 1.0f, 0.5f);
        const float targetFat = safeClamp(in.fat, 0.0f, 1.0f, 0.3f);
        const float vel = safeClamp(in.vel, 0.05f, 1.0f, 0.7f);
        const bool gate = in.gate;

        if (gate && m_sleeping) {
            m_sleeping = false;
            m_quiet = 0;
        }
        if (m_sleeping) {
            std::fill(outL, outL + n, 0.0f);
            std::fill(outR, outR + n, 0.0f);
            return;
        }

        if (m_fresh) {
            m_rng = Rng(m_seed);
            m_hz = m_prevHz = targetHz;
            m_press = targetPress;
            m_height = targetHeight;
            m_fat = targetFat;
            // Each voice enters the spiral somewhere of its own, so a chord's
            // climbs never move in step.
            m_phase = kWindowLo + kSpacing * m_rng.unit();
            m_wraps = int(m_rng.next() & 7u);
            for (int p = 0; p < kPartialCount; ++p) {
                const float a = kTwoPi * m_rng.unit();
                m_re[p] = std::cos(a);
                m_im[p] = std::sin(a);
                m_drift[p] = m_rng.bipolar();
                m_driftTgt[p] = m_rng.bipolar();
            }
            m_fresh = false;
            m_sub = 0;
        }
        if (gate && !m_prevGate)
            m_onset = 1.0f;
        m_prevGate = gate;

        const float invRate = 1.0f / m_rate;
        const float dtSub = 16.0f * invRate;
        const float aCtrl = 1.0f - std::exp(-1.0f / (0.020f * m_rate));
        const float aHz = 1.0f - std::exp(-1.0f / (0.004f * m_rate));
        const float aAmp = 1.0f - std::exp(-1.0f / (0.006f * m_rate));
        const float attack = lerpf(0.110f, 0.035f, clampf(0.6f * vel + 0.4f * targetPress, 0.0f, 1.0f));
        const float aEnv = 1.0f - std::exp(-1.0f / ((gate ? attack : 0.30f) * m_rate));
        const float onsetDec = std::exp(-1.0f / (0.060f * m_rate));
        float blockPeak = 0.0f;

        for (int i = 0; i < n; ++i) {
            m_hz += (targetHz - m_hz) * aHz;
            m_press += (targetPress - m_press) * aCtrl;
            m_height += (targetHeight - m_height) * aCtrl;
            m_fat += (targetFat - m_fat) * aCtrl;
            m_env += ((gate ? 1.0f : 0.0f) - m_env) * aEnv;
            m_onset *= onsetDec;

            if (m_sub == 0)
                control(dtSub);
            m_sub = (m_sub + 1) & 15;

            float sumL = 0.0f, sumR = 0.0f;
            for (int p = 0; p < m_live; ++p) {
                const float re = m_re[p] * m_cos[p] - m_im[p] * m_sin[p];
                const float im = m_re[p] * m_sin[p] + m_im[p] * m_cos[p];
                m_re[p] = re;
                m_im[p] = im;
                m_ampL[p] += (m_tgtL[p] - m_ampL[p]) * aAmp;
                m_ampR[p] += (m_tgtR[p] - m_ampR[p]) * aAmp;
                sumL += re * m_ampL[p];
                sumR += re * m_ampR[p];
            }

            // The breath each resonance carries.
            const float noise = m_rng.bipolar();
            for (int k = 0; k < kPeaks; ++k) {
                if (m_airL[k] + m_airR[k] < 1e-6f)
                    continue;
                const float b = m_air[k].step(noise).band;
                sumL += b * m_airL[k];
                sumR += b * m_airR[k];
            }

            float hL = 0.0f, hR = 0.0f;
            m_halo.process(sumL, sumR, hL, hR, 0.26f, 0.46f);
            const float yL = fastTanh(m_dcL.step(hL) * gain * m_level);
            const float yR = fastTanh(m_dcR.step(hR) * gain * m_level);
            outL[i] = yL;
            outR[i] = yR;
            blockPeak = std::max(blockPeak, std::max(std::fabs(yL), std::fabs(yR)));
        }

        m_peak = std::max(blockPeak, m_peak * std::exp(-float(n) / (0.06f * m_rate)));
        if (!gate && blockPeak < 1.5e-4f && m_env < 1e-3f) {
            m_quiet += n;
            if (m_quiet > int(0.24f * m_rate))
                silence();
        } else {
            m_quiet = 0;
        }
    }

private:
    // The fixed window every resonance fades through: a raised cosine across
    // the whole span, flat in the middle.
    static float window(float x) {
        const float u = (x - kWindowLo) / (kWindowHi - kWindowLo);
        if (u <= 0.0f || u >= 1.0f)
            return 0.0f;
        const float edge = clampf(std::min(u, 1.0f - u) / 0.30f, 0.0f, 1.0f);
        return edge * edge * (3.0f - 2.0f * edge);
    }

    void control(float dt) {
        // Which way and how fast: the middle of the pad holds still.
        const float lean = 2.0f * m_height - 1.0f;
        const float a = clampf((std::fabs(lean) - 0.10f) / 0.62f, 0.0f, 1.0f);
        const float amount = a * a * (3.0f - 2.0f * a) * (lean < 0.0f ? -1.0f : 1.0f);

        const float dLog = std::fabs(std::log2(std::max(m_hz, 20.0f) / std::max(m_prevHz, 20.0f))) / dt;
        m_prevHz = m_hz;
        m_glide = std::max(clampf(dLog * 0.22f, 0.0f, 1.0f), m_glide * std::exp(-dt / 0.14f));

        const float want =
            amount * (kSpeedSoft + (kSpeedHard - kSpeedSoft) * std::pow(m_press, 1.6f) + kSpeedGlide * m_glide);
        m_speed += (want - m_speed) * (1.0f - std::exp(-dt / 0.16f));
        m_phase += m_speed * dt;
        while (m_phase >= kWindowLo + kSpacing) {
            m_phase -= kSpacing;
            ++m_wraps;
        }
        while (m_phase < kWindowLo) {
            m_phase += kSpacing;
            --m_wraps;
        }

        // Each resonance: where it stands, how much of the window it has, and
        // the side it leans to (its own, for as long as it lives).
        const float hiReg = clampf(std::log2(std::max(m_hz, 80.0f) / 520.0f) / 1.8f, 0.0f, 1.0f);
        const float sigma = lerpf(0.075f, 0.30f, m_fat);
        const float invSigma = 1.0f / sigma;
        float pos[kPeaks], win[kPeaks], gl[kPeaks], gr[kPeaks];
        const float airLevel = m_env * lerpf(1.0f, 0.55f, hiReg) *
                               (0.020f * lerpf(1.5f, 0.7f, m_press) + 0.050f * std::min(std::fabs(m_speed), 1.0f) +
                                0.045f * m_onset);
        for (int k = 0; k < kPeaks; ++k) {
            pos[k] = m_phase + kSpacing * float(k);
            win[k] = window(pos[k]);
            const float pan = 0.80f * std::sin(2.399963f * float(k - m_wraps));
            gl[k] = std::sqrt(0.5f * (1.0f - pan));
            gr[k] = std::sqrt(0.5f * (1.0f + pan));
            const float hz = kRefHz * std::exp2(pos[k]);
            // Dimmer toward the top, where the ear is sharpest.
            const float tilt = std::pow(std::max(hz / 900.0f, 1.0f), -0.45f);
            m_air[k].set(clampf(hz, 60.0f, m_rate * 0.40f), 5.5f, m_rate);
            m_airL[k] = airLevel * win[k] * tilt * gl[k];
            m_airR[k] = airLevel * win[k] * tilt * gr[k];
        }

        // Each harmonic: its own level, and whatever light falls on it.
        const float litGain = (0.24f + 0.32f * m_press) * lerpf(1.0f, 0.62f, hiReg) * lerpf(1.0f, 0.80f, m_fat);
        const float driftStep = 1.0f - std::exp(-dt / 0.30f);
        m_live = 0;
        for (int p = 0; p < kPartialCount; ++p) {
            const PartialSpec &ps = kPartials[p];
            const float h = float(ps.h);
            // A hair of stiffness, so the waveform never stands still.
            const float hz = m_hz * h * (1.0f + 1.6e-6f * h * h);
            if (hz >= m_rate * 0.42f)
                break;
            m_live = p + 1;
            const float w = kTwoPi * hz / m_rate;
            m_cos[p] = std::cos(w);
            m_sin[p] = std::sin(w);
            // Keep the rotation on the unit circle.
            const float mag2 = m_re[p] * m_re[p] + m_im[p] * m_im[p];
            const float fix = 1.5f - 0.5f * mag2;
            m_re[p] *= fix;
            m_im[p] *= fix;

            if (m_rng.unit() < dt * 1.8f)
                m_driftTgt[p] = m_rng.bipolar();
            m_drift[p] += (m_driftTgt[p] - m_drift[p]) * driftStep;

            const float x = std::log2(hz / kRefHz);
            const float tilt = std::pow(std::max(hz / 900.0f, 1.0f), -0.45f);
            float litL = 0.0f, litR = 0.0f;
            if (ps.lit > 0.0f) {
                for (int k = 0; k < kPeaks; ++k) {
                    const float u = (x - pos[k]) * invSigma;
                    const float g = 1.0f / (1.0f + u * u);
                    const float e = win[k] * g * g;
                    litL += e * gl[k];
                    litR += e * gr[k];
                }
            }
            const float body = ps.floor * (1.0f + (p == 0 ? 0.05f : 0.20f) * m_drift[p]) * 0.7071f;
            const float lit = ps.lit * litGain * tilt;
            m_tgtL[p] = m_env * (body + lit * litL);
            m_tgtR[p] = m_env * (body + lit * litR);
        }
        for (int p = m_live; p < kPartialCount; ++p)
            m_tgtL[p] = m_tgtR[p] = m_ampL[p] = m_ampR[p] = 0.0f;

        // Louder with the press, and evened out across the neck.
        const float reg = std::pow(clampf(m_hz / 440.0f, 0.3f, 3.0f), -0.20f) * lerpf(1.0f, 0.86f, hiReg);
        m_level = 0.42f * reg * (0.55f + 0.45f * std::pow(m_press, 0.8f));
    }

    float m_rate = 48000.0f;
    uint32_t m_seed = 0x4E11Cu;
    Rng m_rng;
    float m_re[kPartialCount] = {}, m_im[kPartialCount] = {};
    float m_cos[kPartialCount] = {}, m_sin[kPartialCount] = {};
    float m_ampL[kPartialCount] = {}, m_ampR[kPartialCount] = {};
    float m_tgtL[kPartialCount] = {}, m_tgtR[kPartialCount] = {};
    float m_drift[kPartialCount] = {}, m_driftTgt[kPartialCount] = {};
    Svf m_air[kPeaks];
    float m_airL[kPeaks] = {}, m_airR[kPeaks] = {};
    aeolian::GlassHalo m_halo;
    DcBlock m_dcL, m_dcR;

    float m_hz = 440.0f, m_prevHz = 440.0f;
    float m_press = 0.0f, m_height = 0.5f, m_fat = 0.3f;
    float m_env = 0.0f;
    float m_phase = kWindowLo;
    float m_speed = 0.0f;
    float m_glide = 0.0f;
    float m_onset = 0.0f;
    float m_level = 0.3f;
    float m_peak = 0.0f;
    int m_wraps = 0;
    int m_live = 0;
    int m_sub = 0;
    int m_quiet = 0;
    bool m_prevGate = false;
    bool m_fresh = true;
    bool m_sleeping = true;
};

} // namespace tf::helix
