// The Lead's Blues harp (src/harmonica.h): a ten-hole diatonic harmonica in
// second position. Its layout and the player's choice of hole, breath, bend
// and overblow; every note of its three octaves in tune; the free reeds'
// flow pulses brightening with the breath; bent notes darker and falling
// into their pitch; low blow notes that won't bend; the overblow thinner and
// airier; the hands' wah; the throat vibrato; tongue-block chords; clean
// attacks, breath turns and releases; NaN safety; the page (second position
// in the key, levels beside its neighbours, saved by name, older sounds where
// they were); and its cost.

#include <chrono>
#include <functional>
#include <limits>

#include "harmonica.h"
#include "offline.h"
#include "parts.h"
#include "windtest.h"

using namespace tf;
using namespace windtest;

namespace {

const int kHarpLead = leadIndexOf(lead::Sound::Harmonica);
// A D harp: second position for A, the page's key out of the box.
constexpr float kBase = 62.0f;

float hzOf(float semis) { return midiToHz(double(kBase + semis)); }

struct Blown {
    std::vector<float> x;
    std::vector<int> hole, action;
    std::vector<float> bend;
};

// Plays the harp alone, the control set each block by `ctl` (t in seconds).
Blown blow(double seconds, const std::function<void(double, harp::Harmonica::Control &)> &ctl,
           harp::Harmonica *keep = nullptr) {
    harp::Harmonica local;
    harp::Harmonica &h = keep ? *keep : local;
    if (!keep)
        h.init(kRate, 0x4A2Bu);
    Blown b;
    float l[kBlock], r[kBlock];
    const int blocks = int(seconds * kRate) / kBlock;
    for (int k = 0; k < blocks; ++k) {
        const double t = double(k * kBlock) / kRate;
        harp::Harmonica::Control c;
        c.harpBase = kBase;
        c.press = 0.55f;
        c.hands = 0.9f;
        c.vel = 0.8f;
        c.gate = true;
        ctl(t, c);
        std::fill(l, l + kBlock, 0.0f);
        std::fill(r, r + kBlock, 0.0f);
        h.render(l, r, kBlock, c, 1.0f);
        for (int i = 0; i < kBlock; ++i)
            b.x.push_back(0.5f * (l[i] + r[i]));
        b.hole.push_back(h.hole());
        b.action.push_back(h.action());
        b.bend.push_back(h.bend());
    }
    return b;
}

Blown note(float semis, float press = 0.55f, float hands = 0.9f, double seconds = 1.2, double releaseAt = 1e9, float fat = 0) {
    return blow(seconds, [=](double t, harp::Harmonica::Control &c) {
        c.hz = c.noteHz = hzOf(semis);
        c.press = press;
        c.hands = hands;
        c.fat = fat;
        c.gate = t < releaseAt;
    });
}

int blockAt(double t) { return int(t * kRate) / kBlock; }

} // namespace

class HarmonicaTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("alone", "itCostsLittle")
    Q_CLASSINFO("dev", "theLayoutIsRichterAndTheChoiceAPlayers everyNoteOfTheHarpIsInTune "
                       "theLeadPlaysABluesHarpInSecondPosition")

private slots:
    void theLayoutIsRichterAndTheChoiceAPlayers() {
        using namespace harp;
        // The cross harp's root: 2 draw, not 3 blow (the same note).
        Option o = choose(7, -1);
        QCOMPARE(o.hole, 1);
        QCOMPARE(o.action, int(Draw));
        // But from the mouth on hole 3, 3 blow.
        o = choose(7, 2);
        QCOMPARE(o.hole, 2);
        QCOMPARE(o.action, int(Blow));
        // The blue notes: 3 draw bent a half step, a whole step, a step and a half.
        for (int n : {10, 9, 8}) {
            o = choose(n, -1);
            QCOMPARE(o.hole, 2);
            QCOMPARE(o.action, int(Draw));
            QVERIFY(o.natural - float(n) > 0.5f);
        }
        // 1 draw bent; 2 draw bent a whole step; 4 draw bent.
        QCOMPARE(choose(1, -1).hole, 0);
        QCOMPARE(choose(5, -1).hole, 1);
        QCOMPARE(choose(13, -1).hole, 3);
        // Overblows: 1 (E♭4), 4 (E♭5), 5 (F♯5), 6 (B♭5); overdraws 7, 9, 10.
        const int ob[][2] = {{3, 0}, {15, 3}, {18, 4}, {22, 5}};
        for (auto &e : ob) {
            o = choose(e[0], -1);
            QCOMPARE(o.hole, e[1]);
            QCOMPARE(o.action, int(Overblow));
        }
        QCOMPARE(choose(25, -1).action, int(Overdraw));
        QCOMPARE(choose(32, -1).action, int(Overdraw));
        QCOMPARE(choose(37, -1).action, int(Overdraw));
        // The top holes' blow bends: 8 blow (E♭6), 10 blow a whole step.
        o = choose(27, -1);
        QCOMPARE(o.hole, 7);
        QCOMPARE(o.action, int(Blow));
        o = choose(34, -1);
        QCOMPARE(o.hole, 9);
        QCOMPARE(o.action, int(Blow));
        // Hole 5 draw bends only a quarter tone; low blow notes not at all.
        QVERIFY(optionOf(4, Draw).depth < 0.5f);
        QCOMPARE(optionOf(3, Blow).depth, 0.0f);
        // Fully chromatic over its three octaves.
        for (int n = 0; n <= 36; ++n) {
            o = choose(n, -1);
            QVERIFY2(o.valid && float(n) >= o.lo - 0.01f && float(n) <= o.hi + 0.01f, qPrintable(QString::number(n)));
        }
        // Second position in every key: the harp a fourth above, its 2 draw on
        // the page's root, a real harp (G3..F♯4, or a low one an octave under).
        for (int pc = 0; pc < 12; ++pc) {
            const float root = 36.0f + float(pc) + 24.0f;
            const float base = harpBaseFor(root);
            QVERIFY(base >= 42.5f && base < 66.6f);
            QCOMPARE((int(base) % 12 + 12) % 12, (pc + 5) % 12);
            QCOMPARE(base + 7.0f, root);
        }
    }

    void everyNoteOfTheHarpIsInTune() {
        // Every semitone of the harp, native, bent and overblown, in tune
        // once it has settled, finite, and none silent.
        double worst = 0;
        for (int n = 0; n <= 36; ++n) {
            const auto b = note(float(n), 0.55f, 0.9f, 0.75);
            const double f = hzOf(float(n));
            const double got = peakHz(b.x, 0.38, 0.3, f, 90.0); // (a bent note has fallen in by then)
            const double err = centsDiff(got, f);
            if (harp::choose(n, -1).action < harp::Overblow)
                worst = std::max(worst, std::fabs(err));
            const double r = rmsOf(b.x, 0.38, 0.68);
            QVERIFY2(std::isfinite(r) && r > 1e-3, qPrintable(QStringLiteral("note %1 rms %2").arg(n).arg(r)));
            // (An overblow wanders by design, ten cents or so: a real one does.)
            const bool over = harp::choose(n, -1).action >= harp::Overblow;
            QVERIFY2(std::fabs(err) < (over ? 15.0 : 5.0), qPrintable(QStringLiteral("note %1: %2 cents").arg(n).arg(err)));
        }
        qInfo("blues harp: worst tuning over the 37 semitones, overblows aside, %.2f cents", worst);
    }

    void theBreathBrightensTheReeds() {
        // Blown harder, a free reed swings further out of its slot, and past
        // it: its flow pulses sharpen and double, so the harp is louder and
        // brighter (the centroid over the note rises).
        for (float n : {7.0f, 14.0f, 19.0f}) {
            const auto pp = note(n, 0.1f), mf = note(n, 0.55f), ff = note(n, 1.0f);
            const double rp = rmsOf(pp.x, 0.4, 0.9), rm = rmsOf(mf.x, 0.4, 0.9), rf = rmsOf(ff.x, 0.4, 0.9);
            const double cp = upperDb(pp.x, 0.4, 0.5, hzOf(n)), cm = upperDb(mf.x, 0.4, 0.5, hzOf(n)),
                         cf = upperDb(ff.x, 0.4, 0.5, hzOf(n));
            qInfo("harp %g: rms %.4f %.4f %.4f, harmonics 2-10 over the 1st %.1f %.1f %.1f dB", double(n), rp, rm, rf, cp,
                  cm, cf);
            QVERIFY(rm > rp * 1.6 && rf > rm * 1.15);
            QVERIFY(cm > cp + 1.0 && cf > cm + 1.0);
        }
        // And a forte harp is a buzz: its harmonics to the eighth all there.
        const auto ff = note(7.0f, 1.0f);
        const auto h = harmonics(ff.x, 0.4, 0.5, hzOf(7), 8);
        const double top = *std::max_element(h.begin(), h.end());
        for (int k = 0; k < 8; ++k)
            QVERIFY2(h[size_t(k)] > top - 45.0, qPrintable(QStringLiteral("h%1 %2 dB").arg(k + 1).arg(h[size_t(k)] - top)));
    }

    void aBentNoteIsDarkerAndFallsIntoItsPitch() {
        // C (3 draw a half step bent; the hole bends three) against C♯ (3 draw open): the tract on
        // the note lifts its fundamental over its upper harmonics.
        const auto open = note(11.0f), bent = note(10.0f);
        auto upper = [](const Blown &b, float semis) {
            const auto h = harmonics(b.x, 0.35, 0.5, hzOf(semis), 8);
            double e = 0;
            for (int k = 2; k < 8; ++k)
                e += std::pow(10.0, (h[size_t(k)] - h[0]) / 10.0);
            return 10.0 * std::log10(e);
        };
        const double uo = upper(open, 11), ub = upper(bent, 10);
        qInfo("harp 3 draw: harmonics 3-8 over the fundamental %.1f dB open, %.1f dB bent", uo, ub);
        QVERIFY2(ub < uo - 2.0, "a bent note is darker"); // (a half step of three: deeper bends, more)
        // The bend falls in from the reed's own pitch over tens of milliseconds.
        QVERIFY(bent.bend[size_t(blockAt(0.006))] < 0.2f);
        const float settled = bent.bend[size_t(blockAt(0.4))];
        QVERIFY2(settled > 0.25f && settled < 0.4f, qPrintable(QString::number(settled))); // 1 of 3.2 semitones
        QVERIFY(bent.bend[size_t(blockAt(0.03))] < 0.85f * settled);
        const double early = peakHz(bent.x, 0.008, 0.05, hzOf(10.5f), 150.0);
        QVERIFY2(centsDiff(early, hzOf(10)) > 12.0, qPrintable(QString::number(centsDiff(early, hzOf(10)))));
        QCOMPARE(bent.hole[size_t(blockAt(0.4))], 3);
    }

    void theTwistBendsADrawnNoteButNotALowBlowNote() {
        // 4 draw (E5 on a D harp) bent a semitone down by the twist: the same
        // hole, bent, in tune.
        auto twisted = [](float semis, float by) {
            return blow(1.0, [=](double t, harp::Harmonica::Control &c) {
                c.noteHz = hzOf(semis);
                c.hz = hzOf(semis + by * float(std::min(1.0, std::max(0.0, (t - 0.2) / 0.15))));
            });
        };
        const auto d = twisted(14.0f, -1.0f);
        QCOMPARE(d.hole[size_t(blockAt(0.8))], 4);
        QCOMPARE(d.action[size_t(blockAt(0.8))], int(harp::Draw));
        QVERIFY(std::fabs(centsDiff(peakHz(d.x, 0.55, 0.3, hzOf(13), 80.0), hzOf(13))) < 6.0);
        // 4 blow asked a quarter tone down: a blow reed on the low holes
        // barely moves (a fifth of a semitone at most).
        const auto bl = twisted(12.0f, -0.45f);
        QCOMPARE(bl.hole[size_t(blockAt(0.8))], 4);
        QCOMPARE(bl.action[size_t(blockAt(0.8))], int(harp::Blow));
        const double c = centsDiff(peakHz(bl.x, 0.55, 0.3, hzOf(12), 80.0), hzOf(12));
        qInfo("harp 4 blow asked -45 cents: %.1f cents", c);
        QVERIFY(c < -12.0 && c > -26.0);
    }

    void anOverblowIsThinnerAndAirier() {
        // 4 overblow (F5 on a D harp) against 4 draw: the draw reed sounding
        // open, mostly outside its slot: fewer upper harmonics and more air.
        const auto dr = note(14.0f), ob = note(15.0f);
        QCOMPARE(ob.action[size_t(blockAt(0.5))], int(harp::Overblow));
        QCOMPARE(ob.hole[size_t(blockAt(0.5))], 4);
        const double hd = hnrDb(dr.x, 0.3, hzOf(14)), ho = hnrDb(ob.x, 0.3, hzOf(15));
        auto upper = [](const Blown &b, float semis) {
            const auto h = harmonics(b.x, 0.3, 0.5, hzOf(semis), 6);
            double e = 0;
            for (int k = 2; k < 6; ++k)
                e += std::pow(10.0, (h[size_t(k)] - h[0]) / 10.0);
            return 10.0 * std::log10(e);
        };
        qInfo("harp: 4 draw HNR %.1f dB upper %.1f dB; 4 overblow HNR %.1f dB upper %.1f dB", hd, upper(dr, 14), ho,
              upper(ob, 15));
        QVERIFY(ho < hd - 2.0);
        QVERIFY(upper(ob, 15) < upper(dr, 14) - 3.0);
    }

    void theHandsMakeTheWah() {
        // Cupped shut, a muffled harp; opened, the full tone; between, the
        // brightness follows the hands.
        // (Measured as the power over 2 kHz: shut, what is left up there is
        // the cup's leak and the breath, which would mislead a centroid or a
        // share of a total that the cup has made small.)
        double last = 0;
        for (float y : {0.0f, 0.35f, 0.7f, 1.0f}) {
            const auto b = note(7.0f, 0.6f, y);
            const double r = rmsOf(b.x, 0.4, 0.57);
            const double c = bandShare(b.x, 0.4, 2000, 12000) * r * r;
            qInfo("harp hands %.2f: power over 2 kHz %.2f dB", double(y), 10.0 * std::log10(c + 1e-30));
            QVERIFY(c > last * 0.8); // (never falling by more than a dB as they open)
            last = c;
        }
        const auto shut = note(7.0f, 0.6f, 0.0f), open = note(7.0f, 0.6f, 1.0f);
        const double rs = rmsOf(shut.x, 0.4, 0.57), ro = rmsOf(open.x, 0.4, 0.57);
        QVERIFY(bandShare(shut.x, 0.4, 2000, 12000) * rs * rs < 0.1 * bandShare(open.x, 0.4, 2000, 12000) * ro * ro);
    }

    void aHeldNoteGrowsAThroatVibrato() {
        // The breath pulsed at about 5.6 Hz from a third of a second on: the
        // level swings, little at first, deeply later.
        const auto b = note(7.0f, 0.6f, 0.9f, 2.0);
        auto swing = [&](double from, double to) {
            double lo = 1e9, hi = 0;
            for (double t = from; t + 0.02 <= to; t += 0.01) {
                const double r = rmsOf(b.x, t, t + 0.02);
                lo = std::min(lo, r);
                hi = std::max(hi, r);
            }
            return db(hi) - db(lo);
        };
        const double early = swing(0.08, 0.3), late = swing(1.2, 1.9);
        qInfo("harp throat vibrato: level swing %.2f dB early, %.2f dB late", early, late);
        QVERIFY(early < 1.0 && late > 1.8);
    }

    void aFlatterFingerOpensTheNeighbouringHoles() {
        // Tongue blocking lifted: 2 draw with 1 and 3 draw beside it.
        const auto one = note(7.0f, 0.6f, 0.9f, 1.0, 1e9, 0.0f), chord = note(7.0f, 0.6f, 0.9f, 1.0, 1e9, 1.0f);
        const double e1 = levelAt(one.x, 0.4, 0.4, hzOf(2)), e1c = levelAt(chord.x, 0.4, 0.4, hzOf(2));
        const double e3 = levelAt(one.x, 0.4, 0.4, hzOf(11)), e3c = levelAt(chord.x, 0.4, 0.4, hzOf(11));
        qInfo("harp tongue block: 1 draw %.1f -> %.1f dB, 3 draw %.1f -> %.1f dB", e1, e1c, e3, e3c);
        QVERIFY(e1c > e1 + 20.0 && e3c > e3 + 20.0);
    }

    void attacksBreathTurnsAndReleasesAreClean() {
        // A run alternating blow and draw on holes 4 and 5, legato and
        // articulated: no step in the waveform far over the note's own, the
        // breath turning through nothing, and the release dies to silence.
        harp::Harmonica h;
        h.init(kRate, 9);
        const float seq[] = {12, 14, 16, 17, 16, 14, 12, 11, 9, 7};
        const auto b = blow(3.0, [&](double t, harp::Harmonica::Control &c) {
            const int k = std::min(int(t / 0.22), 9);
            c.hz = c.noteHz = hzOf(seq[k]);
            c.gate = t < 2.3;
            c.press = 0.7f;
        }, &(h));
        double worst = 0;
        for (double t = 0.05; t < 2.25; t += 0.22) {
            const double step = worstStep(b.x, t, t + 0.22), r = rmsOf(b.x, t + 0.05, t + 0.2);
            worst = std::max(worst, step / std::max(r, 1e-6));
        }
        qInfo("harp run: worst step over the note's rms %.2f", worst);
        QVERIFY(worst < 2.5);
        QVERIFY(rmsOf(b.x, 2.7, 3.0) < 1e-4);
        QVERIFY(!h.active());
        // Denormals: what is left is zero, or a normal float.
        for (size_t i = size_t(2.8 * kRate); i < b.x.size(); ++i)
            QVERIFY(b.x[i] == 0.0f || std::fabs(b.x[i]) > std::numeric_limits<float>::min());
        // A fresh note from silence starts from nothing: no click in its first samples.
        const auto one = note(7.0f, 1.0f);
        // (Its first two milliseconds are the breath's puff, under a fifth of the note.)
        qInfo("harp onset: first 2 ms %.4f, held %.4f", rmsOf(one.x, 0.0, 0.002), rmsOf(one.x, 0.3, 0.6));
        QVERIFY(rmsOf(one.x, 0.0, 0.002) < 0.2 * rmsOf(one.x, 0.3, 0.6));
        QVERIFY(worstStep(one.x, 0.0, 0.05) < 2.5 * rmsOf(one.x, 0.3, 0.6));
    }

    void nonsenseControlsStaySafe() {
        harp::Harmonica h;
        h.init(kRate, 3);
        const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
        const auto b = blow(1.0, [&](double t, harp::Harmonica::Control &c) {
            const int k = int(t * 10) % 4;
            c.hz = k == 0 ? nan : k == 1 ? inf : k == 2 ? -5.0f : 1e7f;
            c.noteHz = k == 3 ? nan : 440.0f;
            c.press = k == 1 ? nan : 2.0f;
            c.hands = k == 2 ? -inf : 0.5f;
            c.fat = nan;
            c.harpBase = k == 0 ? nan : 62.0f;
        }, &h);
        for (float v : b.x)
            QVERIFY(std::isfinite(v) && std::fabs(v) < 2.0f);
    }

    void theLeadPlaysABluesHarpInSecondPosition() {
        QVERIFY(kHarpLead >= 0);
        QVERIFY(lead::kSounds >= kOldLeadSounds + 2);
        QCOMPARE(QString::fromUtf8(lead::sound(kHarpLead).name), QStringLiteral("Blues harp"));
        QCOMPARE(QString::fromUtf8(lead::sound(kHarpLead).style), QStringLiteral("blues"));
        // The sounds a song saved before stay at their indices.
        for (int i = 0; i < kOldLeadSounds; ++i)
            QCOMPARE(QString::fromUtf8(lead::sound(i).name), QString::fromUtf8(kOldLeadNames[i]));
        QVERIFY(kHarpLead >= kOldLeadSounds);
        // In A, the neck's root is 2 draw on a D harp: A4.
        const auto t = testkit::play(onLeadSound(kHarpLead, fmt("down 0.4 1 %.4f 0.9 p=0.55\nup 1.6 1\nend 1.9\n", cellX(0))));
        QVERIFY(t.error.empty() && t.finite());
        const auto m = monoOf(t);
        QVERIFY(std::fabs(centsDiff(peakHz(m, 0.7, 0.5, 440.0, 60.0), 440.0)) < 6.0);
        // Beside its neighbours on the page: within a few dB of the Trumpet
        // at a mezzo forte, a forte louder, clear of the limiter.
        const int tpt = leadIndexOf(lead::Sound::Brass);
        const std::string mf = fmt("down 0.4 1 %.4f 0.6 p=0.55\nup 1.6 1\nend 1.9\n", cellX(7));
        const std::string ff = fmt("down 0.4 1 %.4f 0.95 p=0.95\nup 1.6 1\nend 1.9\n", cellX(7));
        const auto hMf = testkit::play(onLeadSound(kHarpLead, mf)), hFf = testkit::play(onLeadSound(kHarpLead, ff));
        const auto tMf = testkit::play(onLeadSound(tpt, mf));
        const double a = db(hMf.rms(0.7, 1.5)), b = db(hFf.rms(0.7, 1.5)), c = db(tMf.rms(0.7, 1.5));
        qInfo("Lead Blues harp: mf %.1f dBFS, ff %.1f dBFS (peak %.2f), Trumpet mf %.1f dBFS", a, b, hFf.peak(), c);
        QVERIFY(std::fabs(a - c) < 4.0);
        QVERIFY(b > a + 2.0);
        QVERIFY(hFf.peak() < 0.9);
        QVERIFY(std::fabs(dcOf(monoOf(hFf), 0.6, 1.5)) < 0.002);
        // Saved by name, and back.
        const std::string song = onLeadSound(kHarpLead, fmt("down 0.4 1 %.4f 0.6 p=0.6\nup 0.9 1\nend 1.0\n", cellX(3)));
        testkit::reopen(song, 0.4, [](Session &before, Session &opened, const QJsonObject &doc) {
            QVERIFY2(opened.pageStatus().contains(QStringLiteral("Blues harp")), qPrintable(opened.pageStatus()));
            QCOMPARE(opened.pageStatus(), before.pageStatus());
            QVERIFY(songJson(doc).contains("\"Blues harp\""));
        });
    }

    void itCostsLittle() {
        TENFOLD_TIMED();
        // One voice blowing a bent note with the neighbouring holes open (its
        // dearest case), timed against the clock.
        harp::Harmonica h;
        h.init(kRate, 5);
        float l[kBlock], r[kBlock];
        const int blocks = int(4.0 * kRate) / kBlock;
        using clock = std::chrono::steady_clock;
        const auto t0 = clock::now();
        for (int k = 0; k < blocks; ++k) {
            harp::Harmonica::Control c;
            c.harpBase = kBase;
            c.noteHz = hzOf(10);
            c.hz = hzOf(10.0f + 0.3f * std::sin(float(k) * 0.01f));
            c.press = 0.8f;
            c.fat = 1.0f;
            c.gate = true;
            h.render(l, r, kBlock, c, 1.0f);
        }
        const double s = std::chrono::duration<double>(clock::now() - t0).count();
        const double pct = 100.0 * s / 4.0;
        qInfo("Blues harp: %.3f %% of one core per voice", pct);
        QVERIFY(pct < 2.0);
    }
};

TESTKIT_REGISTER(HarmonicaTests)

#include "harmonica_tests.moc"
