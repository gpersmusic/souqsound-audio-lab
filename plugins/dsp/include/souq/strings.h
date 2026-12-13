// SouqSound Strings: plucked strings of the Maghreb, the Mashriq and Anatolia, made by
// physical modelling (no samples). Each string is a delay line closed by a damping
// filter (Karplus-Strong, extended): a pluck injects a shaped burst, the loop rings.
//   oud     - fretless lute, double courses, warm, deep bowl body
//   qanun   - plucked zither, triple courses, bright, long ring
//   saz     - long-neck lute (baglama), metallic, octave string on the course
//   guitar  - nylon guitar for raï and flamenco-tinged lines
// Tremolo re-plucks a held note with alternating strokes (risha / mezrap tremolo).
// Every note follows the chosen maqam (quarter tones) and the pitch bend.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "souq/maqam.h"
#include "souq/synth.h"

namespace souq {

enum class StringsModel { oud = 0, qanun, saz, guitar, count };

struct StringsParams {
    StringsModel model = StringsModel::oud;
    Maqam maqam = Maqam::equal;
    int tonic = 0;
    double tone = 0.5;     // 0..1 darker .. brighter pluck and string
    double body = 0.5;     // 0..1 resonance of the instrument's body
    double decay = 0.5;    // 0..1 how long a string rings
    double tremolo = 0.0;  // 0 off, else 6..18 strokes per second while held
    double vibrato = 0.2;  // 0..1 delayed vibrato (left hand)
    double width = 0.5;    // 0..1 detune and spread of the courses
    double drive = 0.0;    // 0..1
    double volumeDb = -6.0;
};

struct StringsPreset {
    const char* name;
    StringsParams p;
};
extern const std::array<StringsPreset, 12> kStringsPresets;

class StringsEngine {
public:
    static constexpr int kVoices = 12;
    static constexpr int kCourses = 3;
    void prepare(double sampleRate);
    void reset();
    void set(const StringsParams& p);
    void noteOn(int note, double velocity);
    void noteOff(int note);
    void allNotesOff();
    void setPitchBend(double semitones) { bend_ = semitones; }
    void setModWheel(double v) { modWheel_ = v; }
    void setSustain(bool down);
    void render(float* left, float* right, int frames);  // adds (stereo)
    int activeVoices() const;

private:
    struct Str {
        std::vector<float> buf;
        int w = 0;
        double prev = 0.0, cents = 0.0, octave = 1.0, level = 1.0, pan = 0.0;
        double ratio = 1.0, g = 0.99, gl = 1.0, gr = 1.0;  // per block: pitch ratio, loop gain, pan gains
    };
    struct Voice {
        int note = -1;
        bool active = false, held = false, sustained = false;
        double vel = 0.0, t = 0.0, env = 0.0, gain = 1.0, freq = 0.0, root = 0.0;
        long long order = 0;
        int strings = 0;
        std::array<Str, kCourses> s;
        std::vector<float> exc;
        int excLen = 0, excPos = 0;
        double tremPhase = 0.0, vibPhase = 0.0;
        int stroke = 0;
    };
    struct Model {
        int courses;
        double cents;      // detune of the outer courses
        double octaveLevel;  // saz: an octave string doubles the course
        double loopSmooth;   // 0.5 dark .. 0 bright
        double t60;          // ring time (s) at decay 0.5, middle register
        double releaseT60;   // ring time once the key is let go
        double pluckPos;     // where the string is plucked (fraction of its length)
        double excHz;        // brightness of the pluck
        std::array<double, 3> bodyHz, bodyQ, bodyGain;
    };
    static const Model& model(StringsModel m);
    void pluck(Voice& v, double vel, double brightness);
    void startVoice(Voice& v, int note, double vel);
    Voice* freeVoice();
    double noise();

    double sr_ = 48000.0;
    StringsParams p_;
    std::array<Voice, kVoices> voices_{};
    long long counter_ = 0;
    double bend_ = 0.0, modWheel_ = 0.0;
    bool sustain_ = false;
    uint32_t rng_ = 0x2545f491u;
    std::array<synth::Svf, 3> bodyL_{}, bodyR_{};
};

} // namespace souq
