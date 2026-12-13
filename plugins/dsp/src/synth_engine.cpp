#include "souq/synth_engine.h"

#include <algorithm>
#include <cmath>

namespace souq {

using namespace synth;

namespace {
struct P {
    SynthParams p;
    P& osc(double s1, double s2, double semis, double mix, double det, int uni) {
        p.shape1 = s1; p.shape2 = s2; p.semis2 = semis; p.mix2 = mix; p.detune = det; p.unison = uni;
        return *this;
    }
    P& subNoise(double sub, double noise) { p.sub = sub; p.noise = noise; return *this; }
    P& filter(double cut, double res, double env) { p.cutoff = cut; p.resonance = res; p.filterEnv = env; return *this; }
    P& env(double a, double d, double s, double r) { p.attack = a; p.decay = d; p.sustain = s; p.release = r; return *this; }
    P& play(bool mono, double glide, Maqam m, int tonic) { p.mono = mono; p.glide = glide; p.maqam = m; p.tonic = tonic; return *this; }
    P& macros(double c, double mo, double sp, double en, double vol) { p.macros = {c, mo, sp, en}; p.volumeDb = vol; return *this; }
};
}

// Presets: original sounds, named after a use, never after an artist.
const std::array<SynthPreset, 16> kSynthPresets{{
    {"Trap pluck Hijaz", "Trap", P{}.osc(2, 3, 12, 0.35, 0.12, 2).subNoise(0.2, 0).filter(0.35, 0.25, 0.55).env(0, 0.25, 0, 0.3).play(false, 0, Maqam::hijaz, 2).macros(0.5, 0.1, 0.35, 0.1, -4).p},
    {"Trap cloche", "Trap", P{}.osc(0, 0, 19, 0.45, 0.05, 1).subNoise(0, 0).filter(0.8, 0.1, 0.2).env(0, 0.55, 0, 0.6).play(false, 0, Maqam::equal, 0).macros(0.5, 0.15, 0.45, 0, -11).p},
    {"Trap nappe sombre", "Trap", P{}.osc(2, 2, 0, 0.6, 0.35, 3).subNoise(0, 0.05).filter(0.3, 0.2, 0.15).env(0.5, 0.6, 0.8, 0.6).play(false, 0, Maqam::kurd, 9).macros(0.4, 0.4, 0.5, 0.15, -6).p},
    {"Trap lead glisse", "Trap", P{}.osc(3, 2, 0, 0.4, 0.1, 1).subNoise(0.3, 0).filter(0.55, 0.3, 0.3).env(0.02, 0.4, 0.8, 0.25).play(true, 0.35, Maqam::hijaz, 2).macros(0.5, 0.3, 0.3, 0.25, -6).p},
    {"Raï lead", "Raï", P{}.osc(3, 3, 0, 0.5, 0.12, 1).subNoise(0, 0).filter(0.6, 0.25, 0.25).env(0.01, 0.4, 0.85, 0.2).play(true, 0.25, Maqam::bayati, 2).macros(0.55, 0.45, 0.25, 0.2, -7).p},
    {"Raï cuivres", "Raï", P{}.osc(2, 2, 0, 0.5, 0.2, 2).subNoise(0, 0).filter(0.42, 0.15, 0.45).env(0.08, 0.5, 0.75, 0.25).play(false, 0, Maqam::rast, 0).macros(0.5, 0.2, 0.25, 0.2, -8).p},
    {"Raï cordes 90", "Raï", P{}.osc(2, 2, 0, 0.6, 0.3, 3).subNoise(0, 0).filter(0.5, 0.1, 0.1).env(0.35, 0.6, 0.85, 0.5).play(false, 0, Maqam::rast, 0).macros(0.5, 0.35, 0.4, 0.05, -7).p},
    {"Pop arabe lead Saba", "Pop arabe", P{}.osc(2, 1, 12, 0.3, 0.1, 2).subNoise(0, 0).filter(0.6, 0.2, 0.2).env(0.02, 0.5, 0.8, 0.3).play(true, 0.2, Maqam::saba, 2).macros(0.5, 0.35, 0.35, 0.1, -5).p},
    {"Pop arabe nappe", "Pop arabe", P{}.osc(1, 2, 7, 0.4, 0.25, 3).subNoise(0, 0.03).filter(0.5, 0.15, 0.1).env(0.6, 0.6, 0.9, 0.7).play(false, 0, Maqam::nahawand, 9).macros(0.5, 0.45, 0.55, 0, -7).p},
    {"Pop arabe pluck", "Pop arabe", P{}.osc(3, 2, 0, 0.4, 0.15, 2).subNoise(0, 0).filter(0.3, 0.3, 0.6).env(0, 0.3, 0.05, 0.3).play(false, 0, Maqam::bayati, 2).macros(0.55, 0.1, 0.35, 0.1, -8).p},
    {"Afro pluck", "Afro", P{}.osc(1, 3, 12, 0.25, 0.08, 1).subNoise(0, 0).filter(0.35, 0.35, 0.55).env(0, 0.22, 0, 0.2).play(false, 0, Maqam::equal, 0).macros(0.5, 0.05, 0.3, 0.05, -7).p},
    {"Afro log", "Afro", P{}.osc(0, 1, 12, 0.2, 0, 1).subNoise(0.4, 0).filter(0.45, 0.2, 0.35).env(0, 0.3, 0, 0.25).play(false, 0, Maqam::equal, 0).macros(0.5, 0, 0.15, 0.1, -10).p},
    {"Afro marimba", "Afro", P{}.osc(0, 0, 24, 0.3, 0, 1).subNoise(0, 0).filter(0.7, 0.1, 0.2).env(0, 0.35, 0, 0.35).play(false, 0, Maqam::equal, 0).macros(0.5, 0, 0.25, 0, -10).p},
    {"Basse sub", "Basse", P{}.osc(0, 1, 0, 0.2, 0, 1).subNoise(0.6, 0).filter(0.3, 0.05, 0.05).env(0.005, 0.5, 0.9, 0.15).play(true, 0.1, Maqam::equal, 0).macros(0.5, 0, 0, 0.2, -3).p},
    {"Basse reese", "Basse", P{}.osc(2, 2, 0, 0.6, 0.45, 2).subNoise(0.4, 0).filter(0.3, 0.2, 0.1).env(0.005, 0.5, 0.9, 0.15).play(true, 0.15, Maqam::equal, 0).macros(0.45, 0.3, 0, 0.35, -4).p},
    {"Init", "Base", P{}.osc(2, 2, 0, 0.0, 0.1, 1).subNoise(0, 0).filter(1.0, 0.0, 0.0).env(0, 0.4, 1.0, 0.2).play(false, 0, Maqam::equal, 0).macros(0.5, 0, 0, 0, -12).p},
}};

void SynthEngine::prepare(double sr) {
    sr_ = sr;
    chorus_.prepare(sr);
    delayL_.assign(static_cast<size_t>(sr) + 4, 0.0f);
    delayR_.assign(static_cast<size_t>(sr) + 4, 0.0f);
    reset();
}

void SynthEngine::reset() {
    for (auto& v : voices_) v = Voice{};
    monoCount_ = 0;
    sustain_ = false;
    chorus_.reset();
    std::fill(delayL_.begin(), delayL_.end(), 0.0f);
    std::fill(delayR_.begin(), delayR_.end(), 0.0f);
    delayPos_ = 0;
    for (auto& v : voices_) applyEnvelopes(v);
}

void SynthEngine::set(const SynthParams& p) {
    const bool monoChanged = p.mono != p_.mono;
    p_ = p;
    if (monoChanged) allNotesOff();
    for (auto& v : voices_) applyEnvelopes(v);
}

void SynthEngine::applyEnvelopes(Voice& v) {
    const double a = 0.001 + 2.5 * p_.attack * p_.attack, d = 0.03 + 3.0 * p_.decay * p_.decay, r = 0.01 + 3.0 * p_.release * p_.release;
    v.amp.set(sr_, a, d, p_.sustain, r);
    v.mod.set(sr_, a, d, p_.sustain * 0.5, r);
}

double SynthEngine::noise() {
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return static_cast<double>(rng_) / 2147483648.0 - 1.0;
}

// sine > triangle > saw > square, crossfading between neighbours
double SynthEngine::osc(double ph, double dt, double shape) const {
    shape = std::clamp(shape, 0.0, 3.0);
    const int i = std::min(2, static_cast<int>(shape));
    const double f = shape - i;
    auto wave = [&](int k) {
        switch (k) {
            case 0: return std::sin(kTwoPi * ph);
            case 1: return 1.0 - 4.0 * std::fabs(ph - 0.5) - 0.0;  // triangle, peak at 0.5
            case 2: return sawBlep(ph, dt);
            default: return pulseBlep(ph, dt, 0.5);
        }
    };
    return f < 1e-6 ? wave(i) : wave(i) * (1.0 - f) + wave(i + 1) * f;
}

SynthEngine::Voice* SynthEngine::freeVoice() {
    Voice* best = nullptr;
    for (auto& v : voices_)
        if (!v.amp.active()) return &v;
    for (auto& v : voices_)
        if (!v.held && (!best || v.order < best->order)) best = &v;
    if (!best)
        for (auto& v : voices_)
            if (!best || v.order < best->order) best = &v;
    return best;
}

void SynthEngine::startVoice(Voice& v, int note, double velocity, bool legato) {
    v.note = note;
    v.held = true;
    v.sustained = false;
    v.velocity = std::clamp(velocity, 0.0, 1.0);
    v.target = note;
    v.order = ++counter_;
    if (legato) return;
    // poly glide: start from the last note played
    v.pos = (p_.glide > 0.001 && lastNote_ >= 0.0) ? lastNote_ : note;
    if (v.amp.value < 1e-3) {
        for (size_t k = 0; k < kUnison; ++k) {
            v.o1[k].phase = 0.13 * k;  // spread the unison phases
            v.o2[k].phase = 0.29 * k;
        }
        v.sub.phase = 0.0;
        v.fl.reset();
        v.fr.reset();
        v.amp.value = 0.0;
        v.mod.value = 0.0;
    }
    applyEnvelopes(v);
    v.amp.on();
    v.mod.on();
}

void SynthEngine::noteOn(int note, double velocity) {
    if (p_.mono) {
        if (monoCount_ < static_cast<int>(monoStack_.size())) monoStack_[static_cast<size_t>(monoCount_++)] = note;
        Voice& v = voices_[0];
        const bool legato = v.amp.active() && v.held && v.amp.stage != Adsr::Stage::release;
        startVoice(v, note, velocity, legato);
        if (!legato && p_.glide <= 0.001) v.pos = note;
        lastNote_ = note;
        return;
    }
    for (auto& v : voices_)
        if (v.note == note && v.amp.active()) {
            startVoice(v, note, velocity, false);
            lastNote_ = note;
            return;
        }
    if (auto* v = freeVoice()) startVoice(*v, note, velocity, false);
    lastNote_ = note;
}

void SynthEngine::noteOff(int note) {
    if (p_.mono) {
        int w = 0;
        for (int i = 0; i < monoCount_; ++i)
            if (monoStack_[static_cast<size_t>(i)] != note) monoStack_[static_cast<size_t>(w++)] = monoStack_[static_cast<size_t>(i)];
        monoCount_ = w;
        Voice& v = voices_[0];
        if (v.note != note) return;
        if (monoCount_ > 0) {
            startVoice(v, monoStack_[static_cast<size_t>(monoCount_ - 1)], v.velocity, true);
            return;
        }
        v.held = false;
        if (sustain_) v.sustained = true;
        else { v.amp.off(); v.mod.off(); }
        return;
    }
    for (auto& v : voices_)
        if (v.note == note && v.held) {
            v.held = false;
            if (sustain_) v.sustained = true;
            else { v.amp.off(); v.mod.off(); }
        }
}

void SynthEngine::setSustain(bool down) {
    sustain_ = down;
    if (!down)
        for (auto& v : voices_)
            if (v.sustained) {
                v.sustained = false;
                v.amp.off();
                v.mod.off();
            }
}

void SynthEngine::allNotesOff() {
    monoCount_ = 0;
    for (auto& v : voices_) {
        v.held = v.sustained = false;
        v.amp.off();
        v.mod.off();
    }
}

void SynthEngine::render(float* left, float* right, int frames) {
    const auto& m = p_.macros;
    const double colour = m[0] - 0.5, motion = m[1], space = m[2], energy = m[3];
    const double cutBase = std::clamp(p_.cutoff + 0.6 * colour, 0.0, 1.0);
    const double envAmt = std::clamp(p_.filterEnv + 0.4 * colour, -1.0, 1.0);
    const double q = 0.6 + 9.0 * p_.resonance * p_.resonance;
    const double detCents = 40.0 * std::clamp(p_.detune + 0.3 * energy, 0.0, 1.0);
    const int uni = std::clamp(p_.unison, 1, kUnison);
    const double lfoRate = 0.3 + 5.5 * motion, lfoCut = 0.2 * motion, vibCents = 12.0 * motion + 40.0 * modWheel_;
    const double glideTime = 0.002 + 0.5 * p_.glide;
    const double glideCoef = std::exp(-1.0 / (glideTime * sr_ / 4.6));
    const double drive = 0.8 * energy;
    const double gain = std::pow(10.0, p_.volumeDb / 20.0) * 2.1;
    const int delayLen = static_cast<int>(0.375 * sr_);
    const double delayMix = 0.35 * space, fb = 0.35;
    // per unison copy: detune (cents) and stereo gains
    std::array<double, kUnison> det{}, gl{}, gr{}, ratio{};
    for (int k = 0; k < uni; ++k) {
        const double x = uni == 1 ? 0.0 : (2.0 * k / (uni - 1) - 1.0);
        det[static_cast<size_t>(k)] = x * detCents * 0.5;
        const double a = (x * 0.8 + 1.0) * kPi / 4.0;
        gl[static_cast<size_t>(k)] = std::cos(a) * std::sqrt(2.0) / uni;
        gr[static_cast<size_t>(k)] = std::sin(a) * std::sqrt(2.0) / uni;
        ratio[static_cast<size_t>(k)] = std::exp2(det[static_cast<size_t>(k)] / 1200.0);
    }
    const double o2ratio = std::pow(2.0, (p_.semis2 + detCents / 100.0 * 0.5) / 12.0);
    for (int n = 0; n < frames; ++n) {
        lfo_ += lfoRate / sr_;
        if (lfo_ >= 1.0) lfo_ -= 1.0;
        const double lfo = std::sin(kTwoPi * lfo_);
        double l = 0.0, r = 0.0;
        for (auto& v : voices_) {
            if (!v.amp.active()) continue;
            v.pos = v.target + (v.pos - v.target) * glideCoef;
            const double f = maqamFrequency(p_.maqam, p_.tonic, v.pos, bend_) * std::exp2(vibCents * lfo / 1200.0);
            const double a = v.amp.next(), me = v.mod.next();
            double sl = 0.0, sr = 0.0;
            for (int k = 0; k < uni; ++k) {
                const size_t kk = static_cast<size_t>(k);
                const double r1 = ratio[kk];
                const double dt1 = f * r1 / sr_, dt2 = f * o2ratio / r1 / sr_;
                const double s = osc(v.o1[kk].next(dt1), dt1, p_.shape1) + p_.mix2 * osc(v.o2[kk].next(dt2), dt2, p_.shape2);
                sl += s * gl[kk];
                sr += s * gr[kk];
            }
            const double dts = 0.5 * f / sr_;
            const double ph = v.sub.next(dts);
            const double extra = p_.sub * std::sin(kTwoPi * ph) + 0.6 * p_.noise * noise();
            sl += extra;
            sr += extra;
            const double cut = std::clamp(cutBase + envAmt * me * (0.5 + 0.5 * v.velocity) * 0.6 + lfoCut * lfo + (v.pos - 60.0) / 240.0, 0.0, 1.0);
            const double fc = 40.0 * std::pow(450.0, cut);
            v.fl.process(sl, fc, q, sr_);
            v.fr.process(sr, fc, q, sr_);
            const double vg = a * (0.5 + 0.5 * v.velocity) / (1.0 + p_.mix2 + p_.sub);
            l += v.fl.low * vg;
            r += v.fr.low * vg;
        }
        l *= 0.3;
        r *= 0.3;
        // chorus on the mid, then drive
        double cl = l, cr = r;
        if (motion > 0.001) {
            double xl = 0, xr = 0;
            chorus_.process(0.5 * (l + r), 0.3 + 0.7 * motion, 0.4 + motion, xl, xr);
            cl = l + 0.5 * motion * (xl - 0.5 * (l + r));
            cr = r + 0.5 * motion * (xr - 0.5 * (l + r));
        }
        cl = softClip(cl, drive);
        cr = softClip(cr, drive);
        // ping-pong delay (3/16 at 120 bpm)
        if (!delayL_.empty()) {
            const int rd = (delayPos_ - delayLen + static_cast<int>(delayL_.size())) % static_cast<int>(delayL_.size());
            const double dl = delayL_[static_cast<size_t>(rd)], dr = delayR_[static_cast<size_t>(rd)];
            delayL_[static_cast<size_t>(delayPos_)] = static_cast<float>(0.5 * (cl + cr) * (delayMix > 0 ? 1.0 : 0.0) + fb * dr);
            delayR_[static_cast<size_t>(delayPos_)] = static_cast<float>(fb * dl);
            delayPos_ = (delayPos_ + 1) % static_cast<int>(delayL_.size());
            cl += delayMix * dl;
            cr += delayMix * dr;
        }
        left[n] += static_cast<float>(cl * gain);
        right[n] += static_cast<float>(cr * gain);
    }
}

int SynthEngine::activeVoices() const {
    int n = 0;
    for (const auto& v : voices_) n += v.amp.active() ? 1 : 0;
    return n;
}

} // namespace souq
