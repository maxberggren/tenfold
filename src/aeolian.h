#pragma once

// An Aeolian-Formant Glass-Fluid Harp, as physics ("Vitrofluid").
//
// A hollow borosilicate quartz ribbon set singing by a laminar Aeolian air jet
// (per-mode Hopf vortex lock-in), loaded with a sealed silicone-oil meniscus
// whose slow slosh sweeps liquid-light caustics across the partials and the
// stereo field, radiating through a translucent blown-glass vessel. Its open
// root / octave / fifth / half-9th aurora lattice stays consonant in major and
// minor keys; a wet-glass rim glint opens each note and the aurora blooms on
// release.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "dsp.h"

namespace tf::aeolian {

inline float safeClamp(float v, float lo, float hi, float fallback) {
    return std::isfinite(v) ? clampf(v, lo, hi) : fallback;
}

struct ModeSpec {
    float ratio;       // base frequency ratio relative to f0
    float baseAmp;     // steady limit-cycle target amplitude at mf
    float pressCurve;  // extra growth under high-pressure vortex bifurcation
    float pressFloor;  // pressure threshold where Strouhal lock-in begins
    float bloomTau;    // aerodynamic growth time constant (s): lower modes wake first
    float glideTau;    // staggered pitch-tracking inertia (s): upper modes trail like refraction
    float postBloom;   // delicate fluid-recoil afterglow sustain (aurora modes only)
    float decayBase;   // passive acoustic T60 (seconds at A4 = 440 Hz)
    float splitScale;  // sensitivity to orthogonal fluid-meniscus mass asymmetry
    float nodePhase;   // spatial nodal phase along the ribbon (rad) for liquid caustic shading
    float pan;         // natural stereo radiation pan (-1..+1)
    bool aurora;       // part of the forbidden half-integer aurora lattice
};

static constexpr int kModes = 9;
static constexpr int kPairedModes = 6;

// Pure open root / octave / fifth / half-9th quartz-aurora lattice:
// Zero major-3rd clashes (100% consonant in minor AND major), zero harsh major-2nd clusters.
static constexpr ModeSpec kModeSpecs[kModes] = {
    // ratio     base    pCrv   pFlr   bTau    gTau    pBlm   T60    split  nPh    pan     aurora
    { 1.0000f,  0.94f,  0.22f, 0.00f, 0.013f, 0.004f, 0.00f, 1.00f, 0.04f, 0.00f,  0.00f, false}, // 0: singing quartz fundamental
    { 2.0018f,  0.40f,  0.18f, 0.05f, 0.021f, 0.008f, 0.00f, 1.38f, 0.62f, 1.10f, -0.32f, false}, // 1: silky stretched octave
    { 3.0055f,  0.20f,  0.16f, 0.12f, 0.030f, 0.013f, 0.00f, 1.50f, 0.95f, 2.30f,  0.38f, false}, // 2: luminous open 12th
    { 4.0140f,  0.13f,  0.14f, 0.18f, 0.039f, 0.018f, 0.00f, 1.60f, 1.15f, 3.60f, -0.44f, false}, // 3: translucent double octave
    { 4.5140f,  0.115f, 0.36f, 0.20f, 0.045f, 0.024f, 0.92f, 2.70f, 1.55f, 4.70f,  0.54f, true},  // 4: AURORA I — half-9th glass halo
    { 6.0320f,  0.072f, 0.17f, 0.28f, 0.052f, 0.029f, 0.44f, 2.15f, 1.25f, 5.80f, -0.48f, false}, // 5: open crystalline 19th
    { 8.0600f,  0.038f, 0.10f, 0.38f, 0.062f, 0.034f, 0.00f, 1.65f, 0.00f, 0.70f,  0.42f, false}, // 6: high glass 3rd octave
    { 9.0450f,  0.044f, 0.28f, 0.38f, 0.066f, 0.038f, 1.00f, 2.85f, 0.00f, 2.10f, -0.56f, true},  // 7: AURORA II — octave crown of Aurora I
    {12.1100f,  0.022f, 0.11f, 0.48f, 0.076f, 0.042f, 0.48f, 2.15f, 0.00f, 3.90f,  0.48f, false}, // 8: ethereal prism air-sparkle
};

// Voicing of the glass: dispersion, partial balance, liquid motion and room.
namespace voicing {
constexpr float kDispScale = 1.12f;   // stiffness dispersion above integer ratios
constexpr float kOddWeight = 1.05f;   // open 12th / 19th (modes 2 & 5)
constexpr float kOctWeight = 1.08f;   // octaves (modes 1 & 3)
constexpr float kAuroraGain = 1.18f;  // half-integer aurora lattice (4.514x, 9.045x)
constexpr float kSloshRate = 1.05f;   // liquid meniscus oscillation speed
constexpr float kSloshDepth = 1.55f;  // caustic split & stereo nodal sweep depth
constexpr float kBreathGain = 1.05f;  // laminar air-jet halo prominence
constexpr float kOnsetScale = 0.96f;  // micro-valve opening time
constexpr float kTailScale = 1.10f;   // passive T60 & post-release aurora veil
constexpr float kRimGlint = 1.00f;    // wet-glass crystalline onset glint
constexpr float kVesselWet = 0.38f;   // resonant cavity wet share
constexpr float kTopScale = 1.04f;    // silky top radiation frequency
constexpr float kHaloWet = 0.30f;     // sanctuary FDN diffusion mix
constexpr float kHaloFb = 0.45f;      // sanctuary FDN feedback
constexpr float kBodyWarmth = 0.96f;  // low-body Helmholtz warmth
} // namespace voicing

// Coupled complex rotation resonator with Van der Pol Hopf self-excitation.
struct ComplexMode {
    float re = 0.0f;
    float im = 0.0f;
    float c = 1.0f;
    float s = 0.0f;
    float rPass = 0.999f;
    float rAct = 0.999f;
    bool valid = false;

    inline void setFreqAndDecay(float hz, float t60, float rate) {
        if (hz <= 10.0f || hz >= rate * 0.42f) {
            valid = false;
            rPass = 0.90f;
            rAct = 0.90f;
            c = 1.0f;
            s = 0.0f;
            return;
        }
        valid = true;
        const float w = kTwoPi * hz / rate;
        c = std::cos(w);
        s = std::sin(w);
        rPass = std::exp(-6.907755f / std::max(t60 * rate, 12.0f));
    }

    inline void updateActiveRadius(float drive, float targetAmp, float growPerSample) {
        if (!valid) {
            rAct = 0.90f;
            return;
        }
        if (drive <= 1e-4f || targetAmp <= 1e-5f) {
            rAct = rPass;
            return;
        }
        const float amp2 = re * re + im * im;
        const float tgt2 = targetAmp * targetAmp;
        const float err = (tgt2 - amp2) / (tgt2 + 0.40f * amp2 + 1e-7f);
        const float rWant = rPass + drive * ((1.0f - rPass) + growPerSample * err);
        rAct = clampf(rWant, rPass * 0.992f, 1.0032f);
    }

    inline float step(float seed) {
        const float nre = rAct * (c * re - s * im) + seed;
        const float nim = rAct * (s * re + c * im);
        const float e2 = nre * nre + nim * nim;
        if (e2 > 6.25f) {
            const float inv = 2.5f / std::sqrt(e2);
            re = nre * inv;
            im = nim * inv;
        } else {
            re = nre;
            im = nim;
        }
        return re;
    }

    void reset() { re = im = 0.0f; }
};

// Translucent blown-quartz acoustic vessel: gentle wide-Q glass resonances.
struct GlassVessel {
    Svf bodyL, bodyR;
    Svf bellL, bellR;
    Svf prismL, prismR;
    Svf subOilL, subOilR;
    OnePoleLp aperL, aperR;
    OnePoleLp silkL, silkR;
    float gBody = 0.35f, gBell = 0.25f, gPrism = 0.15f, gSubOil = 0.0f;
    float wetMix = 0.42f;
    float norm = 1.0f;
    float rate = 48000.0f;

    void init(float r) {
        rate = r;
        subOilL.set(275.0f, 1.35f, rate);
        subOilR.set(295.0f, 1.35f, rate);
        aperL.set(2600.0f, rate);
        aperR.set(2600.0f, rate);
        silkL.set(8200.0f, rate);
        silkR.set(8200.0f, rate);
        reset();
    }

    void reset() {
        bodyL.reset();
        bodyR.reset();
        bellL.reset();
        bellR.reset();
        prismL.reset();
        prismR.reset();
        subOilL.reset();
        subOilR.reset();
        aperL.y = aperR.y = 0.0f;
        silkL.y = silkR.y = 0.0f;
        norm = 1.0f;
    }

    void update(float height, float fluidDepth, float f0, float sloshPos, float dt) {
        const float h = clampf(height, 0.0f, 1.0f);
        const float fl = clampf(fluidDepth, 0.0f, 1.0f);
        const float hiReg = clampf((std::log2(std::max(f0, 80.0f) / 520.0f)) / 1.8f, 0.0f, 1.0f);
        wetMix = voicing::kVesselWet;

        const float fBody = std::exp(lerpf(std::log(230.0f), std::log(420.0f), h)) * (1.0f + 0.025f * sloshPos * fl);
        const float fBell = std::exp(lerpf(std::log(680.0f), std::log(1680.0f), h)) * (1.0f - 0.03f * sloshPos * fl);
        const float fPrism = std::exp(lerpf(std::log(1750.0f), std::log(3450.0f), h)) * lerpf(1.0f, 0.72f, hiReg);

        const float qBody = lerpf(1.55f, 1.35f, fl);
        const float qBell = lerpf(2.05f, 1.55f, fl);
        const float qPrism = lerpf(2.35f, 1.75f, fl);

        const float rawBody = lerpf(0.68f, 0.32f, h) * (1.0f + 0.25f * fl) * voicing::kBodyWarmth;
        const float rawBell = lerpf(0.26f, 0.56f, h) * lerpf(1.0f, 0.72f, hiReg);
        const float rawPrism = lerpf(0.06f, 0.68f, h * h) * lerpf(1.0f, 0.42f, hiReg);

        bodyL.set(fBody * 0.980f, qBody, rate);
        bodyR.set(fBody * 1.020f, qBody, rate);
        bellL.set(fBell * 1.022f, qBell, rate);
        bellR.set(fBell * 0.978f, qBell, rate);
        prismL.set(fPrism * 0.976f, qPrism, rate);
        prismR.set(fPrism * 1.024f, qPrism, rate);

        const float oilHz = clampf(f0 * 0.98f + 115.0f * (1.0f - 0.4f * h) + 36.0f * sloshPos, 165.0f, 520.0f);
        subOilL.set(oilHz * 0.965f, 1.35f, rate);
        subOilR.set(oilHz * 1.035f, 1.35f, rate);

        const float aperHz = clampf(
            std::exp(lerpf(std::log(920.0f), std::log(7200.0f), h)) * lerpf(1.0f, 0.60f, fl * 0.65f) * voicing::kTopScale,
            480.0f, 11000.0f);
        aperL.set(aperHz, rate);
        aperR.set(aperHz, rate);

        const float topHz = clampf(
            lerpf(9800.0f, 4200.0f, fl) * lerpf(0.46f, 1.15f, h) * lerpf(1.0f, 0.58f, hiReg) * voicing::kTopScale,
            1800.0f, 12500.0f);
        silkL.set(topHz, rate);
        silkR.set(topHz, rate);

        gBody = rawBody / qBody;
        gBell = rawBell / qBell;
        gPrism = rawPrism / qPrism;
        gSubOil = (0.38f * fl * (1.0f - 0.35f * h) * voicing::kBodyWarmth) / 1.35f;

        const float base = clampf(f0, 65.0f, 2000.0f);
        const float apF0 = 1.0f / std::sqrt(1.0f + (base / aperHz) * (base / aperHz));
        const float rB = base / fBody, bwB = rB / qBody;
        const float magB = bwB / std::sqrt((1.0f - rB * rB) * (1.0f - rB * rB) + bwB * bwB);
        const float dry = 1.0f - wetMix;
        const float est = dry * apF0 + wetMix * (rawBody * magB + 0.35f * rawBell + 0.18f * rawPrism);
        const float want = clampf(0.88f / std::max(est, 0.30f), 0.65f, 2.05f);
        norm += (want - norm) * (1.0f - std::exp(-dt / 0.030f));
    }

    inline void process(float inL, float inR, float &outL, float &outR) {
        const float dL = aperL.step(inL);
        const float dR = aperR.step(inR);
        const float resL = bodyL.step(inL).band * gBody + bellL.step(inL).band * gBell +
                           prismL.step(inL).band * gPrism + subOilL.step(dL).band * gSubOil;
        const float resR = bodyR.step(inR).band * gBody + bellR.step(inR).band * gBell +
                           prismR.step(inR).band * gPrism + subOilR.step(dR).band * gSubOil;
        const float dry = 1.0f - wetMix;
        outL = silkL.step((dry * dL + wetMix * resL) * norm);
        outR = silkR.step((dry * dR + wetMix * resR) * norm);
    }
};

// Pitch-neutral, softly modulated 4-line Hadamard FDN micro-sanctuary (19–53 ms).
struct GlassHalo {
    static constexpr int kLines = 4;
    Delay d[kLines];
    OnePoleLp damp[kLines];
    float baseLen[kLines] = {911.0f, 1381.0f, 1973.0f, 2543.0f};
    float lfoPh[kLines] = {0.0f, 0.25f, 0.51f, 0.77f};
    float lfoInc[kLines] = {};
    float modDepth = 10.0f;

    void init(float rate) {
        const float s = rate / 48000.0f;
        static constexpr float kBase[kLines] = {911.0f, 1381.0f, 1973.0f, 2543.0f};
        static constexpr float kRates[kLines] = {0.29f, 0.41f, 0.53f, 0.37f};
        modDepth = 9.0f * s;
        for (int k = 0; k < kLines; ++k) {
            baseLen[k] = kBase[k] * s;
            d[k].init(size_t(baseLen[k] + modDepth + 16.0f));
            damp[k].set(4600.0f - 350.0f * float(k), rate);
            lfoInc[k] = kRates[k] / rate;
        }
        clear();
    }

    void clear() {
        for (int k = 0; k < kLines; ++k) {
            d[k].clear();
            damp[k].y = 0.0f;
        }
    }

    inline void process(float inL, float inR, float &outL, float &outR, float wet = 0.28f, float fb = 0.44f) {
        float y[kLines];
        for (int k = 0; k < kLines; ++k) {
            lfoPh[k] += lfoInc[k];
            if (lfoPh[k] >= 1.0f)
                lfoPh[k] -= 1.0f;
            const float m = modDepth * std::sin(kTwoPi * lfoPh[k]);
            y[k] = damp[k].step(d[k].read(baseLen[k] + m));
        }
        const float s0 = y[0] + y[1], d0 = y[0] - y[1];
        const float s1 = y[2] + y[3], d1 = y[2] - y[3];
        const float h0 = 0.5f * (s0 + s1);
        const float h1 = 0.5f * (d0 + d1);
        const float h2 = 0.5f * (s0 - s1);
        const float h3 = 0.5f * (d0 - d1);

        d[0].push(inL * 0.55f + fb * h0);
        d[1].push(inR * 0.55f + fb * h1);
        d[2].push(inL * 0.45f - inR * 0.15f + fb * h2);
        d[3].push(inR * 0.45f - inL * 0.15f + fb * h3);

        const float wL = 0.55f * (y[0] + y[2]) + 0.20f * (y[1] - y[3]);
        const float wR = 0.55f * (y[1] + y[3]) + 0.20f * (y[0] - y[2]);
        outL = inL * (1.0f - 0.18f * wet) + wL * wet;
        outR = inR * (1.0f - 0.18f * wet) + wR * wet;
    }
};

class AeolianVoice {
public:
    struct Control {
        float hz = 440.0f;
        float press = 0.55f;
        float height = 0.50f;
        float fluid = 0.30f;
        float vel = 0.70f;
        bool gate = false;
    };

    void init(float rate, uint32_t seed = 0xAE011A4u) {
        m_rate = rate;
        m_rng = Rng(seed);
        m_vessel.init(rate);
        m_halo.init(rate);
        m_airBpL.set(2800.0f, 1.35f, rate);
        m_airBpR.set(3250.0f, 1.35f, rate);
        m_airPitchL.set(440.0f, 4.5f, rate);
        m_airPitchR.set(440.0f, 4.5f, rate);
        m_jetLp.set(5200.0f, rate);
        m_dcL.r = m_dcR.r = std::exp(-kTwoPi * 16.0f / rate);
        silence();
    }

    void silence() {
        for (int m = 0; m < kModes; ++m) {
            m_modeA[m].reset();
            m_modeHz[m] = 440.0f * kModeSpecs[m].ratio;
            m_modeDrift[m] = 0.0f;
            m_modeDriftTgt[m] = 0.0f;
        }
        for (int m = 0; m < kPairedModes; ++m)
            m_modeB[m].reset();
        m_vessel.reset();
        m_halo.clear();
        m_airBpL.reset();
        m_airBpR.reset();
        m_airPitchL.reset();
        m_airPitchR.reset();
        m_jetLp.y = 0.0f;
        m_dcL = DcBlock{0.0f, 0.0f, m_dcL.r};
        m_dcR = DcBlock{0.0f, 0.0f, m_dcR.r};
        m_hz = 440.0f;
        m_prevHz = 440.0f;
        m_glideEnergy = 0.0f;
        m_valve = 0.0f;
        m_press = 0.0f;
        m_height = 0.5f;
        m_fluid = 0.3f;
        m_edgeVel = 0.0f;
        m_slosh1Pos = m_slosh1Vel = 0.0f;
        m_slosh2Pos = m_slosh2Vel = 0.0f;
        m_gustLp1 = m_gustLp2 = 0.0f;
        m_fluidCharge = 0.0f;
        m_bloomEnv = 0.0f;
        m_heldF0 = 0.0f;
        m_prevGate = false;
        m_fresh = true;
        m_sleeping = true;
        m_quiet = 0;
        m_peak = 0.0f;
        m_subCount = 0;
        m_onsetAge = 0.0f;
        m_pitchSettle = 0.0f;
    }

    bool active() const { return !m_sleeping; }
    float peakLevel() const { return m_peak; }
    float sloshPosition() const { return m_slosh1Pos; }

    void render(float *outL, float *outR, int n, const Control &in, float gain = 1.0f) {
        const float targetHz = safeClamp(in.hz, 55.0f, m_rate * 0.24f, 440.0f);
        const float targetPress = safeClamp(in.press, 0.0f, 1.0f, 0.5f);
        const float targetHeight = safeClamp(in.height, 0.0f, 1.0f, 0.5f);
        const float targetFluid = safeClamp(in.fluid, 0.0f, 1.0f, 0.3f);
        const float targetVel = safeClamp(in.vel, 0.05f, 1.0f, 0.7f);
        const bool gate = in.gate;
        using namespace voicing;

        if (gate && m_sleeping) {
            m_sleeping = false;
            m_quiet = 0;
            m_onsetAge = 0.0f;
        }
        if (m_sleeping) {
            std::fill(outL, outL + n, 0.0f);
            std::fill(outR, outR + n, 0.0f);
            return;
        }

        auto modeRatio = [&](int m) -> float {
            const float r = kModeSpecs[m].ratio;
            if (m == 0)
                return 1.0f;
            if (kModeSpecs[m].aurora) {
                const float halfBase = (m == 4) ? 4.5f : 9.0f;
                return halfBase + (r - halfBase) * kDispScale;
            }
            const float intBase = std::round(r);
            return intBase + (r - intBase) * kDispScale;
        };

        if (m_fresh) {
            m_hz = targetHz;
            m_prevHz = targetHz;
            for (int m = 0; m < kModes; ++m) {
                m_modeHz[m] = targetHz * modeRatio(m);
                m_modeDrift[m] = 0.18f * m_rng.bipolar();
                m_modeDriftTgt[m] = 0.30f * m_rng.bipolar();
            }
            m_height = targetHeight;
            m_fluid = targetFluid;
            m_press = targetPress;
            m_valve = 0.0f;
            m_slosh1Pos = 0.35f * m_rng.bipolar();
            m_slosh1Vel = 0.0f;
            m_slosh2Pos = 0.28f * m_rng.bipolar();
            m_slosh2Vel = 0.0f;
            m_pitchSettle = -4.5f * (0.4f + 0.6f * (1.0f - targetPress));
            m_fresh = false;
            m_subCount = 0;
        }

        if (m_prevGate && !gate && m_fluidCharge > 0.18f) {
            const float charge = clampf((m_fluidCharge - 0.16f) / 0.65f, 0.0f, 1.0f);
            m_bloomEnv = std::max(m_bloomEnv, charge * clampf(0.35f + 0.65f * m_press, 0.0f, 1.0f));
        }
        if (gate && !m_prevGate) {
            m_onsetAge = 0.0f;
            m_pitchSettle = -4.0f * (0.35f + 0.65f * (1.0f - targetPress));
        }
        m_prevGate = gate;

        const float openTau =
            lerpf(0.088f, 0.026f, clampf(0.55f * targetVel + 0.45f * targetPress, 0.0f, 1.0f)) * kOnsetScale;
        const float closeTau = 0.048f * lerpf(0.85f, 1.25f, clampf(kTailScale - 0.5f, 0.0f, 1.0f));
        const float aValve = 1.0f - std::exp(-1.0f / ((gate ? openTau : closeTau) * m_rate));
        const float aCtrl = 1.0f - std::exp(-1.0f / (0.018f * m_rate));
        const float aHz = 1.0f - std::exp(-1.0f / (0.004f * m_rate));
        const float aChargeUp = 1.0f - std::exp(-1.0f / (0.38f * m_rate));
        const float aChargeDn = 1.0f - std::exp(-1.0f / (1.05f * m_rate));
        const float bloomDec = std::exp(-1.0f / (0.52f * kTailScale * m_rate));
        const float settleDec = std::exp(-1.0f / (0.075f * m_rate));
        const float glideDec = std::exp(-1.0f / (0.085f * m_rate));

        const float hiReg = clampf(std::log2(std::max(targetHz, 80.0f) / 520.0f) / 1.8f, 0.0f, 1.0f);
        const float regLevel = std::pow(clampf(targetHz / 440.0f, 0.42f, 2.8f), -0.18f) * lerpf(1.0f, 0.84f, hiReg);

        // Air-jet band: silky crystalline laminar air (1500–5400 Hz).
        const float airHz = clampf(
            lerpf(1900.0f, 4100.0f, targetHeight) * lerpf(1.0f, 0.72f, hiReg) * kTopScale + 0.45f * targetHz,
            1500.0f, 5400.0f);
        m_airBpL.set(airHz * 0.92f, 1.30f, m_rate);
        m_airBpR.set(airHz * 1.08f, 1.30f, m_rate);
        m_airPitchL.set(clampf(targetHz * 1.002f, 60.0f, 3600.0f), 4.2f, m_rate);
        m_airPitchR.set(clampf(targetHz * 0.998f, 60.0f, 3600.0f), 4.2f, m_rate);

        const float invRate = 1.0f / m_rate;
        const float dtSub = 16.0f * invRate;
        float blockPeak = 0.0f;

        for (int i = 0; i < n; ++i) {
            m_hz += (targetHz - m_hz) * aHz;
            m_press += (targetPress - m_press) * aCtrl;
            m_height += (targetHeight - m_height) * aCtrl;
            m_fluid += (targetFluid - m_fluid) * aCtrl;
            m_valve += ((gate ? 1.0f : 0.0f) - m_valve) * aValve;
            m_pitchSettle *= settleDec;
            if (gate)
                m_onsetAge += invRate;

            if (!gate && m_bloomEnv > 1e-5f)
                m_bloomEnv *= bloomDec;
            else if (gate)
                m_bloomEnv *= 0.996f;

            if (m_subCount == 0) {
                const float dLogHz = std::fabs(std::log2(std::max(m_hz, 40.0f) / std::max(m_prevHz, 40.0f))) / dtSub;
                m_prevHz = m_hz;
                const float glideInst = clampf(dLogHz * 0.18f, 0.0f, 1.0f);
                m_glideEnergy = std::max(glideInst, m_glideEnergy * std::pow(glideDec, 16.0f));

                // Two-mode gravity-capillary liquid meniscus ODE (~0.38–2.1 Hz).
                const float f1 = lerpf(0.95f, 0.56f, m_fluid) * kSloshRate;
                const float f2 = lerpf(2.05f, 1.24f, m_fluid) * kSloshRate;
                const float w1 = kTwoPi * f1;
                const float w2 = kTwoPi * f2;
                const float z1 = lerpf(0.13f, 0.07f, m_fluid);
                const float z2 = lerpf(0.19f, 0.11f, m_fluid);

                const float pump1 = (1.15f * m_fluidCharge + 2.8f * m_glideEnergy) *
                                    (std::sin(2.3f * m_slosh2Pos + 0.7f) + 0.45f * m_rng.bipolar());
                const float pump2 = (0.90f * m_fluidCharge + 3.2f * m_glideEnergy) *
                                    (std::cos(1.9f * m_slosh1Pos) + 0.55f * m_rng.bipolar());

                const float acc1 = -(w1 * w1) * (m_slosh1Pos + 0.18f * m_slosh1Pos * m_slosh1Pos * m_slosh1Pos) -
                                   2.0f * z1 * w1 * m_slosh1Vel + (w1 * w1) * pump1;
                const float acc2 = -(w2 * w2) * m_slosh2Pos - 2.0f * z2 * w2 * m_slosh2Vel + (w2 * w2) * pump2;

                m_slosh1Vel = clampf(m_slosh1Vel + acc1 * dtSub, -4.0f, 4.0f);
                m_slosh1Pos = clampf(m_slosh1Pos + m_slosh1Vel * dtSub, -1.25f, 1.25f);
                m_slosh2Vel = clampf(m_slosh2Vel + acc2 * dtSub, -6.0f, 6.0f);
                m_slosh2Pos = clampf(m_slosh2Pos + m_slosh2Vel * dtSub, -1.25f, 1.25f);

                const float slosh = clampf(0.72f * m_slosh1Pos + 0.36f * m_slosh2Pos, -1.3f, 1.3f);

                // Organic laminar wind gusting (slow 1/f turbulence ~0.6–2.4 Hz).
                const float gA1 = 1.0f - std::exp(-kTwoPi * 2.2f * dtSub);
                const float gA2 = 1.0f - std::exp(-kTwoPi * 0.78f * dtSub);
                m_gustLp1 += (m_rng.bipolar() - m_gustLp1) * gA1;
                m_gustLp2 += (m_gustLp1 - m_gustLp2) * gA2;
                const float gust = clampf(m_gustLp2 * 8.2f, -0.40f, 0.40f);

                const float dStep = 1.0f - std::exp(-dtSub / 0.24f);
                for (int m = 0; m < kModes; ++m) {
                    if (m_rng.unit() < dtSub * 2.4f)
                        m_modeDriftTgt[m] = m_rng.bipolar();
                    m_modeDrift[m] += (m_modeDriftTgt[m] - m_modeDrift[m]) * dStep;
                }

                const float hopfRaw = clampf((m_press - 0.06f) / 0.94f, 0.0f, 1.0f);
                const float hopfTone = std::pow(hopfRaw, 1.12f);
                const float gustScale = lerpf(0.45f, 0.22f, m_press);
                const float jetTone =
                    m_valve * clampf((0.12f + 0.88f * hopfTone) * (1.0f + gustScale * gust), 0.02f, 1.25f);

                const float bNorm = clampf((m_press - 0.32f) / 0.62f, 0.0f, 1.0f);
                const float bifurcate = bNorm * bNorm * (3.0f - 2.0f * bNorm);
                const float postRelease = (1.0f - m_valve) * m_bloomEnv;

                const float baseSplitCents =
                    lerpf(1.6f, 8.8f, m_fluid) * kSloshDepth * (0.68f + 0.42f * std::fabs(slosh));
                const float fluidDamp = lerpf(1.12f, 0.52f, m_fluid);
                const float regT60 = std::pow(clampf(m_hz / 440.0f, 0.35f, 3.0f), -0.38f);
                const float hiTame = lerpf(1.05f, 0.36f, hiReg);
                const float yAurora = lerpf(0.58f, 1.28f, m_height);

                const float f0Now = m_hz * std::exp2(m_pitchSettle / 1200.0f);

                for (int m = 0; m < kModes; ++m) {
                    const ModeSpec &ms = kModeSpecs[m];
                    const float aModeHz = 1.0f - std::exp(-dtSub / ms.glideTau);
                    const float targetModeHz = f0Now * modeRatio(m);
                    m_modeHz[m] += (targetModeHz - m_modeHz[m]) * aModeHz;

                    const float refrCents =
                        (m >= 2 ? (1.4f + 2.8f * m_fluid) * kSloshDepth * slosh * ms.splitScale * 0.45f : 0.0f);
                    const float fm = m_modeHz[m] * std::exp2(refrCents / 1200.0f);
                    const float highFactor = m == 0 ? 1.0f : lerpf(1.0f, fluidDamp, clampf(float(m) / 5.5f, 0.0f, 1.0f));
                    const float relFactor = (!gate && m == 0) ? 0.78f : 1.0f;
                    const float t60 = ms.decayBase * kTailScale * regT60 * highFactor * relFactor;

                    m_modeA[m].setFreqAndDecay(fm, t60, m_rate);

                    // Dramatic nodal caustic shading: partials genuinely glint & trade luminance as oil tilts!
                    const float causticDepth = clampf((0.12f + 0.30f * m_fluid) * kSloshDepth, 0.0f, 0.62f);
                    const float causticWave = 1.0f + (m >= 1 ? causticDepth * std::sin(2.3f * slosh + ms.nodePhase) : 0.0f);
                    const float driftMod = 1.0f + (m == 0 ? 0.08f : 0.24f) * m_modeDrift[m];

                    float varWeight = 1.0f;
                    if (ms.aurora)
                        varWeight = kAuroraGain;
                    else if (m == 2 || m == 5)
                        varWeight = kOddWeight;
                    else if (m == 1 || m == 3)
                        varWeight = kOctWeight;

                    const float pGate = clampf((m_press - ms.pressFloor) / std::max(1.0f - ms.pressFloor, 0.22f), 0.0f, 1.0f);
                    const float pLock = m == 0 ? (0.30f + 0.70f * hopfTone) : std::pow(pGate, ms.aurora ? 1.20f : 0.85f);
                    float tgt = jetTone * varWeight *
                                (ms.baseAmp * (0.28f + 0.72f * pLock) +
                                 ms.pressCurve * bifurcate * (ms.aurora ? yAurora : 0.78f)) *
                                causticWave * driftMod;

                    if (m >= 2)
                        tgt *= lerpf(1.08f, 0.60f, m_fluid) * hiTame;

                    float modeDrive = m_valve;
                    if (ms.postBloom > 0.0f && postRelease > 0.01f) {
                        const float bloomCap = std::min(0.20f * ms.postBloom * kAuroraGain * postRelease * hiTame * yAurora,
                                                        std::max(m_heldF0 * 0.32f, 0.04f));
                        if (bloomCap > tgt) {
                            tgt = bloomCap;
                            modeDrive = std::max(modeDrive, clampf(postRelease * 1.05f, 0.0f, 0.90f));
                        }
                    }

                    const float tauScale =
                        lerpf(1.30f, 0.68f, clampf(0.5f * targetVel + 0.5f * m_press, 0.0f, 1.0f)) * kOnsetScale;
                    const float grow = invRate / std::max(ms.bloomTau * tauScale, 0.006f);
                    m_modeA[m].updateActiveRadius(modeDrive, tgt, grow);

                    if (m < kPairedModes) {
                        const float splitCents = baseSplitCents * ms.splitScale;
                        const float fmB = fm * std::exp2(splitCents / 1200.0f);
                        m_modeB[m].setFreqAndDecay(fmB, t60 * 0.97f, m_rate);
                        const float bBase = 0.36f + 0.52f * m_fluid;
                        const float bShare =
                            clampf(bBase + 0.22f * std::sin(1.8f * slosh + ms.nodePhase), 0.22f, 0.98f);
                        m_modeB[m].updateActiveRadius(modeDrive, tgt * bShare, grow * 0.82f);
                    }
                }

                if (gate) {
                    const float f0Amp = std::sqrt(m_modeA[0].re * m_modeA[0].re + m_modeA[0].im * m_modeA[0].im);
                    m_heldF0 += (f0Amp - m_heldF0) * (1.0f - std::exp(-dtSub / 0.12f));
                }

                m_vessel.update(m_height, m_fluid, m_hz, slosh, dtSub);
            }
            m_subCount = (m_subCount + 1) & 15;

            const float turb = m_jetLp.step(m_rng.bipolar());
            const float jetAir = m_valve * (0.20f + 0.80f * std::pow(m_press, 0.72f));
            const float seedBurst = gate ? std::exp(-m_onsetAge / 0.028f) * (0.40f + 0.60f * targetVel) : 0.0f;
            // Delicate wet-glass rim glint right out of onset (peaks smoothly ~25ms, zero click).
            const float glintEnv =
                gate ? kRimGlint * (m_onsetAge / 0.024f) * std::exp(-m_onsetAge / 0.028f) * (0.4f + 0.6f * targetVel) : 0.0f;
            const float postSeed = (1.0f - m_valve) * m_bloomEnv;
            const float sloshNow = clampf(0.72f * m_slosh1Pos + 0.36f * m_slosh2Pos, -1.3f, 1.3f);

            float sumL = 0.0f, sumR = 0.0f;
            float edgeNext = 0.0f;
            const float causticMix = clampf((0.26f + 0.60f * m_fluid + 0.14f * m_fluidCharge) * kSloshDepth, 0.18f, 1.15f);

            for (int m = 0; m < kModes; ++m) {
                const ModeSpec &ms = kModeSpecs[m];
                const float ppBreath = lerpf(1.65f, 0.85f, m_press);
                const float rimBoost = (m == 3 || m == 4 || m == 5) ? (0.0085f * glintEnv) : 0.0f;
                const float noiseSeed =
                    (jetAir * ppBreath * (0.0018f + 0.0072f * seedBurst) + rimBoost + 0.0008f * postSeed * ms.postBloom) *
                    turb * (0.35f + 0.65f * ms.baseAmp);
                const float yA = m_modeA[m].step(noiseSeed);

                float modeL = yA;
                float modeR = yA;

                // Asymmetric L/R caustic pan sweep for upper modes so light visibly glides across space!
                const float panSweep =
                    (m >= 2) ? clampf(ms.pan + 0.34f * std::sin(1.6f * sloshNow + ms.nodePhase) * std::min(kSloshDepth, 1.8f), -0.88f, 0.88f)
                             : ms.pan;
                const float gL = std::sqrt(0.5f * (1.0f - panSweep));
                const float gR = std::sqrt(0.5f * (1.0f + panSweep));

                if (m < kPairedModes) {
                    const float seedB = noiseSeed * 0.80f;
                    const float yB = m_modeB[m].step(seedB);
                    const float cW = causticMix * 0.58f;
                    modeL = (yA + cW * yB) * gL;
                    modeR = (yA + cW * (0.18f * yB + 0.86f * m_modeB[m].im)) * gR;
                } else {
                    modeL = yA * gL;
                    modeR = yA * gR;
                }

                sumL += modeL;
                sumR += modeR;

                if (m == 0)
                    edgeNext += 0.80f * yA;
                else if (m == 1)
                    edgeNext += 0.16f * yA;
            }

            m_edgeVel = clampf(edgeNext, -2.5f, 2.5f);
            const float absEdge = std::fabs(m_edgeVel);
            const float aCh = (gate && absEdge > 0.08f) ? aChargeUp : aChargeDn;
            m_fluidCharge += (clampf(absEdge * 1.45f, 0.0f, 1.0f) - m_fluidCharge) * aCh;

            float vL = 0.0f, vR = 0.0f;
            m_vessel.process(sumL, sumR, vL, vR);

            // Silk-fused laminar Aeolian air halo.
            const float nL = m_rng.bipolar();
            const float nR = m_rng.bipolar();
            const float breathProfile = lerpf(1.48f, 0.44f, std::pow(m_press, 0.75f));
            const float airLevel =
                m_valve * kBreathGain * (0.042f * breathProfile + 0.055f * seedBurst + 0.070f * m_glideEnergy) *
                lerpf(1.0f, 0.58f, m_fluid) * lerpf(1.0f, 0.58f, hiReg);
            const float airMod = 0.76f + 0.24f * fastTanh(1.8f * m_edgeVel);
            const float pitchedAirL = m_airPitchL.step(nL).band * (0.45f / 4.2f);
            const float pitchedAirR = m_airPitchR.step(nR).band * (0.45f / 4.2f);
            const float haloAirL = (m_airBpL.step(nL).band * 0.48f + pitchedAirL) * airLevel * airMod;
            const float haloAirR = (m_airBpR.step(nR).band * 0.48f + pitchedAirR) * airLevel * airMod;

            float hL = 0.0f, hR = 0.0f;
            m_halo.process(vL + haloAirL, vR + haloAirR, hL, hR, kHaloWet, kHaloFb);

            const float scale = gain * regLevel * 0.44f;
            const float yL = fastTanh(m_dcL.step(hL) * scale);
            const float yR = fastTanh(m_dcR.step(hR) * scale);

            outL[i] = yL;
            outR[i] = yR;
            blockPeak = std::max(blockPeak, std::max(std::fabs(yL), std::fabs(yR)));
        }

        m_peak = std::max(blockPeak, m_peak * std::exp(-float(n) / (0.06f * m_rate)));

        if (!gate && blockPeak < 1.5e-4f && m_valve < 1e-3f && m_bloomEnv < 1e-3f) {
            m_quiet += n;
            if (m_quiet > int(0.24f * m_rate)) {
                silence();
            }
        } else {
            m_quiet = 0;
        }
    }

private:
    float m_rate = 48000.0f;
    Rng m_rng;
    ComplexMode m_modeA[kModes];
    ComplexMode m_modeB[kPairedModes];
    float m_modeHz[kModes] = {};
    float m_modeDrift[kModes] = {};
    float m_modeDriftTgt[kModes] = {};
    GlassVessel m_vessel;
    GlassHalo m_halo;
    Svf m_airBpL, m_airBpR;
    Svf m_airPitchL, m_airPitchR;
    OnePoleLp m_jetLp;
    DcBlock m_dcL, m_dcR;

    float m_hz = 440.0f;
    float m_prevHz = 440.0f;
    float m_glideEnergy = 0.0f;
    float m_valve = 0.0f;
    float m_press = 0.0f;
    float m_height = 0.5f;
    float m_fluid = 0.3f;
    float m_edgeVel = 0.0f;
    float m_slosh1Pos = 0.0f, m_slosh1Vel = 0.0f;
    float m_slosh2Pos = 0.0f, m_slosh2Vel = 0.0f;
    float m_gustLp1 = 0.0f, m_gustLp2 = 0.0f;
    float m_fluidCharge = 0.0f;
    float m_bloomEnv = 0.0f;
    float m_heldF0 = 0.0f;
    float m_onsetAge = 0.0f;
    float m_pitchSettle = 0.0f;
    float m_peak = 0.0f;
    int m_subCount = 0;
    int m_quiet = 0;
    bool m_prevGate = false;
    bool m_fresh = true;
    bool m_sleeping = true;
};

} // namespace tf::aeolian
