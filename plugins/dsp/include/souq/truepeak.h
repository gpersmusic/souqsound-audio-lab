// Streaming true-peak meter per ITU-R BS.1770-4 Annex 2, same interpolation
// filter as packages/dsp/src/souqlab_dsp/truepeak.py: 4x below 88.2 kHz, 2x
// up to 176.4 kHz, none above; Kaiser-windowed sinc (beta 8.6), 48 taps per
// phase, as built by scipy.signal.firwin.
#pragma once

#include <vector>

namespace souq {

std::vector<double> interpolationFilter(int up);  // numtaps = 48 * up + 1, DC gain 1
int oversamplingFactor(double sampleRate);

class TruePeakMeter {
public:
    void prepare(double sampleRate, int channels);
    void reset();
    void process(const float* const* channelData, int frames);
    void process(const double* const* channelData, int frames);
    void processInterleaved(const double* interleaved, int frames);
    double peakLinear() const { return peak_; }  // since reset, max over channels
    double peakDbtp() const;                     // -inf for silence
    // highest oversampled value of the last processed block (for meters)
    double blockPeakLinear() const { return blockPeak_; }

private:
    inline void push(int c, double x);
    int up_ = 4;
    int channels_ = 2;
    std::vector<double> h_;                  // full prototype filter
    std::vector<std::vector<double>> hist_;  // per channel circular input history
    int taps_ = 0, pos_ = 0;
    double peak_ = 0.0, blockPeak_ = 0.0;
};

} // namespace souq
