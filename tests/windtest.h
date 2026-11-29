#pragma once

// Shared measuring tools for the wind leads' suites (harmonica_tests.cpp,
// clarinet_tests.cpp): levels, single-frequency DFT, a pitch search, an
// FFT, and the Lead page scripted onto a sound.

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "lead.h"
#include "testkit.h"

namespace windtest {

constexpr float kRate = 48000.0f;

template <typename... A>
std::string fmt(const char *f, A... a) {
    char buf[512];
    std::snprintf(buf, sizeof buf, f, a...);
    return buf;
}

// The neck's cells, as the Lead page lays them out.
inline float cellX(int q) { return 0.22f + 0.78f * (float(q) + 0.5f) / 15.0f; }

inline int leadIndexOf(int model) {
    for (int i = 0; i < tf::lead::kSounds; ++i)
        if (tf::lead::sound(i).model == model)
            return i;
    return -1;
}

inline std::string onLeadSound(int snd, const std::string &rest) {
    std::string s = "page 0 4\n";
    for (int k = 0; k < snd; ++k)
        s += fmt("key %.3f Right\n", 0.005 + 0.006 * k);
    return s + rest;
}

inline std::vector<float> monoOf(const testkit::Take &t) {
    std::vector<float> m(t.left.size());
    for (size_t i = 0; i < m.size(); ++i)
        m[i] = 0.5f * (t.left[i] + t.right[i]);
    return m;
}

inline double rmsOf(const std::vector<float> &x, double from, double to) {
    const size_t a = size_t(std::max(0.0, from) * kRate);
    const size_t b = std::min(x.size(), size_t(to * kRate));
    double s = 0.0;
    for (size_t i = a; i < b; ++i)
        s += double(x[i]) * double(x[i]);
    return b > a ? std::sqrt(s / double(b - a)) : 0.0;
}

inline double db(double v) { return 20.0 * std::log10(v + 1e-12); }

inline double dcOf(const std::vector<float> &x, double from, double to) {
    const size_t a = size_t(std::max(0.0, from) * kRate);
    const size_t b = std::min(x.size(), size_t(to * kRate));
    double s = 0.0;
    for (size_t i = a; i < b; ++i)
        s += double(x[i]);
    return b > a ? s / double(b - a) : 0.0;
}

// The level (dB, re a full-scale sine) at one frequency, Hann-windowed.
inline double levelAt(const std::vector<float> &x, double from, double len, double hz) {
    const size_t a = size_t(from * kRate), n = size_t(len * kRate);
    double re = 0.0, im = 0.0;
    const double step = 2.0 * M_PI * hz / kRate;
    for (size_t i = 0; i < n && a + i < x.size(); ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(i) / double(std::max<size_t>(n - 1, 1)));
        re += w * x[a + i] * std::cos(step * double(i));
        im -= w * x[a + i] * std::sin(step * double(i));
    }
    return 20.0 * std::log10(std::sqrt(re * re + im * im) / (0.25 * double(std::max<size_t>(n, 1))) + 1e-15);
}

// The strongest frequency within ±cents of hz.
inline double peakHz(const std::vector<float> &x, double from, double len, double hz, double cents = 70.0) {
    double best = hz, top = -1e9;
    const double lo = hz * std::exp2(-cents / 1200.0), hi = hz * std::exp2(cents / 1200.0);
    const double step = std::max(0.05, 0.25 / len);
    for (double f = lo; f <= hi; f += step) {
        const double l = levelAt(x, from, len, f);
        if (l > top)
            top = l, best = f;
    }
    const double c = best;
    for (double f = c - step; f <= c + step; f += step / 16.0) {
        const double l = levelAt(x, from, len, f);
        if (l > top)
            top = l, best = f;
    }
    return best;
}

inline double centsDiff(double a, double b) { return 1200.0 * std::log2(std::max(a, 1e-6) / std::max(b, 1e-6)); }

// The levels of the first n harmonics of f0 (dB), each the strongest within ±2 %.
inline std::vector<double> harmonics(const std::vector<float> &x, double from, double len, double f0, int n) {
    std::vector<double> h;
    for (int k = 1; k <= n; ++k) {
        double best = -300;
        for (double d = -0.02; d <= 0.0201; d += 0.005)
            best = std::max(best, levelAt(x, from, len, f0 * k * (1.0 + d)));
        h.push_back(best);
    }
    return h;
}

// The energy of harmonics 2..n over the fundamental's (dB): brightness
// measured on the tone itself, not on the breath around it.
inline double upperDb(const std::vector<float> &x, double from, double len, double f0, int n = 10) {
    const auto h = harmonics(x, from, len, f0, n);
    double e = 0;
    for (int k = 1; k < n; ++k)
        e += std::pow(10.0, (h[size_t(k)] - h[0]) / 10.0);
    return 10.0 * std::log10(e + 1e-30);
}

inline void fft(std::vector<double> &re, std::vector<double> &im) {
    const int N = int(re.size());
    for (int i = 1, j = 0; i < N; ++i) {
        int bit = N >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j) {
            std::swap(re[size_t(i)], re[size_t(j)]);
            std::swap(im[size_t(i)], im[size_t(j)]);
        }
    }
    for (int len = 2; len <= N; len <<= 1) {
        const double ang = -2.0 * M_PI / double(len);
        const double wr = std::cos(ang), wi = std::sin(ang);
        for (int i = 0; i < N; i += len) {
            double ur = 1.0, ui = 0.0;
            for (int j = 0; j < len / 2; ++j) {
                const size_t p = size_t(i + j), q = size_t(i + j + len / 2);
                const double tr = ur * re[q] - ui * im[q], ti = ur * im[q] + ui * re[q];
                re[q] = re[p] - tr;
                im[q] = im[p] - ti;
                re[p] += tr;
                im[p] += ti;
                const double nr = ur * wr - ui * wi;
                ui = ur * wi + ui * wr;
                ur = nr;
            }
        }
    }
}

// Power spectrum of N samples from `from` (Hann), bins 0..N/2.
inline std::vector<double> power(const std::vector<float> &x, double from, int N = 8192) {
    std::vector<double> re(size_t(N), 0.0), im(size_t(N), 0.0);
    const size_t a = size_t(from * kRate);
    for (int i = 0; i < N && a + size_t(i) < x.size(); ++i)
        re[size_t(i)] = double(x[a + size_t(i)]) * (0.5 - 0.5 * std::cos(2.0 * M_PI * i / (N - 1)));
    fft(re, im);
    std::vector<double> p(size_t(N / 2));
    for (size_t k = 0; k < p.size(); ++k)
        p[k] = re[k] * re[k] + im[k] * im[k];
    return p;
}

inline double centroidHz(const std::vector<float> &x, double from, int N = 8192) {
    const auto p = power(x, from, N);
    double num = 0, den = 1e-30;
    for (size_t k = 1; k < p.size(); ++k) {
        const double m = std::sqrt(p[k]);
        num += m * double(k) * kRate / N;
        den += m;
    }
    return num / den;
}

inline double bandShare(const std::vector<float> &x, double from, double lo, double hi, int N = 8192) {
    const auto p = power(x, from, N);
    double band = 0, all = 1e-30;
    for (size_t k = 1; k < p.size(); ++k) {
        const double f = double(k) * kRate / N;
        all += p[k];
        if (f >= lo && f <= hi)
            band += p[k];
    }
    return band / all;
}

// Harmonic-to-noise ratio (dB) up to 7 kHz around f0.
inline double hnrDb(const std::vector<float> &x, double from, double f0, int N = 16384) {
    const auto p = power(x, from, N);
    double harm = 1e-30, noise = 1e-30;
    const double df = kRate / N;
    for (size_t k = 1; k < p.size(); ++k) {
        const double f = double(k) * df;
        if (f < 60 || f > 7000)
            continue;
        const double nh = std::round(f / f0);
        const double tol = std::max(2.5 * df, 0.02 * nh * f0);
        if (nh >= 1 && std::fabs(f - nh * f0) <= tol)
            harm += p[k];
        else
            noise += p[k];
    }
    return 10.0 * std::log10(harm / noise);
}

// The largest sample-to-sample step over a span, against the signal's RMS
// there: a click is a step far over what the waveform itself makes.
inline double worstStep(const std::vector<float> &x, double from, double to) {
    const size_t a = size_t(std::max(0.0, from) * kRate) + 1, b = std::min(x.size(), size_t(to * kRate));
    double w = 0;
    for (size_t i = a; i < b; ++i)
        w = std::max(w, double(std::fabs(x[i] - x[i - 1])));
    return w;
}

// The names the Lead's sounds had before the wind leads were added: a song
// stores the index, so they must stay where they are.
inline const char *const kOldLeadNames[] = {
    "Anthem", "Pluck", "Bell", "Chip", "Vox", "Scream", "Hoover", "Big room", "Mini", "Flute", "Sitar",
    "Steel pan", "Sync", "Erhu", "Accordion", "Gong", "Opera gong", "Tam-tam", "Tromba marina", "Daxophone",
    "Guitar", "Kargyraa", "Tenor sax", "Alto sax", "Cello", "Aeolian glass", "Helix", "Pulsar", "Chops",
    "CleanGtr", "Trumpet"};
constexpr int kOldLeadSounds = int(sizeof(kOldLeadNames) / sizeof(kOldLeadNames[0]));

} // namespace windtest
