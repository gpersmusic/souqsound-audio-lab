// Biquad filters, same designs as packages/dsp/src/souqlab_dsp/process/filters.py:
// RBJ Audio EQ Cookbook peaking and shelves, Butterworth high/low-pass as cascaded sections.
// Real-time safe: no allocation after prepare.
#pragma once

#include <array>
#include <vector>

namespace souq {

struct BiquadCoefs {
    // y = b0 x + b1 x1 + b2 x2 - a1 y1 - a2 y2 (a0 normalised to 1)
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
};

BiquadCoefs peaking(double freqHz, double gainDb, double q, double sampleRate);
BiquadCoefs lowShelf(double freqHz, double gainDb, double sampleRate, double slope = 1.0);
BiquadCoefs highShelf(double freqHz, double gainDb, double sampleRate, double slope = 1.0);

enum class PassKind { lowpass, highpass };
// Butterworth of the given order (1..8) as second-order sections (a first-order
// section is stored as a biquad with b2 = a2 = 0).
std::vector<BiquadCoefs> butterworth(PassKind kind, double freqHz, int order, double sampleRate);

// Transposed direct form II, one state per channel.
class Biquad {
public:
    void setCoefs(const BiquadCoefs& c) { c_ = c; }
    void reset() { s1_ = s2_ = 0.0; }
    inline double process(double x) {
        const double y = c_.b0 * x + s1_;
        s1_ = c_.b1 * x - c_.a1 * y + s2_;
        s2_ = c_.b2 * x - c_.a2 * y;
        return y;
    }
private:
    BiquadCoefs c_;
    double s1_ = 0, s2_ = 0;
};

// A cascade of sections applied to one channel.
class Cascade {
public:
    void setSections(const std::vector<BiquadCoefs>& sections);
    // replaces one section's coefficients, keeping its state (no allocation)
    void setSection(size_t i, const BiquadCoefs& c) { if (i < stages_.size()) stages_[i].setCoefs(c); }
    void reset();
    inline double process(double x) {
        for (auto& s : stages_) x = s.process(x);
        return x;
    }
private:
    std::vector<Biquad> stages_;
};

} // namespace souq
