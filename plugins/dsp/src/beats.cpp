#include "souq/beats.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace souq {

using namespace synth;

namespace {

// Rows: kick, 808, snare, clap, closed hat, open hat, doum, tak, bendir, riq.
// The darbuka rhythms are written from their spoken form (D = doum, T = tak) on sixteenths.
const std::array<GrooveInfo, static_cast<size_t>(Groove::count)> kGrooves{{
    {"none", "Aucun (pads seuls)", 16, {"", "", "", "", "", "", "", "", "", ""}},
    // D T . T D . T .
    {"maqsoum", "Maqsoum", 16,
     {"X.......x.......", "................", "................", "................", "................", "................",
      "X.......X.......", "..X...x.....X.o.", "................", "x.o.x.o.x.o.x.o."}},
    // D D . T D . T .
    {"baladi", "Baladi", 16,
     {"X.x.....X.......", "................", "................", "................", "................", "................",
      "X.X.....X.......", "......X.....X.o.", "................", "x.o.x.o.x.o.x.o."}},
    // D T . D D . T .
    {"saidi", "Saïdi", 16,
     {"X.....x.X.......", "................", "................", "................", "................", "................",
      "X.....X.X.......", "..X.........X.o.", "................", "x.o.x.o.x.o.x.o."}},
    // D . . T . . T . (twice per bar, fast)
    {"malfuf", "Malfuf", 16,
     {"X.......X.......", "................", "................", "................", "................", "................",
      "X.......X.......", "...X..X....X..X.", "................", "x.o.x.o.x.o.x.o."}},
    // 6/8: D . T D T . on eighths, bendir on the strong beats
    {"chaabi68", "Chaabi 6/8", 12,
     {"X.....x.....", "............", "............", "....o...o...", "............", "............",
      "X.....X.....", "....X...X.o.", "X.....X.....", "x.o.x.o.x.o."}},
    {"rai", "Raï 90", 16,
     {"X.....x.X.....x.", "................", "................", "....X.......X...", "x.x.x.x.x.x.x.x.", "..............o.",
      "X.....X.X.......", "..x.....x.x...o.", "................", "................"}},
    {"trap", "Trap oriental", 16,
     {"X......x..x.....", "X......x..5.....", "........x.......", "........X.......", "x.o.xoxox.o.x.xo", "..............x.",
      "................", "...o.......o..o.", "................", "................"}},
    {"mahraganat", "Mahraganat", 16,
     {"X...X...X...X...", "................", "................", "....X.......X...", "..x...x...x...x.", "................",
      "X.......X.......", "..X...X.....X.X.", "................", "xoxoxoxoxoxoxoxo"}},
}};

BeatsParams preset(Groove g, Maqam m, int tonic, double tune, double decay, double punch, double swing, double humanize,
                   double drive, double slide, double volumeDb) {
    BeatsParams p;
    p.groove = g;
    p.maqam = m;
    p.tonic = tonic;
    p.tune = tune;
    p.decay = decay;
    p.punch = punch;
    p.swing = swing;
    p.humanize = humanize;
    p.drive = drive;
    p.slide = slide;
    p.volumeDb = volumeDb;
    return p;
}

constexpr std::array<double, kBeatsPads> kPan{0.0, 0.0, 0.05, -0.05, 0.3, 0.35, -0.15, -0.25, 0.15, 0.4};
constexpr std::array<int, kBeatsPads> kNotes{36, 37, 38, 39, 42, 46, 47, 48, 50, 51};

} // namespace

// Presets: original kits, named after a style or a use, never after an artist.
const std::array<BeatsPreset, 10> kBeatsPresets{{
    {"Maqsoum classique", preset(Groove::maqsoum, Maqam::rast, 0, 0, 0.5, 0.5, 0.1, 0.15, 0.15, 0.3, -6)},
    {"Baladi", preset(Groove::baladi, Maqam::bayati, 2, 0, 0.55, 0.5, 0.15, 0.15, 0.15, 0.3, -6)},
    {"Saïdi", preset(Groove::saidi, Maqam::rast, 0, 1, 0.5, 0.6, 0.1, 0.15, 0.2, 0.3, -6)},
    {"Malfuf rapide", preset(Groove::malfuf, Maqam::hijaz, 2, 2, 0.35, 0.65, 0.0, 0.1, 0.15, 0.3, -6)},
    {"Chaabi 6/8", preset(Groove::chaabi68, Maqam::rast, 7, 0, 0.5, 0.5, 0.2, 0.2, 0.2, 0.3, -6)},
    {"Raï 90", preset(Groove::rai, Maqam::rast, 9, 0, 0.45, 0.55, 0.05, 0.1, 0.3, 0.3, -6)},
    {"Trap oriental", preset(Groove::trap, Maqam::hijaz, 2, 0, 0.7, 0.6, 0.0, 0.05, 0.35, 0.5, -6)},
    {"Trap Bayati 808", preset(Groove::trap, Maqam::bayati, 2, -2, 0.9, 0.5, 0.0, 0.05, 0.45, 0.7, -7)},
    {"Mahraganat", preset(Groove::mahraganat, Maqam::saba, 2, 0, 0.4, 0.8, 0.0, 0.05, 0.5, 0.3, -7)},
    {"Kit libre", preset(Groove::none, Maqam::equal, 0, 0, 0.5, 0.5, 0.0, 0.0, 0.2, 0.3, -6)},
}};

const GrooveInfo& grooveInfo(Groove g) {
    const auto i = static_cast<size_t>(g);
    return kGrooves[i < kGrooves.size() ? i : 0];
}

int beatsPadForNote(int note) {
    for (int i = 0; i < kBeatsPads; ++i)
        if (kNotes[static_cast<size_t>(i)] == note) return i;
    return -1;
}

int beatsNoteForPad(int pad) { return pad >= 0 && pad < kBeatsPads ? kNotes[static_cast<size_t>(pad)] : -1; }

void BeatsEngine::prepare(double sr) {
    sr_ = sr;
    reset();
}

void BeatsEngine::reset() {
    for (auto& v : voices_) v = Voice{};
    for (auto& q : pending_) q = Pending{};
    running_ = false;
    lastStep_ = -1;
    step_ = -1;
}

void BeatsEngine::set(const BeatsParams& p) { p_ = p; }

double BeatsEngine::noise() {
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return static_cast<double>(rng_) / 2147483648.0 - 1.0;
}

void BeatsEngine::noteOn(int note, double velocity) {
    if (note >= 24 && note <= 35) {
        play808(note, velocity);
        return;
    }
    const int pad = beatsPadForNote(note);
    if (pad >= 0) trigger(pad, velocity);
}

void BeatsEngine::play808(double note, double velocity) {
    auto& v = voices_[static_cast<size_t>(BeatsPad::bass808)];
    const double f = maqamFrequency(p_.maqam, p_.tonic, note, p_.tune);
    if (v.active && v.amp > 0.02 && p_.slide > 0.001) {
        v.from = v.cur;  // slide from where the sounding 808 is
        v.glide = 0.02 + 0.18 * p_.slide;
    } else {
        v.from = f;
        v.glide = 0.0;
        if (!v.active) v.phase = 0.0;
    }
    v.active = true;
    v.freq = v.cur = f;
    v.vel = velocity;
    v.t = 0.0;
    v.flash = 1.0;
    v.amp = 1.0;
    v.ampCoef = std::exp(-6.9 / ((0.4 + 2.6 * p_.decay) * sr_));
}

void BeatsEngine::trigger(int pad, double vel) {
    if (pad < 0 || pad >= kBeatsPads) return;
    if (pad == static_cast<int>(BeatsPad::bass808)) {
        play808(24 + p_.tonic, vel);
        return;
    }
    auto& v = voices_[static_cast<size_t>(pad)];
    const double r = std::pow(2.0, p_.tune / 12.0), d = p_.decay, pu = p_.punch;
    auto coef = [this](double seconds) { return std::exp(-6.9 / (std::max(0.001, seconds) * sr_)); };
    auto mode = [&](size_t i, double f, double a, double dec) {
        v.modes[i].freq = f;
        v.modes[i].amp = a;
        v.modes[i].coef = coef(dec);
        v.modes[i].phase = 0.0;
    };
    const bool wasActive = v.active;
    v.active = true;
    v.vel = vel;
    v.t = 0.0;
    v.flash = 1.0;
    v.drop = 0.0;
    v.noiseAmp = 0.0;
    v.amp = 0.0;
    for (auto& m : v.modes) m.amp = 0.0;
    switch (static_cast<BeatsPad>(pad)) {
        case BeatsPad::kick:
            if (!wasActive) v.phase = 0.0;
            v.freq = 48.0 * r;
            v.amp = 1.0;
            v.ampCoef = coef(0.35 + 0.5 * d);
            v.noiseAmp = 0.5 * pu;
            v.noiseCoef = coef(0.012);
            break;
        case BeatsPad::snare:
            mode(0, 185.0 * r, 0.55, 0.15 + 0.1 * d);
            mode(1, 330.0 * r, 0.3, 0.1);
            v.drop = 0.05;
            v.noiseAmp = 0.45 + 0.5 * pu;
            v.noiseCoef = coef(0.2 + 0.2 * d);
            break;
        case BeatsPad::clap:
            v.noiseAmp = 1.0;
            v.noiseCoef = coef(0.18 + 0.25 * d);
            break;
        case BeatsPad::hatClosed: {
            v.amp = 1.0;
            v.ampCoef = coef(0.07 + 0.08 * d);
            auto& open = voices_[static_cast<size_t>(BeatsPad::hatOpen)];
            open.ampCoef = coef(0.02);  // the closed hat chokes the open one
            break;
        }
        case BeatsPad::hatOpen:
            v.amp = 1.0;
            v.ampCoef = coef(0.45 + 0.5 * d);
            break;
        case BeatsPad::doum:
            mode(0, 92.0 * r, 0.9, 0.5 + 0.5 * d);
            mode(1, 92.0 * 1.59 * r, 0.3, 0.25);
            mode(2, 92.0 * 2.14 * r, 0.15, 0.15);
            v.drop = 0.12;
            v.noiseAmp = 0.4;
            v.noiseCoef = coef(0.02);
            break;
        case BeatsPad::tak: {
            const double s = 0.7 + 0.6 * d;
            mode(0, 820.0 * r, 0.5, 0.09 * s);
            mode(1, 1340.0 * r, 0.35, 0.06 * s);
            mode(2, 1960.0 * r, 0.25, 0.045 * s);
            mode(3, 2710.0 * r, 0.15, 0.03 * s);
            v.drop = 0.03;
            v.noiseAmp = 0.25 + 0.45 * pu;
            v.noiseCoef = coef(0.008);
            break;
        }
        case BeatsPad::bendir:
            mode(0, 74.0 * r, 0.8, 0.45 + 0.6 * d);
            mode(1, 118.0 * r, 0.35, 0.3);
            v.drop = 0.08;
            v.noiseAmp = 0.55;
            v.noiseCoef = coef(0.22 + 0.25 * d);
            break;
        case BeatsPad::riq: {
            const double s = 0.6 + 0.8 * d;
            const double f[] = {3150, 4370, 5520, 6980, 8840}, a[] = {0.25, 0.22, 0.18, 0.14, 0.1}, dec[] = {0.2, 0.17, 0.14, 0.11, 0.08};
            for (size_t i = 0; i < 5; ++i) mode(i, f[i] * r, a[i], dec[i] * s);
            mode(5, 950.0 * r, 0.3, 0.04);
            v.noiseAmp = 0.6;
            v.noiseCoef = coef(0.01);
            break;
        }
        case BeatsPad::bass808:
        case BeatsPad::count: break;
    }
}

double BeatsEngine::renderVoice(int pad, Voice& v) {
    const double t = v.t, dt = 1.0 / sr_;
    double out = 0.0;
    auto modes = [&] {
        const double mul = 1.0 + v.drop * std::exp(-t / 0.02);
        double s = 0.0;
        for (auto& m : v.modes) {
            if (m.amp < 1e-6) continue;
            s += m.amp * std::sin(kTwoPi * m.phase);
            m.phase += m.freq * mul * dt;
            if (m.phase >= 1.0) m.phase -= std::floor(m.phase);
            m.amp *= m.coef;
        }
        return s;
    };
    auto bursts = [&](std::initializer_list<double> at, double tau) {
        double e = 0.0;
        for (double a : at)
            if (t >= a) e += std::exp(-(t - a) / tau);
        return e;
    };
    switch (static_cast<BeatsPad>(pad)) {
        case BeatsPad::kick: {
            const double f = v.freq * (1.0 + (2.0 + 4.0 * p_.punch) * std::exp(-t / 0.028));
            v.phase += f * dt;
            if (v.phase >= 1.0) v.phase -= std::floor(v.phase);
            const double body = std::sin(kTwoPi * v.phase) * v.amp;
            v.amp *= v.ampCoef;
            v.f1.process(noise(), 1800.0, 0.7, sr_);
            out = body + 0.6 * v.f1.high * v.noiseAmp;
            v.noiseAmp *= v.noiseCoef;
            break;
        }
        case BeatsPad::bass808: {
            double f = v.freq;
            if (v.glide > 0.0) f = std::exp(std::log(v.from) + (std::log(v.freq) - std::log(v.from)) * (1.0 - std::exp(-t / (v.glide / 3.0))));
            v.cur = f;
            f *= 1.0 + 0.5 * p_.punch * std::exp(-t / 0.015);
            v.phase += f * dt;
            if (v.phase >= 1.0) v.phase -= std::floor(v.phase);
            const double g = 1.0 + 5.0 * p_.drive;
            const double s = std::tanh(g * std::sin(kTwoPi * v.phase)) / std::tanh(g);
            out = 0.85 * s * v.amp * std::min(1.0, t / 0.002);
            v.amp *= v.ampCoef;
            break;
        }
        case BeatsPad::snare:
            v.f1.process(noise(), 1200.0, 0.6, sr_);
            v.f2.process(v.f1.high, 8000.0, 0.7, sr_);
            out = modes() + 0.7 * v.f2.low * v.noiseAmp;
            v.noiseAmp *= v.noiseCoef;
            break;
        case BeatsPad::clap: {
            const double e = bursts({0.0, 0.010, 0.020}, 0.0035) + (t >= 0.028 ? 0.75 * v.noiseAmp : 0.0);
            v.f1.process(noise(), 1150.0, 1.4, sr_);
            out = v.f1.band * e;
            v.noiseAmp *= v.noiseCoef;
            break;
        }
        case BeatsPad::hatClosed:
        case BeatsPad::hatOpen: {
            static constexpr double kHat[] = {205.3, 304.4, 369.6, 522.7, 540.0, 800.0};
            const double r = std::pow(2.0, p_.tune / 12.0) * 1.7;
            double s = 0.0;
            for (size_t i = 0; i < 6; ++i) {
                s += v.hatPhase[i] < 0.5 ? 1.0 : -1.0;
                v.hatPhase[i] += kHat[i] * r * dt;
                if (v.hatPhase[i] >= 1.0) v.hatPhase[i] -= 1.0;
            }
            s = s / 6.0 + 0.3 * noise();
            v.f1.process(s, 7000.0, 0.7, sr_);
            v.f2.process(v.f1.high, 7000.0, 0.7, sr_);
            out = 0.9 * v.f2.high * v.amp;
            v.amp *= v.ampCoef;
            break;
        }
        case BeatsPad::doum:
            v.f1.process(noise(), 350.0, 0.7, sr_);
            out = modes() + 2.0 * v.f1.low * v.noiseAmp;
            v.noiseAmp *= v.noiseCoef;
            break;
        case BeatsPad::tak:
            v.f1.process(noise(), 2800.0, 0.8, sr_);
            out = modes() + 1.2 * v.f1.band * v.noiseAmp;
            v.noiseAmp *= v.noiseCoef;
            break;
        case BeatsPad::bendir: {
            // the gut snares under the skin buzz with the membrane's motion
            const double buzz = 0.4 + 0.6 * std::fabs(std::sin(kTwoPi * v.modes[0].freq * t));
            v.f1.process(noise(), 2600.0, 0.9, sr_);
            out = modes() + 0.8 * v.f1.band / 0.9 * v.noiseAmp * buzz;
            v.noiseAmp *= v.noiseCoef;
            break;
        }
        case BeatsPad::riq: {
            const double e = bursts({0.0, 0.006, 0.013}, 0.004) * v.noiseAmp / 0.6;
            v.f1.process(noise(), 6000.0, 0.7, sr_);
            out = modes() + 0.7 * v.f1.high * e;
            v.noiseAmp *= v.noiseCoef;
            break;
        }
        case BeatsPad::count: break;
    }
    v.t += dt;
    if (v.t > 0.05) {
        double energy = v.amp + v.noiseAmp;
        for (const auto& m : v.modes) energy += m.amp;
        if (energy < 1e-4) {
            v.active = false;
            v.f1.reset();
            v.f2.reset();
        }
    }
    return out * v.vel;
}

void BeatsEngine::setClock(bool running, double ppq, double bpm) {
    bpm_ = std::clamp(bpm, 30.0, 300.0);
    if (!running) {
        running_ = false;
        step_ = -1;
        return;
    }
    if (!running_ || std::fabs(ppq - ppq_) > 0.05) {
        ppq_ = ppq;
        lastStep_ = static_cast<long long>(std::floor(ppq * 4.0 - 1e-7));
    } else {
        ppq_ = ppq;
    }
    running_ = true;
}

void BeatsEngine::schedule(int pad, double vel, double note, int wait) {
    for (auto& q : pending_)
        if (q.pad < 0) {
            q = Pending{pad, vel, note, wait};
            return;
        }
}

void BeatsEngine::runSequencer() {
    const long long s = static_cast<long long>(std::floor(ppq_ * 4.0 + 1e-7));
    if (s == lastStep_) return;
    lastStep_ = s;
    const auto& gi = grooveInfo(p_.groove);
    if (p_.groove == Groove::none || gi.steps <= 0) {
        step_ = -1;
        return;
    }
    const int idx = static_cast<int>(((s % gi.steps) + gi.steps) % gi.steps);
    step_ = idx;
    const double stepSamples = 0.25 * 60.0 / bpm_ * sr_;
    for (int pad = 0; pad < kBeatsPads; ++pad) {
        const char* row = gi.rows[static_cast<size_t>(pad)];
        if (row == nullptr || static_cast<int>(std::strlen(row)) <= idx) continue;
        const char c = row[idx];
        double vel = 0.0, note = 24 + p_.tonic;
        switch (c) {
            case 'X': vel = 1.0; break;
            case 'x': vel = 0.75; break;
            case 'o': vel = 0.45; break;
            case '5': vel = 0.8; note += 7; break;
            case '8': vel = 0.8; note += 12; break;
            default: continue;
        }
        double delay = (idx % 2 == 1) ? p_.swing * stepSamples / 3.0 : 0.0;
        if (p_.humanize > 0.0) {
            vel *= 1.0 - p_.humanize * 0.25 * (0.5 + 0.5 * noise());
            delay += p_.humanize * 0.008 * sr_ * (0.5 + 0.5 * noise());
        }
        schedule(pad, vel, pad == static_cast<int>(BeatsPad::bass808) ? note : -1.0, static_cast<int>(delay));
    }
}

void BeatsEngine::render(float* left, float* right, int frames) {
    std::array<double, kBeatsPads> gl{}, gr{};
    for (size_t i = 0; i < static_cast<size_t>(kBeatsPads); ++i) {
        const double a = (kPan[i] + 1.0) * kPi / 4.0, lv = std::clamp(p_.level[i], 0.0, 1.5) * std::sqrt(2.0) * 0.7;
        gl[i] = std::cos(a) * lv;
        gr[i] = std::sin(a) * lv;
    }
    const double gain = std::pow(10.0, p_.volumeDb / 20.0) * 1.4;
    for (int n = 0; n < frames; ++n) {
        if (running_) {
            runSequencer();
            ppq_ += bpm_ / 60.0 / sr_;
        }
        for (auto& q : pending_) {
            if (q.pad < 0) continue;
            if (q.wait-- > 0) continue;
            if (q.pad == static_cast<int>(BeatsPad::bass808)) play808(q.note, q.vel);
            else trigger(q.pad, q.vel);
            q.pad = -1;
        }
        double l = 0.0, r = 0.0;
        for (int pad = 0; pad < kBeatsPads; ++pad) {
            auto& v = voices_[static_cast<size_t>(pad)];
            if (!v.active) continue;
            const double s = renderVoice(pad, v);
            l += s * gl[static_cast<size_t>(pad)];
            r += s * gr[static_cast<size_t>(pad)];
        }
        l = softClip(l, p_.drive * 0.5) * gain;
        r = softClip(r, p_.drive * 0.5) * gain;
        left[n] += static_cast<float>(l);
        right[n] += static_cast<float>(r);
    }
    const double fade = std::exp(-frames / (0.12 * sr_));
    for (auto& v : voices_) v.flash *= fade;
}

int BeatsEngine::activeVoices() const {
    int n = 0;
    for (const auto& v : voices_) n += v.active ? 1 : 0;
    return n;
}

} // namespace souq
