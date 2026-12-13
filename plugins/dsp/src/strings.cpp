#include "souq/strings.h"

#include <algorithm>
#include <cmath>

namespace souq {

using namespace synth;

namespace {
StringsParams preset(StringsModel m, Maqam q, int tonic, double tone, double body, double decay, double tremolo, double vibrato,
                     double width, double drive, double volumeDb) {
    StringsParams p;
    p.model = m;
    p.maqam = q;
    p.tonic = tonic;
    p.tone = tone;
    p.body = body;
    p.decay = decay;
    p.tremolo = tremolo;
    p.vibrato = vibrato;
    p.width = width;
    p.drive = drive;
    p.volumeDb = volumeDb;
    return p;
}

// 4-point Hermite interpolation in a circular buffer, `pos` samples behind the write index
inline double readFrac(const std::vector<float>& b, int w, double delay) {
    const int n = static_cast<int>(b.size());
    double rp = static_cast<double>(w) - delay;
    while (rp < 0.0) rp += n;
    const int i1 = static_cast<int>(rp);
    const double f = rp - i1;
    const auto at = [&](int i) { return static_cast<double>(b[static_cast<size_t>(((i % n) + n) % n)]); };
    const double xm1 = at(i1 - 1), x0 = at(i1), x1 = at(i1 + 1), x2 = at(i1 + 2);
    // reading "behind" w: the sample at rp is between i1 and i1+1
    const double c1 = 0.5 * (x1 - xm1), c2 = xm1 - 2.5 * x0 + 2.0 * x1 - 0.5 * x2, c3 = 0.5 * (x2 - xm1) + 1.5 * (x0 - x1);
    return ((c3 * f + c2) * f + c1) * f + x0;
}
} // namespace

// Presets: original sounds, named after a use, never after an artist.
const std::array<StringsPreset, 12> kStringsPresets{{
    {"Oud taqsim Rast", preset(StringsModel::oud, Maqam::rast, 0, 0.45, 0.6, 0.55, 0.0, 0.3, 0.4, 0.0, -6)},
    {"Oud Bayati nuit", preset(StringsModel::oud, Maqam::bayati, 2, 0.35, 0.7, 0.6, 0.0, 0.35, 0.35, 0.0, -6)},
    {"Oud trémolo chaabi", preset(StringsModel::oud, Maqam::saba, 2, 0.5, 0.55, 0.5, 0.45, 0.2, 0.45, 0.1, -7)},
    {"Oud Hijaz", preset(StringsModel::oud, Maqam::hijaz, 2, 0.5, 0.6, 0.5, 0.0, 0.3, 0.4, 0.0, -6)},
    {"Qanun Rast", preset(StringsModel::qanun, Maqam::rast, 0, 0.6, 0.45, 0.6, 0.0, 0.0, 0.5, 0.0, -7)},
    {"Qanun trémolo Saba", preset(StringsModel::qanun, Maqam::saba, 2, 0.55, 0.45, 0.55, 0.6, 0.0, 0.5, 0.0, -8)},
    {"Qanun Nahawand", preset(StringsModel::qanun, Maqam::nahawand, 9, 0.5, 0.5, 0.65, 0.0, 0.0, 0.45, 0.0, -7)},
    {"Saz Kurdi", preset(StringsModel::saz, Maqam::kurd, 9, 0.6, 0.45, 0.55, 0.0, 0.2, 0.5, 0.1, -7)},
    {"Saz trémolo Hijaz", preset(StringsModel::saz, Maqam::hijaz, 9, 0.6, 0.4, 0.5, 0.55, 0.15, 0.55, 0.15, -8)},
    {"Guitare raï", preset(StringsModel::guitar, Maqam::kurd, 4, 0.55, 0.5, 0.5, 0.0, 0.25, 0.3, 0.15, -6)},
    {"Guitare Hijaz flamenca", preset(StringsModel::guitar, Maqam::hijaz, 4, 0.65, 0.55, 0.45, 0.0, 0.15, 0.3, 0.05, -6)},
    {"Guitare nylon douce", preset(StringsModel::guitar, Maqam::equal, 0, 0.35, 0.6, 0.6, 0.0, 0.1, 0.25, 0.0, -6)},
}};

const StringsEngine::Model& StringsEngine::model(StringsModel m) {
    static const std::array<Model, 4> kModels{{
        // courses cents oct  smooth t60  rel   pluck exc     body Hz              Q                 gain
        {2, 3.0, 0.0, 0.42, 2.6, 0.25, 0.13, 3200.0, {95.0, 210.0, 420.0}, {2.0, 3.0, 3.0}, {0.5, 0.4, 0.25}},
        {3, 2.0, 0.0, 0.18, 4.0, 0.7, 0.08, 6500.0, {280.0, 750.0, 2400.0}, {2.0, 3.0, 3.0}, {0.3, 0.3, 0.2}},
        {2, 2.5, 0.5, 0.12, 3.0, 0.3, 0.10, 7000.0, {200.0, 500.0, 1900.0}, {3.0, 4.0, 3.0}, {0.3, 0.3, 0.2}},
        {1, 0.0, 0.0, 0.33, 3.0, 0.25, 0.20, 3600.0, {100.0, 205.0, 390.0}, {2.0, 3.0, 3.0}, {0.5, 0.35, 0.2}},
    }};
    return kModels[static_cast<size_t>(m) % kModels.size()];
}

void StringsEngine::prepare(double sr) {
    sr_ = sr;
    const size_t len = static_cast<size_t>(sr / 20.0) + 8;  // down to 20 Hz
    for (auto& v : voices_) {
        for (auto& s : v.s) s.buf.assign(len, 0.0f);
        v.exc.assign(len, 0.0f);
    }
    reset();
}

void StringsEngine::reset() {
    for (auto& v : voices_) {
        v.active = v.held = v.sustained = false;
        v.note = -1;
        for (auto& s : v.s) {
            std::fill(s.buf.begin(), s.buf.end(), 0.0f);
            s.prev = 0.0;
        }
        v.excLen = v.excPos = 0;
    }
    for (auto& f : bodyL_) f.reset();
    for (auto& f : bodyR_) f.reset();
    sustain_ = false;
}

void StringsEngine::set(const StringsParams& p) {
    if (p.model != p_.model) allNotesOff();
    p_ = p;
}

double StringsEngine::noise() {
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return static_cast<double>(rng_) / 2147483648.0 - 1.0;
}

StringsEngine::Voice* StringsEngine::freeVoice() {
    Voice* best = nullptr;
    for (auto& v : voices_)
        if (!v.active) return &v;
    // steal: a released voice first, then the oldest
    for (auto& v : voices_)
        if (!v.held && (best == nullptr || v.order < best->order)) best = &v;
    if (best == nullptr)
        for (auto& v : voices_)
            if (best == nullptr || v.order < best->order) best = &v;
    return best;
}

void StringsEngine::pluck(Voice& v, double vel, double brightness) {
    const auto& m = model(p_.model);
    const int len = std::clamp(static_cast<int>(sr_ / v.freq), 4, static_cast<int>(v.exc.size()) - 1);
    const double fc = std::min(sr_ * 0.45, m.excHz * (0.25 + p_.tone) * (0.6 + 0.4 * vel) * brightness);
    const double a = std::exp(-kTwoPi * fc / sr_);
    const int pos = std::max(1, static_cast<int>(m.pluckPos * len));
    double lp = 0.0;
    // filtered noise burst, then a comb at the plucking point (removes DC and shapes the harmonics)
    for (int i = 0; i < len; ++i) {
        lp = (1.0 - a) * noise() + a * lp;
        v.exc[static_cast<size_t>(i)] = static_cast<float>(lp);
    }
    for (int i = len - 1; i >= pos; --i) v.exc[static_cast<size_t>(i)] -= v.exc[static_cast<size_t>(i - pos)];
    double peak = 1e-9;
    for (int i = 0; i < len; ++i) peak = std::max(peak, std::fabs(static_cast<double>(v.exc[static_cast<size_t>(i)])));
    const double g = vel / peak;
    for (int i = 0; i < len; ++i) v.exc[static_cast<size_t>(i)] = static_cast<float>(v.exc[static_cast<size_t>(i)] * g);
    v.excLen = len;
    v.excPos = 0;
}

void StringsEngine::startVoice(Voice& v, int note, double vel) {
    const auto& m = model(p_.model);
    const bool same = v.active && v.note == note;  // a string plucked again keeps ringing into the new pluck
    if (!same) {
        for (auto& s : v.s) {
            std::fill(s.buf.begin(), s.buf.end(), 0.0f);
            s.prev = 0.0;
            s.w = 0;
        }
        v.env = 0.0;
        v.vibPhase = 0.0;
    }
    v.note = note;
    v.active = v.held = true;
    v.sustained = false;
    v.vel = vel;
    v.t = 0.0;
    v.order = ++counter_;
    v.tremPhase = 0.0;
    v.stroke = 0;
    v.strings = m.courses + (m.octaveLevel > 0.0 ? 1 : 0);
    v.strings = std::min(v.strings, kCourses);
    const double spread = 0.4 + 1.2 * p_.width;
    for (int i = 0; i < v.strings; ++i) {
        auto& s = v.s[static_cast<size_t>(i)];
        s.octave = 1.0;
        s.level = 1.0;
        if (m.courses == 1) s.cents = 0.0, s.pan = 0.0;
        else if (m.courses == 2) s.cents = (i == 0 ? -1.0 : 1.0) * m.cents * spread, s.pan = (i == 0 ? -0.5 : 0.5) * p_.width;
        else s.cents = (i - 1) * m.cents * spread, s.pan = (i - 1) * 0.6 * p_.width;
        if (m.octaveLevel > 0.0 && i == v.strings - 1) {
            s.octave = 2.0;
            s.level = m.octaveLevel;
            s.cents = 0.0;
            s.pan = 0.0;
        }
    }
    v.freq = maqamFrequency(p_.maqam, p_.tonic, note, bend_);
    pluck(v, vel, 1.0);
}

void StringsEngine::noteOn(int note, double vel) {
    for (auto& v : voices_)
        if (v.active && v.note == note) {
            startVoice(v, note, vel);
            return;
        }
    if (auto* v = freeVoice()) startVoice(*v, note, vel);
}

void StringsEngine::noteOff(int note) {
    for (auto& v : voices_)
        if (v.active && v.note == note && v.held) {
            v.held = false;
            v.sustained = sustain_;
        }
}

void StringsEngine::setSustain(bool down) {
    sustain_ = down;
    if (!down)
        for (auto& v : voices_) v.sustained = false;
}

void StringsEngine::allNotesOff() {
    for (auto& v : voices_) {
        v.held = false;
        v.sustained = false;
    }
}

void StringsEngine::render(float* left, float* right, int frames) {
    const auto& m = model(p_.model);
    const double dt = 1.0 / sr_;
    const double smooth = std::clamp(m.loopSmooth + 0.25 * (0.5 - p_.tone), 0.02, 0.5);
    const double ring = m.t60 * (0.35 + 1.3 * p_.decay);
    const double tremRate = 6.0 + 12.0 * p_.tremolo;
    const double gain = std::pow(10.0, p_.volumeDb / 20.0) * 1.6;
    // per block: each voice's pitch, each string's loop gain and pan
    for (auto& v : voices_) {
        if (!v.active) continue;
        v.root = maqamFrequency(p_.maqam, p_.tonic, v.note, bend_);
        const double t60 = (v.held || v.sustained) ? ring * std::pow(220.0 / v.root, 0.3) : m.releaseT60;
        for (int i = 0; i < v.strings; ++i) {
            auto& s = v.s[static_cast<size_t>(i)];
            s.ratio = s.octave * std::pow(2.0, s.cents / 1200.0);
            s.g = std::pow(10.0, -3.0 / (t60 * v.root * s.ratio));
            const double a = (s.pan + 1.0) * kPi / 4.0;
            s.gl = s.level * std::cos(a) * std::sqrt(2.0);
            s.gr = s.level * std::sin(a) * std::sqrt(2.0);
        }
    }
    for (int n = 0; n < frames; ++n) {
        double l = 0.0, r = 0.0;
        for (auto& v : voices_) {
            if (!v.active) continue;
            const bool ringing = v.held || v.sustained;
            // tremolo: the held note is struck again, down and up strokes alternating
            if (v.held && p_.tremolo > 0.001) {
                v.tremPhase += tremRate * dt;
                if (v.tremPhase >= 1.0) {
                    v.tremPhase -= 1.0;
                    v.stroke ^= 1;
                    pluck(v, v.vel * (v.stroke ? 0.65 : 0.8), v.stroke ? 0.7 : 1.0);
                }
            }
            const double vibDepth = (p_.vibrato * 25.0 + modWheel_ * 40.0) * std::clamp((v.t - 0.25) / 0.4, 0.0, 1.0);
            v.vibPhase += 5.5 * dt;
            if (v.vibPhase >= 1.0) v.vibPhase -= 1.0;
            const double base = vibDepth > 0.0 ? v.root * std::exp2(vibDepth * std::sin(kTwoPi * v.vibPhase) / 1200.0) : v.root;
            v.freq = base;
            const double exc = v.excPos < v.excLen ? static_cast<double>(v.exc[static_cast<size_t>(v.excPos++)]) : 0.0;
            double out = 0.0, ol = 0.0, orr = 0.0;
            for (int i = 0; i < v.strings; ++i) {
                auto& s = v.s[static_cast<size_t>(i)];
                const double delay = std::clamp(sr_ / (base * s.ratio) - smooth, 2.0, static_cast<double>(s.buf.size()) - 4.0);
                const double x = readFrac(s.buf, s.w, delay);
                const double lp = (1.0 - smooth) * x + smooth * s.prev;
                s.prev = x;
                const double y = s.g * lp + exc * s.level;
                s.buf[static_cast<size_t>(s.w)] = static_cast<float>(y);
                if (++s.w >= static_cast<int>(s.buf.size())) s.w = 0;
                ol += y * s.gl;
                orr += y * s.gr;
                out += std::fabs(y);
            }
            const double norm = 1.0 / std::max(1, v.strings);
            l += ol * norm;
            r += orr * norm;
            v.env = std::max(out * norm, v.env * 0.9995);
            v.t += dt;
            if (!ringing && v.excPos >= v.excLen && v.env < 1e-5) v.active = false;
        }
        l *= 0.35;
        r *= 0.35;
        // the instrument's body: a few resonances added to the strings
        double bl = 0.0, br = 0.0;
        for (size_t i = 0; i < 3; ++i) {
            bodyL_[i].process(l, m.bodyHz[i], m.bodyQ[i], sr_);
            bodyR_[i].process(r, m.bodyHz[i], m.bodyQ[i], sr_);
            bl += m.bodyGain[i] * bodyL_[i].band / m.bodyQ[i];
            br += m.bodyGain[i] * bodyR_[i].band / m.bodyQ[i];
        }
        l += 2.0 * p_.body * bl;
        r += 2.0 * p_.body * br;
        left[n] += static_cast<float>(softClip(l, p_.drive) * gain);
        right[n] += static_cast<float>(softClip(r, p_.drive) * gain);
    }
}

int StringsEngine::activeVoices() const {
    int n = 0;
    for (const auto& v : voices_) n += v.active ? 1 : 0;
    return n;
}

} // namespace souq
