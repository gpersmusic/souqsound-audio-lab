#include "souq/pads.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace souq {

using namespace synth;

namespace {
PadsParams preset(PadsTexture t, Maqam m, int tonic, double mood, double motion, double density, double size, double spray,
                  double shimmer, double reverb, double attack, double release, double volumeDb) {
    PadsParams p;
    p.texture = t;
    p.maqam = m;
    p.tonic = tonic;
    p.mood = mood;
    p.motion = motion;
    p.density = density;
    p.size = size;
    p.spray = spray;
    p.shimmer = shimmer;
    p.reverb = reverb;
    p.attack = attack;
    p.release = release;
    p.volumeDb = volumeDb;
    return p;
}

// a bank of partials (frequency, amplitude) summed with rotating phasors
void additive(std::vector<float>& out, double sr, const std::vector<std::pair<double, double>>& partials, uint32_t seed) {
    std::vector<double> acc(out.size(), 0.0);
    uint32_t s = seed;
    for (const auto& [f, a] : partials) {
        if (f <= 0.0 || f >= sr * 0.45 || a <= 0.0) continue;
        s = s * 1664525u + 1013904223u;
        const double phase = kTwoPi * (s >> 8) / 16777216.0;
        std::complex<double> z = std::polar(a, phase);
        const std::complex<double> w = std::polar(1.0, kTwoPi * f / sr);
        for (size_t i = 0; i < acc.size(); ++i) {
            acc[i] += z.imag();
            z *= w;
            if ((i & 4095) == 0) z *= a / std::abs(z);  // keep the amplitude exact
        }
    }
    for (size_t i = 0; i < acc.size(); ++i) out[i] = static_cast<float>(acc[i]);
}

// leaves the signal alone below 0.8, then bends it smoothly under 1.0 (big chords in a long shimmer)
inline double safety(double x) {
    const double a = std::fabs(x);
    if (a <= 0.8) return x;
    return std::copysign(0.8 + 0.2 * std::tanh((a - 0.8) / 0.2), x);
}

void normalise(std::vector<float>& v, double peak) {
    float m = 1e-9f;
    for (float x : v) m = std::max(m, std::fabs(x));
    for (float& x : v) x = static_cast<float>(x * peak / m);
}
} // namespace

// Presets: original textures, named after a mood, never after an artist.
const std::array<PadsPreset, 12> kPadsPresets{{
    {"Voix du désert", preset(PadsTexture::voice, Maqam::bayati, 2, 0.45, 0.4, 0.5, 0.55, 0.3, 0.1, 0.5, 0.45, 0.5, -6)},
    {"Chœur Hijaz", preset(PadsTexture::voice, Maqam::hijaz, 2, 0.55, 0.35, 0.6, 0.5, 0.25, 0.2, 0.55, 0.4, 0.55, -6)},
    {"Cordes de soie", preset(PadsTexture::strings, Maqam::rast, 0, 0.5, 0.3, 0.55, 0.6, 0.2, 0.0, 0.45, 0.5, 0.5, -6)},
    {"Cordes Nahawand", preset(PadsTexture::strings, Maqam::nahawand, 9, 0.4, 0.35, 0.6, 0.6, 0.25, 0.05, 0.5, 0.6, 0.6, -6)},
    {"Verre et nuit", preset(PadsTexture::glass, Maqam::kurd, 9, 0.4, 0.5, 0.45, 0.45, 0.4, 0.2, 0.6, 0.3, 0.6, -7)},
    {"Cristal shimmer", preset(PadsTexture::glass, Maqam::equal, 0, 0.75, 0.45, 0.5, 0.4, 0.35, 0.7, 0.7, 0.35, 0.7, -8)},
    {"Souffle de ney", preset(PadsTexture::breath, Maqam::bayati, 2, 0.5, 0.35, 0.6, 0.6, 0.2, 0.05, 0.45, 0.35, 0.45, -5)},
    {"Vent du Sahara", preset(PadsTexture::breath, Maqam::saba, 2, 0.35, 0.7, 0.7, 0.35, 0.8, 0.15, 0.65, 0.6, 0.7, -5)},
    {"Nuit profonde", preset(PadsTexture::night, Maqam::kurd, 9, 0.2, 0.3, 0.5, 0.65, 0.2, 0.0, 0.5, 0.6, 0.7, -6)},
    {"Drone Saba", preset(PadsTexture::night, Maqam::saba, 2, 0.3, 0.45, 0.55, 0.7, 0.3, 0.1, 0.55, 0.7, 0.8, -6)},
    {"Aube", preset(PadsTexture::strings, Maqam::rast, 0, 0.8, 0.4, 0.55, 0.5, 0.3, 0.5, 0.65, 0.6, 0.7, -7)},
    {"Init", preset(PadsTexture::voice, Maqam::equal, 0, 0.5, 0.0, 0.5, 0.5, 0.0, 0.0, 0.0, 0.1, 0.2, -6)},
}};

void PadsEngine::prepare(double sr) {
    const bool rebuild = sr != sr_ || sources_[0].empty();
    sr_ = sr;
    if (rebuild) buildSources();
    const double k = sr / 44100.0;
    const int base[4] = {1557, 1617, 1491, 1422};
    for (size_t i = 0; i < 4; ++i) {
        fdnLen_[i] = static_cast<int>(base[i] * k * 1.4);
        fdn_[i].assign(static_cast<size_t>(fdnLen_[i]) + 2, 0.0f);
    }
    const int d[2] = {142, 379};
    for (size_t i = 0; i < 2; ++i) {
        diffLen_[i] = static_cast<int>(d[i] * k);
        diff_[i].assign(static_cast<size_t>(diffLen_[i]) + 1, 0.0f);
    }
    shift_.assign(static_cast<size_t>(0.12 * sr) + 4, 0.0f);
    reset();
}

void PadsEngine::reset() {
    for (auto& v : voices_) v = Voice{};
    for (auto& b : fdn_) std::fill(b.begin(), b.end(), 0.0f);
    for (auto& b : diff_) std::fill(b.begin(), b.end(), 0.0f);
    std::fill(shift_.begin(), shift_.end(), 0.0f);
    fdnPos_ = {};
    diffPos_ = {};
    damp_ = {};
    shiftPos_ = 0;
    shiftPhase_ = shimmerFb_ = shLow_ = shDc_ = 0.0;
    sustain_ = false;
}

void PadsEngine::buildSources() {
    const size_t len = static_cast<size_t>(2.0 * sr_);
    const double f = kSourceHz;
    std::vector<std::pair<double, double>> parts;
    // voice: harmonics shaped by three formants of an open vowel, three detuned singers
    auto vowel = [](double hz) {
        const double F[3] = {700, 1150, 2600}, B[3] = {110, 130, 200}, A[3] = {1.0, 0.6, 0.25};
        double g = 0.02;
        for (int i = 0; i < 3; ++i) g += A[i] / (1.0 + std::pow((hz - F[i]) / B[i], 2.0));
        return g;
    };
    for (double c : {0.0, 5.0, -5.0})
        for (int h = 1; h <= 60; ++h) {
            const double hz = f * h * std::exp2(c / 1200.0);
            parts.push_back({hz, (c == 0.0 ? 1.0 : 0.6) * vowel(f * h) / std::sqrt(h)});
        }
    auto& voice = sources_[static_cast<size_t>(PadsTexture::voice)];
    voice.assign(len, 0.0f);
    additive(voice, sr_, parts, 11u);
    normalise(voice, 0.5);
    // strings: an ensemble of saws
    parts.clear();
    for (double c : {-9.0, -4.0, 0.0, 4.0, 9.0})
        for (int h = 1; h <= 60; ++h) parts.push_back({f * h * std::exp2(c / 1200.0), std::exp(-h / 25.0) / h});
    auto& strings = sources_[static_cast<size_t>(PadsTexture::strings)];
    strings.assign(len, 0.0f);
    additive(strings, sr_, parts, 23u);
    normalise(strings, 0.5);
    // glass: octaves and a few bright partials, slowly beating
    parts.clear();
    const std::pair<int, double> g[] = {{1, 1.0}, {2, 0.5}, {3, 0.25}, {4, 0.35}, {6, 0.15}, {8, 0.1}};
    for (const auto& [h, a] : g) {
        parts.push_back({f * h, a});
        if (h <= 2) parts.push_back({f * h * std::exp2(3.0 / 1200.0), 0.5 * a});
    }
    auto& glass = sources_[static_cast<size_t>(PadsTexture::glass)];
    glass.assign(len, 0.0f);
    additive(glass, sr_, parts, 37u);
    normalise(glass, 0.5);
    // breath: noise through narrow resonances on the harmonics, over a soft tone (a ney)
    auto& breath = sources_[static_cast<size_t>(PadsTexture::breath)];
    breath.assign(len, 0.0f);
    {
        uint32_t s = 99u;
        std::vector<double> y1(10, 0.0), y2(10, 0.0);
        const double r = std::exp(-kPi * 8.0 / sr_);
        for (size_t i = 0; i < len; ++i) {
            s ^= s << 13;
            s ^= s >> 17;
            s ^= s << 5;
            const double x = static_cast<double>(s) / 2147483648.0 - 1.0;
            double out = 0.03 * x;
            for (int h = 1; h <= 10; ++h) {
                const double w = kTwoPi * f * h / sr_;
                const double y = (1.0 - r) * x + 2.0 * r * std::cos(w) * y1[static_cast<size_t>(h - 1)] - r * r * y2[static_cast<size_t>(h - 1)];
                y2[static_cast<size_t>(h - 1)] = y1[static_cast<size_t>(h - 1)];
                y1[static_cast<size_t>(h - 1)] = y;
                out += y / h;
            }
            breath[i] = static_cast<float>(out);
        }
    }
    normalise(breath, 0.3);
    {
        // the tone under the breath (a ney sounds a clear note through its noise)
        std::vector<float> tone(len, 0.0f);
        parts.clear();
        for (int h = 1; h <= 8; ++h) parts.push_back({f * h, 1.0 / std::pow(h, 1.5)});
        additive(tone, sr_, parts, 77u);
        normalise(tone, 0.4);
        for (size_t i = 0; i < len; ++i) breath[i] += tone[i];
    }
    normalise(breath, 0.5);
    // night: odd harmonics, dark, with a sub an octave down
    parts.clear();
    for (int h = 1; h <= 31; h += 2) parts.push_back({f * h, std::exp(-h / 12.0) / h});
    parts.push_back({f * 0.5, 0.6});
    auto& night = sources_[static_cast<size_t>(PadsTexture::night)];
    night.assign(len, 0.0f);
    additive(night, sr_, parts, 51u);
    normalise(night, 0.5);
}

void PadsEngine::set(const PadsParams& p) {
    p_ = p;
    const double a = 0.01 + 4.0 * p_.attack * p_.attack, r = 0.05 + 6.0 * p_.release * p_.release;
    for (auto& v : voices_) {
        const double keep = v.amp.value;
        const auto stage = v.amp.stage;
        v.amp.set(sr_, a, 1.0, 1.0, r);
        v.amp.value = keep;
        v.amp.stage = stage;
    }
}

double PadsEngine::rand01() {
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return static_cast<double>(rng_) / 4294967296.0;
}

PadsEngine::Voice* PadsEngine::freeVoice() {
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

void PadsEngine::noteOn(int note, double velocity) {
    Voice* v = nullptr;
    for (auto& x : voices_)
        if (x.note == note && x.amp.active()) v = &x;
    if (v == nullptr) {
        v = freeVoice();
        if (v->amp.value < 1e-3) {
            for (auto& g : v->grains) g.on = false;
            v->fl.reset();
            v->fr.reset();
            v->amp.value = 0.0;
            v->drift = rand01();
            v->nextGrain = 0.0;
        }
    }
    v->note = note;
    v->held = true;
    v->sustained = false;
    v->velocity = std::clamp(velocity, 0.0, 1.0);
    v->order = ++counter_;
    v->amp.set(sr_, 0.01 + 4.0 * p_.attack * p_.attack, 1.0, 1.0, 0.05 + 6.0 * p_.release * p_.release);
    v->amp.on();
}

void PadsEngine::noteOff(int note) {
    for (auto& v : voices_)
        if (v.note == note && v.held) {
            v.held = false;
            if (sustain_) v.sustained = true;
            else v.amp.off();
        }
}

void PadsEngine::setSustain(bool down) {
    sustain_ = down;
    if (!down)
        for (auto& v : voices_)
            if (v.sustained) {
                v.sustained = false;
                v.amp.off();
            }
}

void PadsEngine::allNotesOff() {
    for (auto& v : voices_) {
        v.held = v.sustained = false;
        v.amp.off();
    }
}

void PadsEngine::spawn(Voice& v, double freq) {
    const auto& src = sources_[static_cast<size_t>(p_.texture) % sources_.size()];
    double rate = freq / kSourceHz * sr_ / sr_;
    double gain = 1.0;
    const double r = rand01();
    if (r < (0.5 - p_.mood) * 0.5) {  // dark half: some grains an octave below
        rate *= 0.5;
        gain = 0.7;
    } else if (r > 1.0 - (p_.mood - 0.5) * 0.4) {  // bright half: sparkles an octave above
        rate *= 2.0;
        gain = 0.35;
    }
    rate *= std::exp2((p_.motion * 8.0 + modWheel_ * 15.0) * (2.0 * rand01() - 1.0) / 1200.0);
    const double len = (0.04 + 0.36 * p_.size) * sr_;
    const double usable = static_cast<double>(src.size()) - len * rate - 4.0;
    if (usable <= 0.0) return;
    double at = v.drift + p_.spray * (rand01() - 0.5);
    at -= std::floor(at);
    const double pan = (2.0 * rand01() - 1.0) * (0.25 + 0.6 * p_.spray);
    const double a = (pan + 1.0) * kPi / 4.0;
    for (auto& g : v.grains)
        if (!g.on) {
            g = Grain{true, at * usable, rate, 0.0, len, std::cos(a) * std::sqrt(2.0), std::sin(a) * std::sqrt(2.0), gain};
            return;
        }
}

void PadsEngine::render(float* left, float* right, int frames) {
    if (fdnLen_[0] == 0) return;  // not prepared yet
    const double densityHz = 8.0 + 52.0 * p_.density;
    const double sizeS = 0.04 + 0.36 * p_.size;
    const double norm = 1.0 / std::sqrt(std::max(1.0, 0.5 * densityHz * sizeS));
    const double cutoff = 600.0 * std::pow(30.0, p_.mood);
    const double gain = std::pow(10.0, p_.volumeDb / 20.0) * 1.2;
    const auto& src = sources_[static_cast<size_t>(p_.texture) % sources_.size()];
    const int n = static_cast<int>(src.size());
    // reverb settings
    const double t60 = 1.5 + 6.5 * p_.reverb;
    std::array<double, 4> fb{};
    for (size_t i = 0; i < 4; ++i) fb[i] = std::pow(10.0, -3.0 * fdnLen_[i] / (sr_ * t60));
    // shimmer: the tail, an octave up and band-limited, is sent back into the reverb; each trip
    // moves it up an octave into the low-pass, so it fades instead of building up
    const double mix = p_.reverb, shim = 0.5 * p_.shimmer;
    const double shLp = std::exp(-kTwoPi * 5000.0 / sr_), shHp = std::exp(-kTwoPi * 250.0 / sr_);
    const int W = static_cast<int>(0.05 * sr_);
    for (int s = 0; s < frames; ++s) {
        double l = 0.0, r = 0.0;
        for (auto& v : voices_) {
            if (!v.amp.active()) continue;
            const double freq = maqamFrequency(p_.maqam, p_.tonic, v.note, bend_);
            if (v.held || v.sustained || v.amp.value > 1e-3) {
                v.nextGrain -= 1.0;
                if (v.nextGrain <= 0.0) {
                    spawn(v, freq);
                    v.nextGrain += sr_ / densityHz * (0.7 + 0.6 * rand01());
                }
            }
            v.drift += p_.motion * 0.05 / sr_;
            if (v.drift >= 1.0) v.drift -= 1.0;
            double gl = 0.0, gr = 0.0;
            for (auto& g : v.grains) {
                if (!g.on) continue;
                const double w = std::sin(kPi * g.k / g.len);
                const double pos = g.pos + g.k * g.rate;
                const int i = static_cast<int>(pos);
                if (i + 1 >= n) { g.on = false; continue; }
                const double f = pos - i;
                const double x = (src[static_cast<size_t>(i)] * (1.0 - f) + src[static_cast<size_t>(i + 1)] * f) * w * w * g.gain;
                gl += x * g.gl;
                gr += x * g.gr;
                g.k += 1.0;
                if (g.k >= g.len) g.on = false;
            }
            const double a = v.amp.next() * (0.5 + 0.5 * v.velocity) * norm;
            v.fl.process(gl * a, cutoff, 0.7, sr_);
            v.fr.process(gr * a, cutoff, 0.7, sr_);
            l += v.fl.low;
            r += v.fr.low;
        }
        l *= 0.5;
        r *= 0.5;

        // reverb input: two allpass diffusers on the mid, plus the shimmer
        double x = 0.5 * (l + r) + shim * shimmerFb_;
        for (size_t d = 0; d < 2; ++d) {
            auto& b = diff_[d];
            const double delayed = b[static_cast<size_t>(diffPos_[d])];
            const double y = -0.6 * x + delayed;
            b[static_cast<size_t>(diffPos_[d])] = static_cast<float>(x + 0.6 * y);
            diffPos_[d] = (diffPos_[d] + 1) % diffLen_[d];
            x = y;
        }
        std::array<double, 4> o{};
        double sum = 0.0;
        for (size_t i = 0; i < 4; ++i) {
            o[i] = fdn_[i][static_cast<size_t>(fdnPos_[i])];
            sum += o[i];
        }
        for (size_t i = 0; i < 4; ++i) {
            const double y = o[i] - 0.5 * sum;  // Householder mix
            damp_[i] = 0.7 * y + 0.3 * damp_[i];
            fdn_[i][static_cast<size_t>(fdnPos_[i])] = static_cast<float>(x + fb[i] * damp_[i]);
            if (++fdnPos_[i] >= fdnLen_[i]) fdnPos_[i] = 0;
        }
        // octave-up shifter fed by the reverb (two crossfaded taps sweeping a 50 ms window)
        const int sn = static_cast<int>(shift_.size());
        shift_[static_cast<size_t>(shiftPos_)] = static_cast<float>(0.25 * sum);
        shiftPhase_ += 1.0 / W;
        if (shiftPhase_ >= 1.0) shiftPhase_ -= 1.0;
        auto tap = [&](double ph) {
            const double d = (1.0 - ph) * W + 2.0;
            const double rp = shiftPos_ - d + sn;
            const int i0 = static_cast<int>(rp) % sn;
            const double fr = rp - std::floor(rp);
            const double w = std::sin(kPi * ph);
            return w * w * (shift_[static_cast<size_t>(i0)] * (1.0 - fr) + shift_[static_cast<size_t>((i0 + 1) % sn)] * fr);
        };
        const double ph2 = shiftPhase_ + 0.5 >= 1.0 ? shiftPhase_ - 0.5 : shiftPhase_ + 0.5;
        const double shifted = tap(shiftPhase_) + tap(ph2);
        shLow_ = (1.0 - shLp) * shifted + shLp * shLow_;      // high cut
        shDc_ = (1.0 - shHp) * shLow_ + shHp * shDc_;          // low cut
        shimmerFb_ = shLow_ - shDc_;
        shiftPos_ = (shiftPos_ + 1) % sn;

        const double wl = 0.5 * (o[0] + o[2]) + shim * shimmerFb_, wr = 0.5 * (o[1] + o[3]) + shim * shimmerFb_;
        const double outL = l * (1.0 - 0.5 * mix) + 1.2 * mix * wl;
        const double outR = r * (1.0 - 0.5 * mix) + 1.2 * mix * wr;
        left[s] += static_cast<float>(safety(outL * gain));
        right[s] += static_cast<float>(safety(outR * gain));
    }
}

int PadsEngine::activeVoices() const {
    int n = 0;
    for (const auto& v : voices_) n += v.amp.active() ? 1 : 0;
    return n;
}

} // namespace souq
