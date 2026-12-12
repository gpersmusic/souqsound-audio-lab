#include "souq/truepeak.h"

#include <algorithm>
#include <cmath>

namespace souq {

namespace {
constexpr double kPi = 3.14159265358979323846;

double besselI0(double x) {
    double sum = 1.0, term = 1.0;
    for (int k = 1; k < 60; ++k) {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
        if (term < sum * 1e-17) break;
    }
    return sum;
}
} // namespace

int oversamplingFactor(double sr) {
    if (sr < 88200) return 4;
    if (sr < 176400) return 2;
    return 1;
}

std::vector<double> interpolationFilter(int up) {
    const int n = 48 * up + 1;
    const double cutoff = 1.0 / up;  // relative to Nyquist, as firwin
    const double beta = 8.6;
    const double alpha = 0.5 * (n - 1);
    std::vector<double> h(n);
    double sum = 0.0;
    for (int i = 0; i < n; ++i) {
        const double m = i - alpha;
        const double x = cutoff * m;
        const double sinc = x == 0.0 ? 1.0 : std::sin(kPi * x) / (kPi * x);
        const double r = 2.0 * i / (n - 1) - 1.0;
        const double w = besselI0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / besselI0(beta);
        h[i] = cutoff * sinc * w;
        sum += h[i];
    }
    for (auto& v : h) v /= sum;  // firwin scale=True: unit gain at DC
    return h;
}

void TruePeakMeter::prepare(double sampleRate, int channels) {
    up_ = oversamplingFactor(sampleRate);
    channels_ = channels < 1 ? 1 : (channels > 2 ? 2 : channels);
    if (up_ > 1) {
        h_ = interpolationFilter(up_);
        for (auto& v : h_) v *= up_;  // resample_poly applies the gain of `up`
        taps_ = (static_cast<int>(h_.size()) + up_ - 1) / up_;
    } else {
        h_.clear();
        taps_ = 1;
    }
    hist_.assign(channels_, std::vector<double>(taps_, 0.0));
    reset();
}

void TruePeakMeter::reset() {
    for (auto& v : hist_) std::fill(v.begin(), v.end(), 0.0);
    pos_ = 0;
    peak_ = blockPeak_ = 0.0;
}

inline void TruePeakMeter::push(int c, double x) {
    auto& hist = hist_[c];
    hist[pos_] = x;
    if (up_ == 1) {
        const double a = std::fabs(x);
        if (a > blockPeak_) blockPeak_ = a;
        return;
    }
    // polyphase: output phase p uses h[p + k*up] * x[n - k]
    const int nh = static_cast<int>(h_.size());
    for (int p = 0; p < up_; ++p) {
        double acc = 0.0;
        int idx = pos_;
        for (int k = 0, j = p; j < nh; ++k, j += up_) {
            acc += h_[j] * hist[idx];
            idx = idx == 0 ? taps_ - 1 : idx - 1;
        }
        const double a = std::fabs(acc);
        if (a > blockPeak_) blockPeak_ = a;
    }
}

void TruePeakMeter::process(const float* const* data, int frames) {
    blockPeak_ = 0.0;
    for (int i = 0; i < frames; ++i) {
        for (int c = 0; c < channels_; ++c) push(c, data[c][i]);
        pos_ = (pos_ + 1) % taps_;
    }
    if (blockPeak_ > peak_) peak_ = blockPeak_;
}

void TruePeakMeter::process(const double* const* data, int frames) {
    blockPeak_ = 0.0;
    for (int i = 0; i < frames; ++i) {
        for (int c = 0; c < channels_; ++c) push(c, data[c][i]);
        pos_ = (pos_ + 1) % taps_;
    }
    if (blockPeak_ > peak_) peak_ = blockPeak_;
}

void TruePeakMeter::processInterleaved(const double* data, int frames) {
    blockPeak_ = 0.0;
    for (int i = 0; i < frames; ++i) {
        for (int c = 0; c < channels_; ++c) push(c, data[static_cast<long long>(i) * channels_ + c]);
        pos_ = (pos_ + 1) % taps_;
    }
    if (blockPeak_ > peak_) peak_ = blockPeak_;
}

double TruePeakMeter::peakDbtp() const { return peak_ > 0 ? 20.0 * std::log10(peak_) : -INFINITY; }

} // namespace souq
