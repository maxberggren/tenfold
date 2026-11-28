#pragma once

// Live Dry Acoustic ("indie") and Latin Percussion ("latin") synthesis models.
//
// Two deeply playable acoustic percussion ensembles, synthesized from physical
// modal, membrane, shell, bronze, wood, and room acoustics at audio rate:
//
//   indie   a warm 1970s damped maple kit in a wood-paneled studio tracking
//           room (Tame Impala / Khruangbin / Vulfpeck): tight 22" maple kick
//           with felt beater punch and shell knock, dead tea-towel maple snare
//           with head-coupled snare wires and velocity-sensitive rimshot bark,
//           crisp woody sidestick, B20 bronze closed / pedal / open hi-hats
//           with natural choke, warm damped maple toms panned across the kit,
//           thin dark crash, dry vintage ride with wooden stick-tip ping +
//           dedicated bell, cohesive studio claps, tambourine, dry cowbell,
//           and palm-muted flatwound vintage bass.
//   latin   an Afro-Cuban / Brazilian percussion ensemble: oak-barrel congas
//           (tumba, conga, quinto) with open tone, heel-toe bass thump, and
//           velocity-sensitive dry hand-slap, crisp shallow brass-shell
//           timbales with rimshots and wooden-stick cascara, snappy hembra /
//           macho bongos with pitch glide, notch-scraped hollow wooden guiro,
//           two-tone metallic agogo bells (~650 / 880 Hz), resonant rosewood
//           clave (~2.4 kHz), silky maraca shaker, brassy steel-bead cabasa,
//           and warm acoustic salsa tumbao bass.
//
// Everything is allocation-free after init(), deterministic per hit seed,
// mono-safe below 140 Hz, free of DC offset and 18+ kHz fizz, and glued
// through a positive-correlated, low-ripple short wood-studio room.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "dsp.h"
#include "tuning.h"

namespace tf::livedrums {

// Mirrors drums::Pad indices so livedrums.h remains completely self-contained.
enum PadId : int {
    Kick = 0, Snare, Clap, Hat,
    Sub, Rim, Shaker, Open,
    TomLo, TomMid, TomHi, Perc,
    Crash, Ride, Bell, Zap,
    PadCount
};

enum KitKind : int {
    IndieKit = 0,
    LatinKit = 1
};

struct HitSpec {
    KitKind kit = IndieKit;
    int pad = Kick;
    float vel = 0.8f;
    float sx = 0.5f, sy = 0.5f;
    int degrees = 0;
    float semis = 0.0f;
    float decay = 0.0f;
    float tone = 0.0f;
    float trim = 1.0f;
    float kickHz = 58.0f;      // Indie kick (~50-68 Hz) or Latin tumba skin (~165-205 Hz)
    float rootHz = 110.0f;     // Latin mid conga (~215-260 Hz)
    float thirdHz = 140.0f;    // Latin slap reference (~275-320 Hz)
    float fifthHz = 170.0f;
    float bellHz = 665.0f;     // Indie ride bell (~650-840 Hz) or Latin agogo lo (~600-730 Hz)
    float highBellHz = 880.0f; // Indie cowbell (~490-640 Hz) or Latin agogo hi (~830-1000 Hz)
    float tomLoHz = 94.0f;     // Indie tom lo (~82-108 Hz) or Latin quinto (~270-325 Hz)
    float tomMidHz = 134.0f;   // Indie tom mid (~116-155 Hz) or Latin hembra (~330-395 Hz)
    float tomHiHz = 184.0f;    // Indie tom hi (~162-215 Hz) or Latin macho (~435-530 Hz)
};

inline float decayCoeff(float seconds, float rate) {
    return std::exp(-1.0f / (std::max(seconds, 0.0004f) * rate));
}

// Damped sinusoidal modal resonator (2-pole rotation). Two multiplies per sample,
// with optional soft bloom envelope so upper cymbal/shell partials can swell.
struct ModalOsc {
    float y1 = 0.0f, y2 = 0.0f, c = 0.0f;
    float amp = 0.0f, env = 0.0f, mul = 1.0f;
    float rise = 0.0f, riseMul = 0.0f;

    void set(float hz, float rate, float a, float tau, float bloomSec = 0.0f) {
        const float maxHz = std::min(15200.0f, rate * 0.37f);
        if (hz >= maxHz || hz < 18.0f || a <= 0.0f) {
            amp = 0.0f;
            env = 0.0f;
            mul = 0.0f;
            c = y1 = y2 = rise = riseMul = 0.0f;
            return;
        }
        // Smooth high-frequency taper above 12 kHz so nothing fizzes past 18 kHz.
        float taper = 1.0f;
        if (hz > 12000.0f)
            taper = clampf((maxHz - hz) / (maxHz - 12000.0f), 0.0f, 1.0f);
        const float w = kTwoPi * hz / rate;
        c = 2.0f * std::cos(w);
        y1 = std::sin(w);
        y2 = 0.0f;
        amp = a * taper;
        env = 1.0f;
        mul = decayCoeff(tau, rate);
        if (bloomSec > 0.0001f) {
            rise = 1.0f;
            riseMul = decayCoeff(bloomSec, rate);
        } else {
            rise = 0.0f;
            riseMul = 0.0f;
        }
    }

    inline float step() {
        const float y = c * y1 - y2;
        y2 = y1;
        y1 = y;
        env *= mul;
        rise *= riseMul;
        return y2 * amp * env * (1.0f - rise);
    }
};

// Pitch-bending membrane mode (Kirchhoff-Carrier nonlinear stretch drop on strike).
struct BentMode {
    float phase = 0.0f;
    float baseHz = 100.0f;
    float drop = 0.0f;
    float dropEnv = 0.0f, dropMul = 1.0f;
    float amp = 0.0f, env = 0.0f, mul = 1.0f;

    void set(float hz, float rate, float a, float tau, float dropAmt, float dropTau) {
        phase = 0.0f;
        baseHz = clampf(hz, 24.0f, std::min(12000.0f, rate * 0.35f));
        drop = dropAmt;
        dropEnv = dropAmt != 0.0f ? 1.0f : 0.0f;
        dropMul = decayCoeff(dropTau, rate);
        amp = a;
        env = a > 0.0f ? 1.0f : 0.0f;
        mul = decayCoeff(tau, rate);
    }

    inline float step(float invRate) {
        if (env < 1e-6f)
            return 0.0f;
        dropEnv *= dropMul;
        const float f = baseHz * (1.0f + drop * dropEnv);
        phase += f * invRate;
        phase -= std::floor(phase);
        env *= mul;
        return std::sin(kTwoPi * phase) * amp * env;
    }
};

// Cohesive short wood-paneled studio drum room:
//   - Two short pre-ER allpass diffusers per channel (tames comb-filter ripple)
//   - 8 mutually-incommensurate early-reflection taps (3.7..36.7 ms) with
//     positive-correlated earliest reflections (ER_corr ~ +0.20..+0.42,
//     mono-sum loss < 1.5 dB)
//   - Short diffused 4-line Householder FDN tail (T60 ~ 0.27..0.31 s)
//   - Low-end HPF at 120 Hz so sub-bass stays tight and mono-safe
//   - Warm wood damping LPF + DC blockers
struct StudioRoom {
    static constexpr int kTaps = 8;
    Delay erL, erR;
    uint32_t tapL[kTaps] = {}, tapR[kTaps] = {};
    float tapGL[kTaps] = {}, tapGR[kTaps] = {};
    Allpass erPreL[2], erPreR[2];
    Delay fdn[4];
    uint32_t fdnLen[4] = {};
    OnePoleLp erDampL, erDampR, fdnDamp[4];
    Svf hpL, hpR;
    Allpass diffL, diffR;
    DcBlock dcL, dcR;
    float g = 0.42f;
    float erMix = 0.38f, tailMix = 0.16f;
    float energy = 0.0f;
    float rate = 48000.0f;
    bool awake = false;

    void init(float r) {
        rate = r;
        // Mutually-incommensurate wood-studio early reflection delays (ms):
        // floor bounce, side walls, ceiling, corners, back wall — irregular
        // spacing prevents metallic comb filtering; earliest reflections share
        // positive polarity for mono-compatible stereo cohesion.
        static const float msL[kTaps] = {3.7f, 6.4f, 10.9f, 14.3f, 19.7f, 23.1f, 28.9f, 34.3f};
        static const float msR[kTaps] = {3.9f, 6.8f, 11.4f, 15.6f, 21.1f, 25.4f, 30.6f, 36.5f};
        static const float gainsL[kTaps] = {0.42f, 0.28f, 0.21f, 0.16f, -0.14f, 0.11f, -0.09f, 0.07f};
        static const float gainsR[kTaps] = {0.40f, 0.27f, 0.20f, 0.16f, 0.14f, -0.11f, 0.09f, -0.07f};
        uint32_t maxEr = 1;
        for (int i = 0; i < kTaps; ++i) {
            tapL[i] = std::max<uint32_t>(1, uint32_t(msL[i] * 0.001f * r));
            tapR[i] = std::max<uint32_t>(1, uint32_t(msR[i] * 0.001f * r));
            tapGL[i] = gainsL[i];
            tapGR[i] = gainsR[i];
            maxEr = std::max({maxEr, tapL[i], tapR[i]});
        }
        erL.init(maxEr + 8);
        erR.init(maxEr + 8);
        // Short pre-ER allpass diffusers break up discrete spike combing while
        // preserving mono-compatible phase on earliest reflections.
        erPreL[0].init(std::max<uint32_t>(1, uint32_t(0.0017f * r)), 0.44f);
        erPreL[1].init(std::max<uint32_t>(1, uint32_t(0.0029f * r)), 0.38f);
        erPreR[0].init(std::max<uint32_t>(1, uint32_t(0.0017f * r)), 0.44f);
        erPreR[1].init(std::max<uint32_t>(1, uint32_t(0.0033f * r)), 0.38f);

        static const float fdnMs[4] = {17.3f, 22.7f, 29.9f, 37.9f};
        for (int i = 0; i < 4; ++i) {
            fdnLen[i] = std::max<uint32_t>(1, uint32_t(fdnMs[i] * 0.001f * r));
            fdn[i].init(fdnLen[i] + 8);
        }
        diffL.init(std::max<uint32_t>(1, uint32_t(0.0043f * r)), 0.50f);
        diffR.init(std::max<uint32_t>(1, uint32_t(0.0061f * r)), 0.50f);
        hpL.set(165.0f, 0.7f, r);
        hpR.set(165.0f, 0.7f, r);
        configure(IndieKit);
        clear();
    }

    void configure(KitKind kit) {
        const bool indie = kit == IndieKit;
        const float t60 = indie ? 0.28f : 0.32f;
        const float meanLen = 0.02695f * rate;
        g = std::pow(10.0f, -3.0f * meanLen / (t60 * rate));
        erMix = indie ? 0.78f : 0.70f;
        tailMix = indie ? 0.46f : 0.44f;
        const float erHz = indie ? 4800.0f : 5600.0f;
        const float tailHz = indie ? 3800.0f : 4600.0f;
        erDampL.set(erHz, rate);
        erDampR.set(erHz, rate);
        for (int i = 0; i < 4; ++i)
            fdnDamp[i].set(tailHz, rate);
    }

    void clear() {
        erL.clear();
        erR.clear();
        for (int i = 0; i < 2; ++i) {
            erPreL[i].d.clear();
            erPreR[i].d.clear();
        }
        for (auto &d : fdn)
            d.clear();
        diffL.d.clear();
        diffR.d.clear();
        hpL.reset();
        hpR.reset();
        erDampL.y = erDampR.y = 0.0f;
        for (auto &d : fdnDamp)
            d.y = 0.0f;
        dcL = DcBlock{};
        dcR = DcBlock{};
        energy = 0.0f;
        awake = false;
    }

    inline void processBlock(const float *inL, const float *inR, float *outL, float *outR, int n) {
        float inPeak = 0.0f;
        for (int i = 0; i < n; ++i)
            inPeak = std::max({inPeak, std::fabs(inL[i]), std::fabs(inR[i])});
        if (inPeak > 1e-7f)
            awake = true;
        if (!awake)
            return;

        float outPeak = 0.0f;
        for (int i = 0; i < n; ++i) {
            const float xL = hpL.step(inL[i]).high;
            const float xR = hpR.step(inR[i]).high;
            const float pL = erPreL[1].step(erPreL[0].step(xL));
            const float pR = erPreR[1].step(erPreR[0].step(xR));
            erL.push(pL);
            erR.push(pR);

            float eL = 0.0f, eR = 0.0f;
            for (int k = 0; k < kTaps; ++k) {
                const float tL = erL.tap(tapL[k]);
                const float tR = erR.tap(tapR[k]);
                // Natural room cross-reflection with positive-correlated imaging.
                eL += tapGL[k] * (0.72f * tL + 0.28f * tR);
                eR += tapGR[k] * (0.72f * tR + 0.28f * tL);
            }
            eL = erDampL.step(eL);
            eR = erDampR.step(eR);

            const float dL = diffL.step(xL + 0.25f * eL);
            const float dR = diffR.step(xR + 0.25f * eR);
            float y[4];
            for (int k = 0; k < 4; ++k)
                y[k] = fdnDamp[k].step(fdn[k].tap(fdnLen[k]));
            const float sum = 0.5f * (y[0] + y[1] + y[2] + y[3]);
            fdn[0].push((y[0] - sum) * g + 0.5f * dL);
            fdn[1].push((y[1] - sum) * g + 0.5f * dR);
            fdn[2].push((y[2] - sum) * g + 0.5f * dR);
            fdn[3].push((y[3] - sum) * g - 0.5f * dL);

            const float rL = dcL.step(eL * erMix + (y[0] + y[2]) * tailMix);
            const float rR = dcR.step(eR * erMix + (y[1] + y[3]) * tailMix);
            outL[i] += rL;
            outR[i] += rR;
            outPeak = std::max({outPeak, std::fabs(rL), std::fabs(rR)});
        }
        energy = std::max(energy * 0.88f, std::max(inPeak, outPeak));
        if (energy < 1e-6f) {
            clear();
        }
    }
};

// One acoustic percussion voice in the live/latin ensemble.
struct Voice {
    static constexpr int kMaxModes = 12;
    static constexpr int kMaxBent = 3;

    enum Kind : uint8_t {
        ModalDrum = 0,   // Bent modes + modal overtones + dual-band attack/wire/slap noise
        CymbalBronze,    // Multi-partial B20 bronze cluster + wood stick + shaped air wash (stereo)
        StudioClap,      // Multi-hand staggered acoustic claps with shared mono palm core
        GuiroScrape,     // Notch-scraped hollow wooden gourd with triple body formants
        GrainShaker,     // Silky maraca/shaker or brassy steel-bead cabasa
        Tambourine       // Wooden frame knock + rattling brass jingle pairs
    };

    bool active = false;
    KitKind kit = IndieKit;
    Kind kind = ModalDrum;
    int pad = Kick;
    int delay = 0;
    uint32_t serial = 0;
    float rate = 48000.0f;
    float t = 0.0f;
    float gain = 0.0f, gl = 0.707f, gr = 0.707f, roomSend = 0.25f;
    float fade = 1.0f, fadeMul = 1.0f;
    float level = 0.0f;
    bool stereo = false;
    bool splitLowMono = false; // M/S side-only 180 Hz HPF: keeps <150 Hz mono with zero Mid phase overshoot
    bool coupleWires = false;  // couple snare wire excitation to smoothed |body| head motion

    int numBent = 0;
    int numModes = 0;
    BentMode bent[kMaxBent];
    ModalOsc modes[kMaxModes];

    // Noise / transient / wire / rattle / clap hand state
    float attackRamp = 0.0f;
    float drive = 1.0f, driveNorm = 1.0f;
    float env[6] = {}, mul[6] = {};
    float aux[12] = {};
    float handEnv[5] = {};
    uint8_t handFired = 0;
    float headTrack = 0.0f;
    int countA = 0, countB = 0;
    Svf f1, f2, f3, f4, f5, f6;
    OnePoleLp sideLp;
    DcBlock dcL, dcR;
    Rng rng, rng2;

    void release(float seconds) {
        fadeMul = std::min(fadeMul, decayCoeff(seconds, rate));
    }

    void resetCore(const HitSpec &s, float rate_, int delaySamples, uint32_t seed) {
        rate = rate_;
        active = true;
        kit = s.kit;
        kind = ModalDrum;
        pad = s.pad;
        delay = delaySamples;
        serial = seed;
        t = 0.0f;
        fade = 1.0f;
        fadeMul = 1.0f;
        level = 0.0f;
        stereo = false;
        splitLowMono = false;
        coupleWires = false;
        numBent = 0;
        numModes = 0;
        attackRamp = 0.0f;
        drive = 1.0f;
        driveNorm = 1.0f;
        for (float &e : env)
            e = 0.0f;
        for (float &m : mul)
            m = 1.0f;
        for (float &a : aux)
            a = 0.0f;
        for (float &h : handEnv)
            h = 0.0f;
        handFired = 0;
        headTrack = 0.0f;
        countA = countB = 0;
        f1.reset();
        f2.reset();
        f3.reset();
        f4.reset();
        f5.reset();
        f6.reset();
        sideLp.set(300.0f, rate_);
        sideLp.y = 0.0f;
        dcL = DcBlock{};
        dcR = DcBlock{};
        rng = Rng(seed * 2654435761u + 17u);
        rng2 = Rng(seed * 2246822519u + 31u);
    }

    void addBent(float hz, float a, float tau, float dropAmt, float dropTau) {
        if (numBent < kMaxBent)
            bent[numBent++].set(hz, rate, a, tau, dropAmt, dropTau);
    }

    void addMode(float hz, float a, float tau, float bloomSec = 0.0f) {
        if (numModes < kMaxModes)
            modes[numModes++].set(hz, rate, a, tau, bloomSec);
    }

    void place(float dyn, float pan, float trim) {
        gain *= dyn * trim;
        pan = clampf(pan, -0.88f, 0.88f);
        gl = std::sqrt(0.5f * (1.0f - pan));
        gr = std::sqrt(0.5f * (1.0f + pan));
    }

    void start(const HitSpec &s, float rate_, int delaySamples, uint32_t seed) {
        resetCore(s, rate_, delaySamples, seed);
        const float vel = clampf(s.vel, 0.02f, 1.0f);
        // Smooth velocity curve across [0.10, 1.0]: 0 at pp, ~0.53 at mf, 1.0 at ff.
        const float vNorm = clampf((vel - 0.10f) / 0.90f, 0.0f, 1.0f);
        // ~24 dB natural acoustic dynamic range from pp ghost to ff accent.
        const float dyn = 0.055f + 0.945f * std::pow(vel, 1.65f);
        const float decayScale = std::exp2(clampf(s.decay, -3.0f, 3.0f));
        const float tone = clampf(s.tone, -1.0f, 1.0f);
        const float ratio = std::exp2(clampf(s.semis, -18.0f, 18.0f) / 12.0f);
        const float edge = clampf((s.sy - 0.5f) * 2.0f, -1.0f, 1.0f);
        const float bright = std::exp2(0.45f * tone);

        // Subtle organic per-hit humanization: no two strokes sound identical.
        const float microPitch = std::exp2(5.5f * rng2.bipolar() / 1200.0f);
        const float microBody = 0.90f + 0.20f * rng2.unit();
        const float microDecay = 0.92f + 0.16f * rng2.unit();

        float pan = 0.0f;
        if (s.kit == IndieKit)
            startIndie(s, vel, vNorm, decayScale, tone, ratio, edge, bright, microPitch, microBody, microDecay, pan);
        else
            startLatin(s, vel, vNorm, decayScale, tone, ratio, edge, bright, microPitch, microBody, microDecay, pan);
        place(dyn, pan, s.trim);
    }

    void startIndie(const HitSpec &s, float vel, float vNorm, float decayScale, float tone, float ratio, float edge,
                    float bright, float microPitch, float microBody, float microDecay, float &pan) {
        auto dm = [&](float sec) { return decayCoeff(sec * decayScale * microDecay, rate); };
        // Smooth velocity brightness multiplier across pp -> mf -> ff.
        const float vHi = 0.35f + 0.95f * vNorm;
        const float vLp = 0.42f + 0.68f * vNorm;

        switch (s.pad) {
        case Kick: {
            // Warm damped 22" maple kick drum + tactile felt beater thump & wood knock.
            // Tight 50-68 Hz punch, warm maple knock (260-340 Hz), felt beater (1.8-2.6 kHz),
            // zero boomy 808 sub tail, strictly mono (pan=0, zero phase dispersion).
            kind = ModalDrum;
            const float f0 = clampf(s.kickHz * microPitch, 44.0f, 78.0f);
            // Primary damped batter+resonant air/shell mode (fast punch, short tight tail).
            addBent(f0, 1.0f, (0.092f + 0.025f * vNorm) * decayScale, 1.55f + 0.55f * vNorm, 0.015f);
            // Maple shell chest punch (~120-130 Hz).
            addBent(f0 * 2.15f, (0.34f + 0.22f * vNorm) * microBody * std::exp2(-0.2f * tone),
                    0.044f * decayScale, 0.85f, 0.011f);
            // Tactile maple shell knock (~275 Hz) for monitor & laptop definition.
            addMode(f0 * 4.75f, (0.18f + 0.30f * vNorm) * bright, 0.020f * decayScale);
            // Felt beater impact: warm 680 Hz thump + tactile 2.05 kHz felt/wood beater click!
            env[0] = 1.0f;
            mul[0] = decayCoeff(0.0080f, rate);
            env[1] = 1.0f;
            mul[1] = decayCoeff(0.0048f, rate);
            f1.set(680.0f * (0.82f + 0.32f * vNorm) * std::exp2(0.25f * tone), 0.85f, rate);
            f2.set(std::min(2050.0f * (0.78f + 0.36f * vNorm) * std::exp2(0.30f * tone) *
                                (1.0f + 0.22f * std::max(0.0f, edge)),
                            rate * 0.35f),
                   0.78f, rate);
            f3.set(std::min(7800.0f * vLp * bright, rate * 0.38f), 0.65f, rate);
            aux[0] = (0.45f + 1.15f * vNorm);                  // felt/head thump
            aux[1] = (0.55f + 3.90f * vNorm * vNorm) * bright; // +3.5 dB tactile felt beater click
            aux[2] = 0.0f;
            drive = 1.30f + 0.65f * vNorm;
            driveNorm = 1.0f / fastTanh(drive);
            attackRamp = 0.00045f * rate;
            gain = 0.80f;
            pan = 0.0f;
            roomSend = 0.42f; // room HPF at 165 Hz keeps sub/low-end strictly mono while beater blooms in room
            break;
        }
        case Snare: {
            // Dead tea-towel / wallet-on-head maple snare (180-220 Hz fundamental),
            // head-coupled damped snare wires with stereo overhead spread, and
            // velocity-sensitive rimshot bark!
            kind = ModalDrum;
            coupleWires = true;
            stereo = true; // overhead stereo wire perspective around maple shell body
            const float rimAmt = clampf((vel - 0.66f) / 0.34f, 0.0f, 1.0f) * 0.90f +
                                 clampf((edge - 0.25f) / 0.75f, 0.0f, 1.0f) * 0.55f;
            const float rim = clampf(rimAmt, 0.0f, 1.0f);
            const float f0 = 196.0f * ratio * microPitch * (1.0f + 0.04f * std::max(0.0f, edge));
            // Damped coated-head fundamental & maple shell modes (balanced so wires speak!).
            addBent(f0, 0.72f * (1.0f - 0.20f * rim), (0.038f + 0.012f * vNorm) * decayScale * microDecay,
                    0.24f + 0.18f * vNorm, 0.0082f);
            addBent(f0 * 1.56f, (0.28f + 0.18f * vNorm) * microBody, 0.024f * decayScale, 0.18f, 0.007f);
            // Warm maple shell body cavity (~380 Hz).
            addMode(f0 * 1.94f, (0.22f + 0.10f * vNorm) * std::exp2(-0.15f * tone), 0.030f * decayScale);
            addMode(f0 * 2.76f, (0.10f + 0.16f * vNorm) * bright, 0.017f * decayScale);
            // Velocity-sensitive rimshot bark: maple hoop + steel rim ring modes!
            if (rim > 0.02f) {
                addMode(750.0f * ratio * microPitch, 0.56f * rim, 0.032f * decayScale);
                addMode(1610.0f * ratio * microPitch, 0.52f * rim * bright, 0.024f * decayScale);
                addMode(2920.0f * ratio * microPitch, 0.42f * rim * bright, 0.016f * decayScale);
            }
            // Dual-band tight damped snare wires coupled to head vibration:
            // soft pp ghost = warm woody brush-like whisper; mf = tight dead thwack; ff = rimshot snap!
            env[0] = 1.0f; // mid wire body
            mul[0] = dm(0.045f + 0.024f * vNorm);
            env[1] = 1.0f; // crisp damped wire bed
            mul[1] = dm(0.052f + 0.026f * vNorm);
            env[2] = 1.0f; // stick-on-head / rimshot transient crack
            mul[2] = decayCoeff(0.0022f + 0.0014f * rim, rate);
            f1.set(1850.0f * (0.82f + 0.30f * vNorm) * ratio * std::exp2(0.25f * tone), 0.90f, rate);
            f2.set(std::min(4800.0f * (0.72f + 0.42f * vNorm) * ratio * std::exp2(0.32f * tone), rate * 0.36f),
                   0.92f, rate);
            const float snLp = std::min((4200.0f + 6400.0f * vNorm) * std::exp2(0.25f * tone), rate * 0.38f);
            f3.set(snLp, 0.65f, rate);
            f5.set(snLp, 0.65f, rate); // right overhead wire LPF
            f6.set(std::min(4800.0f * (0.72f + 0.42f * vNorm) * ratio * std::exp2(0.32f * tone), rate * 0.36f),
                   0.92f, rate);       // right overhead wire BP
            f4.set(std::min(3250.0f * (0.85f + 0.25f * vNorm) * ratio, rate * 0.35f), 1.25f, rate);
            aux[0] = (0.60f + 0.65f * vNorm) * std::exp2(0.2f * tone); // mid wires
            aux[1] = (0.68f + 1.48f * vNorm) * bright;                 // crisp high stereo overhead wires
            aux[2] = (0.35f + 0.85f * vNorm + 1.25f * rim);            // stick/rim crack
            aux[3] = 0.0006f * rate;                                   // wire onset swell
            drive = 1.15f + 0.60f * vNorm + 0.45f * rim;
            driveNorm = 1.0f / fastTanh(drive);
            attackRamp = 0.00025f * rate;
            gain = 0.37f;
            pan = -0.08f + 0.04f * (s.sx - 0.5f);
            roomSend = 0.72f;
            break;
        }
        case Clap: {
            // Organic multi-hand studio room handclaps with cohesive shared mono
            // palm core (all_r ~ +0.55) and incremental per-hand envelopes (zero std::pow!).
            kind = StudioClap;
            stereo = true;
            aux[0] = 0.0f;
            aux[1] = (0.0050f + 0.0018f * rng.unit()) * rate;
            aux[2] = (0.0108f + 0.0024f * rng.unit()) * rate;
            aux[3] = (0.0170f + 0.0030f * rng.unit()) * rate;
            aux[4] = (0.0238f + 0.0034f * rng.unit()) * rate;
            aux[5] = decayCoeff(0.0028f, rate); // incremental per-hand decay
            aux[6] = 0.40f + 0.95f * vNorm;     // velocity-scaled upper slap band level
            aux[7] = 1.15f + 0.55f * vNorm;     // velocity-scaled drive
            env[0] = 1.0f;                      // warm palm room tail
            mul[0] = dm((0.068f + 0.024f * vNorm) * (1.0f + 0.2f * tone));
            const float c = 1040.0f * (0.80f + 0.32f * vNorm) * ratio * std::exp2(0.22f * edge + 0.2f * tone);
            f1.set(c, 1.30f, rate);
            f2.set(c * 1.04f, 1.30f, rate);
            f3.set(std::min(2200.0f * (0.78f + 0.36f * vNorm) * ratio, rate * 0.36f), 1.05f, rate);
            f4.set(std::min(2320.0f * (0.78f + 0.36f * vNorm) * ratio, rate * 0.36f), 1.05f, rate);
            const float lpHz = std::min((3600.0f + 6200.0f * vNorm) * bright, rate * 0.38f);
            f5.set(lpHz, 0.65f, rate);
            f6.set(lpHz, 0.65f, rate);
            gain = 0.67f; // balanced studio clap beside snare, centered with natural hand spread
            pan = 0.08f;
            roomSend = 0.64f;
            break;
        }
        case Hat:
        case Open:
        case Shaker: {
            // 14" B20 Bronze Hi-Hats: Closed (Hat), Pedal Chick (Shaker), Open (Open).
            kind = CymbalBronze;
            const bool isOpen = s.pad == Open;
            const bool isPedal = s.pad == Shaker;
            const float loosen = std::max(0.0f, edge);
            const float baseTau = isOpen  ? (0.22f + 0.06f * vNorm + 0.14f * loosen)
                                  : isPedal ? (0.028f + 0.015f * vNorm)
                                            : (0.024f + 0.015f * vNorm + 0.032f * loosen);
            // 10 authentic inharmonic B20 bronze plate modes (2.4 kHz .. 12.2 kHz).
            static const float r10[10] = {1.0f, 1.273f, 1.541f, 1.819f, 2.117f,
                                          2.431f, 2.789f, 3.163f, 3.571f, 3.987f};
            const float baseHz = (isPedal ? 2350.0f : 2820.0f) * ratio * std::exp2(0.18f * tone);
            for (int q = 0; q < 10; ++q) {
                const float detune = 1.0f + 0.016f * rng.bipolar();
                // Upper bronze modes ignite strongly with velocity (pp dark bronze -> ff crisp shimmer).
                const float vMode = q < 3 ? (0.85f + 0.25f * vNorm) : (0.22f + 1.05f * vNorm);
                const float a = (isOpen ? 0.36f : 0.32f) * vMode / (1.0f + 0.16f * float(q));
                const float tau = baseTau * (1.05f - 0.06f * float(q)) * decayScale * microDecay;
                addMode(baseHz * r10[q] * detune, a, tau, isOpen ? 0.003f * float(q & 3) : 0.0f);
            }
            env[0] = 1.0f; // bronze air wash
            mul[0] = dm(baseTau * (isOpen ? 1.15f : 0.95f));
            env[1] = 1.0f; // woody stick-tip click / pedal air compression
            mul[1] = decayCoeff(isPedal ? 0.0045f : 0.0019f, rate);
            f1.set(std::min((isPedal ? 4800.0f : 5800.0f) * (0.82f + 0.28f * vNorm) * std::exp2(0.2f * tone),
                            rate * 0.38f),
                   0.7f, rate);
            const float lpHz = std::min((isOpen ? (5200.0f + 7800.0f * vNorm) : (4600.0f + 7600.0f * vNorm)) * bright,
                                        rate * 0.39f);
            f2.set(lpHz, 0.68f, rate);
            f3.set((isPedal ? 1850.0f : 2750.0f) * (0.85f + 0.28f * vNorm) * ratio, 1.35f, rate);
            f4.set(std::min((6400.0f + 3600.0f * vNorm) * bright, rate * 0.37f), 1.25f, rate);
            aux[0] = (isOpen ? 0.45f : isPedal ? 0.38f : 0.36f) + (isOpen ? 0.62f : 0.56f) * vNorm;
            aux[1] = (isPedal ? 0.55f : 0.55f) + 0.85f * vNorm;
            aux[2] = isPedal ? 0.0022f * rate : 0.00045f * rate;
            aux[3] = 0.0f;
            gain = isOpen ? 0.22f : isPedal ? 0.26f : 0.27f;
            pan = 0.36f + 0.06f * (s.sx - 0.5f);
            roomSend = isOpen ? 0.40f : 0.32f;
            break;
        }
        case Rim: {
            // Crisp woody maple-shell sidestick; far edge morphs into acoustic rimshot.
            kind = ModalDrum;
            const float rimshot = clampf((edge - 0.25f) / 0.75f, 0.0f, 1.0f);
            const float f0 = 465.0f * ratio * microPitch;
            addMode(f0, 0.90f * microBody, 0.025f * decayScale);
            addMode(f0 * 2.52f, (0.32f + 0.62f * vNorm) * bright, 0.016f * decayScale);
            addMode(f0 * 4.62f, (0.16f + 0.54f * vNorm) * bright, 0.011f * decayScale);
            addMode(f0 * 7.35f, (0.08f + 0.36f * vNorm) * bright, 0.007f * decayScale);
            if (rimshot > 0.05f) {
                addBent(205.0f * ratio, 0.42f * rimshot, 0.032f * decayScale, 0.22f, 0.007f);
                addMode(1620.0f * ratio, 0.40f * rimshot * vHi, 0.022f * decayScale);
            }
            env[0] = 1.0f; // hardwood click
            mul[0] = decayCoeff(0.0018f, rate);
            env[1] = rimshot > 0.05f ? 1.0f : 0.0f;
            mul[1] = dm(0.042f);
            f1.set(2750.0f * (0.78f + 0.36f * vNorm) * ratio * std::exp2(0.25f * tone), 1.3f, rate);
            f2.set(4400.0f * ratio, 0.9f, rate);
            f3.set(std::min((2800.0f + 7400.0f * vNorm) * bright, rate * 0.38f), 0.65f, rate);
            aux[0] = (0.45f + 1.35f * vNorm);
            aux[1] = 0.55f * rimshot * vHi;
            aux[2] = 0.0f;
            drive = 1.15f + 0.45f * vNorm;
            driveNorm = 1.0f / fastTanh(drive);
            attackRamp = 0.00025f * rate;
            gain = 0.30f;
            pan = -0.14f + 0.06f * (s.sx - 0.5f);
            roomSend = 0.44f;
            break;
        }
        case TomLo:
        case TomMid:
        case TomHi: {
            // Warm damped maple shells (16" floor, 12" mid, 10" high) — key-aware
            // monotonic pitches across all 12 roots, realistic pitch drop, stereo pan.
            kind = ModalDrum;
            const bool lo = s.pad == TomLo, mid = s.pad == TomMid;
            const float f0 = (lo ? s.tomLoHz : mid ? s.tomMidHz : s.tomHiHz) * microPitch;
            const float bodyTau = (lo ? 0.23f : mid ? 0.18f : 0.145f) * decayScale * microDecay;
            const float dropAmt = (lo ? 0.30f : mid ? 0.28f : 0.25f) * (0.78f + 0.42f * vNorm);
            const float dropTau = lo ? 0.032f : mid ? 0.025f : 0.019f;
            // Circular membrane modes (0,1), (1,1), (2,1), (0,2), upper modes scale with vel!
            addBent(f0, 1.0f, bodyTau, dropAmt, dropTau);
            addBent(f0 * 1.56f, (0.22f + 0.40f * vNorm) * microBody * std::exp2(0.2f * tone),
                    bodyTau * 0.48f, dropAmt * 0.6f, dropTau);
            addMode(f0 * 2.09f, (0.10f + 0.32f * vNorm) * bright, bodyTau * 0.30f);
            addMode(f0 * 2.46f, (0.05f + 0.22f * vNorm) * bright, bodyTau * 0.22f);
            // Soft coated-head stick thud + velocity-driven tip attack.
            env[0] = 1.0f;
            mul[0] = decayCoeff(0.008f, rate);
            env[1] = 1.0f;
            mul[1] = decayCoeff(0.0026f, rate);
            f1.set((lo ? 660.0f : mid ? 900.0f : 1160.0f) * (0.82f + 0.30f * vNorm) * std::exp2(0.2f * tone),
                   0.9f, rate);
            f2.set(std::min(2850.0f * (0.78f + 0.36f * vNorm) * std::exp2(0.25f * tone), rate * 0.35f),
                   1.15f, rate);
            f3.set(std::min((2200.0f + 6400.0f * vNorm) * bright, rate * 0.38f), 0.65f, rate);
            aux[0] = (0.35f + 0.78f * vNorm);
            aux[1] = (0.22f + 1.05f * vNorm) * bright;
            aux[2] = 0.0f;
            drive = 1.15f + 0.50f * vNorm;
            driveNorm = 1.0f / fastTanh(drive);
            attackRamp = 0.00065f * rate;
            gain = lo ? 0.36f : mid ? 0.33f : 0.30f;
            pan = lo ? -0.40f : mid ? -0.04f : 0.38f;
            roomSend = 0.42f;
            break;
        }
        case Perc: {
            // Studio wooden tambourine with brass jingles (semitone-tunable via ratio!).
            kind = Tambourine;
            // Wooden frame knock (stays warm at pp while brass jingles splash at ff).
            addMode(395.0f * ratio * microPitch, 0.72f, 0.018f * decayScale);
            addMode(940.0f * ratio * microPitch, 0.38f, 0.012f * decayScale);
            // 5 brass jingle pairs (10 modes), strongly velocity-scaled.
            for (int b = 0; b < 5; ++b) {
                const float jf = (3900.0f + 1350.0f * float(b) + 320.0f * rng.unit()) * ratio * std::exp2(0.18f * tone);
                const float vJingle = 0.20f + 1.05f * vNorm;
                addMode(jf, 0.44f * vJingle, (0.070f + 0.028f * rng.unit()) * decayScale);
                addMode(jf * 1.46f, 0.28f * vJingle, 0.048f * decayScale);
            }
            env[0] = 1.0f; // jingle air shimmer
            mul[0] = dm((0.068f + 0.036f * vNorm) * (1.0f + 0.2f * tone));
            env[1] = 1.0f; // frame hand impact
            mul[1] = decayCoeff(0.0032f, rate);
            aux[0] = 0.0f;
            aux[1] = (0.007f + 0.004f * std::max(0.0f, edge)) * rate;
            aux[2] = 0.25f + 0.75f * vNorm; // shimmer level
            countA = 4 + (edge > 0.25f ? 3 : 0);
            f1.set(5200.0f, 0.7f, rate);
            f2.set(std::min((4600.0f + 8200.0f * vNorm) * bright, rate * 0.38f), 0.65f, rate);
            f3.set(1650.0f * ratio, 1.0f, rate);
            gain = 0.22f;
            pan = -0.34f + 0.10f * (s.sx - 0.5f);
            roomSend = 0.32f;
            break;
        }
        case Crash: {
            // 18" Thin Dark B20 Bronze Crash: dense stereo inharmonic cluster that
            // blooms dramatically in upper bronze harmonics & wash LPF with velocity!
            kind = CymbalBronze;
            stereo = true;
            static const float r12[12] = {1.0f, 1.29f, 1.61f, 1.97f, 2.38f, 2.89f,
                                          3.47f, 4.19f, 5.03f, 6.11f, 7.39f, 8.93f};
            const float baseHz = 460.0f * ratio * std::exp2(0.18f * tone);
            const float washTau = (0.58f + 0.18f * vNorm) * decayScale * microDecay;
            for (int q = 0; q < 12; ++q) {
                const float detune = 1.0f + 0.022f * rng.bipolar();
                const float vMode = q < 3 ? (0.95f - 0.15f * vNorm) : (0.18f + 1.05f * vNorm);
                const float a = 0.35f * vMode / (1.0f + 0.14f * float(q));
                const float tau = washTau * (1.02f - 0.065f * float(q));
                const float bloom = q > 3 ? (0.004f + 0.003f * float(q - 3)) : 0.0f;
                addMode(baseHz * r12[q] * detune, a, tau, bloom);
            }
            env[0] = 1.0f; // stereo bronze wash
            mul[0] = dm(washTau);
            env[1] = 1.0f; // wooden stick shoulder strike
            mul[1] = decayCoeff(0.0045f, rate);
            env[2] = 1.0f; // brightness LPF sweep envelope
            mul[2] = dm(0.38f);
            const float washBright = (0.42f + 0.68f * vNorm) * bright;
            f1.set(2600.0f, 0.7f, rate);
            f2.set(std::min(12200.0f * washBright, rate * 0.38f), 0.65f, rate);
            f3.set(1750.0f * (0.85f + 0.25f * vNorm) * ratio, 1.0f, rate);
            f4.set(2600.0f, 0.7f, rate);
            f5.set(std::min(12200.0f * washBright, rate * 0.38f), 0.65f, rate);
            aux[0] = 0.42f + 0.72f * vNorm; // wash swells with velocity
            aux[1] = 0.45f + 0.45f * vNorm;
            aux[2] = 0.002f * rate;
            aux[3] = 1.0f; // enable LPF closing sweep
            aux[4] = washBright;
            gain = 0.22f;
            pan = -0.36f;
            roomSend = 0.36f;
            break;
        }
        case Ride: {
            // 20" Dry Vintage B20 Bronze Ride: warm wooden stick-tip ping + complex
            // dark bronze bow shimmer + velocity-responsive wash; far edge = bell.
            kind = CymbalBronze;
            const float bellMix = clampf((edge - 0.15f) / 0.85f, 0.0f, 1.0f);
            static const float r10[10] = {1.0f, 1.37f, 1.79f, 2.26f, 2.78f,
                                          3.41f, 4.18f, 5.09f, 6.17f, 7.45f};
            const float baseHz = (680.0f - 120.0f * bellMix) * ratio * std::exp2(0.18f * tone);
            const float ringTau = (0.56f + 0.28f * bellMix) * decayScale * microDecay;
            for (int q = 0; q < 9; ++q) {
                const float wander = 1.0f + 0.018f * rng.bipolar();
                const float bellShape = q < 3 ? (1.0f + 0.95f * bellMix) : (1.0f - 0.40f * bellMix);
                const float vMode = q < 3 ? 0.95f : (0.25f + 0.95f * vNorm);
                const float a = 0.34f * bellShape * vMode / (1.0f + 0.28f * float(q));
                const float modeTau = ringTau * std::max(0.16f, 1.0f - 0.11f * float(q));
                addMode(baseHz * r10[q] * wander, a, modeTau);
            }
            // Dedicated fast-decaying wooden stick-tip on bronze ping mode (~3.4 kHz).
            addMode(3420.0f * ratio * microPitch, (0.30f + 0.85f * vNorm), 0.012f * decayScale);
            env[0] = 1.0f; // dark bronze bow wash
            mul[0] = dm(0.42f * (1.0f - 0.3f * bellMix));
            env[1] = 1.0f; // warm wooden stick-tip ping!
            mul[1] = decayCoeff(0.0032f, rate);
            f1.set(4200.0f, 0.7f, rate);
            f2.set(std::min((4400.0f + 7400.0f * vNorm) * bright, rate * 0.38f), 0.65f, rate);
            f3.set(3450.0f * (0.85f + 0.28f * vNorm) * ratio * std::exp2(0.2f * tone), 1.85f, rate);
            f4.set(std::min((5000.0f + 3200.0f * vNorm) * bright, rate * 0.37f), 1.1f, rate);
            aux[0] = (0.25f + 0.42f * vNorm) * (1.0f - 0.45f * bellMix);
            aux[1] = 0.85f + 1.95f * vNorm;
            aux[2] = 0.00035f * rate;
            aux[3] = 0.0f;
            gain = 0.20f;
            pan = 0.38f + 0.06f * (s.sx - 0.5f);
            roomSend = 0.32f;
            break;
        }
        case Bell: {
            // Dedicated 20" Ride Cymbal Bell (~650-840 Hz across all 12 keys).
            kind = CymbalBronze;
            static const float r7[7] = {1.0f, 1.005f, 1.52f, 2.27f, 2.95f, 4.19f, 5.48f};
            static const float a7[7] = {0.72f, 0.36f, 0.44f, 0.34f, 0.24f, 0.16f, 0.10f};
            const float f0 = s.bellHz * microPitch;
            const float ringTau = (0.72f + 0.22f * std::max(0.0f, edge)) * decayScale * microDecay;
            for (int q = 0; q < 7; ++q) {
                const float vMode = q < 2 ? 1.0f : (0.25f + 0.95f * vNorm);
                addMode(f0 * r7[q], a7[q] * vMode * (q > 3 ? bright : 1.0f), ringTau * (1.0f - 0.10f * float(q)));
            }
            env[0] = 1.0f;
            mul[0] = dm(0.36f);
            env[1] = 1.0f;
            mul[1] = decayCoeff(0.0022f, rate);
            f1.set(4600.0f, 0.7f, rate);
            f2.set(std::min((4200.0f + 8000.0f * vNorm) * bright, rate * 0.38f), 0.65f, rate);
            f3.set(3950.0f * (0.85f + 0.28f * vNorm) * std::exp2(0.2f * tone), 1.6f, rate);
            f4.set(std::min((5400.0f + 3200.0f * vNorm) * bright, rate * 0.37f), 1.1f, rate);
            aux[0] = 0.12f + 0.24f * vNorm;
            aux[1] = 0.45f + 1.25f * vNorm;
            aux[2] = 0.0003f * rate;
            aux[3] = 0.0f;
            gain = 0.19f;
            pan = 0.38f;
            roomSend = 0.30f;
            break;
        }
        case Zap:
        default: {
            // Dry taped studio funk/rock cowbell (~490-640 Hz across all 12 keys).
            kind = ModalDrum;
            const float f0 = s.highBellHz * microPitch;
            static const float r5[5] = {1.0f, 1.486f, 2.19f, 2.93f, 3.89f};
            static const float a5[5] = {0.82f, 0.64f, 0.34f, 0.20f, 0.11f};
            const float ringTau = (0.090f + 0.04f * std::max(0.0f, edge)) * decayScale * microDecay;
            for (int q = 0; q < 5; ++q) {
                const float vMode = q == 0 ? 1.0f : (0.28f + 0.92f * vNorm);
                addMode(f0 * r5[q], a5[q] * vMode * (q > 1 ? bright : 1.0f), ringTau * (1.0f - 0.14f * float(q)));
            }
            env[0] = 1.0f; // hardwood stick-on-steel knock
            mul[0] = decayCoeff(0.0018f, rate);
            f1.set(3250.0f * (0.80f + 0.32f * vNorm) * std::exp2(0.25f * tone), 1.4f, rate);
            f3.set(std::min((2800.0f + 8000.0f * vNorm) * bright, rate * 0.38f), 0.65f, rate);
            aux[0] = 0.35f + 1.15f * vNorm;
            aux[1] = 0.0f;
            aux[2] = 0.0f;
            drive = 1.10f + 0.40f * vNorm;
            driveNorm = 1.0f / fastTanh(drive);
            attackRamp = 0.0003f * rate;
            gain = 0.22f;
            pan = 0.22f + 0.08f * (s.sx - 0.5f);
            roomSend = 0.32f;
            break;
        }
        }
    }

    void startLatin(const HitSpec &s, float vel, float vNorm, float decayScale, float tone, float ratio, float edge,
                    float bright, float microPitch, float microBody, float microDecay, float &pan) {
        auto dm = [&](float sec) { return decayCoeff(sec * decayScale * microDecay, rate); };

        switch (s.pad) {
        case Kick: {
            // Low Conga (Tumba, 12.5" oak barrel):
            // Key-aware skin tone (~165-205 Hz) + Helmholtz oak barrel cavity (~90-110 Hz);
            // < 140 Hz stays mono-safe while upper barrel & slap pan naturally to -0.26!
            kind = ModalDrum;
            splitLowMono = true;
            const float heel = clampf((-edge - 0.15f) / 0.85f, 0.0f, 1.0f);
            const float slap = clampf((vel - 0.72f) / 0.28f, 0.0f, 1.0f) * 0.72f +
                               clampf((edge - 0.35f) / 0.65f, 0.0f, 1.0f) * 0.60f;
            const float sl = clampf(slap, 0.0f, 1.0f);
            const float skinHz = s.kickHz * microPitch;
            const float cavityHz = skinHz * 0.53f;
            const float bodyTau = (0.21f - 0.10f * heel - 0.06f * sl) * decayScale * microDecay;
            addBent(cavityHz, 0.92f + 0.32f * heel - 0.24f * sl, (0.19f - 0.05f * sl) * decayScale, 0.14f, 0.022f);
            addBent(skinHz, (0.95f - 0.45f * heel) * microBody, bodyTau, 0.18f + 0.14f * vNorm, 0.017f);
            addMode(skinHz * 1.56f, (0.16f + 0.32f * vNorm + 0.28f * sl) * bright, bodyTau * 0.48f);
            addMode(skinHz * 2.13f, (0.08f + 0.24f * vNorm + 0.32f * sl) * bright, bodyTau * 0.32f);
            addMode(skinHz * 2.68f, (0.04f + 0.16f * vNorm + 0.24f * sl) * bright, bodyTau * 0.22f);
            env[0] = 1.0f;
            mul[0] = decayCoeff(0.010f, rate);
            env[1] = 1.0f;
            mul[1] = decayCoeff(0.0042f, rate);
            f1.set(360.0f * (0.85f + 0.25f * vNorm) * std::exp2(0.2f * tone), 0.8f, rate);
            f2.set(2250.0f * (0.78f + 0.36f * vNorm) * std::exp2(0.3f * tone), 1.15f, rate);
            f3.set(std::min((2200.0f + 6800.0f * vNorm) * bright, rate * 0.38f), 0.65f, rate);
            aux[0] = (0.55f + 0.45f * heel) * (0.6f + 0.5f * vNorm);
            aux[1] = (0.12f + 0.55f * vNorm + 1.15f * sl) * bright;
            aux[2] = 0.0f;
            drive = 1.18f + 0.42f * vNorm;
            driveNorm = 1.0f / fastTanh(drive);
            attackRamp = 0.00075f * rate;
            gain = 0.47f;
            pan = -0.22f;
            roomSend = 0.24f;
            break;
        }
        case Snare: {
            // Conga / Quinto Open Hand Slap:
            // Cupped palm kills low modes at ff while blazing 1.3-2.6 kHz dry skin-rim
            // crack (linear spectral centroid ~1500-1850 Hz at ff, warm touch at pp!).
            kind = ModalDrum;
            stereo = true; // natural stereo studio-mic crack above 1.5 kHz
            const float f0 = s.thirdHz * ratio * microPitch;
            const float sl = vNorm;
            // Low modes stay warm at pp ghost and drop away sharply as cupped-palm slap engages!
            addBent(f0, 0.30f * (1.0f - 0.80f * sl), 0.034f * decayScale * microDecay, 0.26f, 0.008f);
            addBent(f0 * 1.62f, 0.28f * (1.0f - 0.52f * sl) * microBody, 0.040f * decayScale, 0.22f, 0.008f);
            addMode(f0 * 2.45f, (0.22f + 0.24f * sl) * bright, 0.032f * decayScale);
            // Crisp cupped-palm slap crack & wood-rim modes (1.2-2.9 kHz)!
            addMode(f0 * 4.55f, (0.12f + 0.66f * sl) * bright, 0.028f * decayScale);
            addMode(f0 * 6.40f, (0.06f + 0.58f * sl) * bright, 0.021f * decayScale);
            addMode(f0 * 8.65f, (0.02f + 0.26f * sl) * bright, 0.015f * decayScale);
            addMode(f0 * 11.40f, (0.01f + 0.12f * sl) * bright, 0.010f * decayScale);
            // Explosive dry cupped-palm slap crack (1.5-2.9 kHz).
            env[0] = 1.0f;
            mul[0] = decayCoeff(0.0070f, rate);
            env[1] = 1.0f;
            mul[1] = decayCoeff(0.0042f + 0.0022f * sl, rate);
            f1.set(1650.0f * (0.82f + 0.28f * sl) * ratio * std::exp2(0.25f * tone), 0.85f, rate);
            const float slapHiHz =
                std::min(2750.0f * (0.78f + 0.32f * sl) * ratio * std::exp2(0.28f * tone), rate * 0.36f);
            f2.set(slapHiHz, 0.90f, rate);
            f6.set(slapHiHz, 0.90f, rate);
            const float slapLp = std::min((2600.0f + 5000.0f * sl) * bright, rate * 0.38f);
            f3.set(slapLp, 0.65f, rate);
            f5.set(slapLp, 0.65f, rate);
            aux[0] = (0.45f + 1.35f * sl);
            aux[1] = (0.22f + 1.10f * sl) * bright;
            aux[2] = 0.0f;
            drive = 1.20f + 0.60f * sl;
            driveNorm = 1.0f / fastTanh(drive);
            attackRamp = 0.00025f * rate;
            gain = 0.35f;
            pan = 0.26f + 0.06f * (s.sx - 0.5f);
            roomSend = 0.76f;
            break;
        }
        case Clap: {
            // Resonant Rosewood Clave (~2.38 kHz hollow cylindrical wood knock).
            kind = ModalDrum;
            const float f0 = 2380.0f * ratio * microPitch * std::exp2(0.15f * tone);
            // Hollow cupped-palm cavity beneath the rosewood stick (~1.38 kHz):
            // warmer at pp, tighter at ff so velocity brightens clave cleanly (+20%+).
            addMode(f0 * 0.58f, (0.58f - 0.36f * vNorm) * std::exp2(-0.25f * tone), 0.022f * decayScale);
            // Primary singing rosewood mode (~2.38 kHz).
            addMode(f0, 1.0f, 0.029f * decayScale * microDecay);
            addMode(f0 * 1.007f, 0.38f, 0.025f * decayScale);
            // Upper hardwood dispersion modes scale cleanly with strike velocity.
            addMode(f0 * 1.69f, (0.06f + 0.48f * vNorm) * bright, 0.015f * decayScale);
            addMode(f0 * 2.55f, (0.02f + 0.34f * vNorm) * bright, 0.010f * decayScale);
            env[0] = 1.0f;
            mul[0] = decayCoeff(0.0014f, rate);
            f1.set(std::min(4300.0f * (0.78f + 0.38f * vNorm) * ratio, rate * 0.36f), 1.25f, rate);
            f3.set(std::min((2800.0f + 9400.0f * vNorm) * bright, rate * 0.38f), 0.65f, rate);
            aux[0] = 0.25f + 1.45f * vNorm;
            aux[1] = 0.0f;
            aux[2] = 0.0f;
            drive = 1.08f + 0.32f * vNorm;
            driveNorm = 1.0f / fastTanh(drive);
            attackRamp = 0.00018f * rate;
            gain = 0.24f;
            pan = -0.36f + 0.06f * (s.sx - 0.5f);
            roomSend = 0.72f;
            break;
        }
        case Hat: {
            // Timbale Shell Cáscara: dry hickory stick clicking on shallow brass shell.
            kind = ModalDrum;
            const float f0 = 960.0f * ratio * microPitch * (1.0f + 0.06f * edge);
            addMode(f0, 0.58f, 0.030f * decayScale * microDecay);
            addMode(f0 * 1.64f, (0.48f + 0.38f * vNorm) * microBody, 0.023f * decayScale);
            addMode(f0 * 2.57f, (0.28f + 0.56f * vNorm) * bright, 0.017f * decayScale);
            addMode(f0 * 3.74f, (0.14f + 0.52f * vNorm) * bright, 0.013f * decayScale);
            addMode(f0 * 5.28f, (0.06f + 0.40f * vNorm) * bright, 0.009f * decayScale);
            env[0] = 1.0f; // crisp hickory stick transient
            mul[0] = decayCoeff(0.0016f, rate);
            f1.set(3650.0f * (0.78f + 0.36f * vNorm) * ratio * std::exp2(0.25f * tone), 1.35f, rate);
            f3.set(std::min((3400.0f + 8800.0f * vNorm) * bright, rate * 0.38f), 0.65f, rate);
            aux[0] = 0.55f + 1.35f * vNorm;
            aux[1] = 0.0f;
            aux[2] = 0.0f;
            drive = 1.10f + 0.35f * vNorm;
            driveNorm = 1.0f / fastTanh(drive);
            attackRamp = 0.00018f * rate;
            gain = 0.20f;
            pan = 0.40f + 0.06f * (s.sx - 0.5f);
            roomSend = 0.68f;
            break;
        }
        case Rim: {
            // Mid Conga (Segundo, 11.75"): key-aware open tone (~215-260 Hz),
            // heel-toe near bottom edge, smooth vel brightness + slap bite at ff!
            kind = ModalDrum;
            const float heel = clampf((-edge - 0.2f) / 0.8f, 0.0f, 1.0f);
            const float sl = clampf((vel - 0.72f) / 0.28f + std::max(0.0f, edge - 0.35f), 0.0f, 1.0f);
            const float f0 = s.rootHz * ratio * microPitch;
            const float bodyTau = (0.18f - 0.10f * heel - 0.05f * sl) * decayScale * microDecay;
            addBent(f0 * 0.56f, 0.40f + 0.38f * heel, 0.14f * decayScale, 0.12f, 0.018f);
            addBent(f0, (1.0f - 0.45f * heel) * microBody, bodyTau, 0.18f + 0.15f * vNorm, 0.014f);
            addMode(f0 * 1.58f, (0.18f + 0.34f * vNorm + 0.26f * sl) * bright, bodyTau * 0.46f);
            addMode(f0 * 2.15f, (0.08f + 0.26f * vNorm + 0.28f * sl) * bright, bodyTau * 0.30f);
            addMode(f0 * 2.74f, (0.04f + 0.18f * vNorm + 0.22f * sl) * bright, bodyTau * 0.20f);
            env[0] = 1.0f;
            mul[0] = decayCoeff(0.0085f, rate);
            env[1] = 1.0f;
            mul[1] = decayCoeff(0.0038f, rate);
            f1.set(480.0f * (0.85f + 0.25f * vNorm), 0.85f, rate);
            f2.set(2550.0f * (0.78f + 0.36f * vNorm) * std::exp2(0.3f * tone), 1.15f, rate);
            f3.set(std::min((2200.0f + 7400.0f * vNorm) * bright, rate * 0.38f), 0.65f, rate);
            aux[0] = 0.50f + 0.45f * heel;
            aux[1] = (0.15f + 0.65f * vNorm + 1.15f * sl) * bright;
            aux[2] = 0.0f;
            drive = 1.15f + 0.42f * vNorm;
            driveNorm = 1.0f / fastTanh(drive);
            attackRamp = 0.00055f * rate;
            gain = 0.36f;
            pan = -0.24f + 0.08f * (s.sx - 0.5f);
            roomSend = 0.32f;
            break;
        }
        case Shaker: {
            // Silky Latin Maraca / Shaker (velocity opens seed brightness & air!).
            kind = GrainShaker;
            aux[0] = (0.006f + 0.006f * std::max(0.0f, edge)) * rate;
            aux[1] = 0.022f * rate;
            aux[2] = 0.16f + 0.18f * vNorm; // denser seed impacts at higher vel
            aux[3] = 0.42f * (1.15f - 0.45f * vNorm); // warm gourd at pp, crisper seeds at ff
            aux[4] = 0.0f;
            aux[5] = 0.45f + 0.90f * vNorm; // upper seed band level
            env[0] = 1.0f;
            mul[0] = dm(0.044f * (1.0f + 0.25f * tone));
            env[1] = 1.0f;
            mul[1] = dm(0.036f * (1.0f + 0.2f * tone));
            f1.set(std::min((4200.0f + 2600.0f * vNorm) * ratio * std::exp2(0.25f * tone), rate * 0.38f), 0.9f, rate);
            f2.set(std::min((6800.0f + 3600.0f * vNorm) * ratio * std::exp2(0.2f * tone), rate * 0.38f), 1.05f, rate);
            f3.set(1750.0f * ratio, 1.3f, rate);
            f4.set(std::min((4600.0f + 8400.0f * vNorm) * bright, rate * 0.38f), 0.65f, rate);
            gain = 0.27f;
            pan = 0.38f + 0.08f * (s.sx - 0.5f);
            roomSend = 0.24f;
            break;
        }
        case Open: {
            // Authentic Scraped Wooden Güiro: rhythmic notch-scrape train exciting
            // triple hollow wooden gourd body formants, velocity-responsive brightness!
            kind = GuiroScrape;
            const bool longStroke = vel > 0.55f || edge > 0.1f;
            const float durSec = (longStroke ? (0.145f + 0.055f * vel) : (0.072f + 0.03f * vel)) * decayScale;
            const float ridgeGapSec = (longStroke ? 0.0092f : 0.0072f) * std::exp2(-0.22f * tone);
            aux[0] = ridgeGapSec * rate;
            aux[1] = durSec * rate;
            aux[2] = 0.0f;
            aux[3] = longStroke ? 0.978f : 0.965f;
            aux[4] = 0.40f + 0.95f * vNorm; // upper wood formant scales with vel
            env[0] = 0.0f;
            mul[0] = decayCoeff(0.0019f, rate);
            f1.set(960.0f * ratio * microPitch, 3.2f, rate);
            f2.set(1940.0f * (0.90f + 0.18f * vNorm) * ratio * microPitch * std::exp2(0.18f * tone), 3.6f, rate);
            f3.set(std::min(3420.0f * (0.85f + 0.26f * vNorm) * ratio * std::exp2(0.25f * tone), rate * 0.36f),
                   2.5f, rate);
            f4.set(std::min((3800.0f + 7400.0f * vNorm) * bright, rate * 0.38f), 0.68f, rate);
            gain = 0.39f;
            pan = -0.34f + 0.08f * (s.sx - 0.5f);
            roomSend = 0.30f;
            break;
        }
        case TomLo: {
            // High Conga (Quinto, 11"): key-aware (~270-325 Hz), smooth vel brightness
            // across pp -> mf -> ff + crisp rim slap at high velocity!
            kind = ModalDrum;
            const float sl = clampf((vel - 0.70f) / 0.30f + std::max(0.0f, edge - 0.35f), 0.0f, 1.0f);
            const float f0 = s.tomLoHz * microPitch;
            const float bodyTau = (0.155f - 0.045f * sl) * decayScale * microDecay;
            addBent(f0 * 0.58f, 0.30f, 0.11f * decayScale, 0.10f, 0.015f);
            addBent(f0, 1.0f * microBody, bodyTau, 0.22f + 0.15f * vNorm, 0.012f);
            addMode(f0 * 1.59f, (0.20f + 0.36f * vNorm + 0.28f * sl) * bright, bodyTau * 0.45f);
            addMode(f0 * 2.16f, (0.10f + 0.28f * vNorm + 0.30f * sl) * bright, bodyTau * 0.28f);
            addMode(f0 * 2.79f, (0.04f + 0.20f * vNorm + 0.22f * sl) * bright, bodyTau * 0.18f);
            env[0] = 1.0f;
            mul[0] = decayCoeff(0.006f, rate);
            env[1] = 1.0f;
            mul[1] = decayCoeff(0.0032f, rate);
            f1.set(640.0f * (0.85f + 0.25f * vNorm), 0.9f, rate);
            f2.set(2900.0f * (0.78f + 0.36f * vNorm) * std::exp2(0.3f * tone), 1.15f, rate);
            f3.set(std::min((2400.0f + 7800.0f * vNorm) * bright, rate * 0.38f), 0.65f, rate);
            aux[0] = 0.45f;
            aux[1] = (0.18f + 0.72f * vNorm + 1.25f * sl) * bright;
            aux[2] = 0.0f;
            drive = 1.15f + 0.45f * vNorm;
            driveNorm = 1.0f / fastTanh(drive);
            attackRamp = 0.00045f * rate;
            gain = 0.32f;
            pan = 0.24f;
            roomSend = 0.32f;
            break;
        }
        case TomMid:
        case TomHi: {
            // Bongos: Low Hembra (~330-395 Hz) & High Macho (~435-530 Hz),
            // strictly above Quinto in all 12 keys, snappy pitch glide, full vel brightness!
            kind = ModalDrum;
            const bool macho = s.pad == TomHi;
            const float f0 = (macho ? s.tomHiHz : s.tomMidHz) * microPitch;
            const float bodyTau = (macho ? 0.095f : 0.130f) * decayScale * microDecay;
            const float dropAmt = (macho ? 0.36f : 0.32f) * (0.80f + 0.38f * vNorm);
            const float dropTau = macho ? 0.010f : 0.014f;
            addBent(f0, 1.0f * microBody, bodyTau, dropAmt, dropTau);
            addBent(f0 * 1.62f, (0.22f + 0.46f * vNorm) * bright, bodyTau * 0.48f, dropAmt * 0.55f, dropTau);
            addMode(f0 * 2.24f, (0.10f + 0.38f * vNorm) * bright, bodyTau * 0.32f);
            addMode(f0 * 2.91f, (0.04f + 0.28f * vNorm) * bright, bodyTau * 0.20f);
            env[0] = 1.0f; // snappy fingertip pop
            mul[0] = decayCoeff(0.0028f, rate);
            env[1] = 1.0f; // crisp high edge snap
            mul[1] = decayCoeff(0.0022f, rate);
            f1.set((macho ? 2850.0f : 1950.0f) * (0.80f + 0.32f * vNorm), 1.1f, rate);
            f2.set(std::min(4300.0f * (0.78f + 0.36f * vNorm) * std::exp2(0.25f * tone), rate * 0.36f), 1.1f, rate);
            f3.set(std::min((2600.0f + 8600.0f * vNorm) * bright, rate * 0.38f), 0.65f, rate);
            aux[0] = (0.32f + 0.95f * vNorm);
            aux[1] = (0.14f + 1.10f * vNorm + 0.45f * std::max(0.0f, edge)) * bright;
            aux[2] = 0.0f;
            drive = 1.15f + 0.45f * vNorm;
            driveNorm = 1.0f / fastTanh(drive);
            attackRamp = 0.00032f * rate;
            gain = macho ? 0.29f : 0.31f;
            pan = macho ? 0.22f : -0.18f;
            roomSend = 0.32f;
            break;
        }
        case Perc: {
            // Brassy Steel-Bead Afuchê Cabasa (semitone-tunable via ratio!).
            kind = GrainShaker;
            aux[0] = 0.0020f * rate;
            aux[1] = (0.058f + 0.028f * std::max(0.0f, edge)) * rate;
            aux[2] = 0.28f + 0.26f * vNorm;
            aux[3] = 0.0f;
            aux[4] = 1.0f;
            aux[5] = 0.42f + 0.95f * vNorm;
            addMode(2450.0f * ratio * microPitch, 0.28f, 0.022f * decayScale);
            addMode(4180.0f * ratio * microPitch, (0.16f + 0.30f * vNorm) * bright, 0.020f * decayScale);
            addMode(6340.0f * ratio * microPitch, (0.10f + 0.34f * vNorm) * bright, 0.018f * decayScale);
            addMode(8620.0f * ratio * microPitch, (0.05f + 0.28f * vNorm) * bright, 0.015f * decayScale);
            env[0] = 1.0f;
            mul[0] = dm(0.042f * (1.0f + 0.25f * tone));
            env[1] = 0.65f;
            mul[1] = dm(0.045f * (1.0f + 0.2f * tone));
            f1.set(std::min((5800.0f + 3200.0f * vNorm) * ratio * std::exp2(0.25f * tone), rate * 0.38f), 0.95f, rate);
            f2.set(std::min((8200.0f + 3600.0f * vNorm) * ratio * std::exp2(0.2f * tone), rate * 0.38f), 1.1f, rate);
            f3.set(3200.0f * ratio, 1.0f, rate);
            f4.set(std::min((4800.0f + 8400.0f * vNorm) * bright, rate * 0.38f), 0.65f, rate);
            gain = 0.30f;
            pan = -0.38f + 0.08f * (s.sx - 0.5f);
            roomSend = 0.26f;
            break;
        }
        case Crash:
        case Ride: {
            // Timbales: Low 14" Hembra (~370 Hz) & High 13" Macho (~490 Hz)
            // Bright high-tension head + ringing brass shell + continuous vel brightness + rimshot!
            kind = ModalDrum;
            const bool hi = s.pad == Ride;
            const float rim = clampf((vel - 0.66f) / 0.34f * 0.85f + std::max(0.0f, edge - 0.2f) * 0.7f, 0.0f, 1.0f);
            const float f0 = (hi ? 492.0f : 372.0f) * ratio * microPitch;
            const float ringTau = (hi ? 0.21f : 0.25f) * decayScale * microDecay;
            addBent(f0, 0.92f * microBody, ringTau, 0.14f + 0.10f * vNorm, 0.011f);
            addBent(f0 * 1.59f, (0.28f + 0.34f * vNorm) * bright, ringTau * 0.62f, 0.12f, 0.010f);
            addMode(f0 * 2.14f, (0.16f + 0.32f * vNorm) * bright, ringTau * 0.44f);
            // Shallow brass shell metallic overtones scale smoothly across pp -> mf -> ff!
            addMode(f0 * 2.43f, (0.18f + 0.30f * vNorm + 0.24f * rim) * bright, ringTau * 0.85f);
            addMode(f0 * 3.79f, (0.10f + 0.28f * vNorm + 0.30f * rim) * bright, ringTau * 0.65f);
            addMode(f0 * 5.26f, (0.05f + 0.22f * vNorm + 0.28f * rim) * bright, ringTau * 0.45f);
            if (rim > 0.05f) {
                addMode(1860.0f * ratio, 0.46f * rim, 0.045f * decayScale);
                addMode(3180.0f * ratio, 0.38f * rim * bright, 0.032f * decayScale);
            }
            env[0] = 1.0f;
            mul[0] = decayCoeff(0.0022f, rate);
            env[1] = 1.0f;
            mul[1] = decayCoeff(0.0032f, rate);
            f1.set(3200.0f * (0.80f + 0.32f * vNorm) * ratio, 1.25f, rate);
            f2.set(std::min(5200.0f * (0.80f + 0.32f * vNorm) * ratio * std::exp2(0.25f * tone), rate * 0.36f),
                   1.0f, rate);
            f3.set(std::min((3200.0f + 9000.0f * vNorm) * bright, rate * 0.38f), 0.65f, rate);
            aux[0] = 0.42f + 0.95f * vNorm;
            aux[1] = (0.18f * vNorm + 1.20f * rim) * bright;
            aux[2] = 0.0f;
            drive = 1.15f + 0.30f * vNorm + 0.38f * rim;
            driveNorm = 1.0f / fastTanh(drive);
            attackRamp = 0.00025f * rate;
            gain = hi ? 0.25f : 0.27f;
            pan = hi ? 0.34f : -0.34f;
            roomSend = 0.34f;
            break;
        }
        case Bell:
        case Zap:
        default: {
            // Bright Two-Tone Metallic Agogô Bells (~600-730 Hz Lo, ~830-1000 Hz Hi,
            // ratio ~1.25-1.50x in ALL 12 keys!), full velocity brightness scaling!
            kind = ModalDrum;
            const bool highBell = (s.pad == Zap) || (s.pad == Bell && s.sx > 0.72f);
            const float f0 = (highBell ? s.highBellHz : s.bellHz) * microPitch;
            const float damp = edge < -0.35f ? 0.45f : 1.0f;
            const float ringTau = (highBell ? 0.26f : 0.31f) * damp * decayScale * microDecay;
            static const float r7[7] = {1.0f, 1.0055f, 1.545f, 2.39f, 3.23f, 4.49f, 5.84f};
            static const float a7[7] = {0.88f, 0.44f, 0.46f, 0.38f, 0.28f, 0.18f, 0.10f};
            for (int q = 0; q < 7; ++q) {
                const float vMode = q < 2 ? 1.0f : (0.24f + 0.98f * vNorm);
                addMode(f0 * r7[q], a7[q] * vMode * (q > 2 ? bright : 1.0f), ringTau * (1.0f - 0.11f * float(q)));
            }
            env[0] = 1.0f; // crisp wooden-stick-on-steel ping
            mul[0] = decayCoeff(0.0016f, rate);
            f1.set(std::min((highBell ? 5200.0f : 4400.0f) * (0.80f + 0.32f * vNorm) * std::exp2(0.2f * tone),
                            rate * 0.37f),
                   1.5f, rate);
            f3.set(std::min((3400.0f + 9000.0f * vNorm) * bright, rate * 0.38f), 0.65f, rate);
            aux[0] = 0.38f + 1.15f * vNorm;
            aux[1] = 0.0f;
            aux[2] = 0.0f;
            drive = 1.08f + 0.30f * vNorm;
            driveNorm = 1.0f / fastTanh(drive);
            attackRamp = 0.0002f * rate;
            gain = highBell ? 0.25f : 0.27f;
            pan = highBell ? 0.36f : 0.22f;
            roomSend = 0.32f;
            break;
        }
        }
    }

    void render(float *l, float *r, float *roomL, float *roomR, int n) {
        int from = 0;
        if (delay > 0) {
            if (delay >= n) {
                delay -= n;
                return;
            }
            from = delay;
            delay = 0;
        }
        const float inv = 1.0f / rate;
        float peak = 0.0f;

        for (int i = from; i < n; ++i) {
            float sl = 0.0f, sr = 0.0f;
            switch (kind) {
            case ModalDrum: {
                float body = 0.0f;
                for (int b = 0; b < numBent; ++b)
                    body += bent[b].step(inv);
                for (int q = 0; q < numModes; ++q)
                    body += modes[q].step();

                // Head-coupled snare wire modulation: snare bed vibrates in sympathy
                // with rectified head displacement + initial stick shock.
                float wireMod = 1.0f;
                if (coupleWires) {
                    const float absB = std::fabs(body);
                    headTrack += (absB - headTrack) * (absB > headTrack ? 0.18f : 0.025f);
                    wireMod = 0.52f + 0.96f * std::min(1.0f, headTrack * 2.1f);
                }

                const float n0 = rng.bipolar();
                float nzL = 0.0f, nzR = 0.0f;
                if (aux[0] > 0.0f && env[0] > 1e-6f) {
                    env[0] *= mul[0];
                    const float w = aux[3] > 0.0f ? std::min(1.0f, t / aux[3]) : 1.0f;
                    const float mW = f1.step(n0).band * env[0] * aux[0] * w * wireMod;
                    nzL += mW;
                    nzR += mW;
                }
                if (aux[1] > 0.0f && env[1] > 1e-6f) {
                    env[1] *= mul[1];
                    const float w = aux[3] > 0.0f ? std::min(1.0f, t / aux[3]) : 1.0f;
                    if (stereo) {
                        // Stereo overhead snare-wire spread: shared center + decorrelated L/R sizzle.
                        const float wc = rng2.bipolar();
                        const float wl = 0.28f * wc + 0.94f * rng.bipolar();
                        const float wr = 0.28f * wc + 0.94f * rng2.bipolar();
                        nzL += f2.step(wl).band * env[1] * aux[1] * w * wireMod;
                        nzR += f6.step(wr).band * env[1] * aux[1] * w * wireMod;
                    } else {
                        const float hW = f2.step(rng2.bipolar()).band * env[1] * aux[1] * w * wireMod;
                        nzL += hW;
                        nzR += hW;
                    }
                }
                if (aux[2] > 0.0f && env[2] > 1e-6f) {
                    env[2] *= mul[2];
                    const float cr = f4.step(n0).band * env[2] * aux[2];
                    nzL += cr;
                    nzR += cr;
                }
                float sigL = f3.step(body + nzL).low;
                if (drive > 1.02f)
                    sigL = fastTanh(drive * sigL) * driveNorm;
                if (attackRamp > 0.0f && t < attackRamp)
                    sigL *= t / attackRamp;
                sl = dcL.step(sigL);
                if (stereo) {
                    float sigR = f5.step(body + nzR).low;
                    if (drive > 1.02f)
                        sigR = fastTanh(drive * sigR) * driveNorm;
                    if (attackRamp > 0.0f && t < attackRamp)
                        sigR *= t / attackRamp;
                    sr = dcR.step(sigR);
                }
                break;
            }
            case CymbalBronze: {
                float mL = 0.0f, mR = 0.0f;
                for (int q = 0; q < numModes; ++q) {
                    const float m = modes[q].step();
                    if (stereo) {
                        if (q & 1)
                            mR += m;
                        else
                            mL += m;
                    } else {
                        mL += m;
                    }
                }
                env[0] *= mul[0];
                env[1] *= mul[1];
                const float onset = aux[2] > 0.0f ? std::min(1.0f, t / aux[2]) : 1.0f;
                if (stereo) {
                    env[2] *= mul[2];
                    if (aux[3] > 0.0f && (int(t) & 15) == 0) {
                        const float lpHz = std::min((4200.0f + 8000.0f * env[2]) * aux[4], rate * 0.38f);
                        f2.set(lpHz, 0.65f, rate);
                        f5.set(lpHz, 0.65f, rate);
                    }
                    const float nL = rng.bipolar(), nR = rng2.bipolar();
                    const float washL = f2.step(f1.step(nL).high).low * env[0] * aux[0];
                    const float washR = f5.step(f4.step(nR).high).low * env[0] * aux[0];
                    const float stick = f3.step(0.5f * (nL + nR)).band * env[1] * aux[1];
                    sl = dcL.step((mL * 0.72f + mR * 0.28f + washL + stick) * onset);
                    sr = dcR.step((mR * 0.72f + mL * 0.28f + washR + stick) * onset);
                } else {
                    const float n0 = rng.bipolar();
                    const float wash = f2.step(f1.step(n0).high).low * env[0] * aux[0] +
                                       f4.step(n0).band * env[0] * aux[0] * 0.35f;
                    const float stick = f3.step(n0).band * env[1] * aux[1];
                    sl = dcL.step((mL + wash + stick) * onset);
                }
                break;
            }
            case StudioClap: {
                // Incremental per-hand envelopes (zero std::pow per sample) +
                // shared mono palm core (~65%) blended with stereo hand spread (~35%).
                float burstL = 0.0f, burstR = 0.0f;
                for (int b = 0; b < 5; ++b) {
                    const uint8_t bit = uint8_t(1u << b);
                    if (!(handFired & bit) && t >= aux[b]) {
                        handFired |= bit;
                        handEnv[b] = 1.0f - 0.07f * float(b);
                    }
                    if (handEnv[b] > 1e-5f) {
                        const float w = handEnv[b];
                        handEnv[b] *= aux[5];
                        if (b & 1) {
                            burstL = std::max(burstL, w * 0.78f);
                            burstR = std::max(burstR, w);
                        } else {
                            burstL = std::max(burstL, w);
                            burstR = std::max(burstR, w * 0.78f);
                        }
                    }
                }
                const bool tailOn = t > aux[4];
                if (tailOn)
                    env[0] *= mul[0];
                const float tail = tailOn ? env[0] * 0.42f : 0.0f;
                const float nCore = rng.bipolar();
                const float nL = 0.76f * nCore + 0.52f * rng2.bipolar();
                const float nR = 0.76f * nCore + 0.52f * rng2.bipolar();
                const float pL = f1.step(nL).band * 1.60f + f3.step(nL).band * aux[6];
                const float pR = f2.step(nR).band * 1.60f + f4.step(nR).band * aux[6];
                const float drv = aux[7];
                const float dNorm = 0.90f / fastTanh(drv);
                sl = dcL.step(f5.step(fastTanh(drv * pL * (burstL + tail)) * dNorm).low);
                sr = dcR.step(f6.step(fastTanh(drv * pR * (burstR + tail)) * dNorm).low);
                break;
            }
            case GuiroScrape: {
                if (t >= aux[2] && t < aux[1]) {
                    env[0] = 0.82f + 0.18f * rng2.unit();
                    aux[2] += aux[0];
                    aux[0] = std::max(0.0038f * rate, aux[0] * aux[3]);
                }
                env[0] *= mul[0];
                const float u = clampf(t / std::max(aux[1], 1.0f), 0.0f, 1.0f);
                const float arch = t < aux[1] ? (0.28f + 2.9f * u * (1.0f - u)) : 0.25f;
                const float exc = rng.bipolar() * env[0] * arch;
                const float gourd = f1.step(exc).band * 1.20f + f2.step(exc).band * 1.50f +
                                    f3.step(exc).band * (1.10f * aux[4]);
                sl = dcL.step(f4.step(gourd).low * 0.95f);
                break;
            }
            case GrainShaker: {
                const float a0 = t < aux[0] ? (t / aux[0]) * (t / aux[0]) : 1.0f;
                if (t >= aux[0])
                    env[0] *= mul[0];
                float e1 = 0.0f;
                if (t >= aux[1]) {
                    const float since = t - aux[1];
                    const float r1 = std::max(aux[0], 0.002f * rate);
                    if (since >= r1)
                        env[1] *= mul[1];
                    e1 = (since < r1 ? since / r1 : 1.0f) * env[1];
                }
                const float n0 = rng.bipolar();
                const float grain = rng2.unit() < aux[2] ? rng2.bipolar() * 2.4f : 0.0f;
                float sig = f1.step(n0 * 0.65f + grain * 0.55f).band * a0 * env[0] * 1.45f +
                            f2.step(grain * 0.85f + n0 * 0.35f).band * e1 * (1.20f * aux[5]);
                if (aux[3] > 0.0f)
                    sig += f3.step(n0).band * a0 * env[0] * aux[3];
                if (aux[4] > 0.0f) {
                    float m = 0.0f;
                    for (int q = 0; q < numModes; ++q)
                        m += modes[q].step();
                    sig += m * (0.45f + 0.55f * a0);
                }
                sl = dcL.step(f4.step(sig).low);
                break;
            }
            case Tambourine: {
                if (countA > 0 && t >= aux[0]) {
                    const float lvl = 0.65f + 0.35f * rng2.unit();
                    const int j = (countB++) % 5;
                    const int idx = 2 + 2 * j;
                    if (idx + 1 < numModes) {
                        modes[idx].env = std::max(modes[idx].env, lvl);
                        modes[idx + 1].env = std::max(modes[idx + 1].env, lvl);
                    }
                    env[0] = std::max(env[0], 0.55f * lvl);
                    --countA;
                    aux[0] += aux[1] * (0.75f + 0.5f * rng2.unit());
                }
                float m = 0.0f;
                for (int q = 0; q < numModes; ++q)
                    m += modes[q].step();
                env[0] *= mul[0];
                env[1] *= mul[1];
                const float n0 = rng.bipolar();
                const float shimmer = f2.step(f1.step(n0).high).low * env[0] * (0.72f * aux[2]);
                const float knock = f3.step(n0).band * env[1] * 0.75f;
                sl = dcL.step(m * 0.54f + shimmer + knock);
                break;
            }
            }

            fade *= fadeMul;
            const float g = gain * fade;
            sl *= g;
            sr = stereo ? sr * g : sl;

            float outL, outR;
            if (splitLowMono && !stereo) {
                // Zero-overshoot M/S Side-only HPF (180 Hz): leaves Mid completely
                // untouched (zero phase dispersion / Gibbs spike!) while removing
                // low-end stereo side energy so <150 Hz stays >0.99 mono-compatible.
                const float rawL = sl * gl * 1.4142f;
                const float rawR = sr * gr * 1.4142f;
                const float mid = 0.5f * (rawL + rawR);
                float side = 0.5f * (rawL - rawR);
                side -= sideLp.step(side);
                outL = mid + side;
                outR = mid - side;
            } else {
                outL = sl * gl * 1.4142f;
                outR = sr * gr * 1.4142f;
            }
            l[i] += outL;
            r[i] += outR;
            roomL[i] += outL * roomSend;
            roomR[i] += outR * roomSend;

            peak = std::max({peak, std::fabs(outL), std::fabs(outR)});
            t += 1.0f;
        }
        level = std::max(level * 0.80f, peak);
        if (fade < 1e-3f || (t > 0.04f * rate && level < 1e-4f))
            active = false;
    }
};

// Complete polyphonic acoustic percussion ensemble for both Indie and Latin kits,
// sharing a cohesive StudioRoom configured for the active kit.
class Ensemble {
public:
    static constexpr int kVoices = 32;

    void init(float rate) {
        m_rate = rate;
        m_room.init(rate);
        silence();
    }

    void setKit(KitKind kit) {
        if (m_kit != kit) {
            m_kit = kit;
            m_room.configure(kit);
        }
    }

    void strike(const HitSpec &s, int delaySamples) {
        setKit(s.kit);
        // Indie closed hat (Hat) and foot pedal hat (Shaker) choke open hat (Open)!
        if (s.kit == IndieKit && (s.pad == Hat || s.pad == Shaker)) {
            for (auto &v : m_voices)
                if (v.active && v.kit == IndieKit && v.pad == Open)
                    v.release(0.010f);
        }
        const int maxPoly = polyphony(s.kit, s.pad);
        int count = 0;
        Voice *oldest = nullptr;
        for (auto &v : m_voices) {
            if (v.active && v.kit == s.kit && v.pad == s.pad && v.fadeMul >= 1.0f) {
                ++count;
                if (!oldest || v.serial < oldest->serial)
                    oldest = &v;
            }
        }
        if (oldest && count >= maxPoly)
            oldest->release(s.pad == Kick ? 0.005f : 0.009f);

        Voice *slot = nullptr;
        for (auto &v : m_voices) {
            if (!v.active) {
                slot = &v;
                break;
            }
        }
        if (!slot) {
            slot = &m_voices[0];
            for (auto &v : m_voices)
                if (v.level < slot->level)
                    slot = &v;
        }
        slot->start(s, m_rate, delaySamples, ++m_serial);
    }

    void render(float *l, float *r, int n) {
        if (!active())
            return;
        float roomInL[256] = {}, roomInR[256] = {};
        const int chunk = std::min(n, 256);
        int pos = 0;
        while (pos < n) {
            const int m = std::min(chunk, n - pos);
            std::fill(roomInL, roomInL + m, 0.0f);
            std::fill(roomInR, roomInR + m, 0.0f);
            for (auto &v : m_voices)
                if (v.active)
                    v.render(l + pos, r + pos, roomInL, roomInR, m);
            m_room.processBlock(roomInL, roomInR, l + pos, r + pos, m);
            pos += m;
        }
    }

    int voices() const {
        int c = 0;
        for (const auto &v : m_voices)
            c += v.active ? 1 : 0;
        return c;
    }

    bool active() const { return voices() > 0 || m_room.awake; }

    void silence() {
        for (auto &v : m_voices)
            v.active = false;
        m_room.clear();
    }

    void mute(float seconds) {
        for (auto &v : m_voices)
            if (v.active)
                v.release(seconds);
    }

private:
    static int polyphony(KitKind kit, int pad) {
        if (pad == Kick)
            return 1;
        if (kit == IndieKit && (pad == Hat || pad == Open || pad == Shaker))
            return 1;
        if (kit == IndieKit && (pad == Crash || pad == Ride))
            return 3;
        return 2;
    }

    float m_rate = 48000.0f;
    KitKind m_kit = IndieKit;
    uint32_t m_serial = 0;
    Voice m_voices[kVoices];
    StudioRoom m_room;
};

// Warm vintage flatwound muted bass (Indie) and acoustic salsa tumbao bass
// (Latin), with velocity-driven harmonic bloom & pre-saturation drive, mono-safe
// low end, zero DC offset, and natural woody finger-pluck transients.
template <typename EnvFn>
inline void renderAcousticBass(KitKind kit, float hz, float vel, float decayEdit, float toneEdit,
                               float trim, float rate, int from, int n, float *l, float *r,
                               float &phase, float &env, float &bright, float &thump,
                               bool &attacking, bool &held, bool &active, float &level,
                               Svf &thumpBp, Rng &rng, EnvFn &&stepEnv) {
    const bool indie = kit == IndieKit;
    const float vNorm = clampf((vel - 0.10f) / 0.90f, 0.0f, 1.0f);
    const float decayScale = std::exp2(clampf(decayEdit, -3.0f, 3.0f));
    const float sustain = decayCoeff((indie ? 0.36f : 0.38f) * decayScale, rate);
    const float release = decayCoeff(indie ? 0.09f : 0.14f, rate);
    const float brightMul = decayCoeff(indie ? 0.060f : 0.090f, rate);
    const float thumpMul = decayCoeff(0.010f, rate);
    const float attack = 1.0f - decayCoeff(0.0014f, rate);
    const float tone = std::exp2(clampf(toneEdit, -1.0f, 1.0f));
    // Velocity scales harmonic richness, pluck brightness, and pre-clip drive!
    const float vHarm = 0.22f + 1.08f * vNorm;
    const float vPluck = 0.25f + 1.15f * vNorm;
    const float preDrive = (indie ? 0.78f : 0.72f) + (indie ? 1.22f : 1.05f) * vNorm;
    const float driveNorm = 1.0f / fastTanh(preDrive);
    const float baseGain = indie ? 0.63f : 0.66f; // sits cleanly alongside kick / tumba
    const float inc = hz / rate;
    float peak = 0.0f;

    for (int i = from; i < n; ++i) {
        stepEnv(attack, sustain, release);
        bright *= brightMul;
        thump *= thumpMul;
        phase += inc;
        phase -= std::floor(phase);
        const float s1 = std::sin(kTwoPi * phase), c1 = std::cos(kTwoPi * phase);
        const float s2 = 2.0f * s1 * c1, c2 = 1.0f - 2.0f * s1 * s1;
        const float s3 = s1 * (3.0f - 4.0f * s1 * s1), s4 = 2.0f * s2 * c2;
        const float b = std::min(1.35f, (indie ? (0.24f + 0.76f * bright) : (0.30f + 0.70f * bright)) * vHarm * tone);
        const float body = indie
                               ? (s1 + b * (0.40f * s2 + 0.18f * s3 + 0.07f * s4))
                               : (s1 + b * (0.38f * s2 + 0.20f * s3 + 0.08f * s4));
        const float finger = thumpBp.step(rng.bipolar()).band * thump * (indie ? 1.15f : 1.35f) * vPluck;
        const float shaped = fastTanh(preDrive * body * env) * driveNorm;
        const float y = (shaped + finger) * vel * baseGain * trim;
        l[i] += y;
        r[i] += y;
        peak = std::max(peak, std::fabs(y));
    }
    level = std::max(level * 0.8f, peak);
    if (!held && !attacking && env < 1e-4f)
        active = false;
}

} // namespace tf::livedrums
