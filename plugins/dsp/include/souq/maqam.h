// Maqam tunings for the SouqSound instruments: which keys sound a quarter tone low.
// On an oriental keyboard the player picks a maqam and a tonic; the keys of the
// "half-flat" degrees then sound 50 cents lower (e.g. Rast on C: E and B half-flat).
// Offsets are given per pitch class relative to the tonic, in cents.
#pragma once

#include <array>

namespace souq {

enum class Maqam { equal = 0, rast, bayati, saba, sikah, hijaz, nahawand, kurd, ajam, count };

struct MaqamInfo {
    const char* slug;
    const char* name;         // shown in the plugins (latin transcription)
    std::array<double, 12> cents;  // offset of each pitch class above the tonic
    std::array<bool, 12> inScale;  // degrees of the maqam's first jins + upper jins (for the display)
};

const MaqamInfo& maqamInfo(Maqam m);

// Offset in cents of a MIDI note for a maqam on a tonic (0 = C .. 11 = B).
double maqamCents(Maqam m, int tonic, int midiNote);

// Frequency of a MIDI note with the maqam's offsets and a pitch bend in semitones.
double maqamFrequency(Maqam m, int tonic, double midiNote, double bendSemitones = 0.0);

} // namespace souq
