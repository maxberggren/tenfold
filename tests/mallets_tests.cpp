// The tuned metal idiophones (src/mallets.h): the vibraphone (Arp "vibes",
// Chords "VIBES"), the glockenspiel, the celesta and the music box (Arp).
// The bar on its own: its modes where the beam puts them, in tune, decaying
// as each instrument does, the mallet's hardness and speed in its spectrum,
// the vibraphone's motor and dampers, the music box's damper chatter, no
// NaN, no denormal, a bar that falls silent stops. Then the pages: every
// saved sound index where it was, the levels beside their neighbours, the
// gate as the pedal, a bar struck again taking its ring over without a
// click, and the cost of a voice.

#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <vector>

#include "arp.h"
#include "chords.h"
#include "mallets.h"
#include "testkit.h"

using namespace tf;

namespace {

constexpr float kRate = 48000.0f;

struct Out {
    std::vector<float> l, r, m;
};

mallets::Strike strikeOf(int kind, float midi, float vel = 0.8f, float hard = 0.5f) {
    mallets::Strike s;
    s.kind = kind;
    s.midi = midi;
    s.vel = vel;
    s.hardness = hard;
    s.rate = kRate;
    s.seed = 0x51ED + uint32_t(midi * 7);
    s.motor = false;
    return s;
}

// Renders a bar; at `dampAt` seconds (if ≥ 0) its damper comes down.
Out renderBar(const mallets::Strike &s, double sec, double dampAt = -1, float dampTau = 0.15f,
              mallets::Bar *keep = nullptr) {
    mallets::Bar own;
    mallets::Bar &b = keep ? *keep : own;
    b.strike(s);
    Out o;
    const size_t n = size_t(sec * kRate);
    o.l.resize(n);
    o.r.resize(n);
    o.m.resize(n);
    for (size_t i = 0; i < n; ++i) {
        if (dampAt >= 0 && i == size_t(dampAt * kRate))
            b.damp(dampTau);
        float l = 0, r = 0;
        b.step(l, r);
        o.l[i] = l;
        o.r[i] = r;
        o.m[i] = 0.5f * (l + r);
    }
    return o;
}

// The strength of one frequency over [a, b) seconds (Hann-windowed
// Goertzel), as an amplitude.
double strength(const std::vector<float> &x, double hz, double a, double b) {
    const size_t i0 = size_t(a * kRate), i1 = std::min(x.size(), size_t(b * kRate));
    if (i1 <= i0 + 2)
        return 0;
    const double w = 2 * M_PI * hz / kRate, coef = 2 * std::cos(w);
    double s1 = 0, s2 = 0;
    for (size_t i = i0; i < i1; ++i) {
        const double win = 0.5 - 0.5 * std::cos(2 * M_PI * double(i - i0) / double(i1 - i0));
        const double s0 = x[i] * win + coef * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    return 4.0 * std::sqrt(std::max(0.0, s1 * s1 + s2 * s2 - coef * s1 * s2)) / double(i1 - i0);
}
double db(double x) { return 20 * std::log10(std::max(x, 1e-12)); }

// The strongest frequency within ±cents of hz.
double peakNear(const std::vector<float> &x, double hz, double a, double b, double cents = 40) {
    double best = hz, top = -1;
    for (double c = -cents; c <= cents; c += 0.5) {
        const double f = hz * std::exp2(c / 1200);
        const double v = strength(x, f, a, b);
        if (v > top)
            top = v, best = f;
    }
    const double c0 = best;
    for (double c = -0.5; c <= 0.5; c += 0.02) {
        const double f = c0 * std::exp2(c / 1200);
        const double v = strength(x, f, a, b);
        if (v > top)
            top = v, best = f;
    }
    return best;
}
double cents(double a, double b) { return 1200 * std::log2(a / b); }

double rms(const std::vector<float> &x, double a, double b) {
    const size_t i0 = size_t(a * kRate), i1 = std::min(x.size(), size_t(b * kRate));
    double s = 0;
    for (size_t i = i0; i < i1; ++i)
        s += double(x[i]) * x[i];
    return i1 > i0 ? std::sqrt(s / double(i1 - i0)) : 0;
}

// The envelope of one partial, every `hop` seconds (a 20 ms Goertzel).
std::vector<double> partialEnvelope(const std::vector<float> &x, double hz, double from, double to, double hop) {
    std::vector<double> e;
    for (double t = from; t + 0.02 <= to; t += hop)
        e.push_back(strength(x, hz, t, t + 0.02));
    return e;
}

// --- the Arp engine on a clock of the test's own (as tests/arp_tests.cpp) ---

struct Clock : AudioContext {
    Transport tr;
    Harmony h;
    float duckEnv[kBlock] = {};
    explicit Clock(double bpm = 120) {
        tr.rate = 48000;
        tr.bpm = bpm;
        tr.beatsPerSample = bpm / 60.0 / 48000.0;
        h.tuning.set(9, 0, 4, false); // A natural minor
    }
    const Transport &transport() const override { return tr; }
    const Harmony &harmony() const override { return h; }
    double now() const override { return double(tr.sample) / double(tr.rate); }
    int offsetOf(double t, int n) const override {
        const double o = (t - now()) * tr.rate;
        return o <= 0 ? 0 : o >= n ? n - 1 : int(o);
    }
    void pump(int, float) override {}
    void setChord(int root, const int *tones, int count) override {
        h.chordRoot = root;
        h.chordCount = count;
        for (int i = 0; i < count; ++i)
            h.chordTones[i] = tones[i];
        ++h.chordSeq;
    }
    const float *duck() const override { return duckEnv; }
    double timeOfBeat(double b) const { return b / tr.beatsPerSample / tr.rate; }
};

void sendState(arp::Engine &e, Clock &c, const arp::Settings &s, double beat) {
    Command cmd;
    cmd.type = arp::kState;
    cmd.id = arp::kStateId;
    cmd.t = c.timeOfBeat(beat);
    s.pack(cmd);
    e.command(cmd, c);
}
void sendNote(arp::Engine &e, Clock &c, uint16_t type, int id, int col, int row, double beat) {
    Command cmd;
    cmd.type = type;
    cmd.id = id;
    cmd.t = c.timeOfBeat(beat);
    cmd.i[0] = col;
    cmd.i[1] = row << 4;
    cmd.i[3] = -1;
    cmd.f[0] = 0.8f;
    e.command(cmd, c);
}

struct ArpTake {
    std::vector<float> l, r, m;
    int mostVoices = 0;
};
// One note (A3 at the grid's first column) every eighth at 60 BPM from beat
// 0 to `off`, the arp's echo off; what comes out to `end`.
ArpTake playArp(int sound, double off, double end, const std::function<void(arp::Settings &)> &tweak = {}) {
    Clock c(60);
    auto e = std::make_unique<arp::Engine>();
    e->init(48000);
    arp::Settings s;
    s.sound = sound;
    s.rate = arp::Eighth;
    s.octaves = 1;
    s.gate = 0.9f;
    s.echo = 0;
    s.color = arp::soundColor(sound);
    if (tweak)
        tweak(s);
    sendState(*e, c, s, 0.0);
    sendNote(*e, c, Command::On, 1, 0, 0, 0.0);
    sendNote(*e, c, Command::Off, 1, 0, 0, off);
    ArpTake t;
    float l[kBlock], r[kBlock];
    while (c.tr.beat < end) {
        std::fill(l, l + kBlock, 0.0f);
        std::fill(r, r + kBlock, 0.0f);
        e->render(l, r, kBlock, c);
        t.mostVoices = std::max(t.mostVoices, e->voices());
        for (int i = 0; i < kBlock; ++i) {
            t.l.push_back(l[i]);
            t.r.push_back(r[i]);
            t.m.push_back(0.5f * (l[i] + r[i]));
        }
        c.tr.sample += kBlock;
        c.tr.beat += kBlock * c.tr.beatsPerSample;
    }
    return t;
}

// The page's script prefix that steps from the first sound back to `sound`.
std::string arpSelect(int sound) {
    std::string s = "page 0 5\n";
    for (int k = 0; k < arp::SoundCount - sound; ++k) {
        char buf[48];
        std::snprintf(buf, sizeof buf, "key %.3f Left\n", 0.005 + 0.004 * k);
        s += buf;
    }
    return s;
}
std::string chordsSelect(int style) {
    std::string s = "page 0 3\n";
    for (int k = 0; k < chords::StyleCount - style; ++k) {
        char buf[48];
        std::snprintf(buf, sizeof buf, "key %.3f Left\n", 0.005 + 0.004 * k);
        s += buf;
    }
    return s;
}
std::string gridX(int col) { return std::to_string(0.58 * (col + 0.5) / 8.0); }

const char *kindName(int k) {
    static const char *n[] = {"vibes", "glock", "celesta", "music box"};
    return n[k];
}

} // namespace

class MalletsTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("dev", "savedIndicesStayPut barModesSitWhereTheBeamPutsThem everyBarIsInTune "
                       "decaysFollowTheInstrument malletHardnessAndSpeedBrighten vibesMotorPulsesTheFundamental "
                       "dampersStopTheBar musicBoxDamperChattersOnARingingTine "
                       "noNanNoDenormalsAndABarFallsSilent restrikeTakesTheRingOverWithoutAClick "
                       "arpGateIsThePedal arpSoundsSitBesideTheirNeighbours chordsVibesRingWhileHeld")

private slots:
    void savedIndicesStayPut() {
        // Songs store the index: the sounds before ours are where they were,
        // ours are on the end.
        QCOMPARE(int(arp::Pluck), 0);
        QCOMPARE(int(arp::Marimba), 5);
        QCOMPARE(int(arp::Gamelan), 14);
        QCOMPARE(int(arp::Felt), 16);
        QCOMPARE(int(arp::Chladni), 17);
        QCOMPARE(int(arp::Vibes), 18);
        QCOMPARE(int(arp::Glock), 19);
        QCOMPARE(int(arp::Celesta), 20);
        QCOMPARE(int(arp::MusicBox), 21);
        QVERIFY(arp::SoundCount >= 22);
        QCOMPARE(QString::fromUtf8(arp::soundName(arp::Vibes)), QStringLiteral("vibes"));
        QCOMPARE(QString::fromUtf8(arp::soundName(arp::MusicBox)), QStringLiteral("music box"));
        QCOMPARE(QString::fromUtf8(arp::soundShort(arp::Glock)), QStringLiteral("GLOCK"));
        QVERIFY(arp::hasSwitch(arp::Vibes));
        QVERIFY(!arp::hasSwitch(arp::Glock) && !arp::hasSwitch(arp::Celesta) && !arp::hasSwitch(arp::MusicBox));
        QCOMPARE(int(chords::Brass), 20);
        QCOMPARE(int(chords::Vibes), 21);
        QCOMPARE(QString::fromUtf8(chords::styleDef(chords::Vibes).name), QStringLiteral("VIBES"));
        // A loop saved with one of ours unpacks to it.
        for (int sound = arp::Vibes; sound <= arp::MusicBox; ++sound) {
            arp::Settings s, t;
            s.sound = sound;
            Command c;
            s.pack(c);
            t.unpack(c);
            QCOMPARE(t.sound, sound);
        }
    }

    void barModesSitWhereTheBeamPutsThem() {
        // Vibes 1 : 4 : 10 (the undercut), glock 1 : 2.71 : 5.15, celesta
        // 1 : 2.76 : 5.40, music box (cantilever) 1 : 6.27 : 17.55: each
        // overtone found in the sound within 15 cents of where it should be.
        struct Want {
            int kind;
            float midi;
            float r[3];
        } wants[] = {{mallets::Vibes, 53, {1, 4.0f, 10.0f}},
                     {mallets::Glock, 81, {1, 2.71f, 5.15f}},
                     {mallets::Celesta, 64, {1, 2.76f, 5.40f}},
                     {mallets::MusicBox, 64, {1, 6.267f, 17.547f}}};
        for (const Want &w : wants) {
            const auto o = renderBar(strikeOf(w.kind, w.midi, 1.0f, 1.0f), 0.6);
            const double f0 = midiToHz(w.midi);
            for (int k = 1; k < 3; ++k) {
                const double want = f0 * w.r[k];
                const double got = peakNear(o.m, want, 0.01, 0.25, 60);
                const double off = cents(got, want);
                const double lvl = db(strength(o.m, got, 0.01, 0.25) / strength(o.m, f0, 0.01, 0.25));
                qInfo("%s: mode %d at %.1f Hz (want %.1f, %+.1f cents), %+.1f dB", kindName(w.kind), k + 1, got, want,
                      off, lvl);
                QVERIFY2(std::fabs(off) < 15, qPrintable(QStringLiteral("%1 mode %2 %3 cents off")
                                                             .arg(kindName(w.kind))
                                                             .arg(k + 1)
                                                             .arg(off)));
                QVERIFY2(lvl > -65 && lvl < 3, qPrintable(QStringLiteral("%1 mode %2 at %3 dB")
                                                              .arg(kindName(w.kind))
                                                              .arg(k + 1)
                                                              .arg(lvl)));
            }
        }
    }

    void everyBarIsInTune() {
        for (int kind = 0; kind < 4; ++kind)
            for (float midi : {mallets::lowestMidi(kind), 0.5f * (mallets::lowestMidi(kind) + mallets::highestMidi(kind)),
                               mallets::highestMidi(kind) - 1}) {
                const float m = std::round(midi);
                const auto o = renderBar(strikeOf(kind, m), 1.2);
                const double f0 = midiToHz(m);
                const double got = peakNear(o.m, f0, 0.2, 1.2, 30);
                QVERIFY2(std::fabs(cents(got, f0)) < 1.0, qPrintable(QStringLiteral("%1 MIDI %2: %3 cents")
                                                                         .arg(kindName(kind))
                                                                         .arg(m)
                                                                         .arg(cents(got, f0))));
            }
        // The motor's few cents of vibrato average out: in tune too.
        auto s = strikeOf(mallets::Vibes, 57);
        s.motor = true;
        s.motorHz = 5;
        const auto o = renderBar(s, 2.2);
        QVERIFY(std::fabs(cents(peakNear(o.m, 220, 0.2, 2.2, 30), 220)) < 2.0);
    }

    void decaysFollowTheInstrument() {
        // The fundamental's T60, from its level 0.3 s and 1.3 s on.
        auto t60 = [](int kind, float midi) {
            const auto o = renderBar(strikeOf(kind, midi), 1.6);
            const double f0 = midiToHz(midi);
            const double drop = db(strength(o.m, f0, 0.3, 0.5)) - db(strength(o.m, f0, 1.3, 1.5));
            return 60.0 / std::max(drop, 0.01);
        };
        const double vibesLow = t60(mallets::Vibes, 53), vibesHigh = t60(mallets::Vibes, 89);
        const double glock = t60(mallets::Glock, 93), celesta = t60(mallets::Celesta, 81),
                     box = t60(mallets::MusicBox, 81);
        qInfo("T60: vibes F3 %.1f s, F6 %.1f s; glock A6 %.1f s; celesta A5 %.1f s; music box A5 %.1f s", vibesLow,
              vibesHigh, glock, celesta, box);
        // Aluminium with the pedal down rings longest, a low bar longest of all.
        QVERIFY(vibesLow > 10 && vibesLow < 25);
        QVERIFY(vibesHigh > 2.5 && vibesHigh < vibesLow);
        // Steel bars ring on for seconds; the celesta's resonator and felt
        // make it the shortest of the three; the tine sits between.
        QVERIFY(glock > 3 && glock < 9);
        QVERIFY(celesta > 0.8 && celesta < glock);
        QVERIFY(box > 1.5 && box < 6);
        // Upper modes go first (the music box's 6.27 most of all).
        const auto o = renderBar(strikeOf(mallets::MusicBox, 72), 1.0);
        const double f0 = midiToHz(72);
        const double drop1 = db(strength(o.m, f0, 0.02, 0.1)) - db(strength(o.m, f0, 0.5, 0.58));
        const double drop2 = db(strength(o.m, 6.267 * f0, 0.02, 0.1)) - db(strength(o.m, 6.267 * f0, 0.5, 0.58));
        QVERIFY2(drop2 > drop1 + 10, qPrintable(QStringLiteral("%1 vs %2 dB").arg(drop2).arg(drop1)));
    }

    void malletHardnessAndSpeedBrighten() {
        // The 4th partial against the fundamental: harder mallets, and the
        // same mallet faster (shorter Hertzian contact), are brighter.
        auto ratio = [](float vel, float hard) {
            const auto o = renderBar(strikeOf(mallets::Vibes, 64, vel, hard), 0.3);
            const double f0 = midiToHz(64);
            return db(strength(o.m, 4 * f0, 0.01, 0.15)) - db(strength(o.m, f0, 0.01, 0.15));
        };
        const double soft = ratio(0.8f, 0.0f), hard = ratio(0.8f, 1.0f), slow = ratio(0.3f, 0.5f),
                     fast = ratio(1.2f, 0.5f);
        qInfo("vibes 4th partial: yarn %.1f dB, cord %.1f dB; slow %.1f dB, fast %.1f dB", soft, hard, slow, fast);
        QVERIFY(hard > soft + 6);
        QVERIFY(fast > slow + 1);
        // The celesta's felt hammer keeps it sweet: its 2.76 partial far
        // under the glock's at the same pitch.
        const auto c = renderBar(strikeOf(mallets::Celesta, 84), 0.3);
        const auto g = renderBar(strikeOf(mallets::Glock, 84), 0.3);
        const double f0 = midiToHz(84);
        const double cel = db(strength(c.m, 2.76 * f0, 0.01, 0.15)) - db(strength(c.m, f0, 0.01, 0.15));
        const double glo = db(strength(g.m, 2.71 * f0, 0.01, 0.15)) - db(strength(g.m, f0, 0.01, 0.15));
        qInfo("second partial: celesta %.1f dB, glock %.1f dB", cel, glo);
        QVERIFY(glo > cel + 8);
    }

    void vibesMotorPulsesTheFundamental() {
        // Motor on at 5 Hz: the fundamental's envelope swings by many dB
        // at 5 Hz, and every bar pulses together (one shaft); the 4th
        // partial (radiated by the bar, not the tube) hardly moves. Motor
        // off: steady.
        // The swing in dB about the decay's straight line.
        auto swing = [](const std::vector<double> &e) {
            const size_t n = e.size();
            double sx = 0, sy = 0, sxx = 0, sxy = 0;
            for (size_t i = 0; i < n; ++i) {
                const double y = db(e[i]);
                sx += double(i), sy += y, sxx += double(i) * double(i), sxy += double(i) * y;
            }
            const double k = (double(n) * sxy - sx * sy) / (double(n) * sxx - sx * sx), c = (sy - k * sx) / double(n);
            double lo = 1e9, hi = -1e9;
            for (size_t i = 0; i < n; ++i) {
                const double d = db(e[i]) - (c + k * double(i));
                lo = std::min(lo, d), hi = std::max(hi, d);
            }
            return hi - lo;
        };
        auto s = strikeOf(mallets::Vibes, 60, 0.9f, 0.6f);
        s.motor = true;
        s.motorHz = 5.0f;
        const auto on = renderBar(s, 1.6);
        s.motor = false;
        const auto off = renderBar(s, 1.6);
        const double f0 = midiToHz(60);
        const auto e1 = partialEnvelope(on.m, f0, 0.4, 0.8, 0.01);
        const auto e1off = partialEnvelope(off.m, f0, 0.4, 0.8, 0.01);
        const auto e4 = partialEnvelope(on.m, 4 * f0, 0.4, 0.8, 0.01);
        const double d1 = swing(e1), d1off = swing(e1off), d4 = swing(e4);
        qInfo("tremolo: fundamental %.1f dB (motor off %.1f dB), 4th partial %.1f dB", d1, d1off, d4);
        QVERIFY(d1 > 9 && d1 < 24);
        QVERIFY(d1off < 1.0);
        QVERIFY(d4 < d1 * 0.5);
        // Its rate: the fundamental's envelope peaks 5 times a second.
        int peaks = 0;
        for (size_t i = 1; i + 1 < e1.size(); ++i)
            if (e1[i] > e1[i - 1] && e1[i] >= e1[i + 1] && db(e1[i]) > db(*std::min_element(e1.begin(), e1.end())) + 3)
                ++peaks;
        QVERIFY2(peaks >= 1 && peaks <= 3, qPrintable(QStringLiteral("%1 peaks in 0.4 s").arg(peaks)));
        // Two bars struck at different times, on one shaft: in phase.
        mallets::Bar a, b;
        auto sa = strikeOf(mallets::Vibes, 60);
        sa.motor = true;
        sa.motorHz = 5.0f;
        sa.motorPhase = 0;
        a.strike(sa);
        for (int i = 0; i < 4800; ++i) {
            float l = 0, r = 0;
            a.step(l, r);
        }
        auto sb = strikeOf(mallets::Vibes, 67);
        sb.motor = true;
        sb.motorHz = 5.0f;
        sb.motorPhase = 0.1f * 5.0f; // the shaft 0.1 s on
        b.strike(sb);
        QVERIFY(std::fabs(a.motorPhase() - b.motorPhase()) < 1e-3f);
    }

    void dampersStopTheBar() {
        // The vibraphone's damper bar (pedal up) and the celesta's: down 40
        // dB within half a second of touching; undamped they ring on.
        for (int kind : {int(mallets::Vibes), int(mallets::Celesta)}) {
            const auto damped = renderBar(strikeOf(kind, 69), 1.2, 0.3, 0.2f);
            const auto open = renderBar(strikeOf(kind, 69), 1.2);
            const double before = rms(damped.m, 0.2, 0.3), after = rms(damped.m, 0.75, 0.85);
            const double ring = rms(open.m, 0.75, 0.85);
            qInfo("%s damper: %.1f dB in 0.5 s (undamped %.1f dB)", kindName(kind), db(after) - db(before),
                  db(ring) - db(before));
            QVERIFY(db(after) - db(before) < -40);
            QVERIFY(db(ring) - db(before) > -12);
            // The damper never clicks: no sample-to-sample jump bigger than
            // the bar's own swing makes.
            double jump = 0, swing = 0;
            for (size_t i = size_t(0.29 * kRate); i < size_t(0.33 * kRate); ++i) {
                jump = std::max(jump, double(std::fabs(damped.m[i] - damped.m[i - 1])));
                swing = std::max(swing, double(std::fabs(open.m[i] - open.m[i - 1])));
            }
            QVERIFY(jump <= swing * 1.05 + 1e-6);
        }
    }

    void musicBoxDamperChattersOnARingingTine() {
        // The pin comes round again while the tine still rings: the damper
        // spring meets it first, a buzz above the tine's own spectrum for a
        // few ms; then the fresh pluck rings alone (the old swing gone).
        const float midi = 72;
        mallets::Bar bar;
        const auto s = strikeOf(mallets::MusicBox, midi);
        bar.strike(s);
        auto run = [&](double sec) {
            std::vector<float> m(size_t(sec * kRate));
            for (auto &v : m) {
                float l = 0, r = 0;
                bar.step(l, r);
                v = 0.5f * (l + r);
            }
            return m;
        };
        run(0.15);
        bar.restrike(s);
        const auto again = run(0.3);
        const auto fresh = renderBar(s, 0.3).m;
        // Energy away from the tine's partials in the first 8 ms: the buzz.
        auto offPartial = [&](const std::vector<float> &x) {
            double e = 0;
            for (double f : {2.0, 3.0, 4.0, 5.0})
                e += strength(x, f * midiToHz(midi), 0.0, 0.012);
            return e;
        };
        const double buzz = offPartial(again), clean = offPartial(fresh);
        qInfo("damper chatter: %.1f dB over a fresh pluck", db(buzz) - db(clean));
        QVERIFY(db(buzz) > db(clean) + 6);
        // 60 ms on, the restruck tine sounds as a fresh pluck does (± 1.5 dB).
        const double a = rms(again, 0.06, 0.2), b = rms(fresh, 0.06, 0.2);
        QVERIFY2(std::fabs(db(a) - db(b)) < 1.5, qPrintable(QStringLiteral("%1 dB").arg(db(a) - db(b))));
    }

    void noNanNoDenormalsAndABarFallsSilent() {
        // Hard, loud strokes at the ends of each range: finite, under full
        // scale, no denormal ever, and silent and inactive in the end.
        for (int kind = 0; kind < 4; ++kind)
            for (float m : {mallets::lowestMidi(kind), mallets::highestMidi(kind)}) {
                mallets::Bar b;
                auto s = strikeOf(kind, m, 1.3f, 1.0f);
                s.motor = kind == mallets::Vibes;
                b.strike(s);
                double peak = 0;
                bool denormal = false, finite = true;
                int64_t i = 0;
                const int64_t limit = int64_t(40 * kRate);
                for (; i < limit && b.active(); ++i) {
                    float l = 0, r = 0;
                    b.step(l, r);
                    finite = finite && std::isfinite(l) && std::isfinite(r);
                    peak = std::max(peak, double(std::max(std::fabs(l), std::fabs(r))));
                    if ((l != 0 && std::fabs(l) < 1e-30f) || (r != 0 && std::fabs(r) < 1e-30f))
                        denormal = true;
                }
                QVERIFY2(finite, kindName(kind));
                QVERIFY2(!denormal, kindName(kind));
                QVERIFY2(peak < 3.0, qPrintable(QStringLiteral("%1: peak %2").arg(kindName(kind)).arg(peak)));
                QVERIFY2(!b.active(), qPrintable(QStringLiteral("%1 MIDI %2 still active").arg(kindName(kind)).arg(m)));
                float l = 0, r = 0;
                b.step(l, r);
                QCOMPARE(l, 0.0f);
            }
    }

    void restrikeTakesTheRingOverWithoutAClick() {
        // The bar is linear: a ringing bar taken over by another Bar (as the
        // Arp hands it to the voice that strikes it next) and struck sounds
        // exactly as the old one would have plus the new stroke.
        for (int kind : {int(mallets::Vibes), int(mallets::Glock), int(mallets::Celesta)}) {
            auto s = strikeOf(kind, kind == mallets::Glock ? 88.0f : 69.0f);
            mallets::Bar old, fresh, sum;
            old.strike(s);
            for (int i = 0; i < 9000; ++i) {
                float l = 0, r = 0;
                old.step(l, r);
            }
            sum = old;
            fresh.strike(s);
            mallets::Bar taken;
            taken.strike(s);
            taken.absorb(old);
            double worst = 0, scale = 0;
            for (int i = 0; i < 9600; ++i) {
                float a = 0, b = 0, c = 0, d = 0;
                taken.step(a, b);
                sum.step(c, d);
                fresh.step(c, d);
                worst = std::max(worst, double(std::fabs(a - c)));
                scale = std::max(scale, double(std::fabs(c)));
            }
            QVERIFY2(worst < 1e-4 * scale + 1e-6, qPrintable(QStringLiteral("%1: %2").arg(kindName(kind)).arg(worst)));
        }
        // On the page: the same A3 eight times, each stroke taking the
        // last's ring over, so no more than two voices at once (one fading
        // under a new note's onset at most) and no click at the strokes.
        for (int sound : {int(arp::Vibes), int(arp::Glock), int(arp::Celesta), int(arp::MusicBox)}) {
            const auto t = playArp(sound, 4.0, 6.0);
            QVERIFY2(t.mostVoices <= 2, qPrintable(QStringLiteral("%1: %2 voices")
                                                       .arg(arp::soundName(sound))
                                                       .arg(t.mostVoices)));
            // A click is a jump the sound's own top partials cannot make:
            // the second difference, against its typical size.
            double worst = 0, typical = 0;
            for (size_t i = 2; i < t.m.size(); ++i) {
                const double d2 = std::fabs(t.m[i] - 2 * t.m[i - 1] + t.m[i - 2]);
                worst = std::max(worst, d2);
                typical += d2;
            }
            typical /= double(t.m.size());
            qInfo("%s: second difference worst %.2g, mean %.2g", arp::soundName(sound), worst, typical);
            QVERIFY(std::isfinite(worst));
            QVERIFY2(worst < 400 * typical, arp::soundName(sound));
        }
    }

    void arpGateIsThePedal() {
        // Vibes and celesta: a short gate brings the dampers down as each
        // note lets go; past nine tenths of a step the pedal stays down and
        // the bars ring on after the arp stops.
        for (int sound : {int(arp::Vibes), int(arp::Celesta)}) {
            const auto shortGate = playArp(sound, 1.0, 3.0, [](arp::Settings &s) { s.gate = 0.2f; });
            const auto pedal = playArp(sound, 1.0, 3.0, [](arp::Settings &s) { s.gate = 0.95f; });
            const double held = rms(pedal.m, 1.6, 2.0), damped = rms(shortGate.m, 1.6, 2.0);
            qInfo("%s: pedal down %.1f dB, short gate %.1f dB after the arp stops", arp::soundName(sound), db(held),
                  db(damped));
            QVERIFY(db(held) > db(damped) + 20);
        }
        // The glock and the music box have no damper: they ring on anyway.
        for (int sound : {int(arp::Glock), int(arp::MusicBox)}) {
            const auto t = playArp(sound, 1.0, 3.0, [](arp::Settings &s) { s.gate = 0.2f; });
            QVERIFY(db(rms(t.m, 1.6, 2.0)) - db(rms(t.m, 0.2, 0.9)) > -20);
        }
    }

    void arpSoundsSitBesideTheirNeighbours() {
        // A held note through the page: every one of ours within 4 dB of the
        // marimba and the felt piano, clean and under full scale; and the
        // vibes' switch is its motor.
        std::vector<double> levels;
        QString status;
        std::vector<PartControl::SoundChoice> choices;
        for (int sound : {int(arp::Marimba), int(arp::Felt), int(arp::Vibes), int(arp::Glock), int(arp::Celesta),
                          int(arp::MusicBox)}) {
            const auto take = testkit::play(arpSelect(sound) + "down 0.5 1 " + gridX(0) + " 0.32\nup 4.5 1\nend 4.6\n",
                                            [&](Session &s) {
                                                if (sound == arp::Vibes) {
                                                    status = s.pageStatus();
                                                    choices = s.soundChoices();
                                                }
                                            });
            QVERIFY(take.finite());
            QVERIFY(take.peak() < 0.99);
            levels.push_back(20 * std::log10(take.rms(1, 4.5)));
            qInfo("%s: %.1f dB", arp::soundName(sound), levels.back());
        }
        const double ref = 0.5 * (levels[0] + levels[1]);
        for (size_t i = 2; i < levels.size(); ++i)
            QVERIFY2(std::fabs(levels[i] - ref) < 4.0, qPrintable(QStringLiteral("%1 dB against %2").arg(levels[i]).arg(ref)));
        QVERIFY2(status.contains(QStringLiteral("motor on")), qPrintable(status));
        QVERIFY(int(choices.size()) > int(arp::MusicBox));
        QCOMPARE(choices[size_t(arp::Vibes)].name, QStringLiteral("vibes"));
        QVERIFY(choices[size_t(arp::Vibes)].what.contains(QStringLiteral("vibraphone")));
        QVERIFY(choices[size_t(arp::Celesta)].what.contains(QStringLiteral("celesta")));
        QVERIFY(choices[size_t(arp::MusicBox)].what.contains(QStringLiteral("music box")));
    }

    void chordsVibesRingWhileHeld() {
        // Chords: a seventh chord struck and held rings on (pedal down) and
        // stops within a fraction of a second of the hand lifting (damper);
        // beside the felt piano and the brass in level.
        QString status;
        const auto vibes = testkit::play(chordsSelect(chords::Vibes) + "down 0.2 1 0.5 0.72 p=0.6\nup 3.0 1\nend 4.0\n",
                                         [&](Session &s) { status = s.pageStatus(); });
        QVERIFY(vibes.finite());
        QVERIFY(vibes.peak() < 0.99);
        QVERIFY2(status.contains(QStringLiteral("VIBES")), qPrintable(status));
        const double held = vibes.rms(2.4, 2.9), after = vibes.rms(3.6, 3.95);
        qInfo("chords vibes: held %.1f dB, 0.6 s after the lift %.1f dB", db(held), db(after));
        QVERIFY(db(held) - db(vibes.rms(0.3, 0.8)) > -14); // still ringing late in the hold
        QVERIFY(db(after) < db(held) - 30);
        std::vector<double> levels;
        for (int style : {int(chords::Felt), int(chords::Brass)}) {
            const auto t = testkit::play(chordsSelect(style) + "down 0.2 1 0.5 0.72 p=0.6\nup 3.0 1\nend 3.2\n");
            levels.push_back(db(t.rms(0.3, 3.0)));
        }
        const double mine = db(vibes.rms(0.3, 3.0));
        qInfo("chords levels: vibes %.1f, felt %.1f, brass %.1f dB", mine, levels[0], levels[1]);
        QVERIFY(std::fabs(mine - 0.5 * (levels[0] + levels[1])) < 4.0);
    }

    void cpuPerVoice() {
        TENFOLD_TIMED();
        constexpr int kBars = 32;
        mallets::Bar bars[kBars];
        for (int i = 0; i < kBars; ++i) {
            auto s = strikeOf(i % 4, std::round(0.5f * (mallets::lowestMidi(i % 4) + mallets::highestMidi(i % 4))) +
                                         float(i % 5));
            s.motor = true;
            bars[i].strike(s);
        }
        float acc = 0;
        const auto t0 = std::chrono::steady_clock::now();
        for (int f = 0; f < 48000; ++f)
            for (auto &b : bars) {
                float l = 0, r = 0;
                b.step(l, r);
                acc += l + r;
            }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const double perVoice = 100.0 * ms / 1000.0 / kBars;
        qInfo("mallets: %.3f%% of real time per voice (%.1f ms for %d bars over 1 s, %g)", perVoice, ms, kBars,
              double(acc));
        QVERIFY(perVoice < 0.5);
    }
};

TESTKIT_REGISTER(MalletsTests)

#include "mallets_tests.moc"
