// The SouqSound Master chain, shared by the plugin and the test tool:
//   input trim -> DC removal -> 25 Hz high-pass -> mono bass / width
//   -> glue compressor -> tone shelves -> loudness gain -> true-peak limiter
// plus loudness meters on the raw input, before the limiter and on the output,
// and the "learn" step that turns those measurements into new settings.
#pragma once

#include <array>
#include <optional>

#include "souq/biquad.h"
#include "souq/compressor.h"
#include "souq/limiter.h"
#include "souq/loudness.h"
#include "souq/profiles.h"
#include "souq/stereo.h"
#include "souq/truepeak.h"

namespace souq {

inline constexpr double kWorkingLufs = -18.0;  // master.py WORKING_LUFS

struct MasterSettings {
    int profile = 0;
    double inputTrimDb = 0.0;
    double glue = 1.0;
    double width = 1.0;
    double loudnessDb = 4.0;
    double ceilingDbtp = -1.0;
    // 0..1 macro. 0.5 is the profile exactly (the Lab's chain). Above, more glue, a lower
    // threshold, more low end and air, and a louder target; below, a lighter touch.
    double intensity = 0.5;
};

// The loudness target of a profile at a given intensity (+-2 LU around the profile's).
double targetLufsFor(int profile, double intensity);

class MasterChain {
public:
    void prepare(double sampleRate, int channels, int maxBlock);  // allocates
    void set(const MasterSettings& s);  // no allocation
    void resetMeters();
    // in place, `channels` arrays of doubles
    void process(double* const* channels, int numChannels, int frames);
    int latencySamples() const { return limiter_.latencySamples(); }

    const LoudnessMeter& inputMeter() const { return in_; }
    const LoudnessMeter& preLimiterMeter() const { return pre_; }
    const LoudnessMeter& outputMeter() const { return out_; }
    const TruePeakMeter& truePeakMeter() const { return tp_; }
    double compressorGrDb() const { return comp_.gainReductionDb(); }
    double limiterGrDb() const { return limiter_.gainReductionDb(); }
    const MasterProfile& profile() const { return kProfiles[static_cast<size_t>(settings_.profile)]; }

private:
    double sampleRate_ = 48000.0;
    int channels_ = 2, lastProfile_ = -1;
    double lastIntensity_ = -1.0;
    MasterSettings settings_;
    // gains ramp over ~50 ms so the automatic mode never clicks
    double trimGain_ = 1.0, loudGain_ = 1.0, gainCoef_ = 0.0;
    bool snapGains_ = true;
    std::array<Cascade, 2> dc_, hp_, lowShelf_, highShelf_;
    StereoTools stereo_;
    Compressor comp_;
    TruePeakLimiter limiter_;
    LoudnessMeter in_, pre_, out_;
    TruePeakMeter tp_;
};

// One learn pass: what was measured with `used` settings while the song played.
struct LearnMeasurement {
    double inputLufs, preLimiterLufs, outputLufs;  // integrated
};
// Memory of the previous pass, to refine the gain where the limiter bends the curve.
struct LearnHistory {
    bool valid = false;
    double trimDb = 0, loudnessDb = 0, outputLufs = 0;
};
struct LearnResult {
    double inputTrimDb, loudnessDb;
    double gapLu;  // target - measured output of the pass that just ended
};

LearnResult learnStep(const MasterSettings& used, const LearnMeasurement& m, double targetLufs, LearnHistory& history);

} // namespace souq
