// Building blocks shared by the SouqSound instruments: band-limited oscillators,
// a state-variable filter, envelopes, a stereo chorus and a soft clipper.
// Header-only, no allocation after prepare(), safe on the audio thread.
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace souq::synth {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;

// PolyBLEP residual for a phase in [0, 1) and an increment dt
inline double polyBlep(double t, double dt) {
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0;
    }
    if (t > 1.0 - dt) {
        t = (t - 1.0) / dt;
        return t * t + t + t + 1.0;
    }
    return 0.0;
}

struct Phasor {
    double phase = 0.0;
    double next(double dt) {
        const double p = phase;
        phase += dt;
        if (phase >= 1.0) phase -= std::floor(phase);
        return p;
    }
};

inline double sawBlep(double phase, double dt) { return 2.0 * phase - 1.0 - polyBlep(phase, dt); }

inline double pulseBlep(double phase, double dt, double width) {
    double v = phase < width ? 1.0 : -1.0;
    v += polyBlep(phase, dt);
    double t2 = phase - width;
    if (t2 < 0.0) t2 += 1.0;
    v -= polyBlep(t2, dt);
    return v;
}

// Topology-preserving state-variable filter (Zavalishin): low, band and high outputs
struct Svf {
    double ic1 = 0, ic2 = 0;
    double low = 0, band = 0, high = 0;
    void reset() { ic1 = ic2 = low = band = high = 0; }
    void process(double x, double cutoff, double q, double sr) {
        cutoff = std::clamp(cutoff, 10.0, sr * 0.45);
        const double g = std::tan(kPi * cutoff / sr), k = 1.0 / std::max(0.05, q);
        const double a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const double v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0 * v1 - ic1;
        ic2 = 2.0 * v2 - ic2;
        low = v2;
        band = v1;
        high = x - k * v1 - v2;
    }
};

// Linear attack, exponential decay / release envelope
struct Adsr {
    enum class Stage { idle, attack, decay, sustain, release };
    Stage stage = Stage::idle;
    double value = 0.0;
    double attackStep = 1.0, decayCoef = 0.0, releaseCoef = 0.0, sustain = 1.0;
    void set(double sr, double attackS, double decayS, double sustainLevel, double releaseS) {
        attackStep = 1.0 / std::max(1.0, attackS * sr);
        // decay and release times are to -60 dB
        decayCoef = std::exp(-6.9 / std::max(1.0, decayS * sr));
        releaseCoef = std::exp(-6.9 / std::max(1.0, releaseS * sr));
        sustain = sustainLevel;
    }
    void on() { stage = Stage::attack; }
    void off() { if (stage != Stage::idle) stage = Stage::release; }
    void kill() { stage = Stage::idle; value = 0.0; }
    bool active() const { return stage != Stage::idle; }
    double next() {
        switch (stage) {
            case Stage::idle: return 0.0;
            case Stage::attack:
                value += attackStep;
                if (value >= 1.0) { value = 1.0; stage = Stage::decay; }
                break;
            case Stage::decay:
                value = sustain + (value - sustain) * decayCoef;
                if (std::fabs(value - sustain) < 1e-4) { value = sustain; stage = Stage::sustain; }
                break;
            case Stage::sustain: value = sustain; break;
            case Stage::release:
                value *= releaseCoef;
                if (value < 1e-5) { value = 0.0; stage = Stage::idle; }
                break;
        }
        return value;
    }
};

// Stereo chorus: two modulated delay lines in quadrature
class Chorus {
public:
    void prepare(double sr) {
        sr_ = sr;
        buf_.assign(static_cast<size_t>(sr * 0.05) + 4, 0.0);
        pos_ = 0;
        lfo_ = 0;
    }
    void reset() { std::fill(buf_.begin(), buf_.end(), 0.0); }
    // depth 0..1, rate in Hz; writes a stereo pair from a mono input
    void process(double in, double depth, double rate, double& l, double& r) {
        if (buf_.empty()) { l = r = in; return; }
        buf_[pos_] = in;
        lfo_ += rate / sr_;
        if (lfo_ >= 1.0) lfo_ -= 1.0;
        const double base = 0.007 * sr_, sw = 0.004 * sr_ * depth;
        l = in * (1.0 - 0.5 * depth) + 0.5 * depth * tap(base + sw * std::sin(kTwoPi * lfo_));
        r = in * (1.0 - 0.5 * depth) + 0.5 * depth * tap(base + sw * std::cos(kTwoPi * lfo_));
        pos_ = (pos_ + 1) % buf_.size();
    }

private:
    double tap(double delay) const {
        const double rp = static_cast<double>(pos_) - delay + static_cast<double>(buf_.size());
        const size_t i0 = static_cast<size_t>(rp) % buf_.size(), i1 = (i0 + 1) % buf_.size();
        const double f = rp - std::floor(rp);
        return buf_[i0] * (1.0 - f) + buf_[i1] * f;
    }
    double sr_ = 48000.0, lfo_ = 0.0;
    std::vector<double> buf_;
    size_t pos_ = 0;
};

// Soft clip, drive 0..1: more drive is warmer and a little louder (sqrt of the gain)
inline double softClip(double x, double drive) {
    if (drive <= 1e-4) return x;
    const double g = 1.0 + 8.0 * drive;
    return std::tanh(x * g) / std::sqrt(g);
}

// One-pole smoother for parameters
struct Smooth {
    double value = 0.0, coef = 0.0;
    void prepare(double sr, double seconds, double start) { coef = std::exp(-1.0 / std::max(1.0, seconds * sr)); value = start; }
    double next(double target) { value = target + (value - target) * coef; return value; }
};

} // namespace souq::synth
