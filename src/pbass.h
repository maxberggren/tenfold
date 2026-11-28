#pragma once

// A Fender Precision Bass, as physics: four flatwound nickel-steel strings on
// a 34-inch scale, plucked with a fleshy fingertip (or struck hard into the
// frets with a thumb slap), sensed by a staggered split-coil magnetic pickup
// at ~28% of the scale from the bridge, shaped by a passive 250k / 47 nF tone
// circuit, and amplified through a vintage tube bass amp and 1x15 / 4x10
// cabinet.
//
//   the string   a dual-polarisation digital waveguide (horizontal along the
//                fretboard, vertical toward the pickup poles and frets) with
//                frequency-dependent flatwound losses, cascaded first-order
//                allpass stiffness dispersion (Van Duyne & Smith 1994, fitted
//                to Fletcher's inharmonicity B), bridge polarisation coupling
//                for natural partial beating and two-stage decay, and tension
//                modulation / pluck pitch transient settling smoothly into f0.
//   fingerstyle  a soft, rounded triangular pluck displacement released
//     → slap     through the fingertip's fleshy edge, with a subtle woody
//                finger-on-string thump. Pressed hard (or accented), the
//                excitation shifts toward the end of the fingerboard with a
//                vertical thumb-strike impulse, unilateral fret collision
//                (the string bouncing off the nickel-silver frets), and a
//                brief metallic fret-slap transient with harmonics to 4 kHz.
//   palm mute    James Jamerson's foam under the bridge cover / right-hand
//                palm damping: cuts fundamental and upper-partial sustain
//                sharply while keeping a tight, thumpy Motown fundamental.
//   the pickup   staggered split-coil Alnico V magnetic pickup (E/A at 29.4%,
//                D/G at 26.4% of scale from the saddle: ~28% average). Its
//                spatial comb filter sin(n·π·d_pu/L) produces the signature
//                P-Bass warm fundamental, punchy 2nd/3rd harmonic midrange
//                growl, and natural comb nulls; pole-piece aperture and
//                nonlinear magnetic flux (1/r-like curve) feed Faraday's
//                law (dΦ/dt) into the passive RLC + 47 nF tone pot network.
//   the amp/cab  vintage tube bass preamp/power saturation (first-order
//                antiderivative-antialiased asymmetric + symmetric soft clip,
//                DC-blocked) driving a 1x15 / 4x10 bass cabinet model: tight
//                sub-34 Hz rolloff, focused 60–120 Hz low-end punch, woody
//                lower-mid warmth, midrange growl, and smooth speaker cone
//                rolloff above ~4.5 kHz.
//
// Two string slots allow seamless cross-damping on re-plucks (zero clicks)
// while keeping the bass tight and monophonic, and smooth legato hammer-on /
// slide glides on the active string.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include "dsp.h"

namespace tf::pbass {

// --- 34" Precision Bass string specs ----------------------------------------
//
// Medium-gauge flatwound bass strings (.045–.065–.085–.105) on a 34.0"
// (863.6 mm) scale. Effective flexural stiffness includes both the hex steel
// core and the tightly wound flat ribbon wrap.

constexpr double kScale = 0.8636;    // m, nut to bridge saddle (34.0")
constexpr double kSteelE = 2.0e11;   // Pa, Young's modulus of steel
constexpr double kPiD = 3.14159265358979323846;

struct StringSpec {
    float midi;      // open string MIDI note (E1, A1, D2, G2)
    float core;      // m, effective bending core diameter
    float tension;   // N, string tension at concert pitch
    float t60;       // s, open string fundamental decay time
    float t60hi;     // s, open string 2 kHz decay time (flatwound warmth)
    float pickupD;   // m, distance from bridge saddle to split-coil pole
};

constexpr int kStrings = 4;

inline const StringSpec &stringSpec(int s) {
    static const StringSpec specs[kStrings] = {
        // E1 (41.20 Hz) — .105 flatwound, E/A split coil ~28.5% from saddle
        {28.0f, 0.72e-3f, 175.0f, 7.2f, 1.00f, 0.246f},
        // A1 (55.00 Hz) — .085 flatwound, E/A split coil ~28.5% from saddle
        {33.0f, 0.60e-3f, 185.0f, 6.6f, 1.12f, 0.246f},
        // D2 (73.42 Hz) — .065 flatwound, D/G split coil ~26.2% from saddle
        {38.0f, 0.50e-3f, 180.0f, 6.0f, 1.25f, 0.226f},
        // G2 (98.00 Hz) — .045 flatwound, D/G split coil ~26.2% from saddle
        {43.0f, 0.42e-3f, 170.0f, 5.4f, 1.38f, 0.226f},
    };
    return specs[std::clamp(s, 0, kStrings - 1)];
}

// Fletcher's inharmonicity coefficient B = π³ E d⁴ / (64 T L²) for open string.
inline double openB(const StringSpec &s) {
    const double d2 = double(s.core) * s.core;
    return kPiD * kPiD * kPiD * kSteelE * d2 * d2 / (64.0 * s.tension * kScale * kScale);
}

// Stretch stiffness EA/T: how much large transverse displacement raises tension.
inline double stretchOverT(const StringSpec &s) {
    return kSteelE * kPiD * 0.25 * double(s.core) * s.core / s.tension;
}

// Choose the most natural P-Bass string for a given MIDI note: first-position
// 4-string fingering (frets 0–4 on E, A, D strings; frets 0–24 on G string),
// so open E1, A1, D2, G2 ring open at full 34" scale length.
inline int stringFor(float midi) {
    if (midi < stringSpec(1).midi - 0.25f)
        return 0;
    if (midi < stringSpec(2).midi - 0.25f)
        return 1;
    if (midi < stringSpec(3).midi - 0.25f)
        return 2;
    return 3;
}

// --- small linear filters ---------------------------------------------------

struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

    inline float step(float x) {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void reset() { z1 = z2 = 0; }
    void set(double B0, double B1, double B2, double A0, double A1, double A2) {
        b0 = float(B0 / A0);
        b1 = float(B1 / A0);
        b2 = float(B2 / A0);
        a1 = float(A1 / A0);
        a2 = float(A2 / A0);
    }
    void peak(double hz, double q, double db, double rate) {
        hz = std::clamp(hz, 10.0, 0.48 * rate);
        const double A = std::pow(10.0, db / 40.0);
        const double w = 2.0 * kPiD * hz / rate;
        const double al = std::sin(w) / (2.0 * q);
        const double c = std::cos(w);
        set(1.0 + al * A, -2.0 * c, 1.0 - al * A, 1.0 + al / A, -2.0 * c, 1.0 - al / A);
    }
    void lowpass(double hz, double q, double rate) {
        hz = std::clamp(hz, 10.0, 0.48 * rate);
        const double w = 2.0 * kPiD * hz / rate;
        const double al = std::sin(w) / (2.0 * q);
        const double c = std::cos(w);
        set(0.5 * (1.0 - c), 1.0 - c, 0.5 * (1.0 - c), 1.0 + al, -2.0 * c, 1.0 - al);
    }
    void highpass(double hz, double q, double rate) {
        hz = std::clamp(hz, 5.0, 0.48 * rate);
        const double w = 2.0 * kPiD * hz / rate;
        const double al = std::sin(w) / (2.0 * q);
        const double c = std::cos(w);
        set(0.5 * (1.0 + c), -(1.0 + c), 0.5 * (1.0 + c), 1.0 + al, -2.0 * c, 1.0 - al);
    }
    void bandpass(double hz, double q, double rate) {
        hz = std::clamp(hz, 20.0, 0.48 * rate);
        const double w = 2.0 * kPiD * hz / rate;
        const double al = std::sin(w) / (2.0 * q);
        const double c = std::cos(w);
        set(al, 0.0, -al, 1.0 + al, -2.0 * c, 1.0 - al);
    }
};

// --- stiff-string dispersion lookup -----------------------------------------
//
// Phase delay (samples) of M cascaded first-order allpasses
// H(z) = (a + z⁻¹) / (1 + a·z⁻¹) at angular frequency ω (rad/sample).

inline double allpassDelay(double a, int M, double w) {
    if (w < 1e-7)
        return M * (1.0 - a) / (1.0 + a);
    return M * (w - 2.0 * std::atan2(a * std::sin(w), 1.0 + a * std::cos(w))) / w;
}

// Least-squares fit of M = 4 allpass sections to stiff-string phase delay
// τ(ω) ≈ τ0 − κ·ω² where κ = B·P³ / (8π²), covering bass κ from 10⁻⁴ to 10⁵.
struct DispersionTable {
    static constexpr int kKappas = 181; // log10(κ) from −4 to +5 in 0.05 steps
    static constexpr int kTops = 6;     // top ω of fit band: 0.45 * 1.5^(-k)
    static constexpr int kM = 4;
    float a[kTops][kKappas]{};

    DispersionTable() {
        constexpr int kW = 24;
        for (int top = 0; top < kTops; ++top) {
            const double wmax = 0.45 * std::pow(1.5, -top);
            for (int k = 0; k < kKappas; ++k) {
                const double kappa = std::pow(10.0, -4.0 + 0.05 * k);
                auto cost = [&](double aa) {
                    double r[kW], wt[kW], mean = 0.0, sw = 0.0;
                    for (int i = 0; i < kW; ++i) {
                        const double w = wmax * (i + 0.5) / kW;
                        r[i] = allpassDelay(aa, kM, w) + kappa * w * w;
                        wt[i] = 1.0 / (i + 0.5);
                        mean += wt[i] * r[i];
                        sw += wt[i];
                    }
                    mean /= sw;
                    double c = 0.0;
                    for (int i = 0; i < kW; ++i)
                        c += wt[i] * (r[i] - mean) * (r[i] - mean);
                    return c;
                };
                // Golden-section search over [-0.90, 0.0] (always stable).
                double lo = -0.90, hi = 0.0;
                double m1 = lo + (hi - lo) * 0.381966, m2 = lo + (hi - lo) * 0.618034;
                double c1 = cost(m1), c2 = cost(m2);
                for (int it = 0; it < 36; ++it) {
                    if (c1 < c2) {
                        hi = m2;
                        m2 = m1;
                        c2 = c1;
                        m1 = lo + (hi - lo) * 0.381966;
                        c1 = cost(m1);
                    } else {
                        lo = m1;
                        m1 = m2;
                        c1 = c2;
                        m2 = lo + (hi - lo) * 0.618034;
                        c2 = cost(m2);
                    }
                }
                a[top][k] = float(0.5 * (lo + hi));
            }
        }
    }

    float coef(double kappa, double wmax) const {
        const double x = std::clamp((std::log10(std::max(kappa, 1e-6)) + 4.0) / 0.05, 0.0, kKappas - 1.001);
        const double y = std::clamp(std::log(0.45 / std::clamp(wmax, 0.015, 0.45)) / std::log(1.5), 0.0, kTops - 1.001);
        const int i = int(x), j = int(y);
        const double u = x - i, v = y - j;
        const float *r0 = a[j], *r1 = a[j + 1];
        const double c0 = r0[i] + (r0[i + 1] - r0[i]) * u;
        const double c1 = r1[i] + (r1[i + 1] - r1[i]) * u;
        return float(c0 + (c1 - c0) * v);
    }
};

inline const DispersionTable &dispersionTable() {
    static const DispersionTable t;
    return t;
}

// --- magnetic pickup flux table ---------------------------------------------
//
// Alnico V split-coil magnetic flux vs squared distance (mm²) from the pole
// piece face, using the dipole/cylinder model of Novak et al. (DAFx-18),
// normalised to unit slope (−1 / mm) at the bass resting clearance kPoleGap.

constexpr float kPoleGap = 3.5f;     // mm, resting string-to-pole clearance
constexpr float kPoleOff = 0.7f;     // mm, small lateral pole offset
constexpr float kPoleGapMax = 16.0f; // mm, table reach
constexpr float kPoleAperture = 0.012f; // m, dual Alnico pole piece span

inline const std::vector<float> &fluxTable() {
    static const std::vector<float> t = [] {
        auto phi = [](double x) {
            const double L = 12.0, r2 = 2.1 * 2.1; // taller bass Alnico V rod
            return (x + L) / std::cbrt(r2 + (x + L) * (x + L)) - x / std::cbrt(r2 + x * x);
        };
        const double h = 1e-4;
        const double slope = (phi(kPoleGap + h) - phi(kPoleGap - h)) / (2.0 * h);
        const double at = phi(kPoleGap);
        std::vector<float> v(4097);
        for (size_t i = 0; i < v.size(); ++i) {
            const double r2 = double(kPoleGapMax) * kPoleGapMax * double(i) / double(v.size() - 1);
            v[i] = float((phi(std::sqrt(r2)) - at) / -slope);
        }
        return v;
    }();
    return t;
}

// Build static tables ahead of the audio thread.
inline void prepare() {
    (void)dispersionTable();
    (void)fluxTable();
}

// --- waveguide loop ---------------------------------------------------------

struct WaveLoop {
    std::vector<float> buf;
    uint32_t mask = 0, w = 0;
    float loss = 0;
    float g = 0.995f, a = -0.1f;
    static constexpr int kAp = DispersionTable::kM;
    float ap[kAp] = {};
    float apA = 0;

    void init(size_t minSize) {
        size_t n = 1;
        while (n < minSize + 16)
            n <<= 1;
        buf.assign(n, 0.0f);
        mask = uint32_t(n - 1);
        clear();
    }
    void clear() {
        std::fill(buf.begin(), buf.end(), 0.0f);
        w = 0;
        loss = 0;
        std::fill(std::begin(ap), std::end(ap), 0.0f);
    }
    inline float tap(uint32_t d) const { return buf[(w - d) & mask]; }
    inline float read(float d) const {
        d = std::clamp(d, 1.0f, float(mask - 4));
        const float fl = std::floor(d);
        const float t = d - fl;
        const uint32_t i = uint32_t(fl);
        const float y1 = tap(i), y2 = tap(i + 1), y3 = tap(i + 2);
        const float y0 = i > 1 ? tap(i - 1) : y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + y1;
    }
    inline void push(float x) {
        buf[w] = x;
        w = (w + 1) & mask;
    }
    inline float bridge(float y) {
        // Frequency-dependent loss one-pole: H(z) = g(1 + a)/(1 + a z⁻¹), a ∈ (-0.95, 0].
        loss = g * (1.0f + a) * y - a * loss;
        float x = loss;
        // Cascaded first-order allpasses for thick-wound string stiffness.
        for (int k = 0; k < kAp; ++k) {
            const float o = apA * x + ap[k];
            ap[k] = x - apA * o;
            x = o;
        }
        return x;
    }
};

// --- ADAA tube nonlinearity -------------------------------------------------
//
// First-order antiderivative antialiasing of tanh(u) via exact analytical
// antiderivative F(u) = ln(cosh(u)) = |u| + ln(1 + e^(-2|u|)) − ln(2).
// Numerically bounded for all finite u, zero aliasing, tiny CPU cost.

struct AdaaTanh {
    double u1 = 0.0, F1 = 0.0;

    static inline double F(double u) {
        const double au = std::fabs(u);
        return au + std::log1p(std::exp(-2.0 * au)) - 0.6931471805599453;
    }
    void reset(double bias = 0.0) {
        u1 = bias;
        F1 = F(bias);
    }
    inline float step(double u) {
        const double Fn = F(u);
        const double d = u - u1;
        const double y = std::fabs(d) > 1e-4 ? (Fn - F1) / d : std::tanh(0.5 * (u + u1));
        u1 = u;
        F1 = Fn;
        return float(y);
    }
};

// --- vintage bass amp & 1x15 / 4x10 cabinet ---------------------------------

struct BassAmpCab {
    AdaaTanh preTube, pwrTube;
    DcBlock dc;
    Biquad cab[8];
    float rate = 48000.0f;

    void init(float r) {
        rate = r;
        // Vintage Ampeg B-15 / SVT-inspired 1x15 + 4x10 cabinet coloration:
        // tight low-end port cutoff, focused 60–120 Hz punch, woody lower-mid,
        // clean 420 Hz anti-mud dip, classic P-Bass 820 Hz growl, crisp 2.3 kHz
        // slap articulation, and natural speaker cone rolloff above ~4.3 kHz.
        cab[0].highpass(34.0, 0.78, r);
        cab[1].peak(80.0, 1.00, 3.0, r);
        cab[2].peak(195.0, 1.05, 1.8, r);
        cab[3].peak(420.0, 1.25, -2.0, r);
        cab[4].peak(820.0, 1.10, 2.6, r);
        cab[5].peak(2300.0, 1.35, 1.8, r);
        cab[6].lowpass(4200.0, 0.68, r);
        cab[7].lowpass(5400.0, 0.85, r);
        reset();
    }

    void reset() {
        preTube.reset(0.14);
        pwrTube.reset(0.0);
        dc = DcBlock{};
        for (auto &b : cab)
            b.reset();
    }

    // Processes one pickup sample through tube preamp, power saturation, and cab.
    inline float step(float x, float drive) {
        // Stage 1: asymmetric 12AX7 preamp warmth (even 2nd-harmonic richness).
        constexpr double bias = 0.14;
        constexpr float biasOut = 0.13909245f; // tanh(0.14)
        const double d1 = 1.0 + 1.35 * double(drive);
        float y = (preTube.step(double(x) * d1 + bias) - biasOut) / float(std::pow(d1, 0.78));
        y = dc.step(y);
        // Stage 2: warm push-pull power tube / output transformer compression.
        const double d2 = 1.0 + 0.55 * double(drive);
        y = pwrTube.step(double(y) * d2) / float(std::pow(d2, 0.72));
        // Stage 3: 1x15 / 4x10 cabinet speaker coloration & top-end rolloff.
        for (auto &b : cab)
            y = b.step(y);
        return y;
    }
};

// --- one bass string voice --------------------------------------------------

struct StringVoice {
    WaveLoop loop[2]; // 0 = horizontal (along fretboard), 1 = vertical (toward poles/frets)
    std::vector<float> exc[2];
    int excLeft = 0, excLen = 0;
    Biquad excLp[2];

    // Fret-slap & finger-thump physical transient resonators.
    float thumpT = 1e9f, thumpLen = 1.0f, thumpAmp = 0.0f;
    Biquad thumpBp;
    float clackT = 1e9f, clackLen = 1.0f, clackAmp = 0.0f;
    Biquad clackBp[2];
    float releaseT = 1e9f, releaseLen = 1.0f, releaseAmp = 0.0f;
    Biquad releaseBp;

    int stringIdx = 0;
    float hz = 55.0f;
    float fret = 0.0f;
    float D[2] = {-1.0f, -1.0f};
    float apSmooth = 0.0f;
    float phi1 = -1e9f;
    float energy = 0.0f, uh1 = 0.0f, uv1 = 0.0f;
    float pluckPitch = 0.0f; // transient sharp pitch offset (semitones), decays smoothly
    float slapAmt = 0.0f;    // initial slap intensity (tightens percussive slap sustain)
    float slapDecay = 0.0f;  // active fret-bounce window during initial slap transient
    float fretGap = 1.8f;    // mm, vertical clearance to frets during slap
    float mute = 0.0f, muteNow = 0.0f;
    float damp = 0.0f, dampNow = 0.0f; // >0: hand released/damping string (seconds)
    float outPeak = 0.0f;
    int quiet = 0;
    bool live = false;

    void init(float rate) {
        const size_t len = size_t(rate / 18.0f) + 64;
        for (auto &l : loop)
            l.init(len);
        for (auto &e : exc)
            e.assign(loop[0].buf.size(), 0.0f);
        thumpBp.bandpass(170.0, 1.1, rate);
        clackBp[0].bandpass(1650.0, 3.2, rate);
        clackBp[1].bandpass(2950.0, 3.8, rate);
        releaseBp.bandpass(210.0, 1.3, rate);
        silence();
    }

    void silence() {
        for (auto &l : loop)
            l.clear();
        for (auto &e : exc)
            std::fill(e.begin(), e.end(), 0.0f);
        excLeft = excLen = 0;
        excLp[0].reset();
        excLp[1].reset();
        thumpBp.reset();
        clackBp[0].reset();
        clackBp[1].reset();
        releaseBp.reset();
        thumpT = clackT = releaseT = 1e9f;
        thumpAmp = clackAmp = releaseAmp = 0.0f;
        D[0] = D[1] = -1.0f;
        apSmooth = 0.0f;
        phi1 = -1e9f;
        energy = uh1 = uv1 = 0.0f;
        pluckPitch = 0.0f;
        slapAmt = 0.0f;
        slapDecay = 0.0f;
        mute = muteNow = 0.0f;
        damp = dampNow = 0.0f;
        outPeak = 0.0f;
        quiet = 0;
        live = false;
    }

    double B() const {
        const StringSpec &s = stringSpec(stringIdx);
        const double L = kScale * std::exp2(-std::max(0.0f, fret) / 12.0);
        return openB(s) * (kScale / L) * (kScale / L);
    }

    // Begin a freshly plucked (or slapped) note on this voice.
    void pluck(float targetHz, float vel, float tone, float spot, float slap, float palmMute, float rate, Rng &rng) {
        silence();
        vel = clampf(vel, 0.05f, 1.0f);
        tone = clampf(tone, 0.0f, 1.0f);
        spot = clampf(spot, 0.0f, 1.0f);
        slap = clampf(slap, 0.0f, 1.0f);
        palmMute = clampf(palmMute, 0.0f, 1.0f);

        hz = clampf(targetHz, 24.0f, 0.35f * rate);
        const float midi = 69.0f + 12.0f * std::log2(hz / 440.0f);
        stringIdx = stringFor(midi);
        const StringSpec &s = stringSpec(stringIdx);
        fret = std::max(0.0f, midi - s.midi);
        mute = muteNow = palmMute;
        damp = dampNow = 0.0f;
        live = true;
        quiet = 0;

        // Effective slap is suppressed under a Motown palm mute (the palm
        // deadens the string at the bridge before metallic slap can ring).
        const float effSlap = slap * (1.0f - 0.85f * palmMute);

        const double L = kScale * std::exp2(-double(fret) / 12.0);
        // Pluck position from bridge:
        //   spot 0.0 = warm neck-side sweet spot (~24% of L)
        //   spot 0.3 = classic P-Bass sweet spot (~19% of L: warm H1 + punchy H2/H3)
        //   spot 1.0 = tighter bridge-side punch (~11% of L)
        // On thumb slap, strike shifts toward end of fingerboard (~30% of L).
        float betaPluck = lerpf(0.24f, 0.11f, spot);
        betaPluck = lerpf(betaPluck, 0.29f, effSlap * 0.7f);
        betaPluck *= (1.0f + 0.03f * rng.bipolar());
        betaPluck = clampf(betaPluck, 0.07f, 0.44f);

        // Displacement amplitude (mm): fleshy bass pluck ~0.35..1.45 mm.
        // Keep vertical fundamental projection consistent into slap (compensating
        // for the steeper vertical slap angle) so slap adds crisp percussive upper
        // harmonics rather than bloating sustained fundamental H1.
        const float vary = 1.0f + 0.04f * rng.bipolar();
        const float A = (0.38f + 1.08f * std::pow(vel, 1.05f)) * vary;
        // Pluck angle toward fretboard/pickup: fingerstyle ~38°..52°, slap vertical ~74°.
        const float angle = lerpf(38.0f + 14.0f * vel, 74.0f, effSlap) * float(kPiD / 180.0);
        const float sh = std::cos(angle), sv = std::sin(angle);
        // Compensate vertical pickup projection increase on slap so H1 stays tight and bounded.
        const float pluckComp = 1.0f - 0.42f * effSlap;

        // Build exact zero-DC d'Alembert string excitation over one round trip N:
        //   1. Odd-extended plucked triangle (displacement pluck -> warm authoritative H1/H2).
        //   2. Even-extended cumulative velocity-strike step with DC, H1, and partial H2
        //      orthogonally projected out so thumb slap and firm dig-in inject rich 3rd–25th
        //      harmonic midrange/treble snap (200 Hz–4 kHz) without bloating sustained H1!
        const int N = std::clamp(int(std::lround(rate / hz)), 12, int(exc[0].size()) - 1);
        const int half = N / 2;
        const double beta = double(betaPluck);
        const float digIn = clampf((vel - 0.42f) / 0.42f, 0.0f, 1.0f) * (1.0f - 0.90f * palmMute);
        const double velStrike = double(A) * (0.68 * double(digIn) * (0.40 + 0.60 * double(tone)) +
                                              0.78 * double(effSlap) * (0.65 + 0.35 * double(vel)));
        const double strikeW = double(lerpf(0.030f, std::max(0.016f, 0.026f - 0.009f * vel), effSlap));

        // First compute the raw even-symmetric velocity-strike shape and measure its DC, H1, H2.
        const double twoPiOverN = 2.0 * kPiD / double(N);
        double stMean = 0.0, c1 = 0.0, s1 = 0.0, c2 = 0.0, s2 = 0.0;
        for (int i = 0; i < N; ++i) {
            const double x = i < half ? double(i) / half : 1.0 - double(i - half) / (N - half);
            const double st = 0.5 * std::tanh((x - beta) / (1.25 * strikeW));
            const double ph = twoPiOverN * double(i);
            stMean += st;
            c1 += st * std::cos(ph);
            s1 += st * std::sin(ph);
            c2 += st * std::cos(2.0 * ph);
            s2 += st * std::sin(2.0 * ph);
        }
        stMean /= double(N);
        c1 *= 2.0 / double(N);
        s1 *= 2.0 / double(N);
        c2 *= 2.0 / double(N);
        s2 *= 2.0 / double(N);

        // Attenuate H1 by 92% and H2 by 55% in the strike wave so it stays pure percussive snap.
        double sumH = 0.0, sumV = 0.0;
        for (int i = 0; i < N; ++i) {
            const double x = i < half ? double(i) / half : 1.0 - double(i - half) / (N - half);
            const double tri = x < beta ? x / beta : (1.0 - x) / (1.0 - beta);
            const double uPluck = (i < half ? -0.5 : 0.5) * double(A * pluckComp) * tri;
            const double ph = twoPiOverN * double(i);
            double st = 0.5 * std::tanh((x - beta) / (1.25 * strikeW)) - stMean;
            st -= 0.92 * (c1 * std::cos(ph) + s1 * std::sin(ph));
            st -= 0.55 * (c2 * std::cos(2.0 * ph) + s2 * std::sin(2.0 * ph));
            const double uStrike = 0.5 * velStrike * st;
            exc[0][size_t(i)] = float(uPluck * double(sh) + uStrike * double(sh) * 0.35);
            exc[1][size_t(i)] = float(uPluck * double(sv) + uStrike * double(sv));
            sumH += double(exc[0][size_t(i)]);
            sumV += double(exc[1][size_t(i)]);
        }
        // Guarantee exact zero DC in the injected wave.
        const float meanH = float(sumH / N), meanV = float(sumV / N);
        for (int i = 0; i < N; ++i) {
            exc[0][size_t(i)] -= meanH;
            exc[1][size_t(i)] -= meanV;
        }
        excLen = excLeft = N;

        // Fingertip / thumb release low-pass filter (audio-taper brightness across tone):
        // Soft fingerstyle: warm fleshy ~240–550 Hz; medium dig-in: ~900–3800 Hz;
        // Slap: crisp wide-band strike up to ~7000 Hz! Palm mute softens the edge.
        float edgeHz = lerpf(240.0f, 4400.0f, std::pow(tone, 1.35f)) * (0.28f + 1.45f * vel * vel);
        edgeHz = lerpf(edgeHz, lerpf(3800.0f, 7200.0f, tone), effSlap);
        edgeHz *= (1.0f - 0.72f * palmMute);
        edgeHz = clampf(edgeHz, 180.0f, 0.42f * rate);
        excLp[0].lowpass(edgeHz, 0.65, rate);
        excLp[1].lowpass(edgeHz * (1.0f + 0.25f * effSlap), 0.68, rate);

        // Realistic bass string pluck pitch transient (subtle sharp attack settling into f0):
        // ~0.10 semitones soft, ~0.24 semitones firm, ~0.46 semitones hard slap.
        pluckPitch = (0.10f + 0.16f * vel * vel + 0.22f * effSlap) * (1.0f - 0.45f * palmMute);

        // Store slap intensity for tighter percussive decay in render() and fret-bounce window.
        slapAmt = effSlap;
        slapDecay = effSlap;
        fretGap = lerpf(1.75f, 0.72f, effSlap) * (0.85f + 0.25f * float(L / kScale));

        // Woody fingertip / thumb thump on the string & fretboard (~8–11 ms).
        // Scaled by sqrt(rate/48k) so filtered white-noise transients match across sample rates.
        const float srNoise = std::sqrt(rate / 48000.0f);
        thumpT = 0.0f;
        thumpLen = lerpf(0.010f, 0.008f, effSlap) * rate;
        thumpAmp = (0.10f + 0.14f * vel + 0.28f * effSlap) * (1.0f + 0.35f * palmMute) * vary * srNoise;
        thumpBp.bandpass(lerpf(165.0, 125.0, effSlap), 1.15, rate);

        // Firm finger-roll articulation & metallic nickel-silver fret-slap transient:
        // On medium dig-in, a subtle woody callus-slip bark (~780–1450 Hz);
        // on thumb slap, crisp metallic fret clack (~1620 & 2950 Hz) scaled smoothly with effSlap.
        if (effSlap > 0.02f) {
            clackT = 0.0f;
            clackLen = lerpf(0.014f, 0.022f, effSlap) * rate;
            clackAmp = effSlap * (0.48f + 0.42f * vel) * (0.55f + 0.45f * tone) * vary * srNoise;
            const double fShift = std::clamp(std::pow(double(hz) / 55.0, 0.22), 0.85, 1.45);
            clackBp[0].bandpass(1620.0 * fShift, 2.5, rate);
            clackBp[1].bandpass(2950.0 * fShift, 2.9, rate);
        } else if (digIn > 0.05f) {
            clackT = 0.0f;
            clackLen = 0.010f * rate;
            clackAmp = 0.11f * digIn * (0.45f + 0.55f * tone) * vary * srNoise;
            clackBp[0].bandpass(780.0, 1.8, rate);
            clackBp[1].bandpass(1450.0, 2.2, rate);
        }
    }

    // Legato hammer-on / slide onto a new pitch on the same ringing string.
    void hammerOn(float targetHz, float vel, float rate) {
        if (!live)
            return;
        hz = clampf(targetHz, 24.0f, 0.35f * rate);
        const float midi = 69.0f + 12.0f * std::log2(hz / 440.0f);
        fret = std::max(0.0f, midi - stringSpec(stringIdx).midi);
        damp = dampNow = 0.0f;
        quiet = 0;

        // Subtle left-hand finger tap on the fret: refreshes ringing energy
        // gently without a hard re-pluck click.
        const int N = std::clamp(int(std::lround(rate / hz)), 12, int(exc[0].size()) - 1);
        const int half = N / 2;
        const float A = (0.22f + 0.38f * clampf(vel, 0.1f, 1.0f)) * (1.0f - 0.5f * muteNow);
        const double beta = 0.82; // near the new fret
        double sumV = 0.0;
        for (int i = 0; i < N; ++i) {
            const double x = i < half ? double(i) / half : 1.0 - double(i - half) / (N - half);
            const double tri = x < beta ? x / beta : (1.0 - x) / (1.0 - beta);
            const float u = float((i < half ? -0.5 : 0.5) * double(A) * tri);
            exc[0][size_t(i)] = u * 0.35f;
            exc[1][size_t(i)] = u * 0.90f;
            sumV += double(exc[1][size_t(i)]);
        }
        const float mv = float(sumV / N);
        for (int i = 0; i < N; ++i) {
            exc[0][size_t(i)] -= mv * (0.35f / 0.90f);
            exc[1][size_t(i)] -= mv;
        }
        excLen = excLeft = N;
        excLp[0].lowpass(1200.0, 0.65, rate);
        excLp[1].lowpass(1400.0, 0.65, rate);

        thumpT = 0.0f;
        thumpLen = 0.006f * rate;
        thumpAmp = 0.028f * clampf(vel, 0.2f, 1.0f) * std::sqrt(rate / 48000.0f);
        thumpBp.bandpass(210.0, 1.2, rate);
    }

    void setPitch(float targetHz, float rate) {
        if (!live)
            return;
        hz = clampf(targetHz, 24.0f, 0.35f * rate);
        const float midi = 69.0f + 12.0f * std::log2(hz / 440.0f);
        fret = std::max(0.0f, midi - stringSpec(stringIdx).midi);
    }

    void startDamp(float seconds, bool withReleaseThump, float rate) {
        if (!live)
            return;
        damp = clampf(seconds, 0.015f, 1.5f);
        if (withReleaseThump && outPeak > 0.015f) {
            releaseT = 0.0f;
            releaseLen = 0.005f * rate;
            releaseAmp = std::min(0.032f, 0.050f * outPeak) * std::sqrt(rate / 48000.0f);
        }
    }

    // Renders n samples of raw pickup + transient signal into out (added).
    void render(float *out, int n, float rate, Rng &rng) {
        if (!live)
            return;
        const StringSpec &s = stringSpec(stringIdx);
        const double L = kScale * std::exp2(-std::max(0.0f, fret) / 12.0);
        const double Lr = L / kScale;

        // Tension modulation from finite swing amplitude + transient pluck pitch envelope.
        // Scaled realistically so attack starts subtly sharp and settles cleanly to <2 cents.
        const double EAoT = stretchOverT(s);
        const double c = 2.0 * L * double(hz);
        const double swing = 0.10 * EAoT * double(energy) / std::max(c * c, 1.0) * 1e-6;
        const double pitchMul = std::exp2(double(pluckPitch) / 12.0) * std::sqrt(1.0 + std::min(swing, 0.008));
        const double f0 = std::clamp(double(hz) * pitchMul, 20.0, 0.38 * double(rate));

        // Subtle horizontal/vertical detuning (~1.8 cents) for organic partial shimmer.
        const double P[2] = {double(rate) / (f0 / 1.0010), double(rate) / f0};

        // Smooth mute and hand-release damping transitions per block.
        muteNow += (mute - muteNow) * (1.0f - std::exp(-float(n) / (0.010f * rate)));
        dampNow += ((damp > 0.0f ? 1.0f : 0.0f) - dampNow) * (1.0f - std::exp(-float(n) / (0.006f * rate)));

        // Flatwound string decay times: open strings keep warm singing sustain
        // (~5.5-7 s fundamental, ~1.1-1.5 s upper midrange); thumb slap tightens
        // into a punchy percussive envelope (~3.5-4.5 s T60, quick upper snap);
        // palm mute delivers a fuller Motown eighth-note thump (~0.55 s T60) with
        // tightly damped upper harmonics (0.058 s).
        float T0 = s.t60 * std::pow(float(Lr), 0.55f) * (1.0f - 0.36f * slapAmt);
        float Th = (s.t60hi * 1.15f) * std::pow(float(Lr), 0.50f) * (1.0f - 0.40f * slapAmt);
        const float mu = muteNow;
        // Palm mute: Motown bridge foam thump (T0 ~0.72 s -> measured T60 ~0.55 s), tight top.
        T0 = T0 * (1.0f - mu) * (1.0f - mu) + 0.72f * mu;
        Th = Th * (1.0f - mu) * (1.0f - mu) + 0.058f * mu;
        if (dampNow > 0.0f) {
            const float hd = damp > 0.0f ? damp : 0.06f;
            T0 = lerpf(T0, hd, dampNow);
            Th = lerpf(Th, 0.30f * hd, dampNow);
        }
        Th = std::min(Th, T0);

        // Stiffness dispersion allpass coefficient (smoothed to avoid slide artifacts).
        const double kap = B() * P[1] * P[1] * P[1] / (8.0 * kPiD * kPiD);
        const double wTop = std::min(16.0 * 2.0 * kPiD * f0 / double(rate), 0.45);
        float apTarget = dispersionTable().coef(kap, wTop);
        // Ensure total allpass delay never exceeds 35% of the period.
        const double maxApDelay = 0.35 * P[1];
        while (apTarget < -0.05f && allpassDelay(double(apTarget), WaveLoop::kAp, 2.0 * kPiD * f0 / double(rate)) > maxApDelay)
            apTarget *= 0.8f;
        if (D[0] < 0.0f)
            apSmooth = apTarget;
        else
            apSmooth += (apTarget - apSmooth) * (1.0f - std::exp(-float(n) / (0.015f * rate)));

        float Dnew[2];
        const double w0 = 2.0 * kPiD * f0 / double(rate);
        const double wh = 2.0 * kPiD * std::min(2000.0, 0.38 * double(rate)) / double(rate);
        const double cw = std::cos(wh);
        for (int p = 0; p < 2; ++p) {
            WaveLoop &l = loop[p];
            // Vertical polarization couples more strongly to bridge/neck -> slightly faster decay.
            const float t0 = p ? 0.84f * T0 : T0;
            const float th = p ? 0.84f * Th : Th;
            const double G0 = std::pow(10.0, -3.0 / std::max(double(t0) * f0, 0.15));
            const double Gh = std::pow(10.0, -3.0 / std::max(double(th) * f0, 0.08));
            const double r = std::clamp(Gh / std::max(G0, 1e-6), 0.05, 1.0);
            double a = 0.0;
            if (r < 0.9998) {
                const double A = 1.0 - r * r;
                const double Bq = 2.0 * (1.0 - r * r * cw);
                a = (-Bq + std::sqrt(std::max(Bq * Bq - 4.0 * A * A, 0.0))) / (2.0 * A);
            }
            a = std::clamp(a, -0.94, 0.0);
            const double mag0 = (1.0 + a) / std::sqrt(1.0 + 2.0 * a * std::cos(w0) + a * a);
            l.a = float(a);
            l.g = float(std::min(G0 / std::max(mag0, 1e-6), 0.99993));
            l.apA = apSmooth;
            const double tauLoss = std::atan2(-a * std::sin(w0), 1.0 + a * std::cos(w0)) / std::max(w0, 1e-7);
            const double tauAp = allpassDelay(double(apSmooth), WaveLoop::kAp, w0);
            Dnew[p] = float(std::clamp(P[p] - tauLoss - tauAp, 2.0, double(l.mask) - 8.0));
            if (D[p] < 0.0f)
                D[p] = Dnew[p];
        }

        // Gentle bridge coupling rotation between horizontal and vertical polarizations
        // (~0.16 rad/s: warm natural two-stage decay without phase-inversion nulls).
        const float rot = clampf(float(0.16 / f0), 0.0f, 0.012f);
        const float cr = std::cos(rot), sr = std::sin(rot);

        // Split-coil P-Bass pickup comb tap positions (two poles spaced by kPoleAperture):
        // Distance from bridge is fixed physically on the bass body (s.pickupD), so as
        // you fret higher up the neck, beta_pu = s.pickupD / L moves naturally toward the
        // middle of the vibrating string (capped at ~78% for extreme notes past fret 20).
        const float Pm = float(P[1]);
        const float d1 = clampf((s.pickupD - 0.5f * kPoleAperture) / float(L), 0.05f, 0.74f);
        const float d2 = clampf((s.pickupD + 0.5f * kPoleAperture) / float(L), 0.06f, 0.78f);
        const float G1 = clampf(Pm * d1, 1.0f, Pm - 1.5f);
        const float G2 = clampf(Pm * d2, 1.0f, Pm - 1.5f);

        const float pitchDecay = std::exp(-1.0f / (0.026f * rate));
        const float slapFall = std::exp(-1.0f / (0.028f * rate));
        const float eK = 1.0f - std::exp(-1.0f / (0.022f * rate));
        const std::vector<float> &flux = fluxTable();
        const float fluxScale = float(flux.size() - 1) / (kPoleGapMax * kPoleGapMax);
        const float invN = 1.0f / float(n);
        // Scale Faraday emf so a firm bass pluck drives the tube preamp smoothly (~0.25–0.50).
        const float emfScale = 8.8e-4f * rate;

        float peak = 0.0f;
        for (int i = 0; i < n; ++i) {
            const float t = (float(i) + 1.0f) * invN;
            float h = loop[0].bridge(loop[0].read(D[0] + (Dnew[0] - D[0]) * t));
            float v = loop[1].bridge(loop[1].read(D[1] + (Dnew[1] - D[1]) * t));

            // Bridge polarization coupling.
            float uh = cr * h + sr * v;
            float uv = cr * v - sr * h;

            if (excLeft > 0) {
                const int k = excLen - excLeft;
                uh += excLp[0].step(exc[0][size_t(k)]);
                uv += excLp[1].step(exc[1][size_t(k)]);
                --excLeft;
            }

            // Smooth C¹ unilateral fret-slap collision during initial slap transient:
            // When the thick bass string swings down past fretGap toward the
            // nickel-silver frets, it compresses smoothly against the fret and
            // bounces back asymmetrically — generating crisp upper-harmonic slap
            // snap without hard-kink clicks while staying strictly dissipative!
            if (slapDecay > 0.01f) {
                const float pen = -fretGap - uv;
                if (pen > 0.0f) {
                    constexpr float knee = 0.22f;
                    const float softPen = pen * pen / (pen + knee);
                    uv += (1.0f + 0.25f * slapDecay) * softPen;
                }
                slapDecay *= slapFall;
            }

            uh = clampf(uh, -14.0f, 14.0f);
            uv = clampf(uv, -14.0f, 14.0f);
            loop[0].push(uh);
            loop[1].push(uv);

            // Track transverse velocity energy for physical tension modulation.
            const float dh = uh - uh1, dv = uv - uv1;
            uh1 = uh;
            uv1 = uv;
            energy += ((dh * dh + dv * dv) * rate * rate - energy) * eK;
            pluckPitch *= pitchDecay;

            // Split-coil P-Bass magnetic pickup sensing:
            // Average over the pole-piece aperture (G1, G2), reading the standing
            // wave at distance d_pu from the bridge: u(t - 1 - G) - u(t - 1),
            // whose magnitude response is 2|sin(n·π·d_pu/L)|!
            float phi = 0.0f;
            for (const float G : {G1, G2}) {
                const float tapA = 1.0f + G;
                const float yv = loop[1].read(tapA) - loop[1].read(1.0f);
                const float yh = 0.55f * (loop[0].read(tapA) - loop[0].read(1.0f) + kPoleOff);
                const float down = std::max(0.35f, kPoleGap - yv);
                const float r2 = (down * down + yh * yh) * fluxScale;
                const float idx = std::min(r2, float(flux.size() - 2));
                const int j = int(idx);
                phi += 0.5f * (flux[size_t(j)] + (flux[size_t(j + 1)] - flux[size_t(j)]) * (idx - float(j)));
            }
            if (phi1 < -1e8f)
                phi1 = phi;
            float sig = (phi - phi1) * emfScale;
            phi1 = phi;

            // Add physical fingertip thump, metallic fret-clack, and finger-release thump.
            if (thumpT < thumpLen) {
                const float w = std::sin(kPi * thumpT / thumpLen);
                sig += 2.2f * thumpBp.step(thumpAmp * w * w * rng.bipolar());
                thumpT += 1.0f;
            }
            if (clackT < clackLen) {
                // Smooth raised-cosine onset + exponential tail into two metallic fret modes.
                const float u = clackT / clackLen;
                const float onset = u < 0.08f ? 0.5f * (1.0f - std::cos(kPi * u / 0.08f)) : 1.0f;
                const float env = onset * std::sin(kPi * u) * std::exp(-2.8f * u);
                const float z = clackAmp * env * rng.bipolar();
                sig += 1.55f * clackBp[0].step(z) + 1.25f * clackBp[1].step(z);
                clackT += 1.0f;
            }
            if (releaseT < releaseLen) {
                const float w = std::sin(kPi * releaseT / releaseLen);
                sig += 1.8f * releaseBp.step(releaseAmp * w * w * rng.bipolar());
                releaseT += 1.0f;
            }

            out[i] += sig;
            peak = std::max(peak, std::fabs(sig));
        }

        D[0] = Dnew[0];
        D[1] = Dnew[1];
        outPeak = std::max(peak, outPeak * std::exp(-float(n) / (0.015f * rate)));

        // Sleep cleanly once rung out and transients finished.
        const bool transientsDone = thumpT >= thumpLen && clackT >= clackLen && releaseT >= releaseLen && excLeft == 0;
        if (transientsDone && energy < 1e-3f && outPeak < 1e-5f) {
            if (++quiet > 10)
                live = false;
        } else {
            quiet = 0;
        }
    }
};

// --- the Precision Bass instrument ------------------------------------------

class PBass {
public:
    // Tap points for acoustic inspection and unit tests.
    enum Tap { Sound = 0, Pickup };

    struct Stroke {
        float vel = 0.75f;  // 0..1: soft fleshy fingerstyle → firm dig-in → slap
        float tone = 0.5f;  // 0..1: passive P-Bass tone pot (dark Motown wool → bright open)
        float spot = 0.3f;  // 0..1: pluck spot & vintage amp growl (neck → sweet spot → bridge)
        float slap = 0.0f;  // 0..1: thumb slap / fret-clack intensity
        float mute = 0.0f;  // 0..1: Motown bridge foam / palm mute
    };

    void init(float rate, uint32_t seed = 0x50BA55u) {
        prepare();
        m_rate = rate;
        m_rng = Rng(seed);
        for (auto &v : m_voice)
            v.init(rate);
        m_ampCab.init(rate);
        m_toneSm.setTime(0.008f, rate);
        m_driveSm.setTime(0.010f, rate);
        m_toneSm.reset(0.5f);
        m_driveSm.reset(0.25f);
        updateToneCircuit(0.5f);
        silence();
    }

    void silence() {
        for (auto &v : m_voice)
            v.silence();
        m_ampCab.reset();
        m_puRlc.reset();
        m_toneLp.y = 0.0f;
        m_activeSlot = 0;
        m_outLevel = 0.0f;
        m_quiet = 0;
        m_live = false;
    }

    // Pluck (or slap) a new note. Any previously ringing string is smoothly
    // damped by the muting hand (~18 ms) on the secondary voice so re-plucks
    // never click while keeping the bass tight and monophonic.
    void pluck(float hz, const Stroke &st) {
        if (m_voice[m_activeSlot].live) {
            m_voice[m_activeSlot].startDamp(0.018f, false, m_rate);
            m_activeSlot ^= 1;
        }
        m_toneTarget = clampf(st.tone, 0.0f, 1.0f);
        m_spot = clampf(st.spot, 0.0f, 1.0f);
        m_mute = clampf(st.mute, 0.0f, 1.0f);
        m_slap = clampf(st.slap, 0.0f, 1.0f);
        if (!m_live) {
            m_toneSm.reset(m_toneTarget);
            updateToneCircuit(m_toneTarget);
        }
        m_voice[m_activeSlot].pluck(hz, st.vel, m_toneTarget, m_spot, m_slap, m_mute, m_rate, m_rng);
        m_live = true;
        m_quiet = 0;
    }

    // Legato hammer-on onto a new pitch on the currently ringing string.
    void hammerOn(float hz, float vel) {
        if (!m_voice[m_activeSlot].live)
            return;
        m_voice[m_activeSlot].hammerOn(hz, vel, m_rate);
        m_live = true;
        m_quiet = 0;
    }

    // Smoothly glide the active string's pitch (slides, pull-offs, bends).
    void setPitch(float hz) {
        if (m_voice[m_activeSlot].live)
            m_voice[m_activeSlot].setPitch(hz, m_rate);
    }

    // Update continuous expressive controls while a note rings.
    void setControls(float tone, float spot, float mute, float extraDrive = 0.0f) {
        m_toneTarget = clampf(tone, 0.0f, 1.0f);
        m_spot = clampf(spot, 0.0f, 1.0f);
        m_mute = clampf(mute, 0.0f, 1.0f);
        m_extraDrive = clampf(extraDrive, 0.0f, 1.5f);
        if (m_voice[m_activeSlot].live)
            m_voice[m_activeSlot].mute = m_mute;
    }

    // Fretting/muting hand releases the active note (~42 ms smooth fade).
    void damp(float seconds = 0.042f) {
        if (m_voice[m_activeSlot].live)
            m_voice[m_activeSlot].startDamp(seconds, true, m_rate);
    }

    void setTap(Tap tap) { m_tap = tap; }

    bool active() const { return m_live; }
    float level() const { return m_outLevel; }
    float ringEnergy() const { return m_voice[m_activeSlot].live ? m_voice[m_activeSlot].outPeak : 0.0f; }
    int activeString() const { return m_voice[m_activeSlot].stringIdx; }
    float activeFret() const { return m_voice[m_activeSlot].fret; }
    double activeB() const { return m_voice[m_activeSlot].B(); }
    float pickupRatio() const {
        const StringVoice &v = m_voice[m_activeSlot];
        const double L = kScale * std::exp2(-std::max(0.0f, v.fret) / 12.0);
        return clampf(float(double(stringSpec(v.stringIdx).pickupD) / L), 0.05f, 0.95f);
    }

    // Renders n samples (n <= 4096) and adds them into out.
    void render(float *out, int n) {
        if (!m_live || n <= 0)
            return;
        float buf[256];
        for (int off = 0; off < n; off += 256) {
            const int k = std::min(256, n - off);
            std::fill(buf, buf + k, 0.0f);
            bool anyString = false;
            for (auto &v : m_voice) {
                if (v.live) {
                    v.render(buf, k, m_rate, m_rng);
                    anyString |= v.live;
                }
            }

            // Smooth passive P-Bass tone pot and vintage tube drive per sub-block.
            const float blockAlpha = 1.0f - std::exp(-float(k) / (0.008f * m_rate));
            m_toneSm.y += (m_toneTarget - m_toneSm.y) * blockAlpha;
            updateToneCircuit(m_toneSm.y);

            const float driveTarget = clampf(0.14f + 0.48f * m_spot + 0.22f * m_slap + 1.35f * m_extraDrive, 0.0f, 2.5f);
            m_driveSm.y += (driveTarget - m_driveSm.y) * blockAlpha;
            const float drive = m_driveSm.y;

            float peak = 0.0f;
            for (int i = 0; i < k; ++i) {
                // Passive split-coil RLC resonance + 250k / 47 nF tone rolloff.
                float y = m_toneLp.step(m_puRlc.step(buf[i]));
                if (m_tap == Sound)
                    y = 0.72f * m_ampCab.step(y, drive);
                out[off + i] += y;
                peak = std::max(peak, std::fabs(y));
            }
            m_outLevel = std::max(peak, m_outLevel * std::exp(-float(k) / (0.015f * m_rate)));

            if (!anyString && m_outLevel < 1e-5f) {
                if (++m_quiet > 12)
                    m_live = false;
            } else {
                m_quiet = 0;
            }
        }
    }

private:
    // Passive Fender P-Bass pickup RLC + 250kΩ audio-taper / 47 nF tone control:
    //   tone = 0.0: rolled all the way down (warm Motown flatwound dub, ~380 Hz)
    //   tone = 0.5: classic mid-open P-Bass (~1.15 kHz warm woody shoulder)
    //   tone = 1.0: wide open (~3.5 kHz Alnico split-coil resonance, Q ~1.9)
    void updateToneCircuit(float tone) {
        tone = clampf(tone, 0.0f, 1.0f);
        // Audio-taper pot curve: smooth perceptual brightness from dark wool to open chime.
        const double taper = std::pow(double(tone), 1.45);
        const double rlcHz = 480.0 * std::pow(3500.0 / 480.0, taper);
        const double rlcQ = 0.72 + 1.25 * taper * double(tone);
        m_puRlc.lowpass(rlcHz, rlcQ, m_rate);
        // Single-pole passive RC tone pot rolloff (6 dB/oct: 280 Hz closed → 9.5 kHz open).
        const float rcHz = 280.0f * std::pow(9500.0f / 280.0f, float(taper));
        m_toneLp.set(rcHz, m_rate);
    }

    float m_rate = 48000.0f;
    Rng m_rng{0x50BA55u};
    StringVoice m_voice[2];
    int m_activeSlot = 0;
    Biquad m_puRlc;
    OnePoleLp m_toneLp;
    BassAmpCab m_ampCab;
    Smooth m_toneSm, m_driveSm;
    float m_toneTarget = 0.5f;
    float m_spot = 0.3f;
    float m_mute = 0.0f;
    float m_slap = 0.0f;
    float m_extraDrive = 0.0f;
    float m_outLevel = 0.0f;
    int m_quiet = 0;
    bool m_live = false;
    Tap m_tap = Sound;
};

} // namespace tf::pbass
