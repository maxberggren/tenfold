#pragma once

// A felt upright acoustic piano, as physics: coupled steel unison strings
// with realistic upright inharmonicity, struck through a soft woollen muffler
// rail by a nonlinear felt hammer, coupled at a shared spruce bridge into a
// multi-mode upright soundboard, key-tuned sympathetic strings, and an
// intimate wooden cabinet cavity.
//
//   the strings     bichords in the bass (2 wound strings below B♭2) and
//                   trichords in the mid and treble (3 plain steel strings),
//                   each a digital waveguide with Fletcher stiffness modelled
//                   by cascaded first-order dispersive allpass filters
//                   (Van Duyne & Smith 1994), an exact phase-matched
//                   fractional-delay allpass (sub-cent tuning across all 88
//                   keys), and a frequency-dependent loop loss filter whose
//                   fundamental gain compensates its own roll-off.
//   the bridge      all unison strings of a note terminate on one yielding
//                   spruce bridge (Weinreich 1977). When struck in phase,
//                   the symmetric mode drives the bridge hard and radiates
//                   fast (the prompt sound); as the slightly detuned unison
//                   strings drift out of phase, they cancel at the bridge and
//                   ring on slowly (the warm, beating singing aftersound).
//   the hammer      soft woollen muffler cloth over a dense felt hammer core
//                   (Hunt–Crossley / Stulov compliance): a soft touch (pp)
//                   makes a long, cushioned contact that acts as a natural
//                   low-pass (centroid ~450–650 Hz) with an intimate felt
//                   thump; a firm touch (ff) compresses the wool into the
//                   denser core, shortening contact and unveiling singing
//                   harmonics up to 3–5 kHz without harshness. Injected
//                   through the strike-point comb (at 1/7 to 1/10 of the
//                   string) to suppress the dissonant 7th–9th partials.
//   the mechanics   a close-miked upright's quiet humanity: a warm low-mid
//                   wood key-bed and woollen felt thud on impact (present
//                   and intimate at pp, never boomy at ff) and a subtle
//                   breathy felt damper whisper when keys are released.
//   the soundboard  one shared stereo upright spruce body per instrument
//                   (parallel modal bank across 118–1620 Hz), paired with
//                   key-tuned sympathetic strings and a warm 4-line wooden
//                   cabinet early-reflection network that sleeps at zero CPU
//                   once silent.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "dsp.h"

namespace tf::feltpiano {

// --- upright piano string scaling -------------------------------------------

// Two wound strings per note in the bass (below B♭2), three plain steel
// strings per note in the midrange and treble.
inline int unisonCount(float midi) { return midi < 46.0f ? 2 : 3; }

// Fletcher's inharmonicity coefficient B for a compact upright piano:
// shorter strings than a concert grand yield richer, warmer partial stretch
// (f_n = n * f0 * sqrt(1 + B * n^2)). Wound bass strings dip near the break
// around A2, then plain steel stiffness climbs smoothly into the treble.
inline float inharmonicityB(float midi) {
    const float m = clampf(midi, 21.0f, 108.0f);
    if (m < 46.0f) {
        // Bass wound strings: ~3.6e-4 at A0 down to ~2.1e-4 at A2.
        const float u = (m - 21.0f) / 25.0f;
        return 3.6e-4f * std::exp(-0.54f * u);
    }
    // Plain steel treble/midrange: ~2.9e-4 at B♭2, ~4.8e-4 at C4, ~1.25e-3 at
    // C5, ~3.4e-3 at C6, ~9.0e-3 at C7.
    return 4.8e-4f * std::exp2((m - 60.0f) / 8.5f);
}

// Relative hammer strike point beta = x_h / L along the string: about 1/7 in
// the bass, 1/8 in the middle, 1/10 up high, notching out the 7th–9th partials.
inline float strikeRatio(float midi) {
    const float u = clampf((midi - 24.0f) / 72.0f, 0.0f, 1.0f);
    return lerpf(0.143f, 0.102f, u);
}

// Two-stage T60 decay times (seconds): prompt sound (symmetric bridge drive)
// and singing aftersound (antisymmetric unison modes), scaled by pitch.
inline void decayTimes(float midi, float &t60Prompt, float &t60After) {
    const float m = clampf(midi, 21.0f, 108.0f);
    // C2 (36): ~11.5s prompt / 26s after; C4 (60): ~8.5s / 20.0s;
    // C6 (84): ~2.8s / 6.8s; C7 (96): ~1.4s / 3.4s.
    const float scale = std::exp2(-(m - 60.0f) / 14.5f);
    t60Prompt = clampf(8.5f * scale, 0.70f, 11.5f);
    t60After = clampf(20.0f * scale, 1.80f, 26.0f);
}

// Frequency-dependent loop lowpass coefficient shared by strike() and
// setIntimacy() so live intimacy glides never shift damping abruptly or pull
// tuning off pitch. Open lid sings brightly on attack while upper partials
// still warm smoothly faster than the fundamentals during sustain; high
// intimacy softly absorbs them like a thick woollen muffler rail.
inline float loopDampB(float midi, float intimacy) {
    const float pitchNorm = clampf((midi - 36.0f) / 60.0f, 0.0f, 1.0f);
    return clampf(lerpf(0.118f, 0.040f, pitchNorm) * (0.65f + 0.75f * intimacy), 0.024f, 0.24f);
}

// Felt damper T60 (seconds) on key release: warm and crisp so progressions
// stay clean without clicking or smearing.
inline float damperTime(float midi) {
    const float u = clampf((midi - 28.0f) / 68.0f, 0.0f, 1.0f);
    return lerpf(0.28f, 0.085f, u);
}

// Phase delay (samples) of a first-order allpass H(z) = (a + z^-1)/(1 + a*z^-1)
// at normalized angular frequency w (rad/sample). For a in (-1, 0), delay
// decreases with w, stretching upper partials sharp.
inline float allpassPhaseDelay(float w, float a) {
    if (w < 1e-5f)
        return (1.0f - a) / (1.0f + a);
    return 1.0f - (2.0f / w) * std::atan2(a * std::sin(w), 1.0f + a * std::cos(w));
}

// Phase delay (samples) and magnitude of one-pole lowpass (1 - b)/(1 - b*z^-1).
inline float onePolePhaseDelay(float w, float b) {
    if (b <= 1e-6f)
        return 0.0f;
    if (w < 1e-5f)
        return b / (1.0f - b);
    return std::atan2(b * std::sin(w), 1.0f - b * std::cos(w)) / w;
}

inline float onePoleMag(float w, float b) {
    if (b <= 1e-6f)
        return 1.0f;
    const float d = 1.0f - 2.0f * b * std::cos(w) + b * b;
    return (1.0f - b) / std::sqrt(std::max(d, 1e-12f));
}

// Precomputed dispersive allpass coefficients for MIDI 21..116 at a sample rate,
// fitted to Fletcher's inharmonicity curve f_n = n*f1*sqrt((1 + B*n^2)/(1 + B)).
// Built once at init(), zero search on the audio thread.
struct DispersionTable {
    static constexpr int kMinMidi = 21;
    static constexpr int kMaxMidi = 116;
    static constexpr int kCount = kMaxMidi - kMinMidi + 1;
    float rate = 0;
    float a[kCount] = {};
    int stages[kCount] = {};

    void build(float r) {
        if (std::fabs(r - rate) < 1.0f)
            return;
        rate = r;
        for (int idx = 0; idx < kCount; ++idx) {
            const float midi = float(kMinMidi + idx);
            const float hz = midiToHz(midi);
            const float period = rate / hz;
            const int M = period >= 44.0f ? 4 : period >= 22.0f ? 2 : 1;
            stages[idx] = M;
            if (period < 10.0f) {
                a[idx] = 0.0f;
                continue;
            }
            const float B = inharmonicityB(midi);
            const float w1 = kTwoPi * hz / rate;
            // Pick the highest reference partial n in [3..6] comfortably below Nyquist.
            int nRef = 6;
            while (nRef > 2 && float(nRef) * hz > 0.24f * rate)
                --nRef;
            const float wN = float(nRef) * w1;
            const float targetRatio = std::sqrt((1.0f + B * float(nRef * nRef)) / (1.0f + B));
            const float targetDrop = period * (1.0f - 1.0f / targetRatio);

            // Keep total allpass delay <= 42% of the loop so the integer delay line
            // always has generous headroom (>= 4 samples).
            const float maxPerStage = std::max(1.05f, (0.42f * period) / float(M));
            const float alphaCap = clampf((maxPerStage - 1.0f) / (maxPerStage + 1.0f), 0.0f, 0.80f);

            float lo = 0.0f, hi = alphaCap;
            for (int it = 0; it < 20; ++it) {
                const float mid = 0.5f * (lo + hi);
                const float coef = -mid;
                const float drop = float(M) * (allpassPhaseDelay(w1, coef) - allpassPhaseDelay(wN, coef));
                if (drop < targetDrop)
                    lo = mid;
                else
                    hi = mid;
            }
            a[idx] = -0.5f * (lo + hi);
        }
    }

    void lookup(float midi, int &outStages, float &outA) const {
        const float pos = clampf(midi - float(kMinMidi), 0.0f, float(kCount - 1));
        const int i = std::min(int(pos), kCount - 2);
        const float t = pos - float(i);
        // Only interpolate when both neighbours share the same cascade order M.
        if (stages[i] == stages[i + 1]) {
            outStages = stages[i];
            outA = lerpf(a[i], a[i + 1], t);
        } else {
            const int nearest = t < 0.5f ? i : i + 1;
            outStages = stages[nearest];
            outA = a[nearest];
        }
    }
};

inline const DispersionTable &dispersionFor(float rate) {
    // Common rates cached statically; fallback handles arbitrary sample rates.
    static DispersionTable t48, t44, tOther;
    if (std::fabs(rate - 48000.0f) < 1.0f) {
        t48.build(48000.0f);
        return t48;
    }
    if (std::fabs(rate - 44100.0f) < 1.0f) {
        t44.build(44100.0f);
        return t44;
    }
    tOther.build(rate);
    return tOther;
}

// Call before the audio thread starts so the dispersion table is ready.
inline void prepare(float rate = 48000.0f) { (void)dispersionFor(rate); }

// --- single piano string waveguide ------------------------------------------

struct StringLoop {
    static constexpr int kBufSize = 2048; // up to ~2040 samples: down to 23.5 Hz at 48 kHz
    static constexpr int kBufMask = kBufSize - 1;
    static constexpr int kMaxDisp = 4;

    float buf[kBufSize] = {};
    int w = 0;
    int delayInt = 100;

    // Exact phase-matched 1st-order Thiran fractional delay allpass.
    float fracC = 0, fracX = 0, fracY = 0;
    // Cascaded 1st-order dispersive allpass filters for Fletcher inharmonicity.
    int apM = 4;
    float apA = 0;
    float apX[kMaxDisp] = {}, apY[kMaxDisp] = {};
    // Frequency-dependent loop damping (one-pole lowpass).
    float lpB = 0.08f, lpY = 0;
    // Per-period intrinsic string gain (compensated for lpB at f1).
    float gInt = 0.996f;

    void clear() {
        std::fill(std::begin(buf), std::end(buf), 0.0f);
        w = 0;
        fracX = fracY = lpY = 0;
        for (int k = 0; k < kMaxDisp; ++k)
            apX[k] = apY[k] = 0;
    }

    // Tunes the waveguide to `hz` with dispersion (stages, a), loop damping
    // `dampB`, and intrinsic fundamental decay `t60After` (seconds).
    void tune(float hz, float rate, int dispStages, float dispA, float dampB, float t60After, bool preserveState) {
        hz = clampf(hz, 25.0f, rate * 0.24f);
        apM = std::clamp(dispStages, 0, kMaxDisp);
        apA = clampf(dispA, -0.82f, 0.0f);
        lpB = clampf(dampB, 0.0f, 0.65f);

        const float w1 = kTwoPi * hz / rate;
        const float tauAp = float(apM) * allpassPhaseDelay(w1, apA);
        const float tauLp = onePolePhaseDelay(w1, lpB);
        const float totalDelay = rate / hz;
        float rem = totalDelay - tauAp - tauLp;
        if (rem < 2.6f) {
            // Extreme treble safety: reduce dispersion before letting loop delay collapse.
            apM = 0;
            apA = 0;
            rem = std::max(2.6f, totalDelay - tauLp);
        }
        // Keep fractional delay in [0.5, 1.5) where 1st-order allpass has |c| <= 1/3.
        delayInt = std::clamp(int(std::floor(rem - 0.5f)), 2, kBufSize - 4);
        const float frac = clampf(rem - float(delayInt), 0.15f, 1.85f);
        const float t1 = 0.5f * w1 * (1.0f - frac);
        const float t2 = 0.5f * w1 * (1.0f + frac);
        fracC = std::fabs(t2) > 1e-6f ? std::sin(t1) / std::sin(t2) : (1.0f - frac) / (1.0f + frac);
        fracC = clampf(fracC, -0.72f, 0.72f);

        const float targetLoop = std::pow(10.0f, -3.0f / std::max(0.05f, t60After * hz));
        const float lpAtF1 = onePoleMag(w1, lpB);
        gInt = clampf(targetLoop / std::max(lpAtF1, 0.5f), 0.2f, 0.99992f);

        if (!preserveState)
            clear();
    }

    // Reads the outgoing wave reaching the bridge on this sample (before
    // coupled bridge scattering and excitation injection).
    inline float readOutgoing(float gainScale, float dampB) {
        float x = buf[(w - delayInt) & kBufMask];

        // 1. Fractional delay allpass (unity gain, exact f1 phase).
        const float fy = fracC * (x - fracY) + fracX;
        fracX = x;
        fracY = fy;
        x = fy;

        // 2. Cascaded dispersive allpasses (Fletcher partial stretching).
        for (int s = 0; s < apM; ++s) {
            const float y = apA * (x - apY[s]) + apX[s];
            apX[s] = x;
            apY[s] = y;
            x = y;
        }

        // 3. Frequency-dependent viscoelastic + air loop loss.
        lpY += (1.0f - dampB) * (x - lpY);
        return lpY * (gInt * gainScale);
    }

    inline void writeIncoming(float v) {
        buf[w] = v;
        w = (w + 1) & kBufMask;
    }
};

// --- coupled unison felt piano note -----------------------------------------

class Note {
public:
    static constexpr int kMaxStrings = 3;
    static constexpr int kStrikeBuf = 320; // covers strike-point delay down to A0

    void init(float rate, uint32_t seed = 0x51A09u) {
        m_rate = rate;
        m_rng = Rng(seed ? seed : 0x51A09u);
        (void)dispersionFor(rate);
        m_envDecay = std::exp(-1.0f / (0.04f * rate));
        m_stealR = std::exp(-1.0f / (0.0022f * rate));
        m_mechWood.set(132.0f, 3.2f, rate);
        m_mechFelt.set(430.0f, 1.8f, rate);
        m_whisperBp.set(780.0f, 1.1f, rate);
        m_whisperLp.set(2200.0f, rate);
        reset();
    }

    void reset() {
        for (auto &s : m_str)
            s.clear();
        std::fill(std::begin(m_strikeBuf), std::end(m_strikeBuf), 0.0f);
        m_strikeW = 0;
        m_hamPos = m_hamLen = 0;
        m_coreLen = 0;
        m_hamLp1 = m_hamLp2 = m_hamInt = 0;
        m_mechLeft = 0;
        m_whisperEnv = 0;
        m_mechWood.reset();
        m_mechFelt.reset();
        m_whisperBp.reset();
        m_whisperLp.y = 0;
        m_dcL = DcBlock{};
        m_dcR = DcBlock{};
        m_lastL = m_prevL = m_lastR = m_prevR = 0.0f;
        m_stealL1 = m_stealL2 = m_stealR1 = m_stealR2 = 0.0f;
        m_stealActive = false;
        m_unisonSpread = 0.0f;
        m_env = 0;
        m_active = false;
        m_releasing = false;
        m_quietBlocks = 0;
        m_dampScale = 1.0f;
        m_dampTarget = 1.0f;
        m_restrikeDampLeft = 0;
    }

    // Strikes the piano key at `midi` with velocity `vel` (0..1) and felt
    // intimacy `intimacy` (0 = open lid upright, 0.55 = warm felt, 1 = thick wool).
    void strike(float midi, float vel, float intimacy = 0.55f) {
        midi = clampf(midi, 21.0f, 108.0f);
        vel = clampf(vel, 0.04f, 1.0f);
        intimacy = clampf(intimacy, 0.0f, 1.0f);

        const bool wasActive = m_active;
        const bool sameNote = wasActive && std::fabs(midi - m_midi) < 0.25f;
        // If stealing a ringing slot for a different pitch, capture its last
        // two stereo samples into a C1-smooth 2.2 ms critically-damped decay
        // so clearing the waveguides produces zero click or derivative spike.
        if (wasActive && !sameNote &&
            (std::fabs(m_lastL) + std::fabs(m_lastR) + std::fabs(m_prevL) + std::fabs(m_prevR) > 1e-6f)) {
            m_stealL1 = m_lastL;
            m_stealL2 = m_prevL;
            m_stealR1 = m_lastR;
            m_stealR2 = m_prevR;
            m_stealActive = true;
            m_dcL = DcBlock{};
            m_dcR = DcBlock{};
        }

        m_midi = midi;
        m_vel = vel;
        m_intimacy = intimacy;
        m_hz = midiToHz(midi);
        m_numStrings = unisonCount(midi);
        m_releasing = false;
        m_active = true;
        m_quietBlocks = 0;

        // Dispersion lookup for this key.
        int dispM = 4;
        float dispA = 0.0f;
        dispersionFor(m_rate).lookup(midi, dispM, dispA);

        // Two-stage decay times & frequency-dependent loop lowpass.
        float t60Prompt = 3.6f, t60After = 11.5f;
        decayTimes(midi, t60Prompt, t60After);
        // Slightly more upper-partial absorption when thick wool felt rail sits
        // close to the strings; open lid rings brighter.
        const float pitchNorm = clampf((midi - 36.0f) / 60.0f, 0.0f, 1.0f);
        m_baseLpB = loopDampB(midi, intimacy);
        m_curLpB = m_baseLpB;
        m_targetLpB = m_baseLpB;

        // Gentle realistic upright unison detuning (cents) with tiny organic
        // per-key variance; preserved on same-note re-strikes so the physical
        // strings never jump tuning mid-ring.
        if (!sameNote || m_unisonSpread <= 0.0f)
            m_unisonSpread = lerpf(1.10f, 1.80f, pitchNorm) * (0.92f + 0.16f * m_rng.unit());
        const float spread = m_unisonSpread;
        float cents[kMaxStrings] = {0.0f, spread, -0.82f * spread};
        if (m_numStrings == 2) {
            cents[0] = -0.46f * spread;
            cents[1] = 0.54f * spread;
        }

        for (int u = 0; u < m_numStrings; ++u) {
            const float uhz = m_hz * std::exp2(cents[u] / 1200.0f);
            m_str[u].tune(uhz, m_rate, dispM, dispA, m_baseLpB, t60After, sameNote);
        }

        // Weinreich coupled bridge scattering parameter beta:
        // Symmetric in-phase mode loses extra factor (1 - U*beta) per period
        // to produce t60Prompt, while antisymmetric modes coast on t60After.
        const float gInt = std::pow(10.0f, -3.0f / std::max(0.05f, t60After * m_hz));
        const float gPrompt = std::pow(10.0f, -3.0f / std::max(0.05f, t60Prompt * m_hz));
        const float symDrop = clampf(1.0f - gPrompt / std::max(gInt, 1e-4f), 0.001f, 0.14f);
        m_bridgeBeta = symDrop / float(m_numStrings);

        // Bridge damper scale: 1.0 while held (undamped).
        m_dampScale = 1.0f;
        m_dampTarget = 1.0f;
        m_dampSmooth = 1.0f - std::exp(-1.0f / (0.012f * m_rate));
        // If re-striking the exact same ringing key, the soft hammer absorbs
        // ~35% of existing string swing over 2 ms (no click!).
        if (sameNote) {
            m_restrikeDampLeft = std::max(1, int(0.002f * m_rate));
            m_restrikeMul = std::pow(0.65f, 1.0f / float(m_restrikeDampLeft));
        } else {
            m_restrikeDampLeft = 0;
        }

        // --- Soft felt hammer excitation ---
        // Contact duration: longer in bass, longer at soft velocities (soft
        // wool cushion), shorter at ff as the wool compresses into the core.
        const float pitchTc = std::pow(261.63f / clampf(m_hz, 40.0f, 2200.0f), 0.26f);
        const float velTc = lerpf(1.22f, 0.56f, std::pow(vel, 0.65f));
        const float feltTc = 0.64f + 0.52f * intimacy;
        const float tcSec = clampf(0.00160f * pitchTc * velTc * feltTc, 0.00068f, 0.0095f);
        m_hamLen = std::max(22, int(tcSec * m_rate));
        m_hamPos = 0;
        m_coreLen = std::max(18, int(0.46f * tcSec * m_rate));
        // Inner dense felt core speaks progressively above mf, unveiling rich
        // singing harmonics up to 3–5 kHz at ff as the soft wool compresses.
        const float hard = clampf((vel - 0.22f) / 0.78f, 0.0f, 1.0f);
        m_woolAmt = lerpf(1.0f, 0.24f, hard * (1.15f - 0.45f * intimacy));
        m_coreAmt = 1.75f * std::pow(hard, 1.15f) * (1.38f - 0.68f * intimacy);

        // Two-pole felt viscoelastic lowpass cutoff:
        // pp (~540 Hz) -> woollen intimacy (centroid ~450-620 Hz);
        // mf (~3300 Hz) -> warm singing; ff (~8200 Hz) -> singing harmonics
        // up to 3-5 kHz without >6 kHz harshness or derivative spikes.
        const float feltHz = clampf((540.0f + 8600.0f * vel * vel) * (1.42f - 0.72f * intimacy) *
                                        std::pow(clampf(m_hz, 60.0f, 2000.0f) / 261.63f, 0.25f),
                                    380.0f, 8200.0f);
        m_hamLpA = 1.0f - std::exp(-kTwoPi * feltHz / m_rate);
        // Leaky momentum-to-displacement integrator after the strike-point comb:
        // restores natural 1/n harmonic balance so chord fundamentals dominate
        // sustain while preserving exact 7th–9th partial strike-point notching.
        const float intHz = clampf(0.95f * m_hz, 45.0f, 900.0f);
        m_hamIntA = 1.0f - std::exp(-kTwoPi * intHz / m_rate);
        m_hamBright = 0.56f + 1.95f * std::pow(hard, 1.05f) * (1.25f - 0.75f * intimacy);
        if (!sameNote) {
            m_hamLp1 = m_hamLp2 = m_hamInt = 0.0f;
            std::fill(std::begin(m_strikeBuf), std::end(m_strikeBuf), 0.0f);
        }

        // Strike-point comb delay (samples): tau = beta * period.
        const float period = m_rate / m_hz;
        m_strikeDelay = std::clamp(int(std::lround(strikeRatio(midi) * period)), 2, kStrikeBuf - 2);

        // Excitation gain calibrated for musical dynamic range (~10-13 dB pp->ff,
        // ~3.5-4.5 dB mf->ff), flat loudness across bass/mid/treble, and
        // comb-overlap compensation so shorter ff hammer contacts open harmonics
        // cleanly without slamming the soundboard limiter.
        const float dyn = 0.06f + 0.94f * std::pow(vel, 0.72f);
        const float regComp = std::pow(clampf(183.5f / period, 0.20f, 5.0f), 0.34f);
        const float tcComp = std::pow(tcSec / 0.0018f, 0.28f);
        const float pulseNorm =
            1.0f / (std::max(0.65f, m_woolAmt + 0.46f * m_coreAmt) * (0.85f + 0.48f * m_hamBright));
        const float feltComp = 1.0f + 0.22f * intimacy;
        m_hamAmp = 0.27f * dyn * regComp * tcComp * pulseNorm * feltComp;

        // Slight per-string hammer alignment variation (real hammers never hit
        // all three unison strings with mathematically identical force).
        for (int u = 0; u < kMaxStrings; ++u)
            m_strExcGain[u] = 1.0f + 0.07f * m_rng.bipolar();

        // --- Subtle mechanical realism (onset key-bed/felt thud + damper lift breath) ---
        // Present and intimate on soft touches, sub-linear at ff so loud chords
        // stay crisp and never boomy.
        m_mechLen = std::max(18, int((0.0060f + 0.0045f * intimacy) * m_rate));
        m_mechLeft = m_mechLen;
        m_mechAmp = (0.028f + 0.030f * std::sqrt(vel)) * (0.48f + 0.88f * intimacy);
        // Slightly lower wood knock in bass, higher in treble.
        m_mechWood.set(lerpf(112.0f, 176.0f, pitchNorm), 3.0f, m_rate);
        m_mechFelt.set(lerpf(350.0f, 580.0f, pitchNorm), 1.6f, m_rate);
        // Quiet wool damper-lift whisper on fresh key press (intimate at pp).
        if (!sameNote) {
            const float liftAmp = (0.0055f + 0.0045f * vel) * (0.45f + 0.85f * intimacy);
            m_whisperEnv = std::max(m_whisperEnv, liftAmp);
            m_whisperMul = std::exp(-1.0f / (0.016f * m_rate));
        }

        // Keybed stereo pan (pianist's perspective: bass warmly left, treble right).
        const float pan = clampf((midi - 60.0f) / 22.0f, -1.0f, 1.0f) * 0.64f;
        m_panL = std::sqrt(0.5f * (1.0f - pan));
        m_panR = std::sqrt(0.5f * (1.0f + pan));
        m_env = std::max(m_env, 0.05f * dyn);
    }

    // Drops the felt damper onto the strings (or faster damp in `fastSec` when
    // a new chord replaces the old one). Adds a delicate felt damper whisper.
    void release(float fastSec = 0.0f) {
        if (!m_active)
            return;
        m_releasing = true;
        const float t60 = fastSec > 0.0f ? clampf(fastSec, 0.012f, 0.5f) : damperTime(m_midi);
        const float targetLoop = std::pow(10.0f, -3.0f / std::max(0.02f, t60 * m_hz));
        const float gInt = std::max(m_str[0].gInt, 0.1f);
        m_dampTarget = clampf(targetLoop / gInt, 0.35f, 1.0f);
        // Wool damper slightly darkens highs as it settles on the string.
        m_targetLpB = clampf(m_baseLpB + 0.065f, 0.02f, 0.42f);
        m_dampSmooth = 1.0f - std::exp(-1.0f / ((fastSec > 0.0f ? 0.004f : 0.014f) * m_rate));

        // Subtle breathy felt damper release whisper, scaled by remaining swing
        // (zero if string is already quiet, and quiet during fast voice steals).
        if (fastSec <= 0.0f && m_env > 0.002f) {
            const float wAmp = clampf(m_env * 0.16f, 0.0f, 0.018f) * (0.5f + 0.75f * m_intimacy);
            m_whisperEnv = std::max(m_whisperEnv, wAmp);
            m_whisperMul = std::exp(-1.0f / (0.028f * m_rate));
        }
    }

    // Update felt intimacy smoothly while ringing (vertical pad movement).
    void setIntimacy(float intimacy) {
        m_intimacy = clampf(intimacy, 0.0f, 1.0f);
        if (!m_releasing) {
            m_baseLpB = loopDampB(m_midi, m_intimacy);
            m_targetLpB = m_baseLpB;
        }
    }

    bool active() const { return m_active; }
    bool releasing() const { return m_releasing; }
    float midi() const { return m_midi; }
    float level() const { return m_env; }

    // Renders one stereo sample and adds it to (outL, outR).
    inline void step(float &outL, float &outR) {
        if (!m_active)
            return;

        // Smoothly glide damper scale and loop damping.
        m_dampScale += (m_dampTarget - m_dampScale) * m_dampSmooth;
        m_curLpB += (m_targetLpB - m_curLpB) * m_dampSmooth;

        float loopScale = m_dampScale;
        if (m_restrikeDampLeft > 0) {
            --m_restrikeDampLeft;
            loopScale *= m_restrikeMul;
        }

        // --- Hammer excitation pulse ---
        float exc = 0.0f;
        if (m_hamPos < m_hamLen) {
            const float u = float(m_hamPos) / float(m_hamLen);
            const float s = std::sin(kPi * u);
            // Smooth asymmetric felt impact pulse (C1-smooth at both ends: zero click).
            // At ff the outer wool compresses into the denser core, shifting energy
            // smoothly into 2-4 kHz harmonics without spiking total peak level.
            float force = m_woolAmt * s * s * (0.78f + 0.22f * std::cos(kPi * u));
            if (m_hamPos < m_coreLen && m_coreAmt > 0.0f) {
                const float uc = float(m_hamPos) / float(m_coreLen);
                const float sc = std::sin(kPi * uc);
                force += m_coreAmt * sc * sc;
            }
            // Tiny organic wool-grain texture inside the hammer contact.
            force *= (1.0f + 0.018f * m_rng.bipolar());
            ++m_hamPos;
            exc = force * m_hamAmp;
        }
        // Two-pole felt compliance low-pass (runs down smoothly after pulse ends).
        m_hamLp1 += m_hamLpA * (exc - m_hamLp1);
        m_hamLp2 += m_hamLpA * (m_hamLp1 - m_hamLp2);

        // Physical strike-point comb: F(t) - 0.94 * F(t - tau_strike).
        // Suppresses the 7th–9th harmonics and cancels excitation DC.
        const int rIdx = (m_strikeW - m_strikeDelay + kStrikeBuf) % kStrikeBuf;
        const float delayed = m_strikeBuf[rIdx];
        m_strikeBuf[m_strikeW] = m_hamLp2;
        if (++m_strikeW >= kStrikeBuf)
            m_strikeW = 0;
        const float combed = m_hamLp2 - 0.94f * delayed;
        m_hamInt += m_hamIntA * (combed - m_hamInt);
        const float waveExc = 1.45f * m_hamInt + m_hamBright * combed;

        // --- Coupled unison waveguide step (Weinreich bridge scattering) ---
        float w[kMaxStrings] = {};
        float sum = 0.0f;
        for (int u = 0; u < m_numStrings; ++u) {
            w[u] = m_str[u].readOutgoing(loopScale, m_curLpB);
            sum += w[u];
        }
        const float bridgeLoss = m_bridgeBeta * sum;
        for (int u = 0; u < m_numStrings; ++u)
            m_str[u].writeIncoming(w[u] - bridgeLoss + waveExc * m_strExcGain[u]);

        // Radiated bridge force with natural close-miked stereo unison imaging:
        // in-phase prompt attack sits solid and centered, while out-of-phase
        // unison strings shimmer warmly left and right across the stereo pair.
        float bridgeL, bridgeR;
        if (m_numStrings == 3) {
            bridgeL = 0.54f * w[0] + 0.40f * w[1] + 0.06f * w[2];
            bridgeR = 0.54f * w[0] + 0.06f * w[1] + 0.40f * w[2];
        } else {
            bridgeL = 0.74f * w[0] + 0.26f * w[1];
            bridgeR = 0.26f * w[0] + 0.74f * w[1];
        }

        // --- Subtle mechanical realism (onset felt/wood thud + damper whisper) ---
        float mech = 0.0f;
        if (m_mechLeft > 0) {
            const float u = 1.0f - float(m_mechLeft) / float(m_mechLen);
            const float win = std::sin(kPi * u);
            const float drive = win * win * m_mechAmp * (0.55f + 0.45f * m_rng.bipolar());
            mech += m_mechWood.step(drive).band * 0.72f + m_mechFelt.step(drive).band * 0.45f;
            --m_mechLeft;
        } else if (std::fabs(m_mechWood.ic1) + std::fabs(m_mechWood.ic2) + std::fabs(m_mechFelt.ic1) > 1e-6f) {
            // Let the short wood/felt body modes ring out cleanly without cutting.
            mech += m_mechWood.step(0.0f).band * 0.72f + m_mechFelt.step(0.0f).band * 0.45f;
        }

        if (m_whisperEnv > 1e-5f) {
            const float nz = m_whisperLp.step(m_whisperBp.step(m_rng.bipolar()).band);
            mech += nz * m_whisperEnv;
            m_whisperEnv *= m_whisperMul;
        } else {
            m_whisperEnv = 0.0f;
        }

        float curL = m_dcL.step(bridgeL + mech) * m_panL;
        float curR = m_dcR.step(bridgeR + mech) * m_panR;

        // C1-smooth critically damped crossfade residual when stealing a ringing slot.
        if (m_stealActive) {
            const float c1 = 2.0f * m_stealR, c2 = m_stealR * m_stealR;
            const float fl = c1 * m_stealL1 - c2 * m_stealL2;
            m_stealL2 = m_stealL1;
            m_stealL1 = fl;
            const float fr = c1 * m_stealR1 - c2 * m_stealR2;
            m_stealR2 = m_stealR1;
            m_stealR1 = fr;
            curL += fl;
            curR += fr;
            if (std::fabs(fl) + std::fabs(fr) + std::fabs(m_stealL2) + std::fabs(m_stealR2) < 1e-6f)
                m_stealActive = false;
        }

        m_prevL = m_lastL;
        m_lastL = curL;
        m_prevR = m_lastR;
        m_lastR = curR;
        outL += curL;
        outR += curR;

        // Track envelope for auto-sleep and damper whisper scaling.
        const float absM = 0.5f * (std::fabs(curL) + std::fabs(curR));
        m_env = absM > m_env ? absM : m_env * m_envDecay;
    }

    // Call once per block after stepping to sleep silent notes cleanly.
    void finishBlock() {
        if (!m_active)
            return;
        if (m_hamPos >= m_hamLen && m_mechLeft == 0 && m_whisperEnv < 1e-5f && !m_stealActive && m_env < 1.2e-4f &&
            std::fabs(m_hamLp2) < 1e-5f) {
            if (++m_quietBlocks > 24) {
                m_active = false;
                m_releasing = false;
                m_env = 0.0f;
                m_lastL = m_prevL = m_lastR = m_prevR = 0.0f;
            }
        } else {
            m_quietBlocks = 0;
        }
    }

private:
    float m_rate = 48000.0f;
    Rng m_rng{0x51A09u};
    StringLoop m_str[kMaxStrings];
    int m_numStrings = 3;
    float m_midi = 60.0f, m_hz = 261.63f, m_vel = 0.7f, m_intimacy = 0.55f;
    float m_unisonSpread = 0.0f;

    float m_bridgeBeta = 0.003f;
    float m_baseLpB = 0.08f, m_curLpB = 0.08f, m_targetLpB = 0.08f;
    float m_dampScale = 1.0f, m_dampTarget = 1.0f, m_dampSmooth = 0.002f;
    int m_restrikeDampLeft = 0;
    float m_restrikeMul = 1.0f;

    // Hammer pulse & strike-point comb state.
    int m_hamPos = 0, m_hamLen = 0, m_coreLen = 0;
    float m_hamAmp = 0, m_woolAmt = 1.0f, m_coreAmt = 0;
    float m_hamLpA = 0.2f, m_hamLp1 = 0, m_hamLp2 = 0;
    float m_hamIntA = 0.04f, m_hamInt = 0, m_hamBright = 0.25f;
    float m_strExcGain[kMaxStrings] = {1.0f, 1.0f, 1.0f};
    float m_strikeBuf[kStrikeBuf] = {};
    int m_strikeW = 0, m_strikeDelay = 20;

    // Mechanical thud & damper whisper.
    int m_mechLeft = 0, m_mechLen = 1;
    float m_mechAmp = 0;
    Svf m_mechWood, m_mechFelt;
    Svf m_whisperBp;
    OnePoleLp m_whisperLp;
    float m_whisperEnv = 0, m_whisperMul = 0.999f;

    DcBlock m_dcL, m_dcR;
    float m_lastL = 0, m_prevL = 0, m_lastR = 0, m_prevR = 0;
    float m_stealL1 = 0, m_stealL2 = 0, m_stealR1 = 0, m_stealR2 = 0, m_stealR = 0.9906f;
    bool m_stealActive = false;
    float m_panL = 0.7071f, m_panR = 0.7071f;
    float m_env = 0, m_envDecay = 0.999f;
    int m_quietBlocks = 0;
    bool m_active = false, m_releasing = false;
};

// --- shared upright spruce soundboard & sympathetic resonance bus -----------

// One stereo acoustic body shared across all sounding piano notes:
//  1. 8-mode upright spruce soundboard resonator bank (118–2580 Hz), balancing
//     warm cabinet air & wood body (118–342 Hz) with singing spruce presence
//     (880–2580 Hz) across wide close-miked stereo imaging.
//  2. 6 lightweight sympathetic strings tuned to the current key's notes,
//     excited by the bridge signal so held chords and pressure aftertouch
//     bloom with an audible acoustic sustain-pedal halo.
//  3. 4-line low-passed Hadamard wood-cabinet early reflections (11–28 ms)
//     with decorrelated stereo taps.
// Sleeps automatically when idle so unused pages pay zero CPU.
class Soundboard {
public:
    static constexpr int kModes = 8;
    static constexpr int kSymp = 6;
    static constexpr int kSympSize = 1024;
    static constexpr int kFdn = 4;

    void init(float rate) {
        m_rate = rate;
        // Measured upright spruce soundboard resonances (Hz, Q, gain, stereo pan).
        // Warm body modes (118–515 Hz) support fundamental weight while moderate
        // spruce presence modes (1120–2200 Hz) add clarity without overtaking sustain.
        static constexpr float kHz[kModes] = {118.0f, 176.0f, 252.0f, 342.0f, 515.0f, 1120.0f, 1760.0f, 2200.0f};
        static constexpr float kQ[kModes] = {3.8f, 4.4f, 4.8f, 4.4f, 3.8f, 2.5f, 2.2f, 2.0f};
        static constexpr float kGain[kModes] = {0.20f, 0.22f, 0.25f, 0.23f, 0.22f, 0.28f, 0.26f, 0.15f};
        static constexpr float kPan[kModes] = {-0.78f, 0.76f, -0.80f, 0.78f, -0.72f, 0.76f, -0.74f, 0.76f};
        for (int m = 0; m < kModes; ++m) {
            m_mode[m].set(kHz[m], kQ[m], rate);
            m_modeGain[m] = kGain[m];
            m_modeL[m] = std::sqrt(0.5f * (1.0f - kPan[m]));
            m_modeR[m] = std::sqrt(0.5f * (1.0f + kPan[m]));
        }

        // Default sympathetic strings: A minor triad across two octaves (retuned
        // dynamically whenever the studio's key changes).
        static constexpr float kDefaultKey[kSymp] = {57.0f, 60.0f, 64.0f, 69.0f, 72.0f, 76.0f};
        tuneKey(kDefaultKey, kSymp);

        // Prime upright wooden cabinet reflection delays (ms).
        static constexpr float kFdnMs[kFdn] = {11.3f, 15.7f, 21.1f, 27.7f};
        for (int k = 0; k < kFdn; ++k) {
            m_fdnLen[k] = std::max(16u, uint32_t(kFdnMs[k] * 0.001f * rate));
            m_fdn[k].init(m_fdnLen[k] + 8);
            m_fdnLp[k].set(2300.0f, rate);
        }

        m_warmthL1.set(3600.0f, rate);
        m_warmthL2.set(3600.0f, rate);
        m_warmthR1.set(3600.0f, rate);
        m_warmthR2.set(3600.0f, rate);
        m_airL.set(2220.0f, 0.707f, rate);
        m_airR.set(2220.0f, 0.707f, rate);
        m_airL2.set(2220.0f, 0.707f, rate);
        m_airR2.set(2220.0f, 0.707f, rate);
        m_intSmooth.setTime(0.025f, rate);
        m_intSmooth.reset(0.55f);
        m_bloomSmooth.setTime(0.006f, rate);
        m_bloomSmooth.reset(0.25f);
        m_limFastRel = std::exp(-1.0f / (0.005f * rate));
        m_limSmoothA = 1.0f - std::exp(-1.0f / (0.00022f * rate));
        clear();
    }

    void clear() {
        for (auto &m : m_mode)
            m.reset();
        for (auto &s : m_symp) {
            std::fill(std::begin(s.line), std::end(s.line), 0.0f);
            s.apX = s.apY = s.lp = 0.0f;
            s.w = 0;
        }
        for (int k = 0; k < kFdn; ++k) {
            m_fdn[k].clear();
            m_fdnLp[k].y = 0.0f;
        }
        m_warmthL1.y = m_warmthL2.y = m_warmthR1.y = m_warmthR2.y = 0.0f;
        m_airL.reset();
        m_airR.reset();
        m_airL2.reset();
        m_airR2.reset();
        m_dcL = DcBlock{};
        m_dcR = DcBlock{};
        std::fill(std::begin(m_laL), std::end(m_laL), 0.0f);
        std::fill(std::begin(m_laR), std::end(m_laR), 0.0f);
        m_laW = 0;
        m_limFast = m_limMid = m_limEnv = 0.0f;
        m_idle = 1 << 28;
    }

    // Tunes the sympathetic strings to `count` MIDI pitches of the current key.
    void tuneKey(const float *midis, int count) {
        if (!midis || count <= 0)
            return;
        for (int k = 0; k < kSymp; ++k) {
            float m = midis[k % count];
            // Place sympathetic strings in the warm harp heart (E3..E5).
            while (m < 52.0f)
                m += 12.0f;
            while (m > 79.0f)
                m -= 12.0f;
            const float hz = clampf(midiToHz(m), 80.0f, m_rate * 0.2f);
            SympStr &s = m_symp[k];
            s.damp = 0.12f;
            s.loss = std::pow(10.0f, -3.0f / (3.4f * hz));
            const float w1 = kTwoPi * hz / m_rate;
            const float tauLp = onePolePhaseDelay(w1, s.damp);
            const float total = std::min(float(kSympSize - 4), m_rate / hz - tauLp);
            s.whole = std::clamp(int(std::floor(total - 0.5f)), 2, kSympSize - 4);
            const float frac = clampf(total - float(s.whole), 0.15f, 1.85f);
            s.apC = clampf((1.0f - frac) / (1.0f + frac), -0.7f, 0.7f);
            const float pan = -0.84f + 1.68f * float(k) / float(kSymp - 1);
            s.gl = std::sqrt(0.5f * (1.0f - pan));
            s.gr = std::sqrt(0.5f * (1.0f + pan));
        }
    }

    // Adds the dry + soundboard + sympathetic + cabinet signal to (outL, outR).
    // `intimacy`: 0 (open upright) .. 1 (heavy muffled felt).
    // `pedalBloom`: 0 (dry/crisp) .. 1 (lush sustain-pedal sympathetic bloom).
    void process(const float *inL, const float *inR, float *outL, float *outR, int n, float intimacy = 0.55f,
                 float pedalBloom = 0.30f) {
        float energy = 0.0f;
        for (int i = 0; i < n; ++i)
            energy += std::fabs(inL[i]) + std::fabs(inR[i]);
        m_idle = energy > 1e-6f ? 0 : m_idle + n;
        // Auto-sleep once 4.2 s of silence has passed (sympathetic + FDN tails < -80 dB).
        if (m_idle > int(4.2f * m_rate))
            return;

        const float targetInt = clampf(intimacy, 0.0f, 1.0f);
        const float targetBloom = clampf(pedalBloom, 0.0f, 1.0f);

        // Wide live felt warmth filter (11000 Hz open lid .. 550 Hz thick wool),
        // curved so open/mid settings keep 1.4-2.2 kHz singing while high intimacy
        // folds warmly down into cozy woollen felt.
        const float warmCurve = std::pow(m_intSmooth.y, 1.45f);
        const float warmHz = 11000.0f * std::pow(550.0f / 11000.0f, warmCurve);
        m_warmthL1.set(warmHz, m_rate);
        m_warmthL2.set(warmHz, m_rate);
        m_warmthR1.set(warmHz, m_rate);
        m_warmthR2.set(warmHz, m_rate);

        for (int i = 0; i < n; ++i) {
            const float intim = m_intSmooth.step(targetInt);
            const float bloom = m_bloomSmooth.step(targetBloom);
            const float dryL = inL[i], dryR = inR[i];
            const float mono = 0.5f * (dryL + dryR);

            // 1. Multi-mode upright spruce soundboard body (decorrelated L/R drive).
            float bodyL = 0.0f, bodyR = 0.0f;
            const float drvEven = 0.84f * dryL + 0.16f * dryR;
            const float drvOdd = 0.16f * dryL + 0.84f * dryR;
            for (int m = 0; m < kModes; ++m) {
                const float r = m_mode[m].step((m & 1) ? drvOdd : drvEven).band * m_modeGain[m];
                // Upper spruce presence (1120/2150/2750 Hz) blooms gently at open lid
                // and ff, melting away smoothly into thick wool at high intimacy.
                const float g = m >= 5 ? r * std::max(0.05f, 1.25f - 1.15f * intim) : r * (0.88f + 0.24f * intim);
                bodyL += g * m_modeL[m];
                bodyR += g * m_modeR[m];
            }

            // 2. Key-tuned sympathetic strings (subtle acoustic sustain-pedal halo).
            // Kept proportional so resonant strings never swell louder than the
            // struck attack; when bloom drops to zero (dampers down), felt dampers
            // softly settle onto the sympathetic strings (~0.25 s T60).
            float sympL = 0.0f, sympR = 0.0f;
            const float couple = 0.0012f + 0.0022f * bloom;
            const float sympDamp = lerpf(0.95f, 1.0f, clampf(bloom * 6.0f, 0.0f, 1.0f));
            for (int k = 0; k < kSymp; ++k) {
                SympStr &s = m_symp[k];
                const float x = s.line[(s.w - s.whole) & (kSympSize - 1)];
                const float y = s.apC * (x - s.apY) + s.apX;
                s.apX = x;
                s.apY = y;
                s.lp += (1.0f - s.damp) * (y - s.lp);
                const float out = s.lp * s.loss * sympDamp + couple * mono;
                s.line[s.w] = out;
                s.w = (s.w + 1) & (kSympSize - 1);
                sympL += out * s.gl;
                sympR += out * s.gr;
            }

            // 3. Intimate 4-line Hadamard wood-cabinet early reflections with
            // decorrelated stereo output taps.
            float t[kFdn];
            for (int k = 0; k < kFdn; ++k)
                t[k] = m_fdnLp[k].step(m_fdn[k].tap(m_fdnLen[k]));
            // Normalized 4x4 Hadamard matrix (0.5 * H4): orthogonal, energy-preserving.
            const float h0 = 0.5f * (t[0] + t[1] + t[2] + t[3]);
            const float h1 = 0.5f * (t[0] - t[1] + t[2] - t[3]);
            const float h2 = 0.5f * (t[0] + t[1] - t[2] - t[3]);
            const float h3 = 0.5f * (t[0] - t[1] - t[2] + t[3]);
            const float fb = 0.26f + 0.20f * bloom;
            const float feedL = dryL + 0.48f * bodyL;
            const float feedR = dryR + 0.48f * bodyR;
            m_fdn[0].push(h0 * fb + 0.40f * feedL);
            m_fdn[1].push(h1 * fb + 0.40f * feedR);
            m_fdn[2].push(h2 * fb + 0.40f * feedL);
            m_fdn[3].push(h3 * fb + 0.40f * feedR);
            const float cabGain = 0.16f + 0.18f * bloom;
            const float cabL = cabGain * (t[0] - 0.72f * t[2]);
            const float cabR = cabGain * (t[1] - 0.72f * t[3]);

            // Combine direct strings + spruce soundboard + sympathetic halo + cabinet.
            // Pressure aftertouch swells warm body, sympathetic halo, and cabinet depth.
            const float swell = 0.72f + 0.68f * bloom;
            const float sympGain = 0.10f + 0.28f * bloom;
            const float wetL = (0.76f * dryL + 0.56f * bodyL) * swell + sympGain * sympL + cabL;
            const float wetR = (0.76f * dryR + 0.56f * bodyR) * swell + sympGain * sympR + cabR;

            // Two-pole live woollen muffler filter with loudness compensation so
            // dark felt feels deeply warm and intimate without dropping 7 dB.
            const float filtL = m_warmthL2.step(m_warmthL1.step(wetL));
            const float filtR = m_warmthR2.step(m_warmthR1.step(wetR));
            const float tilt = clampf(intim * 1.08f, 0.0f, 1.0f);
            const float makeup = 1.0f + 0.48f * intim;
            float yL = lerpf(wetL, filtL, tilt) * makeup;
            float yR = lerpf(wetR, filtR, tilt) * makeup;

            // Fourth-order Linkwitz-Riley 2.22 kHz air low-pass keeps 1.4–2.0 kHz
            // singing attack presence clear while steeply rolling off >2.5 kHz so
            // >6 kHz stays <0.1% and high-frequency d2/d3 derivatives stay click-free.
            yL = m_dcL.step(m_airL2.step(m_airL.step(yL).low).low);
            yR = m_dcR.step(m_airR2.step(m_airR.step(yR).low).low);

            // Transparent 1.0 ms lookahead stereo safety limiter with fast 5 ms release:
            // stays completely linear across normal pp/mf/ff piano dynamics and never
            // ducks the +0.02s attack window, engaging only on extreme peak crests.
            const float a = std::max(std::fabs(yL), std::fabs(yR));
            m_limFast = std::max(a, m_limFast * m_limFastRel);
            m_limMid += (m_limFast - m_limMid) * m_limSmoothA;
            m_limEnv += (m_limMid - m_limEnv) * m_limSmoothA;
            const int rIdx = (m_laW - kLookahead) & (kLaSize - 1);
            const float dL = m_laL[rIdx];
            const float dR = m_laR[rIdx];
            m_laL[m_laW] = yL;
            m_laR[m_laW] = yR;
            m_laW = (m_laW + 1) & (kLaSize - 1);
            float g = 1.0f;
            if (m_limEnv > kKnee) {
                const float over = m_limEnv - kKnee;
                g = (kKnee + over / (1.0f + over / kSoft)) / m_limEnv;
            }
            outL[i] += dL * g;
            outR[i] += dR * g;
        }
    }

private:
    static constexpr float kKnee = 0.415f, kSoft = 0.045f;
    static constexpr int kLaSize = 64, kLookahead = 48;
    struct SympStr {
        float line[kSympSize] = {};
        int w = 0, whole = 100;
        float apC = 0, apX = 0, apY = 0;
        float lp = 0, damp = 0.12f, loss = 0.996f;
        float gl = 0.707f, gr = 0.707f;
    };

    float m_rate = 48000.0f;
    Svf m_mode[kModes];
    float m_modeGain[kModes] = {};
    float m_modeL[kModes] = {}, m_modeR[kModes] = {};
    SympStr m_symp[kSymp];
    Delay m_fdn[kFdn];
    uint32_t m_fdnLen[kFdn] = {};
    OnePoleLp m_fdnLp[kFdn];
    OnePoleLp m_warmthL1, m_warmthL2, m_warmthR1, m_warmthR2;
    Svf m_airL, m_airR, m_airL2, m_airR2;
    Smooth m_intSmooth, m_bloomSmooth;
    DcBlock m_dcL, m_dcR;
    float m_laL[kLaSize] = {}, m_laR[kLaSize] = {};
    int m_laW = 0;
    float m_limFast = 0.0f, m_limMid = 0.0f, m_limEnv = 0.0f, m_limFastRel = 0.9995f, m_limSmoothA = 0.037f;
    int m_idle = 1 << 28;
};

// --- standalone polyphonic felt upright piano -------------------------------

template <int kMaxVoices = 16>
class Piano {
public:
    void init(float rate) {
        m_rate = rate;
        prepare(rate);
        for (int i = 0; i < kMaxVoices; ++i) {
            m_voices[i].init(rate, 0xFE1700u + uint32_t(i) * 2654435761u);
            m_ids[i] = -1;
            m_age[i] = 0;
        }
        m_board.init(rate);
        m_clock = 0;
    }

    void silence(bool hard = true) {
        for (int i = 0; i < kMaxVoices; ++i) {
            if (hard) {
                m_voices[i].reset();
                m_ids[i] = -1;
            } else if (m_voices[i].active()) {
                m_voices[i].release(0.03f);
            }
        }
        if (hard)
            m_board.clear();
    }

    void setIntimacy(float intimacy) {
        m_intimacy = clampf(intimacy, 0.0f, 1.0f);
        for (int i = 0; i < kMaxVoices; ++i)
            if (m_voices[i].active())
                m_voices[i].setIntimacy(m_intimacy);
    }

    void setPedalBloom(float bloom) { m_bloom = clampf(bloom, 0.0f, 1.0f); }

    void setKey(const float *midis, int count) { m_board.tuneKey(midis, count); }

    void noteOn(int id, float midi, float vel, float intimacy = -1.0f) {
        const float intim = intimacy >= 0.0f ? clampf(intimacy, 0.0f, 1.0f) : m_intimacy;
        int slot = -1;
        // Re-strike the same id or same pitch if already ringing.
        for (int i = 0; i < kMaxVoices; ++i) {
            if (m_voices[i].active() && (m_ids[i] == id || std::fabs(m_voices[i].midi() - midi) < 0.2f)) {
                slot = i;
                break;
            }
        }
        if (slot < 0) {
            for (int i = 0; i < kMaxVoices; ++i)
                if (!m_voices[i].active()) {
                    slot = i;
                    break;
                }
        }
        if (slot < 0) {
            // Steal quietest releasing voice, else oldest voice.
            float quiet = 1e9f;
            for (int i = 0; i < kMaxVoices; ++i)
                if (m_voices[i].releasing() && m_voices[i].level() < quiet) {
                    quiet = m_voices[i].level();
                    slot = i;
                }
        }
        if (slot < 0) {
            uint64_t oldest = ~0ull;
            for (int i = 0; i < kMaxVoices; ++i)
                if (m_age[i] < oldest) {
                    oldest = m_age[i];
                    slot = i;
                }
        }
        m_ids[slot] = id;
        m_age[slot] = ++m_clock;
        m_voices[slot].strike(midi, vel, intim);
    }

    void noteOff(int id, float fastSec = 0.0f) {
        for (int i = 0; i < kMaxVoices; ++i)
            if (m_voices[i].active() && m_ids[i] == id)
                m_voices[i].release(fastSec);
    }

    int activeVoices() const {
        int n = 0;
        for (int i = 0; i < kMaxVoices; ++i)
            n += m_voices[i].active();
        return n;
    }

    // Renders `n` samples (adds into outL, outR) in internal chunks of kChunk.
    void render(float *outL, float *outR, int n) {
        constexpr int kChunk = 32;
        for (int at = 0; at < n; at += kChunk) {
            const int k = std::min(kChunk, n - at);
            float dryL[kChunk] = {}, dryR[kChunk] = {};
            for (int v = 0; v < kMaxVoices; ++v) {
                if (!m_voices[v].active())
                    continue;
                for (int i = 0; i < k; ++i)
                    m_voices[v].step(dryL[i], dryR[i]);
                m_voices[v].finishBlock();
            }
            m_board.process(dryL, dryR, outL + at, outR + at, k, m_intimacy, m_bloom);
        }
    }

    // Direct access to the soundboard (for inspection or custom bus routing).
    Soundboard &soundboard() { return m_board; }
    const Soundboard &soundboard() const { return m_board; }

private:
    float m_rate = 48000.0f;
    float m_intimacy = 0.55f;
    float m_bloom = 0.30f;
    uint64_t m_clock = 0;
    Note m_voices[kMaxVoices];
    int m_ids[kMaxVoices] = {};
    uint64_t m_age[kMaxVoices] = {};
    Soundboard m_board;
};

} // namespace tf::feltpiano
