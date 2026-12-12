#include "souq/biquad.h"

#include <cmath>
#include <complex>
#include <stdexcept>

namespace souq {

namespace {
constexpr double kPi = 3.14159265358979323846;

BiquadCoefs normalise(double b0, double b1, double b2, double a0, double a1, double a2) {
    return {b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0};
}

void checkFreq(double f, double sr) {
    if (!(f > 0.0 && f < sr * 0.5 * 0.98))
        throw std::invalid_argument("filter frequency out of range for this sample rate");
}
} // namespace

BiquadCoefs peaking(double f, double gainDb, double q, double sr) {
    checkFreq(f, sr);
    if (gainDb == 0.0) return {};
    const double a = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * f / sr;
    const double alpha = std::sin(w0) / (2.0 * q);
    const double cw = std::cos(w0);
    return normalise(1 + alpha * a, -2 * cw, 1 - alpha * a, 1 + alpha / a, -2 * cw, 1 - alpha / a);
}

static BiquadCoefs shelf(bool low, double f, double gainDb, double sr, double slope) {
    checkFreq(f, sr);
    if (gainDb == 0.0) return {};
    const double a = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * f / sr;
    const double cw = std::cos(w0), sw = std::sin(w0);
    const double alpha = sw / 2.0 * std::sqrt((a + 1 / a) * (1 / slope - 1) + 2);
    const double sa = 2 * std::sqrt(a) * alpha;
    if (low)
        return normalise(a * ((a + 1) - (a - 1) * cw + sa), 2 * a * ((a - 1) - (a + 1) * cw),
                         a * ((a + 1) - (a - 1) * cw - sa), (a + 1) + (a - 1) * cw + sa,
                         -2 * ((a - 1) + (a + 1) * cw), (a + 1) + (a - 1) * cw - sa);
    return normalise(a * ((a + 1) + (a - 1) * cw + sa), -2 * a * ((a - 1) + (a + 1) * cw),
                     a * ((a + 1) + (a - 1) * cw - sa), (a + 1) - (a - 1) * cw + sa,
                     2 * ((a - 1) - (a + 1) * cw), (a + 1) - (a - 1) * cw - sa);
}

BiquadCoefs lowShelf(double f, double g, double sr, double slope) { return shelf(true, f, g, sr, slope); }
BiquadCoefs highShelf(double f, double g, double sr, double slope) { return shelf(false, f, g, sr, slope); }

std::vector<BiquadCoefs> butterworth(PassKind kind, double f, int order, double sr) {
    checkFreq(f, sr);
    if (order < 1 || order > 8) throw std::invalid_argument("order must be 1..8");
    // bilinear transform with pre-warping (same as scipy.signal.butter(..., fs=sr))
    const double k = std::tan(kPi * f / sr);  // pre-warped analogue cutoff for s = (z-1)/(z+1)
    std::vector<BiquadCoefs> out;
    const bool hp = kind == PassKind::highpass;
    for (int i = 0; i < order / 2; ++i) {
        // analogue pole pair of a unit-cutoff Butterworth: s^2 + 2 cos(theta) s + 1
        const double theta = kPi * (2.0 * i + 1.0) / (2.0 * order);
        const double c = 2.0 * std::sin(theta);  // = 1/Q
        const double k2 = k * k;
        const double a0 = k2 + c * k + 1.0;
        const double a1 = 2.0 * (k2 - 1.0);
        const double a2 = k2 - c * k + 1.0;
        if (hp) out.push_back(normalise(1.0, -2.0, 1.0, a0, a1, a2));
        else out.push_back(normalise(k2, 2.0 * k2, k2, a0, a1, a2));
    }
    if (order % 2) {
        const double a0 = k + 1.0, a1 = k - 1.0;
        if (hp) out.push_back(normalise(1.0, -1.0, 0.0, a0, a1, 0.0));
        else out.push_back(normalise(k, k, 0.0, a0, a1, 0.0));
    }
    return out;
}

void Cascade::setSections(const std::vector<BiquadCoefs>& sections) {
    stages_.resize(sections.size());
    for (size_t i = 0; i < sections.size(); ++i) stages_[i].setCoefs(sections[i]);
}

void Cascade::reset() {
    for (auto& s : stages_) s.reset();
}

} // namespace souq
