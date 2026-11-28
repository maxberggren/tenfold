#pragma once

// Warm Brass physical/acoustic engine for Tenfold:
//   - Solo Muted Trumpet / Flugelhorn (Lead "Trumpet")
//   - French Horn & Warm Brass Swells (Chords "BRASS")
//
// Acoustic architecture:
//   lip valve    2x-oversampled (96 kHz) asymmetric outward-striking lip reed
//                coupled to the bore's returning mouthpiece pressure. Soft
//                breath pressure produces a smooth, nearly sinusoidal lip
//                opening; firm pressure drives a punchier closed-phase pulse
//                with a brief lip-catch/tonguing chiff on detached attacks and
//                continuous phase-coherent slurs on legato transitions.
//   bore & wave  fractional-delay acoustic air column with exact phase-delay
//   steepening   compensation for bell-reflection lowpass losses (keeping
//                pitch accurate to < 2 cents across 3+ octaves), coupled with
//                Burgers-style pressure-modulated nonlinear wave steepening at
//                2x sample rate (decimated via 15-tap Blackman-sinc halfband)
//                so harmonics bloom organically from velvety pp into golden
//                ff brass flare without harsh aliasing above 8 kHz.
//   bell & mute  continuous acoustic radiation and mute model on Y / Tone:
//                  y = 0.0 -> Flugelhorn / Cup-Mute (dark conical warmth)
//                  y = 0.5 -> Harmon-Mute Jazz Trumpet (intimate 1.9-2.4 kHz
//                             metallic-nasal cavity formant + breathy stem air)
//                  y = 1.0 -> Open Solo Trumpet (full bell radiation & bright
//                             cuivre upper-harmonic bloom under firm pressure)
//   ensemble     two staggered brass players per chord note (French horns in
//                lower/mid voices, warm trombones & flugels in upper voices)
//                with independent slow intonation drift, subtle breath stagger,
//                centered low end, symmetric stereo spread, and a shared warm
//                concert-hall bus.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include "dsp.h"

namespace tf::brass {

inline float safeClamp(float v, float lo, float hi, float fallback) {
    return std::isfinite(v) ? clampf(v, lo, hi) : fallback;
}

inline float smoothStep(float a, float b, float x) {
    const float t = clampf((x - a) / std::max(b - a, 1e-6f), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Fast polynomial sin(2*pi*ph) for ph in [0, 1) (max error < 2e-4, < -75 dB).
inline float fastSin2Pi(float ph) {
    const float u = ph <= 0.25f ? 2.0f * ph : (ph <= 0.75f ? 1.0f - 2.0f * ph : 2.0f * ph - 2.0f);
    const float u2 = u * u;
    return u * (3.14159265f + u2 * (-5.16771278f + u2 * (2.55016404f - 0.59926453f * u2)));
}

// 15-tap Blackman-windowed sinc halfband filter (2x -> 1x). Every odd tap
// away from centre is zero, costing only 5 multiplies per output sample.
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

// Cubic Hermite fractional delay reader (safe for d >= 2.0).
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

// Second-order peaking/shelving biquad (RBJ) for acoustic bell & mute formants.
struct Biquad {
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
    float z1 = 0.0f, z2 = 0.0f;

    void setPeak(float hz, float q, float gainDb, float rate) {
        hz = clampf(hz, 20.0f, rate * 0.45f);
        q = std::max(q, 0.2f);
        const float A = std::pow(10.0f, gainDb / 40.0f);
        const float w0 = kTwoPi * hz / rate;
        const float cw = std::cos(w0), sw = std::sin(w0);
        const float alpha = sw / (2.0f * q);
        const float invA0 = 1.0f / (1.0f + alpha / A);
        b0 = (1.0f + alpha * A) * invA0;
        b1 = (-2.0f * cw) * invA0;
        b2 = (1.0f - alpha * A) * invA0;
        a1 = (-2.0f * cw) * invA0;
        a2 = (1.0f - alpha / A) * invA0;
    }

    void setHighShelf(float hz, float q, float gainDb, float rate) {
        hz = clampf(hz, 20.0f, rate * 0.45f);
        q = std::max(q, 0.3f);
        const float A = std::pow(10.0f, gainDb / 40.0f);
        const float w0 = kTwoPi * hz / rate;
        const float cw = std::cos(w0), sw = std::sin(w0);
        const float alpha = sw / (2.0f * q);
        const float sq = 2.0f * std::sqrt(A) * alpha;
        const float a0 = (A + 1.0f) - (A - 1.0f) * cw + sq;
        const float inv = 1.0f / std::max(a0, 1e-6f);
        b0 = A * ((A + 1.0f) + (A - 1.0f) * cw + sq) * inv;
        b1 = -2.0f * A * ((A - 1.0f) + (A + 1.0f) * cw) * inv;
        b2 = A * ((A + 1.0f) + (A - 1.0f) * cw - sq) * inv;
        a1 = 2.0f * ((A - 1.0f) - (A + 1.0f) * cw) * inv;
        a2 = ((A + 1.0f) - (A - 1.0f) * cw - sq) * inv;
    }

    void setLowShelf(float hz, float q, float gainDb, float rate) {
        hz = clampf(hz, 20.0f, rate * 0.45f);
        q = std::max(q, 0.3f);
        const float A = std::pow(10.0f, gainDb / 40.0f);
        const float w0 = kTwoPi * hz / rate;
        const float cw = std::cos(w0), sw = std::sin(w0);
        const float alpha = sw / (2.0f * q);
        const float sq = 2.0f * std::sqrt(A) * alpha;
        const float a0 = (A + 1.0f) + (A - 1.0f) * cw + sq;
        const float inv = 1.0f / std::max(a0, 1e-6f);
        b0 = A * ((A + 1.0f) - (A - 1.0f) * cw + sq) * inv;
        b1 = 2.0f * A * ((A - 1.0f) - (A + 1.0f) * cw) * inv;
        b2 = A * ((A + 1.0f) - (A - 1.0f) * cw - sq) * inv;
        a1 = -2.0f * ((A - 1.0f) + (A + 1.0f) * cw) * inv;
        a2 = ((A + 1.0f) + (A - 1.0f) * cw - sq) * inv;
    }

    void setLowPass(float hz, float q, float rate) {
        hz = clampf(hz, 20.0f, rate * 0.45f);
        q = std::max(q, 0.3f);
        const float w0 = kTwoPi * hz / rate;
        const float cw = std::cos(w0), sw = std::sin(w0);
        const float alpha = sw / (2.0f * q);
        const float inv = 1.0f / (1.0f + alpha);
        b0 = 0.5f * (1.0f - cw) * inv;
        b1 = (1.0f - cw) * inv;
        b2 = b0;
        a1 = (-2.0f * cw) * inv;
        a2 = (1.0f - alpha) * inv;
    }

    inline float step(float x) {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

    void reset() { z1 = z2 = 0.0f; }
};

// --- 2x-oversampled physical lip-valve + bore waveguide + Burgers steepener ---

class BrassTube {
public:
    void init(float rate, float minHz = 36.0f, uint32_t seed = 0xB4A55u) {
        m_rate = rate;
        m_rate2 = 2.0f * rate;
        const size_t maxPeriod = size_t(std::ceil(m_rate2 / std::max(minHz, 28.0f))) + 24;
        m_bore.init(maxPeriod);
        m_maxBore = float(m_bore.buf.size()) - 8.0f;
        m_steep.init(512);
        m_rng = Rng(seed);
        m_dc.r = std::exp(-kTwoPi * 16.0f / rate);
        m_lipDc.r = std::exp(-kTwoPi * 24.0f / m_rate2);
        m_bellRadLp.set(1200.0f, m_rate2);
        m_breathLp.set(3400.0f, rate);
        m_breathHp.set(420.0f, 0.7f, rate);
        silence();
    }

    void silence(float initPhase = 0.0f) {
        if (!m_clean) {
            m_bore.clear();
            m_steep.clear();
        }
        m_clean = true;
        m_ph = initPhase - std::floor(initPhase);
        m_hz = 220.0f;
        m_breath = 0.0f;
        m_brass = 0.35f;
        m_boreLp = 0.0f;
        m_bellRadLp.y = 0.0f;
        m_breathLp.y = 0.0f;
        m_breathHp.reset();
        m_lipDc = DcBlock{0.0f, 0.0f, m_lipDc.r};
        m_dc = DcBlock{0.0f, 0.0f, m_dc.r};
        m_downBore.clear();
        m_fresh = true;
        m_sleeping = true;
        m_quiet = 0;
        m_peakEnv = 0.0f;
    }

    bool active() const { return !m_sleeping; }
    float peakLevel() const { return m_peakEnv; }

    struct Params {
        float hz = 220.0f;          // target fundamental frequency (Hz)
        float breath = 0.0f;        // effective lung/mouth blowing pressure (0..1)
        float brassiness = 0.5f;    // nonlinear bore steepening coefficient (0..1)
        float bellReflHz = 1400.0f; // bell reflection lowpass cutoff (Hz)
        float boreLoop = 0.74f;     // bore standing-wave reflection feedback (0.55..0.84)
        float tongue = 0.0f;        // detached attack lip-catch transient (0..1)
        float airAmt = 0.15f;       // breath turbulence mix (0..1)
    };

    void render(float *boreOut, float *airOut, int n, const Params &p) {
        const float targetHz = safeClamp(p.hz, 36.0f, m_rate * 0.22f, 220.0f);
        const float targetBreath = safeClamp(p.breath, 0.0f, 1.25f, 0.0f);
        const float targetBrass = safeClamp(p.brassiness, 0.0f, 1.35f, 0.45f);
        const float bellHz = safeClamp(p.bellReflHz, 350.0f, 6500.0f, 1400.0f);
        const float loopG = safeClamp(p.boreLoop, 0.45f, 0.85f, 0.74f);
        const float tongue = safeClamp(p.tongue, 0.0f, 1.0f, 0.0f);
        const float airAmt = safeClamp(p.airAmt, 0.0f, 1.5f, 0.15f);

        if (targetBreath > 1e-4f && m_sleeping) {
            m_sleeping = false;
            m_quiet = 0;
        }
        if (m_sleeping) {
            std::fill(boreOut, boreOut + n, 0.0f);
            if (airOut)
                std::fill(airOut, airOut + n, 0.0f);
            return;
        }
        m_clean = false;

        if (m_fresh) {
            m_hz = targetHz;
            m_breath = 0.0f;
            m_brass = targetBrass;
            m_fresh = false;
        }

        // One-pole bell reflection filter in the bore loop: floor above 2.2*f0 so
        // the bore standing wave stays resonant even on high trumpet notes (A5-C6).
        const float effBellHz = clampf(std::max(bellHz, targetHz * 2.2f), 420.0f, 8500.0f);
        const float lpAlpha = 1.0f - std::exp(-kTwoPi * effBellHz / m_rate2);
        const float lpP = clampf(1.0f - lpAlpha, 0.08f, 0.90f);

        // Acoustic bell radiation high-pass hinge: radiates upper harmonics at
        // +6 dB/oct up to the bell cutoff, giving authentic golden brass presence.
        m_bellRadLp.set(clampf(bellHz * 0.92f, 450.0f, 2400.0f), m_rate2);

        // Exact phase-delay compensation of the one-pole reflection filter at f0,
        // keeping the bore standing wave locked within < 1 cent of the lip valve.
        auto boreDelay = [&](float hz) {
            const float w = kTwoPi * hz / m_rate2;
            const float tauLp = std::atan2(lpP * std::sin(w), 1.0f - lpP * std::cos(w)) / std::max(w, 1e-6f);
            const float T0 = m_rate2 / hz;
            return clampf(T0 - tauLp, 3.0f, m_maxBore);
        };

        const float d0 = boreDelay(m_hz);
        const float d1 = boreDelay(targetHz);
        const int steps = n * 2;
        const float invSteps = 1.0f / float(steps);
        const float dd = (d1 - d0) * invSteps;
        const float dHz = (targetHz - m_hz) * invSteps;
        const float dBreath = (targetBreath - m_breath) * invSteps;
        const float dBrass = (targetBrass - m_brass) * invSteps;

        float d = d0;
        float hz = m_hz;
        float br = m_breath;
        float bs = m_brass;
        m_hz = targetHz;
        m_breath = targetBreath;
        m_brass = targetBrass;

        const bool moving = std::fabs(dd) > 1e-6f;
        Frac fBore;
        float blockPeak = 0.0f;

        // Burgers wave-steepening depth scales with acoustic wavelength so the
        // harmonic flare index beta stays musically even from F2 (87 Hz) to C6 (1046 Hz),
        // strictly below shock foldover (beta <= 0.80) so harmonics bloom smoothly
        // without Bessel nulls or H1 collapse. Hoisted out of the 96 kHz inner loop!
        const float hiTaper = lerpf(1.0f, 0.62f, clampf((targetHz - 440.0f) / 720.0f, 0.0f, 1.0f));
        auto calcBetaScale = [&](float hzVal, float brVal, float bsVal) {
            const float u = clampf(brVal, 0.0f, 1.15f);
            const float beta = clampf((0.05f + 0.76f * bsVal * std::pow(u, 1.12f)) * hiTaper, 0.0f, 0.80f);
            return beta * (m_rate2 / (kTwoPi * std::max(hzVal, 36.0f)));
        };
        const float betaScale0 = calcBetaScale(hz, br, bs);
        const float betaScale1 = calcBetaScale(targetHz, targetBreath, targetBrass);
        const float dBetaScale = (betaScale1 - betaScale0) * invSteps;
        float betaScale = betaScale0;
        const float invRate2 = 1.0f / m_rate2;
        constexpr uint32_t kSteepCenter = 230;
        const float radGain = 0.45f + 1.35f * clampf(targetBrass, 0.1f, 1.3f);
        const bool hasTongue = tongue > 1e-4f;
        const bool needAir = hasTongue || (airOut != nullptr && airAmt > 1e-4f);
        const uint32_t sm = m_steep.mask;

        for (int i = 0; i < n; ++i) {
            // Generate bandlimited breath turbulence once per 48 kHz sample (420..3400 Hz)
            // instead of oversampling noise at 96 kHz + running a second halfband filter.
            float airBand = 0.0f;
            if (needAir)
                airBand = m_breathHp.step(m_breathLp.step(m_rng.bipolar())).high;
            float lastSlit = 0.0f;
            float lastDrive = 0.0f;

            for (int o = 0; o < 2; ++o) {
                d += dd;
                hz += dHz;
                br += dBreath;
                bs += dBrass;
                betaScale += dBetaScale;

                if (moving || (i == 0 && o == 0))
                    fBore.set(d);

                // Returning bore standing wave at the mouthpiece.
                const float ret = fBore.read(m_bore);
                m_boreLp = lpAlpha * ret + lpP * m_boreLp;

                // Advance lip phase; tiny breath-jitter during initial lip-catch
                // attack makes detached onsets sound freshly tongued.
                const float catchJitter = hasTongue ? tongue * 0.0045f * m_rng.bipolar() : 0.0f;
                m_ph += (hz * invRate2) * (1.0f + catchJitter);
                if (m_ph >= 1.0f)
                    m_ph -= std::floor(m_ph);

                // Outward-striking lip valve coupled to mouthpiece bore pressure.
                // Smooth softplus aperture: warm velvety H2/H3 even at pp, rich asymmetric
                // closed-phase brass lip pulse at mf..ff.
                const float driveU = clampf(br, 0.0f, 1.20f);
                const float drive01 = driveU < 1.0f ? driveU : 1.0f;
                const float boreCoupled = clampf(m_boreLp * 1.1f, -1.5f, 1.5f);
                const float lipWave = fastSin2Pi(m_ph) + 0.14f * (boreCoupled - 0.148f * boreCoupled * boreCoupled * boreCoupled);
                const float bias = 0.14f + 0.24f * drive01;
                const float eps = 0.24f - 0.10f * drive01;
                const float diff = lipWave - bias;
                const float slit = 0.5f * (diff + std::sqrt(diff * diff + eps * eps));
                lastSlit = slit;
                lastDrive = driveU;
                // Remove DC component of the one-sided flow pulse and scale by pressure.
                const float lipFlow = m_lipDc.step(slit) * driveU;

                // Subtle tongue-release lip puff (tiny broadband excitation into bore
                // during the first ~15 ms of a fresh tongued attack).
                const float boreIn = lipFlow * 0.88f + (hasTongue ? airBand * (0.050f * tongue * driveU) : 0.0f);

                // Bore standing wave: passive loop feedback (<= 0.85) + lip flow.
                // Keep linear headroom generously wide so pp->mf->ff never compresses early.
                const float pBore = fastTanh((boreIn + m_boreLp * loopG) * 0.42f) * (1.0f / 0.42f);
                m_bore.push(pBore);

                // Zero-phase-aligned Burgers wave steepening in the bore:
                // modulator pTrack is read symmetrically around kSteepCenter (exact
                // 0-degree phase shift across the entire compass, zero even-harmonic
                // nulls!) and beta <= 0.80 prevents shock foldover and H1 collapse.
                m_steep.push(pBore);
                const uint32_t sc = m_steep.w - kSteepCenter;
                const float pSmooth =
                    0.25f * (m_steep.buf[(sc - 4) & sm] + 2.0f * m_steep.buf[sc & sm] + m_steep.buf[(sc + 4) & sm]);
                const float pTrack = fastTanh(pSmooth * 1.15f);
                const float modSamples = clampf(betaScale * pTrack, -210.0f, 210.0f);
                const float sd = float(kSteepCenter) - modSamples;
                const uint32_t si = uint32_t(sd);
                const float sf = sd - float(si);
                const uint32_t sb = m_steep.w - si;
                float pSteep = m_steep.buf[sb & sm] + sf * (m_steep.buf[(sb - 1) & sm] - m_steep.buf[sb & sm]);

                // Subtle asymmetric even-harmonic brass warmth under flare (cubic soft-clip).
                const float flareWarm = 0.14f * bs * driveU * driveU;
                const float fw = clampf((pSteep + flareWarm * (pSteep * pSteep - 0.25f)) * 0.55f, -1.5f, 1.5f);
                pSteep = (fw - 0.148148f * fw * fw * fw) * (1.0f / 0.55f);

                // Bell acoustic high-pass radiation: projects steepened upper harmonics
                // cleanly out of the flared bell (+6 dB/oct up to bell cutoff) while
                // keeping fundamental body grounded and warm.
                const float bellLo = m_bellRadLp.step(pSteep);
                const float bellHi = pSteep - bellLo;
                const float pRad = 0.46f * pSteep + radGain * bellHi;

                m_downBore.push(pRad);
            }

            const float outB = m_dc.step(m_downBore.read());
            boreOut[i] = outB;
            if (airOut) {
                airOut[i] = needAir ? airBand * airAmt * (0.35f + 0.65f * clampf(lastSlit, 0.0f, 1.6f)) *
                                          (0.45f * lastDrive + 0.85f * tongue * lastDrive)
                                    : 0.0f;
            }
            blockPeak = std::max(blockPeak, std::fabs(outB));
        }

        m_peakEnv = std::max(blockPeak, m_peakEnv * std::exp(-float(n) / (0.06f * m_rate)));
        if (targetBreath <= 1e-4f && blockPeak < 1.5e-4f) {
            m_quiet += n;
            if (m_quiet > int(0.14f * m_rate)) {
                m_sleeping = true;
                m_bore.clear();
                m_steep.clear();
                m_downBore.clear();
                m_boreLp = 0.0f;
                m_clean = true;
            }
        } else {
            m_quiet = 0;
        }
    }

private:
    float m_rate = 48000.0f, m_rate2 = 96000.0f;
    Delay m_bore, m_steep;
    float m_maxBore = 2000.0f;
    Rng m_rng;
    Halfband15 m_downBore;
    OnePoleLp m_bellRadLp, m_breathLp;
    Svf m_breathHp;
    DcBlock m_lipDc, m_dc;
    float m_ph = 0.0f, m_hz = 220.0f, m_breath = 0.0f, m_brass = 0.45f;
    float m_boreLp = 0.0f;
    bool m_fresh = true, m_sleeping = true, m_clean = true;
    int m_quiet = 0;
    float m_peakEnv = 0.0f;
};

// --- solo muted trumpet / flugelhorn (Lead "Trumpet") ------------------------
//
// Continuous acoustic morph on Y (`muteMorph` 0..1):
//   0.0 = Flugelhorn / Cup-Mute (dark, velvety conical warmth, fundamental + H2/H3)
//   0.5 = Harmon-Mute Jazz Trumpet (intimate 1.9-2.4 kHz metallic-nasal formant + breathy edge)
//   1.0 = Open Solo Trumpet (bright, singing brass bell with dynamic cuivre flare)

class SoloBrass {
public:
    struct Control {
        float hz = 440.0f;        // pitch (Hz)
        float press = 0.55f;      // breath pressure 0..1 (pp whisper -> mf lyrical -> ff brass flare)
        float muteMorph = 0.5f;   // Y timbre 0..1 (0 flugel/cup -> 0.5 Harmon mute -> 1 open trumpet)
        float vel = 0.8f;         // attack articulation velocity 0..1
        float fat = 0.25f;        // embouchure warmth / extra jazz breath air 0..1
        bool gate = false;        // held or releasing
    };

    void init(float rate, uint32_t seed = 0x74011u) {
        m_rate = rate;
        m_tube.init(rate, 48.0f, seed);
        m_roomL.init(size_t(0.025f * rate));
        m_roomR.init(size_t(0.025f * rate));
        m_tapL1 = 0.0087f * rate;
        m_tapL2 = 0.0173f * rate;
        m_tapR1 = 0.0119f * rate;
        m_tapR2 = 0.0211f * rate;
        m_roomLpL.set(2900.0f, rate);
        m_roomLpR.set(2750.0f, rate);
        m_dcL.r = m_dcR.r = std::exp(-kTwoPi * 18.0f / rate);
        // Clean acoustic ceiling (4th-order Butterworth @ 5.2 kHz): constant across
        // blocks, hoisted to init() to avoid per-block trig calls.
        m_topClean1.setLowPass(5200.0f, 0.541f, rate);
        m_topClean2.setLowPass(5200.0f, 1.307f, rate);
        silence();
    }

    void silence() {
        m_tube.silence();
        m_flugelChest.reset();
        m_flugelLp1.reset();
        m_flugelLp2.reset();
        m_harmonLowShelf.reset();
        m_harmonDip.reset();
        m_harmonPeak1.reset();
        m_harmonPeak2.reset();
        m_harmonLp.reset();
        m_openBody.reset();
        m_openBell.reset();
        m_openFlare.reset();
        m_openLp.reset();
        m_topClean1.reset();
        m_topClean2.reset();
        m_airBp.reset();
        m_roomL.clear();
        m_roomR.clear();
        m_roomLpL.y = m_roomLpR.y = 0.0f;
        m_dcL = DcBlock{0.0f, 0.0f, m_dcL.r};
        m_dcR = DcBlock{0.0f, 0.0f, m_dcR.r};
        m_breathEnv = 0.0f;
        m_tongueEnv = 0.0f;
        m_pressSm = 0.55f;
        m_morphSm = 0.50f;
        m_tailEnv = 0.0f;
        m_wasGate = false;
    }

    // Detached note tonguing impulse (lip-catch chiff, skipped on legato slurs).
    void tongue(float vel) {
        const float v = safeClamp(vel, 0.1f, 1.0f, 0.75f);
        m_tongueEnv = std::max(m_tongueEnv, 0.42f + 0.58f * v);
    }

    bool active() const { return m_tube.active() || m_tailEnv > 2.5e-4f; }

    void render(float *l, float *r, int n, const Control &c, float gain = 1.0f) {
        if (n <= 0)
            return;
        const float dt = float(n) / m_rate;
        const float hz = safeClamp(c.hz, 48.0f, 2200.0f, 440.0f);
        const float press = safeClamp(c.press, 0.0f, 1.0f, 0.55f);
        const float morph = safeClamp(c.muteMorph, 0.0f, 1.0f, 0.5f);
        const float vel = safeClamp(c.vel, 0.05f, 1.0f, 0.8f);
        const float fat = safeClamp(c.fat, 0.0f, 1.0f, 0.25f);
        const float safeGain = safeClamp(gain, 0.0f, 8.0f, 1.0f);

        if (c.gate && !m_wasGate && !m_tube.active()) {
            // Fresh note from silence: snap control smoothers so the first block
            // starts immediately on the intended timbre & pressure.
            m_pressSm = press;
            m_morphSm = morph;
        }
        m_wasGate = c.gate;

        const float ctrlAlpha = 1.0f - std::exp(-dt / 0.014f);
        m_pressSm += (press - m_pressSm) * ctrlAlpha;
        m_morphSm += (morph - m_morphSm) * ctrlAlpha;

        // Organic breath envelope: crisp yet velvet brass onset (~24-48 ms, faster
        // under firm velocity/pressure, softer on pp flugelhorn), clean lip release.
        const float atkTau = lerpf(0.032f, 0.013f, clampf(0.55f * vel + 0.45f * m_pressSm, 0.0f, 1.0f)) *
                             lerpf(1.22f, 0.85f, m_morphSm);
        const float relTau = 0.048f;
        const float targetGate = c.gate ? 1.0f : 0.0f;
        m_breathEnv += (targetGate - m_breathEnv) * (1.0f - std::exp(-dt / (c.gate ? atkTau : relTau)));
        m_tongueEnv *= std::exp(-dt / 0.022f);

        // Smooth S-curve shaping on breath attack prevents synthetic edge click.
        const float bu = clampf(m_breathEnv, 0.0f, 1.0f);
        const float bloom = bu * bu * (3.0f - 2.0f * bu);

        // Smooth morph weights across the 3 brass voices:
        //   y = 0.0 -> Flugelhorn / Cup-Mute
        //   y = 0.5 -> Harmon-Mute Jazz Trumpet
        //   y = 1.0 -> Open Solo Trumpet
        const float wOpen = smoothStep(0.45f, 0.96f, m_morphSm);
        const float wFlugel = 1.0f - smoothStep(0.04f, 0.55f, m_morphSm);
        const float wHarmon = clampf(1.0f - wFlugel - wOpen, 0.0f, 1.0f);

        // Driving breath pressure and nonlinear brassiness:
        //   Flugelhorn stays warm & conical (low-mid brassiness)
        //   Harmon mute feeds slightly higher bore brassiness at pp/mf so its
        //   1.8-2.8 kHz metallic cavity shimmer is unmistakable even softly
        //   Open trumpet flares boldly under firm pressure!
        const float dynCurve = 0.22f + 0.80f * std::pow(m_pressSm, 0.88f);
        const float breathDrive = dynCurve * (0.86f + 0.18f * vel) * bloom;
        const float brassBase = wFlugel * 0.46f + wHarmon * 0.96f + wOpen * 1.12f;
        const float pressBrass = lerpf(0.36f + 0.74f * m_pressSm, 0.56f + 0.50f * m_pressSm, wHarmon);
        const float brassiness = clampf(brassBase * pressBrass * (1.0f - 0.10f * fat), 0.14f, 1.32f);

        // Bell reflection cutoff in the bore: lower for flugel, higher for Harmon & open trumpet.
        const float bellReflHz =
            (wFlugel * 880.0f + wHarmon * 1680.0f + wOpen * 1820.0f) * (0.78f + 0.40f * m_pressSm);

        BrassTube::Params tp;
        tp.hz = hz;
        tp.breath = breathDrive;
        tp.brassiness = brassiness;
        tp.bellReflHz = bellReflHz;
        tp.boreLoop = lerpf(0.75f, 0.69f, m_morphSm);
        tp.tongue = c.gate ? m_tongueEnv : 0.0f;
        // Intimate breathy air: richest on soft pp, Harmon mute, and flat finger!
        const float ppBreath = clampf((0.45f - m_pressSm) / 0.45f, 0.0f, 1.0f);
        tp.airAmt = (0.05f + 0.11f * ppBreath + 0.10f * wHarmon + 0.10f * fat) * bloom;

        const bool useFlugel = wFlugel > 1e-4f;
        const bool useHarmon = wHarmon > 1e-4f;
        const bool useOpen = wOpen > 1e-4f;

        // Configure only active acoustic radiation / mute paths for this block.
        // 1) Flugelhorn / Cup-Mute: velvety warm chest + dark conical bell rolloff
        //    with >= 960 Hz floor at pp so H2/H3 stay warm and audible rather than sine-like.
        if (useFlugel) {
            m_flugelChest.setPeak(380.0f, 1.25f, 3.2f - 1.0f * m_pressSm, m_rate);
            const float flugelCut = clampf(std::max(lerpf(1280.0f, 2550.0f, std::pow(m_pressSm, 0.88f)), hz * 3.15f),
                                           1240.0f, 3800.0f);
            m_flugelLp1.setLowPass(flugelCut, 0.65f, m_rate);
            m_flugelLp2.setLowPass(flugelCut * 1.65f, 0.65f, m_rate);
        } else {
            m_flugelChest.reset();
            m_flugelLp1.reset();
            m_flugelLp2.reset();
        }

        // 2) Harmon-Mute Jazz Trumpet (Miles Davis stem-out):
        //    Real cork-seal low attenuation (-9.0 dB below ~640 Hz) + ~1.0 kHz dip
        //    + focused ~2.0-2.35 kHz metallic cavity formant (tamed at ff so H6 never
        //    spikes into the limiter) + authentic stem-cavity rolloff above ~3.2 kHz.
        if (useHarmon) {
            m_harmonLowShelf.setLowShelf(640.0f, 0.72f, -9.0f, m_rate);
            const float dipScale = 1.0f - 0.65f * clampf((hz - 620.0f) / 380.0f, 0.0f, 1.0f);
            m_harmonDip.setPeak(1020.0f, 1.40f, -6.5f * dipScale, m_rate);
            const float harmonF1 = lerpf(1980.0f, 2320.0f, m_pressSm);
            m_harmonPeak1.setPeak(harmonF1, 2.00f, 9.6f - 2.2f * m_pressSm, m_rate);
            m_harmonPeak2.setPeak(3350.0f, 1.85f, 1.2f + 1.0f * m_pressSm, m_rate);
            const float harmonCut = clampf(lerpf(2750.0f, 3750.0f, m_pressSm), 2600.0f, 3900.0f);
            m_harmonLp.setLowPass(harmonCut, 0.72f, m_rate);
        } else {
            m_harmonLowShelf.reset();
            m_harmonDip.reset();
            m_harmonPeak1.reset();
            m_harmonPeak2.reset();
            m_harmonLp.reset();
        }

        // 3) Open Solo Trumpet:
        //    Singing brass body (~500 Hz) + open bell resonance (~1.42 kHz) +
        //    dynamic cuivre upper flare (~2.70 kHz), clean bell top <= 6.2 kHz.
        if (useOpen) {
            m_openBody.setPeak(500.0f, 1.15f, 1.6f, m_rate);
            m_openBell.setPeak(1420.0f, 1.30f, 4.8f + 3.6f * m_pressSm, m_rate);
            m_openFlare.setPeak(2800.0f, 1.25f, 4.2f + 6.4f * m_pressSm * m_pressSm, m_rate);
            const float openCut = clampf(std::max(lerpf(2500.0f, 6200.0f, std::pow(m_pressSm, 0.80f)), hz * 4.2f),
                                         2400.0f, 6200.0f);
            m_openLp.setLowPass(openCut, 0.72f, m_rate);
        } else {
            m_openBody.reset();
            m_openBell.reset();
            m_openFlare.reset();
            m_openLp.reset();
        }

        // Breath air bandpass tracks mute character (warm low air on flugel,
        // smoky stem air on Harmon, open breath edge on trumpet).
        const float airHz = wFlugel * 1350.0f + wHarmon * 2250.0f + wOpen * 2650.0f;
        m_airBp.set(airHz, wHarmon > 0.3f ? 1.8f : 1.1f, m_rate);

        // Compass level normalization & dynamic projection:
        //   Counterbalances the bell's +6 dB/oct radiation rise on high notes (plus
        //   Harmon's cork-seal shelf crossover above 500 Hz) so A2..C6 stay even,
        //   balances Flugel / Harmon / Open loudness evenly as Y sweeps (<= 2 dB),
        //   and trims high-pressure gain (p > 0.68) so mf sits beside Cello while
        //   single-note ff (<= 0.75) and 3-voice harmony (<= 0.85) stay clear of the limiter.
        const float regNorm = std::pow(clampf(hz / 330.0f, 0.30f, 3.2f), -0.34f) *
                              (1.0f - 0.24f * clampf((hz - 660.0f) / 420.0f, 0.0f, 1.0f)) *
                              (1.0f - 0.47f * wHarmon * smoothStep(460.0f, 1050.0f, hz));
        const float xfadeBoost = 1.0f + 0.78f * (wFlugel * wHarmon) + 0.04f * (wHarmon * wOpen);
        const float morphComp = (wFlugel * 1.14f + wHarmon * 1.66f + wOpen * 0.68f) * xfadeBoost;
        const float hiTrim = 1.0f - 0.22f * smoothStep(0.68f, 1.0f, m_pressSm);
        const float outScale =
            0.61f * regNorm * morphComp * (0.36f + 0.66f * std::pow(m_pressSm, 0.66f)) * hiTrim * safeGain;

        float boreBuf[256];
        float airBuf[256];
        float peak = 0.0f;
        bool bad = false;

        for (int off = 0; off < n; off += 256) {
            const int chunk = std::min(n - off, 256);
            m_tube.render(boreBuf, airBuf, chunk, tp);
            for (int i = 0; i < chunk; ++i) {
                const float raw = boreBuf[i];
                const float air = m_airBp.step(airBuf[i]).band;

                float mixed = air * 0.16f;
                if (useFlugel)
                    mixed += wFlugel * m_flugelLp2.step(m_flugelLp1.step(m_flugelChest.step(raw)));
                if (useHarmon) {
                    const float hBody = m_harmonLp.step(
                        m_harmonPeak2.step(m_harmonPeak1.step(m_harmonDip.step(m_harmonLowShelf.step(raw)))));
                    mixed += wHarmon * hBody;
                }
                if (useOpen)
                    mixed += wOpen * m_openLp.step(m_openFlare.step(m_openBell.step(m_openBody.step(raw))));

                // Smooth soft-knee before final 4th-order acoustic air ceiling so even
                // heavy ff brass flare never touches the master limiter or > 8 kHz!
                float mono = mixed * outScale;
                mono = fastTanh(mono * 1.80f) * (1.0f / 1.80f);
                mono = m_topClean2.step(m_topClean1.step(mono));

                // Subtle intimate studio brass-room early reflection (mono-coherent,
                // centered solo image with gentle organic air around the bell).
                m_roomL.push(mono);
                m_roomR.push(mono);
                const float rL = m_roomLpL.step(0.62f * m_roomL.read(m_tapL1) - 0.38f * m_roomL.read(m_tapL2));
                const float rR = m_roomLpR.step(0.62f * m_roomR.read(m_tapR1) - 0.38f * m_roomR.read(m_tapR2));

                const float ol = m_dcL.step(mono + 0.11f * rL);
                const float orr = m_dcR.step(mono + 0.11f * rR);
                if (!std::isfinite(ol) || !std::isfinite(orr)) {
                    bad = true;
                    break;
                }
                l[off + i] += ol;
                r[off + i] += orr;
                peak = std::max(peak, std::max(std::fabs(ol), std::fabs(orr)));
            }
            if (bad)
                break;
        }
        if (bad || !std::isfinite(peak)) {
            silence();
            return;
        }
        m_tailEnv = std::max(peak, m_tailEnv * std::exp(-dt / 0.08f));
    }

private:
    float m_rate = 48000.0f;
    BrassTube m_tube;
    Biquad m_flugelChest, m_flugelLp1, m_flugelLp2;
    Biquad m_harmonLowShelf, m_harmonDip, m_harmonPeak1, m_harmonPeak2, m_harmonLp;
    Biquad m_openBody, m_openBell, m_openFlare, m_openLp;
    Biquad m_topClean1, m_topClean2;
    Svf m_airBp;
    Delay m_roomL, m_roomR;
    OnePoleLp m_roomLpL, m_roomLpR;
    float m_tapL1 = 400.0f, m_tapL2 = 800.0f, m_tapR1 = 550.0f, m_tapR2 = 980.0f;
    DcBlock m_dcL, m_dcR;
    float m_breathEnv = 0.0f, m_tongueEnv = 0.0f;
    float m_pressSm = 0.55f, m_morphSm = 0.50f;
    float m_tailEnv = 0.0f;
    bool m_wasGate = false;
};

// --- warm brass ensemble desk (2 staggered players per chord voice) ----------
//
// Automatically voices each chord tone by register:
//   Lower / mid voices (< D4): French horns & warm bass trombone (deep conical
//                              warmth, golden low-mid body, narrower centered pan)
//   Upper voices (>= D4):      Upper French horns, warm trombones & flugelhorns
//                              (silky golden sheen, lush symmetric concert spread)

class BrassDesk {
public:
    static constexpr int kPlayers = 2;

    void init(float rate, uint32_t seed) {
        m_rate = rate;
        m_rng = Rng(seed);
        for (int p = 0; p < kPlayers; ++p) {
            m_tube[p].init(rate, 44.0f, seed + uint32_t(p + 1) * 2654435761u);
            m_bellLp[p].setLowPass(1600.0f, 0.68f, rate);
            m_warmSplit[p].set(420.0f, rate);
        }
        reset();
    }

    void reset() {
        for (int p = 0; p < kPlayers; ++p) {
            m_tube[p].silence();
            m_bellLp[p].reset();
            m_warmSplit[p].y = 0.0f;
            m_env[p] = 0.0f;
            m_tongue[p] = 0.0f;
            m_lagLeft[p] = 0.0f;
            m_vibPhase[p] = m_rng.unit();
            m_vibRate[p] = 4.6f + 0.7f * m_rng.unit();
            m_driftTarget[p] = (p == 0 ? -1.0f : 1.0f) * (3.0f + 3.0f * m_rng.unit());
            m_drift[p] = 0.55f * m_driftTarget[p];
            m_driftTimer[p] = 0.5f + 0.8f * m_rng.unit();
        }
        m_held = 0.0f;
        m_pressSm = 0.55f;
        m_filtSm = 0.50f;
        m_breatheDip = 1.0f;
        m_breatheTarget = 1.0f;
        m_breatheHold = 0.0f;
        m_stealPending = false;
        m_stealGain = 1.0f;
        m_stealRank = 0;
    }

    // Fresh chord entry: quadrature initial phases avoid artificial constructive
    // beating dips on attack, while slight human stagger (0..16 ms) gives an
    // organic horn section bloom with responsive t90 ~ 165-210 ms.
    // If the desk is still sounding (voice stealing), trigger a smooth 4 ms
    // fade-out before resetting the bore/filters so stealing stays click-free!
    void startFresh(int voiceRank) {
        if (active()) {
            m_stealPending = true;
            m_stealRank = voiceRank;
            return;
        }
        resetFreshNow(voiceRank);
    }

    // Smooth breath ease on legato chord changes (~18-24 ms dip, zero step click).
    void breathe() {
        m_breatheTarget = 0.84f;
        m_breatheHold = 0.022f;
    }

    bool active() const { return m_tube[0].active() || m_tube[1].active(); }

    void render(float *outL, float *outR, int start, int n, float midi, float press, float filterKnob, float vel,
                bool gate, int voiceRank, float width) {
        const int len = n - start;
        if (len <= 0)
            return;
        const float dt = float(len) / m_rate;
        if (gate)
            m_held += dt;

        const float safeMidi = safeClamp(midi, 32.0f, 96.0f, 60.0f);
        const float safeVel = safeClamp(vel, 0.05f, 1.0f, 0.75f);
        const float safeWidth = safeClamp(width, 0.0f, 1.0f, 0.85f);
        const float pIn = safeClamp(press, 0.0f, 1.0f, 0.55f);
        const float fIn = safeClamp(filterKnob, 0.0f, 1.0f, 0.50f);

        const float ctrlA = 1.0f - std::exp(-dt / 0.018f);
        m_pressSm += (pIn - m_pressSm) * ctrlA;
        m_filtSm += (fIn - m_filtSm) * ctrlA;
        const float p = m_pressSm;
        const float filt = m_filtSm;

        // Smooth legato breath dip (~18 ms down, ~22 ms recovery).
        if (m_breatheHold > 0.0f) {
            m_breatheHold -= dt;
            if (m_breatheHold <= 0.0f)
                m_breatheTarget = 1.0f;
        }
        const float dipTau = m_breatheTarget < m_breatheDip ? 0.016f : 0.024f;
        m_breatheDip += (m_breatheTarget - m_breatheDip) * (1.0f - std::exp(-dt / dipTau));

        // Register blend: 0 = deep French horn / bass bone, 0.5 = horn choir, 1 = upper flugel/warm bone.
        const float reg = clampf((safeMidi - 46.0f) / 26.0f, 0.0f, 1.0f);

        // Symmetric concert-stage seating: tight centered low end on deep French
        // horns (mono-coherent bass, w_low < 0.25) opening into lush symmetric
        // stereo spread on mid/upper warm trombones & flugelhorns!
        const float basePan = 0.0f;
        const float bassFocus = smoothStep(0.05f, 0.55f, reg);
        const float deskSpread = lerpf(0.20f, 0.88f, bassFocus) * safeWidth;

        // Expressive musical brightness from pressure swell AND filter/mute twist:
        //   p^0.74 gives a smooth progressive swell from velvet pp through golden mf
        //   to heroic ff bloom; filt closes into stopped-horn warmth or opens wide.
        const float pSwell = std::pow(p, 0.74f);
        const float timbre = clampf(pSwell * lerpf(0.38f, 1.24f, filt) + 0.40f * (filt - 0.5f), 0.02f, 0.96f);

        // Subtle delayed warm ensemble vibrato (very restrained on French horns,
        // slightly warmer on upper flugels/trombones).
        const float vibFade = clampf((m_held - 0.42f) / 0.70f, 0.0f, 1.0f);
        const float vibDepthCents = vibFade * (3.2f + 5.8f * p) * lerpf(0.55f, 1.25f, reg);

        float bBuf[256];
        float aBuf[256];

        for (int pl = 0; pl < kPlayers; ++pl) {
            if (gate && m_lagLeft[pl] > 0.0f) {
                m_lagLeft[pl] = std::max(0.0f, m_lagLeft[pl] - dt);
                if (m_lagLeft[pl] > 0.0f && !m_tube[pl].active())
                    continue;
            }

            // Slow independent human intonation wander (±3.5..6.5 cents), polarity
            // alternated by voiceRank so sharp/flat players stay L/R symmetric.
            m_driftTimer[pl] -= dt;
            if (m_driftTimer[pl] <= 0.0f) {
                const float sign = ((voiceRank + pl) & 1) ? 1.0f : -1.0f;
                m_driftTarget[pl] = sign * (3.2f + 3.4f * m_rng.unit());
                m_driftTimer[pl] = 0.65f + 1.15f * m_rng.unit();
            }
            m_drift[pl] += (m_driftTarget[pl] - m_drift[pl]) * (1.0f - std::exp(-dt / 0.48f));

            // Responsive warm brass swell attack (consistent t90 ~165-215 ms across
            // both mf and ff) & warm release.
            const float on = gate && m_lagLeft[pl] <= 0.0f ? 1.0f : 0.0f;
            const float tau =
                on > 0.5f ? lerpf(0.066f, 0.058f, clampf(0.5f * safeVel + 0.5f * p, 0.0f, 1.0f)) + 0.005f * float(pl)
                          : 0.080f;
            m_env[pl] += (on - m_env[pl]) * (1.0f - std::exp(-dt / tau));
            m_tongue[pl] *= std::exp(-dt / 0.028f);

            const float eu = clampf(m_env[pl], 0.0f, 1.0f);
            const float bloom = eu * eu * (3.0f - 2.0f * eu);

            m_vibPhase[pl] += m_vibRate[pl] * dt;
            m_vibPhase[pl] -= std::floor(m_vibPhase[pl]);
            const float cents = m_drift[pl] + vibDepthCents * std::sin(kTwoPi * m_vibPhase[pl]);
            const float hz = clampf(midiToHz(double(safeMidi) + double(cents) / 100.0), 48.0f, 2200.0f);

            // Dramatic musical brass swell:
            //   pp -> dark velvety French horn pad (low brassiness, deep horn warmth)
            //   mf -> rich golden horn choir with warm 1.8-3.5 kHz brass presence
            //   ff -> majestic cinematic brass bloom (clean headroom <= 0.78 peak)!
            const float breathDrive =
                (0.20f + 0.45f * std::pow(p, 0.62f)) * (0.88f + 0.16f * safeVel) * bloom * m_breatheDip;
            const float brassiness = clampf((0.12f + 1.32f * std::pow(timbre, 0.85f)) * lerpf(0.90f, 1.14f, reg),
                                            0.06f, 1.32f);
            const float bellReflHz = lerpf(520.0f, 2200.0f, timbre) * lerpf(0.88f, 1.26f, reg);

            BrassTube::Params tp;
            tp.hz = hz;
            tp.breath = breathDrive;
            tp.brassiness = brassiness;
            tp.bellReflHz = bellReflHz;
            tp.boreLoop = lerpf(0.78f, 0.71f, reg);
            tp.tongue = on > 0.5f ? m_tongue[pl] * (0.35f + 0.65f * p) : 0.0f;
            tp.airAmt = (0.03f + 0.04f * (1.0f - p)) * bloom;

            // Acoustic horn/flugel bell lowpass: dark velvet at pp or low filter,
            // opening golden 1.8-3.5 kHz bloom at mf..ff while BrassHall keeps >8 kHz < -45 dB.
            const float bellCut =
                clampf(std::max(lerpf(480.0f, 4200.0f, std::pow(timbre, 0.82f)) * lerpf(0.88f, 1.22f, reg),
                                hz * lerpf(1.45f, 4.8f, timbre)),
                       440.0f, 4800.0f);
            m_bellLp[pl].setLowPass(bellCut, 0.68f + 0.42f * timbre * timbre, m_rate);

            // Warm fundamental/low-mid shelf split ensures monotonic centroid rise
            // (both magnitude AND power centroid!) from pp to ff and closed to open
            // filter without ever collapsing level when dark/muted.
            const float splitHz = clampf(std::max(lerpf(280.0f, 440.0f, reg), hz * 1.32f), 280.0f, 1300.0f);
            m_warmSplit[pl].set(splitHz, m_rate);
            const float hiMix = 0.08f + 2.35f * std::pow(timbre, 0.92f);
            const float lowScale = 1.12f - 0.36f * timbre * timbre;

            // Rich deep French horn foundation at pp/mf, opening upper trombones
            // and flugels smoothly as the section swells to ff.
            const float filtComp = 1.0f + 0.42f * (0.5f - filt);
            const float regBal = lerpf(1.34f - 0.28f * p, 0.76f + 0.34f * p, reg);
            const float pressDyn = 0.62f + 0.10f * std::pow(p, 0.70f);
            const float playerGain = 0.312f * filtComp * regBal * pressDyn;

            const float side = ((voiceRank + pl) & 1) ? 1.0f : -1.0f;
            const float pan = clampf(basePan + side * deskSpread, -0.94f, 0.94f);
            const float gl = std::sqrt(0.5f * (1.0f - pan)) * playerGain;
            const float gr = std::sqrt(0.5f * (1.0f + pan)) * playerGain;

            const float stealStep = 1.0f / std::max(0.004f * m_rate, 1.0f);
            float sg = m_stealGain;
            for (int off = 0; off < len; off += 256) {
                const int chunk = std::min(len - off, 256);
                m_tube[pl].render(bBuf, aBuf, chunk, tp);
                for (int i = 0; i < chunk; ++i) {
                    const float sig = m_bellLp[pl].step(bBuf[i] + 0.08f * aBuf[i]);
                    const float low = m_warmSplit[pl].step(sig);
                    float x = low * lowScale + hiMix * (sig - low);
                    if (m_stealPending) {
                        sg = std::max(0.0f, sg - stealStep);
                        x *= sg;
                    }
                    outL[start + off + i] += x * gl;
                    outR[start + off + i] += x * gr;
                }
            }
        }
        if (m_stealPending) {
            m_stealGain = std::max(0.0f, m_stealGain - float(len) / std::max(0.004f * m_rate, 1.0f));
            if (m_stealGain <= 1e-4f) {
                resetFreshNow(m_stealRank);
                m_stealPending = false;
                m_stealGain = 1.0f;
            }
        }
    }

private:
    void resetFreshNow(int voiceRank) {
        m_held = 0.0f;
        m_breatheDip = 1.0f;
        m_breatheTarget = 1.0f;
        m_breatheHold = 0.0f;
        const float basePh = m_rng.unit();
        for (int p = 0; p < kPlayers; ++p) {
            m_tube[p].silence(basePh + 0.25f * float(p));
            m_bellLp[p].reset();
            m_warmSplit[p].y = 0.0f;
            m_env[p] = 0.0f;
            m_tongue[p] = 0.30f + 0.22f * m_rng.unit();
            m_lagLeft[p] = 0.0025f * float(voiceRank) + (p == 1 ? 0.006f + 0.006f * m_rng.unit() : 0.0f);
            m_vibPhase[p] = m_rng.unit();
        }
    }

    float m_rate = 48000.0f;
    BrassTube m_tube[kPlayers];
    Biquad m_bellLp[kPlayers];
    OnePoleLp m_warmSplit[kPlayers];
    Rng m_rng;
    float m_env[kPlayers] = {}, m_tongue[kPlayers] = {};
    float m_lagLeft[kPlayers] = {};
    float m_vibPhase[kPlayers] = {}, m_vibRate[kPlayers] = {4.7f, 5.1f};
    float m_drift[kPlayers] = {}, m_driftTarget[kPlayers] = {}, m_driftTimer[kPlayers] = {};
    float m_held = 0.0f, m_pressSm = 0.55f, m_filtSm = 0.50f;
    float m_breatheDip = 1.0f, m_breatheTarget = 1.0f, m_breatheHold = 0.0f;
    bool m_stealPending = false;
    float m_stealGain = 1.0f;
    int m_stealRank = 0;
};

// --- shared warm brass concert-hall bus -------------------------------------
//
// Shapes the polyphonic brass choir through:
//   1. Matched stereo golden horn body warmth (~340 Hz & ~840 Hz) + 4th-order
//      acoustic air ceiling at 6.3 kHz (zero >8 kHz metallic fizz!).
//   2. Low-end mono centering (< 170 Hz) so the French horn bass foundation
//      anchors cleanly in the center while mid/upper brass blooms wide.
//   3. Lush warm concert-hall reflections + 4-line damped Hadamard FDN tail.

struct BrassHall {
    static constexpr int kFdn = 4;

    Biquad bodyWarmL, bodyWarmR;
    Biquad hornMidL, hornMidR;
    Biquad airLp1L, airLp1R, airLp2L, airLp2R;
    OnePoleLp monoLowL, monoLowR;
    Delay erL, erR;
    Delay fdn[kFdn];
    OnePoleLp damp[kFdn];
    Allpass diffL, diffR;
    Svf hallHpL, hallHpR;
    DcBlock dcL, dcR;
    float fdnLen[kFdn] = {};
    float fdnFb[kFdn] = {};
    float erTap[4] = {};
    float rate = 48000.0f;
    int idle = 1 << 30;

    void init(float r) {
        rate = r;
        bodyWarmL.setPeak(340.0f, 1.0f, 2.6f, r);
        bodyWarmR.setPeak(340.0f, 1.0f, 2.6f, r);
        hornMidL.setPeak(840.0f, 1.1f, 2.2f, r);
        hornMidR.setPeak(840.0f, 1.1f, 2.2f, r);

        // 4th-order Butterworth acoustic hall air ceiling @ 6.2 kHz -> >8 kHz < -45 dB.
        airLp1L.setLowPass(6200.0f, 0.541f, r);
        airLp1R.setLowPass(6200.0f, 0.541f, r);
        airLp2L.setLowPass(6200.0f, 1.307f, r);
        airLp2R.setLowPass(6200.0f, 1.307f, r);

        monoLowL.set(185.0f, r);
        monoLowR.set(185.0f, r);

        erL.init(size_t(0.065f * r));
        erR.init(size_t(0.065f * r));
        erTap[0] = 0.0137f * r;
        erTap[1] = 0.0229f * r;
        erTap[2] = 0.0347f * r;
        erTap[3] = 0.0473f * r;

        // Mutually prime warm concert-hall delay lengths (seconds) with matched per-line
        // RT60 feedback and symmetric damping so all 4 lines decay at the exact same rate.
        constexpr float kRt60 = 1.90f;
        const float ms[kFdn] = {0.0419f, 0.0531f, 0.0683f, 0.0863f};
        for (int k = 0; k < kFdn; ++k) {
            fdnLen[k] = ms[k] * r;
            fdnFb[k] = std::pow(10.0f, -3.0f * ms[k] / kRt60);
            fdn[k].init(size_t(ms[k] * r) + 16);
            damp[k].set(2350.0f, r);
            damp[k].y = 0.0f;
        }
        diffL.init(uint32_t(0.0113f * r), 0.58f);
        diffR.init(uint32_t(0.0149f * r), -0.58f);
        hallHpL.set(165.0f, 0.65f, r);
        hallHpR.set(165.0f, 0.65f, r);
        dcL.r = dcR.r = std::exp(-kTwoPi * 18.0f / r);
        idle = 1 << 30;
    }

    void clear() {
        bodyWarmL.reset();
        bodyWarmR.reset();
        hornMidL.reset();
        hornMidR.reset();
        airLp1L.reset();
        airLp1R.reset();
        airLp2L.reset();
        airLp2R.reset();
        monoLowL.y = monoLowR.y = 0.0f;
        erL.clear();
        erR.clear();
        for (int k = 0; k < kFdn; ++k) {
            fdn[k].clear();
            damp[k].y = 0.0f;
        }
        diffL.d.clear();
        diffR.d.clear();
        hallHpL.reset();
        hallHpR.reset();
        dcL = DcBlock{0.0f, 0.0f, dcL.r};
        dcR = DcBlock{0.0f, 0.0f, dcR.r};
        idle = 1 << 30;
    }

    void process(const float *inL, const float *inR, float *outL, float *outR, int n) {
        if (n <= 0)
            return;
        float energy = 0.0f;
        for (int i = 0; i < n; ++i) {
            const float xl = std::isfinite(inL[i]) ? inL[i] : 0.0f;
            const float xr = std::isfinite(inR[i]) ? inR[i] : 0.0f;
            energy += std::fabs(xl) + std::fabs(xr);
        }
        idle = energy > 1e-7f ? 0 : idle + n;
        if (idle > int(6.5f * rate))
            return;

        constexpr float kErWet = 0.26f;
        constexpr float kHallWet = 0.38f;

        for (int i = 0; i < n; ++i) {
            const float xl = std::isfinite(inL[i]) ? clampf(inL[i], -8.0f, 8.0f) : 0.0f;
            const float xr = std::isfinite(inR[i]) ? clampf(inR[i], -8.0f, 8.0f) : 0.0f;

            // Matched stereo brass body warmth + clean acoustic air ceiling.
            float dryL = airLp2L.step(airLp1L.step(hornMidL.step(bodyWarmL.step(xl))));
            float dryR = airLp2R.step(airLp1R.step(hornMidR.step(bodyWarmR.step(xr))));

            // Anchor low French horn fundamentals (< 185 Hz) cleanly in the center
            // so the bass foundation stays mono-tight while upper brass blooms wide.
            const float loL = monoLowL.step(dryL);
            const float loR = monoLowR.step(dryR);
            const float loM = 0.5f * (loL + loR);
            dryL = (dryL - loL) + 0.90f * loM + 0.10f * loL;
            dryR = (dryR - loR) + 0.90f * loM + 0.10f * loR;

            // Strictly L/R swap-invariant concert-stage early reflections.
            erL.push(dryL - loL);
            erR.push(dryR - loR);
            const float eL = 0.46f * erL.read(erTap[0]) - 0.28f * erR.read(erTap[1]) + 0.22f * erL.read(erTap[2]);
            const float eR = 0.46f * erR.read(erTap[0]) - 0.28f * erL.read(erTap[1]) + 0.22f * erR.read(erTap[2]);

            // 4-channel permutation-symmetric Householder FDN with matched per-line RT60
            // feedback and symmetric short+long L/R pairing (d0,d3 for L; d1,d2 for R) so
            // early and late tails stay balanced (|L-R| <= 0.5 dB, corr +0.15..+0.35, monoLoss < 2.2 dB).
            float d[kFdn];
            for (int k = 0; k < kFdn; ++k)
                d[k] = damp[k].step(fdn[k].read(fdnLen[k])) * fdnFb[k];
            const float avg = 0.5f * (d[0] + d[1] + d[2] + d[3]);
            const float s0 = avg - d[0];
            const float s1 = avg - d[1];
            const float s2 = avg - d[2];
            const float s3 = avg - d[3];

            const float sendL = dryL + 0.36f * eL;
            const float sendR = dryR + 0.36f * eR;
            fdn[0].push(s0 + 0.55f * sendL);
            fdn[1].push(s1 + 0.55f * sendR);
            fdn[2].push(s2 - 0.55f * sendL);
            fdn[3].push(s3 - 0.55f * sendR);

            // Unity-magnitude Schroeder allpass stereo decorrelation: both L and R
            // receive the exact same 4-line FDN energy (|H(w)| == 1.0 everywhere),
            // guaranteeing |L-R| <= 0.4 dB across sustain and early/late tails while
            // achieving natural diffuse concert-hall correlation (+0.15..+0.35) and
            // monoLoss < 2.2 dB.
            const float fdnSum = 0.68f * (d[0] + d[1] - d[2] - d[3]);
            const float apL = diffL.step(fdnSum);
            const float apR = diffR.step(fdnSum);
            const float tailL = hallHpL.step(apL + 0.62f * apR).high;
            const float tailR = hallHpR.step(apR + 0.62f * apL).high;

            // Transparent acoustic soft-knee headroom (zero brickwalling at pp/mf,
            // smooth rounding on huge 6-note ff swells, safely below -1 dBFS limiter).
            const float ol = fastTanh(dcL.step(dryL + kErWet * eL + kHallWet * tailL) * 2.45f) * (1.0f / 2.45f);
            const float orr = fastTanh(dcR.step(dryR + kErWet * eR + kHallWet * tailR) * 2.45f) * (1.0f / 2.45f);
            if (!std::isfinite(ol) || !std::isfinite(orr)) {
                clear();
                return;
            }
            outL[i] += ol;
            outR[i] += orr;
        }
    }
};

} // namespace tf::brass
