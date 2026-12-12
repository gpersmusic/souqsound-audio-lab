// SouqSound Room: the room correction measured in the Lab (packages/dsp room.py)
// applied to the monitoring. The Lab exports it as an Equalizer APO file
// (room.equalizer_apo): "Channel: L" / "Channel: R" / "Channel: all" blocks of
// "Filter n: ON PK Fc <f> Hz Gain <g> dB Q <q>" lines. The filters only cut.
#pragma once

#include <string>
#include <vector>

#include "souq/biquad.h"

namespace souq {

struct RoomFilter {
    double freqHz = 1000, gainDb = 0, q = 1;
};

struct RoomProfile {
    std::string name;                        // from the file name, set by the caller
    double preampDb = 0;
    std::vector<RoomFilter> left, right;     // "all" filters are copied into both
    bool empty() const { return left.empty() && right.empty(); }
};

// Parses the Lab's export (and any Equalizer APO file made of PK filters).
// Returns false when no filter was found.
bool parseEqualizerApo(const std::string& text, RoomProfile& out);

// Magnitude response in dB of a list of filters at the given frequency
double roomResponseDb(const std::vector<RoomFilter>& filters, double freqHz, double sampleRate, double amount = 1.0);

class RoomCorrection {
public:
    // allocates: call off the audio thread
    void prepare(double sampleRate, int channels, const RoomProfile& profile, double amount);
    void reset();
    void process(double* const* ch, int frames);

private:
    int channels_ = 2;
    double preampLin_ = 1.0;
    std::vector<Cascade> chains_;
};

} // namespace souq
