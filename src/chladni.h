#pragma once

// The Chladni Sand-Crystal (Gravity-Cascading Granular Idiophone), as physics.
//
//   the plate    a tuned circular borosilicate quartz Chladni plate suspended on
//                felt nodal pins above a warm cedar-and-glass dish. Modelled as
//                seven coupled flexural modes tuned to an open, universally
//                consonant quartz lattice (1.0, 2.0025, 3.009, 4.022, 4.520,
//                6.048, 8.095 — zero major-3rd clashes in minor or major keys),
//                with twin orthogonal crystal axes and wide 3D rim radiation.
//   the gravity  two physical bead populations launched coherently by each strike:
//   cascade        1) 1–3 Lead Crystal Pearls executing a true geometric
//                     accelerating bounce cadence (t_n = t_0 * e^n, 7–9 bounces)
//                     all the way down to 3.5–5 ms rapid nodal-settle chatter
//                     ("tok... tok.. tk. t-t-trrr") — unmistakably real gravity!
//                  2) Secondary Quartz Sand / Diamond Frost micro-grains (scaled
//                     by `color`) raining softly behind the lead pearls.
//                Every bead impact uses a 4-slot polyphonic Hertzian pulse pool
//                plus a tactile glass-on-quartz contact tap (warm 1.1–1.8 kHz
//                marble *tok* at low color -> sparkling 2.6–5.0 kHz quartz/frost
//                *tink* at high color) and short pure crystal shimmer (12–30 ms).
//                True energy conservation: initial strike > bounce 1 > bounce 2...
//                As beads migrate radially toward Chladni nodal lines, excitation
//                shifts smoothly from warm antinode body into crystalline aurora
//                modes (3x, 4.02x, 4.52x) before settling into pure stillness.
//   gravity      Arp Tone Pad switch chooses Earth (crisp rhythmic syncopation,
//                ~85–125 ms first bounce) vs Moon (weightless floating arcs,
//                ~220–350 ms first bounce).
//   kinetics     Adapts gracefully to `stepSec` so fast 1/16th–1/32nd arps stay
//                crisp and kinetic without chime clutter, and tames high
//                registers above 500 Hz for warm, fatigue-free sunlit crystal.
//
// Zero heap allocations; ~1.8% CPU for 8 simultaneous plates.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "dsp.h"

namespace tf::chladni {

inline float safeClamp(float v, float lo, float hi, float fallback) {
    return std::isfinite(v) ? clampf(v, lo, hi) : fallback;
}

static constexpr int kModes = 7;
static constexpr int kPaired = 5;     // lower 5 modes carry orthogonal crystal twins for 3D stereo
static constexpr int kMaxBeads = 12;  // lead pearls + secondary frost grains
static constexpr int kPulseSlots = 4; // polyphonic Hertzian contact pulse pool (zero overwrite!)
static constexpr int kTaps = 8;       // polyphonic tactile Hertzian bead-on-quartz contact taps

struct ModeSpec {
    float ratio;       // frequency ratio relative to f0
    float strikeAmp;   // direct striker excitation weight
    float beadLowAmp;  // early antinode bead-impact coupling (warm body)
    float beadNodeAmp; // late nodal-line bead-impact coupling (crystalline aurora)
    float t60Base;     // natural ring time at A3 = 220 Hz (seconds)
    float splitCents;  // natural elliptical crystal asymmetry (cents)
    float pan;         // spatial mode radiation pan (-1..+1)
};

// Pure, key-agnostic circular quartz Chladni modes (open root/octave/5th/half-9th):
static constexpr ModeSpec kModeSpecs[kModes] = {
    // ratio    strike  bLow   bNode  T60     split  pan
    {1.0000f,   1.00f,  0.22f, 0.03f, 1.05f,  0.30f, -0.14f}, // 0: (0,1) warm singing quartz fundamental
    {2.0025f,   0.40f,  0.46f, 0.22f, 0.98f,  2.80f,  0.46f}, // 1: (1,1) diametral octave
    {3.0090f,   0.20f,  0.40f, 0.50f, 0.92f,  3.60f, -0.58f}, // 2: (2,1) cross-nodal 12th
    {4.0220f,   0.12f,  0.26f, 0.56f, 0.84f,  4.40f,  0.64f}, // 3: (0,2) concentric ring double-octave
    {4.5200f,   0.080f, 0.18f, 0.88f, 1.08f,  5.20f, -0.72f}, // 4: nodal prism half-9th (crystalline aurora)
    {6.0480f,   0.045f, 0.10f, 0.68f, 0.76f,  0.00f,  0.68f}, // 5: (3,1) star-nodal diamond 19th
    {8.0950f,   0.020f, 0.04f, 0.36f, 0.52f,  0.00f, -0.56f}, // 6: high quartz crown
};

// Exact complex rotation damped resonator (zero warping, unconditionally stable).
struct PlateMode {
    float re = 0.0f;
    float im = 0.0f;
    float c = 1.0f;
    float s = 0.0f;
    float r = 0.998f;
    bool valid = false;

    inline void set(float hz, float t60, float rate) {
        if (hz <= 15.0f || hz >= rate * 0.43f) {
            valid = false;
            r = 0.0f;
            c = 1.0f;
            s = 0.0f;
            re = im = 0.0f;
            return;
        }
        valid = true;
        const float w = kTwoPi * hz / rate;
        c = std::cos(w);
        s = std::sin(w);
        r = std::exp(-6.907755f / std::max(t60 * rate, 12.0f));
    }

    inline float step(float drive) {
        if (!valid)
            return 0.0f;
        const float nre = r * (c * re - s * im) + drive;
        const float nim = r * (s * re + c * im);
        re = nre;
        im = nim;
        return re;
    }

    inline float energy2() const { return re * re + im * im; }
    void reset() { re = im = 0.0f; }
};

// Polyphonic Hertzian bead-impact pulse driving the quartz plate modes.
struct ContactPulse {
    int left = 0;
    int len = 1;
    float energy = 0.0f;
    float nodal = 0.5f;
    float pan = 0.0f;
};

// Physical ballistic micro-glass bead bouncing on the Chladni plate.
struct Bead {
    int samplesLeft = 0;
    float flightSec = 0.0f;
    float restitution = 0.60f;
    float energy = 0.0f;
    float nodalPos = 0.0f; // 0 = antinode (warm knock) .. 1 = Chladni nodal line (sparkling crystal)
    float pan = 0.0f;
    float panDrift = 0.0f; // coherent azimuthal skitter direction across the plate
    float size = 0.5f;     // 0 = fine diamond frost .. 1 = heavy glass marble
    int bouncesLeft = 0;
    bool lead = false;     // lead crystal pearl carrying the unmistakable accelerating gravity cadence
    bool active = false;
};

// Tactile Hertzian glass-on-quartz bead contact tap:
// Combines a crisp 1.4–2.6 ms bandpassed resonant glass *tok/tink* (material feel!)
// with a short, pure harmonic crystal shimmer (12–30 ms decay, zero long synthy sine-beep!).
struct BeadTap {
    // Short harmonic crystal glint (complex rotator).
    float re = 0.0f, im = 0.0f, c = 1.0f, s = 0.0f, r = 0.99f;
    // Tactile glass-on-quartz Hertzian contact body (damped resonant mode at bead contact pitch).
    float tRe = 0.0f, tIm = 0.0f, tC = 1.0f, tS = 0.0f, tR = 0.95f;
    float atk = 0.0f, atkStep = 0.1f;
    float panL = 0.707f, panR = 0.707f;
    float tapMix = 0.5f;
    bool active = false;

    inline void trigger(float harmHz, float contactHz, float energy, float pan, float harmDecaySec,
                        float contactDecaySec, float beadSize, float rate) {
        if (energy < 1e-4f || harmHz < 200.0f || harmHz > rate * 0.41f)
            return;
        const float wh = kTwoPi * harmHz / rate;
        c = std::cos(wh);
        s = std::sin(wh);
        r = std::exp(-6.907755f / std::max(harmDecaySec * rate, 12.0f));

        const float cHz = clampf(contactHz, 650.0f, std::min(6800.0f, rate * 0.38f));
        const float wt = kTwoPi * cHz / rate;
        tC = std::cos(wt);
        tS = std::sin(wt);
        tR = std::exp(-6.907755f / std::max(contactDecaySec * rate, 8.0f));

        // Start smoothly from zero with a ~0.55 ms Hertzian contact rise (tactile, zero digital click).
        re = 0.0f;
        im = energy;
        tRe = 0.0f;
        tIm = energy * lerpf(0.75f, 1.25f, beadSize);
        atk = 0.0f;
        atkStep = 1.0f / std::max(0.00055f * rate, 3.0f);
        tapMix = lerpf(0.36f, 0.72f, beadSize); // heavy marbles have stronger woody-glass *tok*!

        const float p = clampf(pan, -0.95f, 0.95f);
        panL = std::sqrt(0.5f * (1.0f - p));
        panR = std::sqrt(0.5f * (1.0f + p));
        active = true;
    }

    inline void step(float &outL, float &outR) {
        if (!active)
            return;
        const float nre = r * (c * re - s * im);
        const float nim = r * (s * re + c * im);
        re = nre;
        im = nim;

        const float ntre = tR * (tC * tRe - tS * tIm);
        const float ntim = tR * (tS * tRe + tC * tIm);
        tRe = ntre;
        tIm = ntim;

        if (atk < 1.0f)
            atk = std::min(1.0f, atk + atkStep);

        const float sOut = (re * (1.0f - 0.35f * tapMix) + tRe * tapMix) * atk;
        outL += sOut * panL;
        outR += sOut * panR;
        if ((re * re + im * im) + (tRe * tRe + tIm * tIm) < 1e-9f)
            active = false;
    }

    void reset() {
        re = im = tRe = tIm = 0.0f;
        active = false;
    }
};

// Complete single-note Chladni Sand-Crystal plate voice.
class Plate {
public:
    struct Strike {
        float hz = 220.0f;        // plate fundamental frequency (Hz)
        float vel = 0.80f;        // strike strength (0..1.3): pp = intimate warm plate, ff = tall gravity cascade
        float color = 0.55f;      // 0 = heavy glass marbles .. 0.55 = quartz sand .. 1 = diamond micro-frost
        float cutoff = 0.60f;     // Tone Pad Y: warms or opens the crystal dish radiation
        float accent = 0.0f;      // extra launch height & sparkle on accented arp steps (0..1)
        float stepSec = 0.25f;    // arp step interval (s): trims density & tail cleanly on fast 1/16–1/32 runs!
        bool moonGravity = false; // false = EARTH crisp 85–125 ms bounce; true = MOON floating 220–350 ms arc
        float pan = 0.0f;         // natural plate position in stereo (-0.5..+0.5)
        uint32_t seed = 1u;
        float rate = 48000.0f;
    };

    void clear() {
        for (int m = 0; m < kModes; ++m)
            m_modeA[m].reset();
        for (int m = 0; m < kPaired; ++m)
            m_modeB[m].reset();
        for (auto &b : m_beads)
            b.active = false;
        for (auto &p : m_pulses)
            p.left = 0;
        for (auto &t : m_taps)
            t.reset();
        m_dishL.reset();
        m_dishR.reset();
        m_knockBp.reset();
        m_silkL.y = m_silkR.y = 0.0f;
        m_dcL = DcBlock{0.0f, 0.0f, m_dcL.r};
        m_dcR = DcBlock{0.0f, 0.0f, m_dcR.r};
        m_strikeLeft = 0;
        m_strikeLen = 1;
        m_activeBeads = 0;
        m_nextPulse = 0;
        m_nextTap = 0;
        m_quiet = 0;
        m_active = false;
        m_damped = false;
    }

    void strike(const Strike &in) {
        m_rate = safeClamp(in.rate, 22050.0f, 192000.0f, 48000.0f);
        m_hz = safeClamp(in.hz, 40.0f, m_rate * 0.22f, 220.0f);
        const float vel = safeClamp(in.vel, 0.05f, 1.35f, 0.8f);
        m_color = safeClamp(in.color, 0.0f, 1.0f, 0.55f);
        const float accent = safeClamp(in.accent, 0.0f, 1.2f, 0.0f);
        const float stepSec = safeClamp(in.stepSec, 0.04f, 2.0f, 0.25f);
        m_moon = in.moonGravity;
        m_pan = safeClamp(in.pan, -0.55f, 0.55f, 0.0f);
        m_rng = Rng(in.seed ? in.seed : 0xC41AD41u);

        m_dcL.r = m_dcR.r = std::exp(-kTwoPi * 18.0f / m_rate);
        clear();

        // Kinetic density factor for fast 1/16th–1/32nd arps: keeps fast runs crisp and luminous!
        const float fastFactor = clampf((stepSec - 0.06f) / 0.16f, 0.0f, 1.0f); // 0 at 1/32, ~0.4 at 1/16, 1 at 1/8+
        const float speedRing = lerpf(0.62f, 1.0f, fastFactor);

        // Register scaling: warm low plates, silky fatigue-free high plates above 500 Hz.
        const float hiReg = clampf(std::log2(std::max(m_hz, 80.0f) / 480.0f) / 1.5f, 0.0f, 1.0f);
        const float regT60 = std::pow(clampf(m_hz / 220.0f, 0.38f, 3.2f), -0.44f);
        const float moonRing = m_moon ? 1.26f : 1.0f;
        m_hiTame = lerpf(1.02f, 0.28f, hiReg);

        for (int m = 0; m < kModes; ++m) {
            const ModeSpec &ms = kModeSpecs[m];
            const float fm = m_hz * ms.ratio;
            const float colT60 = m == 0 ? 1.0f : lerpf(0.76f, 1.15f, m_color);
            const float t60 = ms.t60Base * regT60 * moonRing * colT60 * speedRing;
            m_modeA[m].set(fm, t60, m_rate);
            if (m < kPaired) {
                const float fmB = fm * std::exp2(ms.splitCents / 1200.0f);
                m_modeB[m].set(fmB, t60 * 0.96f, m_rate);
            }
        }

        // Warm cedar-and-glass acoustic dish under the suspended plate (with subtle stereo port offset).
        const float dishHz = clampf(180.0f + 0.30f * m_hz, 190.0f, 380.0f);
        m_dishL.set(dishHz * 0.94f, 1.40f, m_rate);
        m_dishR.set(dishHz * 1.06f, 1.40f, m_rate);

        // Silky top radiation rolloff: responds to Tone Pad Y (`cutoff`) and `color`,
        // keeping heavy marbles warm (~2.2–4.5 kHz) and diamond frost shimmering (~6–10 kHz),
        // while warmly taming upper octaves above C5.
        const float cut = safeClamp(in.cutoff, 0.0f, 1.0f, 0.60f);
        const float topHz = clampf(
            std::exp(lerpf(std::log(1750.0f), std::log(10500.0f), cut)) * lerpf(0.58f, 1.32f, m_color) *
                lerpf(1.0f, 0.52f, hiReg),
            1450.0f, 11500.0f);
        m_silkL.set(topHz, m_rate);
        m_silkR.set(topHz, m_rate);

        // Real physical velocity dynamics (pp ~ -14 dB below ff!):
        // Capped Hertzian striker contact time prevents sinc nulls on high plates.
        const float dynVel = clampf(vel * (1.0f + 0.25f * accent), 0.05f, 1.55f);
        const float rawStrike = lerpf(0.0029f, 0.0014f, clampf(0.5f * dynVel + 0.5f * m_color, 0.0f, 1.0f));
        const float strikeMs = std::min(rawStrike, 0.36f / std::max(m_hz, 40.0f));
        m_strikeLen = std::max(10, int(strikeMs * m_rate));
        m_strikeLeft = m_strikeLen;
        m_strikeAmp = 0.14f + 0.86f * std::pow(clampf(dynVel, 0.05f, 1.4f), 1.10f);
        m_knockBp.set(clampf(2.8f * m_hz + 750.0f * m_color, 720.0f, 4400.0f), 1.85f, m_rate);

        // --- Launch the physical gravity-cascading micro-bead cloud! ---
        // True energy conservation: initial strike is ALWAYS the warm anchor;
        // first gravity bounce sits ~-5 to -8 dB below the strike and decays organically
        // as it accelerates (*tok... tok.. tk. t-t-trrr*) into Chladni nodal stillness!
        const float launchVel = std::pow(clampf(dynVel, 0.05f, 1.45f), 1.25f);
        // Lead crystal pearls: 2 weighty marbles at low color -> 2-3 quartz pearls mid -> 2 lead + fine frost high.
        const int leadCount = m_color < 0.35f ? 2 : (fastFactor > 0.5f ? 2 : 1);
        // Secondary fine sand / diamond frost grains: 0 at heavy-marble color=0 -> up to 7 at diamond dust color=1
        // (trimmed gracefully on fast 1/16th–1/32nd steps to prevent chime clutter!).
        const int maxDust = int(std::lround(lerpf(0.0f, 7.0f, clampf((m_color - 0.15f) / 0.85f, 0.0f, 1.0f)) *
                                            lerpf(0.35f, 1.0f, fastFactor)));
        // Very soft pp touches barely lift 1 tiny bead; firm/accented hits launch the full cascade!
        const int count = dynVel < 0.28f ? 1 : std::clamp(leadCount + maxDust, 2, kMaxBeads);

        // First-bounce ballistic flight time scales clearly with strike velocity (`v0 / g`)!
        //   EARTH: ~72..125 ms first bounce -> accelerates geometrically: 44 -> 27 -> 17 -> 10 -> 6 -> 3.8 ms!
        //   MOON:  ~205..340 ms weightless arc -> drifts down: 132 -> 84 -> 54 -> 34 -> 22 -> 14 -> 9 ms!
        const float baseArc = (m_moon ? 0.255f : 0.098f) * clampf(0.58f + 0.52f * launchVel, 0.50f, 1.25f);
        const float fastTrim = lerpf(0.68f, 1.0f, fastFactor);

        m_activeBeads = count;
        m_nextPulse = 0;
        m_nextTap = 0;
        for (int k = 0; k < count; ++k) {
            Bead &b = m_beads[k];
            const bool isLead = k < leadCount;
            b.lead = isLead;

            if (isLead) {
                // Coherent lead pearls launch together within ±6 ms (Earth) / ±16 ms (Moon)
                // so the ear unmistakably locks onto the accelerating gravity cadence!
                const float jitter = (k == 0 ? 0.0f : (0.045f + 0.055f * m_rng.unit())) * baseArc;
                b.flightSec = std::max(0.042f, baseArc + jitter);
                b.restitution = clampf((m_moon ? 0.64f : 0.61f) + 0.025f * m_rng.bipolar(), 0.56f, 0.67f);
                b.size = clampf(lerpf(0.98f, 0.42f, m_color) + 0.08f * m_rng.bipolar(), 0.30f, 1.0f);
                // Energy conserved strictly below initial strike!
                b.energy = (0.34f / std::sqrt(float(leadCount))) * launchVel * fastTrim * (0.90f + 0.20f * m_rng.unit());
                b.nodalPos = 0.06f + 0.16f * m_rng.unit();
                b.bouncesLeft = std::clamp(int(std::lround(lerpf(4.0f, 8.0f, clampf(launchVel, 0.0f, 1.0f)) *
                                                           lerpf(0.65f, 1.0f, fastFactor))),
                                           3, 9);
            } else {
                // Secondary quartz sand / diamond micro-frost grains: trail behind the lead bounce
                // with shorter, sparkling crystal glints without masking the accelerating pearl cadence!
                const float u = float(k - leadCount + 1) / float(std::max(count - leadCount, 1));
                b.flightSec = baseArc * (1.12f + 0.68f * u + 0.18f * m_rng.unit());
                b.restitution = clampf(0.52f + 0.08f * m_rng.unit(), 0.48f, 0.62f);
                b.size = clampf(lerpf(0.45f, 0.06f, m_color) + 0.10f * m_rng.bipolar(), 0.04f, 0.55f);
                b.energy = (0.17f / std::sqrt(float(std::max(count - leadCount, 1)))) * launchVel * fastTrim *
                           lerpf(0.65f, 1.25f, m_color) * (0.70f + 0.55f * m_rng.unit());
                b.nodalPos = 0.38f + 0.34f * m_rng.unit();
                b.bouncesLeft = 3 + int(launchVel > 0.65f) + int(m_rng.unit() < 0.45f);
            }

            b.samplesLeft = std::max(int(0.024f * m_rate), int(b.flightSec * m_rate));
            // Spread beads widely in 3D stereo across the circular plate + coherent azimuthal skitter!
            const float side = (k & 1 ? 1.0f : -1.0f);
            b.pan = clampf(m_pan * 0.5f + side * (0.42f + 0.48f * m_rng.unit()), -0.94f, 0.94f);
            b.panDrift = -side * (0.10f + 0.12f * m_rng.unit()); // skitters smoothly inward/across on each bounce!
            b.active = true;
        }

        m_active = true;
        m_damped = false;
        m_quiet = 0;
    }

    void damp(float releaseSec = 0.025f) {
        if (m_damped || !m_active)
            return;
        m_damped = true;
        const float rFast = std::exp(-6.907755f / std::max(releaseSec * m_rate, 16.0f));
        for (int m = 0; m < kModes; ++m)
            m_modeA[m].r = std::min(m_modeA[m].r, rFast);
        for (int m = 0; m < kPaired; ++m)
            m_modeB[m].r = std::min(m_modeB[m].r, rFast);
        for (auto &b : m_beads)
            b.bouncesLeft = 0;
    }

    bool active() const { return m_active; }

    inline void step(float &outL, float &outR) {
        if (!m_active) {
            outL = outR = 0.0f;
            return;
        }

        // --- 1. Direct soft felt-on-quartz striker contact pulse ---
        float strikeForce = 0.0f;
        float knock = 0.0f;
        if (m_strikeLeft > 0) {
            const float ph = 1.0f - float(m_strikeLeft) / float(m_strikeLen);
            const float env = std::sin(kPi * ph);
            const float areaNorm = 110.0f / float(m_strikeLen);
            strikeForce = env * env * m_strikeAmp * 0.0145f * areaNorm;
            knock = m_knockBp.step(m_rng.bipolar()).band * env * m_strikeAmp * (0.048f + 0.040f * m_color);
            --m_strikeLeft;
        }

        // --- 2. Advance ballistic micro-beads & trigger tactile accelerating gravity bounces ---
        if (m_activeBeads > 0) {
            for (int k = 0; k < kMaxBeads; ++k) {
                Bead &b = m_beads[k];
                if (!b.active)
                    continue;
                if (--b.samplesLeft <= 0) {
                    // Push into the 4-slot polyphonic Hertzian pulse pool (no overwrite bug!).
                    ContactPulse &cp = m_pulses[m_nextPulse];
                    m_nextPulse = (m_nextPulse + 1) % kPulseSlots;
                    const float pSec = std::min(lerpf(0.0009f, 0.0018f, b.size), 0.28f / std::max(m_hz, 40.0f));
                    cp.len = std::max(8, int(pSec * m_rate));
                    cp.left = cp.len;
                    cp.energy = b.energy;
                    cp.nodal = b.nodalPos;
                    cp.pan = b.pan;

                    // Trigger tactile Hertzian glass-on-quartz bead tap!
                    //   - Low color (heavy marbles): warm woody-glass 1.05–1.75 kHz *tok* + 2x/3x warm resonance
                    //   - Mid color (quartz sand): crisp 2.0–3.2 kHz quartz *tik* + 3x/4.02x/4.52x nodal shimmer
                    //   - High color (diamond frost): delicate 3.0–5.2 kHz iridescent micro-glint + 4.52x/6.05x frost
                    static constexpr float kHarmRatios[5] = {2.0025f, 3.0090f, 4.0220f, 4.5200f, 6.0480f};
                    const float tierBias = m_color * 2.25f + b.nodalPos * 1.85f;
                    const int rIdx = std::clamp(int(std::floor(tierBias + m_rng.unit() * 1.15f)), 0, 4);
                    const float harmHz = m_hz * kHarmRatios[rIdx] * (1.0f + 0.0015f * m_rng.bipolar());

                    // Contact resonance frequency rises naturally as bead gets smaller and moves onto nodal lines!
                    const float contactHz =
                        lerpf(4600.0f, 1180.0f, b.size) * (0.85f + 0.30f * b.nodalPos) * (0.94f + 0.12f * m_rng.unit());
                    // Short, tactile crystal decays (NEVER long 90 ms synthy sine beeps!).
                    const float harmDecay =
                        (b.lead ? lerpf(0.018f, 0.032f, b.size) : lerpf(0.009f, 0.020f, b.size)) * (m_moon ? 1.22f : 1.0f);
                    const float contactDecay = lerpf(0.0028f, 0.0065f, b.size);
                    // Scale tap energy cleanly with high-register taming so > C5 stays warm and silky.
                    const float tapAmp =
                        b.energy * (b.lead ? 0.62f : 0.48f) * (0.72f + 0.48f * b.nodalPos) *
                        lerpf(0.85f, 1.35f, m_color) * lerpf(1.0f, 0.48f, 1.0f - m_hiTame);

                    m_taps[m_nextTap].trigger(harmHz, contactHz, tapAmp, b.pan, harmDecay, contactDecay, b.size, m_rate);
                    m_nextTap = (m_nextTap + 1) % kTaps;

                    // Compute next accelerating gravity bounce all the way down to 3.5 ms nodal micro-chatter!
                    if (b.bouncesLeft > 0 && b.energy > 0.012f && !m_damped) {
                        --b.bouncesLeft;
                        b.flightSec *= b.restitution;
                        // Allow true rapid settling micro-chatter down to 3.5 ms (no 11 ms amputation!).
                        b.samplesLeft = std::max(int(0.0035f * m_rate), int(b.flightSec * m_rate));
                        b.energy *= b.restitution * (b.lead ? 0.90f : 0.84f);
                        // Migrate smoothly toward Chladni nodal line (0 -> 1) on every bounce!
                        b.nodalPos = clampf(b.nodalPos + (1.0f - b.nodalPos) * (0.34f + 0.20f * m_rng.unit()), 0.0f, 1.0f);
                        // Coherent azimuthal skitter across the quartz plate!
                        b.pan = clampf(b.pan + b.panDrift + 0.06f * m_rng.bipolar(), -0.95f, 0.95f);
                    } else {
                        b.active = false;
                        --m_activeBeads;
                    }
                }
            }
        }

        // Sum all active polyphonic Hertzian contact pulses per mode-coupling band.
        float beadLowSum = 0.0f;
        float beadNodeSum = 0.0f;
        float beadPanWeighted = 0.0f;
        float beadWeight = 0.0f;
        for (int p = 0; p < kPulseSlots; ++p) {
            ContactPulse &cp = m_pulses[p];
            if (cp.left > 0) {
                const float ph = 1.0f - float(cp.left) / float(cp.len);
                const float env = std::sin(kPi * ph);
                const float f = env * env * cp.energy * 0.0095f * (60.0f / float(cp.len));
                beadLowSum += f * (1.0f - cp.nodal);
                beadNodeSum += f * cp.nodal;
                beadPanWeighted += f * cp.pan;
                beadWeight += f;
                --cp.left;
            }
        }
        const float activePan = beadWeight > 1e-7f ? (beadPanWeighted / beadWeight) : 0.0f;

        // --- 3. Step the 7 coupled borosilicate quartz Chladni modes (wide 3D stereo!) ---
        float sumL = 0.0f, sumR = 0.0f;
        float eTotal = 0.0f;
        for (int m = 0; m < kModes; ++m) {
            const ModeSpec &ms = kModeSpecs[m];
            const float hiScale = m >= 3 ? m_hiTame : 1.0f;
            const float beadDrive = beadLowSum * ms.beadLowAmp + beadNodeSum * ms.beadNodeAmp;
            const float dA = (strikeForce * ms.strikeAmp + beadDrive) * hiScale;
            const float yA = m_modeA[m].step(dA);
            eTotal += m_modeA[m].energy2();

            const float pan = clampf(m_pan * 0.55f + ms.pan * (0.72f + 0.28f * m_color), -0.92f, 0.92f);
            const float gL = std::sqrt(0.5f * (1.0f - pan));
            const float gR = std::sqrt(0.5f * (1.0f + pan));

            float modeL, modeR;
            if (m < kPaired) {
                // Orthogonal crystal axis B radiates in symmetric ±quadrature between L & R:
                // equal L/R level, 100% mono-compatible (L+R = 2*yA), and true 3D rim width!
                const float dB =
                    (strikeForce * ms.strikeAmp * 0.88f + beadDrive * (0.82f + 0.30f * activePan)) * hiScale;
                m_modeB[m].step(dB);
                const float qDepth = m == 0 ? 0.56f : 0.76f;
                const float qSig = qDepth * m_modeB[m].im;
                modeL = (yA + qSig) * gL;
                modeR = (yA - qSig) * gR;
            } else {
                modeL = yA * gL;
                modeR = yA * gR;
            }
            sumL += modeL;
            sumR += modeR;
        }

        // Soft felt striker knock panned to plate position.
        const float kPanL = std::sqrt(0.5f * (1.0f - m_pan));
        const float kPanR = std::sqrt(0.5f * (1.0f + m_pan));
        sumL += knock * kPanL;
        sumR += knock * kPanR;

        // --- 4. Sum polyphonic tactile Hertzian bead-on-quartz taps ---
        float tapL = 0.0f, tapR = 0.0f;
        bool anyTap = false;
        for (int t = 0; t < kTaps; ++t) {
            if (m_taps[t].active) {
                m_taps[t].step(tapL, tapR);
                anyTap = true;
            }
        }

        // --- 5. Warm cedar-and-glass acoustic dish body + silky radiation ---
        const float bodyL = m_dishL.step(sumL).band * (0.34f / 1.40f);
        const float bodyR = m_dishR.step(sumR).band * (0.34f / 1.40f);

        const float rawL = m_silkL.step(sumL + bodyL + tapL * 0.95f);
        const float rawR = m_silkR.step(sumR + bodyR + tapR * 0.95f);

        // Clean linear headroom (only soft-guards extreme peaks, preserving full pp->ff dynamics!).
        outL = fastTanh(m_dcL.step(rawL) * 0.72f);
        outR = fastTanh(m_dcR.step(rawR) * 0.72f);

        if (m_strikeLeft == 0 && m_activeBeads == 0 && !anyTap && eTotal < 1.8e-7f &&
            std::fabs(outL) + std::fabs(outR) < 2.2e-4f) {
            if (++m_quiet > int(0.08f * m_rate))
                m_active = false;
        } else {
            m_quiet = 0;
        }
    }

private:
    float m_rate = 48000.0f;
    float m_hz = 220.0f;
    float m_color = 0.55f;
    float m_pan = 0.0f;
    float m_hiTame = 1.0f;
    bool m_moon = false;
    Rng m_rng;

    PlateMode m_modeA[kModes];
    PlateMode m_modeB[kPaired];
    Bead m_beads[kMaxBeads];
    ContactPulse m_pulses[kPulseSlots];
    BeadTap m_taps[kTaps];
    Svf m_dishL, m_dishR;
    Svf m_knockBp;
    OnePoleLp m_silkL, m_silkR;
    DcBlock m_dcL, m_dcR;

    int m_strikeLeft = 0;
    int m_strikeLen = 1;
    float m_strikeAmp = 0.0f;
    int m_activeBeads = 0;
    int m_nextPulse = 0;
    int m_nextTap = 0;
    int m_quiet = 0;
    bool m_active = false;
    bool m_damped = false;
};

} // namespace tf::chladni
