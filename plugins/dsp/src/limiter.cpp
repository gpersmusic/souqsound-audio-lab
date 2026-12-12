#include "souq/limiter.h"

#include <algorithm>
#include <cmath>

#include "souq/compressor.h"
#include "souq/truepeak.h"

namespace souq {

// stages: input sample t gives the oversampled values for sample t-24 (FIR group delay);
// per[] needs the next sample too, so per[j] is known at t = j + 25; m[k] needs
// req[k .. k+look], so m[k] and s[k] are known at k = j - look. Latency = 25 + look.
static constexpr int kFirDelay = 24;

void TruePeakLimiter::prepare(double sampleRate, int channels, double lookaheadMs) {
    sampleRate_ = sampleRate;
    channels_ = std::clamp(channels, 1, 2);
    up_ = oversamplingFactor(sampleRate);
    look_ = std::max(1, static_cast<int>(std::lround(lookaheadMs * 1e-3 * sampleRate)));
    if (up_ > 1) {
        h_ = interpolationFilter(up_);
        for (auto& v : h_) v *= up_;
        taps_ = (static_cast<int>(h_.size()) + up_ - 1) / up_;
        latency_ = kFirDelay + 1 + look_;
    } else {
        h_.assign(1, 1.0);
        taps_ = 1;
        latency_ = 1 + look_;
    }
    firHist_.assign(static_cast<size_t>(channels_ * taps_), 0.0);
    reqRing_.assign(static_cast<size_t>(look_ + 2), 1.0);
    dqIdx_.assign(static_cast<size_t>(look_ + 2), 0);
    dqVal_.assign(static_cast<size_t>(look_ + 2), 0.0);
    mRing_.assign(static_cast<size_t>(look_ + 1), 0.0);
    delay_.assign(static_cast<size_t>(channels_ * latency_), 0.0);
    if (ceilingLin_ <= 0.0) setCeilingDbtp(-1.0);
    if (releaseC_ <= 0.0) setReleaseMs(80.0);
    reset();
}

void TruePeakLimiter::setCeilingDbtp(double c) {
    ceilingLin_ = std::pow(10.0, (c - 0.0005) / 20.0);  // a hair under, as the offline limiter
}

void TruePeakLimiter::setReleaseMs(double ms) { releaseC_ = timeCoef(ms, sampleRate_); }

void TruePeakLimiter::reset() {
    std::fill(firHist_.begin(), firHist_.end(), 0.0);
    std::fill(delay_.begin(), delay_.end(), 0.0);
    std::fill(reqRing_.begin(), reqRing_.end(), 1.0);
    firPos_ = delayPos_ = 0;
    n_ = 0;
    perPrev_ = perCur_ = 0.0;
    dqHead_ = dqSize_ = 0;
    mSum_ = 0.0;
    mCount_ = 0;
    g_ = 1.0;
    grDb_ = maxGrDb_ = 0.0;
}

double TruePeakLimiter::processFrame(const double* in, double* out) {
    // 1. oversampled peak for sample j0 = n - delay (as resample_poly aligns it)
    double per = 0.0;
    for (int c = 0; c < channels_; ++c) {
        double* hist = firHist_.data() + c * taps_;
        hist[firPos_] = in[c];
        if (up_ == 1) {
            per = std::max(per, std::fabs(in[c]));
            continue;
        }
        const int nh = static_cast<int>(h_.size());
        for (int p = 0; p < up_; ++p) {
            double acc = 0.0;
            int idx = firPos_;
            for (int j = p; j < nh; j += up_) {
                acc += h_[static_cast<size_t>(j)] * hist[idx];
                idx = idx == 0 ? taps_ - 1 : idx - 1;
            }
            per = std::max(per, std::fabs(acc));
        }
    }
    firPos_ = (firPos_ + 1) % taps_;
    const long long firDelay = up_ > 1 ? kFirDelay : 0;
    const long long j0 = n_ - firDelay;  // sample whose per was just completed
    // 2. neighbour widening: per'[j0-1] = max(per[j0-2], per[j0-1], per[j0])
    const long long j = j0 - 1;
    if (j >= 0) {
        const double widened = std::max({perPrev_, perCur_, per});
        const double req = std::min(1.0, ceilingLin_ / std::max(widened, 1e-12));
        const int rlen = static_cast<int>(reqRing_.size());
        reqRing_[static_cast<size_t>(j % rlen)] = req;
        // 3. forward minimum: push req[j] into a monotonic deque of the window [j-look, j]
        const int cap = static_cast<int>(dqIdx_.size());
        while (dqSize_ > 0 && dqVal_[static_cast<size_t>((dqHead_ + dqSize_ - 1) % cap)] >= req) --dqSize_;
        const int tail = (dqHead_ + dqSize_) % cap;
        dqIdx_[static_cast<size_t>(tail)] = j;
        dqVal_[static_cast<size_t>(tail)] = req;
        ++dqSize_;
        const long long k = j - look_;
        if (k >= 0) {
            while (dqIdx_[static_cast<size_t>(dqHead_)] < k) {
                dqHead_ = (dqHead_ + 1) % cap;
                --dqSize_;
            }
            const double m = dqVal_[static_cast<size_t>(dqHead_)];
            // 4. moving average of m over [k-look, k]; before the start, m[0] repeats
            const int ml = static_cast<int>(mRing_.size());
            if (mCount_ == 0) {
                std::fill(mRing_.begin(), mRing_.end(), m);
                mSum_ = m * ml;
            } else {
                const int slot = static_cast<int>(k % ml);
                mSum_ += m - mRing_[static_cast<size_t>(slot)];
                mRing_[static_cast<size_t>(slot)] = m;
            }
            ++mCount_;
            if ((mCount_ & 0xFFFF) == 0) {  // refresh the running sum against drift
                mSum_ = 0.0;
                for (double v : mRing_) mSum_ += v;
            }
            const double s = mSum_ / ml;
            const double target = std::min(s, reqRing_[static_cast<size_t>(k % rlen)]);
            // 5. release towards 1, never above what is required
            g_ = releaseC_ * g_ + (1.0 - releaseC_);
            if (target < g_) g_ = target;
        }
    }
    perPrev_ = perCur_;
    perCur_ = per;
    ++n_;
    // 6. delayed audio times the gain of the sample leaving the delay line
    const int dl = latency_;
    double* slot = delay_.data() + static_cast<long long>(delayPos_) * channels_;
    for (int c = 0; c < channels_; ++c) {
        // the slot holds the input from exactly `latency_` frames ago
        const double old = slot[c];
        slot[c] = in[c];
        out[c] = old * g_;
    }
    delayPos_ = (delayPos_ + 1) % dl;
    return g_;
}

void TruePeakLimiter::process(double* const* ch, int nc, int frames) {
    double in[2] = {0, 0}, out[2] = {0, 0};
    for (int i = 0; i < frames; ++i) {
        for (int c = 0; c < channels_; ++c) in[c] = ch[std::min(c, nc - 1)][i];
        const double g = processFrame(in, out);
        for (int c = 0; c < std::min(nc, channels_); ++c) ch[c][i] = out[c];
        grDb_ = -20.0 * std::log10(std::max(g, 1e-12));
        if (grDb_ > maxGrDb_) maxGrDb_ = grDb_;
    }
}

void TruePeakLimiter::processInterleaved(double* d, int nc, int frames) {
    double out[2] = {0, 0};
    for (int i = 0; i < frames; ++i) {
        double* f = d + static_cast<long long>(i) * nc;
        const double g = processFrame(f, out);
        for (int c = 0; c < nc; ++c) f[c] = out[c];
        grDb_ = -20.0 * std::log10(std::max(g, 1e-12));
        if (grDb_ > maxGrDb_) maxGrDb_ = grDb_;
    }
}

} // namespace souq
