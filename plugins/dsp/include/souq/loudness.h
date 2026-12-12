// Streaming loudness meter per ITU-R BS.1770-4 / EBU Tech 3341-3342, mirroring
// packages/dsp/src/souqlab_dsp/loudness.py:
//  - K-weighting designed for the actual sample rate,
//  - energy summed over 100 ms sub-blocks (bounds round(k * fs / 10)),
//  - momentary = last 4 sub-blocks, short-term = last 30,
//  - integrated: two-stage gating over the momentary blocks (hop 100 ms),
//  - loudness range from short-term values (10th to 95th percentile).
// Gating uses a histogram of 0.01 LU bins (sum of power + count per bin), so
// memory is fixed and nothing is allocated while audio runs. The only possible
// difference from the offline measure is a block whose loudness falls in the
// same 0.01 LU bin as a gate threshold.
#pragma once

#include <array>
#include <optional>
#include <vector>

#include "souq/biquad.h"

namespace souq {

class LoudnessMeter {
public:
    void prepare(double sampleRate, int channels);  // allocates; call before audio starts
    void reset();
    // channelData[c][i], `frames` samples per channel
    void process(const float* const* channelData, int frames);
    void process(const double* const* channelData, int frames);
    void processInterleaved(const double* interleaved, int frames);

    std::optional<double> momentaryLufs() const;   // last 400 ms
    std::optional<double> shortTermLufs() const;   // last 3 s
    std::optional<double> integratedLufs() const;  // since reset
    std::optional<double> loudnessRangeLu() const;
    std::optional<double> maxMomentaryLufs() const { return maxMomentary_; }
    std::optional<double> maxShortTermLufs() const { return maxShortTerm_; }

private:
    struct Histogram {
        static constexpr double kLow = -70.0, kHigh = 10.0, kStep = 0.01;
        static constexpr int kBins = 8000;
        std::vector<double> power;
        std::vector<long long> count;
        void clear();
        void add(double p);
    };

    void pushSample(const double* perChannel);
    void endSubBlock();
    static std::optional<double> gatedMean(const Histogram& h, double relativeGateLu);

    double sampleRate_ = 48000.0;
    int channels_ = 2;
    std::vector<Cascade> kfilters_;
    long long samplesTotal_ = 0;    // samples since reset
    long long subBlockIndex_ = 0;   // number of complete sub-blocks
    long long nextBound_ = 0;       // sample index where the current sub-block ends
    double currentEnergy_ = 0.0;    // weighted energy of the current sub-block
    static constexpr int kRing = 30;
    std::array<double, kRing> ringEnergy_{};
    std::array<long long, kRing> ringLength_{};
    long long lastBound_ = 0;
    Histogram momentaryHist_, shortTermHist_;
    std::optional<double> maxMomentary_, maxShortTerm_;
};

double powerToLufs(double power);

} // namespace souq
