// SouqSound Synth: a modern subtractive synth for trap, raï, Arabic pop and afro.
// Two oscillators that morph sine > triangle > saw > square, with unison; a sub
// oscillator an octave below; noise; a resonant low-pass with its envelope; chorus,
// ping-pong delay and drive. Four macros move several settings at once:
//   colour   - filter cutoff and envelope
//   motion   - LFO on the filter and the pitch, chorus
//   space    - delay and reverb (the reverb is in the plugin)
//   energy   - drive and unison spread
// Every note follows the chosen maqam (quarter tones); mono mode glides legato.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "souq/maqam.h"
#include "souq/synth.h"

namespace souq {

struct SynthParams {
    double shape1 = 2.0;    // 0 sine, 1 triangle, 2 saw, 3 square (in between: a morph)
    double shape2 = 3.0;
    double semis2 = 0.0;    // osc 2 transposition, -24..24
    double mix2 = 0.5;      // 0..1 level of osc 2
    double detune = 0.15;   // 0..1 osc 2 detune and unison spread (0..40 cents)
    int unison = 1;         // 1..5 copies of each oscillator, spread in stereo
    double sub = 0.0;       // 0..1
    double noise = 0.0;     // 0..1
    double cutoff = 0.7;    // 0..1 (40 Hz .. 18 kHz)
    double resonance = 0.2; // 0..1
    double filterEnv = 0.3; // -1..1
    double attack = 0.0, decay = 0.4, sustain = 0.7, release = 0.25;  // 0..1
    double glide = 0.0;     // 0..1 (0..500 ms)
    bool mono = false;
    Maqam maqam = Maqam::equal;
    int tonic = 0;
    std::array<double, 4> macros{0.5, 0.0, 0.0, 0.0};  // colour, motion, space, energy
    double volumeDb = -8.0;
};

struct SynthPreset {
    const char* name;
    const char* style;
    SynthParams p;
};
extern const std::array<SynthPreset, 16> kSynthPresets;

class SynthEngine {
public:
    static constexpr int kVoices = 8;
    static constexpr int kUnison = 5;
    void prepare(double sampleRate);
    void reset();
    void set(const SynthParams& p);
    void noteOn(int note, double velocity);
    void noteOff(int note);
    void allNotesOff();
    void setPitchBend(double semitones) { bend_ = semitones; }
    void setModWheel(double v) { modWheel_ = v; }
    void setSustain(bool down);
    void render(float* left, float* right, int frames);  // adds (stereo)
    int activeVoices() const;

private:
    struct Voice {
        int note = -1;
        bool held = false, sustained = false;
        double velocity = 0, pos = 0, target = 0;
        long long order = 0;
        synth::Adsr amp, mod;
        std::array<synth::Phasor, kUnison> o1{}, o2{};
        synth::Phasor sub;
        synth::Svf fl, fr;
    };
    void startVoice(Voice& v, int note, double velocity, bool legato);
    void applyEnvelopes(Voice& v);
    Voice* freeVoice();
    double osc(double phase, double dt, double shape) const;
    double noise();

    double sr_ = 48000.0;
    SynthParams p_;
    std::array<Voice, kVoices> voices_{};
    long long counter_ = 0;
    double bend_ = 0.0, modWheel_ = 0.0, lfo_ = 0.0, lastNote_ = -1.0;
    bool sustain_ = false;
    std::array<int, 16> monoStack_{};
    int monoCount_ = 0;
    uint32_t rng_ = 0x6c8e9cf5u;
    synth::Chorus chorus_;
    std::vector<float> delayL_, delayR_;
    int delayPos_ = 0;
};

} // namespace souq
