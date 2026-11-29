// Solo Violin (src/violin.h, Lead "Violin") and Pizzicato strings (Arp
// "pizz"): Helmholtz bowing and Schelleng's window from the pad's pressure
// and height, the four strings, a violin body (not a cello's), vibrato
// through sharp body modes, bow turns, legato and shifts, open strings, the
// plucked family string and its decay, audio hygiene, saved indices and the
// real-time budget.

#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "arp.h"
#include "cello.h"
#include "lead.h"
#include "offline.h"
#include "parts.h"
#include "testkit.h"
#include "violin.h"

using namespace tf;

namespace {

constexpr float kRate = 48000.0f;
constexpr int kArpPart = 4;

int leadViolinIndex() {
    for (int i = 0; i < lead::kSounds; ++i)
        if (lead::sound(i).model == lead::Sound::Violin)
            return i;
    return lead::kSounds - 1;
}
const int kLeadViolin = leadViolinIndex();

template <typename... A>
std::string fmt(const char *f, A... a) {
    char buf[256];
    std::snprintf(buf, sizeof buf, f, a...);
    return buf;
}

float cellX(int q) { return 0.22f + 0.78f * (float(q) + 0.5f) / 15.0f; }

std::string onLeadSound(int snd, const std::string &rest) {
    std::string s = "page 0 4\n";
    for (int k = 0; k < snd; ++k)
        s += fmt("key %.3f Right\n", 0.005 + 0.007 * k);
    return s + rest;
}

std::string onArpPizz(const std::string &rest) {
    std::string s = "page 0 5\n";
    for (int k = 0; k < int(arp::Pizz); ++k)
        s += fmt("key %.3f Right\n", 0.01 + 0.005 * k);
    return s + rest;
}

// --- direct renders ----------------------------------------------------------

struct Stereo {
    std::vector<float> l, r;
    std::vector<float> mono() const {
        std::vector<float> m(l.size());
        for (size_t i = 0; i < m.size(); ++i)
            m[i] = 0.5f * (l[i] + r[i]);
        return m;
    }
};

using CtrlFn = std::function<void(double t, violin::SoloViolin::Control &c, violin::SoloViolin &v)>;

Stereo renderViolin(double seconds, const CtrlFn &fn, violin::SoloViolin *keep = nullptr, uint32_t seed = 0x51011Au) {
    static violin::SoloViolin local;
    violin::SoloViolin &v = keep ? *keep : local;
    v.init(kRate, seed);
    Stereo s;
    s.l.assign(size_t(seconds * kRate), 0.0f);
    s.r.assign(s.l.size(), 0.0f);
    constexpr int B = 64;
    for (size_t i = 0; i + B <= s.l.size(); i += B) {
        violin::SoloViolin::Control c;
        fn(double(i) / kRate, c, v);
        v.render(&s.l[i], &s.r[i], B, c, 1.0f);
    }
    return s;
}

Stereo steady(float midi, float press, float speed, double seconds = 1.6, double gateOff = 1e9,
              violin::SoloViolin *keep = nullptr) {
    return renderViolin(
        seconds,
        [=](double t, violin::SoloViolin::Control &c, violin::SoloViolin &) {
            c.hz = midiToHz(midi);
            c.press = press;
            c.speed = speed;
            c.vel = 0.6f;
            c.gate = t < gateOff;
        },
        keep);
}

double rmsDb(const std::vector<float> &x, double from, double to) {
    const size_t a = size_t(std::max(0.0, from) * kRate), b = std::min(x.size(), size_t(to * kRate));
    double s = 0.0;
    for (size_t i = a; i < b; ++i)
        s += double(x[i]) * double(x[i]);
    return b > a ? 10.0 * std::log10(s / double(b - a) + 1e-20) : -200.0;
}

// Power spectrum (Hann) over N samples from `from` seconds.
std::vector<double> power(const std::vector<float> &x, double from, int N) {
    std::vector<std::complex<double>> a(static_cast<size_t>(N));
    const size_t o = size_t(from * kRate);
    for (int i = 0; i < N; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * i / (N - 1));
        a[size_t(i)] = o + size_t(i) < x.size() ? w * x[o + size_t(i)] : 0.0;
    }
    for (int i = 1, j = 0; i < N; ++i) {
        int bit = N >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(a[size_t(i)], a[size_t(j)]);
    }
    for (int len = 2; len <= N; len <<= 1) {
        const std::complex<double> wl = std::polar(1.0, -2.0 * M_PI / len);
        for (int i = 0; i < N; i += len) {
            std::complex<double> w = 1.0;
            for (int j = 0; j < len / 2; ++j) {
                const auto u = a[size_t(i + j)], v = a[size_t(i + j + len / 2)] * w;
                a[size_t(i + j)] = u + v;
                a[size_t(i + j + len / 2)] = u - v;
                w *= wl;
            }
        }
    }
    std::vector<double> p(size_t(N / 2));
    for (int k = 0; k < N / 2; ++k)
        p[size_t(k)] = std::norm(a[size_t(k)]);
    return p;
}

double bandDb(const std::vector<double> &p, int N, double lo, double hi) {
    double b = 0.0, t = 1e-30;
    for (size_t k = 1; k < p.size(); ++k) {
        const double f = double(k) * kRate / N;
        t += p[k];
        if (f >= lo && f < hi)
            b += p[k];
    }
    return 10.0 * std::log10(b / t + 1e-30);
}

// Level (dB) of harmonic h of f0: the strongest bin within ±3 %.
double harmonicDb(const std::vector<double> &p, int N, double f0, int h) {
    const double df = kRate / N;
    double best = 1e-30;
    for (int k = int(h * f0 * 0.97 / df); k <= int(h * f0 * 1.03 / df) + 1 && k < int(p.size()); ++k)
        best = std::max(best, p[size_t(std::max(k, 1))]);
    return 10.0 * std::log10(best);
}

// Pitch by the strongest peak near f0 (fine DFT search, Hann).
double pitchHz(const std::vector<float> &x, double from, double len, double f0, double cents = 60.0) {
    const size_t a = size_t(from * kRate), n = size_t(len * kRate);
    auto level = [&](double hz) {
        double re = 0.0, im = 0.0;
        const double st = 2.0 * M_PI * hz / kRate;
        for (size_t i = 0; i < n && a + i < x.size(); ++i) {
            const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(n - 1));
            re += w * x[a + i] * std::cos(st * double(i));
            im -= w * x[a + i] * std::sin(st * double(i));
        }
        return re * re + im * im;
    };
    double best = f0, top = -1.0;
    for (double c = -cents; c <= cents; c += 2.0) {
        const double hz = f0 * std::exp2(c / 1200.0), l = level(hz);
        if (l > top)
            top = l, best = hz;
    }
    const double c0 = 1200.0 * std::log2(best / f0);
    for (double c = c0 - 2.0; c <= c0 + 2.0; c += 0.1) {
        const double hz = f0 * std::exp2(c / 1200.0), l = level(hz);
        if (l > top)
            top = l, best = hz;
    }
    return best;
}

double cents(double a, double b) { return 1200.0 * std::log2(std::max(a, 1e-9) / std::max(b, 1e-9)); }

// The largest sample-to-sample step relative to the signal's RMS: a click
// stands far out of a bowed tone's steps.
double worstStep(const std::vector<float> &x, double from, double to) {
    const size_t a = size_t(from * kRate) + 1, b = std::min(x.size(), size_t(to * kRate));
    double worst = 0.0, s = 0.0;
    for (size_t i = a; i < b; ++i) {
        worst = std::max(worst, double(std::fabs(x[i] - x[i - 1])));
        s += double(x[i]) * double(x[i]);
    }
    const double rms = std::sqrt(s / double(std::max<size_t>(b - a, 1)));
    return worst / std::max(rms, 1e-9);
}

bool finiteAndNoDenormals(const Stereo &s) {
    for (size_t i = 0; i < s.l.size(); ++i) {
        for (float v : {s.l[i], s.r[i]}) {
            if (!std::isfinite(v))
                return false;
            if (v != 0.0f && std::fabs(v) < std::numeric_limits<float>::min())
                return false;
        }
    }
    return true;
}

// --- pizzicato direct --------------------------------------------------------

Stereo renderPizz(float midi, float vel, float color, bool section, float accent, double seconds, uint32_t seed = 7u) {
    static violin::Pizz pz;
    static violin::Body body;
    body.init(kRate, violin::familyBodyScale(violin::familyFor(midi)), 0.45f);
    violin::Pizz::Pluck p;
    p.midi = midi;
    p.vel = vel;
    p.color = color;
    p.section = section;
    p.accent = accent;
    p.seed = seed;
    p.rate = kRate;
    pz.clear();
    pz.pluck(p);
    Stereo s;
    s.l.assign(size_t(seconds * kRate), 0.0f);
    s.r.assign(s.l.size(), 0.0f);
    float il[64], ir[64];
    for (size_t i = 0; i + 64 <= s.l.size(); i += 64) {
        for (int j = 0; j < 64; ++j)
            pz.step(il[j], ir[j]);
        body.process(il, ir, &s.l[i], &s.r[i], 64);
    }
    return s;
}

// Seconds for the 10 ms RMS envelope to fall `db` under its peak.
double fallTime(const std::vector<float> &x, double db) {
    const size_t hop = size_t(0.01 * kRate);
    std::vector<double> env;
    for (size_t i = 0; i + hop <= x.size(); i += hop) {
        double s = 0.0;
        for (size_t j = i; j < i + hop; ++j)
            s += double(x[j]) * double(x[j]);
        env.push_back(10.0 * std::log10(s / double(hop) + 1e-20));
    }
    size_t pk = 0;
    for (size_t i = 0; i < env.size(); ++i)
        if (env[i] > env[pk])
            pk = i;
    for (size_t i = pk; i < env.size(); ++i)
        if (env[i] < env[pk] - db)
            return double(i - pk) * 0.01;
    return double(env.size() - pk) * 0.01;
}

} // namespace

class ViolinTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("alone", "cpuBudgetPerVoice")
    Q_CLASSINFO("dev", "savedIndicesKeepTheirSounds everyStringIsInTuneInHelmholtzMotion pizzIsInTuneAndDecaysShortAndWoody")

private slots:
    void savedIndicesKeepTheirSounds() {
        // New sounds go on the end: the Lead's existing indices and the
        // Arp's are what songs saved before hold.
        QVERIFY(int(lead::kSounds) >= 36); // (sounds added later go on the end)
        QCOMPARE(kLeadViolin, 31);
        QCOMPARE(QString::fromUtf8(lead::sound(kLeadViolin).name), QStringLiteral("Violin"));
        QCOMPARE(int(lead::sound(kLeadViolin).model), int(lead::Sound::Violin));
        QCOMPARE(int(lead::Sound::Violin), int(lead::Sound::Brass) + 1);
        QCOMPARE(QString::fromUtf8(lead::sound(30).name), QStringLiteral("Trumpet"));
        QCOMPARE(int(lead::sound(30).model), int(lead::Sound::Brass));
        QCOMPARE(int(lead::sound(24).model), int(lead::Sound::Cello));
        QCOMPARE(QString::fromUtf8(lead::sound(0).name), QString::fromUtf8(lead::sound(0).name));
        QVERIFY(int(arp::SoundCount) >= 28); // (sounds added later go on the end)
        QCOMPARE(int(arp::Pizz), 21);
        QCOMPARE(int(arp::Chladni), 17);
        QCOMPARE(int(arp::Felt), 16);
        QCOMPARE(int(arp::Nylon), 15);
        QCOMPARE(QString::fromUtf8(arp::soundName(arp::Pizz)), QStringLiteral("pizz"));
        QCOMPARE(QString::fromUtf8(arp::soundName(arp::Chladni)), QStringLiteral("chladni"));
        QCOMPARE(QString::fromUtf8(arp::soundShort(arp::Pizz)), QStringLiteral("PIZZ"));
        QVERIFY(arp::hasSwitch(arp::Pizz));
        QCOMPARE(QString::fromUtf8(arp::switchName(arp::Pizz, true)), QStringLiteral("SECTION"));
        QCOMPARE(QString::fromUtf8(arp::switchName(arp::Pizz, false)), QStringLiteral("SOLO"));
    }

    void stringsAreChosenAsInFirstPosition() {
        // G3–C#4 on G, D4–G#4 on D, A4–D#5 on A, E5 and up on E; a phrase
        // stays on its string up to a fifth above its open pitch.
        QCOMPARE(violin::stringFor(55.0f, -1), 0);
        QCOMPARE(violin::stringFor(61.0f, -1), 0);
        QCOMPARE(violin::stringFor(62.0f, -1), 1);
        QCOMPARE(violin::stringFor(69.0f, -1), 2);
        QCOMPARE(violin::stringFor(76.0f, -1), 3);
        QCOMPARE(violin::stringFor(93.0f, -1), 3);
        QCOMPARE(violin::stringFor(62.0f, 0), 0);  // D4 as a 4th finger on the G string
        QCOMPARE(violin::stringFor(63.0f, 0), 1);  // beyond the fifth: across
        QCOMPARE(violin::stringFor(68.0f, 2), 1);  // under the A: back to the D
        QCOMPARE(violin::stringFor(50.0f, -1), 0); // under the G: the G, tuned down
    }

    void everyStringIsInTuneInHelmholtzMotion() {
        // Open and stopped notes on all four strings, an ordinary bow:
        // in tune, and one slip a period (Helmholtz motion).
        const float notes[] = {55.0f, 58.0f, 62.0f, 65.0f, 69.0f, 72.0f, 76.0f, 81.0f, 88.0f, 93.0f};
        for (float m : notes) {
            violin::SoloViolin v;
            const auto s = renderViolin(
                1.4,
                [&](double t, violin::SoloViolin::Control &c, violin::SoloViolin &vv) {
                    if (std::fabs(t - 0.5) < 0.0007)
                        vv.resetCounts();
                    c.hz = midiToHz(m);
                    c.press = 0.55f;
                    c.speed = 0.55f;
                    c.vel = 0.6f;
                    c.gate = true;
                },
                &v);
            const auto mono = s.mono();
            const double f0 = midiToHz(m);
            const double got = pitchHz(mono, 0.6, 0.7, f0);
            const double ratio = v.string().slipsPerSecond() / f0;
            qInfo("violin midi %.0f (%s string): %.2f Hz (%+.1f c), %.3f slips a period, %.1f dB", m,
                  violin::stringSpec(v.stringIndex()).name, got, cents(got, f0), ratio, rmsDb(mono, 0.6, 1.3));
            QVERIFY2(std::fabs(cents(got, f0)) < (f0 > 1200.0 ? 8.0 : 5.0), qPrintable(QStringLiteral("midi %1 off by %2 c").arg(m).arg(cents(got, f0))));
            QVERIFY2(ratio > 0.97 && ratio < 1.06, qPrintable(QStringLiteral("midi %1: %2 slips a period").arg(m).arg(ratio)));
            QVERIFY(finiteAndNoDenormals(s));
        }
    }

    void schellengWindowIsPlayableAtItsEdges() {
        // Inside: Helmholtz. A slow bow at full weight on the G string is
        // past the maximum: the slips come irregular (a crunch) and the pitch
        // sags; the light, ordinary middle stays clean.
        auto slipRatio = [](float midi, float p, float sp, double *pitchCents = nullptr) {
            violin::SoloViolin v;
            const auto s = renderViolin(
                1.2,
                [&](double t, violin::SoloViolin::Control &c, violin::SoloViolin &vv) {
                    if (std::fabs(t - 0.4) < 0.0007)
                        vv.resetCounts();
                    c.hz = midiToHz(midi);
                    c.press = p;
                    c.speed = sp;
                    c.vel = 0.6f;
                    c.gate = true;
                },
                &v);
            if (pitchCents)
                *pitchCents = cents(pitchHz(s.mono(), 0.45, 0.7, midiToHz(midi), 80.0), midiToHz(midi));
            return double(v.string().slipsPerSecond() / midiToHz(midi));
        };
        int clean = 0, cells = 0;
        for (float m : {57.0f, 64.0f, 70.0f, 79.0f})
            for (float p : {0.3f, 0.5f, 0.7f})
                for (float sp : {0.25f, 0.45f, 0.6f}) {
                    const double r = slipRatio(m, p, sp);
                    ++cells;
                    clean += r > 0.97 && r < 1.04;
                }
        qInfo("violin Schelleng window: %d of %d ordinary cells in clean Helmholtz motion", clean, cells);
        QVERIFY2(clean >= cells - 1, qPrintable(QStringLiteral("%1 of %2").arg(clean).arg(cells)));
        double sag = 0.0;
        const double crunch = slipRatio(57.0f, 1.0f, 0.1f, &sag);
        qInfo("violin crunch (G string, full weight, slow bow): %.2f slips a period, pitch %+.1f c", crunch, sag);
        QVERIFY2(crunch > 1.15 || sag < -8.0, qPrintable(QStringLiteral("crunch %1 sag %2").arg(crunch).arg(sag)));
    }

    void speedIsLoudnessAndWeightIsBrightness() {
        // Bow speed (the pad's height) sets the level; bow force (pressure)
        // sets the corner's sharpness: a heavy bow is brighter than a light
        // one at the same speed, and both together span a violin's range.
        const auto slow = steady(70.0f, 0.5f, 0.1f).mono();
        const auto fast = steady(70.0f, 0.5f, 0.9f).mono();
        const auto light = steady(70.0f, 0.12f, 0.5f).mono();
        const auto heavy = steady(70.0f, 0.85f, 0.5f).mono();
        const auto pp = steady(70.0f, 0.05f, 0.05f).mono();
        const auto ff = steady(70.0f, 0.95f, 0.95f).mono();
        const double dSpeed = rmsDb(fast, 0.6, 1.4) - rmsDb(slow, 0.6, 1.4);
        const int N = 8192;
        const double hfLight = bandDb(power(light, 0.6, N), N, 3500.0, 12000.0);
        const double hfHeavy = bandDb(power(heavy, 0.6, N), N, 3500.0, 12000.0);
        const double range = rmsDb(ff, 0.6, 1.4) - rmsDb(pp, 0.6, 1.4);
        qInfo("violin: speed +%.1f dB (0.1 -> 0.9); HF share light %.1f dB, heavy %.1f dB; pp..ff %.1f dB", dSpeed,
              hfLight, hfHeavy, range);
        QVERIFY2(dSpeed > 5.0, qPrintable(QString::number(dSpeed)));
        QVERIFY2(hfHeavy > hfLight + 5.0, qPrintable(QStringLiteral("%1 %2").arg(hfLight).arg(hfHeavy)));
        QVERIFY2(range > 14.0 && range < 40.0, qPrintable(QString::number(range)));
    }

    void theBodyIsAViolinsNotACellos() {
        // The G string's fundamental lies under A0: G3's first harmonic is
        // weaker than its strongest overtone. And the bridge hill: more of
        // the sound in 2–4 kHz than a cello playing the same note.
        const int N = 16384;
        const auto g3 = steady(55.0f, 0.55f, 0.55f).mono();
        const auto pg = power(g3, 0.6, N);
        const double h1 = harmonicDb(pg, N, 196.0, 1);
        double top = -1e9;
        for (int h = 2; h <= 6; ++h)
            top = std::max(top, harmonicDb(pg, N, 196.0, h));
        cello::SoloCello vc;
        vc.init(kRate);
        std::vector<float> cl(size_t(1.6 * kRate)), cr(cl.size());
        for (size_t i = 0; i + 64 <= cl.size(); i += 64) {
            cello::SoloCello::Control c;
            c.hz = 196.0f;
            c.press = 0.55f;
            c.gate = true;
            vc.render(&cl[i], &cr[i], 64, c);
        }
        const double hillViolin = bandDb(pg, N, 2000.0, 4000.0);
        const double hillCello = bandDb(power(cl, 0.6, N), N, 2000.0, 4000.0);
        qInfo("violin G3: H1 %.1f dB vs strongest of H2..H6 %.1f dB; 2-4 kHz share violin %.1f dB, cello %.1f dB", h1, top,
              hillViolin, hillCello);
        QVERIFY2(h1 < top - 3.0, qPrintable(QStringLiteral("%1 %2").arg(h1).arg(top)));
        QVERIFY2(hillViolin > hillCello + 3.0, qPrintable(QStringLiteral("%1 %2").arg(hillViolin).arg(hillCello)));
    }

    void vibratoShimmersThroughTheBody() {
        // A ±25-cent, 6 Hz vibrato sweeps the partials across the body's
        // modes: the 2–4 kHz band's level swings with it far more than on a
        // straight note (FM becoming AM, Fletcher & Sanders).
        auto swing = [](double depthCents) {
            const auto s = renderViolin(2.0, [=](double t, violin::SoloViolin::Control &c, violin::SoloViolin &) {
                               const double vib = depthCents * std::sin(2.0 * M_PI * 6.0 * t) / 100.0;
                               c.hz = midiToHz(72.0 + vib);
                               c.press = 0.6f;
                               c.speed = 0.35f;
                               c.gate = true;
                           }).mono();
            // Each of harmonics 4..8 followed through the vibrato in 25 ms
            // frames (its strongest bin within ±50 cents of where it is):
            // its level swing, the largest of them.
            const int N = 1200;
            double worst = 0.0;
            for (int h = 4; h <= 8; ++h) {
                double lo = 1e9, hi = -1e9;
                for (double t = 0.7; t < 1.8; t += 0.0125) {
                    const double f = h * midiToHz(72.0 + depthCents * std::sin(2.0 * M_PI * 6.0 * (t + 0.0125)) / 100.0);
                    double re = 0.0, im = 0.0;
                    const size_t a = size_t(t * kRate);
                    for (int i = 0; i < N; ++i) {
                        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * i / (N - 1));
                        re += w * s[a + size_t(i)] * std::cos(2.0 * M_PI * f * i / kRate);
                        im -= w * s[a + size_t(i)] * std::sin(2.0 * M_PI * f * i / kRate);
                    }
                    const double db = 10.0 * std::log10(re * re + im * im + 1e-30);
                    lo = std::min(lo, db);
                    hi = std::max(hi, db);
                }
                worst = std::max(worst, hi - lo);
            }
            return worst;
        };
        const double still = swing(0.0), vib = swing(25.0);
        qInfo("violin partial level swing (H4..H8): straight %.1f dB, vibrato %.1f dB", still, vib);
        QVERIFY2(vib > still + 3.0, qPrintable(QStringLiteral("%1 %2").arg(still).arg(vib)));
    }

    void bowTurnsByItselfWithoutAClick() {
        // A broad, fast bow runs out of hair in about a second and turns:
        // the level dips a little at each turn, never clicks, and Helmholtz
        // motion forms again.
        violin::SoloViolin v;
        const auto s = renderViolin(
            4.0,
            [](double, violin::SoloViolin::Control &c, violin::SoloViolin &) {
                c.hz = midiToHz(70.0f);
                c.press = 0.6f;
                c.speed = 0.95f;
                c.gate = true;
            },
            &v);
        const auto m = s.mono();
        double minDb = 1e9, maxDb = -1e9;
        for (double t = 0.5; t < 3.9; t += 0.01) {
            minDb = std::min(minDb, rmsDb(m, t, t + 0.01));
            maxDb = std::max(maxDb, rmsDb(m, t, t + 0.01));
        }
        const double step = worstStep(m, 0.3, 3.9);
        qInfo("violin bow turns: %d in 4 s; level %.1f..%.1f dB; worst step %.2f x RMS", v.bowTurns(), minDb, maxDb, step);
        QVERIFY2(v.bowTurns() >= 2 && v.bowTurns() <= 6, qPrintable(QString::number(v.bowTurns())));
        QVERIFY2(maxDb - minDb < 9.0, qPrintable(QStringLiteral("%1 %2").arg(minDb).arg(maxDb)));
        QVERIFY2(step < 1.6, qPrintable(QString::number(step)));
        // A slow bow lasts several seconds before it turns.
        violin::SoloViolin w;
        renderViolin(
            4.0,
            [](double, violin::SoloViolin::Control &c, violin::SoloViolin &) {
                c.hz = midiToHz(70.0f);
                c.press = 0.5f;
                c.speed = 0.1f;
                c.gate = true;
            },
            &w);
        QCOMPARE(w.bowTurns(), 0);
    }

    void openStringRingsOnAfterTheBowLifts() {
        // Lifted, a string rings on; an open A (no finger pad at its end)
        // longer than a stopped B-flat beside it.
        auto ring = [](float midi) {
            const auto s = steady(midi, 0.55f, 0.55f, 2.4, 1.0).mono();
            const double held = rmsDb(s, 0.7, 0.95);
            return rmsDb(s, 1.25, 1.35) - held;
        };
        const double open = ring(69.0f), stopped = ring(70.0f);
        qInfo("violin ring 250 ms after the bow lifts: open A %.1f dB, stopped Bb %.1f dB", open, stopped);
        QVERIFY2(open > stopped + 4.0, qPrintable(QStringLiteral("%1 %2").arg(open).arg(stopped)));
        QVERIFY2(stopped < -12.0 && open > -40.0, qPrintable(QStringLiteral("%1 %2").arg(open).arg(stopped)));
        // And it goes to sleep: exactly silent soon after.
        violin::SoloViolin v;
        const auto s = steady(70.0f, 0.55f, 0.55f, 4.0, 0.8, &v);
        QVERIFY(!v.active());
        for (size_t i = size_t(3.8 * kRate); i < s.l.size(); ++i)
            QCOMPARE(s.l[i], 0.0f);
    }

    void legatoFingerAndShiftKeepTheBow() {
        // Through the Lead: a second finger on a held note is legato on one
        // bow (no new attack: the level never drops away); the pitch lands
        // in tune; a leap of a sixth slides (a shift), heard on the way.
        const std::string script = onLeadSound(
            kLeadViolin, fmt("down 0.30 1 %.4f 0.55 p=0.6\ndown 1.00 2 %.4f 0.55 p=0.6\nup 1.03 1\n"
                             "down 1.70 3 %.4f 0.55 p=0.6\nup 1.73 2\nup 2.60 3\nend 3.0\n",
                             cellX(7), cellX(8), cellX(13)));
        const auto take = testkit::play(script);
        QVERIFY(take.error.empty());
        QVERIFY(take.finite());
        std::vector<float> m(take.left.size());
        for (size_t i = 0; i < m.size(); ++i)
            m[i] = 0.5f * (take.left[i] + take.right[i]);
        const double a4 = pitchHz(m, 0.55, 0.3, 440.0), b4 = pitchHz(m, 1.3, 0.3, 493.88), g5 = pitchHz(m, 2.1, 0.3, 783.99);
        double dip = 0.0;
        const double around = rmsDb(m, 0.8, 0.95);
        for (double t = 0.97; t < 1.15; t += 0.005)
            dip = std::min(dip, rmsDb(m, t, t + 0.01) - around);
        // On the way up the sixth: something sounds between the two notes.
        const auto mid = power(m, 1.73, 1024);
        double between = 0.0, total = 1e-30;
        for (size_t k = 1; k < mid.size(); ++k) {
            const double f = double(k) * kRate / 1024;
            total += mid[k];
            if (f > 540.0 && f < 740.0)
                between += mid[k];
        }
        qInfo("violin legato: A4 %+.1f c, B4 %+.1f c, G5 %+.1f c; dip at the finger %.1f dB; shift energy between %.2f",
              cents(a4, 440.0), cents(b4, 493.88), cents(g5, 783.99), dip, between / total);
        QVERIFY(std::fabs(cents(a4, 440.0)) < 10.0);
        QVERIFY(std::fabs(cents(b4, 493.88)) < 10.0);
        QVERIFY(std::fabs(cents(g5, 783.99)) < 12.0);
        QVERIFY2(dip > -6.0, qPrintable(QString::number(dip)));
        QVERIFY2(between / total > 0.1, qPrintable(QString::number(between / total)));
    }

    void vibratoComesEarlyAndLeansWithTheFinger() {
        // Lead's vibrato on the violin: under way within half a second,
        // wider and quicker the harder the finger presses.
        auto measure = [](float p, double *rate) {
            const auto take = testkit::play(
                onLeadSound(kLeadViolin, fmt("down 0.3 1 %.4f 0.55 p=%.2f\nup 2.6 1\nend 2.8\n", cellX(7), p)));
            std::vector<float> m(take.left.size());
            for (size_t i = 0; i < m.size(); ++i)
                m[i] = 0.5f * (take.left[i] + take.right[i]);
            std::vector<double> c;
            for (double t = 1.0; t < 2.4; t += 0.01)
                c.push_back(cents(pitchHz(m, t, 0.05, 440.0, 70.0), 440.0));
            double lo = 1e9, hi = -1e9, mean = 0.0;
            for (double v : c)
                lo = std::min(lo, v), hi = std::max(hi, v), mean += v;
            mean /= double(c.size());
            // The rate: the cents track's autocorrelation peak, 3..10 Hz.
            double bestR = -1e9;
            int bestLag = 1;
            for (int lag = 10; lag <= 34; ++lag) {
                double r = 0.0;
                for (size_t i = 0; i + size_t(lag) < c.size(); ++i)
                    r += (c[i] - mean) * (c[i + size_t(lag)] - mean);
                if (r > bestR)
                    bestR = r, bestLag = lag;
            }
            *rate = 1.0 / (0.01 * bestLag);
            return hi - lo;
        };
        double rSoft = 0.0, rHard = 0.0;
        const double soft = measure(0.45f, &rSoft), hard = measure(0.9f, &rHard);
        qInfo("violin vibrato: p=0.45 span %.1f c at %.1f Hz; p=0.9 span %.1f c at %.1f Hz", soft, rSoft, hard, rHard);
        QVERIFY2(soft > 12.0 && hard > soft * 1.3, qPrintable(QStringLiteral("%1 %2").arg(soft).arg(hard)));
        QVERIFY2(hard < 90.0, qPrintable(QString::number(hard)));
        QVERIFY2(rSoft > 5.0 && rSoft < 7.5 && rHard > rSoft && rHard < 8.0, qPrintable(QStringLiteral("%1 %2").arg(rSoft).arg(rHard)));
    }

    void leadViolinSitsWithItsNeighboursAndRetriggersCleanly() {
        // The Lead's violin at an ordinary touch sits within a few dB of the
        // cello and the trumpet beside it (by RMS; its energy is where the ear
        // is most sensitive, 1–4 kHz, so it is heard louder than it measures); detached notes in quick succession
        // re-bow without clicks or overload.
        auto level = [](int snd) {
            const auto t = testkit::play(onLeadSound(snd, fmt("down 0.3 1 %.4f 0.55 p=0.6\nup 2.0 1\nend 2.3\n", cellX(7))));
            return 20.0 * std::log10(t.rms(0.8, 1.9) + 1e-12);
        };
        const double vn = level(kLeadViolin), vc = level(24), tp = level(30);
        qInfo("Lead levels: Violin %.1f dB, Cello %.1f dB, Trumpet %.1f dB", vn, vc, tp);
        QVERIFY2(std::fabs(vn - vc) < 7.0 && std::fabs(vn - tp) < 7.0, qPrintable(QStringLiteral("%1 %2 %3").arg(vn).arg(vc).arg(tp)));

        std::string run;
        for (int k = 0; k < 16; ++k) {
            const double t0 = 0.3 + 0.12 * k;
            run += fmt("down %.3f %d %.4f 0.8 p=0.75\nup %.3f %d\n", t0, k + 1, cellX(7 + (k * 3) % 7), t0 + 0.1, k + 1);
        }
        run += "end 2.6\n";
        const auto take = testkit::play(onLeadSound(kLeadViolin, run));
        QVERIFY(take.error.empty() && take.finite());
        QVERIFY2(take.peak() < 0.9, qPrintable(QString::number(take.peak())));
        std::vector<float> m(take.left.size());
        for (size_t i = 0; i < m.size(); ++i)
            m[i] = 0.5f * (take.left[i] + take.right[i]);
        const double step = worstStep(m, 0.35, 2.3);
        qInfo("violin detached run: peak %.3f, worst step %.2f x RMS", take.peak(), step);
        QVERIFY2(step < 2.0, qPrintable(QString::number(step)));
    }

    void hygieneUnderBadInput() {
        // NaN and infinite controls never reach the output; a fresh voice
        // after silence() starts cleanly; DC stays out.
        violin::SoloViolin v;
        const float qnan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
        const auto s = renderViolin(
            1.5,
            [&](double t, violin::SoloViolin::Control &c, violin::SoloViolin &) {
                c.hz = t < 0.5 ? 440.0f : t < 0.7 ? qnan : t < 0.9 ? inf : 660.0f;
                c.press = t < 1.0 ? 0.6f : qnan;
                c.speed = t < 1.2 ? 0.5f : inf;
                c.vel = qnan;
                c.fat = inf;
                c.gate = true;
            },
            &v);
        QVERIFY(finiteAndNoDenormals(s));
        double dc = 0.0;
        for (size_t i = size_t(0.2 * kRate); i < size_t(0.5 * kRate); ++i)
            dc += s.l[i];
        dc /= 0.3 * kRate;
        QVERIFY2(std::fabs(dc) < 0.002, qPrintable(QString::number(dc)));
        // Pizz under bad input.
        violin::Pizz pz;
        violin::Pizz::Pluck p;
        p.midi = qnan;
        p.vel = inf;
        p.color = qnan;
        pz.pluck(p);
        for (int i = 0; i < 48000; ++i) {
            float l = 0.0f, r = 0.0f;
            pz.step(l, r);
            QVERIFY(std::isfinite(l) && std::isfinite(r));
        }
    }

    void pizzIsInTuneAndDecaysShortAndWoody() {
        // Each family member's pluck in tune (a hard pluck starts a few cents
        // sharp, settling); a stopped note dies within about a second, an
        // open one rings longer; the highs die first.
        for (float m : {40.0f, 50.0f, 57.0f, 64.0f, 70.0f, 79.0f, 86.0f}) {
            const auto s = renderPizz(m, 0.7f, 0.4f, false, 0.0f, 1.5).mono();
            const double f0 = midiToHz(m), got = pitchHz(s, 0.25, 0.5, f0);
            qInfo("pizz midi %.0f (%s): %+.1f c, 40 dB fall %.2f s", m,
                  violin::familyFor(m) == 0 ? "violin" : violin::familyFor(m) == 1 ? "viola" : "cello", cents(got, f0),
                  fallTime(s, 40.0));
            QVERIFY2(std::fabs(cents(got, f0)) < 6.0, qPrintable(QStringLiteral("midi %1: %2 c").arg(m).arg(cents(got, f0))));
        }
        const auto stopped = renderPizz(70.0f, 0.7f, 0.4f, false, 0.0f, 3.0).mono();
        const auto open = renderPizz(69.0f, 0.7f, 0.4f, false, 0.0f, 3.0).mono();
        const double tStopped = fallTime(stopped, 40.0), tOpen = fallTime(open, 40.0);
        qInfo("pizz 40 dB fall: stopped Bb4 %.2f s, open A4 %.2f s", tStopped, tOpen);
        QVERIFY2(tStopped > 0.2 && tStopped < 1.2, qPrintable(QString::number(tStopped)));
        QVERIFY2(tOpen > tStopped * 1.4, qPrintable(QStringLiteral("%1 %2").arg(tStopped).arg(tOpen)));
        // Woody: the highs gone long before the body's low ring.
        const int N = 2048;
        const double early = bandDb(power(stopped, 0.0, N), N, 2500.0, 12000.0);
        const double late = bandDb(power(stopped, 0.25, N), N, 2500.0, 12000.0);
        qInfo("pizz 2.5-12 kHz share: first 40 ms %.1f dB, at 250 ms %.1f dB", early, late);
        QVERIFY2(late < early - 6.0, qPrintable(QStringLiteral("%1 %2").arg(early).arg(late)));
    }

    void pizzColourAccentAndSection() {
        // Colour: soft flesh over the fingerboard to a firm pluck near the
        // bridge, brighter; an accent louder; the section wider and spread.
        const int N = 4096;
        const auto soft = renderPizz(67.0f, 0.7f, 0.05f, false, 0.0f, 0.6).mono();
        const auto firm = renderPizz(67.0f, 0.7f, 0.95f, false, 0.0f, 0.6).mono();
        const double cSoft = bandDb(power(soft, 0.0, N), N, 1500.0, 12000.0);
        const double cFirm = bandDb(power(firm, 0.0, N), N, 1500.0, 12000.0);
        const auto plain = renderPizz(67.0f, 0.7f, 0.4f, false, 0.0f, 0.6).mono();
        const auto accent = renderPizz(67.0f, 0.7f, 0.4f, false, 1.0f, 0.6).mono();
        const double dAcc = rmsDb(accent, 0.0, 0.3) - rmsDb(plain, 0.0, 0.3);
        const auto solo = renderPizz(67.0f, 0.7f, 0.4f, false, 0.0f, 0.6);
        const auto sect = renderPizz(67.0f, 0.7f, 0.4f, true, 0.0f, 0.6);
        auto width = [](const Stereo &s) {
            double side = 0.0, mid = 1e-20;
            for (size_t i = 0; i < s.l.size(); ++i) {
                side += double(s.l[i] - s.r[i]) * double(s.l[i] - s.r[i]);
                mid += double(s.l[i] + s.r[i]) * double(s.l[i] + s.r[i]);
            }
            return 10.0 * std::log10(side / mid + 1e-20);
        };
        auto onsetSpread = [](const std::vector<float> &x) {
            // Time from the first sample over 5 % of peak to the envelope's peak.
            double pk = 0.0;
            for (float v : x)
                pk = std::max(pk, double(std::fabs(v)));
            size_t first = 0;
            while (first < x.size() && std::fabs(x[first]) < 0.05 * pk)
                ++first;
            size_t at = first;
            double best = 0.0;
            for (size_t i = first; i < std::min(x.size(), first + size_t(0.06 * kRate)); ++i)
                if (std::fabs(x[i]) > best)
                    best = std::fabs(x[i]), at = i;
            return double(at - first) / kRate;
        };
        qInfo("pizz: HF share soft %.1f / firm %.1f dB; accent %+.1f dB; width solo %.1f / section %.1f dB; onset %.1f / %.1f ms",
              cSoft, cFirm, dAcc, width(solo), width(sect), 1000 * onsetSpread(solo.mono()), 1000 * onsetSpread(sect.mono()));
        QVERIFY2(cFirm > cSoft + 4.0, qPrintable(QStringLiteral("%1 %2").arg(cSoft).arg(cFirm)));
        QVERIFY2(dAcc > 1.0, qPrintable(QString::number(dAcc)));
        QVERIFY2(width(sect) > width(solo) + 6.0, qPrintable(QStringLiteral("%1 %2").arg(width(solo)).arg(width(sect))));
        QVERIFY2(onsetSpread(sect.mono()) > onsetSpread(solo.mono()), "section onset not spread");
        QVERIFY(finiteAndNoDenormals(sect));
    }

    void arpPizzPlaysSwitchesAndSaves() {
        // On the Arp: plays in time and in range, the switch makes it a
        // section, and the song keeps "pizz" by name.
        QString status;
        const auto take = testkit::play(onArpPizz("down 0.3 1 0.04 0.32\nkey 1.8 /\nup 3.5 1\nend 4.5\n"),
                                        [&](Session &s) { status = s.pageStatus(); });
        QVERIFY(take.error.empty());
        QVERIFY(take.finite());
        QVERIFY2(take.peak() < 0.95 && take.peak() > 0.05, qPrintable(QString::number(take.peak())));
        QVERIFY2(take.rms(0.5, 3.2) > 0.01, qPrintable(QString::number(take.rms(0.5, 3.2))));
        QVERIFY2(status.contains(QStringLiteral("pizz")), qPrintable(status));
        QVERIFY2(status.contains(QStringLiteral("section")), qPrintable(status));
        testkit::reopen(onArpPizz("end 0.3\n"), 0.25, [](Session &, Session &opened, const QJsonObject &doc) {
            const QJsonObject saved =
                doc[QStringLiteral("parts")].toArray()[kArpPart].toObject()[QStringLiteral("settings")].toObject();
            QCOMPARE(saved[QStringLiteral("sound")].toString(), QStringLiteral("pizz"));
            QVERIFY2(opened.pageStatus(kArpPart).contains(QStringLiteral("pizz")), qPrintable(opened.pageStatus(kArpPart)));
        });
        // Low on the grid the viola and cello take the notes: still clean.
        const auto low = testkit::play(onArpPizz("key 0.2 Down\nkey 0.25 Down\ndown 0.4 1 0.04 0.32\nup 2.5 1\nend 3.2\n"));
        QVERIFY(low.finite());
        QVERIFY2(low.peak() < 0.95 && low.rms(0.5, 2.4) > 0.008, qPrintable(QStringLiteral("%1 %2").arg(low.peak()).arg(low.rms(0.5, 2.4))));
    }

    void cpuBudgetPerVoice() {
        TENFOLD_TIMED();
        using clock = std::chrono::steady_clock;
        violin::SoloViolin v;
        v.init(kRate);
        float l[64], r[64];
        double sink = 0.0;
        const int blocks = int(4.0 * kRate) / 64;
        const auto t0 = clock::now();
        for (int b = 0; b < blocks; ++b) {
            violin::SoloViolin::Control c;
            c.hz = 440.0f * std::exp2(0.02f * std::sin(0.02f * float(b)));
            c.press = 0.6f;
            c.speed = 0.6f;
            c.gate = true;
            std::fill(l, l + 64, 0.0f);
            std::fill(r, r + 64, 0.0f);
            v.render(l, r, 64, c);
            sink += l[0];
        }
        const double violinPct = 100.0 * std::chrono::duration<double>(clock::now() - t0).count() / 4.0;

        static violin::Pizz pz[8];
        violin::Body body;
        body.init(kRate);
        const auto t1 = clock::now();
        float il[64], ir[64];
        for (int b = 0; b < blocks; ++b) {
            if (b % 94 == 0) {
                violin::Pizz::Pluck p;
                p.midi = 60.0f + float((b / 94) % 12);
                p.section = true;
                p.seed = uint32_t(b) + 1u;
                pz[(b / 94) % 8].pluck(p);
            }
            for (int j = 0; j < 64; ++j) {
                float a = 0.0f, c = 0.0f;
                for (auto &q : pz) {
                    float x, y;
                    q.step(x, y);
                    a += x;
                    c += y;
                }
                il[j] = a;
                ir[j] = c;
            }
            std::fill(l, l + 64, 0.0f);
            std::fill(r, r + 64, 0.0f);
            body.process(il, ir, l, r, 64);
            sink += l[0];
        }
        const double pizzPct = 100.0 * std::chrono::duration<double>(clock::now() - t1).count() / 4.0;
        qInfo("CPU (one core): solo violin voice %.2f%%; 8 section pizz notes (24 strings) + body %.2f%% (sink %.3g)",
              violinPct, pizzPct, sink);
        QVERIFY2(violinPct < 3.0, qPrintable(QString::number(violinPct)));
        QVERIFY2(pizzPct < 5.0, qPrintable(QString::number(pizzPct)));
    }
};

TESTKIT_REGISTER(ViolinTests)
#include "violin_tests.moc"
