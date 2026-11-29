#pragma once

// The West African kora, as physics (Arp "kora"):
//   the strings  twenty-one strings of nylon (fishing line today; twisted
//                antelope hide once) in two rows, eleven for the left hand
//                and ten for the right, interleaved so that the scale's
//                neighbouring notes lie under alternate hands: a running
//                kumbengo ostinato ripples left, right, left. Each string is a
//                waveguide loop with nylon's losses, held to the neck by a
//                leather tuning ring (konso), and plucked by the thumbs (the
//                bass and middle) and the index fingers (the treble).
//   the pluck    the fingertip with a little nail, as a harpist's: a released
//                triangle at about a fifth to a third of the string, its
//                corner rounded by the flesh (softer than a plectrum), the
//                thumb heavier and rounder than the index.
//   the bridge   a tall notched hardwood bridge standing on the skin, lifting
//                the strings off it: all twenty-one push on one bridge, so the
//                body below is one instrument, shared by every note.
//   nyenyemo     the buzzer: a thin tin plate set with loose metal rings,
//                slotted onto the top of the bridge. When the bridge swings
//                hard enough the plate and rings lift and land, once a period:
//                a bright, pitch-synchronous sizzle on the louder notes only
//                (many modern players take it off; the switch does too).
//   the body     a large half calabash (40–60 cm across) covered by cowhide
//                nailed down with tacks, a sound hole in its side: a deep
//                Helmholtz air mode (about 80 Hz) under the strong, heavily
//                damped modes of a thick skin (from about 180 Hz, in a
//                membrane's ratios), which give the kora its round, drummy
//                bloom under a harp's ring.
//
// Header-only, allocation-free, fixed-size buffers; sleeps when silent.

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "dsp.h"
#include "plucked.h"

namespace tf::kora {

using plucked::Loop;
using plucked::Mode;
using plucked::Stroke;

// Which of the two rows a note's string is on: the scale steps alternate.
// (Counted in the heptatonic scale's steps from the kora's lowest F.)
inline bool leftRow(float midi) {
    const int st = int(std::lround(midi)) - 41; // F2
    const int oct = st >= 0 ? st / 12 : -((11 - st) / 12);
    const int pc = st - 12 * oct;
    static const int stepOf[12] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};
    const int step = oct * 7 + stepOf[pc];
    return (step & 1) == 0;
}

// One kora string.
class String {
public:
    void init(float rate) {
        m_rate = rate;
        m_dGlide = 1.0f - std::exp(-1.0f / (0.002f * rate));
        m_gGlide = 1.0f - std::exp(-1.0f / (0.004f * rate));
        m_bloomFall = std::exp(-1.0f / (0.05f * rate));
        m_envFall = std::exp(-1.0f / (0.03f * rate));
        m_nailFall = std::exp(-1.0f / (0.0004f * rate));
        m_nailBp.set(3800.0f, 1.2f, rate);
        clear();
    }
    void clear() {
        m_loop.clear();
        m_stroke = Stroke{};
        m_live = false;
        m_env = 0;
        m_prev = 0;
        m_bloom = 0;
        m_nail = 0;
        m_count = 0;
        m_quiet = 0;
        m_nailBp.reset();
    }
    // A pluck: force 0..1; bright 0 (all flesh, thumb) to 1 (index with nail).
    void pluck(float midi, float force, float bright, uint32_t seed) {
        force = std::isfinite(force) ? clampf(force, 0.0f, 1.0f) : 0.5f;
        bright = std::isfinite(bright) ? clampf(bright, 0.0f, 1.0f) : 0.5f;
        if (!std::isfinite(midi))
            midi = 60.0f;
        Rng r(seed | 1u);
        const bool fresh = !m_live;
        m_midi = clampf(midi, 28.0f, 100.0f);
        const float hz = midiToHz(m_midi);
        // Nylon, on a skin bridge: the skin takes energy, so it rings shorter
        // than a concert harp, and the upper partials go quickly.
        const float t60 = clampf(3.4f * std::pow(110.0f / hz, 0.42f), 0.9f, 4.8f);
        m_loop.design(hz, m_rate, t60, 0.6f, 3000.0f);
        m_bloom = 0.06f * force * force;
        m_loop.retune(midiToHz(m_midi + m_bloom), m_rate);
        if (fresh)
            m_loop.snap();
        else
            m_loop.grab(0.6f, 0.0015f, m_rate); // the finger lands on the ringing string
        m_loop.gScaleTarget = 1.0f;
        // The thumb plays the lower strings, the index the upper ones.
        const bool thumb = m_midi < 62.0f;
        // (Never quite the same place twice: no comb hole sits still.)
        const float beta = ((thumb ? 0.30f : 0.22f) - 0.08f * bright) * (1.0f + 0.25f * r.bipolar());
        const float flesh = (thumb ? 900.0f : 2300.0f) * std::exp2(1.6f * bright + 0.5f * force);
        m_stroke.start(m_rate / hz, beta, 0.25f + 0.75f * force, flesh, m_rate, 0);
        m_nail = (thumb ? 0.0f : 0.016f) * bright * (0.4f + 0.6f * force);
        m_live = true;
    }
    void damp(float seconds) { m_loop.gScaleTarget = std::pow(10.0f, -3.0f / (std::max(seconds, 0.02f) * m_loop.hz)); }
    bool active() const { return m_live; }
    float level() const { return m_env; }
    inline float step() {
        if (!m_live)
            return 0.0f;
        if (m_bloom > 1e-4f) {
            m_bloom *= m_bloomFall;
            if ((++m_count & 15) == 0)
                m_loop.retune(midiToHz(m_midi + m_bloom), m_rate);
        }
        const float x = m_loop.tick(m_stroke.next(), m_dGlide, m_gGlide);
        float out = (x - m_prev) * (m_loop.d * 0.11f);
        m_prev = x;
        if (m_nail > 1e-6f) {
            out += m_nailBp.step(m_noise.bipolar()).band * m_nail;
            m_nail *= m_nailFall;
        }
        const float a = std::fabs(out);
        m_env = a > m_env ? a : m_env * m_envFall;
        if (m_env < 1e-5f && !m_stroke.busy()) {
            if (++m_quiet > 2048)
                clear();
        } else {
            m_quiet = 0;
        }
        return out;
    }

private:
    float m_rate = 48000;
    Loop m_loop;
    Stroke m_stroke;
    Svf m_nailBp;
    Rng m_noise{0x6b6f7261u};
    float m_midi = 60, m_prev = 0, m_bloom = 0, m_bloomFall = 0.999f;
    float m_env = 0, m_envFall = 0.999f, m_nail = 0, m_nailFall = 0.95f;
    float m_dGlide = 0.01f, m_gGlide = 0.01f;
    uint32_t m_count = 0;
    int m_quiet = 0;
    bool m_live = false;
};

// The calabash, its skin, the bridge and the nyenyemo, shared by every
// string (all of them stand on one bridge).
class Body {
public:
    static constexpr int kModes = 9;
    void init(float rate) {
        m_rate = rate;
        // The calabash's air (Helmholtz, through the side hole), then the
        // cowhide's modes in an ideal membrane's ratios (01, 11, 21, 02, 31,
        // 12, 41), heavily damped by the thick hide and the tacked rim, then
        // the bridge/neck rocking.
        static const float spec[kModes][4] = {
            {82.0f, 7.0f, 0.95f, 0.0f},   {178.0f, 6.0f, 0.85f, 0.0f},  {284.0f, 7.0f, -0.55f, -0.4f},
            {381.0f, 8.0f, 0.42f, 0.4f},  {409.0f, 8.0f, -0.34f, -0.3f}, {467.0f, 9.0f, 0.30f, 0.5f},
            {521.0f, 9.0f, -0.24f, -0.5f}, {563.0f, 9.0f, 0.20f, 0.3f},  {1150.0f, 6.0f, 0.16f, 0.0f},
        };
        for (int i = 0; i < kModes; ++i)
            m_m[i].set(spec[i][0], spec[i][1], spec[i][2], spec[i][3], rate);
        m_buzzA.set(3300.0f, 7.0f, rate);
        m_buzzB.set(5600.0f, 6.0f, rate);
        m_buzzC.set(8100.0f, 5.0f, rate);
        m_buzzD.set(4300.0f, 7.0f, rate);
        m_bridgeLp.set(900.0f, rate);
        m_hp.set(40.0f, 0.6f, rate);
        m_hpR.set(40.0f, 0.6f, rate);
        m_buzzFall = std::exp(-1.0f / (0.009f * rate));
        m_envFall = std::exp(-1.0f / (0.01f * rate));
        clear();
    }
    void clear() {
        for (auto &x : m_m)
            x.f.reset();
        for (Svf *f : {&m_buzzA, &m_buzzB, &m_buzzC, &m_buzzD, &m_hp, &m_hpR})
            f->reset();
        m_bridgeLp.y = 0;
        m_buzz = 0;
        m_was = 0;
        m_idle = 0;
        m_ampEnv = 0;
        m_dHp = m_dHp1 = 0;
    }
    // The nyenyemo on the bridge (the switch), and how readily it buzzes.
    void setBuzz(bool on, float threshold = 0.09f) {
        m_buzzOn = on;
        m_thr = std::max(threshold, 1e-4f);
    }
    // Strings in (stereo, each string where its row is), the kora out.
    void process(const float *inL, const float *inR, float *outL, float *outR, int n) {
        float sum = 0;
        for (int i = 0; i < n; ++i)
            sum += std::fabs(inL[i]) + std::fabs(inR[i]);
        m_idle = sum > 1e-7f ? 0 : m_idle + n;
        if (m_idle > int(1.5f * m_rate))
            return;
        for (int i = 0; i < n; ++i) {
            const float mono = 0.5f * (inL[i] + inR[i]);
            float bl = 0, br = 0;
            for (auto &x : m_m) {
                const float b = x.f.step(mono).band * x.k;
                bl += b * x.gl;
                br += b * x.gr;
            }
            // The bridge's swing; the plate rides it, and when the bridge
            // falls away faster than the plate can follow, the plate lifts
            // and lands a moment later: one tick a period, on loud notes.
            const float bridge = m_bridgeLp.step(mono);
            const float a = std::fabs(bridge);
            m_ampEnv = a > m_ampEnv ? a : m_ampEnv * m_envFall;
            const float thr = m_thr;
            if (m_buzzOn && m_was >= 0.0f && bridge < 0.0f && m_ampEnv > thr) {
                const float over = std::min((m_ampEnv - thr) / thr, 3.0f);
                m_buzz += 0.012f * over * (0.8f + 0.4f * m_rng.unit());
                // Each landing rattles the rings a little differently.
                if ((++m_ticks & 3) == 0) {
                    m_buzzA.set(3300.0f * (1.0f + 0.08f * m_rng.bipolar()), 7.0f, m_rate);
                    m_buzzB.set(5600.0f * (1.0f + 0.08f * m_rng.bipolar()), 6.0f, m_rate);
                    m_buzzD.set(4300.0f * (1.0f + 0.08f * m_rng.bipolar()), 7.0f, m_rate);
                }
            }
            m_was = bridge;
            float buzz = 0, buzzR = 0;
            if (m_buzz > 1e-6f) {
                // The plate and its rings, each ring where it hangs: left and
                // right hear them in different proportions.
                const float e = m_buzz * m_rng.bipolar(), e2 = m_buzz * m_rng.bipolar();
                const float a = m_buzzA.step(e).band, b2 = m_buzzB.step(e2).band, c = m_buzzC.step(e).band,
                            d2 = m_buzzD.step(e2).band;
                buzz = a + 0.4f * b2 + 0.5f * c + 0.8f * d2;
                buzzR = 0.5f * a + 0.9f * b2 + 0.3f * c + 0.6f * d2;
                m_buzz *= m_buzzFall;
            }
            // The strings' own radiation and the bridge's, over the skin.
            const float d = mono;
            m_dHp = 0.99f * (m_dHp + d - m_dHp1);
            m_dHp1 = d;
            const float dl = 0.55f * inL[i] + 0.25f * m_dHp, dr = 0.55f * inR[i] + 0.25f * m_dHp;
            outL[i] += m_hp.step(bl + dl + buzz).high;
            outR[i] += m_hpR.step(br + dr + buzzR).high;
        }
    }

private:
    float m_rate = 48000;
    Mode m_m[kModes];
    Svf m_buzzA, m_buzzB, m_buzzC, m_buzzD, m_hp, m_hpR;
    uint32_t m_ticks = 0;
    OnePoleLp m_bridgeLp;
    Rng m_rng{0x6e79656eu};
    float m_buzz = 0, m_buzzFall = 0.97f, m_was = 0, m_ampEnv = 0, m_thr = 0.09f, m_envFall = 0.998f;
    float m_dHp = 0, m_dHp1 = 0;
    int m_idle = 0;
    bool m_buzzOn = true;
};

} // namespace tf::kora
