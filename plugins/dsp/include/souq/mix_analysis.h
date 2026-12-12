// Mix Doctor in real time: the measurements behind the Lab's diagnosis
// (packages/dsp/src/souqlab_dsp: spectrum.py, stereo.py, levels.py, defects.py,
// loudness.py, truepeak.py) accumulated while the song plays, and the rules of
// diagnose.py applied to them.
//
// MixAnalyzer::process() is cheap and allocation-free; the Welch FFTs run when
// enough samples are buffered, so call it from a worker thread fed by a FIFO,
// not from the audio callback.
#pragma once

#include <array>
#include <complex>
#include <optional>
#include <string>
#include <vector>

#include "souq/biquad.h"
#include "souq/fft.h"
#include "souq/loudness.h"
#include "souq/truepeak.h"

namespace souq {

struct MixMeasurements {
    double seconds = 0.0;
    std::optional<double> integratedLufs, loudnessRangeLu, truePeakDbtp, plrDb;
    std::vector<double> bandCentersHz;                  // 1/6 octave, 20 Hz to 20 kHz
    std::vector<std::optional<double>> bandLevelsDbfs;  // mean of the channel PSDs
    std::optional<double> correlation, lowBandCorrelation, negativeCorrelationShare;
    std::vector<std::optional<double>> dcOffsetDbfs;    // per channel
    long long clipEvents = 0;
    std::optional<double> infrasonicShareDb;           // energy below 20 Hz vs 1 Hz-20 kHz, mid signal
};

int welchSegmentLength(double sampleRate);  // spectrum.segment_length
std::vector<double> fractionalOctaveCenters(int fraction, double fMin, double fMax);

class MixAnalyzer {
public:
    void prepare(double sampleRate, int channels);  // allocates
    void reset();
    void process(const double* const* channelData, int frames);
    MixMeasurements measurements() const;
    double seconds() const { return static_cast<double>(frames_) / sampleRate_; }

private:
    void runSegment();
    double bandPower(const std::vector<double>& psd, double lo, double hi) const;

    double sampleRate_ = 48000.0;
    int channels_ = 2;
    long long frames_ = 0;
    LoudnessMeter loud_;
    TruePeakMeter tp_;

    // Welch: ring of the last nperseg samples per channel, a segment every nperseg/2
    int nperseg_ = 32768;
    Fft fft_;
    std::vector<double> window_;
    double windowPower_ = 0.0;
    std::vector<std::vector<double>> ring_;  // channels_ (+1 for mid when stereo)
    long long ringPos_ = 0, sinceSegment_ = 0;
    long long segments_ = 0;
    std::vector<std::vector<double>> acc_;   // |X|^2 sums: per channel, then mid
    std::vector<std::complex<double>> work_;

    // levels and defects
    std::vector<double> sum_;                 // DC
    std::vector<int> run_;                    // current clip run per channel
    long long clips_ = 0;

    // stereo
    std::array<Cascade, 2> lowLp_;
    double lowLL_ = 0, lowRR_ = 0, lowLR_ = 0, LL_ = 0, RR_ = 0, LR_ = 0;
    long long subIndex_ = 0, nextBound_ = 0, lastBound_ = 0;
    std::array<double, 3> subSum_{};
    std::array<std::array<double, 3>, 4> subRing_{};
    std::array<long long, 4> subLen_{};
    long long windows_ = 0, negative_ = 0;
};

// ----------------------------------------------------------- diagnosis
enum class Severity { high = 0, medium = 1, low = 2 };

enum class CorrectionType { none, peakingEq, highShelf, highpass, dcRemove, bassMono };

struct Correction {
    CorrectionType type = CorrectionType::none;
    double freqHz = 0, gainDb = 0, q = 0.707;
    int order = 0;
    double amount = 1.0;
};

struct MixIssue {
    std::string type;  // boom, mud, boxy, harsh, dull, rumble, wide_low_end, phase, dc_offset, clipping, over_compression
    Severity severity = Severity::low;
    double measured = 0, threshold = 0;
    double freqLowHz = 0, freqHighHz = 0;  // 0 when not a frequency issue
    Correction correction;
};

struct DiagnosisSettings {
    double trendMinHz = 35.0, boomDb = 4.0, mudDb = 3.0, boxyDb = 3.0, harshDb = 3.0, dullDb = -4.5;
    double rumbleShareDb = -25.0, lowBandCorrelation = 0.5, dcOffsetDbfs = -60.0;
    double overCompressedPlrDb = 8.0, overCompressedLraLu = 4.0;
};

struct MixDiagnosis {
    double bandwidthLimitHz = 0;
    std::vector<std::optional<double>> trendDbfs, deviationDb;
    std::vector<MixIssue> issues;  // sorted by severity then type, as the Lab does
};

MixDiagnosis diagnoseMix(const MixMeasurements& m, const DiagnosisSettings& s = {});
double roundFrequency(double f);

} // namespace souq
