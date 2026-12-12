#include "souq/stereo.h"

#include <cmath>

namespace souq {

void StereoTools::prepare(double sr) {
    sampleRate_ = sr;
    design();
    reset();
}

void StereoTools::setBassMono(double f, double amount) {
    const bool redesign = std::fabs(f - freq_) > 1e-9;
    freq_ = f;
    amount_ = amount;
    if (redesign) design();
}

void StereoTools::design() {
    auto twice = [](std::vector<BiquadCoefs> s) {
        auto d = s;
        d.insert(d.end(), s.begin(), s.end());
        return d;  // Butterworth squared = Linkwitz-Riley
    };
    const auto lp = twice(butterworth(PassKind::lowpass, freq_, 4, sampleRate_));
    const auto hp = twice(butterworth(PassKind::highpass, freq_, 4, sampleRate_));
    midLp_.setSections(lp);
    sideLp_.setSections(lp);
    midHp_.setSections(hp);
    sideHp_.setSections(hp);
}

void StereoTools::reset() {
    midLp_.reset();
    midHp_.reset();
    sideLp_.reset();
    sideHp_.reset();
}

void StereoTools::process(double* l, double* r, int frames) {
    const bool mono = amount_ > 0.0;
    for (int i = 0; i < frames; ++i) {
        double mid = 0.5 * (l[i] + r[i]);
        double side = 0.5 * (l[i] - r[i]);
        if (mono) {
            mid = midLp_.process(mid) + midHp_.process(mid);
            side = sideHp_.process(side) + (1.0 - amount_) * sideLp_.process(side);
        }
        side *= width_;
        l[i] = mid + side;
        r[i] = mid - side;
    }
}

} // namespace souq
