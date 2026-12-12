#include "souq/compressor.h"

#include <algorithm>
#include <cmath>

namespace souq {

double timeCoef(double ms, double sr) { return ms <= 0 ? 0.0 : std::exp(-1.0 / (ms * 1e-3 * sr)); }

void Compressor::setParams(const CompressorParams& p) {
    params_ = p;
    slope_ = 1.0 - 1.0 / p.ratio;
    attackC_ = timeCoef(p.attackMs, sampleRate_);
    releaseC_ = timeCoef(p.releaseMs, sampleRate_);
}

inline double Compressor::step(double levelDb) {
    const double knee = params_.kneeDb, half = knee / 2.0;
    const double over = levelDb - params_.thresholdDb;
    double gr;
    if (knee > 0.0 && -half < over && over < half) gr = slope_ * (over + half) * (over + half) / (2.0 * knee);
    else if (over >= half) gr = slope_ * over;
    else gr = 0.0;
    const double r = releaseC_ * y1_ + (1.0 - releaseC_) * gr;
    y1_ = gr > r ? gr : r;
    y_ = attackC_ * y_ + (1.0 - attackC_) * y1_;
    if (y_ > maxGr_) maxGr_ = y_;
    return y_;
}

void Compressor::process(double* const* ch, int nc, int frames) {
    const double mix = params_.mix;
    for (int i = 0; i < frames; ++i) {
        double a = 0.0;
        for (int c = 0; c < nc; ++c) a = std::max(a, std::fabs(ch[c][i]));
        const double gr = step(20.0 * std::log10(std::max(a, 1e-12)));
        const double g = std::pow(10.0, (params_.makeupDb - gr) / 20.0);
        for (int c = 0; c < nc; ++c) {
            const double x = ch[c][i];
            ch[c][i] = mix >= 1.0 ? x * g : mix * x * g + (1.0 - mix) * x;
        }
    }
}

void Compressor::processInterleaved(double* d, int nc, int frames) {
    const double mix = params_.mix;
    for (int i = 0; i < frames; ++i) {
        double* f = d + static_cast<long long>(i) * nc;
        double a = 0.0;
        for (int c = 0; c < nc; ++c) a = std::max(a, std::fabs(f[c]));
        const double gr = step(20.0 * std::log10(std::max(a, 1e-12)));
        const double g = std::pow(10.0, (params_.makeupDb - gr) / 20.0);
        for (int c = 0; c < nc; ++c) f[c] = mix >= 1.0 ? f[c] * g : mix * f[c] * g + (1.0 - mix) * f[c];
    }
}

} // namespace souq
