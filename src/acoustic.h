#pragma once

// A dreadnought steel-string acoustic guitar, as physics (docs/acoustic.md,
// docs/acoustic-research.md):
//   the strings  a light phosphor-bronze set (.012–.053, D'Addario EJ16
//                tensions) on a 645 mm scale. Each string is two coupled
//                waveguide polarisations, vertical (drives the bridge hard,
//                decays first, at 0.72 of the other's T60) and horizontal (sustains: the two-stage
//                decay), with steel's slow high-frequency loss (the shimmer
//                that lasts), a fretted string's lossier finger
//                termination, and a stiffness allpass chain calibrated so
//                the partials stretch as f_n = n f0 sqrt(1 + B n^2) with B
//                from the string's gauge and the fretted length.
//   the pluck    the bridge force of a plucked string is a rectangular
//                pulse train whose duty is the pluck position beta (Smith,
//                Fletcher & Rossing): sin(n pi beta)/n, smoothed by the
//                contact's release (a pick slips off in well under a
//                millisecond, a fingertip or thumb rolls off over 1–3 ms).
//                The strumming hand stays at one spot over the soundhole,
//                so beta grows as a fret shortens the string. A pick adds
//                its plastic tick, the winding of the bass strings a zip, a
//                hard stroke a few cents of tension-modulation pitch glide.
//                A pick striking a ringing string catches part of its
//                vibration first. A chuck is the same stroke on strings the
//                hand has deadened: a pitchless thump and scrape.
//   the body     a dreadnought's coupled air/top: the Helmholtz air mode A0
//                (~100 Hz, the boom) and the top's T(1,1) (~200 Hz) with the
//                anti-resonance between them, the back, the X-braced top's
//                dipoles and plate modes, the dreadnought's mid scoop and a
//                spruce presence band, heard through a fret mic and a body
//                mic in a small room; the six open strings (at the capo's
//                pitches) ringing in sympathy through the bridge.
//   the hand     real chord shapes on six strings in standard tuning: open
//                chords, E- and A-shape barres, capo positions (findShape).
//
// Header-only, allocation-free on the audio thread, asleep when silent.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "dsp.h"

namespace tf::acoustic {

constexpr double kPiD = 3.14159265358979323846;
constexpr float kScale = 0.645f; // m, 25.4" dreadnought scale
constexpr int kStrings = 6;
// Standard tuning, low to high: E2 A2 D3 G3 B3 E4.
constexpr int kOpenMidi[kStrings] = {40, 45, 50, 55, 59, 64};

// A light phosphor-bronze set. T60s at the fundamental (open, the slow
// polarisation) and at 3 kHz; B is the open string's inharmonicity from
// B = pi^3 E d^4 / (64 T L^2) with the core's diameter on the wound strings
// (docs/acoustic-research.md §2, calc); the polarisations' split in cents.
struct StringSpec {
    int midi;
    float t60, t60hi;
    float B;
    float polDetune;
    bool wound;
};

inline const StringSpec &stringSpec(int s) {
    static const StringSpec specs[kStrings] = {
        {40, 10.5f, 2.1f, 7.0e-5f, 0.32f, true},  // E2 .053 PB wound
        {45, 9.4f, 2.2f, 4.5e-5f, 0.38f, true},   // A2 .042 PB wound
        {50, 8.4f, 2.3f, 3.0e-5f, 0.44f, true},   // D3 .032 PB wound
        {55, 7.4f, 2.3f, 1.6e-5f, 0.50f, true},   // G3 .024 PB wound
        {59, 6.4f, 2.1f, 6.0e-5f, 0.56f, false},  // B3 .016 plain steel
        {64, 5.4f, 1.9f, 2.0e-5f, 0.62f, false},  // E4 .012 plain steel
    };
    return specs[std::clamp(s, 0, kStrings - 1)];
}

// The string a single note (the Arp's fingerpicking) is played on: the open
// string if it is one, else the lowest position that reaches it within the
// first seven frets, else up the neck on the top string.
inline int stringFor(float midi) {
    const int m = int(std::lround(midi));
    if (m <= kOpenMidi[0])
        return 0;
    for (int s = 0; s < kStrings; ++s)
        if (m == kOpenMidi[s])
            return s;
    // The highest string at or below the note, as long as the fret is low
    // (first position); otherwise the top string.
    for (int s = kStrings - 1; s >= 0; --s) {
        const int fret = m - kOpenMidi[s];
        if (fret >= 0 && fret <= 4)
            return s;
    }
    for (int s = kStrings - 1; s >= 0; --s)
        if (m - kOpenMidi[s] >= 0 && m - kOpenMidi[s] <= 7)
            return s;
    return kStrings - 1;
}

// --- small filters -----------------------------------------------------------

// A constant-peak-gain bandpass resonator (0 dB at f0), transposed DF-II.
struct Mode {
    float b0 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void set(double hz, double q, double rate) {
        hz = std::clamp(hz, 20.0, 0.44 * rate);
        const double w = 2.0 * kPiD * hz / rate, al = std::sin(w) / (2.0 * std::max(q, 0.5));
        const double inv = 1.0 / (1.0 + al);
        b0 = float(al * inv);
        a1 = float(-2.0 * std::cos(w) * inv);
        a2 = float((1.0 - al) * inv);
    }
    inline float step(float x) {
        const float y = b0 * x + z1;
        z1 = -a1 * y + z2;
        z2 = -b0 * x - a2 * y;
        return y;
    }
    void reset() { z1 = z2 = 0; }
};

// RBJ biquad, transposed DF-II.
struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void set(double B0, double B1, double B2, double A0, double A1, double A2) {
        const double inv = 1.0 / A0;
        b0 = float(B0 * inv);
        b1 = float(B1 * inv);
        b2 = float(B2 * inv);
        a1 = float(A1 * inv);
        a2 = float(A2 * inv);
    }
    void lowpass(double hz, double q, double rate) {
        hz = std::clamp(hz, 20.0, 0.45 * rate);
        const double w = 2.0 * kPiD * hz / rate, c = std::cos(w), al = std::sin(w) / (2.0 * q);
        set(0.5 * (1.0 - c), 1.0 - c, 0.5 * (1.0 - c), 1.0 + al, -2.0 * c, 1.0 - al);
    }
    void highpass(double hz, double q, double rate) {
        hz = std::clamp(hz, 10.0, 0.45 * rate);
        const double w = 2.0 * kPiD * hz / rate, c = std::cos(w), al = std::sin(w) / (2.0 * q);
        set(0.5 * (1.0 + c), -(1.0 + c), 0.5 * (1.0 + c), 1.0 + al, -2.0 * c, 1.0 - al);
    }
    void bandpass(double hz, double q, double rate) {
        hz = std::clamp(hz, 20.0, 0.45 * rate);
        const double w = 2.0 * kPiD * hz / rate, c = std::cos(w), al = std::sin(w) / (2.0 * q);
        set(al, 0.0, -al, 1.0 + al, -2.0 * c, 1.0 - al);
    }
    void highshelf(double hz, double db, double rate) {
        hz = std::clamp(hz, 20.0, 0.45 * rate);
        const double A = std::pow(10.0, db / 40.0), w = 2.0 * kPiD * hz / rate, c = std::cos(w),
                     al = std::sin(w) / 2.0 * std::sqrt(2.0), sA = 2.0 * std::sqrt(A) * al;
        set(A * ((A + 1) + (A - 1) * c + sA), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sA),
            (A + 1) - (A - 1) * c + sA, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sA);
    }
    void peak(double hz, double q, double db, double rate) {
        hz = std::clamp(hz, 20.0, 0.45 * rate);
        const double A = std::pow(10.0, db / 40.0), w = 2.0 * kPiD * hz / rate, c = std::cos(w),
                     al = std::sin(w) / (2.0 * q);
        set(1.0 + al * A, -2.0 * c, 1.0 - al * A, 1.0 + al / A, -2.0 * c, 1.0 - al / A);
    }
    inline float step(float x) {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void reset() { z1 = z2 = 0; }
};

// Linear below the knee, easing only rare peaks: a safety, not a sound.
inline float softKnee(float x, float knee = 0.85f, float room = 0.12f) {
    const float a = std::fabs(x);
    if (a <= knee)
        return x;
    const float u = (a - knee) / room;
    return std::copysign(knee + room * (u / (1.0f + u)), x);
}

// --- the stroke --------------------------------------------------------------

enum class Touch : uint8_t { Pick, Finger, Thumb };

struct Stroke {
    float vel = 0.7f;   // 0..1.2: how hard
    float tone = 0.5f;  // 0..1: nearer the neck and softer .. nearer the bridge and harder
    Touch touch = Touch::Pick;
    bool up = false;    // an upstroke: the pick travels from the treble side
    float mute = 0.0f;  // 0 open .. 1 a chuck (the strings deadened by the hand)
    float delay = 0.0f; // seconds before the finger lets go (a hand's looseness)
};

// --- one string: two polarisations ---------------------------------------------

struct SteelString {
    static constexpr int kSize = 1024; // E2 at 48 kHz is 582 samples; room down to ~47 Hz
    static constexpr int kMask = kSize - 1;
    static constexpr int kDisp = 3;    // stiffness allpasses per polarisation

    struct Loop {
        float buf[kSize] = {};
        int w = 0;
        float delay = 100.0f;
        float lossA = -0.1f, lossG = 0.999f, lossZ = 0.0f;
        float dispA = 0.0f;
        float dispZ[kDisp] = {};
        void clear() {
            std::fill(std::begin(buf), std::end(buf), 0.0f);
            w = 0;
            lossZ = 0.0f;
            for (float &z : dispZ)
                z = 0.0f;
        }
        inline float tap(int i) const { return buf[(w - i) & kMask]; }
        // Third-order Lagrange: flat to well under a cent, smooth under the
        // pitch glide.
        inline float read(float d) const {
            d = clampf(d, 2.0f, float(kSize - 5));
            const int i = int(d);
            const float t = d - float(i);
            const float ym1 = tap(i - 1), y0 = tap(i), y1 = tap(i + 1), y2 = tap(i + 2);
            const float tm1 = t - 1.0f, tm2 = t - 2.0f, tp1 = t + 1.0f;
            return -t * tm1 * tm2 * (1.0f / 6.0f) * ym1 + tp1 * tm1 * tm2 * 0.5f * y0 -
                   tp1 * t * tm2 * 0.5f * y1 + tp1 * t * tm1 * (1.0f / 6.0f) * y2;
        }
        inline float filter(float x) {
            lossZ = lossG * (1.0f + lossA) * x - lossA * lossZ;
            float y = lossZ;
            for (int k = 0; k < kDisp; ++k) {
                const float o = dispA * y + dispZ[k];
                dispZ[k] = y - dispA * o;
                y = o;
            }
            return y;
        }
        inline void push(float x) {
            buf[w] = x;
            w = (w + 1) & kMask;
        }
    };

    Loop loop[2]; // 0 vertical (to the top), 1 horizontal (along it)
    float rate = 48000.0f, midi = 52.0f, hz = 164.8f;
    int string = 2;
    float fret = 0.0f;
    float base[2] = {100.0f, 100.0f};
    float coupleC = 1.0f, coupleS = 0.0f;

    float exc[kSize] = {};
    int excLen = 0, excPos = 0;
    float excV = 0.8f, excH = 0.5f;
    int catchLeft = 0, catchLen = 1;
    float catchKeep = 1.0f;

    float tickEnv = 0.0f, tickFall = 0.9f;
    float zipEnv = 0.0f, zipFall = 0.99f;
    Biquad tickBp, zipBp;

    float glide = 0.0f, glideFall = 0.999f;
    float hold = 1.0f;     // per-sample loss while damped or deadened (1 = free)
    float holdTo = 1.0f;   // where it is heading
    float energy = 0.0f;
    int quiet = 0;
    int wait = 0; // samples before the stroke lands
    bool active = false;
    Rng rng{0x5EE1u};

    void clear() {
        loop[0].clear();
        loop[1].clear();
        excLen = excPos = 0;
        wait = 0;
        catchLeft = 0;
        tickEnv = zipEnv = 0.0f;
        tickBp.reset();
        zipBp.reset();
        glide = 0.0f;
        hold = holdTo = 1.0f;
        energy = 0.0f;
        quiet = 0;
        active = false;
    }

    // The phase delay of the loss filter and of one stiffness allpass at w.
    static double lossDelay(double a, double w) { return std::atan2(-a * std::sin(w), 1.0 + a * std::cos(w)) / w; }
    static double apDelay(double a, double w) { return (w - 2.0 * std::atan2(a * std::sin(w), 1.0 + a * std::cos(w))) / w; }

    // Tunes both polarisations to `targetMidi` on string `s` (−1: choose).
    void tune(float targetMidi, float sampleRate, int s = -1) {
        rate = std::max(sampleRate, 8000.0f);
        midi = clampf(targetMidi, 28.0f, 100.0f);
        hz = clampf(midiToHz(midi), 40.0f, rate * 0.22f);
        string = s >= 0 && s < kStrings && midi >= float(kOpenMidi[s]) - 0.5f ? s : stringFor(midi);
        const StringSpec &sp = stringSpec(string);
        fret = std::max(0.0f, midi - float(sp.midi));
        const bool open = fret < 0.5f;
        const double Lr = std::exp2(-double(fret) / 12.0); // the vibrating length, relative

        // A higher fret: fewer seconds of ring (more cycles per second); a
        // fretting finger is a lossier end than the nut.
        double T0 = std::clamp(double(sp.t60) * std::pow(Lr, 0.45), 1.6, 12.0);
        double Th = std::clamp(double(sp.t60hi) * std::pow(Lr, 0.2), 0.7, 3.0);
        if (!open) {
            T0 *= 0.74;
            Th *= 0.86;
        }
        Th = std::min(0.85 * Th, 0.6 * T0); // (Th is quoted at 3 kHz; the loss is set at 5)
        const double B = std::min(double(sp.B) / (Lr * Lr), 1.2e-3);

        const double fRef = std::min(std::max(5000.0, 3.0 * double(hz)), 0.40 * double(rate));
        const double wh = 2.0 * kPiD * fRef / double(rate), cwh = std::cos(wh);
        for (int p = 0; p < 2; ++p) {
            const double f = p == 0 ? double(hz) : double(hz) * std::exp2(double(sp.polDetune) / 1200.0);
            const double w0 = 2.0 * kPiD * f / double(rate), cw0 = std::cos(w0);
            const double t0 = p == 0 ? 0.72 * T0 : T0, th = p == 0 ? 0.8 * Th : Th;
            const double G0 = std::pow(10.0, -3.0 / (t0 * f)), Gh = std::pow(10.0, -3.0 / (th * f));
            const double r = std::clamp(Gh / std::max(G0, 1e-6), 0.1, 0.99995);
            double a = 0.0;
            if (r < 0.99995) {
                const double A = 1.0 - r * r, Bq = 2.0 * (cw0 - r * r * cwh);
                const double disc = std::max(0.0, Bq * Bq - 4.0 * A * A);
                a = (-Bq + std::sqrt(disc)) / (2.0 * A);
            }
            a = std::clamp(a, -0.9, 0.0);
            const double mag0 = (1.0 + a) / std::sqrt(std::max(1e-9, 1.0 + 2.0 * a * cw0 + a * a));
            loop[p].lossA = float(a);
            loop[p].lossG = float(std::min(G0 / mag0, 0.99995));

            // The stiffness: the allpass coefficient whose stretch of the
            // reference partial matches sqrt(1 + B n^2), by bisection.
            const double P = double(rate) / f;
            const int nRef = std::clamp(int(4000.0 / f), 2, 12);
            const double target = std::sqrt(1.0 + B * double(nRef * nRef));
            auto stretchOf = [&](double ad) {
                const double dInt = P - lossDelay(a, w0) - kDisp * apDelay(ad, w0);
                double w = double(nRef) * w0;
                for (int it = 0; it < 5; ++it)
                    w = 2.0 * kPiD * double(nRef) / (dInt + lossDelay(a, w) + kDisp * apDelay(ad, w));
                return w / (double(nRef) * w0);
            };
            double lo = -0.75, hi = 0.0;
            for (int it = 0; it < 18; ++it) {
                const double mid = 0.5 * (lo + hi);
                (stretchOf(mid) > target ? lo : hi) = mid;
            }
            const double ad = 0.5 * (lo + hi);
            loop[p].dispA = float(ad);
            base[p] = float(std::clamp(P - lossDelay(a, w0) - kDisp * apDelay(ad, w0), 2.5, double(kSize - 6)));
            loop[p].delay = base[p];
        }
        // The bridge couples the planes a little: they trade energy and beat.
        const float theta = clampf(0.16f / hz, 0.0002f, 0.01f);
        coupleC = std::cos(theta);
        coupleS = std::sin(theta);
    }

    // Strikes the string: a pick, a finger or a thumb, open or deadened.
    void strike(float targetMidi, const Stroke &st, float sampleRate, uint32_t seed = 1u, int s = -1) {
        const float vel = clampf(st.vel, 0.02f, 1.2f), tone = clampf(st.tone, 0.0f, 1.0f);
        const float mute = clampf(st.mute, 0.0f, 1.0f);
        rng = Rng(seed ? seed : 0x5EE1u);
        const bool ringing = active && energy > 1e-4f;
        tune(targetMidi, sampleRate, s);
        const StringSpec &sp = stringSpec(string);
        const int N = std::clamp(int(std::lround(rate / hz)), 8, kSize - 2);

        // Where it is struck: a fixed distance from the saddle over the
        // soundhole, so beta grows up the neck.
        const float vib = kScale * std::exp2(-fret / 12.0f);
        const float dist = st.touch == Touch::Pick ? 0.165f - 0.075f * tone
                           : st.touch == Touch::Thumb ? 0.150f - 0.02f * tone
                                                      : 0.130f - 0.03f * tone;
        const float beta = clampf(dist / vib, 0.06f, 0.46f);
        // How fast it lets go: a pick slips off, flesh rolls off.
        // (Digging in releases faster: the pick's cut-off climbs steeply
        // with how hard; a nail on the trebles, flesh on the thumb.)
        float fc = st.touch == Touch::Pick
                       ? (2500.0f + 9500.0f * tone) * (0.5f + 0.65f * std::pow(vel, 1.5f))
                   : st.touch == Touch::Finger ? (3200.0f + 3200.0f * tone) * (0.75f + 0.35f * vel)
                                               : (900.0f + 900.0f * tone) * (0.85f + 0.25f * vel);
        if (mute > 0.0f)
            fc = lerpf(fc, 1500.0f, mute);
        fc = std::min(fc, 0.42f * rate);

        // The bridge force: a rectangular pulse a beta of the period wide,
        // zero mean, smoothed circularly by two one-poles at fc (three
        // turns, so the start and the end meet).
        const int W = std::clamp(int(std::lround(beta * float(N))), 1, N - 1);
        const float hiV = 1.0f - float(W) / float(N), loV = -float(W) / float(N);
        const float k = 1.0f - std::exp(-kTwoPi * fc / rate);
        float z1 = 0.0f, z2 = 0.0f;
        for (int turn = 0; turn < 3; ++turn)
            for (int i = 0; i < N; ++i) {
                const float x = i < W ? hiV : loV;
                z1 += (x - z1) * k;
                z2 += (z1 - z2) * k;
                if (turn == 2)
                    exc[i] = z2;
            }
        // A level that sounds even across the neck: the pulse's power falls
        // with beta (beta(1-beta)), and a short string gets fewer samples.
        float pw = 0.0f;
        for (int i = 0; i < N; ++i)
            pw += exc[i] * exc[i];
        const float rms = std::sqrt(pw / float(N));
        const float level = 0.36f * std::pow(vel, 1.6f) * std::pow(clampf(160.0f / hz, 0.4f, 1.6f), 0.25f) *
                            (st.touch == Touch::Thumb ? 1.15f : 1.0f) * (1.0f - 0.8f * mute); // a dead string barely sounds
        const float g = (st.up ? -1.0f : 1.0f) * level / std::max(rms, 1e-4f) * 0.5f;
        // A soft taper on the edges keeps the first and last samples quiet.
        const int taper = std::min(N / 10, 12);
        for (int i = 0; i < N; ++i) {
            float wv = 1.0f;
            if (i < taper)
                wv = 0.5f - 0.5f * std::cos(kPi * float(i + 1) / float(taper + 1));
            exc[i] *= g * wv;
        }
        excLen = N;
        excPos = 0;
        wait = std::clamp(int(st.delay * rate), 0, int(0.03f * rate));
        // A pick strokes mostly across the strings, into the top a little:
        // more vertical with a harder dig.
        const float ang = st.touch == Touch::Pick ? 0.55f + 0.35f * vel : st.touch == Touch::Thumb ? 0.85f : 0.7f;
        excV = std::sin(ang);
        excH = std::cos(ang);

        // The pick or finger first stops what the string was doing where it
        // touches: over one period a part of the old vibration goes.
        if (ringing) {
            catchLen = N;
            catchLeft = N;
            catchKeep = mute > 0.0f ? 0.15f : st.touch == Touch::Pick ? 0.5f : 0.35f;
        } else {
            catchLeft = 0;
        }

        // The pick's plastic tick; the winding's zip under the pick.
        const float tickAmt = st.touch == Touch::Pick ? 1.0f : st.touch == Touch::Finger ? 0.4f : 0.05f; // a nail clicks
        tickEnv = 0.055f * tickAmt * vel * (0.5f + 0.7f * tone);
        tickFall = std::exp(-1.0f / (0.0006f * rate));
        tickBp.bandpass(3800.0 + 2200.0 * double(tone), 0.9, rate);
        const float zipAmt = (sp.wound ? 1.0f : 0.35f) * (st.touch == Touch::Pick ? 1.0f : 0.4f);
        zipEnv = 0.022f * zipAmt * vel * (1.0f + 7.0f * mute);
        zipFall = std::exp(-1.0f / ((0.0022f + 0.012f * mute) * rate));
        zipBp.bandpass(sp.wound ? 2300.0 : 3400.0, 1.1, rate);

        // A hard stroke stretches the string: a few cents sharp, settling.
        const float cents = (0.4f + 3.6f * vel * vel) * (st.touch == Touch::Pick ? 1.0f : 0.7f) * (1.0f - mute);
        glide = std::exp2(cents / 1200.0f) - 1.0f;
        glideFall = std::exp(-1.0f / (0.07f * rate));

        // Deadened by the hand (a chuck): it rings only some 30 ms; else free.
        if (mute > 0.0f) {
            const float t60 = lerpf(0.4f, 0.03f, mute);
            hold = holdTo = std::pow(10.0f, -3.0f / (t60 * hz)); // a sample passes once a period
        } else {
            hold = holdTo = 1.0f;
        }
        active = true;
        quiet = 0;
        energy = std::max(energy, 0.1f * vel);
    }

    // The hand stops the string over about `seconds` (a fretting finger
    // lifting, a palm landing).
    void damp(float seconds = 0.06f) {
        if (!active)
            return;
        holdTo = std::pow(10.0f, -3.0f / (clampf(seconds, 0.005f, 2.0f) * hz)); // per period
    }

    inline float step() {
        if (!active)
            return 0.0f;
        float d0 = base[0], d1 = base[1];
        if (glide > 1e-6f) {
            const float inv = 1.0f / (1.0f + glide);
            d0 *= inv;
            d1 *= inv;
            glide *= glideFall;
        }
        float v = loop[0].filter(loop[0].read(d0));
        float h = loop[1].filter(loop[1].read(d1));
        if (catchLeft > 0) {
            const float u = 1.0f - float(catchLeft) / float(catchLen);
            const float c = catchKeep + (1.0f - catchKeep) * (0.5f + 0.5f * std::cos(kPi * u));
            // Each sample of the period passes once: scale it by where the
            // ramp has got to, from 1 down to catchKeep.
            v *= c;
            h *= c;
            --catchLeft;
        }
        if (hold < 1.0f || holdTo < 1.0f) {
            hold += (holdTo - hold) * 0.01f;
            v *= hold;
            h *= hold;
        }
        float uv = coupleC * v - coupleS * h;
        float uh = coupleC * h + coupleS * v;
        if (wait > 0) {
            --wait;
        } else if (excPos < excLen) {
            const float e = exc[excPos++];
            uv += e * excV;
            uh += e * excH;
        }
        float noise = 0.0f;
        if (wait == 0 && tickEnv > 1e-6f) {
            noise += tickBp.step(rng.bipolar()) * tickEnv;
            tickEnv *= tickFall;
        }
        if (wait == 0 && zipEnv > 1e-6f) {
            noise += zipBp.step(rng.bipolar()) * zipEnv;
            zipEnv *= zipFall;
        }
        uv = clampf(uv + 0.25f * noise, -4.0f, 4.0f);
        uh = clampf(uh, -4.0f, 4.0f);
        loop[0].push(uv);
        loop[1].push(uh);
        // The bridge feels the vertical plane most.
        const float out = uv + 0.45f * uh + noise;
        const float a = std::fabs(out);
        energy = a > energy ? a : energy * 0.9993f;
        if (energy < 1.5e-5f && excPos >= excLen) {
            if (++quiet > int(0.05f * rate)) {
                clear();
                return 0.0f;
            }
        } else {
            quiet = 0;
        }
        return out;
    }
};

// --- the dreadnought body --------------------------------------------------------

struct Body {
    static constexpr int kModes = 15;
    static constexpr int kSympSize = 1024, kSympMask = kSympSize - 1;

    struct ModeSpec {
        float hz, q, gain, pan;
    };
    // The coupled air/top pair and the plate modes of a spruce, X-braced
    // dreadnought top on a rosewood/mahogany box (docs/acoustic-research.md
    // §5): A0 the boom, T(1,1), the back, the dipoles that spread a strum
    // in stereo, a quiet 500–900 Hz (the dreadnought's mid scoop), the
    // spruce presence band and the air on top.
    static const ModeSpec &modeSpec(int m) {
        static const ModeSpec specs[kModes] = {
            {101.0f, 5.5f, 1.45f, -0.08f},   // A0: the Helmholtz air mode (broad, it fills toward 130 Hz)
            {198.0f, 9.0f, 1.10f, +0.10f},   // T(1,1): the top's breathing mode
            {128.0f, 4.0f, 0.6f, +0.05f},   // the coupled air/top's skirt (keeps the bass notes between them)
            {238.0f, 9.0f, 0.36f, -0.30f},   // B(1,1): the back
            {296.0f, 11.0f, 0.30f, +0.72f},  // T(2,1): cross dipole
            {404.0f, 12.0f, 0.27f, -0.70f},  // T(1,2): long dipole
            {528.0f, 12.0f, 0.15f, +0.55f},  // T(3,1)
            {690.0f, 11.0f, 0.12f, -0.60f},  // (the scoop)
            {880.0f, 11.0f, 0.15f, +0.58f},  // T(2,2)
            {1130.0f, 10.0f, 0.21f, -0.55f}, // upper plate modes
            {1480.0f, 9.0f, 0.25f, +0.50f},
            {2050.0f, 7.0f, 0.24f, -0.45f},
            {2850.0f, 5.0f, 0.34f, +0.40f},  // the spruce presence
            {3900.0f, 4.5f, 0.28f, -0.35f},
            {5600.0f, 3.5f, 0.22f, +0.30f},  // air
        };
        return specs[m];
    }

    // An open string ringing in sympathy through the bridge.
    struct Symp {
        float buf[kSympSize] = {};
        int w = 0, whole = 100;
        float apC = 0, apX = 0, apY = 0, lp = 0, damp = 0.25f, loss = 0.999f, gl = 0.7f, gr = 0.7f;
        float hand = 1.0f;
        void clear() {
            std::fill(std::begin(buf), std::end(buf), 0.0f);
            w = 0;
            apX = apY = lp = 0;
            hand = 1.0f;
        }
        void tune(float midi, float rate, float pan) {
            const float f0 = clampf(midiToHz(midi), 40.0f, rate * 0.2f);
            damp = 0.30f; // steel: brighter than nylon's
            loss = std::pow(10.0f, -3.0f / (3.6f * f0));
            const float wv = kTwoPi * f0 / rate, b = 1.0f - damp;
            const float lpD = std::atan2(b * std::sin(wv), 1.0f - b * std::cos(wv)) / wv;
            const float total = clampf(rate / f0 - lpD, 3.0f, float(kSympSize - 4));
            whole = std::max(2, int(total - 0.15f));
            const float frac = total - float(whole);
            apC = (1.0f - frac) / (1.0f + frac);
            gl = std::sqrt(0.5f * (1.0f - pan));
            gr = std::sqrt(0.5f * (1.0f + pan));
        }
        inline float step(float x) {
            const float d = buf[(w - whole) & kSympMask];
            const float y = apC * (d - apY) + apX;
            apX = d;
            apY = y;
            lp += (y - lp) * damp;
            const float o = (lp * loss + x) * hand;
            buf[w] = o;
            w = (w + 1) & kSympMask;
            return o;
        }
    };

    float rate = 48000.0f;
    Mode modes[kModes];
    float mGL[kModes] = {}, mGR[kModes] = {};
    Biquad dirHpL, dirHpR, dirLpL, dirLpR, presL, presR, outHpL, outHpR, scoopL, scoopR, shelfL, shelfR, splitL, splitR, denseHp;
    static constexpr int kTaps = 40, kDense = 2048, kDenseMask = kDense - 1;
    float dense[kDense] = {};
    int denseW = 0;
    int tapAt[2][kTaps] = {};
    float tapG[2][kTaps] = {};
    DcBlock dcL, dcR;
    Symp symp[kStrings];
    int capo = 0;
    float handTo = 1.0f, handNow = 1.0f;

    float tapEnv = 0, tapFall = 0.99f, tapLowEnv = 0, tapLowFall = 0.99f;
    Biquad tapBp, tapLow;
    Rng rng{0xD12EADu};

    static constexpr int kRoom = 4096, kRoomMask = kRoom - 1;
    float roomL[kRoom] = {}, roomR[kRoom] = {};
    int roomW = 0;
    int erL[5] = {}, erR[5] = {};
    OnePoleLp roomLpL, roomLpR;
    float limEnv = 0, limAtk = 0.05f, limRel = 0.999f;
    int idle = 1 << 28;

    void init(float sampleRate) {
        rate = std::max(sampleRate, 8000.0f);
        for (int m = 0; m < kModes; ++m) {
            const ModeSpec &ms = modeSpec(m);
            modes[m].set(ms.hz, ms.q, rate);
            mGL[m] = ms.gain * std::sqrt(0.5f * (1.0f - ms.pan));
            mGR[m] = ms.gain * std::sqrt(0.5f * (1.0f + ms.pan));
        }
        // The direct path: what the bridge and the strings radiate above
        // the body's first modes, and the fret mic's brightness.
        dirHpL.highpass(160.0, 0.6, rate);
        dirHpR.highpass(130.0, 0.6, rate);
        dirLpL.lowpass(15000.0, 0.6, rate);
        dirLpR.lowpass(12500.0, 0.6, rate);
        presL.peak(3200.0, 0.8, 4.5, rate);
        presR.peak(2600.0, 0.8, 3.5, rate);
        scoopL.peak(680.0, 0.5, -7.0, rate);
        scoopR.peak(650.0, 0.5, -6.5, rate);
        shelfL.highshelf(3000.0, 3.0, rate);
        shelfR.highshelf(3000.0, 2.5, rate);
        splitL.highpass(1100.0, 0.6, rate);
        splitR.highpass(1100.0, 0.6, rate);
        denseHp.highpass(900.0, 0.6, rate);
        // Each mic's own dense response of the top above 1 kHz (velvet
        // noise: sparse taps of random sign over ~35 ms, decaying), so the
        // two mics hear the same strings through different wood.
        Rng vr(0x7E1F37u);
        for (int side = 0; side < 2; ++side) {
            float pw = 0;
            for (int k = 0; k < kTaps; ++k) {
                const float slot = 0.035f * rate / float(kTaps);
                const int d = int((float(k) + vr.unit()) * slot) + (side ? int(0.0006f * rate) : 0) + 1;
                const float g = (vr.unit() < 0.5f ? -1.0f : 1.0f) * std::exp(-float(d) / (0.009f * rate));
                tapAt[side][k] = std::clamp(d, 1, kDense - 1);
                tapG[side][k] = g;
                pw += g * g;
            }
            for (float &g : tapG[side])
                g /= std::sqrt(pw);
        }
        outHpL.highpass(55.0, 0.707, rate);
        outHpR.highpass(55.0, 0.707, rate);
        tapBp.bandpass(1200.0, 0.7, rate); // the hand's slap and the strings' scrape
        tapLow.lowpass(250.0, 0.6, rate);  // the top's thump, unpitched
        tapFall = std::exp(-1.0f / (0.008f * rate));
        tapLowFall = std::exp(-1.0f / (0.005f * rate));
        static const float sL[5] = {0.0061f, 0.0109f, 0.0167f, 0.0233f, 0.0311f};
        static const float sR[5] = {0.0077f, 0.0131f, 0.0191f, 0.0263f, 0.0349f};
        for (int k = 0; k < 5; ++k) {
            erL[k] = std::clamp(int(sL[k] * rate), 4, kRoom - 4);
            erR[k] = std::clamp(int(sR[k] * rate), 4, kRoom - 4);
        }
        roomLpL.set(4200.0f, rate);
        roomLpR.set(3800.0f, rate);
        limAtk = 1.0f - std::exp(-1.0f / (0.0008f * rate));
        limRel = std::exp(-1.0f / (0.05f * rate));
        capo = -1;
        setCapo(0);
        reset();
    }

    void reset() {
        for (auto &m : modes)
            m.reset();
        for (Biquad *b : {&dirHpL, &dirHpR, &dirLpL, &dirLpR, &presL, &presR, &outHpL, &outHpR, &tapBp, &tapLow,
                          &scoopL, &scoopR, &shelfL, &shelfR, &splitL, &splitR, &denseHp})
            b->reset();
        std::fill(std::begin(dense), std::end(dense), 0.0f);
        denseW = 0;
        dcL = DcBlock{};
        dcR = DcBlock{};
        for (auto &s : symp)
            s.clear();
        tapEnv = tapLowEnv = 0;
        std::fill(std::begin(roomL), std::end(roomL), 0.0f);
        std::fill(std::begin(roomR), std::end(roomR), 0.0f);
        roomW = 0;
        roomLpL.y = roomLpR.y = 0;
        limEnv = 0;
        handTo = handNow = 1.0f;
        idle = 1 << 28;
    }

    // The open strings sit at the capo's fret.
    void setCapo(int fret) {
        fret = std::clamp(fret, 0, 12);
        if (fret == capo)
            return;
        capo = fret;
        for (int s = 0; s < kStrings; ++s)
            symp[s].tune(float(kOpenMidi[s] + capo), rate, -0.4f + 0.8f * float(s) / float(kStrings - 1));
    }

    // A knock on the top: the hand landing on the strings (a chuck) or
    // brushing the top on a hard strum.
    void tap(float amp, float tone = 0.4f) {
        amp = clampf(amp, 0.0f, 0.3f);
        if (amp <= 1e-5f)
            return;
        tapEnv = std::max(tapEnv, amp * (0.6f + 0.6f * tone));
        tapLowEnv = std::max(tapLowEnv, amp * (1.0f - 0.5f * tone));
        idle = 0;
    }

    // The hand resting on the strings: the sympathetic ones stop too.
    void dampSympathy(bool on) { handTo = on ? 0.9985f : 1.0f; }

    void process(const float *inL, const float *inR, float *outL, float *outR, int n, bool withRoom = true,
                 bool withSympathy = true) {
        float sum = tapEnv + tapLowEnv;
        for (int i = 0; i < n; ++i)
            sum += std::fabs(inL[i]) + std::fabs(inR[i]);
        idle = sum > 1e-7f ? 0 : idle + n;
        if (idle > int(4.0f * rate))
            return;
        constexpr float kDirect = 0.62f, kModal = 0.60f, kCouple = 0.0022f, kSympWet = 0.30f, kRoomWet = 0.16f,
                        kDenseWet = 0.8f;
        for (int i = 0; i < n; ++i) {
            float xl = inL[i], xr = inR[i];
            handNow += (handTo - handNow) * 0.002f;
            if (withSympathy) {
                const float feed = kCouple * (xl + xr);
                float sl = 0, sr = 0;
                for (auto &s : symp) {
                    s.hand = handNow;
                    const float y = s.step(feed);
                    sl += y * s.gl;
                    sr += y * s.gr;
                }
                xl += kSympWet * sl;
                xr += kSympWet * sr;
            }
            float knock = 0.0f;
            if (tapEnv > 1e-6f || tapLowEnv > 1e-6f) {
                const float nz = rng.bipolar();
                knock = 3.0f * tapBp.step(nz) * tapEnv + 0.8f * tapLow.step(nz) * tapLowEnv;
                tapEnv *= tapFall;
                tapLowEnv *= tapLowFall;
            }
            // (The knock is the hand on the top and the strings: heard mostly
            // straight, only a little through the air cavity, so it stays a
            // chk and does not ring the boom.)
            const float mono = 0.5f * (xl + xr) + 0.25f * knock;
            float bl = 0, br = 0;
            for (int m = 0; m < kModes; ++m) {
                const float y = modes[m].step(mono);
                bl += y * mGL[m];
                br += y * mGR[m];
            }
            // The fret mic (left) hears more string, the body mic (right)
            // more box.
            float dl = shelfL.step(scoopL.step(presL.step(dirLpL.step(dirHpL.step(xl)))));
            float dr = shelfR.step(scoopR.step(presR.step(dirLpR.step(dirHpR.step(xr)))));
            // Above 1 kHz each mic hears part of the strings straight and
            // the rest through its own patch of the top (decorrelated).
            dense[denseW] = denseHp.step(0.5f * (dl + dr));
            float wl = 0, wr = 0;
            for (int k = 0; k < kTaps; ++k) {
                wl += tapG[0][k] * dense[(denseW - tapAt[0][k]) & kDenseMask];
                wr += tapG[1][k] * dense[(denseW - tapAt[1][k]) & kDenseMask];
            }
            denseW = (denseW + 1) & kDenseMask;
            const float hl = splitL.step(dl), hr = splitR.step(dr);
            dl += -0.3f * hl + kDenseWet * wl;
            dr += -0.3f * hr + kDenseWet * wr;
            float yl = 1.08f * kDirect * dl + 0.86f * kModal * bl;
            float yr = 0.92f * kDirect * dr + 1.14f * kModal * br;
            yl += 0.75f * knock;
            yr += 0.75f * knock;
            if (withRoom) {
                roomL[roomW] = yl;
                roomR[roomW] = yr;
                static constexpr float g[5] = {0.36f, 0.27f, 0.2f, 0.15f, 0.11f};
                float el = 0, er = 0;
                for (int k = 0; k < 5; ++k) {
                    el += g[k] * ((k & 1) ? roomL : roomR)[(roomW - erL[k]) & kRoomMask];
                    er += g[k] * ((k & 1) ? roomR : roomL)[(roomW - erR[k]) & kRoomMask];
                }
                roomW = (roomW + 1) & kRoomMask;
                yl += kRoomWet * roomLpL.step(el);
                yr += kRoomWet * roomLpR.step(er);
            }
            yl = outHpL.step(yl);
            yr = outHpR.step(yr);
            constexpr float kLimKnee = 0.62f, kLimRoom = 0.14f;
            const float pk = std::max(std::fabs(yl), std::fabs(yr));
            limEnv = pk > limEnv ? limEnv + (pk - limEnv) * limAtk : limEnv * limRel;
            if (limEnv > kLimKnee) {
                const float gg = softKnee(limEnv, kLimKnee, kLimRoom) / limEnv;
                yl *= gg;
                yr *= gg;
            }
            outL[i] += dcL.step(softKnee(yl, 0.8f, 0.15f));
            outR[i] += dcR.step(softKnee(yr, 0.8f, 0.15f));
        }
    }
};

// --- the fretting hand: chord shapes ----------------------------------------------

struct Shape {
    int fret[kStrings] = {-1, -1, -1, -1, -1, -1}; // −1 muted; absolute frets (the capo's included)
    float midi[kStrings] = {};
    int capo = 0;
    int count = 0;  // strings sounding
    int lowest = 0; // the lowest string sounding (a downstroke starts here)
    bool barre = false;
    bool valid = false;
};

// A chord as a guitarist plays it: `rel` holds the chord's notes as
// semitones above its root (0..11, the root first), `rootPc` the root's
// pitch class (0 = C). `reg` is the page's register: 0 open chords and
// barres near the nut, −1 the same preferring full six-string shapes, +1 a
// capo at 2..7 and open shapes over it, +2 a capo at 5..9, +3 a capo at
// 8..12. Every shape has the root in the bass, at most four fingers (or a
// barre and three), a four-fret reach and every chord tone (a seventh
// chord may leave out its fifth).
// The chord book: open shapes (frets over the nut or the capo, −1 muted)
// and the movable E- and A-shape barres (frets over the barre).
inline bool knownShape(const int *rel, bool movable) {
    static const int8_t open[][kStrings] = {
        // C
        {-1, 3, 2, 0, 1, 0}, {-1, 3, 2, 3, 1, 0}, {-1, 3, 2, 0, 0, 0}, {-1, 3, 2, 0, 3, 0}, {-1, 3, 3, 0, 1, 1},
        {-1, 3, 0, 0, 1, 0}, {-1, 3, 2, 0, 1, 3},
        // A
        {-1, 0, 2, 2, 2, 0}, {-1, 0, 2, 2, 1, 0}, {-1, 0, 2, 0, 2, 0}, {-1, 0, 2, 0, 1, 0}, {-1, 0, 2, 1, 2, 0},
        {-1, 0, 2, 2, 3, 0}, {-1, 0, 2, 2, 0, 0}, {-1, 0, 2, 4, 2, 0}, {-1, 0, 2, 2, -1, -1},
        // G
        {3, 2, 0, 0, 0, 3}, {3, 2, 0, 0, 3, 3}, {3, 2, 0, 0, 0, 1}, {3, 2, 0, 0, 0, 2}, {3, 3, 0, 0, 1, 3},
        {3, 0, 0, 0, 0, 3}, {3, -1, 0, 0, 3, 3}, {3, 1, 0, 0, 3, 3}, {3, 2, 0, 2, 0, 3},
        // E
        {0, 2, 2, 1, 0, 0}, {0, 2, 2, 0, 0, 0}, {0, 2, 0, 1, 0, 0}, {0, 2, 0, 0, 0, 0}, {0, 2, 1, 1, 0, 0},
        {0, 2, 2, 2, 0, 0}, {0, 2, 4, 1, 0, 0}, {0, 2, 2, 4, 0, 0}, {0, 2, 4, 0, 0, 0}, {0, 2, 2, -1, -1, -1},
        {0, 0, 2, 2, 0, 0}, {0, 2, 2, 2, 0, 2},
        // D
        {-1, -1, 0, 2, 3, 2}, {-1, -1, 0, 2, 3, 1}, {-1, -1, 0, 2, 1, 2}, {-1, -1, 0, 2, 1, 1}, {-1, -1, 0, 2, 2, 2},
        {-1, -1, 0, 2, 3, 3}, {-1, -1, 0, 2, 3, 0}, {-1, -1, 0, 2, 3, -1}, {-1, 0, 0, 2, 3, 2},
        // F, B7
        {-1, -1, 3, 2, 1, 0}, {-1, -1, 3, 2, 1, 1}, {1, -1, 3, 2, 1, 0}, {-1, 2, 1, 2, 0, 2},
    };
    static const int8_t barre[][kStrings] = {
        // E shape: major, minor, 7, m7, sus4, 5
        {0, 2, 2, 1, 0, 0}, {0, 2, 2, 0, 0, 0}, {0, 2, 0, 1, 0, 0}, {0, 2, 0, 0, 0, 0}, {0, 2, 2, 2, 0, 0},
        {0, 2, 2, -1, -1, -1}, {0, 2, 2, -1, 0, 0},
        // A shape: major, minor, 7, m7, maj7, sus4, sus2, 5
        {-1, 0, 2, 2, 2, 0}, {-1, 0, 2, 2, 1, 0}, {-1, 0, 2, 0, 2, 0}, {-1, 0, 2, 0, 1, 0}, {-1, 0, 2, 1, 2, 0},
        {-1, 0, 2, 2, 3, 0}, {-1, 0, 2, 2, 0, 0}, {-1, 0, 2, 2, -1, -1},
    };
    auto match = [&](const int8_t *t) {
        for (int s = 0; s < kStrings; ++s)
            if (t[s] != rel[s])
                return false;
        return true;
    };
    if (movable) {
        for (const auto &t : barre)
            if (match(t))
                return true;
        return false;
    }
    for (const auto &t : open)
        if (match(t))
            return true;
    return false;
}
constexpr float kTemplateBonus = 3.0f;

inline Shape findShape(int rootPc, const int *rel, int nRel, int reg) {
    rootPc = ((rootPc % 12) + 12) % 12;
    nRel = std::clamp(nRel, 1, 4);
    int want = 0; // the chord's pitch classes, relative to the root, as bits
    for (int i = 0; i < nRel; ++i)
        want |= 1 << (((rel[i] % 12) + 12) % 12);
    want |= 1; // the root
    const int tones = __builtin_popcount(unsigned(want));
    const bool fifthOptional = tones >= 4 && (want & (1 << 7));
    const int minSounding = tones <= 2 ? 3 : 4;
    reg = std::clamp(reg, -2, 3);
    int capoLo = 0, capoHi = 0, capoPref = 0;
    if (reg == 1)
        capoLo = 2, capoHi = 7, capoPref = 4;
    else if (reg == 2)
        capoLo = 5, capoHi = 9, capoPref = 7;
    else if (reg >= 3)
        capoLo = 8, capoHi = 12, capoPref = 10;
    const bool full = reg < 0;

    Shape best;
    float bestCost = 1e9f;
    int cur[kStrings];
    for (int capo = capoLo; capo <= capoHi; ++capo) {
        const int pLo = capo + 1, pHi = capo == 0 ? 10 : capo + 1;
        for (int p = pLo; p <= pHi; ++p) {
            // Each string's choices: muted, open (at the capo), or a fret in
            // the hand's reach p..p+3, as long as it is a chord tone.
            int opts[kStrings][6], nOpt[kStrings];
            for (int s = 0; s < kStrings; ++s) {
                nOpt[s] = 0;
                opts[s][nOpt[s]++] = -1;
                auto ok = [&](int f) { return (want >> ((kOpenMidi[s] + f - rootPc + 1200) % 12)) & 1; };
                if (ok(capo))
                    opts[s][nOpt[s]++] = capo;
                for (int f = p; f <= p + 3 && f <= 15; ++f)
                    if (ok(f))
                        opts[s][nOpt[s]++] = f;
            }
            // Depth-first over the six strings, low to high.
            auto evaluate = [&]() {
                int lowest = -1, count = 0, gaps = 0, covered = 0, opens = 0, thirds = 0, roots = 0;
                int fretted = 0, fmin = 99, fmax = -1;
                for (int s = 0; s < kStrings; ++s) {
                    if (cur[s] < 0) {
                        if (lowest >= 0)
                            ++gaps;
                        continue;
                    }
                    if (lowest < 0)
                        lowest = s;
                    ++count;
                    const int pc = (kOpenMidi[s] + cur[s] - rootPc + 1200) % 12;
                    covered |= 1 << pc;
                    opens += cur[s] == capo;
                    thirds += pc == 3 || pc == 4;
                    roots += pc == 0;
                    if (cur[s] > capo) {
                        ++fretted;
                        fmin = std::min(fmin, cur[s]);
                        fmax = std::max(fmax, cur[s]);
                    }
                }
                // Muted strings at the top are not gaps: they are counted
                // on their own below.
                for (int s = kStrings - 1; s >= 0 && cur[s] < 0; --s)
                    --gaps;
                if (count < minSounding || gaps > 1)
                    return;
                int missing = want & ~covered;
                if (missing == (1 << 7) && fifthOptional)
                    missing = 0;
                if (missing)
                    return;
                // The hand: four fingers, or a barre at the lowest fret
                // across every string above it and three fingers.
                bool barre = false;
                int fingers = fretted;
                if (fretted > 4) {
                    int from = -1;
                    for (int s = 0; s < kStrings; ++s)
                        if (cur[s] == fmin) {
                            from = s;
                            break;
                        }
                    for (int s = from; s < kStrings; ++s)
                        if (cur[s] == capo || (cur[s] >= 0 && cur[s] < fmin))
                            return; // an open string under the barre
                    fingers = 1;
                    for (int s = 0; s < kStrings; ++s)
                        if (cur[s] > fmin)
                            ++fingers;
                        else if (s < from && cur[s] > capo)
                            ++fingers;
                    if (fingers > 4)
                        return;
                    barre = true;
                }
                // The bass is the lowest note; strings crossing below the
                // one under them sound muddled in a strum.
                int crossings = 0, prevMidi = -1, topMutes = 0, muddy = 0, awkward = 0;
                for (int s = 0; s < kStrings; ++s) {
                    if (cur[s] < 0)
                        continue;
                    const int m = kOpenMidi[s] + cur[s];
                    if (m < kOpenMidi[lowest] + cur[lowest])
                        return;
                    crossings += prevMidi >= 0 && m < prevMidi;
                    prevMidi = m;
                    const int pc = (m - rootPc + 1200) % 12;
                    muddy += s != lowest && m < 47 && (pc == 3 || pc == 4);
                }
                for (int s = kStrings - 1; s >= 0 && cur[s] < 0; --s)
                    ++topMutes;
                // Two fingers at one fret with an open string ringing
                // between them, not barred: a knot.
                if (!barre)
                    for (int a = 0; a < kStrings; ++a)
                        for (int b = a + 2; b < kStrings; ++b)
                            if (cur[a] > capo && cur[a] == cur[b])
                                for (int q = a + 1; q < b; ++q)
                                    awkward += cur[q] == capo;
                float c = (full ? 2.6f : 1.5f) * float(kStrings - count) + 2.4f * float(gaps) +
                          1.1f * float(topMutes) + (barre ? 1.2f : 0.0f) + 0.3f * float(fingers) +
                          0.7f * float(crossings) + 1.0f * float(muddy) + 1.0f * float(awkward);
                const int pos = fretted > 0 ? fmin : capo + 1;
                if (fretted > 0) {
                    // A stretch: four frets is a reach low on the neck.
                    const int span = fmax - fmin;
                    const bool low = fmin - capo <= 5;
                    c += span >= 3 ? (low ? 1.9f : 1.0f) : span == 2 ? (low ? 0.45f : 0.25f) : 0.0f;
                }
                c += 0.55f * float(std::max(0, pos - (capo + 1)));
                c += 0.5f * float(std::abs(capo - capoPref));
                c -= (pos <= capo + 3 ? 0.5f : pos <= capo + 5 ? 0.0f : -0.3f) * float(opens);
                c += 0.8f * float(std::max(0, thirds - 1));
                c -= roots >= 2 ? 0.35f : 0.0f;
                if (!(covered & (1 << 7)) && (want & (1 << 7)))
                    c += 0.4f;
                if (fingers == 4 && !barre)
                    c += 0.6f; // the whole hand, no barre
                // The shapes players know: an open chord (over the capo) or
                // an E- or A-shape barre, exactly.
                if (c - kTemplateBonus < bestCost) {
                    int relOpen[kStrings], relBarre[kStrings];
                    for (int q = 0; q < kStrings; ++q) {
                        relOpen[q] = cur[q] < 0 ? -1 : cur[q] - capo;
                        relBarre[q] = cur[q] < 0 ? -1 : cur[q] - fmin;
                    }
                    if (knownShape(relOpen, false) || (barre && knownShape(relBarre, true)))
                        c -= kTemplateBonus;
                }
                if (c < bestCost) {
                    bestCost = c;
                    best = Shape{};
                    best.valid = true;
                    best.capo = capo;
                    best.count = count;
                    best.lowest = lowest;
                    best.barre = barre;
                    for (int s = 0; s < kStrings; ++s) {
                        best.fret[s] = cur[s];
                        best.midi[s] = cur[s] >= 0 ? float(kOpenMidi[s] + cur[s]) : 0.0f;
                    }
                }
            };
            // An iterative walk (no recursion on the audio thread's stack).
            int idx[kStrings] = {};
            int s = 0;
            while (s >= 0) {
                if (s == kStrings) {
                    evaluate();
                    --s;
                    if (s >= 0)
                        ++idx[s];
                    continue;
                }
                if (idx[s] >= nOpt[s]) {
                    idx[s] = 0;
                    --s;
                    if (s >= 0)
                        ++idx[s];
                    continue;
                }
                const int f = opts[s][idx[s]];
                // Below the bass, strings are muted; the bass is the root.
                bool started = false;
                for (int q = 0; q < s; ++q)
                    started |= cur[q] >= 0;
                if (!started && f >= 0 && (kOpenMidi[s] + f - rootPc + 1200) % 12 != 0) {
                    ++idx[s];
                    continue;
                }
                if (!started && f < 0 && s >= kStrings - minSounding) {
                    ++idx[s];
                    continue;
                }
                cur[s] = f;
                ++s;
            }
        }
    }
    return best;
}

// The shapes found so far, so a chord is worked out once: a small table
// filled as chords are played (no allocation).
class ShapeCache {
public:
    const Shape &get(int rootPc, const int *rel, int nRel, int reg) {
        int want = 1;
        for (int i = 0; i < nRel; ++i)
            want |= 1 << (((rel[i] % 12) + 12) % 12);
        const uint32_t key = uint32_t(((rootPc % 12) + 12) % 12) | (uint32_t(want) << 4) |
                             (uint32_t(std::clamp(reg, -2, 3) + 2) << 16) | (1u << 20);
        for (int i = 0; i < kSize; ++i)
            if (m_key[i] == key)
                return m_shape[i];
        const int slot = m_next;
        m_next = (m_next + 1) % kSize;
        m_key[slot] = key;
        m_shape[slot] = findShape(rootPc, rel, nRel, reg);
        return m_shape[slot];
    }

private:
    static constexpr int kSize = 128; // a song's chords in every register it uses
    uint32_t m_key[kSize] = {};
    Shape m_shape[kSize];
    int m_next = 0;
};

} // namespace tf::acoustic
