#pragma once

// Human Choir ("CHOIR" on Chords) & Playable Vocal Chops ("Chops" on Lead)
// — studio-grade formant & choral vocal synthesis with zero microphone input.
//
//   glottal source   band-limited PolyBLEP asymmetric glottal-closure pulse
//                    blended with pure open-phase fundamental sine and a
//                    return-phase spectral tilt lowpass (Liljencrants-Fant /
//                    Rosenberg-C inspired), plus subtle vocal micro-jitter,
//                    warm chest sub-harmonic richness at high effort, and
//                    glottal-cycle-modulated aspiration breath.
//   vocal tract      5-formant parallel ZDF state-variable filter bank
//                    (F1..F5) with Klatt alternating polarity (+ - + - +) to
//                    preserve constructive energy between adjacent formants,
//                    continuous SATB voice-part tables (Bass, Tenor, Alto,
//                    Soprano) interpolated by pitch so low notes sing like
//                    warm baritones/basses and high notes like airy sopranos
//                    without chipmunking, plus Sundberg's soprano jaw-drop
//                    formant tracking when f0 approaches F1.
//   ChoirSection     3 micro-detuned ensemble singers per chord voice with
//                    independent slow intonation drift, delayed vibrato
//                    (4.6–5.6 Hz, random phase), staggered consonant-free
//                    breath onset bloom, and dual L/R subtly-offset 5-formant
//                    tracts for wide, phase-coherent stereo choral imagery.
//   CathedralHall    shared Chords bus: bass mono-centering (< 220 Hz), warm
//                    cathedral early reflections, 4-line modulated Hadamard
//                    FDN tail (~2.5 s silky air-absorbed decay), 4th-order
//                    anti-harshness top rolloff, and transparent headroom.
//   VocalChop        playable Lead soulful / R&B / indie-electronic vocal
//                    chop: intimate close-mic vocal tract, quick musical onset
//                    pitch scoop (~35 ms) on fresh attacks, click-free legato
//                    melisma glide, Y-axis vowel morph (Ooh/Uh -> Ah/Oh ->
//                    Eh -> Ee), pressure-driven breath/chest-fry richness,
//                    fatness stereo double-tracking, twist formant inflection,
//                    and tight studio vocal polish.
//
// Audio-thread guarantees: zero heap allocations after init(), zero locks/I/O,
// std::isfinite guards on all control inputs and outputs, denormal-safe.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "dsp.h"

namespace tf::choir {

inline float safeClamp(float v, float lo, float hi, float fallback) {
    return std::isfinite(v) ? clampf(v, lo, hi) : fallback;
}

inline float polyBlep(float t, float dt) {
    if (dt <= 1e-7f)
        return 0.0f;
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

// --- SATB 5-formant vowel tables (measured singing formants) ----------------

// Five vowels ordered along the vocal openness/brightness continuum:
//   0: Ooh (/u/) — dark, velvety closed choral pillow
//   1: Oh  (/o/) — round, resonant cathedral warmth
//   2: Aah (/a/) — open, soaring concert choir / soulful R&B core
//   3: Eh  (/e/) — bright, luminous angelic bloom / expressive chop
//   4: Ee  (/i/) — airy falsetto upper vocal chop (smoothed, non-piercing)
constexpr int kFormants = 5;
constexpr int kVowels = 5;
constexpr int kVoiceParts = 4; // 0: Bass, 1: Tenor, 2: Alto, 3: Soprano

struct FormantSpec {
    float f[kFormants];   // centre frequencies (Hz)
    float bw[kFormants];  // bandwidths (Hz)
    float amp[kFormants]; // linear peak gains (dB-calibrated across vowels)
};

// Base formant frequencies (Hz) for [part][vowel][F1..F5].
inline const FormantSpec &satbTable(int part, int vowel) {
    static const FormantSpec tbl[kVoiceParts][kVowels] = {
        // 0: Bass (anchor MIDI ~46, Bb2)
        {
            {{285, 620, 2240, 2720, 3260}, {58, 82, 130, 175, 220}, {1.00f, 0.34f, 0.09f, 0.055f, 0.025f}}, // Ooh
            {{395, 770, 2320, 2790, 3320}, {64, 88, 135, 180, 225}, {1.00f, 0.48f, 0.15f, 0.090f, 0.040f}}, // Oh
            {{590, 1030, 2420, 2860, 3380}, {76, 98, 140, 185, 230}, {0.96f, 0.68f, 0.28f, 0.170f, 0.072f}}, // Aah
            {{505, 1560, 2520, 2960, 3480}, {72, 115, 150, 195, 240}, {0.82f, 0.88f, 0.42f, 0.250f, 0.105f}}, // Eh
            {{275, 1840, 2640, 3080, 3600}, {68, 135, 165, 210, 255}, {0.34f, 1.32f, 0.78f, 0.440f, 0.175f}}, // Ee
        },
        // 1: Tenor (anchor MIDI ~56, G#3)
        {
            {{320, 690, 2450, 2940, 3500}, {60, 86, 135, 185, 230}, {1.00f, 0.35f, 0.095f, 0.058f, 0.026f}}, // Ooh
            {{430, 845, 2540, 3040, 3580}, {66, 92, 140, 190, 235}, {1.00f, 0.50f, 0.16f, 0.095f, 0.042f}}, // Oh
            {{645, 1105, 2660, 3130, 3660}, {80, 104, 145, 195, 240}, {0.96f, 0.70f, 0.29f, 0.180f, 0.075f}}, // Aah
            {{540, 1700, 2750, 3230, 3760}, {74, 120, 155, 205, 250}, {0.82f, 0.90f, 0.44f, 0.260f, 0.110f}}, // Eh
            {{295, 1980, 2860, 3330, 3860}, {70, 140, 170, 215, 265}, {0.34f, 1.36f, 0.80f, 0.450f, 0.180f}}, // Ee
        },
        // 2: Alto (anchor MIDI ~65, F4)
        {
            {{355, 755, 2640, 3240, 3900}, {64, 92, 145, 195, 245}, {1.00f, 0.36f, 0.10f, 0.060f, 0.028f}}, // Ooh
            {{468, 920, 2720, 3340, 4000}, {70, 98, 150, 200, 250}, {1.00f, 0.52f, 0.165f, 0.098f, 0.044f}}, // Oh
            {{715, 1195, 2820, 3420, 4100}, {86, 112, 155, 205, 255}, {0.96f, 0.72f, 0.30f, 0.185f, 0.078f}}, // Aah
            {{578, 1850, 2910, 3530, 4210}, {78, 130, 165, 215, 265}, {0.82f, 0.92f, 0.45f, 0.265f, 0.112f}}, // Eh
            {{325, 2130, 3020, 3630, 4310}, {74, 148, 180, 225, 275}, {0.34f, 1.38f, 0.82f, 0.460f, 0.182f}}, // Ee
        },
        // 3: Soprano (anchor MIDI ~75, D#5)
        {
            {{390, 830, 2840, 3580, 4340}, {68, 98, 155, 210, 260}, {1.00f, 0.38f, 0.105f, 0.062f, 0.028f}}, // Ooh
            {{515, 1010, 2920, 3680, 4440}, {74, 106, 160, 215, 265}, {1.00f, 0.54f, 0.17f, 0.100f, 0.044f}}, // Oh
            {{790, 1310, 3010, 3780, 4540}, {92, 120, 165, 220, 270}, {0.96f, 0.74f, 0.31f, 0.190f, 0.080f}}, // Aah
            {{635, 1990, 3100, 3890, 4640}, {84, 140, 175, 230, 280}, {0.82f, 0.92f, 0.45f, 0.265f, 0.112f}}, // Eh
            {{375, 2290, 3200, 3990, 4740}, {78, 155, 190, 240, 290}, {0.34f, 1.38f, 0.82f, 0.460f, 0.182f}}, // Ee
        },
    };
    return tbl[std::clamp(part, 0, kVoiceParts - 1)][std::clamp(vowel, 0, kVowels - 1)];
}

// Interpolates a 5-formant vocal tract across SATB voice parts (by MIDI pitch)
// and across continuous vowelPos (0..3 for Ooh->Oh->Aah->Eh, or 0..4 up to Ee),
// then applies Sundberg's soprano jaw-drop formant tracking and effort bloom.
inline FormantSpec evaluateFormants(float midi, float vowelPos, float effort, float tractScale, float rate) {
    // Smooth voice-part coordinate from Bass (0) -> Tenor (1) -> Alto (2) -> Soprano (3).
    // Anchors: Bass <= 46, Tenor ~56, Alto ~65, Soprano >= 75.
    float partPos = 0.0f;
    if (midi <= 46.0f) {
        partPos = 0.0f;
    } else if (midi < 56.0f) {
        partPos = (midi - 46.0f) / 10.0f;
    } else if (midi < 65.0f) {
        partPos = 1.0f + (midi - 56.0f) / 9.0f;
    } else if (midi < 75.0f) {
        partPos = 2.0f + (midi - 65.0f) / 10.0f;
    } else {
        partPos = 3.0f;
    }

    const int p0 = std::clamp(int(std::floor(partPos)), 0, kVoiceParts - 1);
    const int p1 = std::min(p0 + 1, kVoiceParts - 1);
    const float pf = partPos - float(p0);

    const float vp = clampf(vowelPos, 0.0f, float(kVowels - 1));
    const int v0 = std::clamp(int(std::floor(vp)), 0, kVowels - 1);
    const int v1 = std::min(v0 + 1, kVowels - 1);
    const float vf = vp - float(v0);

    const FormantSpec &a00 = satbTable(p0, v0);
    const FormantSpec &a01 = satbTable(p0, v1);
    const FormantSpec &a10 = satbTable(p1, v0);
    const FormantSpec &a11 = satbTable(p1, v1);

    FormantSpec out{};
    const float scale = clampf(tractScale, 0.85f, 1.18f);
    const float eff = clampf(effort, 0.0f, 1.0f);
    // Effort-driven upper formant projection (singer's formant F3/F4 blooms
    // gracefully from hushed pp to soaring ff while keeping F1 warm and solid).
    const float effGain[kFormants] = {
        lerpf(1.06f, 0.94f, eff),
        lerpf(0.62f, 1.24f, eff),
        lerpf(0.28f, 1.38f, std::pow(eff, 1.15f)),
        lerpf(0.20f, 1.32f, std::pow(eff, 1.25f)),
        lerpf(0.14f, 1.12f, std::pow(eff, 1.35f)),
    };

    const float f0 = midiToHz(midi);
    const float maxHz = std::min(5800.0f, rate * 0.34f);

    for (int k = 0; k < kFormants; ++k) {
        // Log-frequency interpolation preserves musical formant ratios across morphs.
        const float f00 = a00.f[k], f01 = a01.f[k], f10 = a10.f[k], f11 = a11.f[k];
        const float fv0 = f00 * std::pow(f01 / f00, vf);
        const float fv1 = f10 * std::pow(f11 / f10, vf);
        float fk = fv0 * std::pow(fv1 / fv0, pf) * scale;

        const float bw0 = lerpf(a00.bw[k], a01.bw[k], vf);
        const float bw1 = lerpf(a10.bw[k], a11.bw[k], vf);
        float bwk = lerpf(bw0, bw1, pf);

        const float g0 = lerpf(a00.amp[k], a01.amp[k], vf);
        const float g1 = lerpf(a10.amp[k], a11.amp[k], vf);
        float gk = lerpf(g0, g1, pf) * effGain[k];

        // Wider, gentler bandwidths at pp (softer breathy damping), tighter
        // focused projection at ff.
        bwk *= lerpf(1.18f, 0.94f, eff);

        out.f[k] = clampf(fk, 180.0f, maxHz);
        out.bw[k] = clampf(bwk, 45.0f, 450.0f);
        out.amp[k] = gk;
    }

    // Sundberg soprano formant tuning: when fundamental f0 approaches or passes
    // nominal F1, real singers drop their jaw so F1 smoothly rides just above f0
    // (preserving full fundamental warmth and preventing pinched/thin highs).
    if (f0 > out.f[0] * 0.88f) {
        const float jawTarget = std::min(f0 * 1.06f, 1280.0f);
        const float blend = clampf((f0 - out.f[0] * 0.88f) / std::max(out.f[0] * 0.30f, 60.0f), 0.0f, 1.0f);
        out.f[0] = lerpf(out.f[0], std::max(out.f[0], jawTarget), blend);
        out.bw[0] = std::max(out.bw[0], out.f[0] * 0.14f);
    }
    // Keep F2 comfortably above F1 and above 1.85*f0 on high soprano notes.
    const float f2Floor = std::max(out.f[0] * 1.38f, std::min(f0 * 1.88f, 2600.0f));
    if (out.f[1] < f2Floor)
        out.f[1] = std::min(f2Floor, maxHz);

    return out;
}

// --- 5-formant parallel vocal tract filter bank -----------------------------

struct FormantBank {
    Svf res[kFormants];
    float gain[kFormants] = {};
    OnePoleLp chestLp;
    float chestGain = 0.0f;
    float rate = 48000.0f;

    void init(float r) {
        rate = r;
        chestLp.set(320.0f, r);
        reset();
    }

    void reset() {
        for (int k = 0; k < kFormants; ++k) {
            res[k].reset();
            gain[k] = 0.0f;
        }
        chestLp.y = 0.0f;
        chestGain = 0.0f;
    }

    void set(const FormantSpec &spec, float chestAmt, float f0Hz = 220.0f) {
        // Klatt alternating polarity (+ - + - +) gives constructive summing
        // between adjacent formants, matching the acoustic cascade tract.
        static constexpr float kSign[kFormants] = {+1.0f, -1.0f, +1.0f, -1.0f, +1.0f};
        for (int k = 0; k < kFormants; ++k) {
            const float fk = clampf(spec.f[k], 160.0f, rate * 0.36f);
            const float q = clampf(fk / std::max(spec.bw[k], 40.0f), 2.2f, 24.0f);
            res[k].set(fk, q, rate);
            // ZDF SVF .band peak gain at resonance equals Q; dividing by Q
            // makes the resonant peak equal spec.amp[k] exactly.
            gain[k] = kSign[k] * spec.amp[k] / q;
        }
        chestLp.set(clampf(f0Hz * 1.35f, 150.0f, 380.0f), rate);
        chestGain = clampf(chestAmt, 0.0f, 0.85f);
    }

    inline float step(float glottal, float breath) {
        // Glottal excitation feeds all 5 formants plus subtle chest floor;
        // aspiration breath concentrates in F2..F5 so it sounds airy, not muddy.
        const float xAll = glottal + 0.35f * breath;
        const float xUpper = glottal + breath;
        float y = res[0].step(xAll).band * gain[0];
        for (int k = 1; k < kFormants; ++k)
            y += res[k].step(xUpper).band * gain[k];
        if (chestGain > 1e-4f)
            y += chestLp.step(glottal) * chestGain;
        return y;
    }
};

// --- physical glottal pulse + breath excitation -----------------------------

struct GlottalVoice {
    float phase = 0.0f;
    OnePoleLp tiltLp;
    OnePoleLp subLp;
    OnePoleLp jitterLp;
    float shimmerSm = 0.0f;

    void init(float rate, float startPhase = 0.0f) {
        phase = startPhase - std::floor(startPhase);
        tiltLp.set(1200.0f, rate);
        subLp.set(220.0f, rate);
        jitterLp.set(45.0f, rate);
        reset(startPhase);
    }

    void reset(float startPhase = 0.0f) {
        phase = startPhase - std::floor(startPhase);
        tiltLp.y = 0.0f;
        subLp.y = 0.0f;
        jitterLp.y = 0.0f;
        shimmerSm = 0.0f;
    }

    // Updates glottal return-phase spectral tilt cutoff once per block/subblock.
    void setTilt(float hz, float effort, float rate) {
        const float eff = clampf(effort, 0.0f, 1.0f);
        // Low effort (pp): steep glottal tilt (~340 Hz + 1.1*f0 -> velvety warm).
        // High effort (ff): open crisp closure (~2550 Hz + 2.6*f0 -> singing glow).
        const float baseTilt = 320.0f * std::pow(8.2f, eff);
        const float track = hz * lerpf(1.1f, 2.6f, eff);
        const float tiltHz = clampf(std::max(baseTilt, track), 260.0f, std::min(4600.0f, rate * 0.28f));
        tiltLp.set(tiltHz, rate);
    }

    // Advances one sample of band-limited glottal flow derivative.
    // Returns glottal waveform and writes open-phase window (0.5..1.0) into openWin.
    inline float step(float inc, float effort, float fryAmt, Rng &rng, float &openWin) {
        // Tiny organic vocal-fold micro-jitter (~±0.12%, i.e. ~2 cents RMS):
        // adds living human vocal cord motion without hurting pitch accuracy.
        const float jit = jitterLp.step(rng.bipolar()) * lerpf(0.0014f, 0.0007f, effort);
        const float stepInc = clampf(inc * (1.0f + jit), 1e-5f, 0.35f);
        phase += stepInc;
        if (phase >= 1.0f)
            phase -= 1.0f;

        // Open quotient narrows with vocal effort (pp ~0.64 -> ff ~0.44).
        const float oq = lerpf(0.64f, 0.44f, effort);
        float ph2 = phase + oq;
        if (ph2 >= 1.0f)
            ph2 -= 1.0f;

        const float s0 = 2.0f * phase - 1.0f - polyBlep(phase, stepInc);
        const float s1 = 2.0f * ph2 - 1.0f - polyBlep(ph2, stepInc);
        const float pulse = 0.68f * s0 + 0.32f * (s0 - s1);
        const float closed = tiltLp.step(pulse);

        // Pure fundamental glottal opening lobe (zero aliasing, warm breathy body).
        const float sin1 = std::sin(kTwoPi * phase);
        const float openMix = lerpf(0.56f, 0.16f, effort);
        float out = openMix * sin1 + (1.0f - 0.38f * openMix) * closed;

        // Optional soulful chest/fry richness at high effort (warm asymmetric
        // glottal fullness, never harsh distortion).
        if (fryAmt > 1e-4f) {
            const float sinHalf = std::sin(kPi * phase);
            const float fry = subLp.step(sinHalf * sinHalf - 0.5f);
            out += fryAmt * (0.28f * fry + 0.12f * closed * closed);
        }

        // Glottal open-phase modulation window for fused aspiration breath.
        openWin = 0.55f + 0.45f * (0.5f - 0.5f * std::cos(kTwoPi * phase));
        return out;
    }
};

// --- Chords: SATB Human Choir Section (3 ensemble singers per chord voice) --

class ChoirSection {
public:
    static constexpr int kSingers = 3;

    void init(float rate, uint32_t seed) {
        m_rate = rate;
        m_rng = Rng(seed);
        m_tractL.init(rate);
        m_tractR.init(rate);
        m_breathHp.set(620.0f, 0.707f, rate);
        m_breathLp.set(3900.0f, 0.707f, rate);
        for (int s = 0; s < kSingers; ++s)
            m_glottal[s].init(rate, m_rng.unit());
        reset();
    }

    void reset() {
        m_tractL.reset();
        m_tractR.reset();
        m_breathHp.reset();
        m_breathLp.reset();
        for (int s = 0; s < kSingers; ++s) {
            m_glottal[s].reset(m_rng.unit());
            m_env[s] = 0.0f;
            m_breathEnv[s] = 0.0f;
            m_lagLeft[s] = 0.0f;
            m_vibPhase[s] = m_rng.unit();
            // Spread natural choral vibrato rates across 4.6–5.6 Hz.
            m_vibRate[s] = 4.65f + 0.90f * m_rng.unit();
            m_drift[s] = 0.0f;
            m_driftTarget[s] = 0.0f;
            m_driftTimer[s] = 0.35f + 0.75f * m_rng.unit();
        }
        m_held = 0.0f;
        m_vowelSm = 0.45f;
        m_pressSm = 0.5f;
        m_active = false;
    }

    // Called on fresh chord attack: staggers singers slightly (0..26 ms) and
    // primes a gentle consonant-free breath bloom.
    void startFresh(int voiceRank) {
        m_held = 0.0f;
        m_active = true;
        static constexpr float kBaseDetune[kSingers] = {-5.8f, 0.0f, +5.8f};
        static constexpr float kSingerLag[kSingers] = {0.010f, 0.000f, 0.010f}; // centre enters first, L & R symmetric
        for (int s = 0; s < kSingers; ++s) {
            m_glottal[s].reset(m_rng.unit());
            m_env[s] = 0.0f;
            m_breathEnv[s] = 1.0f;
            m_lagLeft[s] = 0.004f * float(voiceRank & 3) + kSingerLag[s] + 0.003f * m_rng.unit();
            m_vibPhase[s] = m_rng.unit();
            m_vibRate[s] = 4.65f + 0.32f * float(s) + 0.28f * m_rng.unit();
            m_drift[s] = kBaseDetune[s] + 1.5f * m_rng.bipolar();
            m_driftTarget[s] = kBaseDetune[s] + 2.2f * m_rng.bipolar();
            m_driftTimer[s] = 0.5f + 0.9f * m_rng.unit();
        }
        m_tractL.reset();
        m_tractR.reset();
    }

    // Gentle legato breath re-bloom when a voice glides to a new chord tone.
    void breathe() {
        for (int s = 0; s < kSingers; ++s)
            m_breathEnv[s] = std::max(m_breathEnv[s], 0.45f);
    }

    // Renders this chord voice's 3-singer choir section into outL/outR[start..n).
    void render(float *outL, float *outR, int start, int n, float midi, float press, float filterKnob, float rowY,
                float vel, bool gate, int voiceRank, float width) {
        const int len = n - start;
        if (len <= 0)
            return;

        const float dt = float(len) / m_rate;
        const float safeMidi = safeClamp(midi, 30.0f, 96.0f, 60.0f);
        const float pIn = safeClamp(press, 0.0f, 1.0f, 0.5f);
        const float filtIn = safeClamp(filterKnob, 0.0f, 1.0f, 0.5f);
        const float rowIn = safeClamp(rowY, -0.5f, 0.5f, 0.0f);
        const float safeVel = safeClamp(vel, 0.05f, 1.0f, 0.75f);
        const float safeWidth = safeClamp(width, 0.0f, 1.0f, 0.9f);

        if (gate) {
            m_active = true;
            m_held += dt;
        }
        if (!m_active)
            return;

        // Smooth control trajectories so fast finger sweeps never click.
        const float sm = 1.0f - std::exp(-dt / 0.025f);
        m_pressSm += (pIn - m_pressSm) * sm;

        // Continuous vowel morph:
        //   0.00 -> Mmm / Ooh (/u/)
        //   0.33 -> Oh (/o/)
        //   0.67 -> Aah (/a/)
        //   1.00 -> Angelic Eh/Aah (/e/)
        // Driven smoothly by pressure, filter/twist, and within-row Y!
        const float targetVowel = clampf(0.88f * m_pressSm + 0.90f * (filtIn - 0.5f) + 0.44f * rowIn, 0.0f, 1.0f);
        m_vowelSm += (targetVowel - m_vowelSm) * sm;

        // Map vowel [0..1] across table indices [0..3] (Ooh -> Oh -> Aah -> Eh).
        const float vowelPos = m_vowelSm * 3.0f;
        const float effort = clampf(0.72f * m_pressSm + 0.28f * m_vowelSm, 0.0f, 1.0f);

        // Subtle L/R vocal tract length diversity (±1.4%), centred on the low
        // bass doubling (rank 4) and alternating across upper voices so every
        // chord voicing stays symmetrically balanced within |L-R| <= 0.5 dB.
        const float pol = voiceRank == 4 ? 0.0f : ((voiceRank & 1) ? 1.0f : -1.0f);
        const float scaleL = 1.0f + pol * 0.014f * safeWidth;
        const float scaleR = 1.0f - pol * 0.014f * safeWidth;

        // Low-register warm chest path keeps baritones/basses full and grounded
        // even on closed Ooh/Mmm vowels.
        const float lowWarm = clampf((58.0f - safeMidi) / 18.0f, 0.0f, 1.0f);
        const float oohWarm = clampf(1.0f - m_vowelSm * 1.4f, 0.0f, 1.0f);
        const float chestAmt = (0.14f + 0.22f * lowWarm + 0.14f * oohWarm) * lerpf(1.15f, 0.72f, effort);

        const float f0Nom = midiToHz(safeMidi);
        const FormantSpec specL = evaluateFormants(safeMidi, vowelPos, effort, scaleL, m_rate);
        const FormantSpec specR = evaluateFormants(safeMidi, vowelPos, effort, scaleR, m_rate);
        m_tractL.set(specL, chestAmt, f0Nom);
        m_tractR.set(specR, chestAmt, f0Nom);

        // Delayed organic vibrato (arrives ~0.32s into sustained hold, gently
        // deeper under pressure, independent per singer).
        const float vibFade = clampf((m_held - 0.30f) / 0.65f, 0.0f, 1.0f);
        const float vibDepthCents = vibFade * (7.0f + 8.5f * m_pressSm);

        // Balanced symmetric stereo placement for the 3 singers:
        //   singer 0: left-leaning, singer 1: centre, singer 2: right-leaning.
        const float spread = 0.68f * safeWidth;
        float singerPan[kSingers] = {
            clampf(-spread, -0.92f, 0.92f),
            0.0f,
            clampf(+spread, -0.92f, 0.92f),
        };
        float singerGl[kSingers], singerGr[kSingers];
        float inc[kSingers];
        float envStart[kSingers], envStep[kSingers];
        float breathLvl[kSingers];

        static constexpr float kBaseDetune[kSingers] = {-5.8f, 0.4f, +5.6f};
        static constexpr float kSingerWt[kSingers] = {0.96f, 1.08f, 0.96f};
        const float invLen = 1.0f / float(len);

        // Register & vowel loudness calibration so Bass/Tenor/Alto/Soprano balance
        // evenly across the full SATB compass (including Sundberg-tracked high E5).
        const float upLift = lerpf(0.96f, 1.50f, clampf((safeMidi - 45.0f) / 24.0f, 0.0f, 1.0f));
        const float hiTaper = lerpf(1.0f, 0.58f, clampf((safeMidi - 69.0f) / 10.0f, 0.0f, 1.0f));
        const float regBal = upLift * hiTaper;
        const float vowelComp = 1.0f + 0.14f * m_vowelSm; // subtle lift as Ooh opens to Aah/Eh
        // Expressive pp -> mf -> ff dynamic projection (~12-15 dB range).
        const float dynGain = (0.34f + 0.66f * std::pow(m_pressSm, 0.88f)) * (0.86f + 0.18f * safeVel);
        const float sectionGain = 0.56f * regBal * vowelComp * dynGain;

        float maxEnv = 0.0f;
        for (int s = 0; s < kSingers; ++s) {
            if (gate && m_lagLeft[s] > 0.0f) {
                m_lagLeft[s] = std::max(0.0f, m_lagLeft[s] - dt);
            }
            const bool singerOn = gate && m_lagLeft[s] <= 0.0f;

            // Slow wandering human intonation micro-drift (±3..8 cents).
            m_driftTimer[s] -= dt;
            if (m_driftTimer[s] <= 0.0f) {
                m_driftTarget[s] = kBaseDetune[s] + 2.8f * m_rng.bipolar();
                m_driftTimer[s] = 0.75f + 1.15f * m_rng.unit();
            }
            m_drift[s] += (m_driftTarget[s] - m_drift[s]) * (1.0f - std::exp(-dt / 0.55f));

            // Independent vibrato phase (4.65..5.55 Hz).
            m_vibPhase[s] += m_vibRate[s] * dt;
            m_vibPhase[s] -= std::floor(m_vibPhase[s]);
            const float vibSin = std::sin(kTwoPi * m_vibPhase[s]);
            const float cents = m_drift[s] + vibDepthCents * vibSin;
            const float hz = clampf(midiToHz(double(safeMidi) + double(cents) / 100.0), 42.0f, 2400.0f);
            inc[s] = hz / m_rate;
            m_glottal[s].setTilt(hz, effort, m_rate);

            // Responsive organic choral swell: t90 ~ 210-255 ms across pp/mf/ff
            // combined with ChordVoice's 135 ms attack, and silky release decay.
            const float target = singerOn ? 1.0f : 0.0f;
            const float tau = singerOn ? lerpf(0.088f, 0.084f, m_pressSm) + (s == 1 ? 0.0f : 0.010f) : 0.090f;
            const float e0 = m_env[s];
            m_env[s] += (target - m_env[s]) * (1.0f - std::exp(-dt / tau));
            const float e1 = m_env[s];
            envStart[s] = e0;
            envStep[s] = (e1 - e0) * invLen;
            maxEnv = std::max(maxEnv, e1);

            // Consonant-free breath bloom on onset (decays smoothly over ~140 ms).
            if (singerOn)
                m_breathEnv[s] *= std::exp(-dt / 0.14f);
            else
                m_breathEnv[s] *= std::exp(-dt / 0.04f);

            // Breathy whisper share higher at pp, cleaner singing core at ff,
            // plus soft onset inhalation bloom.
            const float steadyAir = lerpf(0.11f, 0.045f, m_pressSm);
            breathLvl[s] = (steadyAir + 0.14f * m_breathEnv[s]) * (0.35f + 0.65f * e1);

            // Subtle amplitude vibrato synced gently with pitch vibrato.
            const float ampVib = 1.0f + 0.035f * vibFade * vibSin;
            const float w = kSingerWt[s] * sectionGain * ampVib;
            singerGl[s] = std::sqrt(0.5f * (1.0f - singerPan[s])) * w;
            singerGr[s] = std::sqrt(0.5f * (1.0f + singerPan[s])) * w;
        }

        if (!gate && maxEnv < 1e-4f) {
            m_active = false;
            return;
        }

        for (int i = 0; i < len; ++i) {
            const float nz = m_breathLp.step(m_breathHp.step(m_rng.bipolar()).high).low;
            float glotL = 0.0f, glotR = 0.0f;
            float airL = 0.0f, airR = 0.0f;
            for (int s = 0; s < kSingers; ++s) {
                const float e = envStart[s] + envStep[s] * float(i);
                const float bloom = e * e * (3.0f - 2.0f * e);
                float openWin = 1.0f;
                const float g = m_glottal[s].step(inc[s], effort, 0.0f, m_rng, openWin) * bloom;
                const float a = nz * openWin * breathLvl[s];
                glotL += g * singerGl[s];
                glotR += g * singerGr[s];
                airL += a * singerGl[s];
                airR += a * singerGr[s];
            }
            const float yl = m_tractL.step(glotL, airL);
            const float yr = m_tractR.step(glotR, airR);
            outL[start + i] += std::isfinite(yl) ? yl : 0.0f;
            outR[start + i] += std::isfinite(yr) ? yr : 0.0f;
        }
    }

private:
    float m_rate = 48000.0f;
    Rng m_rng{0xC012u};
    GlottalVoice m_glottal[kSingers];
    FormantBank m_tractL, m_tractR;
    Svf m_breathHp, m_breathLp;
    float m_env[kSingers] = {};
    float m_breathEnv[kSingers] = {};
    float m_lagLeft[kSingers] = {};
    float m_vibPhase[kSingers] = {};
    float m_vibRate[kSingers] = {4.75f, 5.10f, 5.45f};
    float m_drift[kSingers] = {}, m_driftTarget[kSingers] = {}, m_driftTimer[kSingers] = {};
    float m_held = 0.0f;
    float m_vowelSm = 0.45f, m_pressSm = 0.5f;
    bool m_active = false;
};

// --- Chords shared bus: Cathedral / Concert Hall Stereo Diffusion -----------

struct CathedralHall {
    static constexpr int kFdn = 4;

    Svf sideHp;          // mono-centres low end (< 220 Hz) for rock-solid bass
    Svf silkL1, silkL2;  // 4th-order silky top rolloff (~5.8 kHz, kills >8 kHz fizz)
    Svf silkR1, silkR2;
    Delay erL, erR;
    Delay fdn[kFdn];
    OnePoleLp damp[kFdn];
    Svf tailHpL, tailHpR;
    DcBlock dcL, dcR;
    float erTap[4] = {};
    float fdnLen[kFdn] = {};
    float modPhase[kFdn] = {0.0f, 0.25f, 0.5f, 0.75f};
    float rate = 48000.0f;
    int idle = 1 << 30;

    void init(float r) {
        rate = r;
        sideHp.set(280.0f, 0.707f, r);
        silkL1.set(5800.0f, 0.541f, r);
        silkL2.set(5800.0f, 1.307f, r);
        silkR1.set(5800.0f, 0.541f, r);
        silkR2.set(5800.0f, 1.307f, r);

        erL.init(size_t(0.065f * r));
        erR.init(size_t(0.065f * r));
        erTap[0] = 0.0143f * r;
        erTap[1] = 0.0161f * r;
        erTap[2] = 0.0361f * r;
        erTap[3] = 0.0397f * r;

        // Mutually prime cathedral hall delay lengths (53..106 ms), with
        // symmetric average damping between L (0,3) and R (1,2) taps.
        const float ms[kFdn] = {0.0531f, 0.0677f, 0.0839f, 0.1063f};
        const float dHz[kFdn] = {3050.0f, 2860.0f, 2690.0f, 2500.0f};
        for (int k = 0; k < kFdn; ++k) {
            fdnLen[k] = ms[k] * r;
            fdn[k].init(size_t((ms[k] + 0.004f) * r) + 16);
            damp[k].set(dHz[k], r);
            damp[k].y = 0.0f;
            modPhase[k] = 0.25f * float(k);
        }
        tailHpL.set(210.0f, 0.68f, r);
        tailHpR.set(210.0f, 0.68f, r);
        dcL.r = dcR.r = std::exp(-kTwoPi * 18.0f / r);
        idle = 1 << 30;
    }

    void clear() {
        sideHp.reset();
        silkL1.reset();
        silkL2.reset();
        silkR1.reset();
        silkR2.reset();
        erL.clear();
        erR.clear();
        for (int k = 0; k < kFdn; ++k) {
            fdn[k].clear();
            damp[k].y = 0.0f;
        }
        tailHpL.reset();
        tailHpR.reset();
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

        constexpr float kFb = 0.865f; // ~2.4 s lush cathedral bloom
        constexpr float kErWet = 0.30f;
        constexpr float kTailWet = 0.52f;
        static constexpr float kModHz[kFdn] = {0.31f, 0.43f, 0.37f, 0.51f};
        const float modDepth = 0.00055f * rate; // ±0.55 ms chorus diffusion (zero metallic ringing)

        // Advance slow chorus LFOs once per block (smooth over 64-128 samples).
        float dLen[kFdn];
        const float dt = float(n) / rate;
        for (int k = 0; k < kFdn; ++k) {
            modPhase[k] += kModHz[k] * dt;
            modPhase[k] -= std::floor(modPhase[k]);
            dLen[k] = fdnLen[k] + modDepth * std::sin(kTwoPi * modPhase[k]);
        }

        for (int i = 0; i < n; ++i) {
            const float xl = std::isfinite(inL[i]) ? clampf(inL[i], -6.0f, 6.0f) : 0.0f;
            const float xr = std::isfinite(inR[i]) ? clampf(inR[i], -6.0f, 6.0f) : 0.0f;

            // Warm cathedral early reflections (symmetric L/R tap energy).
            erL.push(xl);
            erR.push(xr);
            const float eL = 0.44f * erL.read(erTap[0]) - 0.28f * erR.read(erTap[2]) + 0.22f * erL.read(erTap[3]);
            const float eR = 0.44f * erR.read(erTap[1]) - 0.28f * erL.read(erTap[3]) + 0.22f * erR.read(erTap[2]);

            // 4-line Hadamard FDN with gentle air absorption damping.
            float d[kFdn];
            for (int k = 0; k < kFdn; ++k)
                d[k] = damp[k].step(fdn[k].read(dLen[k])) * kFb;
            const float s0 = 0.5f * (d[0] + d[1] + d[2] + d[3]);
            const float s1 = 0.5f * (d[0] - d[1] + d[2] - d[3]);
            const float s2 = 0.5f * (d[0] + d[1] - d[2] - d[3]);
            const float s3 = 0.5f * (d[0] - d[1] - d[2] + d[3]);

            const float sendL = xl + 0.36f * eL;
            const float sendR = xr + 0.36f * eR;
            fdn[0].push(s0 + 0.48f * sendL);
            fdn[1].push(s1 + 0.48f * sendR);
            fdn[2].push(s2 - 0.48f * sendR);
            fdn[3].push(s3 - 0.48f * sendL);

            // Pair shortest+longest (0,3) on L and inner pair (1,2) on R so
            // both sides share identical spectral damping and energy balance.
            const float tL = tailHpL.step(d[0] - d[3]).high;
            const float tR = tailHpR.step(d[1] - d[2]).high;

            // Combine dry + early + cathedral tail, then mono-centre low end
            // (< 220 Hz) across the entire wet+dry image so bass stays centred
            // and L/R symmetry holds tightly across pp/mf/ff.
            const float mixL = xl + kErWet * eL + kTailWet * tL;
            const float mixR = xr + kErWet * eR + kTailWet * tR;
            const float mid = 0.5f * (mixL + mixR);
            const float side = sideHp.step(0.5f * (mixL - mixR)).high;

            // 4th-order silky top rolloff kills > 8 kHz fizz while keeping choral halo.
            float ol = silkL2.step(silkL1.step(mid + side).low).low;
            float orr = silkR2.step(silkR1.step(mid - side).low).low;

            // Gentle acoustic headroom soft-knee (transparent on pp/mf, safe < 0.72 on ff).
            ol = fastTanh(dcL.step(ol) * 1.46f) * (1.0f / 1.46f);
            orr = fastTanh(dcR.step(orr) * 1.46f) * (1.0f / 1.46f);
            if (!std::isfinite(ol) || !std::isfinite(orr)) {
                clear();
                return;
            }
            outL[i] += ol;
            outR[i] += orr;
        }
    }
};

// --- Lead: Playable Soulful / R&B / Indie-Electronic Vocal Chops ------------

class VocalChop {
public:
    struct Control {
        float hz = 440.0f;    // target fundamental (Hz, already includes vibrato & glide)
        float y = 0.5f;       // height 0..1 -> Ooh/Uh -> Ah/Oh -> Eh -> Ee
        float press = 0.55f;  // pressure 0..1 -> breathy whisper -> soulful chest/fry
        float vel = 0.8f;     // attack velocity 0..1
        float fat = 0.0f;     // flat finger 0..1 -> stereo vocal double-track width
        float twist = 0.0f;   // finger twist -1.5..1.5 -> formant inflection & chop air
        bool gate = false;    // note held
    };

    void init(float rate, uint32_t seed = 0xC4095u) {
        m_rate = rate;
        m_rng = Rng(seed);
        m_glottalMain.init(rate, m_rng.unit());
        m_glottalDbl.init(rate, m_rng.unit());
        m_tractMain.init(rate);
        m_tractDbl.init(rate);
        m_breathHp.set(780.0f, 0.707f, rate);
        m_breathLp.set(5200.0f, 0.707f, rate);
        m_hpL.set(78.0f, 0.68f, rate);
        m_hpR.set(78.0f, 0.68f, rate);
        m_silkL1.set(6600.0f, 0.541f, rate);
        m_silkL2.set(6600.0f, 1.307f, rate);
        m_silkR1.set(6600.0f, 0.541f, rate);
        m_silkR2.set(6600.0f, 1.307f, rate);
        m_erL.init(size_t(0.030f * rate) + 8);
        m_erR.init(size_t(0.030f * rate) + 8);
        m_dcL.r = m_dcR.r = std::exp(-kTwoPi * 18.0f / rate);
        silence();
    }

    void silence() {
        // Quadrature initial phase keeps stereo vocal double uncorrelated from
        // main vocal so L and R stay tightly balanced (< 0.3 dB) at all dynamics.
        const float ph0 = m_rng.unit();
        m_glottalMain.reset(ph0);
        m_glottalDbl.reset(ph0 + 0.25f);
        m_tractMain.reset();
        m_tractDbl.reset();
        m_breathHp.reset();
        m_breathLp.reset();
        m_hpL.reset();
        m_hpR.reset();
        m_silkL1.reset();
        m_silkL2.reset();
        m_silkR1.reset();
        m_silkR2.reset();
        m_erL.clear();
        m_erR.clear();
        m_dcL = DcBlock{0.0f, 0.0f, m_dcL.r};
        m_dcR = DcBlock{0.0f, 0.0f, m_dcR.r};
        m_env = 0.0f;
        m_scoopSemis = 0.0f;
        m_onsetAir = 0.0f;
        m_ySm = 0.5f;
        m_pressSm = 0.5f;
        m_fatSm = 0.0f;
        m_twistSm = 0.0f;
        m_hzSm = 440.0f;
        m_tailEnv = 0.0f;
        m_dblPhase = m_rng.unit();
        m_fresh = true;
        m_active = false;
    }

    // Triggers a fresh vocal chop attack with quick musical pitch scoop (~35 ms)
    // and subtle breathy onset inflection. NOT called on legato glides!
    void triggerFresh(float vel, float press) {
        const float safeVel = safeClamp(vel, 0.1f, 1.0f, 0.8f);
        const float safePress = safeClamp(press, 0.0f, 1.0f, 0.55f);
        // Quick soulful upward pitch inflection (-1.1 to -1.55 semitones settling
        // cleanly over ~32-40 ms so sustained pitch is dead-on within 80 ms).
        m_scoopSemis = -(1.05f + 0.45f * clampf(0.6f * safeVel + 0.4f * safePress, 0.0f, 1.0f));
        m_onsetAir = 0.85f + 0.25f * safeVel;
        m_active = true;
    }

    bool active() const { return m_active || m_tailEnv > 2e-4f; }

    void render(float *outL, float *outR, int n, const Control &c, float level) {
        if (n <= 0)
            return;
        const float safeHz = safeClamp(c.hz, 55.0f, m_rate * 0.25f, 440.0f);
        const float safeY = safeClamp(c.y, 0.0f, 1.0f, 0.5f);
        const float safePress = safeClamp(c.press, 0.0f, 1.0f, 0.55f);
        const float safeVel = safeClamp(c.vel, 0.05f, 1.0f, 0.8f);
        const float safeFat = safeClamp(c.fat, 0.0f, 1.0f, 0.0f);
        const float safeTwist = safeClamp(c.twist, -1.5f, 1.5f, 0.0f);
        const float safeLevel = safeClamp(level, 0.0f, 8.0f, 1.0f);

        if (c.gate)
            m_active = true;
        if (!active())
            return;

        if (m_fresh) {
            m_hzSm = safeHz;
            m_ySm = safeY;
            m_pressSm = safePress;
            m_fatSm = safeFat;
            m_twistSm = safeTwist;
            m_fresh = false;
        }

        const float dt = float(n) / m_rate;
        const float invN = 1.0f / float(n);

        // Smooth expressive controls (click-free sweeps & legato runs).
        const float cSm = 1.0f - std::exp(-dt / 0.014f);
        m_ySm += (safeY - m_ySm) * cSm;
        m_pressSm += (safePress - m_pressSm) * cSm;
        m_fatSm += (safeFat - m_fatSm) * (1.0f - std::exp(-dt / 0.030f));
        m_twistSm += (safeTwist - m_twistSm) * cSm;

        // Smooth pitch across blocks + exponential vocal scoop decay (~12 ms tau
        // -> 95% settled in ~36 ms, <0.05 cents error by 100 ms!).
        const float hz0 = m_hzSm;
        m_hzSm += (safeHz - m_hzSm) * (1.0f - std::exp(-dt / 0.004f));
        const float hz1 = m_hzSm;

        const float scoop0 = m_scoopSemis;
        m_scoopSemis *= std::exp(-dt / 0.0125f);
        if (std::fabs(m_scoopSemis) < 1e-4f)
            m_scoopSemis = 0.0f;
        const float scoop1 = m_scoopSemis;

        // Vocal chop amplitude envelope: crisp yet click-free 7-15 ms onset,
        // silky 140 ms natural vocal release.
        const float env0 = m_env;
        const float atkTau = lerpf(0.014f, 0.006f, clampf(0.5f * safeVel + 0.5f * m_pressSm, 0.0f, 1.0f));
        const float envTau = c.gate ? atkTau : 0.125f;
        m_env += ((c.gate ? 1.0f : 0.0f) - m_env) * (1.0f - std::exp(-dt / envTau));
        const float env1 = m_env;

        // Onset breathy inflection fades over ~48 ms.
        const float air0 = m_onsetAir;
        m_onsetAir *= std::exp(-dt / 0.048f);
        const float air1 = m_onsetAir;

        // Y-axis vowel continuum for playable vocal chops:
        //   y=0.00 -> dark Ooh/Uh (0.05)
        //   y=0.45 -> soulful warm Oh/Ah (1.85)
        //   y=0.78 -> expressive Eh (3.00)
        //   y=1.00 -> bright airy falsetto Ee (3.90, slightly softened to stay silky)
        const float vowelPos = clampf(0.05f + 3.85f * m_ySm, 0.0f, 3.92f);

        // Vocal effort combines pressure and subtle upper-Y falsetto brightness,
        // giving rich whisper-to-belt spectral contrast across pp -> mf -> ff.
        const float effort = clampf(0.84f * m_pressSm + 0.16f * m_ySm, 0.0f, 1.0f);

        // Current vocal MIDI pitch for gender/register-aware formant scaling.
        const float midiNow = 69.0f + 12.0f * std::log2(std::max(hz1, 55.0f) / 440.0f);

        // Indie-electronic vocal chop formant character:
        // - Subtle +3%..+6% bright vocal sheen at high Y (without chipmunking!).
        // - Twist adds expressive vocal-chop formant shift (±7%) & breath lift.
        const float chopShift = 1.0f + 0.045f * m_ySm + 0.055f * clampf(m_twistSm, -1.0f, 1.0f);
        const float dblShift = chopShift * 0.965f; // slightly warmer stereo double tract

        FormantSpec specMain = evaluateFormants(midiNow, vowelPos, effort, chopShift, m_rate);
        FormantSpec specDbl = evaluateFormants(midiNow, clampf(vowelPos - 0.12f, 0.0f, 3.92f), effort * 0.92f,
                                               dblShift, m_rate);
        // Physical f0 ~= F1 glottal-coupling damping: when a closed vowel's F1
        // sits directly on the fundamental (e.g. Ooh/Ee on A4 = 440 Hz), real
        // glottal coupling widens F1 bandwidth and tempers its peak so sweeping
        // Y across Ooh -> Oh -> Ah -> Eh -> Ee keeps even, musical level (±2 dB)
        // instead of jumping +6 dB on closed vowels.
        const float f1Ratio = specMain.f[0] / std::max(hz1, 55.0f);
        const float f1Prox = std::exp(-((f1Ratio - 1.0f) * (f1Ratio - 1.0f)) / 0.08f);
        specMain.amp[0] *= (1.0f - 0.44f * f1Prox);
        specMain.bw[0] *= (1.0f + 0.32f * f1Prox);
        specDbl.amp[0] *= (1.0f - 0.44f * f1Prox);
        specDbl.bw[0] *= (1.0f + 0.32f * f1Prox);

        // Pitch-aware warm chest fundamental support: when F1 sits well above f0
        // (e.g. A3 = 220 Hz on open "Ah" where F1 = 645 Hz), reinforces H1 warmly
        // so low notes sound full-chested and never hollow on the 3rd harmonic.
        const float f1Gap = clampf((specMain.f[0] / std::max(hz1, 55.0f) - 1.35f) / 1.45f, 0.0f, 1.0f);
        const float chestAmt = (0.12f + 0.16f * clampf((62.0f - midiNow) / 18.0f, 0.0f, 1.0f) + 0.44f * f1Gap) *
                               lerpf(1.00f, 0.72f, m_ySm) * (1.0f - 0.55f * f1Prox);
        m_tractMain.set(specMain, chestAmt, hz1);
        m_tractDbl.set(specDbl, chestAmt * 0.85f, hz1);

        m_glottalMain.setTilt(hz1, clampf(effort + 0.08f, 0.0f, 1.0f), m_rate);
        m_glottalDbl.setTilt(hz1, effort * 0.92f, m_rate);

        // Subtle vocal-fry / chest sub-warmth under heavy pressure on low-to-mid notes.
        const float lowMid = clampf((74.0f - midiNow) / 22.0f, 0.0f, 1.0f);
        const float fryAmt = clampf((m_pressSm - 0.58f) / 0.42f, 0.0f, 1.0f) * lowMid * 0.55f;

        // Stereo double-track detune LFO (gentle 0.6 Hz drift ±8 cents, scaled by fat).
        m_dblPhase += 0.62f * dt;
        m_dblPhase -= std::floor(m_dblPhase);
        const float dblDetune = std::exp2((7.5f + 4.5f * std::sin(kTwoPi * m_dblPhase)) / 1200.0f);
        const float dblMix = 0.44f * m_fatSm;

        // Breathy air: intimate airy whisper at pp, focused chest core at ff,
        // plus onset breath puff & twist air lift.
        const float twistAir = 0.055f * std::min(std::fabs(m_twistSm), 1.0f);
        const float steadyBreath = lerpf(0.13f, 0.048f, m_pressSm) + twistAir;

        // Smooth vowel loudness normalisation across Ooh (0) -> Oh -> Ah -> Eh -> Ee (1)
        // so Y-axis sweeps stay within ±2 dB while shifting timbre dramatically.
        const float oohTrim = lerpf(0.74f, 1.0f, clampf(m_ySm / 0.28f, 0.0f, 1.0f));
        const float ehLift = 1.0f + 0.24f * std::exp(-((m_ySm - 0.74f) * (m_ySm - 0.74f)) / 0.035f);
        const float regBal = lerpf(1.00f, 1.24f, clampf((midiNow - 57.0f) / 16.0f, 0.0f, 1.0f)) *
                             lerpf(1.00f, 0.76f, clampf((midiNow - 72.0f) / 12.0f, 0.0f, 1.0f));
        const float dyn = (0.34f + 0.66f * std::pow(m_pressSm, 0.86f)) * (0.85f + 0.18f * safeVel);
        const float gain = 3.85f * safeLevel * regBal * oohTrim * ehLift * dyn;

        // Tight studio vocal early-reflection taps (11.5 ms & 16.3 ms — intimate
        // studio booth sheen that stays mono-compatible and L/R balanced).
        const float tapA = 0.0115f * m_rate;
        const float tapB = 0.0163f * m_rate;
        const float roomWet = 0.14f + 0.08f * m_fatSm;

        float peak = 0.0f;
        bool bad = false;

        for (int i = 0; i < n; ++i) {
            const float u = float(i) * invN;
            const float e = env0 + (env1 - env0) * u;
            const float envCurve = e * e * (3.0f - 2.0f * e);
            const float sc = scoop0 + (scoop1 - scoop0) * u;
            const float hz = (hz0 + (hz1 - hz0) * u) * std::exp2(sc / 12.0f);
            const float inc = clampf(hz / m_rate, 1e-5f, 0.35f);

            const float nz = m_breathLp.step(m_breathHp.step(m_rng.bipolar()).high).low;
            const float onsetA = air0 + (air1 - air0) * u;
            const float airLvl = (steadyBreath + 0.16f * onsetA) * envCurve;

            float openM = 1.0f, openD = 1.0f;
            const float gMain = m_glottalMain.step(inc, effort, fryAmt, m_rng, openM) * envCurve;
            const float vMain = m_tractMain.step(gMain, nz * openM * airLvl);

            // Subtle stereo vocal double (decorrelated pitch + tract, opposite L/R
            // side component so mono sum stays rock-solid with zero comb hollowing).
            const float gDbl = m_glottalDbl.step(inc * dblDetune, effort * 0.92f, 0.0f, m_rng, openD) * envCurve;
            const float vDbl = m_tractDbl.step(gDbl, nz * openD * airLvl * 0.7f);

            // Centre-anchored lead vocal with symmetric stereo double & tight studio room
            // (equal L/R energy at all fatness settings, mono-compatible sum).
            const float balL = vMain * (1.0f + 0.12f * dblMix) + 0.50f * dblMix * vDbl;
            const float balR = vMain * (1.0f + 0.12f * dblMix) - 0.50f * dblMix * vDbl;

            m_erL.push(balL);
            m_erR.push(balR);
            const float rL = 0.62f * m_erL.read(tapA) + 0.38f * m_erR.read(tapB);
            const float rR = 0.62f * m_erR.read(tapA) + 0.38f * m_erL.read(tapB);

            float ol = m_hpL.step(balL + roomWet * rL).high;
            float orr = m_hpR.step(balR + roomWet * rR).high;
            ol = m_silkL2.step(m_silkL1.step(ol).low).low;
            orr = m_silkR2.step(m_silkR1.step(orr).low).low;

            // Transparent studio vocal compressor/soft-knee (clean at pp/mf,
            // prevents clipping even on stacked 4-voice ff vocal chop harmonies).
            ol = fastTanh(m_dcL.step(ol * gain) * 0.68f) * (1.0f / 0.68f);
            orr = fastTanh(m_dcR.step(orr * gain) * 0.68f) * (1.0f / 0.68f);

            if (!std::isfinite(ol) || !std::isfinite(orr)) {
                bad = true;
                break;
            }
            outL[i] += ol;
            outR[i] += orr;
            peak = std::max(peak, std::max(std::fabs(ol), std::fabs(orr)));
        }

        if (bad || !std::isfinite(peak)) {
            silence();
            return;
        }
        m_tailEnv = std::max(peak, m_tailEnv * std::exp(-dt / 0.06f));
        if (!c.gate && m_env < 1e-4f && m_tailEnv < 2e-4f)
            m_active = false;
    }

private:
    float m_rate = 48000.0f;
    Rng m_rng{0xC4095u};
    GlottalVoice m_glottalMain, m_glottalDbl;
    FormantBank m_tractMain, m_tractDbl;
    Svf m_breathHp, m_breathLp;
    Svf m_hpL, m_hpR;
    Svf m_silkL1, m_silkL2, m_silkR1, m_silkR2;
    Delay m_erL, m_erR;
    DcBlock m_dcL, m_dcR;
    float m_env = 0.0f;
    float m_scoopSemis = 0.0f;
    float m_onsetAir = 0.0f;
    float m_ySm = 0.5f, m_pressSm = 0.5f, m_fatSm = 0.0f, m_twistSm = 0.0f;
    float m_hzSm = 440.0f;
    float m_tailEnv = 0.0f;
    float m_dblPhase = 0.0f;
    bool m_fresh = true;
    bool m_active = false;
};

} // namespace tf::choir
