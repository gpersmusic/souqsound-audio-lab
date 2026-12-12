#include "souq/loudness.h"

#include <algorithm>
#include <cmath>

namespace souq {

namespace {
constexpr double kOffset = -0.691;
constexpr double kAbsoluteGate = -70.0;
constexpr double kPi = 3.14159265358979323846;

std::vector<BiquadCoefs> kWeighting(double fs) {
    // identical constants to loudness.py (libebur128 design)
    double f0 = 1681.974450955533, gainDb = 3.999843853973347, q = 0.7071752369554196;
    double k = std::tan(kPi * f0 / fs);
    double vh = std::pow(10.0, gainDb / 20.0);
    double vb = std::pow(vh, 0.4996667741545416);
    double a0 = 1.0 + k / q + k * k;
    BiquadCoefs shelf{(vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0,
                      2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0};
    f0 = 38.13547087602444;
    q = 0.5003270373238773;
    k = std::tan(kPi * f0 / fs);
    a0 = 1.0 + k / q + k * k;
    BiquadCoefs hp{1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0};
    return {shelf, hp};
}
} // namespace

double powerToLufs(double p) { return p > 0 ? kOffset + 10.0 * std::log10(p) : -INFINITY; }

void LoudnessMeter::Histogram::clear() {
    power.assign(kBins, 0.0);
    count.assign(kBins, 0);
}

void LoudnessMeter::Histogram::add(double p) {
    const double l = powerToLufs(p);
    if (!(l > kLow)) return;  // below the absolute gate: never counted
    int bin = static_cast<int>((l - kLow) / kStep);
    bin = std::clamp(bin, 0, kBins - 1);
    power[bin] += p;
    count[bin] += 1;
}

void LoudnessMeter::prepare(double sampleRate, int channels) {
    sampleRate_ = sampleRate;
    channels_ = std::clamp(channels, 1, 2);
    kfilters_.assign(channels_, Cascade{});
    const auto k = kWeighting(sampleRate);
    for (auto& f : kfilters_) f.setSections(k);
    momentaryHist_.clear();
    shortTermHist_.clear();
    reset();
}

void LoudnessMeter::reset() {
    for (auto& f : kfilters_) f.reset();
    samplesTotal_ = 0;
    subBlockIndex_ = 0;
    lastBound_ = 0;
    nextBound_ = std::llround(sampleRate_ / 10.0);
    currentEnergy_ = 0.0;
    ringEnergy_.fill(0.0);
    ringLength_.fill(0);
    std::fill(momentaryHist_.power.begin(), momentaryHist_.power.end(), 0.0);
    std::fill(momentaryHist_.count.begin(), momentaryHist_.count.end(), 0);
    std::fill(shortTermHist_.power.begin(), shortTermHist_.power.end(), 0.0);
    std::fill(shortTermHist_.count.begin(), shortTermHist_.count.end(), 0);
    maxMomentary_.reset();
    maxShortTerm_.reset();
}

void LoudnessMeter::pushSample(const double* x) {
    for (int c = 0; c < channels_; ++c) {
        const double y = kfilters_[c].process(x[c]);
        currentEnergy_ += y * y;  // BS.1770 weight 1.0 for mono and stereo channels
    }
    ++samplesTotal_;
    if (samplesTotal_ == nextBound_) endSubBlock();
}

void LoudnessMeter::endSubBlock() {
    const int slot = static_cast<int>(subBlockIndex_ % kRing);
    ringEnergy_[slot] = currentEnergy_;
    ringLength_[slot] = nextBound_ - lastBound_;
    currentEnergy_ = 0.0;
    ++subBlockIndex_;
    lastBound_ = nextBound_;
    nextBound_ = std::llround((subBlockIndex_ + 1) * sampleRate_ / 10.0);

    auto windowPower = [&](int n) {
        double e = 0.0;
        long long len = 0;
        for (int i = 0; i < n; ++i) {
            const int s = static_cast<int>((subBlockIndex_ - 1 - i) % kRing);
            e += ringEnergy_[s];
            len += ringLength_[s];
        }
        return e / static_cast<double>(len);
    };
    if (subBlockIndex_ >= 4) {
        const double p = windowPower(4);
        momentaryHist_.add(p);
        const double l = powerToLufs(p);
        if (std::isfinite(l) && (!maxMomentary_ || l > *maxMomentary_)) maxMomentary_ = l;
    }
    if (subBlockIndex_ >= 30) {
        const double p = windowPower(30);
        shortTermHist_.add(p);
        const double l = powerToLufs(p);
        if (std::isfinite(l) && (!maxShortTerm_ || l > *maxShortTerm_)) maxShortTerm_ = l;
    }
}

void LoudnessMeter::process(const float* const* data, int frames) {
    double x[2];
    for (int i = 0; i < frames; ++i) {
        for (int c = 0; c < channels_; ++c) x[c] = data[c][i];
        pushSample(x);
    }
}

void LoudnessMeter::process(const double* const* data, int frames) {
    double x[2];
    for (int i = 0; i < frames; ++i) {
        for (int c = 0; c < channels_; ++c) x[c] = data[c][i];
        pushSample(x);
    }
}

void LoudnessMeter::processInterleaved(const double* data, int frames) {
    for (int i = 0; i < frames; ++i) pushSample(data + static_cast<long long>(i) * channels_);
}

std::optional<double> LoudnessMeter::momentaryLufs() const {
    if (subBlockIndex_ < 4) return std::nullopt;
    double e = 0;
    long long len = 0;
    for (int i = 0; i < 4; ++i) {
        const int s = static_cast<int>((subBlockIndex_ - 1 - i) % kRing);
        e += ringEnergy_[s];
        len += ringLength_[s];
    }
    return powerToLufs(e / static_cast<double>(len));
}

std::optional<double> LoudnessMeter::shortTermLufs() const {
    if (subBlockIndex_ < 30) return std::nullopt;
    double e = 0;
    long long len = 0;
    for (int i = 0; i < 30; ++i) {
        e += ringEnergy_[i];
        len += ringLength_[i];
    }
    return powerToLufs(e / static_cast<double>(len));
}

std::optional<double> LoudnessMeter::gatedMean(const Histogram& h, double relativeGateLu) {
    double sum = 0;
    long long n = 0;
    for (int i = 0; i < Histogram::kBins; ++i) {
        sum += h.power[i];
        n += h.count[i];
    }
    if (n == 0) return std::nullopt;
    const double gate = powerToLufs(sum / n) + relativeGateLu;
    // a bin is kept when its blocks are above the gate (bin lower edge > gate,
    // or for the bin containing the gate, each block's own level is unknown:
    // keep it when its mean level is above the gate)
    sum = 0;
    n = 0;
    for (int i = 0; i < Histogram::kBins; ++i) {
        if (!h.count[i]) continue;
        const double mean = powerToLufs(h.power[i] / h.count[i]);
        if (mean > gate) {
            sum += h.power[i];
            n += h.count[i];
        }
    }
    if (n == 0) return std::nullopt;
    return powerToLufs(sum / n);
}

std::optional<double> LoudnessMeter::integratedLufs() const { return gatedMean(momentaryHist_, -10.0); }

std::optional<double> LoudnessMeter::loudnessRangeLu() const {
    const auto& h = shortTermHist_;
    double sum = 0;
    long long n = 0;
    for (int i = 0; i < Histogram::kBins; ++i) {
        sum += h.power[i];
        n += h.count[i];
    }
    if (n == 0) return std::nullopt;
    const double gate = powerToLufs(sum / n) - 20.0;
    long long kept = 0;
    int first = Histogram::kBins;
    for (int i = 0; i < Histogram::kBins; ++i)
        if (h.count[i] && powerToLufs(h.power[i] / h.count[i]) > gate) {
            kept += h.count[i];
            first = std::min(first, i);
        }
    if (kept == 0) return std::nullopt;
    auto valueAt = [&](long long rank) {
        long long seen = 0;
        for (int i = first; i < Histogram::kBins; ++i) {
            if (!h.count[i] || !(powerToLufs(h.power[i] / h.count[i]) > gate)) continue;
            seen += h.count[i];
            if (seen > rank) return powerToLufs(h.power[i] / h.count[i]);
        }
        return 0.0;
    };
    const double lo = valueAt(std::llround((kept - 1) * 0.10));
    const double hi = valueAt(std::llround((kept - 1) * 0.95));
    return hi - lo;
}

} // namespace souq
