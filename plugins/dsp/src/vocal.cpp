#include "souq/vocal.h"

#include <algorithm>
#include <cmath>

namespace souq {

namespace {
constexpr double kPi = 3.14159265358979323846;
double dbToLin(double db) { return std::pow(10.0, db / 20.0); }
int nextPow2(int n) { int p = 1; while (p < n) p <<= 1; return p; }
}  // namespace

// ================================================================= detector
void PitchDetector::prepare(double sampleRate) {
    sampleRate_ = sampleRate;
    decim_ = std::max(1, static_cast<int>(std::lround(sampleRate / 12000.0)));
    rate_ = sampleRate / decim_;
    lp_.setSections(butterworth(PassKind::lowpass, std::min(2500.0, 0.4 * rate_), 4, sampleRate));
    reset();
}

void PitchDetector::reset() {
    lp_.reset();
    ring_.fill(0.0);
    pos_ = 0;
    filled_ = 0;
    phase_ = 0;
    sinceHop_ = 0;
    freq_ = 0.0;
    clarity_ = 0.0;
}

bool PitchDetector::push(double x) {
    const double y = lp_.process(x);
    if (++phase_ < decim_) return false;
    phase_ = 0;
    ring_[static_cast<size_t>(pos_)] = y;
    pos_ = (pos_ + 1) % kWin;
    ++filled_;
    if (++sinceHop_ < hop_ || filled_ < kWin) return false;
    sinceHop_ = 0;
    estimate();
    return true;
}

void PitchDetector::estimate() {
    // YIN (de Cheveigné & Kawahara 2002) on the last kWin decimated samples, 70 Hz to 1 kHz
    const int tauMin = std::max(2, static_cast<int>(rate_ / 1000.0));
    const int tauMax = std::min(kWin / 2 - 2, static_cast<int>(rate_ / 70.0));
    const int len = kWin - tauMax - 1;
    auto at = [&](int i) { return ring_[static_cast<size_t>((pos_ + i) % kWin)]; };
    double energy = 0.0;
    for (int i = 0; i < len; ++i) energy += at(i) * at(i);
    if (energy / len < 1e-7) { freq_ = 0.0; clarity_ = 0.0; return; }  // below about -70 dBFS
    double running = 0.0;
    d_[0] = 1.0;
    for (int tau = 1; tau <= tauMax + 1; ++tau) {
        double s = 0.0;
        for (int i = 0; i < len; ++i) {
            const double diff = at(i) - at(i + tau);
            s += diff * diff;
        }
        running += s;
        d_[static_cast<size_t>(tau)] = running > 0 ? s * tau / running : 1.0;
    }
    int best = -1;
    for (int tau = tauMin; tau <= tauMax; ++tau) {
        if (d_[static_cast<size_t>(tau)] < 0.15) {
            while (tau + 1 <= tauMax && d_[static_cast<size_t>(tau + 1)] < d_[static_cast<size_t>(tau)]) ++tau;
            best = tau;
            break;
        }
    }
    if (best < 0) {  // no dip under the threshold: take the global minimum, judged by clarity below
        best = tauMin;
        for (int tau = tauMin; tau <= tauMax; ++tau)
            if (d_[static_cast<size_t>(tau)] < d_[static_cast<size_t>(best)]) best = tau;
    }
    const double a = d_[static_cast<size_t>(best - 1)], b = d_[static_cast<size_t>(best)], c = d_[static_cast<size_t>(best + 1)];
    const double den = a - 2 * b + c;
    const double shift = std::abs(den) > 1e-12 ? 0.5 * (a - c) / den : 0.0;
    clarity_ = 1.0 - b;
    freq_ = (b < 0.3) ? rate_ / (best + std::clamp(shift, -1.0, 1.0)) : 0.0;
}

double nearestScaleNote(double midi, int key, Scale scale) {
    static const std::vector<std::vector<int>> notes = {
        {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}, {0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10},
        {0, 2, 3, 5, 7, 8, 11}, {0, 1, 4, 5, 7, 8, 10}, {0, 3, 5, 7, 10},
    };
    const auto& set = notes[static_cast<size_t>(std::clamp(static_cast<int>(scale), 0, 5))];
    const int base = static_cast<int>(std::floor(midi)) - 12;
    double best = midi, dist = 1e9;
    for (int n = base; n <= base + 24; ++n) {
        const int pc = ((n - key) % 12 + 12) % 12;
        if (std::find(set.begin(), set.end(), pc) == set.end()) continue;
        const double d = std::abs(n - midi);
        if (d < dist) { dist = d; best = n; }
    }
    return best;
}

// ================================================================= shifter
void PitchShifter::prepare(double sampleRate) {
    window_ = std::round(0.025 * sampleRate);  // 25 ms grains
    base_ = 2.0;
    latency_ = static_cast<int>(base_ + window_ / 2.0);
    const int size = nextPow2(static_cast<int>(window_ + base_ + 8));
    buf_.assign(static_cast<size_t>(size), 0.0);
    mask_ = size - 1;
    fadeStep_ = 1.0 / (0.02 * sampleRate);
    reset();
}

void PitchShifter::reset() {
    std::fill(buf_.begin(), buf_.end(), 0.0);
    pos_ = 0;
    phase_ = 0.0;
    mixShift_ = active_ ? 1.0 : 0.0;
}

void PitchShifter::setActive(bool on) {
    if (on && !active_ && mixShift_ <= 0.0) phase_ = 0.0;  // at phase 0 the shifter equals the plain delay
    active_ = on;
}

double PitchShifter::read(double delay) const {
    const double p = pos_ - delay;
    const double fl = std::floor(p);
    const int i = static_cast<int>(fl);
    const double fr = p - fl;
    const double a = buf_[static_cast<size_t>(i & mask_)], b = buf_[static_cast<size_t>((i + 1) & mask_)];
    return a + (b - a) * fr;
}

double PitchShifter::process(double x) {
    buf_[static_cast<size_t>(pos_ & mask_)] = x;
    const double plain = buf_[static_cast<size_t>((pos_ - latency_) & mask_)];
    double y = plain;
    mixShift_ = std::clamp(mixShift_ + (active_ ? fadeStep_ : -fadeStep_), 0.0, 1.0);
    if (mixShift_ > 0.0) {
        // phase 0: tap A silent, tap B at base + W/2 (= latency)
        const double pA = phase_, pB = std::fmod(phase_ + 0.5, 1.0);
        const double gA = std::sin(kPi * pA), gB = std::sin(kPi * pB);
        const double s = gA * gA * read(base_ + pA * window_) + gB * gB * read(base_ + pB * window_);
        y = plain + (s - plain) * mixShift_;
        phase_ += (1.0 - (active_ ? ratio_ : 1.0)) / window_;
        phase_ -= std::floor(phase_);
    }
    ++pos_;
    if (pos_ > (1 << 30)) pos_ &= mask_;
    return y;
}

// ================================================================= de-esser
void DeEsser::prepare(double sampleRate) {
    sampleRate_ = sampleRate;
    // Linkwitz-Riley 4 split at 5 kHz: LP + HP sum to an allpass, so "off" leaves the tone intact
    auto lp = butterworth(PassKind::lowpass, 5000.0, 2, sampleRate), hp = butterworth(PassKind::highpass, 5000.0, 2, sampleRate);
    lp.insert(lp.end(), lp.begin(), lp.end());
    hp.insert(hp.end(), hp.begin(), hp.end());
    lp_.setSections(lp);
    hp_.setSections(hp);
    detect_.setSections(butterworth(PassKind::highpass, 4500.0, 2, sampleRate));
    att_ = timeCoef(1.0, sampleRate);
    rel_ = timeCoef(60.0, sampleRate);
    reset();
}

void DeEsser::reset() { lp_.reset(); hp_.reset(); detect_.reset(); env_ = 0.0; grDb_ = 0.0; }

void DeEsser::setAmount(double a) {
    amount_ = std::clamp(a, 0.0, 1.0);
    thresholdDb_ = -16.0 - 22.0 * amount_;
}

double DeEsser::process(double x) {
    const double lo = lp_.process(x), hi = hp_.process(x);
    const double d = std::abs(detect_.process(x));
    env_ = d > env_ ? att_ * env_ + (1 - att_) * d : rel_ * env_ + (1 - rel_) * d;
    double gr = 0.0;
    if (amount_ > 0.0) {
        const double lvl = 20.0 * std::log10(env_ + 1e-12);
        if (lvl > thresholdDb_) gr = std::min(12.0, (lvl - thresholdDb_) * 0.75);
    }
    grDb_ = gr;
    return lo + hi * dbToLin(-gr);
}

// ================================================================= reverb
double Freeverb::Comb::run(double x, double fb, double damp) {
    const double y = buf[static_cast<size_t>(pos)];
    store = y * (1 - damp) + store * damp;
    buf[static_cast<size_t>(pos)] = x + store * fb;
    if (++pos >= static_cast<int>(buf.size())) pos = 0;
    return y;
}

double Freeverb::Allpass::run(double x) {
    const double b = buf[static_cast<size_t>(pos)];
    buf[static_cast<size_t>(pos)] = x + b * 0.5;
    if (++pos >= static_cast<int>(buf.size())) pos = 0;
    return b - x;
}

void Freeverb::prepare(double sampleRate) {
    // Jezar's tunings at 44.1 kHz, scaled; right channel spread by 23 samples
    static const int combs[8] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
    static const int aps[4] = {556, 441, 341, 225};
    const double k = sampleRate / 44100.0;
    for (int i = 0; i < 8; ++i) {
        combL_[static_cast<size_t>(i)].buf.assign(static_cast<size_t>(std::lround(combs[i] * k)), 0.0);
        combR_[static_cast<size_t>(i)].buf.assign(static_cast<size_t>(std::lround((combs[i] + 23) * k)), 0.0);
    }
    for (int i = 0; i < 4; ++i) {
        apL_[static_cast<size_t>(i)].buf.assign(static_cast<size_t>(std::lround(aps[i] * k)), 0.0);
        apR_[static_cast<size_t>(i)].buf.assign(static_cast<size_t>(std::lround((aps[i] + 23) * k)), 0.0);
    }
    reset();
}

void Freeverb::reset() {
    for (auto* arr : {&combL_, &combR_}) for (auto& c : *arr) { std::fill(c.buf.begin(), c.buf.end(), 0.0); c.pos = 0; c.store = 0; }
    for (auto* arr : {&apL_, &apR_}) for (auto& a : *arr) { std::fill(a.buf.begin(), a.buf.end(), 0.0); a.pos = 0; }
}

void Freeverb::set(double size, double damping) {
    feedback_ = 0.7 + 0.28 * std::clamp(size, 0.0, 1.0);
    damp_ = 0.4 * std::clamp(damping, 0.0, 1.0);
}

void Freeverb::process(double in, double& outL, double& outR) {
    const double x = in * 0.015;
    double l = 0, r = 0;
    for (auto& c : combL_) l += c.run(x, feedback_, damp_);
    for (auto& c : combR_) r += c.run(x, feedback_, damp_);
    for (auto& a : apL_) l = a.run(l);
    for (auto& a : apR_) r = a.run(r);
    outL = l;
    outR = r;
}

// ================================================================= delay
void TempoDelay::prepare(double sampleRate, double maxSeconds) {
    sampleRate_ = sampleRate;
    size_ = nextPow2(static_cast<int>(maxSeconds * sampleRate) + 4);
    l_.assign(static_cast<size_t>(size_), 0.0);
    r_.assign(static_cast<size_t>(size_), 0.0);
    hpL_.setCoefs(butterworth(PassKind::highpass, 250.0, 1, sampleRate)[0]);
    hpR_.setCoefs(butterworth(PassKind::highpass, 250.0, 1, sampleRate)[0]);
    lpL_.setCoefs(butterworth(PassKind::lowpass, 5000.0, 1, sampleRate)[0]);
    lpR_.setCoefs(butterworth(PassKind::lowpass, 5000.0, 1, sampleRate)[0]);
    reset();
}

void TempoDelay::reset() {
    std::fill(l_.begin(), l_.end(), 0.0);
    std::fill(r_.begin(), r_.end(), 0.0);
    pos_ = 0;
    current_ = delay_ * sampleRate_;
    hpL_.reset(); hpR_.reset(); lpL_.reset(); lpR_.reset();
}

void TempoDelay::set(double seconds, double feedback, bool pingPong) {
    delay_ = std::clamp(seconds, 0.01, static_cast<double>(size_ - 4) / sampleRate_);
    feedback_ = std::clamp(feedback, 0.0, 0.9);
    ping_ = pingPong;
}

void TempoDelay::process(double in, double& outL, double& outR) {
    current_ += (delay_ * sampleRate_ - current_) * 0.0005;  // glide when the tempo changes
    const double p = pos_ - current_;
    const double fl = std::floor(p);
    const int i = static_cast<int>(fl);
    const double fr = p - fl;
    const int m = size_ - 1;
    auto rd = [&](const std::vector<double>& b) {
        const double a = b[static_cast<size_t>(i & m)], c = b[static_cast<size_t>((i + 1) & m)];
        return a + (c - a) * fr;
    };
    const double dl = rd(l_), dr = rd(r_);
    const double fbl = lpL_.process(hpL_.process(dl)) * feedback_, fbr = lpR_.process(hpR_.process(dr)) * feedback_;
    if (ping_) {
        l_[static_cast<size_t>(pos_ & m)] = in + fbr;
        r_[static_cast<size_t>(pos_ & m)] = fbl;
    } else {
        l_[static_cast<size_t>(pos_ & m)] = in + fbl;
        r_[static_cast<size_t>(pos_ & m)] = in + fbr;
    }
    outL = dl;
    outR = dr;
    pos_ = (pos_ + 1) & m;
}

// ================================================================= styles
// name, tune, doubles, delay, space, warmth, deess, scale, comp thr, ratio,
// presence Hz, dB, air dB, low cut, delay beats, feedback, ping-pong, reverb size, damping, predelay ms
const std::array<VocalStyle, 7> kVocalStyles = {{
    {"Neon Night", 0.75, 0.35, 0.35, 0.60, 0.20, 0.50, Scale::minor, -20, 3.0, 3000, 2.0, 2.0, 100, 1.0, 0.45, false, 0.85, 0.60, 30},
    {"Melodic Glide", 0.85, 0.25, 0.25, 0.35, 0.30, 0.55, Scale::minor, -22, 4.0, 3500, 3.0, 3.0, 100, 0.5, 0.30, false, 0.60, 0.50, 20},
    {"Ad-lib Triplets", 0.60, 0.55, 0.30, 0.20, 0.35, 0.60, Scale::minor, -24, 4.0, 4000, 4.0, 3.5, 120, 1.0 / 3.0, 0.25, true, 0.40, 0.40, 10},
    {"Wild Pitch", 1.00, 0.30, 0.20, 0.30, 0.55, 0.50, Scale::minorPentatonic, -22, 5.0, 3000, 3.0, 2.0, 110, 0.25, 0.20, true, 0.50, 0.50, 15},
    {"Gospel Bright", 0.25, 0.20, 0.10, 0.55, 0.10, 0.45, Scale::major, -18, 2.5, 5000, 2.5, 4.0, 90, 1.0, 0.20, false, 0.70, 0.30, 40},
    {"Late Night R&B", 0.50, 0.40, 0.30, 0.65, 0.30, 0.50, Scale::minor, -20, 3.0, 3000, 1.5, 3.0, 90, 1.5, 0.35, false, 0.90, 0.50, 45},
    {"Raï Street", 0.60, 0.30, 0.40, 0.40, 0.45, 0.55, Scale::hijaz, -22, 4.0, 2500, 3.0, 2.0, 110, 0.75, 0.35, true, 0.55, 0.45, 20},
}};

// ================================================================= chain
void VocalChain::prepare(double sampleRate) {
    sampleRate_ = sampleRate;
    detector_.prepare(sampleRate);
    shifter_.prepare(sampleRate);
    deesser_.prepare(sampleRate);
    comp_.prepare(sampleRate);
    const int dsize = nextPow2(static_cast<int>(0.06 * sampleRate));
    dbl_.assign(static_cast<size_t>(dsize), 0.0);
    dblMask_ = dsize - 1;
    lfoStep1_ = 2 * kPi * 0.31 / sampleRate;
    lfoStep2_ = 2 * kPi * 0.43 / sampleRate;
    dblLpL_.setCoefs(butterworth(PassKind::lowpass, 8000.0, 1, sampleRate)[0]);
    dblLpR_.setCoefs(butterworth(PassKind::lowpass, 7000.0, 1, sampleRate)[0]);
    delay_.prepare(sampleRate, 3.0);
    reverb_.prepare(sampleRate);
    const int psize = nextPow2(static_cast<int>(0.1 * sampleRate));
    pre_.assign(static_cast<size_t>(psize), 0.0);
    preMask_ = psize - 1;
    revHp_.setCoefs(butterworth(PassKind::highpass, 200.0, 1, sampleRate)[0]);
    dryL_.assign(static_cast<size_t>(std::max(1, shifter_.latency())), 0.0);
    dryR_.assign(static_cast<size_t>(std::max(1, shifter_.latency())), 0.0);
    // filters with the default style so set() only swaps coefficients
    hpf_.setSections(butterworth(PassKind::highpass, 100.0, 2, sampleRate));
    for (size_t k = 0; k < kVocalStyles.size(); ++k)  // computed here so set() never allocates
        hpfCoefs_[k] = butterworth(PassKind::highpass, kVocalStyles[k].lowCutHz, 2, sampleRate)[0];
    presence_.setSections({peaking(3000, 0, 0.9, sampleRate)});
    air_.setSections({highShelf(10000, 0, sampleRate)});
    set(s_);
    reset();
}

void VocalChain::reset() {
    detector_.reset();
    shifter_.reset();
    deesser_.reset();
    comp_.reset();
    hpf_.reset(); presence_.reset(); air_.reset();
    std::fill(dbl_.begin(), dbl_.end(), 0.0);
    dblPos_ = 0;
    dblLpL_.reset(); dblLpR_.reset();
    delay_.reset();
    reverb_.reset();
    std::fill(pre_.begin(), pre_.end(), 0.0);
    prePos_ = 0;
    revHp_.reset();
    std::fill(dryL_.begin(), dryL_.end(), 0.0);
    std::fill(dryR_.begin(), dryR_.end(), 0.0);
    dryPos_ = 0;
    corrSemis_ = 0.0;
    detected_ = target_ = 0.0;
    unvoicedHops_ = 0;
}

void VocalChain::set(const VocalSettings& s) {
    s_ = s;
    const auto& st = kVocalStyles[static_cast<size_t>(std::clamp(s.style, 0, 6))];
    // tune 0..1: 0 = off, 1 = instant (the hard, robotic correction); in between the correction
    // glides with a time constant from 250 ms down to 0
    const double t = std::clamp(s.tune, 0.0, 1.0);
    const double retuneMs = 250.0 * (1.0 - t) * (1.0 - t);
    const double hopSeconds = 64.0 * std::max(1, static_cast<int>(std::lround(sampleRate_ / 12000.0))) / sampleRate_;
    retuneCoef_ = retuneMs < 1.0 ? 0.0 : std::exp(-hopSeconds / (retuneMs / 1000.0));

    deesser_.setAmount(s.deess);
    CompressorParams cp;
    cp.thresholdDb = st.compThresholdDb;
    cp.ratio = st.compRatio;
    cp.attackMs = 5.0;
    cp.releaseMs = 90.0;
    cp.kneeDb = 6.0;
    comp_.setParams(cp);
    makeup_ = dbToLin(-st.compThresholdDb * (1.0 - 1.0 / st.compRatio) * 0.35);
    const double w = std::clamp(s.warmth, 0.0, 1.0);
    drive_ = 1.0 + 5.0 * w;
    satMix_ = 0.65 * w;
    satNorm_ = 1.0 / std::tanh(drive_);
    outGain_ = dbToLin(s.outputDb);

    const double beat = 60.0 / std::clamp(s.bpm, 40.0, 240.0);
    delay_.set(beat * st.delayBeats, st.delayFeedback, st.pingPong);
    reverb_.set(st.reverbSize, st.reverbDamping);
    preDelay_ = static_cast<int>(st.predelayMs * sampleRate_ / 1000.0);
    // coefficients only: the cascades keep their sections and their state
    presence_.setSection(0, peaking(st.presenceHz, st.presenceDb, 0.9, sampleRate_));
    air_.setSection(0, highShelf(10000.0, st.airDb, sampleRate_));
    hpf_.setSection(0, hpfCoefs_[static_cast<size_t>(std::clamp(s.style, 0, 6))]);
}

void VocalChain::process(const double* const* in, int inChannels, double* outL, double* outR, int frames) {
    const bool tuneOn = s_.tune > 0.001;
    const double dblGain = 0.55 * s_.doubles, delaySend = 0.6 * s_.delay, revSend = 1.0 * s_.space;
    const int lat = shifter_.latency();
    for (int i = 0; i < frames; ++i) {
        const double l = in[0][i], r = inChannels > 1 ? in[1][i] : l;
        double x = 0.5 * (l + r);
        // ---- pitch
        if (detector_.push(x)) {
            const double f = detector_.frequencyHz();
            if (f > 0.0 && tuneOn) {
                unvoicedHops_ = 0;
                detected_ = f;
                const double m = hzToMidi(f);
                // keep the current note unless the voice clearly moved (no flicker between neighbours)
                if (target_ <= 0.0 || std::abs(m - target_) > 0.6) target_ = nearestScaleNote(m, s_.key, s_.scale);
                const double want = std::clamp(target_ - m, -2.0, 2.0);
                corrSemis_ = retuneCoef_ * corrSemis_ + (1.0 - retuneCoef_) * want;
                shifter_.setRatio(std::pow(2.0, corrSemis_ / 12.0));
                shifter_.setActive(true);
            } else if (++unvoicedHops_ > 3 || !tuneOn) {
                shifter_.setActive(false);
                corrSemis_ = 0.0;
                target_ = 0.0;
                if (!tuneOn) detected_ = f;
            }
        }
        x = shifter_.process(x);
        // ---- tone and dynamics
        x = hpf_.process(x);
        x = deesser_.process(x);
        x = air_.process(presence_.process(x));
        double* chans[1] = {&x};
        comp_.process(chans, 1, 1);
        x *= makeup_;
        if (satMix_ > 0.0) x = x + (std::tanh(drive_ * x) * satNorm_ - x) * satMix_;
        // ---- doubles: two voices 14 and 22 ms late, slowly modulated, left and right
        dbl_[static_cast<size_t>(dblPos_ & dblMask_)] = x;
        lfo1_ += lfoStep1_; if (lfo1_ > 2 * kPi) lfo1_ -= 2 * kPi;
        lfo2_ += lfoStep2_; if (lfo2_ > 2 * kPi) lfo2_ -= 2 * kPi;
        auto tap = [&](double ms) {
            const double p = dblPos_ - ms * sampleRate_ / 1000.0;
            const double fl = std::floor(p);
            const int k = static_cast<int>(fl);
            const double fr = p - fl;
            const double a = dbl_[static_cast<size_t>(k & dblMask_)], b = dbl_[static_cast<size_t>((k + 1) & dblMask_)];
            return a + (b - a) * fr;
        };
        const double d1 = dblLpL_.process(tap(14.0 + 1.6 * std::sin(lfo1_))) * dblGain;
        const double d2 = dblLpR_.process(tap(22.0 + 1.9 * std::sin(lfo2_))) * dblGain;
        ++dblPos_;
        if (dblPos_ > (1 << 30)) dblPos_ &= dblMask_;
        // ---- sends
        double dl = 0, dr = 0, rl = 0, rr = 0;
        if (delaySend > 0.0) delay_.process(x * delaySend, dl, dr);
        if (revSend > 0.0) {
            pre_[static_cast<size_t>(prePos_ & preMask_)] = revHp_.process(x + 0.5 * (dl + dr));
            const double pd = pre_[static_cast<size_t>((prePos_ - preDelay_) & preMask_)];
            reverb_.process(pd * revSend, rl, rr);
        }
        ++prePos_;
        if (prePos_ > (1 << 30)) prePos_ &= preMask_;
        const double wetL = x + d1 * 1.0 + d2 * 0.25 + dl + rl;
        const double wetR = x + d2 * 1.0 + d1 * 0.25 + dr + rr;
        // ---- dry, aligned with the shifter's latency
        const size_t slot = static_cast<size_t>(dryPos_);
        const double dryL = dryL_[slot], dryR = dryR_[slot];
        dryL_[slot] = l;
        dryR_[slot] = r;
        dryPos_ = (dryPos_ + 1) % std::max(1, lat);
        outL[i] = (dryL + (wetL - dryL) * s_.mix) * outGain_;
        outR[i] = (dryR + (wetR - dryR) * s_.mix) * outGain_;
    }
}

// ================================================================= learn
void VocalAnalyzer::prepare(double sampleRate) {
    sampleRate_ = sampleRate;
    detector_.prepare(sampleRate);
    const int decim = std::max(1, static_cast<int>(std::lround(sampleRate / 12000.0)));
    hopSeconds_ = 64.0 * decim / sampleRate;
    midis_.assign(static_cast<size_t>(120.0 / hopSeconds_), 0.0f);  // two minutes of voiced pitch
    auto mid = butterworth(PassKind::highpass, 300.0, 2, sampleRate);
    auto midLp = butterworth(PassKind::lowpass, 3000.0, 2, sampleRate);
    mid.insert(mid.end(), midLp.begin(), midLp.end());
    midBand_.setSections(mid);
    highBand_.setSections(butterworth(PassKind::highpass, 5000.0, 4, sampleRate));
    envCoef_ = std::exp(-1.0 / (0.01 * sampleRate));
    reset();
}

void VocalAnalyzer::reset() {
    detector_.reset();
    chroma_.fill(0.0);
    nMidis_ = 0;
    voicedHops_ = segments_ = 0;
    segNote_ = -100.0;
    driftSum_ = midE_ = highE_ = envHigh_ = envMid_ = 0.0;
    sibSamples_ = loudSamples_ = 0;
    midBand_.reset();
    highBand_.reset();
}

void VocalAnalyzer::notePitch(double hz, double clarity) {
    if (hz <= 0.0 || clarity < 0.75) return;
    const double m = hzToMidi(hz);
    if (m < 30.0 || m > 96.0) return;
    ++voicedHops_;
    const double nearest = std::round(m);
    driftSum_ += std::abs(m - nearest) * 100.0;
    chroma_[static_cast<size_t>((static_cast<int>(nearest) % 12 + 12) % 12)] += clarity;
    if (nMidis_ < midis_.size()) midis_[nMidis_++] = static_cast<float>(m);
    if (std::abs(m - segNote_) > 0.7) {  // a new note
        ++segments_;
        segNote_ = m;
    } else {
        segNote_ = 0.9 * segNote_ + 0.1 * m;
    }
}

void VocalAnalyzer::push(const double* mono, int frames) {
    for (int i = 0; i < frames; ++i) {
        const double x = mono[i];
        if (detector_.push(x)) notePitch(detector_.frequencyHz(), detector_.clarity());
        const double mb = midBand_.process(x), hb = highBand_.process(x);
        envMid_ = envCoef_ * envMid_ + (1.0 - envCoef_) * mb * mb;
        envHigh_ = envCoef_ * envHigh_ + (1.0 - envCoef_) * hb * hb;
        if (envMid_ + envHigh_ > 1e-6) {  // above about -60 dBFS: the voice, not the room
            ++loudSamples_;
            midE_ += mb * mb;
            highE_ += hb * hb;
            if (envHigh_ > 0.5 * envMid_) ++sibSamples_;
        }
    }
}

namespace {
// Krumhansl-Kessler key profiles; harmonic minor raises the 7th; hijaz: 1 b2 3 4 5 b6 b7
constexpr std::array<double, 12> kMajor{{6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88}};
constexpr std::array<double, 12> kMinor{{6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17}};
constexpr std::array<double, 12> kHarmonicMinor{{6.33, 2.40, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.40, 2.40, 4.40}};
constexpr std::array<double, 12> kHijaz{{6.30, 4.60, 1.80, 1.80, 4.80, 3.60, 1.80, 5.00, 4.10, 1.80, 3.40, 1.80}};

double correlation(const std::array<double, 12>& h, const std::array<double, 12>& p, int key) {
    double mh = 0, mp = 0;
    for (int i = 0; i < 12; ++i) { mh += h[static_cast<size_t>((key + i) % 12)]; mp += p[static_cast<size_t>(i)]; }
    mh /= 12; mp /= 12;
    double num = 0, dh = 0, dp = 0;
    for (int i = 0; i < 12; ++i) {
        const double a = h[static_cast<size_t>((key + i) % 12)] - mh, b = p[static_cast<size_t>(i)] - mp;
        num += a * b; dh += a * a; dp += b * b;
    }
    return dh > 0 && dp > 0 ? num / std::sqrt(dh * dp) : 0.0;
}
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
}  // namespace

VocalProfile VocalAnalyzer::result() const {
    VocalProfile p;
    p.voicedSeconds = voicedSeconds();
    if (voicedHops_ < 50) return p;
    p.valid = true;

    // key and scale
    struct Cand { const std::array<double, 12>* prof; Scale scale; double bias; };
    const Cand cands[] = {{&kMajor, Scale::major, 0.0}, {&kMinor, Scale::minor, 0.0},
                          {&kHarmonicMinor, Scale::harmonicMinor, -0.02}, {&kHijaz, Scale::hijaz, -0.01}};
    double best = -2, second = -2;
    for (const auto& c : cands)
        for (int k = 0; k < 12; ++k) {
            const double r = correlation(chroma_, *c.prof, k) + c.bias;
            if (r > best) { second = best; best = r; p.key = k; p.scale = c.scale; }
            else if (r > second) second = r;
        }
    p.keyConfidence = clamp01((best - second) * 5.0 + 0.5 * clamp01(best));
    // few distinct notes (a rapped or chanted take): the minor pentatonic of that key
    double total = 0;
    for (double v : chroma_) total += v;
    int used = 0;
    for (double v : chroma_) used += v > 0.02 * total ? 1 : 0;
    if (used <= 5 && p.scale != Scale::hijaz) {
        if (p.scale == Scale::major) p.key = (p.key + 9) % 12;  // its relative minor
        p.scale = Scale::minorPentatonic;
    }

    // range
    std::vector<float> m(midis_.begin(), midis_.begin() + static_cast<long>(nMidis_));
    std::sort(m.begin(), m.end());
    p.lowMidi = m[m.size() * 5 / 100];
    p.highMidi = m[std::min(m.size() - 1, m.size() * 95 / 100)];

    p.sustainSeconds = segments_ > 0 ? voicedHops_ * hopSeconds_ / static_cast<double>(segments_) : 0.0;
    p.driftCents = driftSum_ / static_cast<double>(voicedHops_);
    const double ratioDb = 10.0 * std::log10((highE_ + 1e-12) / (midE_ + 1e-12));  // about -30 dark .. -10 bright
    p.brightness = clamp01((ratioDb + 30.0) / 20.0);
    p.sibilance = loudSamples_ > 0 ? clamp01(static_cast<double>(sibSamples_) / static_cast<double>(loudSamples_) * 8.0) : 0.0;

    // how well each style fits
    const double sung = clamp01((p.sustainSeconds - 0.12) / 0.4);       // 0 rapped .. 1 long sung notes
    const double range = clamp01((p.highMidi - p.lowMidi) / 14.0);       // up to an octave and more
    const double drift = clamp01((p.driftCents - 8.0) / 25.0);           // how much tuning would help
    const bool minorish = p.scale == Scale::minor || p.scale == Scale::harmonicMinor || p.scale == Scale::minorPentatonic;
    const double minor = minorish ? 1.0 : 0.0, major = p.scale == Scale::major ? 1.0 : 0.0;
    const double hijaz = p.scale == Scale::hijaz ? 1.0 : 0.0;
    const double dark = 1.0 - p.brightness;
    auto& s = p.styleMatch;
    s[0] = 0.35 * minor + 0.30 * (1.0 - std::abs(sung - 0.6) * 1.6) + 0.20 * dark + 0.15 * drift;            // Neon Night
    s[1] = 0.25 * minor + 0.40 * (1.0 - std::abs(sung - 0.35) * 2.0) + 0.20 * drift + 0.15 * (1.0 - range);  // Melodic Glide
    s[2] = 0.45 * (1.0 - sung) + 0.25 * p.brightness + 0.15 * minor + 0.15 * (1.0 - range);                  // Ad-lib Triplets
    s[3] = 0.40 * drift + 0.35 * (1.0 - sung) + 0.25 * minor;                                                // Wild Pitch
    s[4] = 0.40 * major + 0.30 * sung + 0.20 * range + 0.10 * (1.0 - drift);                                  // Gospel Bright
    s[5] = 0.30 * minor + 0.35 * sung + 0.20 * dark + 0.15 * range;                                          // Late Night R&B
    s[6] = 0.70 * hijaz + 0.15 * sung + 0.15 * minor;                                                        // Raï Street
    for (auto& v : s) v = clamp01(v);
    std::array<int, 7> order{{0, 1, 2, 3, 4, 5, 6}};
    std::sort(order.begin(), order.end(), [&](int a, int b) { return s[static_cast<size_t>(a)] > s[static_cast<size_t>(b)]; });
    p.best = {{order[0], order[1], order[2]}};
    return p;
}

VocalSettings VocalProfile::settingsFor(int style) const {
    const auto& st = kVocalStyles[static_cast<size_t>(std::clamp(style, 0, 6))];
    VocalSettings v;
    v.style = style;
    v.tune = st.tune; v.doubles = st.doubles; v.delay = st.delay; v.space = st.space; v.warmth = st.warmth; v.deess = st.deess;
    v.key = key;
    v.scale = scale;
    if (st.scale == Scale::hijaz && scale != Scale::hijaz) v.scale = Scale::minor;  // the style's colour, in the voice's key
    if (st.scale == Scale::minorPentatonic && (scale == Scale::minor || scale == Scale::harmonicMinor)) v.scale = Scale::minorPentatonic;
    if (!valid) return v;
    // a voice that drifts gets a firmer correction; a bright or hissy one more de-essing and warmth
    v.tune = std::clamp(st.tune + 0.25 * clamp01((driftCents - 12.0) / 20.0), 0.0, 1.0);
    v.deess = std::clamp(st.deess + 0.35 * sibilance, 0.0, 1.0);
    v.warmth = std::clamp(st.warmth + 0.2 * (brightness - 0.5), 0.0, 1.0);
    return v;
}

} // namespace souq
