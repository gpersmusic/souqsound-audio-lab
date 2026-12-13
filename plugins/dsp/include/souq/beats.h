// SouqSound Beats: a drum machine for oriental and urban music, synthesised (no samples).
// Ten pads: kick, 808 bass, snare, clap, closed and open hats, and the percussion of
// the region: darbuka doum and tak, bendir (frame drum with its snares) and riq.
// Built-in grooves (maqsoum, baladi, saïdi, malfuf, chaabi 6/8, raï, trap, mahraganat)
// follow the host tempo; the 808 is tuned to the maqam and slides between notes.
#pragma once

#include <array>
#include <cstdint>

#include "souq/maqam.h"
#include "souq/synth.h"

namespace souq {

enum class BeatsPad { kick = 0, bass808, snare, clap, hatClosed, hatOpen, doum, tak, bendir, riq, count };
constexpr int kBeatsPads = static_cast<int>(BeatsPad::count);

enum class Groove { none = 0, maqsoum, baladi, saidi, malfuf, chaabi68, rai, trap, mahraganat, count };

struct GrooveInfo {
    const char* slug;
    const char* name;
    int steps;  // sixteenth notes per cycle (16 = one 4/4 bar, 12 = one 6/8 bar)
    // one row per pad: 'X' accent, 'x' normal, 'o' soft, '.' rest;
    // on the 808 row '5' and '8' play the fifth and the octave above the tonic
    std::array<const char*, kBeatsPads> rows;
};
const GrooveInfo& grooveInfo(Groove g);

// MIDI: 36 kick, 37 808 on the tonic, 38 snare, 39 clap, 42 closed hat, 46 open hat,
// 47 doum, 48 tak, 50 bendir, 51 riq. Notes 24..35 play the 808 at that pitch (maqam-tuned).
int beatsPadForNote(int note);
int beatsNoteForPad(int pad);

struct BeatsParams {
    Groove groove = Groove::maqsoum;
    Maqam maqam = Maqam::equal;
    int tonic = 0;          // 0 = C, the 808's note
    double tune = 0.0;      // semitones -12..12, every drum
    double decay = 0.5;     // 0..1 length of the drums and of the 808
    double punch = 0.5;     // 0..1 attack: kick pitch drop, snare snap, tak crack
    double swing = 0.0;     // 0..1 delays the off sixteenths (1 = triplet shuffle)
    double humanize = 0.1;  // 0..1 small random timing and velocity
    double drive = 0.2;     // 0..1 808 saturation and bus warmth
    double slide = 0.3;     // 0..1 808 glide when a note starts on a sounding one
    double volumeDb = -6.0;
    std::array<double, kBeatsPads> level{1, 1, 1, 1, 1, 1, 1, 1, 1, 1};  // 0..1.5 per pad
};

struct BeatsPreset {
    const char* name;
    BeatsParams p;
};
extern const std::array<BeatsPreset, 10> kBeatsPresets;

class BeatsEngine {
public:
    void prepare(double sampleRate);
    void reset();
    void set(const BeatsParams& p);
    void noteOn(int note, double velocity);  // pads and tuned 808 (velocity 0..1)
    void trigger(int pad, double velocity);
    void play808(double midiNote, double velocity);
    // transport, once per block: running = host playing (or the free-running Play),
    // ppq = position in quarter notes at the block start
    void setClock(bool running, double ppq, double bpm);
    // adds to the buffers (stereo)
    void render(float* left, float* right, int frames);
    int activeVoices() const;
    int currentStep() const { return running_ ? step_ : -1; }
    double padActivity(int pad) const { return voices_[static_cast<size_t>(pad)].flash; }

private:
    struct Mode {
        double phase = 0, freq = 0, amp = 0, coef = 1;
    };
    struct Voice {
        bool active = false;
        double vel = 0, t = 0, flash = 0;
        double freq = 0, from = 0, glide = 0, cur = 0;  // 808 / kick pitch
        double drop = 0;                               // pitch drop of a skin after the hit
        double phase = 0, amp = 0, ampCoef = 1;
        double noiseAmp = 0, noiseCoef = 1;
        std::array<Mode, 6> modes{};
        synth::Svf f1, f2;
        std::array<double, 6> hatPhase{};
    };
    struct Pending {
        int pad = -1;
        double vel = 0, note = 0;
        int wait = 0;
    };
    double noise();
    double renderVoice(int pad, Voice& v);
    void runSequencer();
    void schedule(int pad, double vel, double note, int wait);

    double sr_ = 48000.0;
    BeatsParams p_;
    std::array<Voice, kBeatsPads> voices_{};
    std::array<Pending, 32> pending_{};
    uint32_t rng_ = 0x9e3779b9u;
    bool running_ = false;
    double ppq_ = 0.0, bpm_ = 120.0;
    long long lastStep_ = -1;
    int step_ = -1;
};

} // namespace souq
