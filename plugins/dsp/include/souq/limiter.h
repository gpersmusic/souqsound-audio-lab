// Real-time look-ahead true-peak limiter.
//
// Same gain computer as `limiter()` in packages/dsp/src/souqlab_dsp/process/dynamics.py
// (one pass), run as a stream:
//   per[i]  = highest 4x-oversampled |value| between samples i and i+1, over channels,
//             widened to the neighbouring samples (same filter as the true-peak meter)
//   req[i]  = min(1, ceiling / per[i])
//   m[i]    = min(req[i .. i+look])                (forward minimum)
//   s[i]    = mean(m[i-look .. i])                 (moving average: always <= req)
//   g[i]    = release-smoothed min(s[i], req[i]), never above what is required
// The interpolation filter needs 24 future samples, the neighbour widening one,
// and the look-ahead `look`: the output is delayed by latencySamples(), which
// the plugin reports to the host so tracks stay aligned.
// The offline version can re-run the whole file when a gain change creates a new
// inter-sample peak; a stream cannot, so the output's true peak is measured and
// reported, never assumed.
#pragma once

#include <vector>

namespace souq {

class TruePeakLimiter {
public:
    void prepare(double sampleRate, int channels, double lookaheadMs = 1.5);
    void reset();
    void setCeilingDbtp(double ceilingDbtp);
    void setReleaseMs(double releaseMs);
    int latencySamples() const { return latency_; }
    // in place; channels are separate arrays of `frames` samples
    void process(double* const* channels, int numChannels, int frames);
    void processInterleaved(double* data, int numChannels, int frames);
    double gainReductionDb() const { return grDb_; }  // current
    double maxGainReductionDb() const { return maxGrDb_; }

private:
    double processFrame(const double* in, double* out);  // returns gain applied
    int up_ = 4, channels_ = 2, look_ = 72, latency_ = 0;
    double sampleRate_ = 48000.0, ceilingLin_ = 0.0, releaseC_ = 0.0, g_ = 1.0;
    double grDb_ = 0.0, maxGrDb_ = 0.0;
    // interpolation (polyphase FIR over the input)
    std::vector<double> h_;
    int taps_ = 1;
    std::vector<double> firHist_;  // channels * taps, circular, shared index
    int firPos_ = 0;
    // pipeline state
    long long n_ = 0;               // input samples seen
    double perPrev_ = 0.0, perCur_ = 0.0;
    std::vector<double> reqRing_;   // req values, size look+2, indexed by sample
    std::vector<long long> dqIdx_;  // monotonic deque (indices) for the forward minimum
    std::vector<double> dqVal_;
    int dqHead_ = 0, dqSize_ = 0;
    std::vector<double> mRing_;     // last look+1 values of m for the moving average
    double mSum_ = 0.0;
    long long mCount_ = 0;
    std::vector<double> delay_;     // channels * (latency+1) circular audio delay
    int delayPos_ = 0;
};

} // namespace souq
