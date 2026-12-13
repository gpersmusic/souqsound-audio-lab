// SouqSound Chop: a sampler that cuts a sound into slices and plays them.
//   pads mode   - the slices sit on the pads / keys from C1 (MIDI 36) upward
//   keys mode   - one slice (or the whole sound) is played chromatically, maqam-tuned,
//                 the root being C3 (MIDI 60)
// Slicing finds the attacks (onsets) or cuts a grid of equal parts. Each slice has
// its own pitch, direction, stretch, filter and level.
// "Formants kept" plays with PSOLA: grains one pitch period long are taken from the
// sound at its own speed and laid at the new pitch's period, so a voice keeps its
// vowels when it goes up or down, and stretch changes the length, not the pitch.
// "Classic" plays faster or slower like a tape (pitch and formants move together).
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "souq/maqam.h"
#include "souq/synth.h"

namespace souq {

enum class ChopMode { pads = 0, keys };
enum class ChopSlicing { onsets = 0, grid4, grid8, grid16 };

struct ChopSlice {
    int start = 0, end = 0;  // in samples of the loaded sound
    bool reverse = false;
    double semitones = 0.0;  // -24..24
    double stretch = 1.0;    // 0.5..2 (formants kept only)
    double filter = 0.0;     // -1 low-pass .. 0 off .. 1 high-pass
    double gainDb = 0.0;
};

struct ChopParams {
    ChopMode mode = ChopMode::pads;
    bool formant = true;   // PSOLA (formants kept) or classic resampling
    bool gate = false;     // pads: false = one-shot (the slice plays to its end)
    int keysSlice = -1;    // keys mode: the slice played (-1 = the whole sound)
    Maqam maqam = Maqam::equal;
    int tonic = 0;
    double attack = 0.0;   // 0..1 (0..200 ms)
    double release = 0.2;  // 0..1 (5 ms..2 s)
    double volumeDb = -3.0;
};

class ChopEngine {
public:
    static constexpr int kVoices = 12;
    static constexpr int kMaxSlices = 16;

    void prepare(double sampleRate);
    void reset();
    // copies the sound (mono or stereo) and analyses its pitch periods; not for the audio thread
    void setSample(const float* left, const float* right, int frames, double sampleRate);
    bool hasSample() const { return frames_ > 0; }
    int sampleFrames() const { return frames_; }
    double sampleRate() const { return sampleSr_; }
    const std::vector<float>& channel(int c) const { return c == 0 ? left_ : right_; }

    // cuts the sound: onsets with a sensitivity 0..1, or an equal grid; keeps per-slice settings by index
    void slice(ChopSlicing how, double sensitivity);
    int sliceCount() const { return static_cast<int>(slices_.size()); }
    const ChopSlice& sliceAt(int i) const { return slices_[static_cast<size_t>(i)]; }
    void setSlice(int i, const ChopSlice& s);
    void setSliceStart(int i, int start);  // moves a cut (and the end of the slice before)
    // restores saved slices (cuts must rise inside the sound); returns false and keeps the current ones otherwise
    bool setSlices(const std::vector<ChopSlice>& slices);

    void set(const ChopParams& p);
    void noteOn(int note, double velocity);
    void noteOff(int note);
    void allNotesOff();
    void setPitchBend(double semitones) { bend_ = semitones; }
    void render(float* left, float* right, int frames);  // adds (stereo)
    int activeVoices() const;
    // play position of the most recent voice, in samples of the sound (-1 when silent)
    int playhead() const;

private:
    struct Grain {
        bool on = false;
        double center = 0, k = 0, len = 0;  // source center, progress and length (source samples)
    };
    struct Voice {
        bool active = false, held = false, releasing = false;
        int note = -1, slice = -1;
        long long order = 0;
        double vel = 0, ratio = 1, pos = 0, env = 0, gain = 1;
        double nextGrain = 0;  // output samples until the next grain
        double lastCenter = -1;  // where the last grain was taken
        int dir = 1, start = 0, end = 0;
        std::array<Grain, 6> grains{};
        synth::Svf fl, fr;
    };
    double periodAt(double pos) const;
    double read(const std::vector<float>& ch, double pos) const;
    void startVoice(Voice& v, int note, int slice, double ratio, double vel);
    void renderVoice(Voice& v, double& l, double& r);

    double sr_ = 48000.0, sampleSr_ = 48000.0;
    std::vector<float> left_, right_;
    std::vector<float> periods_;  // pitch period (source samples) per analysis hop, 0 = unvoiced
    int frames_ = 0;
    static constexpr int kHop = 256;
    std::vector<ChopSlice> slices_;
    ChopParams p_;
    std::array<Voice, kVoices> voices_{};
    long long counter_ = 0;
    double bend_ = 0.0;
};

// A short phrase synthesised with the Beats and Keys engines, so the sampler makes
// sound before the user loads anything. Stereo, interleaved per channel in `left`/`right`.
void chopDemoSound(double sampleRate, std::vector<float>& left, std::vector<float>& right);

} // namespace souq
