// SouqSound Vocal Styles: a complete vocal chain in one plugin.
//   pitch correction (YIN detection, two-tap delay-line shifter, notes of a key and scale)
//   -> high-pass -> de-esser -> presence and air EQ -> compressor -> warmth (soft saturation)
//   -> doubles (two modulated voices, left and right) -> tempo delay and reverb sends
// Seven styles set the knobs and the fixed voicing behind them. The style names are
// descriptive: none uses an artist's name or voice.
// Real-time safe after prepare(): no allocation in set() or process().
#pragma once

#include <array>
#include <cmath>
#include <vector>

#include "souq/biquad.h"
#include "souq/compressor.h"

namespace souq {

// ------------------------------------------------------------------ pitch
class PitchDetector {
public:
    void prepare(double sampleRate);
    void reset();
    // feeds one input sample; returns true when a new estimate is ready
    bool push(double x);
    double frequencyHz() const { return freq_; }   // 0 when unvoiced
    double clarity() const { return clarity_; }    // 1 - YIN aperiodicity of the last estimate

private:
    void estimate();
    double sampleRate_ = 48000.0, rate_ = 12000.0;
    int decim_ = 4, phase_ = 0, hop_ = 64, sinceHop_ = 0;
    Cascade lp_;
    static constexpr int kWin = 512;
    std::array<double, kWin> ring_{};
    int pos_ = 0;
    long long filled_ = 0;
    std::array<double, kWin> d_{};
    double freq_ = 0.0, clarity_ = 0.0;
};

enum class Scale { chromatic = 0, major, minor, harmonicMinor, hijaz, minorPentatonic, count };
// nearest note of the scale to `midi` (fractional), as a MIDI number
double nearestScaleNote(double midi, int key, Scale scale);
inline double hzToMidi(double hz) { return 69.0 + 12.0 * std::log2(hz / 440.0); }

class PitchShifter {
public:
    void prepare(double sampleRate);
    void reset();
    void setRatio(double r) { ratio_ = r; }
    // when inactive the output is the input delayed by latency(); switching is click-free
    void setActive(bool on);
    double process(double x);
    int latency() const { return latency_; }

private:
    double read(double delay) const;
    std::vector<double> buf_;
    int mask_ = 0, pos_ = 0, latency_ = 0;
    double window_ = 1200.0, base_ = 2.0, phase_ = 0.0, ratio_ = 1.0;
    bool active_ = false;
    double mixShift_ = 0.0, fadeStep_ = 0.0;
};

// ------------------------------------------------------------------ effects
class DeEsser {
public:
    void prepare(double sampleRate);
    void reset();
    void setAmount(double a);  // 0 = off, 1 = strong
    double process(double x);
    double reductionDb() const { return grDb_; }

private:
    double sampleRate_ = 48000.0, thresholdDb_ = 0.0, amount_ = 0.0, env_ = 0.0, grDb_ = 0.0, att_ = 0, rel_ = 0;
    Cascade lp_, hp_, detect_;
};

class Freeverb {
public:
    void prepare(double sampleRate);
    void reset();
    void set(double size, double damping);  // 0..1
    void process(double in, double& outL, double& outR);

private:
    struct Comb {
        std::vector<double> buf; int pos = 0; double store = 0;
        double run(double x, double fb, double damp);
    };
    struct Allpass {
        std::vector<double> buf; int pos = 0;
        double run(double x);
    };
    std::array<Comb, 8> combL_, combR_;
    std::array<Allpass, 4> apL_, apR_;
    double feedback_ = 0.84, damp_ = 0.2;
};

class TempoDelay {
public:
    void prepare(double sampleRate, double maxSeconds = 3.0);
    void reset();
    void set(double seconds, double feedback, bool pingPong);
    void process(double in, double& outL, double& outR);

private:
    std::vector<double> l_, r_;
    int size_ = 0, pos_ = 0;
    double delay_ = 0.25, feedback_ = 0.3, current_ = 0.0, sampleRate_ = 48000.0;
    bool ping_ = false;
    Biquad hpL_, hpR_, lpL_, lpR_;
};

// ------------------------------------------------------------------ styles
struct VocalStyle {
    const char* name;
    double tune, doubles, delay, space, warmth, deess;  // the big knobs' starting values (0..1)
    Scale scale;                                         // suggested scale
    double compThresholdDb, compRatio;
    double presenceHz, presenceDb, airDb, lowCutHz;
    double delayBeats, delayFeedback;
    bool pingPong;
    double reverbSize, reverbDamping, predelayMs;
};
extern const std::array<VocalStyle, 7> kVocalStyles;

struct VocalSettings {
    int style = 0;
    int key = 9;                 // 0 = C ... 9 = A
    Scale scale = Scale::minor;
    double tune = 0.7, doubles = 0.3, delay = 0.3, space = 0.4, warmth = 0.3, deess = 0.5;
    double mix = 1.0, outputDb = 0.0;
    double bpm = 120.0;
};

class VocalChain {
public:
    void prepare(double sampleRate);
    void reset();
    void set(const VocalSettings& s);
    // in: one or two channels; out: always two channels (may alias the input)
    void process(const double* const* in, int inChannels, double* outL, double* outR, int frames);
    int latencySamples() const { return shifter_.latency(); }
    double detectedHz() const { return detected_; }
    double targetMidi() const { return target_; }
    double correctionCents() const { return corrSemis_ * 100.0; }

private:
    double sampleRate_ = 48000.0;
    VocalSettings s_;
    PitchDetector detector_;
    PitchShifter shifter_;
    double detected_ = 0.0, target_ = 0.0, corrSemis_ = 0.0, retuneCoef_ = 0.0;
    int unvoicedHops_ = 0;
    Cascade hpf_, presence_, air_;
    std::array<BiquadCoefs, 7> hpfCoefs_{};
    DeEsser deesser_;
    Compressor comp_;
    double makeup_ = 1.0, drive_ = 1.0, satMix_ = 0.0, satNorm_ = 1.0;
    // doubles
    std::vector<double> dbl_;
    int dblMask_ = 0, dblPos_ = 0;
    double lfo1_ = 0, lfo2_ = 0, lfoStep1_ = 0, lfoStep2_ = 0;
    Biquad dblLpL_, dblLpR_;
    // sends
    TempoDelay delay_;
    Freeverb reverb_;
    std::vector<double> pre_;
    int preMask_ = 0, prePos_ = 0, preDelay_ = 0;
    Biquad revHp_;
    // dry, delayed by the latency for the mix knob
    std::vector<double> dryL_, dryR_;
    int dryPos_ = 0;
    double outGain_ = 1.0;
};

// ------------------------------------------------------------------ learn
// Listens to a vocal take and describes it: key and scale (pitch-class profile matched
// against major, minor, harmonic minor and hijaz templates), range, how sung or rapped it
// is (note lengths), how far it drifts from the notes, brightness and sibilance. From that
// it ranks the styles and proposes settings. Real-time safe after prepare().
struct VocalProfile {
    bool valid = false;
    double voicedSeconds = 0.0;
    int key = 9;
    Scale scale = Scale::minor;
    double keyConfidence = 0.0;    // 0..1
    double lowMidi = 0.0, highMidi = 0.0;  // 5th and 95th percentiles
    double sustainSeconds = 0.0;   // mean length of a held note
    double driftCents = 0.0;       // mean distance to the nearest semitone
    double brightness = 0.0;       // 0 dark .. 1 bright
    double sibilance = 0.0;        // 0 .. 1
    std::array<double, 7> styleMatch{};  // 0..1, same order as kVocalStyles
    std::array<int, 3> best{{0, 1, 2}};
    // settings proposed for a style, from what was heard
    VocalSettings settingsFor(int style) const;
};

class VocalAnalyzer {
public:
    static constexpr double kTargetSeconds = 8.0;  // voiced seconds needed for a full analysis
    void prepare(double sampleRate);
    void reset();
    void push(const double* mono, int frames);
    double voicedSeconds() const { return voicedHops_ * hopSeconds_; }
    double progress() const { return std::min(1.0, voicedSeconds() / kTargetSeconds); }
    VocalProfile result() const;

private:
    void notePitch(double hz, double clarity);
    double sampleRate_ = 48000.0, hopSeconds_ = 64.0 / 12000.0;
    PitchDetector detector_;
    std::array<double, 12> chroma_{};
    std::vector<float> midis_;  // reserved in prepare()
    size_t nMidis_ = 0;
    long long voicedHops_ = 0, segments_ = 0;
    double segNote_ = -100.0, driftSum_ = 0.0;
    Cascade midBand_, highBand_;
    double midE_ = 0.0, highE_ = 0.0, envHigh_ = 0.0, envMid_ = 0.0, envCoef_ = 0.0;
    long long sibSamples_ = 0, loudSamples_ = 0;
};

} // namespace souq
