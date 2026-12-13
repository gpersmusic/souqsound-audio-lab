// SouqSound Keys: the keyboards of raï, chaabi and Arabic pop, synthesised (no samples).
//   organ      - the "orgue" of 80s/90s raï: additive drawbars, key click, vibrato
//   epiano     - electric piano: two-operator FM tine, bell on the attack
//   lead       - oriental lead (mezoued-style keyboard line): mono, glide, delayed vibrato
//   accordion  - musette reeds detuned against each other, bellows swell
// Every note follows the chosen maqam (quarter tones) and the pitch bend.
#pragma once

#include <array>

#include "souq/maqam.h"
#include "souq/synth.h"

namespace souq {

enum class KeysModel { organ = 0, epiano, lead, accordion, count };

struct KeysParams {
    KeysModel model = KeysModel::organ;
    Maqam maqam = Maqam::equal;
    int tonic = 0;          // 0 = C
    double tone = 0.5;      // 0..1 darker .. brighter
    double vibrato = 0.3;   // 0..1
    double glide = 0.2;     // 0..1 (lead: 0..350 ms; others: none)
    double motion = 0.3;    // 0..1 chorus / rotary feel
    double drive = 0.1;     // 0..1
    double attack = 0.0;    // 0..1 (0..800 ms extra)
    double release = 0.3;   // 0..1
    double volumeDb = -6.0;
};

struct KeysPreset {
    const char* name;
    KeysParams p;
};
extern const std::array<KeysPreset, 12> kKeysPresets;

class KeysEngine {
public:
    static constexpr int kVoices = 16;
    void prepare(double sampleRate);
    void reset();
    void set(const KeysParams& p);
    void noteOn(int note, double velocity);  // velocity 0..1
    void noteOff(int note);
    void allNotesOff();
    void setPitchBend(double semitones) { bend_ = semitones; }
    void setModWheel(double v) { modWheel_ = v; }  // adds vibrato
    void setSustain(bool down);
    // adds to the buffers (stereo)
    void render(float* left, float* right, int frames);
    int activeVoices() const;

private:
    struct Voice {
        int note = -1;
        bool held = false, sustained = false;
        double velocity = 0.0, pos = 0.0, target = 0.0;  // pos/target in MIDI notes (glide)
        long long age = 0, order = 0;
        synth::Adsr amp, mod;
        synth::Phasor ph[8];
        synth::Svf filter, formant;
        double vibPhase = 0.0;
    };
    void startVoice(Voice& v, int note, double velocity, bool legato);
    double renderVoice(Voice& v);
    void applyEnvelopes(Voice& v);
    Voice* freeVoice();

    double sr_ = 48000.0;
    KeysParams p_;
    std::array<Voice, kVoices> voices_{};
    long long counter_ = 0;
    double bend_ = 0.0, modWheel_ = 0.0;
    bool sustain_ = false;
    std::array<int, 16> monoStack_{};  // held keys, for the mono lead
    int monoCount_ = 0;
    synth::Chorus chorus_;
    double motionLfo_ = 0.0;
};

} // namespace souq
