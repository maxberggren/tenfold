#pragma once

// The orchestral kit: the percussion section of a film score, each
// instrument simulated as it is built, in a scoring stage of its own.
//
//   near row   concert bass drum, snare (snares on), snare with the snares
//              off, shime-daiko
//   second     braam (held: it sustains), ka (a bachi on a taiko's rim),
//              nagado-daiko, o-daiko
//   third      three pedal timpani (32", 29", 23"), concert toms (three
//              of them across the pad, low to high)
//   far row    crash cymbal (stick), suspended cymbal (yarn mallets),
//              tubular bells, clash cymbals (a pair, crashed)
//
// The drums are ideal circular membranes made real: each mode (m,n) sits at
// the Bessel zero j_mn of a head of radius a, tension T and areal density
// sigma, then is
//   * air-loaded: the air the head pushes adds mass, more to the low modes
//     than the high ones (beta_mn = chi * rho * a / sigma * j_mn^-p), which
//     is what turns a timpani's (1,1), (2,1), (3,1), (4,1) from the ideal
//     1 : 1.34 : 1.66 : 1.98 into the 1 : 1.5 : 2 : 2.5 of a harmonic
//     series (Rossing, Fletcher & Rossing ch. 18);
//   * stiffened by enclosed air: the kettle (or the air between a two-
//     headed drum's heads) resists the axisymmetric modes' volume change.
//     Two heads coupled through the air split each (0,n) into a pair, one
//     in phase and one against: the bass drum's and the taiko's beating;
//   * damped by the head's own losses (Q) and by radiation, which takes a
//     monopole (0,n) fast and the multipoles slowly, (ka)^(2m+2);
//   * struck by a mallet: a half-sine force pulse whose length follows
//     Hertz's law (harder hits are shorter, so brighter), at a point on the
//     head (the mode shapes J_m(j r/a) cos m theta weight each mode);
//   * stretched by its own amplitude: a loud hit raises the tension, so
//     the pitch starts high and falls as the drum rings (Kirchhoff-Carrier).
//
// A struck drum is one drum: hit it again while it rings and the new
// stroke goes into the same modes, as on the real head, so repeats never
// click and a roll builds. A held pad's roll is a real mallet roll: the
// voice plays its own alternating strokes at the instrument's roll speed
// (a timpani roll 10-14 a second, the snare's buzz roll three bounces a
// stroke), each hand a little apart in time, force and spot, for as long
// as the page's roll keeps going; pressure swells it, and on the timpani
// sliding sideways moves the pedal (a glissando).
//
// The cymbals are bronze plates: a bank of low modes struck by the stick
// or mallet, whose energy, past a threshold, cascades into a dense bank of
// high modes (wave turbulence, Touze/Chaigne): soft mallets bloom, a roll
// swells into a roar. The tubular bells are free-free tubes (Euler-
// Bernoulli: beta_n^2), whose 4th, 5th and 6th modes (2 : 3 : 4) make
// the strike note an octave under the 4th. The braam is the cinema set's
// (risers.h): two saws a note, root, fifth and octave, through a filter
// that opens with its swell and a drive that blares.
//
// Everything is allocation-free after init(), deterministic per hit.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>

#include "dsp.h"

namespace tf::orchestral {

// The instruments, in drums::Pad order (so pad == instrument).
enum Instrument : int {
    BassDrum = 0, Snare, SnareOff, Shime,
    Braam, Ka, Nagado, Odaiko,
    TimpLo, TimpMid, TimpHi, Toms,
    Crash, SusCym, Bells, Clash,
    kInstruments
};

inline const char *instrumentName(int i) {
    static const char *names[kInstruments] = {"bass drum", "snare",   "snare off", "shime",
                                              "braam",     "ka",      "nagado",    "o-daiko",
                                              "timp lo",   "timp mid", "timp hi",  "toms",
                                              "crash",     "sus cym", "bells",     "clash"};
    return names[std::clamp(i, 0, kInstruments - 1)];
}

// Which of the three concert toms a hit lands on: across the pad, low to high.
inline int tomOf(float sx) { return sx < 0.36f ? 0 : sx < 0.67f ? 1 : 2; }

struct HitSpec {
    int pad = BassDrum;
    float vel = 0.8f;
    float sx = 0.5f, sy = 0.5f;
    float hz = 0.0f;   // the note, for the timpani, toms, bells and braam (0: the drum's own)
    float semis = 0.0f;
    float decay = 0.0f; // octaves of ring, -3..3
    float tone = 0.0f;  // the mallet: -1 soft .. 1 hard
    float trim = 1.0f;
    float roll = 0.0f;  // > 0: a step of a held roll, this many seconds after the last
    int id = 0;         // the braam's finger, held until off(id); 0 a hit that lets go itself
    float hold = 0.0f;  // the braam's hit: seconds held
};

namespace detail {

constexpr float kRho = 1.2f, kC = 343.0f;
// The air loading's two constants, fitted so that a 26" timpani's (m,1)
// series lands on Rossing's 1 : 1.50 : 1.98 : 2.44 : 2.94, then used for
// every drum.
constexpr float kChi = 5.8f, kAirP = 1.1f;

// Bessel zeros j_mn, m = 0..7, n = 1..4.
inline constexpr float kJ[8][4] = {
    {2.40483f, 5.52008f, 8.65373f, 11.79153f},  {3.83171f, 7.01559f, 10.17347f, 13.32369f},
    {5.13562f, 8.41724f, 11.61984f, 14.79595f}, {6.38016f, 9.76102f, 13.01520f, 16.22347f},
    {7.58834f, 11.06471f, 14.37254f, 17.61597f}, {8.77148f, 12.33860f, 15.70017f, 18.98013f},
    {9.93611f, 13.58929f, 17.00382f, 20.32079f}, {11.08637f, 14.82127f, 18.28758f, 21.64154f}};

// J_m(x) by its power series, in double: exact enough to x = 22 for m <= 8.
inline double besselJ(int m, double x) {
    const double h = 0.5 * x, h2 = h * h;
    double term = 1.0;
    for (int k = 1; k <= m; ++k)
        term *= h / double(k);
    double sum = term;
    for (int k = 1; k < 120; ++k) {
        term *= -h2 / (double(k) * double(k + m));
        sum += term;
        if (std::fabs(term) < 1e-14 * (std::fabs(sum) + 1e-30))
            break;
    }
    return sum;
}

struct ModeId {
    float j;
    uint8_t m, n;
};

// The membrane's modes, lowest first: every zero of J_0 … J_15 under
// 36 (to about 15 times the (0,1)), found by bisection once (Section::init
// asks for them, off the audio thread). The first 32 agree with kJ.
constexpr int kMaxMembraneModes = 120;
inline const ModeId *sortedModes() {
    static const auto table = [] {
        std::array<ModeId, 200> t{};
        int c = 0;
        for (int m = 0; m < 16; ++m) {
            int nth = 0;
            double x0 = std::max(0.5, double(m) * 0.9), f0 = besselJ(m, x0);
            for (double x = x0 + 0.02; x < 36.0 && c < 200; x += 0.02) {
                const double f = besselJ(m, x);
                if ((f0 < 0) != (f < 0)) {
                    double a = x - 0.02, b = x, fa = f0;
                    for (int it = 0; it < 50; ++it) {
                        const double mid = 0.5 * (a + b), fm = besselJ(m, mid);
                        if ((fa < 0) != (fm < 0))
                            b = mid;
                        else
                            a = mid, fa = fm;
                    }
                    t[size_t(c++)] = {float(0.5 * (a + b)), uint8_t(m), uint8_t(++nth)};
                }
                f0 = f;
            }
        }
        std::sort(t.begin(), t.begin() + c, [](const ModeId &a, const ModeId &b) { return a.j < b.j; });
        for (int k = c; k < 200; ++k)
            t[size_t(k)] = {1e9f, 0, 0};
        return t;
    }();
    return table.data();
}

inline float decayMul(float seconds, float rate) { return std::exp(-1.0f / (std::max(seconds, 1e-4f) * rate)); }

// A PolyBLEP saw for the braam.
inline float polyBlep(float t, float dt) {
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

} // namespace detail

// How a drum is built. Lengths in metres, densities in kg/m^2, volumes in m^3.
struct DrumDef {
    float a = 0.33f;          // head radius
    float sigma = 0.262f;     // batter's areal density
    float volume = 0.0f;      // enclosed air: the kettle, or between two heads (0: open)
    bool twoHeads = false;
    float sigma2 = 0.262f;    // the second head's
    float ratio2 = 1.06f;     // its (1,1) over the batter's, each alone
    float air = 1.0f;         // the air loading's share (an open shell lets the air round the head's back)
    float reso = 0.25f;       // how much of the batter's strike reaches the second head's own modes
    int principalM = 1, principalN = 1; // the mode the drum is tuned by
    float hz = 150.0f;        // and where it sits at rest
    float q = 300.0f;         // head losses
    float rad = 0.25f;        // radiation damping's scale
    int modes = 16;           // batter modes
    float contact = 0.002f;   // mallet contact at ff, seconds
    float spot = 0.72f;       // where it is struck, of the radius, at the pad's middle
    float spotNear = 0.25f, spotFar = 0.93f; // at the pad's near and far edge
    float stick = 0.0f;       // the mallet's own click (stick on head)
    float stickHz = 3000.0f;
    float glide = 0.012f;     // pitch raised by a ff hit's own amplitude
    float mic = 0.2f;         // pickup tilt: (f / principal)^mic
    float rollRate = 12.0f;   // strokes a second in a roll
    float bounces = 0.0f;     // a buzz roll's extra bounces a stroke
    float shellHz[3] = {0, 0, 0}, shellAmp[3] = {0, 0, 0}, shellT60[3] = {0, 0, 0};
    float level = 1.0f, pan = 0.0f, send = 0.3f;
};

inline const DrumDef &drumDef(int inst) {
    static const auto defs = [] {
        std::array<DrumDef, kInstruments> d{};
        // A 36" x 18" concert bass drum (gran cassa): two Mylar heads, the
        // carry head a little higher, struck a third of the way out with a
        // big lambswool beater. Its (0,1) splits round 40 Hz.
        {
            DrumDef &b = d[BassDrum];
            b.a = 0.457f; b.sigma = 0.26f; b.volume = 0.30f; b.twoHeads = true; b.sigma2 = 0.26f;
            b.ratio2 = 1.07f; b.reso = 0.35f; b.hz = 78.0f; b.q = 70.0f; b.rad = 0.22f; b.modes = 40;
            b.contact = 0.0085f; b.spot = 0.36f; b.spotNear = 0.05f; b.spotFar = 0.8f; b.stick = 0.08f; b.stickHz = 700.0f;
            b.glide = 0.035f; b.mic = 0.0f; b.rollRate = 12.0f;
            b.shellHz[0] = 180.0f; b.shellAmp[0] = 0.05f; b.shellT60[0] = 0.12f;
            b.level = 16.2f; b.pan = 0.22f; b.send = 0.55f;
        }
        // A 14" x 6.5" concert snare: coated batter, a thin snare-side head
        // tuned higher, wires against it. Struck with sticks.
        {
            DrumDef &s = d[Snare];
            s.a = 0.178f; s.sigma = 0.36f; s.volume = 0.0164f; s.twoHeads = true; s.sigma2 = 0.095f;
            s.ratio2 = 1.45f; s.reso = 0.5f; s.hz = 400.0f; s.q = 300.0f; s.rad = 0.3f; s.modes = 64;
            s.contact = 0.00045f; s.spot = 0.45f; s.spotNear = 0.05f; s.spotFar = 0.92f; s.stick = 0.5f; s.stickHz = 3600.0f;
            s.glide = 0.02f; s.mic = 0.35f; s.rollRate = 8.0f; s.bounces = 3.0f;
            s.shellHz[0] = 1010.0f; s.shellAmp[0] = 0.08f; s.shellT60[0] = 0.08f;
            s.shellHz[1] = 1720.0f; s.shellAmp[1] = 0.05f; s.shellT60[1] = 0.05f;
            s.level = 0.757f; s.pan = 0.08f; s.send = 0.55f;
        }
        // The same drum with the snares thrown off: the snare head rings,
        // undamped by the wires, and single strokes roll open.
        d[SnareOff] = d[Snare];
        d[SnareOff].rollRate = 15.0f;
        d[SnareOff].bounces = 0.0f;
        d[SnareOff].pan = 0.12f;
        d[SnareOff].level = 0.71f;
        // Shime-daiko: a small roped drum of thick cowhide, very tight, struck
        // with thin bachi: a high, dry crack.
        {
            DrumDef &s = d[Shime];
            s.a = 0.15f; s.sigma = 1.2f; s.volume = 0.0106f; s.twoHeads = true; s.sigma2 = 1.2f; s.ratio2 = 1.03f;
            s.reso = 0.3f; s.principalM = 0; s.hz = 430.0f; s.q = 55.0f; s.rad = 0.3f; s.modes = 56;
            s.contact = 0.00035f; s.spot = 0.3f; s.spotNear = 0.05f; s.spotFar = 0.85f; s.stick = 0.55f; s.stickHz = 2600.0f;
            s.glide = 0.02f; s.mic = 0.3f; s.rollRate = 20.0f;
            s.shellHz[0] = 1350.0f; s.shellAmp[0] = 0.12f; s.shellT60[0] = 0.05f;
            s.level = 0.676f; s.pan = 0.34f; s.send = 0.5f;
        }
        // Nagado-daiko (chu-daiko): a 1.6 shaku keyaki barrel, two tacked
        // cowhide heads, struck in the middle with thick bachi.
        {
            DrumDef &n = d[Nagado];
            n.a = 0.24f; n.sigma = 1.6f; n.volume = 0.09f; n.twoHeads = true; n.sigma2 = 1.6f; n.ratio2 = 1.04f;
            n.reso = 0.35f; n.principalM = 0; n.hz = 128.0f; n.q = 70.0f; n.rad = 0.28f; n.modes = 48;
            n.contact = 0.0011f; n.spot = 0.16f; n.spotNear = 0.0f; n.spotFar = 0.8f; n.stick = 0.25f; n.stickHz = 1800.0f;
            n.glide = 0.05f; n.mic = 0.1f; n.rollRate = 16.0f;
            n.shellHz[0] = 420.0f; n.shellAmp[0] = 0.08f; n.shellT60[0] = 0.09f;
            n.shellHz[1] = 870.0f; n.shellAmp[1] = 0.05f; n.shellT60[1] = 0.06f;
            n.level = 2.23f; n.pan = -0.16f; n.send = 0.55f;
        }
        // O-daiko: a 3 shaku drum on a stand, thick hide, huge bachi.
        {
            DrumDef &o = d[Odaiko];
            o.a = 0.45f; o.sigma = 2.2f; o.volume = 0.57f; o.twoHeads = true; o.sigma2 = 2.2f; o.ratio2 = 1.03f;
            o.reso = 0.4f; o.principalM = 0; o.hz = 58.0f; o.q = 60.0f; o.rad = 0.26f; o.modes = 48;
            o.contact = 0.0016f; o.spot = 0.2f; o.spotNear = 0.0f; o.spotFar = 0.8f; o.stick = 0.08f; o.stickHz = 1200.0f;
            o.glide = 0.07f; o.mic = -0.2f; o.rollRate = 11.0f;
            o.shellHz[0] = 230.0f; o.shellAmp[0] = 0.07f; o.shellT60[0] = 0.12f;
            o.level = 4.66f; o.pan = 0.0f; o.send = 0.55f;
        }
        // Pedal timpani: one Mylar head over a copper kettle, struck with
        // felt mallets a quarter of the way in from the rim.
        auto timp = [](float a, float volume, float rollRate, float pan, float level, float q) {
            DrumDef t;
            t.a = a; t.sigma = 0.262f; t.volume = volume; t.hz = 120.0f; t.q = q; t.rad = 0.25f; t.modes = 40;
            t.contact = 0.0021f; t.spot = 0.72f; t.spotNear = 0.04f; t.spotFar = 0.94f; t.stick = 0.03f; t.stickHz = 900.0f;
            t.glide = 0.012f; t.mic = 0.25f; t.rollRate = rollRate;
            t.level = level; t.pan = pan; t.send = 0.55f;
            return t;
        };
        d[TimpLo] = timp(0.406f, 0.14f, 10.5f, -0.36f, 4.01f, 250.0f);
        d[TimpMid] = timp(0.368f, 0.11f, 12.0f, -0.18f, 7.63f, 480.0f);
        d[TimpHi] = timp(0.292f, 0.06f, 13.5f, 0.0f, 11.3f, 620.0f);
        // Concert toms: single-headed, open below, struck with sticks.
        {
            DrumDef &t = d[Toms];
            t.a = 0.165f; t.sigma = 0.3f; t.volume = 0.0f; t.air = 0.5f; t.principalM = 0; t.hz = 140.0f; t.q = 120.0f; t.rad = 0.3f;
            t.modes = 56; t.contact = 0.0006f; t.spot = 0.45f; t.spotNear = 0.05f; t.spotFar = 0.9f; t.stick = 0.25f;
            t.stickHz = 2400.0f; t.glide = 0.045f; t.mic = 0.25f; t.rollRate = 15.0f;
            t.shellHz[0] = 520.0f; t.shellAmp[0] = 0.06f; t.shellT60[0] = 0.07f;
            t.level = 1.79f; t.pan = 0.3f; t.send = 0.55f;
        }
        return d;
    }();
    return defs[size_t(std::clamp(inst, 0, kInstruments - 1))];
}

// The radius of each concert tom (16", 13", 10").
inline float tomRadius(int tom) {
    static const float a[3] = {0.203f, 0.165f, 0.127f};
    return a[std::clamp(tom, 0, 2)];
}

// The scoring stage: a big hall (T60 about 2.6 s mid, shorter in the
// highs, a little longer in the lows), 22 ms of predelay, early reflections
// off the stage's walls, and an eight-line feedback delay network with a
// Hadamard mix, two lines slowly modulated so drums don't ring metallic.
class Hall {
public:
    static constexpr int kLines = 8;
    static constexpr int kTaps = 12;

    void init(float rate) {
        m_rate = rate;
        m_pre.init(size_t(0.1f * rate) + 8);
        static const float ms[kLines] = {23.3f, 29.9f, 36.1f, 43.7f, 51.1f, 58.9f, 66.7f, 75.1f};
        for (int i = 0; i < kLines; ++i) {
            m_len[i] = ms[i] * 0.001f * rate;
            m_line[i].init(size_t(m_len[i] + 0.002f * rate) + 8);
        }
        static const float ap[4] = {4.7f, 3.6f, 12.7f, 9.3f};
        static const float apg[4] = {0.72f, 0.70f, 0.62f, 0.60f};
        for (int i = 0; i < 4; ++i) {
            m_apL[i].init(uint32_t(ap[i] * 0.001f * rate), apg[i]);
            m_apR[i].init(uint32_t(ap[i] * 1.09f * 0.001f * rate), apg[i]);
        }
        m_hp.set(45.0f, 0.7f, rate);
        m_sideHp.set(120.0f, 0.7f, rate);
        m_hpR.set(45.0f, 0.7f, rate);
        m_lp.set(9000.0f, rate);
        m_lpR.set(9000.0f, rate);
        set(2.6f);
        clear();
    }

    void set(float t60) {
        for (int i = 0; i < kLines; ++i) {
            // Per-line gain for the mid T60; the loop's one-pole takes the
            // highs down faster (about 1.3 s at 8 kHz).
            m_g[i] = std::pow(10.0f, -3.0f * m_len[i] / (t60 * m_rate));
            m_damp[i].set(11000.0f, m_rate);
        }
    }

    void clear() {
        m_pre.clear();
        for (auto &l : m_line)
            l.clear();
        for (int i = 0; i < 4; ++i) {
            m_apL[i].d.clear();
            m_apR[i].d.clear();
        }
        m_hp.reset();
        m_sideHp.reset();
        m_hpR.reset();
        m_lp.y = m_lpR.y = 0.0f;
        for (auto &d : m_damp)
            d.y = 0.0f;
        m_energy = 0.0f;
        m_awake = false;
        m_ph = 0.0f;
    }

    bool awake() const { return m_awake; }

    // Adds the hall's answer to sendL/R into outL/R.
    void process(const float *inL, const float *inR, float *outL, float *outR, int n) {
        float inPeak = 0.0f;
        for (int i = 0; i < n; ++i)
            inPeak = std::max({inPeak, std::fabs(inL[i]), std::fabs(inR[i])});
        if (inPeak > 1e-7f)
            m_awake = true;
        if (!m_awake)
            return;
        const float pre = 0.014f * m_rate;
        // The stage's early reflections, thickening and falling away to 80 ms
        // as the tail takes over.
        static const float erMsL[kTaps] = {9.0f, 13.7f, 17.9f, 22.3f, 27.1f, 31.9f, 37.3f, 43.1f, 49.7f, 57.1f, 66.3f, 78.1f};
        static const float erMsR[kTaps] = {10.3f, 12.9f, 19.1f, 24.7f, 28.3f, 34.1f, 39.9f, 46.1f, 52.3f, 60.7f, 69.1f, 79.3f};
        static const float erG[kTaps] = {0.34f, 0.31f, 0.29f, 0.27f, 0.25f, 0.23f, 0.21f, 0.19f, 0.17f, 0.15f, 0.13f, 0.11f};
        const float phInc = 0.37f / m_rate;
        float outPeak = 0.0f;
        for (int i = 0; i < n; ++i) {
            const float xl = m_lp.step(m_hp.step(inL[i]).high);
            const float xr = m_lpR.step(m_hpR.step(inR[i]).high);
            m_pre.push(0.5f * (xl + xr));
            // (The stage's side stays in the early reflections.)
            const float side = 0.5f * (xl - xr);
            float el = 0.0f, er = 0.0f;
            for (int k = 0; k < kTaps; ++k) {
                el += erG[k] * m_pre.tap(uint32_t(erMsL[k] * 0.001f * m_rate));
                er += erG[k] * m_pre.tap(uint32_t(erMsR[k] * 0.001f * m_rate));
            }
            const float mid = m_pre.read(pre);
            float dl = mid + side, dr = mid - side;
            for (int k = 0; k < 4; ++k) {
                dl = m_apL[k].step(dl);
                dr = m_apR[k].step(dr);
            }
            m_ph += phInc;
            if (m_ph >= 1.0f)
                m_ph -= 1.0f;
            const float mod = 0.0006f * m_rate * std::sin(kTwoPi * m_ph);
            float y[kLines];
            for (int k = 0; k < kLines; ++k) {
                const float d = m_len[k] + (k == 1 ? mod : k == 6 ? -mod : 0.0f);
                y[k] = m_damp[k].step(m_line[k].read(d)) * m_g[k];
            }
            // Hadamard 8: three butterfly stages, scaled by 1/sqrt(8).
            for (int s = 1; s < kLines; s <<= 1)
                for (int k = 0; k < kLines; k += 2 * s)
                    for (int j = k; j < k + s; ++j) {
                        const float a = y[j], b = y[j + s];
                        y[j] = a + b;
                        y[j + s] = a - b;
                    }
            constexpr float norm = 0.35355339f;
            for (int k = 0; k < kLines; ++k)
                m_line[k].push(y[k] * norm + ((k & 1) ? dr : dl) * 0.5f);
            const float tl = (y[0] + y[2] + y[4] + y[6]) * norm;
            const float tr = (y[1] + y[3] + y[5] + y[7]) * norm;
            // (The diffused input itself fills the moment before the tail.)
            const float ol = 0.6f * el + 0.25f * dl + 1.0f * tl, orr = 0.6f * er + 0.25f * dr + 1.0f * tr;
            // The hall's lows stay in the middle: below about 120 Hz its
            // left and right are one, so a summed mix keeps its boom.
            const float hm = 0.5f * (ol + orr), hs = m_sideHp.step(0.5f * (ol - orr)).high;
            outL[i] += hm + hs;
            outR[i] += hm - hs;
            outPeak = std::max({outPeak, std::fabs(ol), std::fabs(orr)});
        }
        m_energy = std::max(m_energy * 0.97f, std::max(inPeak, outPeak));
        if (m_energy < 2e-6f)
            clear();
    }

private:
    float m_rate = 48000.0f;
    Delay m_pre;
    Delay m_line[kLines];
    float m_len[kLines] = {};
    float m_g[kLines] = {};
    OnePoleLp m_damp[kLines];
    Allpass m_apL[4], m_apR[4];
    Svf m_hp, m_hpR, m_sideHp;
    OnePoleLp m_lp, m_lpR;
    float m_energy = 0.0f, m_ph = 0.0f;
    bool m_awake = false;
};

// One instrument of the section: a drum, a cymbal, a set of tubular bells
// or the ka, as a bank of modes driven by its strokes. (The braam is its own.)
struct Voice {
    static constexpr int kModes = 160;
    static constexpr int kSub = 16; // samples between control updates
    static constexpr int kQueue = 8;
    enum Kind : uint8_t { Membrane, Cymbal, Tube, Wood };

    bool active = false;
    int inst = BassDrum;
    int sub = 0;  // the tom
    Kind kind = Membrane;
    uint32_t serial = 0;
    float rate = 48000.0f;
    int delay = 0;
    double clock = 0; // samples this voice has run
    float noteHz = 0, semis = 0;

    // The modes, as complex one-pole resonators z <- p z + drive.
    int n = 0;
    int nGlide = 0;             // the first nGlide modes move with pitch (the membrane's); the rest are shell or bar
    alignas(32) float zr[kModes] = {}, zi[kModes] = {};
    alignas(32) float pr[kModes] = {}, pim[kModes] = {};
    alignas(32) float dw[kModes] = {};   // this stroke's drive (shape at the spot, times pickup)
    alignas(32) float nw[kModes] = {};   // a cymbal's high modes: driven by the cascade's noise
    alignas(32) float ww[kModes] = {};   // the snare head's share, for the wires
    float hz[kModes] = {}, radius[kModes] = {};
    float shapeM[kModes] = {}, shapeJ[kModes] = {}; // the mode's m and j (membranes)
    float pick[kModes] = {}, norm[kModes] = {};
    float glideNow = 1.0f, glideApplied = 1.0f;
    float pitchNow = 0, pitchTarget = 0; // semitones: the pedal
    float energyRef = 1e-9f, energy = 0;
    float tensionAmp = 0, tensionFade = 1;

    // The strokes still to come: a stroke's own pulse, a buzz's bounces,
    // the second plate of a pair.
    struct Pulse {
        double at;   // in the voice's samples
        float len;   // samples
        float amp;
    };
    Pulse queue[kQueue] = {};
    int queued = 0;
    // The pulse being applied.
    float pulseLen = 0, pulsePos = 0, pulseAmp = 0;

    // The mallet's own click.
    float clickEnv = 0, clickMul = 0, clickAmp = 0;
    Svf clickBp, outHp;
    // Snare wires.
    bool wires = false;
    float wireGate = 0, wireEnv = 0, wireRise = 0, wireFall = 0, wireAmp = 0;
    Svf wireBp, wireHp, wireLp;
    // Cymbals: the cascade.
    float cascade = 0, cascadeK = 0, cascadeTh = 0, cascadeRise = 0, cascadeFall = 0, cascadeFull = 1;
    int nLow = 0; // modes below this are the low bank
    Svf airLp;
    float airAmp = 0, airEnv = 0, airMul = 0;

    // A roll.
    bool rolling = false;
    double rollUntil = 0, nextStroke = 0;
    float rollVel = 0, rollTarget = 0, rollRate = 12, rollStepRate = 0;
    int hand = 0;
    float handBias = 1.0f;
    double lastStep = -1e9;

    float lastVel = 0.8f;
    int strokes = 0; // struck since it began (a roll's included)
    float tone = 0, decayScale = 1, sx = 0.5f, sy = 0.5f;
    float gain = 1, gl = 0.7071f, gr = 0.7071f, send = 0.3f, trim = 1;
    float fade = 1, fadeMul = 1;
    float level = 0;
    Rng rng;

    const DrumDef *def = nullptr;
    DrumDef local; // the tom's own (its radius)

    void release(float seconds) { fadeMul = std::min(fadeMul, detail::decayMul(seconds, rate)); }
    bool releasing() const { return fadeMul < 1.0f; }

    // --- set up -------------------------------------------------------------

    void begin(const HitSpec &s, float rate_, int delaySamples, uint32_t seed) {
        rate = rate_;
        active = true;
        inst = s.pad;
        sub = inst == Toms ? tomOf(s.sx) : 0;
        serial = seed;
        delay = delaySamples;
        clock = 0;
        // (A song file may say anything: each instrument keeps to the notes it can sound.)
        const float lo = inst == Bells ? 150.0f : inst == Toms ? 60.0f : 35.0f;
        const float hi = inst == Bells ? 1500.0f : inst == Toms ? 500.0f : 420.0f;
        noteHz = std::isfinite(s.hz) && s.hz > 0 ? clampf(s.hz, lo, hi) : 0.0f;
        semis = std::isfinite(s.semis) ? clampf(s.semis, -24.0f, 24.0f) : 0.0f;
        pitchNow = pitchTarget = 0;
        glideNow = glideApplied = 1.0f;
        energy = 0;
        energyRef = 1e-9f;
        queued = 0;
        pulseLen = pulsePos = pulseAmp = 0;
        clickEnv = clickAmp = 0;
        wires = false;
        wireEnv = wireGate = 0;
        cascade = cascadeK = 0;
        airAmp = airEnv = 0;
        rolling = false;
        rollVel = rollTarget = 0;
        nextStroke = rollUntil = 0;
        rollStepRate = 0;
        tensionAmp = 0;
        hand = 0;
        handBias = 1.0f;
        lastStep = -1e9;
        strokes = 0;
        fade = 1;
        fadeMul = 1;
        level = 0;
        n = nGlide = nLow = 0;
        rng = Rng(seed * 2654435761u + 0x51ED27u);
        decayScale = std::exp2(clampf(s.decay, -3.0f, 3.0f));
        tone = clampf(s.tone, -1.0f, 1.0f);
        for (int k = 0; k < kModes; ++k) {
            zr[k] = zi[k] = dw[k] = nw[k] = ww[k] = 0;
            pr[k] = pim[k] = 0;
        }
        if (inst == Crash || inst == SusCym || inst == Clash)
            buildCymbal();
        else if (inst == Bells)
            buildBells();
        else if (inst == Ka)
            buildKa();
        else
            buildMembrane();
        // (Below the lowest mode nothing radiates: no subsonic push.)
        outHp.set(25.0f, 0.7f, rate);
        outHp.reset();
        place();
    }

    void place() {
        float pan = def ? def->pan : 0.0f;
        switch (inst) {
        case Toms: pan = 0.12f + 0.2f * float(sub); break;
        case Crash: pan = 0.42f; break;
        case SusCym: pan = -0.3f; break;
        case Bells: pan = -0.46f; break;
        case Clash: pan = 0.3f; break;
        case Ka: pan = -0.22f; break;
        default: break;
        }
        pan = clampf(pan, -0.9f, 0.9f);
        gl = std::sqrt(0.5f * (1.0f - pan));
        gr = std::sqrt(0.5f * (1.0f + pan));
    }

    void setPole(int k, float f, float t60) {
        f = std::min(f, rate * 0.45f);
        hz[k] = f;
        radius[k] = std::exp(-6.9078f / (std::max(t60, 0.002f) * rate));
        const float w = kTwoPi * f / rate;
        pr[k] = radius[k] * std::cos(w);
        pim[k] = radius[k] * std::sin(w);
    }

    void buildMembrane() {
        using namespace detail;
        if (inst == Toms) {
            local = drumDef(Toms);
            local.a = tomRadius(sub);
            local.hz = 0;
            def = &local;
        } else {
            def = &drumDef(inst);
        }
        const DrumDef &d = *def;
        kind = Membrane;
        static const float tomHz[3] = {105.0f, 140.0f, 190.0f};
        const float principal = noteHz > 0 ? noteHz : inst == Toms ? tomHz[sub] : d.hz;
        const ModeId *ids = sortedModes();
        const int modes = std::min(d.modes, kMaxMembraneModes);
        // The tension that puts the principal mode on its frequency. With
        // two heads the axisymmetric principal is the in-phase mode, which
        // moves no air between them; alone over a kettle it feels the cavity.
        auto beta = [&](float j, float sigma) { return d.air * kChi * kRho * d.a / sigma * std::pow(j, -kAirP); };
        auto cavity = [&](float j, float volume) {
            // rho c^2 / V times (integral of the mode)^2 over its norm: 4 pi a^2 / j^2.
            return volume > 0 ? kRho * kC * kC / volume * 4.0f * kPi * d.a * d.a / (j * j) : 0.0f;
        };
        const float jp = kJ[d.principalM][d.principalN - 1];
        const float wp = kTwoPi * principal;
        float kav = (d.principalM == 0 && !d.twoHeads) ? cavity(jp, d.volume) : 0.0f;
        const float tension = std::max(50.0f, (wp * wp * d.sigma * (1.0f + beta(jp, d.sigma)) - kav) /
                                                  ((jp / d.a) * (jp / d.a)));
        const float t2 = tension * (d.sigma2 / d.sigma) * d.ratio2 * d.ratio2 *
                         (1.0f + beta(kJ[1][0], d.sigma2)) / (1.0f + beta(kJ[1][0], d.sigma));
        tensionUsed = tension;

        auto damping = [&](float f, int m, float sigma, float b) {
            const float ka = kTwoPi * f / kC * d.a;
            // A multipole of order m radiates as (ka)^(2m+2) / ((2m+1)!!)^2
            // while it is small against the wavelength.
            double dfact = 1.0;
            for (int q = 3; q <= 2 * m + 1; q += 2)
                dfact *= double(q);
            const float cm = float(std::min(1e30, 2.0 * dfact * dfact * (m > 0 ? 8.0 : 1.0)));
            auto multipole = [&](float x) {
                const float kp = std::pow(x, 2.0f * float(m + 1));
                return kp / (cm + kp);
            };
            float eta = multipole(ka);
            // Past the multipole regime the head's waves are still slower than
            // sound (c_m = sqrt(T / sigma(1 + beta)) of 100-200 m/s): they
            // radiate only from the rim, the efficiency falling to (c_m/c)^2/2.
            const float ka0 = float(m + 1);
            if (ka > ka0) {
                const float cmem = std::sqrt(tension / (sigma * (1.0f + b)));
                const float etaMax = 0.5f * (cmem / kC) * (cmem / kC);
                const float eta0 = multipole(ka0);
                if (eta0 > etaMax)
                    eta = etaMax + (eta0 - etaMax) * (ka0 / ka) * (ka0 / ka);
            }
            const float g = kPi * f / d.q + d.rad * eta * kRho * kC / (sigma * (1.0f + b));
            return std::pair<float, float>{6.9078f / g, eta};
        };
        auto pickup = [&](float f, float eta) {
            return std::sqrt(eta + 0.06f) * std::pow(std::max(f, 1.0f) / principal, d.mic);
        };
        n = 0;
        for (int i = 0; i < modes && n < kModes - 12; ++i) {
            const ModeId &id = ids[i];
            const int m = id.m;
            const float j = id.j;
            const float k2 = (j / d.a) * (j / d.a);
            const double nm = std::pow(besselJ(m + 1, j), 2) / (m == 0 ? 1.0 : 2.0);
            if (m == 0 && d.twoHeads && d.volume > 0) {
                // The two heads through the air between them: a 2 x 2
                // eigenproblem per axisymmetric mode, S = integral of the
                // mode, the coupling rho c^2 S^2 / V.
                const double c = double(cavity(j, d.volume));
                const double m1 = d.sigma * (1.0 + beta(j, d.sigma)), m2 = d.sigma2 * (1.0 + beta(j, d.sigma2));
                const double k1 = tension * k2, kk2 = t2 * k2;
                // [k1 + c, c; c, kk2 + c] x = w^2 [m1, 0; 0, m2] x
                const double A = (k1 + c) / m1, B = c / m1, C = c / m2, D = (kk2 + c) / m2;
                const double tr = A + D, det = A * D - B * C;
                const double disc = std::sqrt(std::max(0.0, tr * tr / 4.0 - det));
                const double w2[2] = {tr / 2.0 - disc, tr / 2.0 + disc};
                for (int e = 0; e < 2; ++e) {
                    // Eigenvector (1, x2): (A - w2) + B x2 = 0.
                    const double x2 = B != 0 ? -(A - w2[e]) / B : 0.0;
                    const double share = 1.0 / std::sqrt(1.0 + x2 * x2);
                    const float f = float(std::sqrt(std::max(1.0, w2[e])) / (2.0 * kPi));
                    // The lower of the pair moves the two heads the same way
                    // through space (one out, one in): no net volume, so it
                    // radiates as a dipole and rings on; the upper breathes
                    // as a monopole and dies fast.
                    auto [t60, eta] = damping(f, e == 0 ? 1 : 0, d.sigma, beta(j, d.sigma));
                    const float pk = pickup(f, eta);
                    addMembraneMode(f, t60, 0.0f, j, float(nm), pk * float(share), float(std::fabs(x2) * share));
                }
                continue;
            }
            float kav2 = (m == 0) ? cavity(j, d.volume) : 0.0f;
            const float b = beta(j, d.sigma);
            const float w2 = (tension * k2 + kav2) / (d.sigma * (1.0f + b));
            const float f = std::sqrt(std::max(1.0f, w2)) / kTwoPi;
            auto [t60, eta] = damping(f, m, d.sigma, b);
            // (On a kettle the (m,1) above the principal lose more to the
            // kettle's air and the bowl's edge than the radiation law gives:
            // Rossing's decays fall with m; without it the fifth outlasts the note.)
            const float series = (d.volume > 0 && !d.twoHeads && m > d.principalM && id.n == 1) ? std::pow(0.75f, float(m - d.principalM)) : 1.0f;
            addMembraneMode(f, t60 * series, float(m), j, float(nm), pickup(f, eta), 0.0f);
            // The principal's degenerate twin, split a little by the head's
            // unevenness, so a long note breathes.
            if (m > 0 && m == d.principalM && id.n == d.principalN) {
                addMembraneMode(f * 1.0035f, t60 * 0.95f, float(m), j, float(nm), pickup(f, eta) * 0.5f, 0.0f);
                twin = n - 1;
            }
            // The second head's own non-axisymmetric modes, which the strike
            // reaches only through the air and the shell.
            if (d.twoHeads && m > 0 && m <= 3 && id.n == 1) {
                const float b2 = beta(j, d.sigma2);
                const float f2 = std::sqrt(t2 * k2 / (d.sigma2 * (1.0f + b2))) / kTwoPi;
                auto [t602, eta2] = damping(f2, m, d.sigma2, b2);
                addMembraneMode(f2, t602, float(m), j, float(nm), pickup(f2, eta2) * d.reso, 1.0f);
                resoMode[m] = n - 1;
            }
        }
        nGlide = n;
        for (int s = 0; s < 3; ++s)
            if (d.shellHz[s] > 0) {
                const int k = n++;
                setPole(k, d.shellHz[s], d.shellT60[s] * decayScale);
                pick[k] = d.shellAmp[s];
                shapeM[k] = -1; // the shell: struck everywhere alike
            }
        for (int k = 0; k < n; ++k)
            baseHz[k] = hz[k], baseT60[k] = t60Of(k);
        wires = inst == Snare;
        if (wires) {
            // The wires damp the snare head they lie on.
            for (int k = 0; k < nGlide; ++k) {
                // (The snare head most, the batter through the air between them.)
                const float damp = ww[k] > 0.05f ? 0.4f : 0.65f;
                setPole(k, hz[k], baseT60[k] * damp);
                baseT60[k] *= damp;
            }
            wireBp.set(std::min(3000.0f, rate * 0.4f), 0.4f, rate);
            wireHp.set(700.0f, 0.7f, rate);
            wireLp.set(std::min(7000.0f, rate * 0.4f), 0.7f, rate);
            wireRise = 1.0f - std::exp(-1.0f / (0.0004f * rate));
            wireFall = 1.0f - std::exp(-1.0f / (0.03f * rate));
        }
        for (int k = 0; k < nGlide; ++k)
            if (int(shapeM[k]) == d.principalM && std::fabs(shapeJ[k] - kJ[d.principalM][d.principalN - 1]) < 1e-3f) {
                tensionFade = std::pow(radius[k], 2.0f * float(kSub));
                break;
            }
        rollRate = d.rollRate;
        gain = d.level;
        send = d.send;
    }

    float tensionUsed = 0;
    int twin = -1;
    int resoMode[4] = {-1, -1, -1, -1};
    float baseHz[kModes] = {}, baseT60[kModes] = {};
    float t60Of(int k) const { return -6.9078f / (std::log(std::max(radius[k], 1e-9f)) * rate); }

    void addMembraneMode(float f, float t60, float m, float j, float nm, float pk, float wireShare) {
        if (n >= kModes)
            return;
        const int k = n++;
        setPole(k, f, t60 * decayScale);
        shapeM[k] = m;
        shapeJ[k] = j;
        norm[k] = std::max(nm, 1e-6f);
        pick[k] = pk;
        ww[k] = wireShare;
    }

    void buildCymbal() {
        kind = Cymbal;
        def = &drumDef(Crash); // (for the shared fields: none used)
        // Low modes of a bronze plate, nearly evenly spaced as a thin
        // plate's are (its modal density is constant in frequency),
        // the high bank log-spaced 0.45-17 kHz, jittered the same way every
        // time: each cymbal is one cymbal.
        const bool crash = inst == Crash, sus = inst == SusCym;
        const float f1 = crash ? 228.0f : sus ? 176.0f : 196.0f;
        const float t0 = (crash ? 7.0f : sus ? 10.0f : 8.0f) * decayScale;
        Rng shape(crash ? 0xC1A5u : sus ? 0x5005u : 0xC1A6u);
        nLow = 24;
        n = 0;
        for (int k = 0; k < nLow; ++k) {
            const float f = f1 * std::pow(1.0f + 0.45f * float(k), 1.1f) * (1.0f + 0.035f * shape.bipolar());
            const int q = n++;
            // (A clash pair's lowest mode is damped by the hands and straps.)
            setPole(q, f, inst == Clash && k == 0 ? 0.6f * decayScale : t0 * std::pow(f1 / f, 0.45f));
            pick[q] = 2.0f * (0.6f + 0.4f * shape.unit()) / std::pow(float(k + 1), 0.25f) * (k == 0 ? 0.4f : 1.0f);
            shapeM[q] = float(k);
        }
        const int nHigh = 128;
        for (int k = 0; k < nHigh; ++k) {
            const float u = (float(k) + 0.5f * shape.unit()) / float(nHigh);
            const float f = 450.0f * std::pow(17000.0f / 450.0f, u);
            const int q = n++;
            setPole(q, f, (crash ? 3.5f : sus ? 5.0f : 4.2f) * decayScale * std::pow(1100.0f / std::max(f, 1100.0f), 0.35f));
            pick[q] = (0.5f + 0.5f * shape.unit()) * std::pow(f / 1100.0f, 0.3f);
            shapeM[q] = float(nLow + k);
        }
        nGlide = 0;
        // The cascade: past a threshold the low modes' energy feeds the
        // high bank (and leaves the low modes).
        cascadeK = crash ? 0.11f : sus ? 0.76f : 0.06f;
        cascadeTh = 0.06f;
        // (The low bank's energy after a full stroke, by which the cascade's
        // threshold is measured: a soft mallet puts in far less.)
        cascadeFull = crash ? 5.9f : sus ? 0.83f : 3.7f;
        cascadeRise = 1.0f - std::exp(-float(kSub) / ((sus ? 0.06f : 0.008f) * rate));
        cascadeFall = 1.0f - std::exp(-float(kSub) / (0.25f * rate));
        for (int k = nLow; k < n; ++k)
            nw[k] = pick[k];
        airLp.set(inst == Clash ? 260.0f : 400.0f, 0.8f, rate);
        rollRate = crash ? 16.0f : sus ? 12.5f : 12.0f;
        gain = crash ? 0.065f : sus ? 0.091f : 0.144f;
        send = crash ? 0.6f : sus ? 0.62f : 0.6f;
        for (int k = 0; k < n; ++k)
            baseHz[k] = hz[k], baseT60[k] = t60Of(k);
    }

    void buildBells() {
        kind = Tube;
        def = &drumDef(Crash);
        // Free-free bending modes, f ~ beta_n^2; the 4th, 5th and 6th fall
        // near 2 : 3 : 4, and the strike note is an octave under the 4th.
        static const float beta[9] = {4.7300f, 7.8532f, 10.9956f, 14.1372f, 17.2788f, 20.4204f, 23.5619f, 26.7035f, 29.8451f};
        const float note = noteHz > 0 ? noteHz : 392.0f;
        const float f4 = 2.0f * note;
        const float f1 = f4 / (beta[3] * beta[3] / (beta[0] * beta[0]));
        Rng shape(0xBE11u);
        n = 0;
        for (int k = 0; k < 9; ++k) {
            const float r = beta[k] * beta[k] / (beta[0] * beta[0]);
            // Shear and rotary inertia (Timoshenko) lower the high modes a little.
            const float f = f1 * r * (1.0f - 0.0009f * r) / (1.0f - 0.0009f * 8.9330f);
            if (f > rate * 0.42f)
                break;
            // Losses grow with frequency; the tube's lowest modes barely radiate.
            const float t60 = 9.5f * decayScale * std::pow(f4 / f, 0.7f);
            const float pk = (k < 2 ? 0.02f : k == 2 ? 0.15f : 1.0f) * std::pow(f4 / f, 0.15f);
            int q = n++;
            setPole(q, f, std::min(t60, 8.0f) * (k < 2 ? 0.3f : 1.0f));
            pick[q] = pk;
            shapeM[q] = 0;
            // The tube is never quite round: its modes come in close pairs.
            if (k >= 2 && k <= 7 && n < kModes) {
                q = n++;
                setPole(q, f * (1.0f + 0.0006f + 0.0003f * shape.unit()), std::min(t60, 8.0f) * 0.9f);
                pick[q] = pk * 0.45f;
                shapeM[q] = 0;
            }
        }
        nGlide = n;
        rollRate = 9.0f;
        gain = 2.17f;
        send = 0.6f;
        for (int k = 0; k < n; ++k)
            baseHz[k] = hz[k], baseT60[k] = t60Of(k);
    }

    void buildKa() {
        kind = Wood;
        def = &drumDef(Nagado);
        // The bachi on the nagado's rim (fuchi) and its keyaki shell: a few
        // short wooden modes, and the drum beneath, barely.
        static const float f[5] = {980.0f, 1450.0f, 2610.0f, 3640.0f, 128.0f};
        static const float a[5] = {0.8f, 1.0f, 0.4f, 0.25f, 0.04f};
        static const float t[5] = {0.06f, 0.045f, 0.032f, 0.022f, 0.25f};
        n = 0;
        for (int k = 0; k < 5; ++k) {
            const int q = n++;
            setPole(q, f[k] * std::exp2(semis / 12.0f), t[k] * decayScale);
            pick[q] = a[k];
            shapeM[q] = -1;
        }
        nGlide = 0;
        rollRate = 18.0f;
        gain = 2.25f;
        send = 0.5f;
        for (int k = 0; k < n; ++k)
            baseHz[k] = hz[k], baseT60[k] = t60Of(k);
    }

    // --- strokes ------------------------------------------------------------

    // Mallet speed for a velocity: 0.25 to 6 m/s, and the force's scale.
    static float speedOf(float vel) {
        const float v = clampf(vel, 0.0f, 1.0f);
        return 0.05f + 5.95f * v * v;
    }

    // One stroke, `vel` hard, at the spot under the finger (nudged per hand
    // in a roll), now or `after` samples from now.
    void stroke(float vel, float after = 0, bool rollHand = false) {
        lastVel = vel;
        ++strokes;
        const float v = speedOf(vel);
        const float vNorm = v / 6.0f;
        // Hertz: contact time ~ v^-1/5. The tone knob is the mallet: softer
        // felt (or yarn) to harder.
        float contact = 0.002f;
        if (kind == Membrane)
            contact = def->contact;
        else if (kind == Cymbal)
            contact = inst == Crash ? 0.00012f : inst == SusCym ? 0.0045f : 0.00025f;
        else if (kind == Tube)
            contact = 0.0006f;
        else
            contact = 0.00025f;
        // Felt and yarn stiffen steeply as they compress (their force law's
        // exponent is high), so a soft stroke on them is far darker than a
        // hard one; wood and plastic barely change.
        // (A suspended cymbal's yarn is wound over a hard core: it softens
        // little, and its contact stays short enough to reach the plate.)
        const bool felt = inst == BassDrum || (inst >= TimpLo && inst <= TimpHi);
        contact *= std::pow(std::max(vNorm, 0.01f), felt ? -0.45f : -0.2f) * std::exp2(-1.1f * tone);
        if (inst == SusCym)
            contact = std::min(contact, 0.003f);
        const float len = std::max(2.0f, contact * rate);

        if (kind == Membrane) {
            // Where on the head: the pad's near edge toward the middle, far
            // toward the rim. In a roll the two mallets sit a little apart.
            const DrumDef &d = *def;
            float r0 = sy < 0.5f ? lerpf(d.spotNear, d.spot, sy * 2.0f) : lerpf(d.spot, d.spotFar, (sy - 0.5f) * 2.0f);
            float th = 0.0f;
            if (rollHand) {
                th = (hand ? 0.28f : -0.28f) + 0.05f * rng.bipolar();
                r0 += 0.025f * rng.bipolar();
            } else {
                th = 0.04f * rng.bipolar();
                r0 += 0.008f * rng.bipolar();
            }
            r0 = clampf(r0, 0.0f, 0.985f);
            for (int k = 0; k < n; ++k) {
                if (shapeM[k] < 0) {
                    dw[k] = pick[k] * 0.6f;
                    continue;
                }
                const int m = int(shapeM[k]);
                const double psi = detail::besselJ(m, double(shapeJ[k]) * double(r0)) * std::cos(double(m) * double(th));
                dw[k] = float(psi / std::sqrt(double(norm[k]))) * pick[k];
            }
        } else if (kind == Cymbal) {
            // The stick at the edge reaches every mode, and most of all the
            // high ones; a soft mallet only the low ones (its pulse sees to that).
            for (int k = 0; k < n; ++k) {
                const float spin = rollHand ? (hand ? 0.8f : 1.2f) : 1.0f;
                // (A stick's tip rings the high modes nearly as much soft as hard: √v.)
                const float tip = inst == SusCym ? 1.0f : std::min(4.0f, 1.0f / std::sqrt(std::max(vNorm, 0.06f)));
                dw[k] = pick[k] * (k < nLow ? 1.0f : tip * (inst == Crash ? 3.2f : inst == Clash ? 2.2f : 0.3f)) * (0.75f + 0.25f * std::cos(spin * shapeM[k] + 0.3f * rng.bipolar()));
            }
        } else {
            for (int k = 0; k < n; ++k)
                dw[k] = pick[k];
        }
        push({clock + double(after), len, vNorm});
        tensionAmp += vNorm * vNorm * (rollHand ? 0.6f : 1.0f);
        if (inst == Snare && rollHand && def->bounces > 0) {
            // A buzz (closed) roll: the stick pressed into the head bounces
            // two or three times more, each softer and quicker.
            float amp = vNorm * 0.62f, gap = 0.021f * rate;
            double at = clock + double(after);
            for (int b = 0; b < int(def->bounces); ++b) {
                at += gap * (0.9f + 0.2f * rng.unit());
                push({at, len * 0.9f, amp});
                amp *= 0.6f;
                gap *= 0.8f;
            }
        }
        if (inst == Clash) {
            // The second plate meets the first a moment later, all round the rim.
            push({clock + double(after) + (0.004f + 0.006f * rng.unit()) * rate, len * 1.3f, vNorm * 0.8f});
            airAmp = 0.9f * vNorm;
            airEnv = 1.0f;
            airMul = detail::decayMul(0.03f, rate);
        }
        // The stick's own click.
        float click = 0;
        if (kind == Membrane)
            click = def->stick;
        else if (kind == Cymbal)
            click = inst == Crash ? 0.25f : inst == SusCym ? 0.0f : 0.15f;
        else if (kind == Tube)
            click = 0.22f;
        else
            click = 0.3f;
        if (click > 0) {
            const float stickHz = kind == Membrane ? def->stickHz : kind == Cymbal ? 5200.0f : kind == Tube ? 3800.0f : 2900.0f;
            clickBp.set(std::min(stickHz * std::exp2(0.5f * tone) * (0.8f + 0.4f * vNorm), rate * 0.4f), 1.1f, rate);
            // (Felt only clicks when it lands hard enough to bottom out.)
            clickAmp = kind == Cymbal ? click * std::sqrt(vNorm) * 0.5f
                       : felt         ? click * vNorm * vNorm * vNorm
                                      : click * vNorm * (0.5f + 0.5f * vNorm);
            clickEnv = 1.0f;
            clickMul = detail::decayMul(kind == Wood ? 0.0025f : 0.0016f, rate);
            clickAt = clock + double(after);
        }
    }
    double clickAt = 0;

    void push(const Pulse &p) {
        if (queued < kQueue)
            queue[queued++] = p;
    }

    // A hit while it still rings: the same drum, struck again.
    void strike(const HitSpec &s, int delaySamples) {
        sx = s.sx;
        sy = s.sy;
        tone = clampf(s.tone, -1.0f, 1.0f);
        rolling = false;
        stroke(s.vel, float(delaySamples));
    }

    // A step of a held roll: keep rolling (or begin), at this loudness.
    void rollStep(const HitSpec &s, int delaySamples, double now) {
        sx = s.sx;
        sy = s.sy;
        tone = clampf(s.tone, -1.0f, 1.0f);
        const double at = clock + double(delaySamples);
        const float interval = clampf(s.roll, 0.02f, 1.0f);
        // Rolled faster on the page, it rolls a little faster, never slower
        // than the instrument's own roll.
        rollStepRate = clampf(1.0f / interval, rollRate, rollRate * 1.6f);
        rollTarget = clampf(s.vel, 0.02f, 1.0f);
        if (!rolling) {
            rolling = true;
            rollVel = rollTarget * 0.9f;
            nextStroke = std::max(at, nextStroke);
            hand = 1;
        }
        rollUntil = at + double(std::max(1.6f * interval, 0.11f) * rate);
        pitchTarget = (std::isfinite(s.semis) ? clampf(s.semis, -24.0f, 24.0f) : 0.0f) - semis;
        lastStep = now;
    }

    // --- sound --------------------------------------------------------------

    void control() {
        // The roll's strokes, alternating hands, each a little early or late,
        // the weaker hand a touch softer.
        if (rolling) {
            rollVel += (rollTarget - rollVel) * (1.0f - std::exp(-float(kSub) / (0.12f * rate)));
            while (nextStroke < clock + kSub && nextStroke < rollUntil) {
                hand ^= 1;
                handBias = hand ? 1.0f : 0.9f + 0.04f * rng.unit();
                const float v = clampf(rollVel * handBias * (1.0f + 0.07f * rng.bipolar()), 0.02f, 1.0f);
                // A rolled stroke is lighter than a struck one (the mallets
                // stay low, near the head), and a roll's pp is still a roll:
                // its strokes span less than single hits do, the swell
                // coming as much from the strokes piling up in the ringing
                // instrument.
                stroke(0.2f + 0.6f * v, float(std::max(0.0, nextStroke - clock)), true);
                const float base = rate / std::max(1.0f, rollStepRate);
                nextStroke += double(base * (1.0f + 0.08f * rng.bipolar()));
            }
            if (clock >= rollUntil)
                rolling = false;
        }
        // Energy: of the head's modes, for the tension glide; of the low
        // bank, for a cymbal's cascade; of all, to know when it's done.
        float eAll = 0, eHead = 0;
        for (int k = 0; k < n; ++k) {
            const float e = zr[k] * zr[k] + zi[k] * zi[k];
            eAll += e;
            if (k < (kind == Cymbal ? nLow : nGlide))
                eHead += e;
        }
        energy = eAll;
        if (kind == Membrane) {
            // Kirchhoff-Carrier: the tension rises with the mean square
            // amplitude, so the pitch with it.
            // The squared amplitude the strokes put in, fading as the
            // principal mode's energy does.
            tensionAmp *= tensionFade;
            const float g = 1.0f + def->glide * std::min(tensionAmp, 2.0f);
            glideNow += (g - glideNow) * 0.5f;
        }
        if (kind == Cymbal) {
            // The plate's stretching is quadratic in its amplitude, so the
            // high modes' forcing follows the low modes' energy.
            // A soft knee: quadratic below the threshold (a soft stroke still
            // shimmers a little), linear above.
            const float e = eHead / cascadeFull;
            const float drive = (e * e / (e + cascadeTh) + 0.25f * e) * cascadeK;
            const float target = std::min(drive, 4.0f);
            cascade += (target - cascade) * (target > cascade ? cascadeRise : cascadeFall);
            // The energy the cascade carries up leaves the low modes.
            const float drain = 1.0f - std::min(0.004f, 0.0004f * drive);
            for (int k = 0; k < nLow; ++k) {
                zr[k] *= drain;
                zi[k] *= drain;
            }
        }
        // The pedal: glides toward where the roll's finger slid.
        if (pitchTarget != pitchNow) {
            const float a = 1.0f - std::exp(-float(kSub) / (0.07f * rate));
            pitchNow += (pitchTarget - pitchNow) * a;
            if (std::fabs(pitchTarget - pitchNow) < 0.002f)
                pitchNow = pitchTarget;
        }
        const float factor = glideNow * std::exp2((semis + pitchNow) / 12.0f);
        if (std::fabs(factor - glideApplied) > 2e-5f * glideApplied) {
            glideApplied = factor;
            const int moving = kind == Cymbal || kind == Wood ? n : nGlide;
            for (int k = 0; k < moving; ++k) {
                const float f = std::min(baseHz[k] * factor, rate * 0.45f);
                const float w = kTwoPi * f / rate;
                pr[k] = radius[k] * std::cos(w);
                pim[k] = radius[k] * std::sin(w);
            }
        }
    }
    float lastVelSq() const {
        const float v = rolling ? rollVel : lastVel;
        return v * v;
    }

    void render(float *l, float *r, float *sl, float *sr, int frames) {
        int i = 0;
        if (delay > 0) {
            if (delay >= frames) {
                delay -= frames;
                return;
            }
            i = delay;
            delay = 0;
        }
        float peak = 0;
        while (i < frames) {
            const int m = std::min(kSub, frames - i);
            control();
            for (int s = 0; s < m; ++s, ++i) {
                // The force: whichever pulse is due.
                float p = 0;
                if (pulsePos < pulseLen) {
                    p = pulseAmp * std::sin(kPi * pulsePos / pulseLen);
                    pulsePos += 1.0f;
                } else if (queued) {
                    int due = -1;
                    for (int q = 0; q < queued; ++q)
                        if (queue[q].at <= clock && (due < 0 || queue[q].at < queue[due].at))
                            due = q;
                    if (due >= 0) {
                        // The pulse carries the stroke's impulse, however long the
                        // contact: a softer mallet is a lower, longer push.
                        pulseLen = queue[due].len;
                        pulseAmp = queue[due].amp * (0.5f * kPi) / pulseLen;
                        pulsePos = 0;
                        queue[due] = queue[--queued];
                        p = 0;
                        pulsePos = 1.0f;
                        p = pulseAmp * std::sin(kPi / pulseLen);
                    }
                }
                const float nz = cascade > 0 ? rng.bipolar() * cascade * 0.07f : 0.0f;
                float out = 0, wire = 0;
                for (int k = 0; k < n; ++k) {
                    const float xr = zr[k], xi = zi[k];
                    const float nr = pr[k] * xr - pim[k] * xi + dw[k] * p + nw[k] * nz;
                    const float ni = pr[k] * xi + pim[k] * xr;
                    zr[k] = nr;
                    zi[k] = ni;
                    out += ni;
                    wire += ww[k] * ni;
                }
                out *= 0.06f;
                if (wires) {
                    // Each time the snare head swings away and back, the wires
                    // slap it: noise gated by how far past the gap it moved.
                    const float g = std::max(0.0f, std::fabs(wire) * 0.08f - 0.0008f);
                    wireEnv += (g - wireEnv) * (g > wireEnv ? wireRise : wireFall);
                    const float hiss = wireLp.step(wireBp.step(wireHp.step(rng.bipolar()).high).band).low;
                    out += hiss * wireEnv * 22.0f;
                }
                if (clickEnv > 1e-5f && clock >= clickAt) {
                    out += clickBp.step(rng.bipolar()).band * clickEnv * clickAmp;
                    clickEnv *= clickMul;
                }
                if (airEnv > 1e-5f) {
                    out += airLp.step(rng.bipolar()).low * airEnv * airAmp;
                    airEnv *= airMul;
                }
                out = outHp.step(out).high * gain * fade;
                fade *= fadeMul;
                l[i] += out * gl;
                r[i] += out * gr;
                sl[i] += out * gl * send;
                sr[i] += out * gr * send;
                peak = std::max(peak, std::fabs(out));
                clock += 1.0;
            }
        }
        level = std::max(level * 0.9f, peak);
        const bool busy = rolling || queued || pulsePos < pulseLen || clickEnv > 1e-4f;
        if ((!busy && energy < 2e-10f && wireEnv < 1e-6f) || fade < 1e-4f) {
            active = false;
            for (int k = 0; k < n; ++k)
                zr[k] = zi[k] = 0;
        }
    }
};

// The braam: two saws a note on the root, its fifth and the octave, and
// the root an octave down, through a low-pass that opens with the swell,
// into a drive that makes it blare. Held, it sustains (and falls slowly);
// let go, it dies in about a second.
struct BraamVoice {
    bool active = false;
    int id = 0;
    uint32_t serial = 0;
    float rate = 48000.0f;
    int delay = 0;
    float t = 0;
    bool held = false;
    float autoOff = -1;
    float hz = 65.0f, targetHz = 65.0f;
    float ph[8] = {};
    float env = 0, attack = 0, release = 0, sustainFall = 0;
    float vel = 0.8f, tone = 0, decayScale = 1, trim = 1;
    Svf lp1, lp2, hp, lp1R, lp2R, hpR;
    float level = 0;
    float minLen = 0;
    float lowOct = 1;

    void start(const HitSpec &s, float rate_, int delaySamples, uint32_t seed) {
        rate = rate_;
        active = true;
        id = s.id;
        serial = seed;
        delay = delaySamples;
        t = 0;
        held = true;
        autoOff = s.id == 0 ? std::max(0.05f, s.hold) * rate : -1;
        const float note = std::isfinite(s.hz) && s.hz > 0 ? s.hz : 65.0f;
        const float shift = std::isfinite(s.semis) ? clampf(s.semis, -24.0f, 24.0f) : 0.0f;
        hz = targetHz = clampf(note * std::exp2(shift / 12.0f), 25.0f, 220.0f);
        Rng rng(seed * 747796405u + 1u);
        for (float &p : ph)
            p = rng.unit();
        env = 0;
        vel = clampf(s.vel, 0.05f, 1.0f);
        tone = clampf(s.tone, -1.0f, 1.0f);
        decayScale = std::exp2(clampf(s.decay, -3.0f, 3.0f));
        attack = 1.0f - std::exp(-1.0f / ((0.11f - 0.05f * vel) * rate));
        release = detail::decayMul(0.25f * decayScale, rate);
        sustainFall = detail::decayMul(4.0f * decayScale, rate);
        minLen = 1.1f * rate;
        hp.set(32.0f, 0.7f, rate);
        hpR.set(32.0f, 0.7f, rate);
        lp1.reset();
        lp2.reset();
        hp.reset();
        lp1R.reset();
        lp2R.reset();
        hpR.reset();
        lowOct = hz < 60.0f ? 0.0f : clampf((hz - 60.0f) / 20.0f, 0.0f, 1.0f);
        level = 0;
    }

    void off() {
        held = false;
    }
    void glideTo(float h) {
        if (std::isfinite(h))
            targetHz = clampf(h, 25.0f, 220.0f);
    }

    void render(float *l, float *r, float *sl, float *sr, int n) {
        int i = 0;
        if (delay > 0) {
            if (delay >= n) {
                delay -= n;
                return;
            }
            i = delay;
            delay = 0;
        }
        static const float semis[8] = {0.08f, -0.08f, 7.02f + 0.06f, 7.02f - 0.06f, 12.05f, 11.95f, -12.0f, -11.96f};
        static const float amp[8] = {1.0f, 1.0f, 0.8f, 0.8f, 0.6f, 0.6f, 0.9f, 0.9f};
        float ratio[8];
        for (int k = 0; k < 8; ++k)
            ratio[k] = std::exp2(semis[k] / 12.0f);
        float peak = 0;
        for (; i < n; ++i) {
            if (autoOff >= 0 && t >= std::max(autoOff, minLen))
                held = false;
            // (A short tap still sounds the braam's whole shape.)
            const bool sounding = held || t < minLen;
            if (sounding) {
                const float target = t < 0.35f * rate ? 1.0f : env;
                env += (target - env) * attack;
                env *= sustainFall;
            } else {
                env *= release;
            }
            if ((i & 15) == 0) {
                hz += (targetHz - hz) * (1.0f - std::exp(-16.0f / (0.06f * rate)));
                // The filter opens with the swell: the blare.
                const float open = 180.0f + (900.0f + 2600.0f * vel) * env * std::exp2(0.8f * tone);
                lp1.set(std::min(open, rate * 0.4f), 0.9f + 0.6f * vel, rate);
                lp2.set(std::min(open * 1.4f, rate * 0.4f), 0.6f, rate);
                lp1R.set(std::min(open * 1.03f, rate * 0.4f), 0.9f + 0.6f * vel, rate);
                lp2R.set(std::min(open * 1.44f, rate * 0.4f), 0.6f, rate);
            }
            // Two players a note, one left of the stage and one right; the
            // low octave (thinner below about A1, where it would only be
            // rumble) in the middle.
            float sl0 = 0, sr0 = 0;
            for (int k = 0; k < 8; ++k) {
                const float dt = hz * ratio[k] / rate;
                ph[k] += dt;
                if (ph[k] >= 1.0f)
                    ph[k] -= 1.0f;
                const float saw = 2.0f * ph[k] - 1.0f - detail::polyBlep(ph[k], dt);
                if (k >= 6) {
                    const float a = amp[k] * lowOct;
                    sl0 += 0.5f * a * saw;
                    sr0 += 0.5f * a * saw;
                } else if (k < 2) {
                    // The root in both: in mono its pair still beats slowly.
                    sl0 += amp[k] * saw * 0.7f;
                    sr0 += amp[k] * saw * 0.7f;
                } else {
                    // The fifth and the octave, each pair spread about ±0.6.
                    const float a = amp[k] * 1.4f;
                    const float near = 0.8f * a, far = 0.2f * a;
                    sl0 += saw * ((k & 1) ? far : near);
                    sr0 += saw * ((k & 1) ? near : far);
                }
            }
            const float drive = 1.4f + 2.6f * vel;
            const float norm = 1.0f / fastTanh(drive);
            const float g = 0.6f * env * (0.25f + 0.75f * vel) * trim;
            float s = hp.step(fastTanh(drive * lp2.step(lp1.step(sl0 * 0.16f).low).low) * norm).high * g;
            float sR = hpR.step(fastTanh(drive * lp2R.step(lp1R.step(sr0 * 0.16f).low).low) * norm).high * g;
            l[i] += s * 0.45f;
            r[i] += sR * 0.45f;
            sl[i] += s * 0.45f;
            sr[i] += sR * 0.45f;
            s = 0.5f * (s + sR);
            peak = std::max(peak, std::fabs(s));
            t += 1.0f;
        }
        level = std::max(level * 0.9f, peak);
        if (!held && t > minLen && env < 1e-5f)
            active = false;
    }
};

// The section: the instruments, a braam or two, and the hall they play in.
class Section {
public:
    static constexpr int kVoices = 20;
    static constexpr int kBraams = 3;
    bool hall = true; // (off, to hear the section dry)

    void init(float rate) {
        m_rate = rate;
        m_hall.init(rate);
        (void)detail::sortedModes(); // (the Bessel zeros, now rather than on the audio thread)
        silence();
    }

    void strike(const HitSpec &s, int delaySamples) {
        const int pad = std::clamp(s.pad, 0, kInstruments - 1);
        const double now = m_clock + double(delaySamples);
        if (pad == Braam) {
            startBraam(s, delaySamples);
            return;
        }
        const int sub = pad == Toms ? tomOf(s.sx) : 0;
        // The same drum, still ringing: struck again (or rolled on).
        Voice *same = nullptr;
        int count = 0;
        Voice *oldest = nullptr;
        for (auto &v : m_voices) {
            if (!v.active || v.inst != pad || v.releasing())
                continue;
            ++count;
            if (!oldest || v.serial < oldest->serial)
                oldest = &v;
            if (v.sub == sub && std::fabs(v.noteHz - s.hz) <= 0.004f * std::max(1.0f, s.hz) &&
                (s.roll > 0 || std::fabs(v.semis + v.pitchNow - s.semis) < 0.05f))
                same = &v;
        }
        const bool rolls = pad != Clash && pad != Bells && pad != Ka;
        if (same) {
            same->trim = s.trim;
            if (s.roll > 0 && rolls)
                same->rollStep(s, delaySamples, now);
            else
                same->strike(s, delaySamples);
            return;
        }
        // Another note on the same pad is another drum; two ring at most, the
        // older one damped by the player's hand.
        if (oldest && count >= 2)
            oldest->release(0.15f);
        Voice *slot = nullptr;
        for (auto &v : m_voices)
            if (!v.active) {
                slot = &v;
                break;
            }
        if (!slot) {
            slot = &m_voices[0];
            for (auto &v : m_voices)
                if (v.level < slot->level)
                    slot = &v;
        }
        slot->begin(s, m_rate, delaySamples, ++m_serial);
        slot->sx = s.sx;
        slot->sy = s.sy;
        slot->trim = s.trim;
        slot->gain *= s.trim;
        slot->stroke(s.vel, 0);
        if (s.roll > 0 && rolls)
            slot->rollStep(s, 0, now);
    }

    void off(int id) {
        for (auto &b : m_braams)
            if (b.active && b.id == id)
                b.off();
    }
    void glide(int id, float hz) {
        for (auto &b : m_braams)
            if (b.active && b.id == id)
                b.glideTo(hz);
    }

    void render(float *l, float *r, int n) {
        if (!active()) {
            m_clock += n;
            return;
        }
        float sl[256], sr[256];
        int pos = 0;
        while (pos < n) {
            const int m = std::min(256, n - pos);
            std::fill(sl, sl + m, 0.0f);
            std::fill(sr, sr + m, 0.0f);
            for (auto &v : m_voices)
                if (v.active)
                    v.render(l + pos, r + pos, sl, sr, m);
            for (auto &b : m_braams)
                if (b.active)
                    b.render(l + pos, r + pos, sl, sr, m);
            if (hall)
                m_hall.process(sl, sr, l + pos, r + pos, m);
            pos += m;
        }
        m_clock += n;
    }

    int voices() const {
        int c = 0;
        for (const auto &v : m_voices)
            c += v.active;
        for (const auto &b : m_braams)
            c += b.active;
        return c;
    }
    bool active() const { return voices() > 0 || m_hall.awake(); }

    void silence() {
        for (auto &v : m_voices)
            v.active = false;
        for (auto &b : m_braams)
            b.active = false;
        m_hall.clear();
    }
    void mute(float seconds) {
        for (auto &v : m_voices)
            if (v.active)
                v.release(seconds);
        for (auto &b : m_braams)
            if (b.active) {
                b.held = false;
                b.minLen = 0;
                b.release = std::min(b.release, detail::decayMul(seconds, m_rate));
            }
    }

    const Voice *voiceOf(int pad) const {
        for (const auto &v : m_voices)
            if (v.active && v.inst == pad)
                return &v;
        return nullptr;
    }

private:
    void startBraam(const HitSpec &s, int delaySamples) {
        BraamVoice *slot = nullptr;
        for (auto &b : m_braams)
            if (!b.active) {
                slot = &b;
                break;
            }
        if (!slot) {
            slot = &m_braams[0];
            for (auto &b : m_braams)
                if (b.serial < slot->serial)
                    slot = &b;
        }
        // An older braam still held lets go as a new one comes in.
        for (auto &b : m_braams)
            if (b.active && &b != slot)
                b.held = false;
        slot->start(s, m_rate, delaySamples, ++m_serial);
        slot->trim = s.trim;
    }

    float m_rate = 48000.0f;
    double m_clock = 0;
    uint32_t m_serial = 0;
    Voice m_voices[kVoices];
    BraamVoice m_braams[kBraams];
    Hall m_hall;
};

} // namespace tf::orchestral
