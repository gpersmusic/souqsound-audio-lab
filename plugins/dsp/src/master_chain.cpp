#include "souq/master_chain.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace souq {

namespace {
bool nonZero(double v) { return v > 0.0 || v < 0.0; }
double dbToGain(double db) { return std::pow(10.0, db / 20.0); }
} // namespace

void MasterChain::prepare(double sr, int channels, int) {
    sampleRate_ = sr;
    channels_ = std::clamp(channels, 1, 2);
    for (auto& f : dc_) f.setSections(butterworth(PassKind::highpass, 5.0, 1, sr));
    for (auto& f : hp_) f.setSections(butterworth(PassKind::highpass, 25.0, 2, sr));
    stereo_.prepare(sr);
    comp_.prepare(sr);
    limiter_.prepare(sr, channels_, 1.5);
    in_.prepare(sr, channels_);
    pre_.prepare(sr, channels_);
    out_.prepare(sr, channels_);
    tp_.prepare(sr, channels_);
    for (auto* g : {&lowShelf_, &highShelf_})
        for (auto& f : *g) f.setSections({BiquadCoefs{}});  // one section each, updated in place
    gainCoef_ = 1.0 - std::exp(-1.0 / (0.05 * sr));
    snapGains_ = true;
    lastProfile_ = -1;
    lastIntensity_ = -1.0;
    set(settings_);
    for (auto* g : {&dc_, &hp_, &lowShelf_, &highShelf_})
        for (auto& f : *g) f.reset();
}

void MasterChain::set(const MasterSettings& s) {
    settings_ = s;
    settings_.profile = std::clamp(s.profile, 0, static_cast<int>(kProfiles.size()) - 1);
    const auto& p = profile();
    const double in = std::clamp(s.intensity, 0.0, 1.0);
    const double up = std::max(0.0, in - 0.5) * 2.0;  // 0..1 above the profile
    if (settings_.profile != lastProfile_ || std::fabs(in - lastIntensity_) > 1e-4) {
        // shelves: the profile's, scaled by the intensity, plus some low end and air above 50 %
        const double lowDb = p.lowShelfDb * 2.0 * in + 1.0 * up;
        const double highDb = p.highShelfDb * 2.0 * in + 2.0 * up;
        const double highHz = p.highShelfHz > 0 ? p.highShelfHz : 10000.0;
        for (auto& f : lowShelf_) f.setSection(0, nonZero(lowDb) ? lowShelf(80.0, lowDb, sampleRate_) : BiquadCoefs{});
        for (auto& f : highShelf_) f.setSection(0, nonZero(highDb) ? highShelf(highHz, highDb, sampleRate_) : BiquadCoefs{});
        lastIntensity_ = in;
    }
    if (settings_.profile != lastProfile_) {
        stereo_.setBassMono(p.monoBassHz > 0 ? p.monoBassHz : 120.0, p.monoBassHz > 0 ? 1.0 : 0.0);
        limiter_.setReleaseMs(p.limiterReleaseMs);
        lastProfile_ = settings_.profile;
    }
    // Glue and intensity scale the profile's ratio towards 1:1; intensity also moves the threshold
    comp_.setParams({p.compThreshold - (in - 0.5) * 8.0, 1.0 + (p.compRatio - 1.0) * s.glue * 2.0 * in, p.compAttack,
                     p.compRelease, 6.0, 0.0, 1.0});
    stereo_.setWidth(s.width);
    limiter_.setCeilingDbtp(s.ceilingDbtp);
}

void MasterChain::resetMeters() {
    in_.reset();
    pre_.reset();
    out_.reset();
    tp_.reset();
}

void MasterChain::process(double* const* ch, int nc, int n) {
    const int c2 = std::min(nc, channels_);
    in_.process(ch, n);
    const double trimT = dbToGain(settings_.inputTrimDb), loudT = dbToGain(settings_.loudnessDb);
    if (snapGains_) {
        trimGain_ = trimT;
        loudGain_ = loudT;
        snapGains_ = false;
    }
    // per-sample ramps towards the set gains (each channel runs the same ramp)
    double t0 = trimGain_, l0 = loudGain_;
    for (int c = 0; c < c2; ++c) {
        double t = t0;
        for (int i = 0; i < n; ++i) {
            t += (trimT - t) * gainCoef_;
            ch[c][i] = hp_[(size_t)c].process(dc_[(size_t)c].process(ch[c][i] * t));
        }
        trimGain_ = t;
    }
    if (c2 == 2) stereo_.process(ch[0], ch[1], n);
    comp_.process(ch, c2, n);
    for (int c = 0; c < c2; ++c) {
        double l = l0;
        for (int i = 0; i < n; ++i) {
            l += (loudT - l) * gainCoef_;
            ch[c][i] = highShelf_[(size_t)c].process(lowShelf_[(size_t)c].process(ch[c][i])) * l;
        }
        loudGain_ = l;
    }
    pre_.process(ch, n);
    limiter_.process(ch, c2, n);
    out_.process(ch, n);
    tp_.process(ch, n);
}

double targetLufsFor(int profile, double intensity) {
    const auto& p = kProfiles[static_cast<size_t>(std::clamp(profile, 0, static_cast<int>(kProfiles.size()) - 1))];
    return p.targetLufs + (std::clamp(intensity, 0.0, 1.0) - 0.5) * 4.0;
}

LearnResult learnStep(const MasterSettings& used, const LearnMeasurement& m, double target, LearnHistory& h) {
    LearnResult r{};
    r.gapLu = target - m.outputLufs;
    // 1. the trim brings the mix to the working level the profile's thresholds expect
    double trim = std::clamp(kWorkingLufs - m.inputLufs, -36.0, 36.0);
    if (std::fabs(trim - used.inputTrimDb) < 0.3) trim = used.inputTrimDb;  // close enough: keep the curve stable
    const bool trimChanged = std::fabs(trim - used.inputTrimDb) > 1e-9;
    // 2. the chain's own gain (compression, tone) and what the limiter took, as measured
    const double chainGain = m.preLimiterLufs - (m.inputLufs + used.inputTrimDb) - used.loudnessDb;
    // (kWorkingLufs + chainGain assumes the input after the trim sits at the working level)
    const double limiterLoss = std::max(0.0, m.preLimiterLufs - m.outputLufs);
    double loud;
    if (!trimChanged && h.valid && std::fabs(h.trimDb - trim) < 1e-9 && std::fabs(h.loudnessDb - used.loudnessDb) > 0.05) {
        // secant on the measured curve output(loudness): accounts for the limiter bending it
        double slope = (m.outputLufs - h.outputLufs) / (used.loudnessDb - h.loudnessDb);
        slope = std::clamp(slope, 0.15, 1.0);
        loud = used.loudnessDb + r.gapLu / slope;
    } else if (std::fabs(trim - used.inputTrimDb) > 1.0) {
        // the mix was far from the working level: the compressor worked at another level, so
        // what the chain did this pass says little. Start from a neutral chain; the next pass measures it.
        loud = target - kWorkingLufs;
    } else {
        // predict from this pass: same chain gain, and the limiter takes what it took plus a share
        // of any extra drive (refined by the secant on the next pass)
        const double pre = kWorkingLufs + chainGain;  // pre-limiter level before the loudness gain
        loud = target - pre + limiterLoss;
        const double extra = loud - used.loudnessDb;
        if (extra > 0 && limiterLoss > 0.05) loud += limiterLoss * extra / std::max(1.0, extra + 3.0);
    }
    r.inputTrimDb = trim;
    r.loudnessDb = std::clamp(loud, -12.0, 24.0);
    h = {true, used.inputTrimDb, used.loudnessDb, m.outputLufs};
    if (trimChanged) h.valid = false;  // the curve changed with the trim
    return r;
}

} // namespace souq
