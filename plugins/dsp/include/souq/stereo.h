// Mid/side tools for real time.
//
// Mono bass: the Lab removes side content below the crossover with a zero-phase
// low-pass (filtfilt of a 4th-order Butterworth, i.e. |H|^2), which needs the whole
// file. In real time we split with a Linkwitz-Riley 8th-order crossover, whose
// low-pass has the same magnitude |H|^2, and run mid and side through the same
// crossover so they keep the same phase and the image does not move:
//   mid'  = LP(mid) + HP(mid)                      (allpass)
//   side' = HP(side) + (1 - amount) * LP(side)
// Width scales the side signal (0 = mono, 1 = unchanged, 2 = twice as wide).
#pragma once

#include "souq/biquad.h"

namespace souq {

class StereoTools {
public:
    void prepare(double sampleRate);
    void setBassMono(double freqHz, double amount);  // amount 0 = off
    void setWidth(double width) { width_ = width; }
    void reset();
    void process(double* left, double* right, int frames);

private:
    void design();
    double sampleRate_ = 48000.0, freq_ = 120.0, amount_ = 0.0, width_ = 1.0;
    Cascade midLp_, midHp_, sideLp_, sideHp_;
};

} // namespace souq
