#include "souq/keys.h"

#include <algorithm>
#include <cmath>

namespace souq {

using namespace synth;

// Presets: original sounds, named after a use, never after an artist.
const std::array<KeysPreset, 12> kKeysPresets{{
    {"Orgue raï 90", {KeysModel::organ, Maqam::rast, 0, 0.55, 0.45, 0.0, 0.55, 0.25, 0.0, 0.25, -8}},
    {"Orgue mariage", {KeysModel::organ, Maqam::bayati, 2, 0.75, 0.35, 0.0, 0.7, 0.4, 0.0, 0.2, -9}},
    {"Orgue doux", {KeysModel::organ, Maqam::equal, 0, 0.3, 0.2, 0.0, 0.35, 0.0, 0.05, 0.4, -7}},
    {"Piano électrique ballade", {KeysModel::epiano, Maqam::equal, 0, 0.45, 0.1, 0.0, 0.4, 0.05, 0.0, 0.45, -6}},
    {"Piano électrique brillant", {KeysModel::epiano, Maqam::equal, 0, 0.8, 0.05, 0.0, 0.25, 0.15, 0.0, 0.35, -7}},
    {"Piano Rast", {KeysModel::epiano, Maqam::rast, 0, 0.55, 0.15, 0.0, 0.35, 0.1, 0.0, 0.4, -6}},
    {"Lead mezoued", {KeysModel::lead, Maqam::bayati, 2, 0.6, 0.6, 0.35, 0.2, 0.3, 0.0, 0.2, -10}},
    {"Lead chaabi", {KeysModel::lead, Maqam::saba, 2, 0.5, 0.5, 0.25, 0.15, 0.2, 0.0, 0.2, -10}},
    {"Lead Hijaz nuit", {KeysModel::lead, Maqam::hijaz, 2, 0.35, 0.55, 0.45, 0.35, 0.1, 0.05, 0.35, -9}},
    {"Accordéon chaabi", {KeysModel::accordion, Maqam::rast, 0, 0.55, 0.25, 0.0, 0.5, 0.1, 0.1, 0.25, -9}},
    {"Accordéon musette", {KeysModel::accordion, Maqam::equal, 0, 0.6, 0.2, 0.0, 0.8, 0.05, 0.1, 0.3, -9}},
    {"Accordéon Bayati", {KeysModel::accordion, Maqam::bayati, 2, 0.45, 0.3, 0.0, 0.55, 0.1, 0.1, 0.25, -9}},
}};

void KeysEngine::prepare(double sr) {
    sr_ = sr;
    chorus_.prepare(sr);
    reset();
}

void KeysEngine::reset() {
    for (auto& v : voices_) {
        v = Voice{};
    }
    monoCount_ = 0;
    sustain_ = false;
    chorus_.reset();
    set(p_);
}

void KeysEngine::set(const KeysParams& p) {
    const bool modelChanged = p.model != p_.model;
    p_ = p;
    if (modelChanged) allNotesOff();
    for (auto& v : voices_) applyEnvelopes(v);
}

void KeysEngine::applyEnvelopes(Voice& v) {
    const double a = p_.attack, r = p_.release;
    switch (p_.model) {
        case KeysModel::organ:
            v.amp.set(sr_, 0.004 + 0.8 * a, 0.1, 1.0, 0.06 + 1.0 * r);
            v.mod.set(sr_, 0.001, 0.5 + 0.8 * (1.0 - p_.tone), 0.0, 0.1);  // percussion
            break;
        case KeysModel::epiano:
            v.amp.set(sr_, 0.002 + 0.5 * a, 4.0 + 4.0 * (1.0 - 0.5 * p_.tone), 0.0, 0.15 + 1.2 * r);
            v.mod.set(sr_, 0.001, 1.2 + 1.5 * (1.0 - p_.tone), 0.12, 0.4);
            break;
        case KeysModel::lead:
            v.amp.set(sr_, 0.008 + 0.8 * a, 0.6, 0.85, 0.08 + 0.8 * r);
            v.mod.set(sr_, 0.004, 1.2, 0.3, 0.4);
            break;
        default:  // accordion
            v.amp.set(sr_, 0.05 + 0.8 * a, 0.6, 0.95, 0.1 + 0.6 * r);
            v.mod.set(sr_, 0.05, 1.5, 0.7, 0.4);
            break;
    }
}

KeysEngine::Voice* KeysEngine::freeVoice() {
    Voice* best = nullptr;
    for (auto& v : voices_)
        if (!v.amp.active()) return &v;
    for (auto& v : voices_)  // steal the oldest released voice, else the oldest
        if (!v.held && (!best || v.order < best->order)) best = &v;
    if (!best)
        for (auto& v : voices_)
            if (!best || v.order < best->order) best = &v;
    return best;
}

void KeysEngine::startVoice(Voice& v, int note, double velocity, bool legato) {
    v.note = note;
    v.held = true;
    v.sustained = false;
    v.velocity = std::clamp(velocity, 0.0, 1.0);
    v.target = note;
    v.order = ++counter_;
    if (legato) return;  // glide from where the voice is, envelopes keep going
    v.pos = note;
    v.age = 0;
    v.vibPhase = 0.0;
    if (v.amp.value < 1e-3) {  // a silent voice starts clean; a sounding one carries on (no click)
        for (auto& ph : v.ph) ph.phase = 0.0;
        v.filter.reset();
        v.formant.reset();
        v.amp.value = 0.0;
    }
    applyEnvelopes(v);
    v.amp.on();  // the attack rises from where the envelope is
    v.mod.on();
}

void KeysEngine::noteOn(int note, double velocity) {
    if (p_.model == KeysModel::lead) {
        // mono, last note priority; legato notes glide
        if (monoCount_ < static_cast<int>(monoStack_.size())) monoStack_[static_cast<size_t>(monoCount_++)] = note;
        Voice& v = voices_[0];
        const bool legato = v.amp.active() && v.held && v.amp.stage != Adsr::Stage::release;
        startVoice(v, note, velocity, legato);
        return;
    }
    for (auto& v : voices_)
        if (v.note == note && v.amp.active()) {  // the same key again: restart that voice
            startVoice(v, note, velocity, false);
            return;
        }
    if (auto* v = freeVoice()) startVoice(*v, note, velocity, false);
}

void KeysEngine::noteOff(int note) {
    if (p_.model == KeysModel::lead) {
        int w = 0;
        for (int i = 0; i < monoCount_; ++i)
            if (monoStack_[static_cast<size_t>(i)] != note) monoStack_[static_cast<size_t>(w++)] = monoStack_[static_cast<size_t>(i)];
        monoCount_ = w;
        Voice& v = voices_[0];
        if (v.note != note) return;
        if (monoCount_ > 0) {  // back to the key still held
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

void KeysEngine::setSustain(bool down) {
    sustain_ = down;
    if (down) return;
    for (auto& v : voices_)
        if (v.sustained && !v.held) {
            v.sustained = false;
            v.amp.off();
            v.mod.off();
        }
}

void KeysEngine::allNotesOff() {
    for (auto& v : voices_) {
        v.held = false;
        v.sustained = false;
        v.amp.off();
        v.mod.off();
    }
    monoCount_ = 0;
}

int KeysEngine::activeVoices() const {
    int n = 0;
    for (const auto& v : voices_) n += v.amp.active() ? 1 : 0;
    return n;
}

double KeysEngine::renderVoice(Voice& v) {
    const double amp = v.amp.next();
    if (!v.amp.active()) {
        v.note = -1;
        return 0.0;
    }
    const double env2 = v.mod.next();
    // glide (lead only)
    if (p_.model == KeysModel::lead) {
        const double t = 0.004 + 0.35 * p_.glide;
        v.pos += (v.target - v.pos) * (1.0 - std::exp(-1.0 / (t * sr_)));
    } else {
        v.pos = v.target;
    }
    // vibrato in cents
    const double secs = static_cast<double>(v.age) / sr_;
    double depth, rate;
    switch (p_.model) {
        case KeysModel::lead:  // a singer's vibrato: comes in after the note has settled
            depth = 45.0 * p_.vibrato * std::clamp((secs - 0.18) / 0.4, 0.0, 1.0);
            rate = 5.6;
            break;
        case KeysModel::accordion: depth = 14.0 * p_.vibrato; rate = 5.0; break;
        default: depth = 22.0 * p_.vibrato; rate = 6.4; break;
    }
    depth += 40.0 * modWheel_;
    v.vibPhase += rate / sr_;
    if (v.vibPhase >= 1.0) v.vibPhase -= 1.0;
    const double vib = depth * std::sin(kTwoPi * v.vibPhase) / 100.0;
    const double f = maqamFrequency(p_.maqam, p_.tonic, v.pos + vib, bend_);
    const double dt = f / sr_, nyq = 0.45;
    ++v.age;

    double s = 0.0;
    switch (p_.model) {
        case KeysModel::organ: {
            static constexpr double ratio[8] = {0.5, 1, 2, 3, 4, 5, 6, 8};
            const double t = p_.tone;
            const double w[8] = {0.55, 1.0, 0.75, 0.45 + 0.35 * env2 * (0.3 + 0.7 * t), 0.35, 0.15 * t, 0.25 * t, 0.2 * t};
            for (int h = 0; h < 8; ++h) {
                const double d = dt * ratio[h];
                const double p = v.ph[h].next(d);
                if (d < nyq) s += w[h] * std::sin(kTwoPi * p);
            }
            s *= 0.33;
            break;
        }
        case KeysModel::epiano: {
            const double index = (0.6 + 3.0 * p_.tone) * (0.35 + 0.65 * v.velocity) * env2;
            const double m = std::sin(kTwoPi * v.ph[1].next(dt));
            const double c = std::sin(kTwoPi * v.ph[0].next(dt) + index * m);
            double tine = 0.0;
            if (dt * 14.0 < nyq) tine = std::sin(kTwoPi * v.ph[2].next(dt * 14.0)) * 0.18 * env2 * env2 * v.velocity;
            const double second = std::sin(kTwoPi * v.ph[3].next(dt * 2.0)) * 0.12 * p_.tone;
            s = 0.8 * c + tine + second;
            break;
        }
        case KeysModel::lead: {
            const double p0 = v.ph[0].next(dt), p1 = v.ph[1].next(dt * 1.003);
            const double raw = 0.65 * sawBlep(p0, dt) + 0.35 * pulseBlep(p1, dt * 1.003, 0.3);
            const double cutoff = f * (1.5 + 14.0 * std::pow(p_.tone, 1.5)) * (1.0 + 2.0 * env2);
            v.filter.process(raw, cutoff, 0.9, sr_);
            s = 0.8 * v.filter.low;
            break;
        }
        default: {  // accordion: two reeds detuned (musette) and a lower reed
            const double det = std::pow(2.0, (6.0 + 10.0 * p_.motion) / 1200.0);
            const double a = pulseBlep(v.ph[0].next(dt * det), dt * det, 0.22);
            const double b = pulseBlep(v.ph[1].next(dt / det), dt / det, 0.26);
            const double lo = 0.4 * pulseBlep(v.ph[2].next(dt * 0.5), dt * 0.5, 0.3);
            const double raw = 0.45 * (a + b) + lo;
            v.filter.process(raw, f * 5.0 + 2500.0 * p_.tone, 0.7, sr_);
            v.formant.process(raw, 1150.0, 1.6, sr_);
            s = 0.6 * (0.55 * v.filter.low + 0.45 * v.formant.band) * (0.85 + 0.15 * env2);
            break;
        }
    }
    return s * amp * (0.35 + 0.65 * v.velocity);
}

void KeysEngine::render(float* left, float* right, int frames) {
    const double gain = std::pow(10.0, p_.volumeDb / 20.0) * 1.5;
    const double rate = p_.model == KeysModel::organ ? 0.7 + 5.5 * p_.motion : 0.5 + 0.6 * p_.motion;
    for (int i = 0; i < frames; ++i) {
        double mono = 0.0;
        for (auto& v : voices_)
            if (v.amp.active()) mono += renderVoice(v);
        mono *= 0.3;  // one voice near -10 dBFS, a full chord near 0 dB before the drive
        double l, r;
        chorus_.process(mono, p_.motion, rate, l, r);
        left[i] += static_cast<float>(softClip(l, p_.drive) * gain);
        right[i] += static_cast<float>(softClip(r, p_.drive) * gain);
    }
}

} // namespace souq
