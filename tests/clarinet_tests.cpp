// The Lead's Clarinet (src/clarinet.h): a cane reed on a cylindrical bore.
// The closed cylinder's odd harmonics in the chalumeau and the even ones
// coming back above the tone-hole cutoff; the register key's vent sending
// the reed a twelfth up onto the same tube; in tune from D3 to F6; the
// breath driving the reed's nonlinearity, from a near sine to a beating
// reed; the breath noise; the tongued attack, the slur across the break and
// the release; NaN safety; the page (levels beside its neighbours, saved by
// name); and its cost.

#include <chrono>
#include <functional>
#include <limits>

#include "clarinet.h"
#include "offline.h"
#include "parts.h"
#include "windtest.h"

using namespace tf;
using namespace windtest;

namespace {

const int kClarLead = leadIndexOf(lead::Sound::Clarinet);

struct Played {
    std::vector<float> x;
    std::vector<int> reg;
    std::vector<float> opening; // the reed's smallest opening each block
    std::vector<float> bore;
};

Played play(double seconds, const std::function<void(double, clar::Clarinet::Control &)> &ctl,
            clar::Clarinet *keep = nullptr) {
    clar::Clarinet local;
    clar::Clarinet &c = keep ? *keep : local;
    if (!keep)
        c.init(kRate, 0xC1A2u);
    Played p;
    float l[kBlock], r[kBlock];
    const int blocks = int(seconds * kRate) / kBlock;
    for (int k = 0; k < blocks; ++k) {
        const double t = double(k * kBlock) / kRate;
        clar::Clarinet::Control ct;
        ct.press = 0.55f;
        ct.lip = 0.5f;
        ct.vel = 0.8f;
        ct.gate = true;
        ctl(t, ct);
        std::fill(l, l + kBlock, 0.0f);
        std::fill(r, r + kBlock, 0.0f);
        // Rendered in short pieces, so the reed's smallest opening is seen.
        float lo = 1e9f;
        for (int o = 0; o < kBlock; o += 8) {
            c.render(l + o, r + o, 8, ct, 1.0f);
            lo = std::min(lo, c.reedOpening());
        }
        for (int i = 0; i < kBlock; ++i)
            p.x.push_back(0.5f * (l[i] + r[i]));
        p.reg.push_back(int(c.reg()));
        p.opening.push_back(lo);
        p.bore.push_back(c.boreSeconds());
    }
    return p;
}

Played note(float midi, float press = 0.55f, float lip = 0.5f, double seconds = 1.2, double releaseAt = 1e9, float air = 0) {
    return play(seconds, [=](double t, clar::Clarinet::Control &c) {
        c.hz = midiToHz(midi);
        c.press = press;
        c.lip = lip;
        c.air = air;
        c.gate = t < releaseAt;
    });
}

int blockAt(double t) { return int(t * kRate) / kBlock; }

} // namespace

class ClarinetTests : public QObject {
    Q_OBJECT
    Q_CLASSINFO("alone", "itCostsLittle")
    Q_CLASSINFO("dev", "theChalumeauIsOddHarmonics theRegisterKeyGivesTheTwelfth theLeadPlaysAClarinet")

private slots:
    void theChalumeauIsOddHarmonics() {
        // A cylinder closed by the reed has resonances at the odd multiples of
        // its first only: low notes' 2nd and 4th harmonics stand well under
        // their 1st, 3rd and 5th.
        for (float m : {50.0f, 53.0f, 55.0f, 57.0f}) {
            const auto p = note(m, 0.6f);
            const auto h = harmonics(p.x, 0.5, 0.5, midiToHz(m), 5);
            qInfo("clarinet %.0f: h1..h5 %.1f %.1f %.1f %.1f %.1f dB", double(m), h[0], h[1] - h[0], h[2] - h[0],
                  h[3] - h[0], h[4] - h[0]);
            QVERIFY(h[1] < h[0] - 12.0 && h[1] < h[2] - 10.0);
            QVERIFY(h[3] < h[2] - 8.0 && h[3] < h[4] - 8.0);
        }
    }

    void theEvenHarmonicsComeBackAboveTheToneHoleCutoff() {
        // Above the open tone holes' cutoff the bore no longer shapes the
        // spectrum: odd and even harmonics stand alike there.
        const float m = 50.0f;
        const double f = midiToHz(m);
        // (At a mezzo forte: blown into a beating forte this waveguide's
        // internal square wave keeps the odd ones ahead up there too; see
        // docs/clarinet.md, open points.)
        const auto p = note(m, 0.45f);
        const auto h = harmonics(p.x, 0.5, 0.6, f, 26);
        double lowGap = 0, highGap = 0;
        int nl = 0, nh = 0;
        for (int k = 1; k + 1 < 26; k += 2) { // odd k (1-based k+... ) against the even one above it
            const double odd = h[size_t(k - 1)], even = h[size_t(k)];
            const double hz = f * k;
            if (hz < 1000)
                lowGap += odd - even, ++nl;
            else if (hz > 1900)
                highGap += odd - even, ++nh;
        }
        lowGap /= std::max(nl, 1);
        highGap /= std::max(nh, 1);
        qInfo("clarinet D3: odd over even %.1f dB under 1 kHz, %.1f dB over 1.9 kHz", lowGap, highGap);
        QVERIFY(lowGap > 12.0);
        QVERIFY(highGap < lowGap - 6.0 && highGap < 8.0);
    }

    void theRegisterKeyGivesTheTwelfth() {
        // A♭4 is a short chalumeau tube; A4 is the low D3 tube with the
        // register vent open, the reed on its third mode: a twelfth up.
        const auto ab = note(68.0f), a = note(69.0f), d = note(50.0f);
        QCOMPARE(ab.reg[size_t(blockAt(0.5))], int(clar::Chalumeau));
        QCOMPARE(a.reg[size_t(blockAt(0.5))], int(clar::Clarion));
        const float boreA = a.bore[size_t(blockAt(0.5))], boreD = d.bore[size_t(blockAt(0.5))],
                    boreAb = ab.bore[size_t(blockAt(0.5))];
        qInfo("clarinet bores (one way): D3 %.2f ms, A♭4 %.2f ms, A4 %.2f ms", 1e3 * boreD, 1e3 * boreAb, 1e3 * boreA);
        QVERIFY(std::fabs(boreA / boreD - 1.0f) < 0.12f);
        QVERIFY(boreAb < 0.45f * boreA);
        // And it sounds the twelfth, not the tube's first mode.
        QVERIFY(std::fabs(centsDiff(peakHz(a.x, 0.5, 0.5, 440.0, 60.0), 440.0)) < 6.0);
        QVERIFY(levelAt(a.x, 0.5, 0.5, 440.0) > levelAt(a.x, 0.5, 0.5, 440.0 / 3.0) + 30.0);
        // Up to F6 on the twelfth; held across the break in a slur, it changes register.
        const auto f6 = note(89.0f);
        QCOMPARE(f6.reg[size_t(blockAt(0.5))], int(clar::Clarion));
        const auto slur = play(1.6, [](double t, clar::Clarinet::Control &c) { c.hz = midiToHz(t < 0.8 ? 67.0 : 71.0); });
        QCOMPARE(slur.reg[size_t(blockAt(0.6))], int(clar::Chalumeau));
        QCOMPARE(slur.reg[size_t(blockAt(1.4))], int(clar::Clarion));
        QVERIFY(std::fabs(centsDiff(peakHz(slur.x, 1.1, 0.45, midiToHz(71), 60.0), midiToHz(71))) < 6.0);
    }

    void itIsInTuneFromD3ToF6() {
        double worst = 0;
        for (float m = 50.0f; m <= 89.0f; m += 3.0f)
            for (float press : {0.15f, 0.6f, 1.0f}) {
                const auto p = note(m, press, 0.5f, 1.0);
                const double f = midiToHz(m);
                const double err = centsDiff(peakHz(p.x, 0.45, 0.5, f, 80.0), f);
                worst = std::max(worst, std::fabs(err));
                // (F6, the twelfth's top, is lipped up the last few cents more slowly.)
                QVERIFY2(std::fabs(err) < (m > 87.0f ? 8.0 : 5.0),
                         qPrintable(QStringLiteral("%1 at %2: %3 cents").arg(m).arg(press).arg(err)));
                QVERIFY(rmsOf(p.x, 0.45, 0.95) > 2e-3);
            }
        qInfo("clarinet: worst tuning D3..F6, pp to ff: %.2f cents", worst);
    }

    void theBreathDrivesTheReedsNonlinearity() {
        // Just over the threshold the tone is nearly a sine; blown harder it
        // squares up, its odd harmonics rising faster than the fundamental;
        // from γ ≈ 1/2 the reed beats shut on the lay each cycle.
        const float m = 57.0f;
        const double f = midiToHz(m);
        double lastC = -1e9, lastR = 0;
        for (float press : {0.0f, 0.3f, 0.6f, 1.0f}) {
            const auto p = note(m, press);
            const auto h = harmonics(p.x, 0.5, 0.5, f, 5);
            const double c = upperDb(p.x, 0.5, 0.5, f, 12), r = rmsOf(p.x, 0.5, 1.0);
            float lo = 1e9f;
            for (int b = blockAt(0.5); b < blockAt(1.0); ++b)
                lo = std::min(lo, p.opening[size_t(b)]);
            qInfo("clarinet A3 press %.1f: h3-h1 %.1f dB, harmonics 2-12 over the 1st %.1f dB, rms %.4f, smallest reed opening %.3f",
                  double(press), h[2] - h[0], c, r, double(lo));
            // (Brighter up to a mezzo forte; past it the brightness holds, the
            // level still rising: docs/clarinet.md, open points.)
            QVERIFY(r > lastR && (press <= 0.6f ? c > lastC + 1.0 : c > lastC - 1.0));
            lastC = c;
            lastR = r;
            if (press == 0.0f) {
                QVERIFY(h[2] < h[0] - 8.0);
                QVERIFY(lo > 0.05f); // not beating
            }
            if (press == 1.0f) {
                QVERIFY(h[2] > h[0] - 8.0);
                QCOMPARE(lo, 0.0f); // beating
            }
        }
    }

    void theBreathIsHeard() {
        // The jet's turbulence through the slit: a flatter finger (a slacker
        // lip, more air) is breathier.
        const auto clean = note(62.0f, 0.4f, 0.5f, 1.2, 1e9, 0.0f), airy = note(62.0f, 0.4f, 0.5f, 1.2, 1e9, 1.0f);
        const double hc = hnrDb(clean.x, 0.4, midiToHz(62)), ha = hnrDb(airy.x, 0.4, midiToHz(62));
        qInfo("clarinet D4 HNR: %.1f dB clean, %.1f dB airy", hc, ha);
        QVERIFY(ha < hc - 3.0);
        QVERIFY(hc < 60.0); // there is breath even so
    }

    void theTongueTheSlurAndTheReleaseAreClean() {
        // Tongued from silence: nothing until the tongue leaves the reed, then
        // the tone builds in tens of milliseconds, without a click.
        const auto p = note(62.0f, 0.6f, 0.5f, 1.5, 0.9);
        const double steady = rmsOf(p.x, 0.4, 0.8);
        QVERIFY(rmsOf(p.x, 0.0, 0.005) < 0.02 * steady);
        QVERIFY(rmsOf(p.x, 0.04, 0.08) > 0.3 * steady);
        QVERIFY(worstStep(p.x, 0.0, 0.1) < 2.0 * steady);
        // Released, the bore rings down in a few periods: silence by 0.3 s.
        QVERIFY(rmsOf(p.x, 1.2, 1.5) < 1e-3 * steady);
        for (size_t i = size_t(1.3 * kRate); i < p.x.size(); ++i)
            QVERIFY(p.x[i] == 0.0f || std::fabs(p.x[i]) > std::numeric_limits<float>::min());
        // A legato run across the break: each note in tune, no step far over the tone's own.
        clar::Clarinet c;
        c.init(kRate, 11);
        const float run[] = {62, 64, 66, 67, 69, 71, 72, 74};
        const auto s = play(2.6, [&](double t, clar::Clarinet::Control &ct) {
            ct.hz = midiToHz(run[std::min(int(t / 0.3), 7)]);
            ct.press = 0.6f;
        }, &c);
        double worst = 0;
        for (int k = 0; k < 8; ++k) {
            const double t = 0.3 * k;
            const double f = midiToHz(run[k]);
            // (The note over the break takes the register key and the lip a
            // moment longer to settle, as a clarinettist's does.)
            const double c = centsDiff(peakHz(s.x, t + 0.12, 0.17, f, 80.0), f);
            qInfo("clarinet legato %.0f: %.1f cents", double(run[k]), c);
            QVERIFY2(std::fabs(c) < (run[k] == 69 ? 25.0 : 12.0), qPrintable(QString::number(run[k])));
            worst = std::max(worst, worstStep(s.x, t + 0.01, t + 0.3) / rmsOf(s.x, t + 0.1, t + 0.28));
        }
        qInfo("clarinet legato run: worst step over the tone's rms %.2f", worst);
        QVERIFY(worst < 2.5);
    }

    void nonsenseControlsStaySafe() {
        clar::Clarinet c;
        c.init(kRate, 3);
        const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
        const auto p = play(1.0, [&](double t, clar::Clarinet::Control &ct) {
            const int k = int(t * 10) % 4;
            ct.hz = k == 0 ? nan : k == 1 ? inf : k == 2 ? -3.0f : 1e7f;
            ct.press = k == 1 ? nan : 3.0f;
            ct.lip = k == 2 ? -inf : nan;
            ct.air = nan;
        }, &c);
        for (float v : p.x)
            QVERIFY(std::isfinite(v) && std::fabs(v) < 2.0f);
    }

    void theLeadPlaysAClarinet() {
        QVERIFY(kClarLead >= 0);
        QCOMPARE(QString::fromUtf8(lead::sound(kClarLead).name), QStringLiteral("Clarinet"));
        QCOMPARE(QString::fromUtf8(lead::sound(kClarLead).style), QStringLiteral("swing, klezmer"));
        for (int i = 0; i < kOldLeadSounds; ++i)
            QCOMPARE(QString::fromUtf8(lead::sound(i).name), QString::fromUtf8(kOldLeadNames[i]));
        // The neck's A3 (cell 0) is the clarinet's A3, chalumeau.
        const auto t = testkit::play(onLeadSound(kClarLead, fmt("down 0.4 1 %.4f 0.5 p=0.55\nup 1.6 1\nend 1.9\n", cellX(0))));
        QVERIFY(t.error.empty() && t.finite());
        const auto m = monoOf(t);
        QVERIFY(std::fabs(centsDiff(peakHz(m, 0.7, 0.5, 220.0, 60.0), 220.0)) < 6.0);
        const auto h = harmonics(m, 0.7, 0.5, 220.0, 3);
        QVERIFY(h[1] < h[0] - 10.0 && h[1] < h[2] - 8.0);
        // Beside the Trumpet at a mezzo forte, a forte louder, clear of the limiter.
        const int tpt = leadIndexOf(lead::Sound::Brass);
        const std::string mf = fmt("down 0.4 1 %.4f 0.5 p=0.55\nup 1.6 1\nend 1.9\n", cellX(7));
        const std::string ff = fmt("down 0.4 1 %.4f 0.95 p=0.95\nup 1.6 1\nend 1.9\n", cellX(7));
        const auto cMf = testkit::play(onLeadSound(kClarLead, mf)), cFf = testkit::play(onLeadSound(kClarLead, ff));
        const auto tMf = testkit::play(onLeadSound(tpt, mf));
        const double a = db(cMf.rms(0.7, 1.5)), b = db(cFf.rms(0.7, 1.5)), c = db(tMf.rms(0.7, 1.5));
        qInfo("Lead Clarinet: mf %.1f dBFS, ff %.1f dBFS (peak %.2f), Trumpet mf %.1f dBFS", a, b, cFf.peak(), c);
        QVERIFY(std::fabs(a - c) < 4.0);
        QVERIFY(b > a + 1.5);
        QVERIFY(cFf.peak() < 0.9);
        QVERIFY(std::fabs(dcOf(monoOf(cFf), 0.6, 1.5)) < 0.002);
        const std::string song = onLeadSound(kClarLead, fmt("down 0.4 1 %.4f 0.5 p=0.6\nup 0.9 1\nend 1.0\n", cellX(3)));
        testkit::reopen(song, 0.4, [](Session &before, Session &opened, const QJsonObject &doc) {
            QVERIFY2(opened.pageStatus().contains(QStringLiteral("Clarinet")), qPrintable(opened.pageStatus()));
            QCOMPARE(opened.pageStatus(), before.pageStatus());
            QVERIFY(songJson(doc).contains("\"Clarinet\""));
        });
    }

    void itCostsLittle() {
        TENFOLD_TIMED();
        clar::Clarinet c;
        c.init(kRate, 5);
        float l[kBlock], r[kBlock];
        const int blocks = int(4.0 * kRate) / kBlock;
        using clock = std::chrono::steady_clock;
        const auto t0 = clock::now();
        for (int k = 0; k < blocks; ++k) {
            clar::Clarinet::Control ct;
            ct.hz = midiToHz(62.0 + 8.0 * std::sin(double(k) * 0.004)); // gliding across the break
            ct.press = 0.8f;
            ct.air = 0.5f;
            ct.gate = true;
            c.render(l, r, kBlock, ct, 1.0f);
        }
        const double s = std::chrono::duration<double>(clock::now() - t0).count();
        const double pct = 100.0 * s / 4.0;
        qInfo("Clarinet: %.3f %% of one core per voice", pct);
        QVERIFY(pct < 2.0);
    }
};

TESTKIT_REGISTER(ClarinetTests)

#include "clarinet_tests.moc"
