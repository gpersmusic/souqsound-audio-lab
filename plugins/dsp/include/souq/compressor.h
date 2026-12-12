// Stereo-linked compressor, sample-for-sample identical to `compressor()` in
// packages/dsp/src/souqlab_dsp/process/dynamics.py: soft-knee static curve and
// a smooth decoupled peak detector on the gain reduction (Giannoulis, Massberg
// & Reiss, JAES 2012). Causal, so it runs in real time with no latency.
#pragma once

namespace souq {

struct CompressorParams {
    double thresholdDb = -18.0;
    double ratio = 2.0;
    double attackMs = 10.0;
    double releaseMs = 150.0;
    double kneeDb = 6.0;
    double makeupDb = 0.0;
    double mix = 1.0;
};

double timeCoef(double ms, double sampleRate);

class Compressor {
public:
    void prepare(double sampleRate) { sampleRate_ = sampleRate; setParams(params_); reset(); }
    void setParams(const CompressorParams& p);
    void reset() { y1_ = y_ = 0.0; maxGr_ = 0.0; }
    // processes `channels` (1 or 2) channels in place
    void process(double* const* channels, int numChannels, int frames);
    void processInterleaved(double* data, int numChannels, int frames);
    double gainReductionDb() const { return y_; }
    double maxGainReductionDb() const { return maxGr_; }

private:
    inline double step(double levelDb);
    double sampleRate_ = 48000.0;
    CompressorParams params_;
    double slope_ = 0.5, attackC_ = 0, releaseC_ = 0, makeupLin_ = 1;
    double y1_ = 0.0, y_ = 0.0, maxGr_ = 0.0;
};

} // namespace souq
