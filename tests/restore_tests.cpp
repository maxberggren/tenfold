// The restorer (restore.h): which files it takes for songs that went
// through a lossy codec; a file that isn't the model; and, when the
// weights are on this machine, the network against numbers PyTorch's
// Apollo gave for the same sound, a song restored in blocks against in one
// piece, a sound cut off at 16 kHz given its top back, and calling it off.
//
// The compact file the packages carry (extras/apollo.tfq, 12.6 MB) was
// measured against the published weights on eight test clips: the same
// distance from their lossless originals to 0.01 dB (shrink notes in
// extras/apollo-bits.txt).
//
// That the network itself is Apollo's was checked stage by stage against
// PyTorch when it was written: on sound with something in every band,
// every layer within 3e-6 of PyTorch's (relative RMS) and the output at
// 121 dB SNR. (On an MP3's empty top bands the two differ at 45 dB: there
// both transforms hand the network only their own rounding.)

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <atomic>
#include <chrono>
#include <cmath>
#include <complex>
#include <vector>

#include "restore.h"
#include "stems.h"
#include "testkit.h"

using namespace tf;

namespace {

// How close the bundled compact file's output stays to the published
// weights' (dB SNR): 43.4 measured, with some room.
constexpr double kBundledSnr = 40;

// The published weights, when this machine has them.
QString published() {
    for (const QString &p :
         {QStringLiteral(TENFOLD_SRC "/../build/apollo.bin"),
          QDir::homePath() + QStringLiteral("/.cache/huggingface/hub/models--JusperLee--Apollo/snapshots/"
                                            "c68bd80fdd9c0d93d2f4a833cb154624f660a561/pytorch_model.bin")})
        if (QFile::exists(p))
            return p;
    return {};
}

// Where the weights may be: as the app looks for them, plus the build's.
QString weights() {
    QStringList paths = {qEnvironmentVariable("TENFOLD_RESTORE_MODEL"),
                         QStringLiteral(TENFOLD_SRC "/../build/apollo.tfq"),
                         QStringLiteral(TENFOLD_SRC "/../build/apollo.bin"),
                         QDir::homePath() + QStringLiteral("/.cache/huggingface/hub/models--JusperLee--Apollo/"
                                                           "snapshots/c68bd80fdd9c0d93d2f4a833cb154624f660a561/"
                                                           "pytorch_model.bin")};
    for (const QString &p : paths)
        if (!p.isEmpty() && QFile::exists(p))
            return p;
    return {};
}

// The noise the PyTorch reference was made with: a 32-bit LCG.
std::vector<double> lcgNoise(size_t n, uint32_t seed) {
    std::vector<double> out(n);
    uint32_t s = seed;
    for (size_t i = 0; i < n; ++i) {
        s = s * 1664525u + 1013904223u;
        out[i] = double(s >> 8) / double(1 << 24) * 2.0 - 1.0;
    }
    return out;
}

// Two tones and white noise to Nyquist: no band of it is near silence.
std::vector<float> everything(size_t n) {
    const auto noise = lcgNoise(n, 12345);
    std::vector<float> x(n);
    for (size_t i = 0; i < n; ++i) {
        const double t = double(i) / restore::kRate;
        x[i] = float(0.3 * std::sin(2 * M_PI * 440 * t) + 0.2 * std::sin(2 * M_PI * 5000.5 * t) + 0.05 * noise[i]);
    }
    return x;
}

// The share of x's amplitude (as RMS) above `from` Hz, in 8192 Hann-
// windowed samples from its middle, by a plain DFT.
double shareAbove(const std::vector<float> &x, int rate, double from) {
    constexpr size_t N = 8192;
    const size_t at = (x.size() - N) / 2;
    std::vector<double> w(N);
    for (size_t i = 0; i < N; ++i)
        w[i] = x[at + i] * (0.5 - 0.5 * std::cos(2 * M_PI * double(i) / N));
    double above = 0, all = 0;
    for (size_t k = 1; k < N / 2; ++k) {
        const std::complex<double> step = std::polar(1.0, -2 * M_PI * double(k) / N);
        std::complex<double> turn = 1, s = 0;
        for (size_t i = 0; i < N; ++i, turn *= step)
            s += w[i] * turn;
        all += std::norm(s);
        if (double(k) * rate / N > from)
            above += std::norm(s);
    }
    return std::sqrt(above / all);
}

} // namespace

class RestoreTests : public QObject {
    Q_OBJECT
    // Restoring takes every fast core, which the tests that time the
    // studio would feel: these run on their own, after the rest.
    Q_CLASSINFO("alone", "theNetworkIsApollos theBundledCompactFileRestoresAsThePublishedOne "
                         "theCompactFileKeepsEachWeightWithinHalfItsStep aSongRestoredInBlocksIsTheSameAsInOnePiece "
                         "aSoundCutOffAt16kHzGetsItsTopBack restoringStopsWhenCalledOff aPartRestoredApartIsWhatTheWholeSongHasThere")
    // The tests bin/test runs while developing; the rest run with --full.
    Q_CLASSINFO("dev", "lossyFilesAreKnownByTheirEnding aFileThatIsNotTheModelIsSaidToBe")
private slots:
    void lossyFilesAreKnownByTheirEnding() {
        for (const char *name : {"song.mp3", "/a/b/Song.MP3", "x.m4a", "clip.webm", "voice.opus", "y.ogg", "v.mp4"})
            QVERIFY2(restore::lossyName(name), name);
        for (const char *name : {"take.wav", "album.flac", "a.aiff", "noext", "dir.mp3/file", "x.mp3.wav"})
            QVERIFY2(!restore::lossyName(name), name);
    }

    void aFileThatIsNotTheModelIsSaidToBe() {
        std::string why;
        QVERIFY(!restore::load("/no/such/apollo.bin", &why));
        QVERIFY2(QString::fromStdString(why).contains(QStringLiteral("isn't there")), why.c_str());
        QTemporaryDir dir;
        // Not a zip; a zip with no pickle in it; the stem model's kind of file.
        const QByteArray bodies[] = {QByteArray(1000, 'x'),
                                     QByteArray("PK\x05\x06", 4) + QByteArray(18, '\0'),
                                     QByteArray("\x10\x00\x00\x00\x00\x00\x00\x00{\"a\":{}}      ", 24)};
        for (const QByteArray &body : bodies) {
            QFile f(dir.filePath(QStringLiteral("apollo.bin")));
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write(body);
            f.close();
            why.clear();
            QVERIFY(!restore::load(f.fileName().toStdString(), &why));
            QVERIFY2(QString::fromStdString(why).contains(QStringLiteral("damaged")), why.c_str());
        }
    }

    void theNetworkIsApollos() {
        const QString path = published();
        if (path.isEmpty())
            QSKIP("no published apollo.bin here (bin/model --remake fetches it)");
        std::string why;
        const auto model = restore::load(path.toStdString(), &why);
        QVERIFY2(model, why.c_str());
        // One second through the network in one piece; PyTorch's Apollo
        // (JusperLee/Apollo at c68bd80) gave these for the same sound.
        const std::vector<float> x = everything(restore::kRate);
        std::vector<float> y(x.size());
        restore::whole(*model, x.data(), x.size(), y.data());
        double s = 0;
        for (float v : y)
            s += double(v) * v;
        const double rms = std::sqrt(s / double(y.size()));
        qInfo("RMS %.7f (PyTorch 0.2997876)", rms);
        QVERIFY(std::fabs(rms - 0.2997876) < 3e-5);
        const std::pair<int, double> at[] = {{1000, 0.0635954}, {12345, 0.1931628}, {30000, 0.1914947}, {44099, 0.0051441}};
        for (const auto &[i, want] : at)
            QVERIFY2(std::fabs(y[size_t(i)] - want) < 3e-5,
                     qPrintable(QStringLiteral("y[%1] = %2, PyTorch %3").arg(i).arg(y[size_t(i)], 0, 'f', 7).arg(want, 0, 'f', 7)));
    }

    void theCompactFileKeepsEachWeightWithinHalfItsStep() {
        // Every convolution compacted at 6 bits but the first layer's: each
        // weight comes back within half a step (1/128 of its channel's RMS)
        // of the published one, the rest exactly, and a file cut short is
        // damaged.
        const QString from = published();
        if (from.isEmpty())
            QSKIP("no published apollo.bin here (bin/model --remake fetches it)");
        QTemporaryDir dir;
        const std::string to = (dir.path() + QStringLiteral("/m.tfq")).toStdString();
        std::string why;
        auto first = [](const std::string &name) { return name.rfind("net.0.", 0) == 0; };
        QVERIFY2(restore::compact(from.toStdString(), to, [&](const std::string &name) { return first(name) ? 0.0 : 6.0; },
                                  &why),
                 why.c_str());
        qInfo("compact at 6 bits: %.1f MB", double(QFileInfo(QString::fromStdString(to)).size()) / 1e6);
        const auto a = restore::load(from.toStdString(), &why), b = restore::load(to, &why);
        QVERIFY2(a && b, why.c_str());
        int exact = 0, kept = 0;
        restore::forEachWeight(*a, *b, [&](const std::string &name, const std::vector<int> &shape, const float *x,
                                           const float *y, size_t n) {
            if (shape.size() < 2 || n < 1024 || name.find("_freq") != std::string::npos || first(name)) {
                QVERIFY2(std::equal(x, x + n, y), name.c_str());
                ++exact;
                return;
            }
            ++kept;
            const size_t rows = size_t(shape[0]), inner = n / rows;
            for (size_t r = 0; r < rows; ++r) {
                double sq = 0;
                for (size_t i = 0; i < inner; ++i)
                    sq += double(x[r * inner + i]) * x[r * inner + i];
                const double step = std::sqrt(sq / double(inner)) / 64;
                for (size_t i = 0; i < inner; ++i)
                    QVERIFY2(std::fabs(double(x[r * inner + i]) - y[r * inner + i]) <= 0.5 * step * 1.0001 + 1e-12,
                             name.c_str());
            }
        });
        QCOMPARE(exact + kept, 654);
        QVERIFY(kept > 200);
        QFile f(QString::fromStdString(to));
        QVERIFY(f.open(QIODevice::ReadWrite));
        QVERIFY(f.resize(f.size() / 2));
        f.close();
        QVERIFY(!restore::load(to, &why));
        QVERIFY2(QString::fromStdString(why).contains(QStringLiteral("damaged")), why.c_str());
    }

    void theBundledCompactFileRestoresAsThePublishedOne() {
        // The file the packages carry (extras/apollo.tfq) against the
        // published weights, on a second of sound with something in every
        // band.
        const QString from = published();
        const QString bundled = QStringLiteral(TENFOLD_SRC "/../extras/apollo.tfq");
        if (from.isEmpty())
            QSKIP("no published apollo.bin here (bin/model --remake fetches it)");
        std::string why;
        const auto a = restore::load(from.toStdString(), &why), b = restore::load(bundled.toStdString(), &why);
        QVERIFY2(a && b, why.c_str());
        const std::vector<float> x = everything(restore::kRate);
        std::vector<float> ya(x.size()), yb(x.size());
        restore::whole(*a, x.data(), x.size(), ya.data());
        restore::whole(*b, x.data(), x.size(), yb.data());
        double err = 0, sig = 0;
        for (size_t i = 0; i < x.size(); ++i) {
            err += double(ya[i] - yb[i]) * (ya[i] - yb[i]);
            sig += double(ya[i]) * ya[i];
        }
        const double snr = 10 * std::log10(sig / err);
        qInfo("compact against published: %.1f dB", snr);
        QVERIFY(snr > kBundledSnr);
    }

    void aSongRestoredInBlocksIsTheSameAsInOnePiece() {
        const QString path = weights();
        if (path.isEmpty())
            QSKIP("no apollo.bin here");
        std::string why;
        const auto model = restore::load(path.toStdString(), &why);
        QVERIFY(model);
        // 1.5 s, the two channels different: in blocks of 37 frames (each
        // with its 56 of context either side) and in one block.
        const size_t n = size_t(1.5 * restore::kRate);
        std::vector<float> left = everything(n), right(n);
        for (size_t i = 0; i < n; ++i)
            right[i] = 0.7f * left[(i * 3) % n];
        const float *in[2] = {left.data(), right.data()};
        std::vector<float> small[2], one[2];
        restore::Options options;
        options.block = 37;
        QVERIFY2(restore::restore44(*model, in, n, small, options, &why), why.c_str());
        options.block = 100000;
        QVERIFY2(restore::restore44(*model, in, n, one, options, &why), why.c_str());
        for (int c = 0; c < 2; ++c) {
            QCOMPARE(small[c].size(), n);
            double err = 0, sig = 0;
            for (size_t i = 0; i < n; ++i) {
                QVERIFY(std::isfinite(small[c][i]));
                err += double(small[c][i] - one[c][i]) * (small[c][i] - one[c][i]);
                sig += double(one[c][i]) * one[c][i];
            }
            qInfo("channel %d: blocks against one piece at %.1f dB", c, 10 * std::log10(sig / std::max(err, 1e-30)));
            QVERIFY(err < sig * 1e-10); // 100 dB: the same, but for float rounding
        }
        // The two channels are each their own.
        double diff = 0;
        for (size_t i = 0; i < n; ++i)
            diff += std::fabs(one[0][i] - one[1][i]);
        QVERIFY(diff > 1.0);
    }

    void aPartRestoredApartIsWhatTheWholeSongHasThere() {
        const QString path = weights();
        if (path.isEmpty())
            QSKIP("no apollo.bin here");
        std::string why;
        const auto model = restore::load(path.toStdString(), &why);
        QVERIFY(model);
        for (const int rate : {48000, 44100}) {
            // 6 s of two tones and noise, a stretch of it loud enough that
            // what is drawn back goes past full scale.
            const size_t n = size_t(6 * rate);
            const auto noise = lcgNoise(2 * n, 777);
            std::vector<int16_t> mix(2 * n);
            for (size_t i = 0; i < n; ++i) {
                const double t = double(i) / rate, loud = t > 2.5 && t < 3.5 ? 3.0 : 1.0;
                for (int c = 0; c < 2; ++c) {
                    const double x = loud * (0.25 * std::sin(2 * M_PI * (c ? 330 : 440) * t) +
                                             0.05 * std::sin(2 * M_PI * 3000 * t) + 0.03 * noise[2 * i + size_t(c)]);
                    mix[2 * i + size_t(c)] = int16_t(std::lrint(std::clamp(x, -1.0, 32767.0 / 32768) * 32768));
                }
            }
            restore::Options options;
            std::vector<int16_t> whole;
            const auto t0 = std::chrono::steady_clock::now();
            QVERIFY2(restore::restore(*model, mix.data(), n, rate, whole, options, &why), why.c_str());
            qInfo("%d Hz: the whole 6 s restored in %.2f s", rate,
                  std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
            QCOMPARE(whole.size(), mix.size());
            int peak = 0;
            for (int16_t v : whole)
                peak = std::max(peak, std::abs(int(v)));
            // The song's start, a stretch in the middle (two parts side by
            // side, the loud one among them), its very end, and a sliver.
            const size_t parts[][2] = {{0, size_t(0.3 * rate)},
                                       {size_t(2.2 * rate) + 17, size_t(2.9 * rate)},
                                       {size_t(2.9 * rate), size_t(3.4 * rate) + 5},
                                       {n - size_t(0.4 * rate) - 3, n},
                                       {size_t(4.1 * rate), size_t(4.1 * rate) + 9}};
            int worst = 0;
            for (const auto &p : parts) {
                std::vector<int16_t> part;
                const auto t0 = std::chrono::steady_clock::now();
                QVERIFY2(restore::restorePart(*model, mix.data(), n, rate, p[0], p[1], part, options, &why), why.c_str());
                qInfo("%d Hz: %.2f s of it restored in %.2f s", rate, double(p[1] - p[0]) / rate,
                      std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
                QCOMPARE(part.size(), 2 * (p[1] - p[0]));
                for (size_t i = 0; i < part.size(); ++i)
                    worst = std::max(worst, std::abs(int(part[i]) - int(whole[2 * p[0] + i])));
            }
            qInfo("%d Hz: parts against the whole song at most %d apart (of 32768); its peak %d", rate, worst, peak);
            QVERIFY(worst <= 2); // the same, but for float rounding
            QVERIFY(peak < 32767); // bent under full scale, not clipped
        }
    }

    void aSoundCutOffAt16kHzGetsItsTopBack() {
        const QString path = weights();
        if (path.isEmpty())
            QSKIP("no apollo.bin here");
        std::string why;
        const auto model = restore::load(path.toStdString(), &why);
        QVERIFY(model);
        // Two seconds as an MP3 leaves them: a bright tone (harmonics of
        // 220 Hz falling as 1/k) and noise hits four times a second, with
        // nothing above 15.3 kHz (through 32 kHz and back); as 16-bit stereo
        // at 48 kHz, as the Sampler has songs.
        const int rate = 48000, frames = 2 * rate;
        const auto noise = lcgNoise(size_t(frames), 777);
        std::vector<float> full(static_cast<size_t>(frames));
        for (int i = 0; i < frames; ++i) {
            const double t = double(i) / rate;
            double v = 0;
            for (int k = 1; k <= 72; ++k) // 72 × 220 = 15840 Hz
                v += 0.25 / k * std::sin(2 * M_PI * 220 * k * t);
            const int since = i % (rate / 4);
            if (since < 4000)
                v += 0.4 * std::exp(-since / 650.0) * noise[size_t(i)];
            full[size_t(i)] = float(v);
        }
        const std::vector<float> low = stems::resample(full.data(), full.size(), rate, 32000);
        std::vector<float> before = stems::resample(low.data(), low.size(), 32000, rate);
        before.resize(size_t(frames));
        std::vector<int16_t> mix(size_t(frames) * 2);
        for (int i = 0; i < frames; ++i) {
            mix[size_t(2 * i)] = mix[size_t(2 * i + 1)] = int16_t(std::lrint(std::clamp(before[size_t(i)], -1.0f, 1.0f) * 30000));
            before[size_t(i)] = mix[size_t(2 * i)] / 32768.0f;
        }
        std::vector<int16_t> out;
        restore::Options options;
        const auto t0 = std::chrono::steady_clock::now();
        QVERIFY2(restore::restore(*model, mix.data(), size_t(frames), rate, out, options, &why), why.c_str());
        qInfo("2 s of stereo restored in %.1f s", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        QCOMPARE(out.size(), mix.size());
        std::vector<float> after(static_cast<size_t>(frames));
        for (int i = 0; i < frames; ++i)
            after[size_t(i)] = out[size_t(2 * i)] / 32768.0f;
        // Before, above 16.5 kHz there is only the 16-bit rounding;
        // restored, there is far more.
        const double was = shareAbove(before, rate, 16500), is = shareAbove(after, rate, 16500);
        qInfo("above 16.5 kHz: %.4f of the level before, %.4f after", was, is);
        QVERIFY(is > 0.004);
        QVERIFY(is > 3 * was);
        QVERIFY(is < 0.3);
    }

    void restoringStopsWhenCalledOff() {
        const QString path = weights();
        if (path.isEmpty())
            QSKIP("no apollo.bin here");
        std::string why;
        const auto model = restore::load(path.toStdString(), &why);
        QVERIFY(model);
        std::vector<int16_t> mix(size_t(60 * 48000) * 2, 0);
        for (size_t i = 0; i < mix.size(); ++i)
            mix[i] = int16_t((i * 7919) % 2000) - 1000;
        std::atomic<bool> cancel{false};
        restore::Options options;
        options.cancel = &cancel;
        options.progress = [&](float p) {
            if (p > 0.02f)
                cancel = true;
        };
        std::vector<int16_t> out;
        const auto t0 = std::chrono::steady_clock::now();
        QVERIFY(!restore::restore(*model, mix.data(), mix.size() / 2, 48000, out, options, &why));
        const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        qInfo("called off after %.1f s: %s", took, why.c_str());
        QCOMPARE(QString::fromStdString(why), QStringLiteral("Restoring called off"));
        QVERIFY(took < 30);
    }
};

TESTKIT_REGISTER(RestoreTests)
#include "restore_tests.moc"
