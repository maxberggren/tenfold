// The Fender Precision Bass (pbass.h): flatwound electric bass physics and
// Bass page integration — tuning across E1–G4, stiff-string dispersion and
// pluck pitch transient, split-coil magnetic pickup comb signature (~28% from
// bridge), fingerstyle-to-slap dynamics, Motown palm mute, vintage amp/cab
// coloration, legato slides, audio hygiene (zero DC, zero NaN, mono low end),
// save/reopen, and CPU budget.

#include <QJsonArray>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#include "bass.h"
#include "offline.h"
#include "parts.h"
#include "pbass.h"
#include "testkit.h"

using namespace tf;
using pbass::PBass;

namespace {

constexpr float kRate = 48000.0f;

template <typename... A>
std::string fmt(const char *f, A... a) {
    char buf[256];
    std::snprintf(buf, sizeof buf, f, a...);
    return buf;
}
template <typename... A>
QString qfmt(const char *f, A... a) {
    return QString::fromStdString(fmt(f, a...));
}

// --- standalone PBass helpers -----------------------------------------------

std::vector<float> runBass(PBass &b, double seconds) {
    std::vector<float> out;
    float buf[64];
    const int blocks = int(seconds * kRate) / 64;
    out.reserve(size_t(blocks * 64));
    for (int i = 0; i < blocks; ++i) {
        std::fill(buf, buf + 64, 0.0f);
        b.render(buf, 64);
        out.insert(out.end(), buf, buf + 64);
    }
    return out;
}

PBass fresh(float rate = kRate) {
    PBass b;
    b.init(rate, 0x50BA55u);
    return b;
}

PBass::Stroke stroke(float vel, float tone = 0.5f, float spot = 0.3f, float slap = 0.0f, float mute = 0.0f) {
    PBass::Stroke st;
    st.vel = vel;
    st.tone = tone;
    st.spot = spot;
    st.slap = slap;
    st.mute = mute;
    return st;
}

std::vector<float> pluckOne(float hz, PBass::Stroke st, double seconds, PBass::Tap tap = PBass::Sound) {
    PBass b = fresh();
    b.setTap(tap);
    b.pluck(hz, st);
    return runBass(b, seconds);
}

// Hann-windowed DFT power at hz over [a, a + n), in dB.
double powerAt(const std::vector<float> &x, size_t a, size_t n, double hz) {
    double re = 0.0, im = 0.0;
    const double w = 2.0 * M_PI * hz / kRate;
    for (size_t i = 0; i < n && a + i < x.size(); ++i) {
        const double v = double(x[a + i]) * (0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(n)));
        re += v * std::cos(w * double(i));
        im += v * std::sin(w * double(i));
    }
    return 10.0 * std::log10((re * re + im * im) / (double(n) * double(n)) + 1e-30);
}

// Strongest spectral peak within ±span fraction of hz.
double peakNear(const std::vector<float> &x, size_t a, size_t n, double hz, double span, double *at = nullptr) {
    double best = -1e9, bestHz = hz;
    const double step = std::max(0.05, hz * 0.0005);
    for (double f = hz * (1.0 - span); f <= hz * (1.0 + span); f += step) {
        const double p = powerAt(x, a, n, f);
        if (p > best) {
            best = p;
            bestHz = f;
        }
    }
    if (at)
        *at = bestHz;
    return best;
}

double rmsDb(const std::vector<float> &x, double t0, double t1) {
    double e = 0.0;
    size_t n = 0;
    const size_t a = size_t(t0 * kRate), b = std::min(x.size(), size_t(t1 * kRate));
    for (size_t i = a; i < b; ++i, ++n)
        e += double(x[i]) * double(x[i]);
    return 10.0 * std::log10(e / double(std::max<size_t>(n, 1)) + 1e-30);
}

// Power-weighted spectral centroid (Hz) over [t0, t1) from 30 Hz to 8 kHz,
// sampled on the window's true frequency resolution so no harmonics are skipped.
double spectralCentroid(const std::vector<float> &x, double t0, double t1) {
    const size_t a = size_t(t0 * kRate);
    const size_t n = std::min(x.size() - std::min(a, x.size()), size_t((t1 - t0) * kRate));
    if (n < 64)
        return 0.0;
    const double step = std::max(2.0, std::min(8.0, 0.75 * double(kRate) / double(n)));
    double num = 0.0, den = 0.0;
    for (double f = 30.0; f <= 8000.0; f += step) {
        const double p = std::pow(10.0, powerAt(x, a, n, f) / 10.0);
        num += f * p;
        den += p;
    }
    return den > 0.0 ? num / den : 0.0;
}

// Band energy in dB relative to full-band power over [t0, t1).
double bandShareDb(const std::vector<float> &x, double t0, double t1, double lo, double hi) {
    const size_t a = size_t(t0 * kRate);
    const size_t n = std::min(x.size() - std::min(a, x.size()), size_t((t1 - t0) * kRate));
    if (n < 64)
        return -120.0;
    const double step = std::max(4.0, std::min(10.0, 0.85 * double(kRate) / double(n)));
    double all = 0.0, in = 0.0;
    for (double f = 25.0; f <= 10000.0; f += step) {
        const double p = std::pow(10.0, powerAt(x, a, n, f) / 10.0);
        all += p;
        if (f >= lo && f < hi)
            in += p;
    }
    return 10.0 * std::log10(in / std::max(all, 1e-30) + 1e-30);
}

// --- Bass engine rig --------------------------------------------------------

struct FakeAudio : AudioContext {
    Transport tr;
    Harmony h;
    float duckBuf[kBlock] = {};
    const Transport &transport() const override { return tr; }
    const Harmony &harmony() const override { return h; }
    double now() const override { return double(tr.sample) / double(tr.rate); }
    int offsetOf(double t, int n) const override {
        const int o = int((t - now()) * double(tr.rate));
        return o < 0 ? 0 : std::min(o, n - 1);
    }
    void pump(int, float) override {}
    void setChord(int, const int *, int) override {}
    const float *duck() const override { return duckBuf; }
};

struct Rig {
    FakeAudio ctx;
    std::unique_ptr<PartEngine> engine;
    std::vector<float> left, right, mono;
    float pub[kPartData] = {};

    explicit Rig(int root = 9) {
        PartSpec spec = makeBass();
        engine = std::move(spec.engine);
        engine->init(kRate);
        ctx.tr.rate = int(kRate);
        ctx.tr.bpm = 108;
        ctx.tr.beatsPerSample = ctx.tr.bpm / 60.0 / kRate;
        ctx.h.tuning.set(root, 0, 4, false);
    }
    void send(Command c) {
        c.t = 0;
        engine->command(c, ctx);
    }
    void run(double seconds) {
        const int blocks = int(seconds * kRate / kBlock);
        for (int b = 0; b < blocks; ++b) {
            ctx.tr.beat = double(ctx.tr.sample) * ctx.tr.beatsPerSample;
            float l[kBlock] = {}, r[kBlock] = {};
            engine->render(l, r, kBlock, ctx);
            ctx.tr.sample += kBlock;
            left.insert(left.end(), l, l + kBlock);
            right.insert(right.end(), r, r + kBlock);
            for (int i = 0; i < kBlock; ++i)
                mono.push_back(0.5f * (l[i] + r[i]));
            engine->publish(pub);
        }
    }
    double peak() const {
        double p = 0.0;
        for (size_t i = 0; i < left.size(); ++i)
            p = std::max({p, double(std::fabs(left[i])), double(std::fabs(right[i]))});
        return p;
    }
    bool finite() const {
        for (size_t i = 0; i < left.size(); ++i)
            if (!std::isfinite(left[i]) || !std::isfinite(right[i]))
                return false;
        return true;
    }
    double dcOffset() const {
        double sum = 0.0;
        for (float v : mono)
            sum += double(v);
        return mono.empty() ? 0.0 : sum / double(mono.size());
    }
    double sideBelow(double hz) const {
        double side = 0.0, mid = 0.0;
        const size_t n = std::min<size_t>(mono.size(), size_t(0.5 * kRate));
        const size_t from = mono.size() - n;
        for (double f = 20.0; f < hz; f += 4.0) {
            double sr = 0, si = 0, mr = 0, mi = 0;
            const double w = 2.0 * M_PI * f / kRate;
            for (size_t i = 0; i < n; i += 4) {
                const double c = std::cos(w * double(i)), s = std::sin(w * double(i));
                const double l = left[from + i], r = right[from + i];
                sr += (l - r) * c;
                si += (l - r) * s;
                mr += (l + r) * c;
                mi += (l + r) * s;
            }
            side += sr * sr + si * si;
            mid += mr * mr + mi * mi;
        }
        return 10.0 * std::log10((side + 1e-24) / (mid + 1e-24));
    }
    double hzOf(int degree, int octave = 0) const {
        return midiToHz(ctx.h.midi(degree, octave) + bass::rootShift(ctx.h.tuning));
    }
};

Command noteOn(int id, int degree, int flags = 0, float vel = 0.75f, float tone = 0.5f, float morph = 0.3f,
               int octave = 0, float glide = 0.5f) {
    Command c;
    c.type = Command::On;
    c.id = id;
    c.i[0] = degree;
    c.i[1] = octave;
    c.i[2] = flags;
    c.i[3] = bass::PBass;
    c.f[0] = vel;
    c.f[1] = tone;
    c.f[2] = morph;
    c.f[4] = glide;
    c.f[5] = 3;
    return c;
}
Command noteOff(int id) {
    Command c;
    c.type = Command::Off;
    c.id = id;
    return c;
}

// Script prefix selecting P-BASS: Q (SUB), then Left wraps round past FM to P-BASS.
std::string toPBass() { return "page 0 2\nkey 0.05 Q\nkey 0.10 Left\nkey 0.12 Left\n"; }

QJsonObject bassSettings(const QJsonObject &doc) {
    return doc[QStringLiteral("parts")].toArray()[1].toObject()[QStringLiteral("settings")].toObject();
}

} // namespace

class PBassTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("dev", "itStaysFiniteZeroDcAndSleeps itIsChosenSavedAndReopened")
private slots:
    // --- string physics & tuning --------------------------------------------

    void everyNoteFromE1ToG4PlaysInTune() {
        // Test across the full 4-string P-Bass range: E1 (41.2 Hz) through G4 (392 Hz).
        for (int midi : {28, 31, 33, 36, 38, 40, 43, 45, 50, 55, 60, 67}) {
            const float hz = midiToHz(midi);
            const auto x = pluckOne(hz, stroke(0.7f, 0.55f), 1.0);
            double at = 0.0;
            const double p1 = peakNear(x, size_t(0.25 * kRate), size_t(0.70 * kRate), hz, 0.03, &at);
            const double p2 = peakNear(x, size_t(0.25 * kRate), size_t(0.70 * kRate), 2.0 * hz, 0.03);
            const double cents = 1200.0 * std::log2(at / double(hz));
            const QString what = qfmt("MIDI %d (%.2f Hz): measured %.2f Hz (%+.1f c), f1 %.1f dB, f2 %.1f dB",
                                      midi, hz, at, cents, p1, p2);
            QVERIFY2(std::fabs(cents) < 8.0, qPrintable(what));
            // Fundamental must stay authoritative (never buried by more than 10 dB under f2).
            QVERIFY2(p1 > p2 - 10.0, qPrintable(what));
        }
    }

    void stiffStringShowsInharmonicityAndPluckPitchTransient() {
        // Thick wound bass string: higher partials sit measurably sharp of n*f0.
        const float hz = 55.0f; // Open A1
        PBass b = fresh();
        b.setTap(PBass::Pickup);
        b.pluck(hz, stroke(0.85f, 0.85f, 0.4f, 0.5f));
        const double B = b.activeB();
        QVERIFY2(B > 5e-5 && B < 2e-3, qPrintable(qfmt("open A1 inharmonicity B = %.6g", B)));
        const auto x = runBass(b, 1.2);
        double f1 = 0.0, f8 = 0.0;
        peakNear(x, size_t(0.25 * kRate), size_t(0.8 * kRate), hz, 0.03, &f1);
        peakNear(x, size_t(0.15 * kRate), size_t(0.6 * kRate), 8.0 * hz, 0.04, &f8);
        const double stretchCents = 1200.0 * std::log2(f8 / (8.0 * f1));
        QVERIFY2(stretchCents > 2.0 && stretchCents < 80.0,
                 qPrintable(qfmt("f1=%.2f f8=%.2f stretch=%+.1f cents", f1, f8, stretchCents)));

        // Pluck pitch envelope: initial transient (first ~40 ms) starts subtly sharp
        // and settles down to exact fundamental by 0.35 s.
        const auto hard = pluckOne(73.42f, stroke(0.95f, 0.6f, 0.3f, 0.8f), 0.9);
        double earlyHz = 0.0, lateHz = 0.0;
        peakNear(hard, size_t(0.005 * kRate), size_t(0.045 * kRate), 73.42, 0.08, &earlyHz);
        peakNear(hard, size_t(0.35 * kRate), size_t(0.50 * kRate), 73.42, 0.03, &lateHz);
        const double dropCents = 1200.0 * std::log2(earlyHz / lateHz);
        QVERIFY2(dropCents > 6.0 && dropCents < 120.0,
                 qPrintable(qfmt("early=%.2f Hz late=%.2f Hz drop=%+.1f cents", earlyHz, lateHz, dropCents)));
    }

    // --- split-coil P-Bass pickup comb model --------------------------------

    void splitCoilPickupProducesSignaturePBassComb() {
        // At ~28% from the bridge on open E1/A1, sin(n*pi*0.294) produces strong
        // 1st & 2nd harmonics and a deep comb notch near the 7th harmonic
        // (sin(7*pi*0.294) = sin(2.058*pi) ≈ 0.18 vs sin(2*pi*0.294) ≈ 0.96).
        PBass b = fresh();
        b.setTap(PBass::Pickup);
        b.pluck(55.0f, stroke(0.8f, 0.95f, 0.4f, 0.0f));
        const float ratio = b.pickupRatio();
        QVERIFY2(ratio > 0.25f && ratio < 0.31f, qPrintable(qfmt("pickup ratio %.3f", ratio)));
        const auto x = runBass(b, 0.9);
        const size_t a = size_t(0.08 * kRate), n = size_t(0.65 * kRate);
        const double h1 = peakNear(x, a, n, 55.0, 0.03);
        const double h2 = peakNear(x, a, n, 110.0, 0.03);
        const double h3 = peakNear(x, a, n, 165.0, 0.03);
        const double h5 = peakNear(x, a, n, 275.0, 0.04);
        const double h7 = peakNear(x, a, n, 385.0, 0.05);
        const QString what = qfmt("harmonics dB: H1=%.1f H2=%.1f H3=%.1f H5=%.1f H7=%.1f (ratio %.3f)",
                                  h1, h2, h3, h5, h7, ratio);
        // Signature P-Bass: strong fundamental + punchy 2nd harmonic, clear 7th-harmonic comb dip!
        QVERIFY2(h2 > h1 - 6.0 && h2 < h1 + 8.0, qPrintable(what));
        QVERIFY2(h7 < h2 - 14.0 && h7 < h5 - 6.0, qPrintable(what));
    }

    // --- fingerstyle vs slap & tone dynamics --------------------------------

    void softFingerstyleVsHardSlapAndToneControl() {
        const auto soft = pluckOne(55.0f, stroke(0.35f, 0.35f, 0.25f, 0.0f), 0.7);
        const auto med = pluckOne(55.0f, stroke(0.70f, 0.55f, 0.30f, 0.0f), 0.7);
        const auto slap = pluckOne(55.0f, stroke(1.00f, 0.80f, 0.35f, 1.0f), 0.7);

        const double cSoft = spectralCentroid(soft, 0.0, 0.25);
        const double cMed = spectralCentroid(med, 0.0, 0.25);
        const double cSlap = spectralCentroid(slap, 0.0, 0.25);
        const double rSoft = rmsDb(soft, 0.0, 0.3);
        const double rSlap = rmsDb(slap, 0.0, 0.3);
        const double hiSoft = bandShareDb(soft, 0.0, 0.15, 1000.0, 4500.0);
        const double hiSlap = bandShareDb(slap, 0.0, 0.15, 1000.0, 4500.0);
        const QString what = qfmt("centroid soft=%.0f med=%.0f slap=%.0f Hz; rms soft=%.1f slap=%.1f dB; 1-4.5kHz soft=%.1f slap=%.1f dB",
                                  cSoft, cMed, cSlap, rSoft, rSlap, hiSoft, hiSlap);
        QVERIFY2(cMed > cSoft + 30.0, qPrintable(what));
        QVERIFY2(cSlap > cSoft + 200.0, qPrintable(what));
        QVERIFY2(hiSlap > hiSoft + 8.0, qPrintable(what));
        QVERIFY2(rSlap > rSoft + 4.0, qPrintable(what));

        // Vintage bass cab rolls off harsh fizzy top above 6 kHz even on bright slap.
        const double fizz = bandShareDb(slap, 0.0, 0.15, 6000.0, 10000.0);
        QVERIFY2(fizz < -22.0, qPrintable(qfmt("slap >6kHz fizz %.1f dB", fizz)));

        // Slap must keep raw peak bounded (<= 0.85), deliver a genuine >= 3 dB
        // attack-over-body drop (no fundamental bloat or limiter brickwalling),
        // and settle monotonically from its bright attack into warm bass sustain.
        double slapPeak = 0.0;
        for (float v : slap)
            slapPeak = std::max(slapPeak, double(std::fabs(v)));
        const double slapAtkRms = rmsDb(slap, 0.00, 0.10);
        const double slapBodyRms = rmsDb(slap, 0.30, 0.65);
        const double cSlapBody = spectralCentroid(slap, 0.30, 0.65);
        QVERIFY2(slapPeak <= 0.85, qPrintable(qfmt("slap rawPk=%.3f (must be <= 0.85)", slapPeak)));
        QVERIFY2(slapAtkRms >= slapBodyRms + 3.0,
                 qPrintable(qfmt("slap atk=%.2f body=%.2f drop=%.2f dB", slapAtkRms, slapBodyRms, slapAtkRms - slapBodyRms)));
        QVERIFY2(cSlapBody < cSlap,
                 qPrintable(qfmt("slap centroid atk=%.0f body=%.0f Hz", cSlap, cSlapBody)));

        // Slap T60 stays tight and percussive (< 6.0 s, no sustained limiter stretch).
        const auto slapLong = pluckOne(55.0f, stroke(1.00f, 0.80f, 0.35f, 1.0f), 1.3);
        const double slapDrop = (rmsDb(slapLong, 0.02, 0.10) - rmsDb(slapLong, 1.02, 1.10)) / 1.0;
        const double slapT60 = 60.0 / std::max(slapDrop, 0.1);
        QVERIFY2(slapT60 > 2.0 && slapT60 < 6.0, qPrintable(qfmt("slap T60=%.2f s", slapT60)));

        // Passive tone pot smoothly brightens 1–5 kHz at constant velocity.
        double hiTone[3];
        const float tones[3] = {0.15f, 0.50f, 0.85f};
        for (int k = 0; k < 3; ++k) {
            const auto x = pluckOne(55.0f, stroke(0.75f, tones[k], 0.3f, 0.0f), 0.5);
            hiTone[k] = bandShareDb(x, 0.05, 0.45, 1000.0, 5500.0);
        }
        QVERIFY2(hiTone[1] > hiTone[0] + 3.0 && hiTone[2] > hiTone[1] + 3.0,
                 qPrintable(qfmt("tone 1-5.5kHz: %.1f %.1f %.1f dB", hiTone[0], hiTone[1], hiTone[2])));
    }

    // --- Motown palm mute ---------------------------------------------------

    void palmMuteProducesTightMotownDecay() {
        const auto open = pluckOne(55.0f, stroke(0.75f, 0.55f, 0.3f, 0.0f, 0.0f), 1.5);
        const auto muted = pluckOne(55.0f, stroke(0.75f, 0.55f, 0.3f, 0.0f, 1.0f), 1.5);

        const double openAttack = rmsDb(open, 0.0, 0.08);
        const double muteAttack = rmsDb(muted, 0.0, 0.08);
        const double openTail = rmsDb(open, 0.45, 0.70);
        const double muteTail = rmsDb(muted, 0.45, 0.70);
        const double cOpen = spectralCentroid(open, 0.0, 0.25);
        const double cMuted = spectralCentroid(muted, 0.0, 0.25);
        const QString what = qfmt("attack open=%.1f mute=%.1f dB; tail(0.45-0.7s) open=%.1f mute=%.1f dB; centroid open=%.0f mute=%.0f Hz",
                                  openAttack, muteAttack, openTail, muteTail, cOpen, cMuted);
        // Muted still has a punchy initial Motown thump, but decays dramatically faster and darker.
        QVERIFY2(muteAttack > openAttack - 10.0, qPrintable(what));
        QVERIFY2(muteTail < openTail - 18.0, qPrintable(what));
        QVERIFY2(cMuted < cOpen - 20.0, qPrintable(what));

        // Measure T60 estimate on open vs muted (Motown eighth-note thump ~0.45–0.70 s):
        const double openDropPerSec = (rmsDb(open, 0.15, 0.30) - rmsDb(open, 1.15, 1.30)) / 1.0;
        const double muteDropPerSec = (rmsDb(muted, 0.05, 0.12) - rmsDb(muted, 0.35, 0.42)) / 0.30;
        const double openT60 = 60.0 / std::max(openDropPerSec, 0.1);
        const double muteT60 = 60.0 / std::max(muteDropPerSec, 0.1);
        QVERIFY2(openT60 > 2.5 && openT60 < 16.0 && muteT60 > 0.42 && muteT60 < 0.72,
                 qPrintable(qfmt("T60 open=%.2f s, muted=%.2f s", openT60, muteT60)));
    }

    // --- pad pressure progression, level balance & first-note attack --------

    void padPressureProgressesSmoothlyWithoutPrematureSlapOrDeadTop() {
        auto playP = [](float p) {
            const std::string sc = toPBass() + fmt("down 0.25 1 0.2083 0.45 p=%.2f\nup 1.15 1\nend 1.35\n", p);
            return testkit::play(sc);
        };
        const auto t50 = playP(0.50f);
        const auto t60 = playP(0.60f);
        const auto t70 = playP(0.70f);
        const auto t78 = playP(0.78f);
        const auto t88 = playP(0.88f);
        const auto t98 = playP(0.98f);

        auto db = [](const testkit::Take &t, double a, double b) { return 20.0 * std::log10(t.rms(a, b) + 1e-12); };
        auto hi = [](const testkit::Take &t) { return bandShareDb(t.left, 0.25, 0.50, 1000.0, 4500.0); };

        // Smooth fingerstyle progression across p=0.50..0.70: zero premature slap cliff.
        const double d50_60 = db(t60, 0.25, 0.90) - db(t50, 0.25, 0.90);
        const double d60_70 = db(t70, 0.25, 0.90) - db(t60, 0.25, 0.90);
        const double hi50 = hi(t50), hi60 = hi(t60), hi70 = hi(t70);
        QVERIFY2(d50_60 > 0.2 && d50_60 < 2.8 && d60_70 > 0.2 && d60_70 < 2.8,
                 qPrintable(qfmt("fingerstep d50_60=%.2f d60_70=%.2f dB", d50_60, d60_70)));
        QVERIFY2(hi60 < hi50 + 2.5 && hi70 < hi60 + 2.5,
                 qPrintable(qfmt("premature slap? 1-4.5kHz p50=%.1f p60=%.1f p70=%.1f dB", hi50, hi60, hi70)));

        // Top 30% (p=0.78 -> 0.88 -> 0.98) stays alive with distinct timbre & energy.
        const double hi78 = hi(t78), hi88 = hi(t88), hi98 = hi(t98);
        const double r78 = db(t78, 0.25, 0.90), r88 = db(t88, 0.25, 0.90), r98 = db(t98, 0.25, 0.90);
        QVERIFY2(hi88 > hi78 + 3.0 && hi98 > hi88 + 2.5,
                 qPrintable(qfmt("top-30%% 1-4.5kHz p78=%.1f p88=%.1f p98=%.1f dB", hi78, hi88, hi98)));
        QVERIFY2(r88 > r78 + 0.3 && r98 > r88 + 0.2,
                 qPrintable(qfmt("top-30%% RMS p78=%.2f p88=%.2f p98=%.2f dB", r78, r88, r98)));

        // Hard slap at p=0.98 keeps genuine >= 3 dB attack-over-body drop through studio bus.
        const double atk98 = db(t98, 0.25, 0.35), body98 = db(t98, 0.55, 0.90);
        QVERIFY2(atk98 >= body98 + 3.0,
                 qPrintable(qfmt("p=0.98 atk=%.2f body=%.2f drop=%.2f dB", atk98, body98, atk98 - body98)));
    }

    void levelMatchesBassPeersAndFirstNoteStartsAtFullGain() {
        // Level balance vs UPRIGHT at soft, medium, firm, and hard pressure (within ±2.8 dB).
        for (float p : {0.30f, 0.50f, 0.70f, 0.95f}) {
            const std::string tail = fmt("down 0.30 1 0.2083 0.45 p=%.2f\nup 1.05 1\nend 1.20\n", p);
            const auto pb = testkit::play(toPBass() + tail);
            const auto up = testkit::play("page 0 2\nkey 0.05 P\n" + tail);
            const double diff = 20.0 * std::log10((pb.rms(0.30, 0.90) + 1e-12) / (up.rms(0.30, 0.90) + 1e-12));
            QVERIFY2(std::fabs(diff) < 2.8,
                     qPrintable(qfmt("p=%.2f P-BASS vs UPRIGHT = %+.2f dB", p, diff)));
        }

        // First note after init has no gain-ramp attenuation compared to the second note.
        const auto two = testkit::play(
            toPBass() + "down 0.25 1 0.2083 0.45 p=0.55\nup 0.65 1\ndown 0.95 2 0.2083 0.45 p=0.55\nup 1.35 2\nend 1.50\n");
        const double a1 = 20.0 * std::log10(two.rms(0.25, 0.30) + 1e-12);
        const double a2 = 20.0 * std::log10(two.rms(0.95, 1.00) + 1e-12);
        QVERIFY2(std::fabs(a1 - a2) < 1.0, qPrintable(qfmt("note1=%.2f dB note2=%.2f dB", a1, a2)));
    }

    // --- legato slide, hammer-on, and Bass engine integration ---------------

    void legatoSlidesAndRePlucksAreSmoothAndInTune() {
        // Legato hammer-on / slide from A1 (degree 0) up to E2 (degree 4).
        Rig rig;
        rig.send(noteOn(1, 0, 0, 0.75f, 0.55f, 0.3f, 0, 0.5f));
        rig.run(0.35);
        rig.send(noteOn(2, 4, 0, 0.75f, 0.55f, 0.3f, 0, 0.5f));
        rig.run(0.65);

        const double fA = rig.hzOf(0), fE = rig.hzOf(4);
        double earlyAt = 0.0, lateAt = 0.0;
        peakNear(rig.mono, size_t(0.08 * kRate), size_t(0.24 * kRate), fA, 0.04, &earlyAt);
        peakNear(rig.mono, size_t(0.55 * kRate), size_t(0.40 * kRate), fE, 0.04, &lateAt);
        QVERIFY2(std::fabs(1200.0 * std::log2(earlyAt / fA)) < 12.0,
                 qPrintable(qfmt("start %.2f vs %.2f", earlyAt, fA)));
        QVERIFY2(std::fabs(1200.0 * std::log2(lateAt / fE)) < 12.0,
                 qPrintable(qfmt("slid %.2f vs %.2f", lateAt, fE)));
        // Tight mono low end, finite, no clipping.
        QVERIFY2(rig.sideBelow(120.0) < -30.0, qPrintable(qfmt("sideBelow120 %.1f dB", rig.sideBelow(120.0))));
        QVERIFY(rig.finite());
        QVERIFY2(rig.peak() < 0.95, qPrintable(qfmt("peak %.3f", rig.peak())));

        // Rapid re-plucks stay click-free (max adjacent sample jump bounded).
        Rig rapid;
        for (int k = 0; k < 10; ++k) {
            rapid.send(noteOn(10 + k, (k % 2) * 2, (k % 3 == 0) ? bass::Accent : 0, k % 3 == 0 ? 1.0f : 0.7f, 0.6f));
            rapid.run(0.14);
            rapid.send(noteOff(10 + k));
            rapid.run(0.02);
        }
        double maxStep = 0.0;
        for (size_t i = 1; i < rapid.mono.size(); ++i)
            maxStep = std::max(maxStep, double(std::fabs(rapid.mono[i] - rapid.mono[i - 1])));
        QVERIFY2(rapid.finite() && rapid.peak() < 0.95 && maxStep < 0.35,
                 qPrintable(qfmt("rapid peak=%.3f maxStep=%.4f", rapid.peak(), maxStep)));
    }

    void engineMuteFlagAndReleaseWork() {
        auto tail = [](bool lift, bool mute) {
            Rig rig;
            rig.send(noteOn(1, 0, mute ? bass::Square : 0, 0.75f, 0.5f));
            rig.run(0.25);
            if (lift)
                rig.send(noteOff(1));
            rig.run(0.50);
            return rmsDb(rig.mono, 0.50, 0.72);
        };
        const double held = tail(false, false);
        const double lifted = tail(true, false);
        const double muted = tail(false, true);
        const QString what = qfmt("held=%.1f lifted=%.1f muted=%.1f dB", held, lifted, muted);
        QVERIFY2(lifted < held - 25.0, qPrintable(what));
        QVERIFY2(muted < held - 18.0, qPrintable(what));

        // Clicking the MUTE switch in the band under the pad engages Motown palm mute.
        const auto openTake = testkit::play(toPBass() + "down 0.25 1 0.2083 0.45 p=0.60\nup 1.10 1\nend 1.25\n");
        const auto muteTake = testkit::play(
            toPBass() + "button 0.15 0.649 -0.119\ndown 0.25 1 0.2083 0.45 p=0.60\nup 1.10 1\nend 1.25\n");
        QVERIFY(openTake.error.empty() && muteTake.error.empty());
        QVERIFY2(muteTake.rms(0.70, 1.00) < openTake.rms(0.70, 1.00) * 0.25,
                 qPrintable(qfmt("band MUTE tail %.4f vs open %.4f", muteTake.rms(0.70, 1.00), openTake.rms(0.70, 1.00))));
    }

    void itIsChosenSavedAndReopened() {
        const std::string script = toPBass() + "down 0.4 1 0.2083 0.5 p=0.55\nup 1.0 1\nend 1.3\n";
        const auto take = testkit::reopen(script, 0.3, [&](Session &before, Session &opened, const QJsonObject &doc) {
            QVERIFY2(before.pageStatus(1).contains(QLatin1String("P-BASS")), qPrintable(before.pageStatus(1)));
            QCOMPARE(bassSettings(doc)[QStringLiteral("sound")].toString(), QStringLiteral("P-BASS"));
            QCOMPARE(int(opened.probe(1, QStringLiteral("sound"))), int(bass::PBass));
        });
        QVERIFY(take.error.empty());
        QVERIFY(take.finite());
        QVERIFY2(take.peak() < 1.0, qPrintable(QString::number(take.peak())));
        QVERIFY2(take.rms(0.4, 0.9) > 0.01, qPrintable(QString::number(take.rms(0.4, 0.9))));
    }

    // --- hygiene, stability & CPU budget ------------------------------------

    void itStaysFiniteZeroDcAndSleeps() {
        for (float rate : {44100.0f, 48000.0f, 96000.0f}) {
            PBass b;
            b.init(rate, 42u);
            Rng rng(19u);
            float buf[64];
            double peak = 0.0, dcSum = 0.0;
            size_t count = 0;
            for (int blk = 0; blk < int(3.0f * rate) / 64; ++blk) {
                if (blk % 180 == 0) {
                    const float hz = 41.2f * std::exp2(3.0f * rng.unit());
                    const float vel = 0.25f + 0.75f * rng.unit();
                    const float sl = vel > 0.8f ? 1.0f : 0.0f;
                    b.pluck(hz, stroke(vel, rng.unit(), rng.unit(), sl, rng.unit() < 0.25f ? 1.0f : 0.0f));
                }
                if (blk % 95 == 0)
                    b.setPitch(41.2f * std::exp2(2.5f * rng.unit()));
                if (blk % 140 == 0)
                    b.damp(0.04f);
                std::fill(buf, buf + 64, 0.0f);
                b.render(buf, 64);
                for (float v : buf) {
                    QVERIFY2(std::isfinite(v), qPrintable(qfmt("rate %.0f blk %d", rate, blk)));
                    peak = std::max(peak, double(std::fabs(v)));
                    dcSum += double(v);
                    ++count;
                }
            }
            const double dc = std::fabs(dcSum / double(std::max<size_t>(count, 1)));
            QVERIFY2(peak > 0.05 && peak < 2.5, qPrintable(qfmt("rate %.0f peak %.3f", rate, peak)));
            QVERIFY2(dc < 2e-3, qPrintable(qfmt("rate %.0f dc %.6f", rate, dc)));

            // Damped and left alone, it rings out and sleeps.
            b.damp(0.03f);
            for (int blk = 0; blk < int(4.0f * rate) / 64 && b.active(); ++blk) {
                std::fill(buf, buf + 64, 0.0f);
                b.render(buf, 64);
            }
            QVERIFY2(!b.active(), qPrintable(qfmt("rate %.0f failed to sleep", rate)));
        }
    }

    void cpuCostStaysWellInsideBudget() {
        TENFOLD_TIMED();
        PBass b = fresh();
        float buf[32];
        const auto t0 = std::chrono::steady_clock::now();
        for (int blk = 0; blk < int(4 * kRate) / 32; ++blk) {
            if (blk % 300 == 0)
                b.pluck(41.2f * std::exp2(float((blk / 300) % 16) / 12.0f),
                        stroke(0.85f, 0.65f, 0.35f, (blk % 600 == 0) ? 1.0f : 0.0f));
            std::fill(buf, buf + 32, 0.0f);
            b.render(buf, 32);
        }
        const double load = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 4.0;
        QVERIFY2(load < 0.015, qPrintable(qfmt("PBass standalone CPU load %.4f", load)));

        // Full studio render stress test with slides, slaps, and rapid groove.
        std::string s = toPBass();
        for (int k = 0; k < 24; ++k) {
            const double t = 0.25 + 0.18 * k;
            const double x = 0.18 + 0.06 * (k % 8);
            const double y = 0.25 + 0.06 * (k % 6);
            const double p = (k % 4 == 3) ? 0.95 : 0.55;
            s += fmt("tap %.3f %.3f %.3f p=%.2f len=0.14\n", t, x, y, p);
        }
        s += "end 5.0\n";
        const RenderStats st = renderScript(s, "");
        QVERIFY(st.error.empty());
        QVERIFY2(st.p99Load < 0.12, qPrintable(qfmt("studio p99Load %.4f", st.p99Load)));
        QVERIFY2(st.peakDb < 0.0, qPrintable(qfmt("studio peakDb %.2f", st.peakDb)));
    }
};

TESTKIT_REGISTER(PBassTests)
#include "pbass_tests.moc"
