// SouqSound Pads: evolving textures made of grains (no samples). Five sources are
// synthesised when the engine is prepared (voice, strings, glass, breath, night); each
// note plays clouds of short grains taken from its source, resampled to the note's
// pitch (maqam-tuned), with drifting position, spray and stereo spread.
//   mood     - dark .. bright: filter, an octave below in the dark, sparkles above in the light
//   shimmer  - a reverb whose feedback goes through an octave-up pitch shifter
// The reverb is a 4-line feedback delay network with damping.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "souq/maqam.h"
#include "souq/synth.h"

namespace souq {

enum class PadsTexture { voice = 0, strings, glass, breath, night, count };

struct PadsParams {
    PadsTexture texture = PadsTexture::voice;
    Maqam maqam = Maqam::equal;
    int tonic = 0;
    double mood = 0.5;      // 0 dark .. 1 bright
    double motion = 0.4;    // 0..1 drift of the grains through the source, pitch jitter
    double density = 0.5;   // 0..1 (8..60 grains per second)
    double size = 0.5;      // 0..1 (40..400 ms grains)
    double spray = 0.3;     // 0..1 random spread of the grain positions
    double shimmer = 0.0;   // 0..1
    double reverb = 0.4;    // 0..1 mix and size
    double attack = 0.4;    // 0..1 (10 ms .. 4 s)
    double release = 0.5;   // 0..1 (50 ms .. 6 s)
    double volumeDb = -6.0;
};

struct PadsPreset {
    const char* name;
    PadsParams p;
};
extern const std::array<PadsPreset, 12> kPadsPresets;

class PadsEngine {
public:
    static constexpr int kVoices = 8;
    static constexpr int kGrains = 24;
    void prepare(double sampleRate);  // builds the sources (not for the audio thread)
    void reset();
    void set(const PadsParams& p);
    void noteOn(int note, double velocity);
    void noteOff(int note);
    void allNotesOff();
    void setPitchBend(double semitones) { bend_ = semitones; }
    void setModWheel(double v) { modWheel_ = v; }
    void setSustain(bool down);
    void render(float* left, float* right, int frames);  // adds (stereo)
    int activeVoices() const;
    static constexpr double kSourceHz = 130.8127826502993;  // C3: the sources' pitch

private:
    struct Grain {
        bool on = false;
        double pos = 0, rate = 1, k = 0, len = 1, gl = 1, gr = 1, gain = 1;
    };
    struct Voice {
        int note = -1;
        bool held = false, sustained = false;
        double velocity = 0, drift = 0, nextGrain = 0;
        long long order = 0;
        synth::Adsr amp;
        std::array<Grain, kGrains> grains{};
        synth::Svf fl, fr;
    };
    double rand01();
    void spawn(Voice& v, double freq);
    void buildSources();
    Voice* freeVoice();

    double sr_ = 48000.0;
    PadsParams p_;
    std::array<std::vector<float>, static_cast<size_t>(PadsTexture::count)> sources_;
    std::array<Voice, kVoices> voices_{};
    long long counter_ = 0;
    double bend_ = 0.0, modWheel_ = 0.0;
    bool sustain_ = false;
    uint32_t rng_ = 0x1b873593u;

    // reverb: input diffusers, 4-line FDN, octave-up shifter in the loop (shimmer)
    std::array<std::vector<float>, 4> fdn_;
    std::array<int, 4> fdnLen_{}, fdnPos_{};
    std::array<double, 4> damp_{};
    std::array<std::vector<float>, 2> diff_;
    std::array<int, 2> diffLen_{}, diffPos_{};
    std::vector<float> shift_;
    int shiftPos_ = 0;
    double shiftPhase_ = 0.0, shimmerFb_ = 0.0, shLow_ = 0.0, shDc_ = 0.0;
};

} // namespace souq
