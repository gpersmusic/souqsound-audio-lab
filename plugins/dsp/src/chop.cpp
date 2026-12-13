#include "souq/chop.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include "souq/beats.h"
#include "souq/fft.h"
#include "souq/keys.h"

namespace souq {

using namespace synth;

void ChopEngine::prepare(double sr) {
    sr_ = sr;
    reset();
}

void ChopEngine::reset() {
    for (auto& v : voices_) v = Voice{};
}

void ChopEngine::setSample(const float* left, const float* right, int frames, double sampleRate) {
    for (auto& v : voices_) v.active = false;
    sampleSr_ = sampleRate > 0 ? sampleRate : 48000.0;
    frames_ = std::max(0, frames);
    left_.assign(left, left + frames_);
    right_ = right != nullptr ? std::vector<float>(right, right + frames_) : left_;

    // pitch period of each hop, by autocorrelation (FFT), for the formant-keeping playback
    constexpr int W = 2048, N = 4096;
    const int minLag = std::max(2, static_cast<int>(sampleSr_ / 900.0)), maxLag = std::min(W / 2, static_cast<int>(sampleSr_ / 60.0));
    const int hops = frames_ / kHop + 1;
    periods_.assign(static_cast<size_t>(hops), 0.0f);
    Fft fft(N);
    std::vector<std::complex<double>> buf(N);
    for (int h = 0; h < hops; ++h) {
        const int c = h * kHop - W / 2;
        double energy = 0.0;
        for (int i = 0; i < N; ++i) {
            double x = 0.0;
            if (i < W && c + i >= 0 && c + i < frames_) {
                const double w = 0.5 - 0.5 * std::cos(kTwoPi * (i + 0.5) / W);
                x = 0.5 * (left_[static_cast<size_t>(c + i)] + right_[static_cast<size_t>(c + i)]) * w;
            }
            energy += x * x;
            buf[static_cast<size_t>(i)] = {x, 0.0};
        }
        if (energy < 1e-6) continue;
        fft.forward(buf);
        for (auto& z : buf) z = {std::norm(z), 0.0};
        fft.forward(buf);  // real and even: the forward transform gives the autocorrelation (times N)
        const double r0 = buf[0].real();
        double best = 0.0;
        std::vector<double> nacf(static_cast<size_t>(maxLag + 2), 0.0);
        for (int lag = minLag; lag <= maxLag + 1; ++lag) {
            nacf[static_cast<size_t>(lag)] = buf[static_cast<size_t>(lag)].real() / (r0 * (W - lag) / W);
            if (lag <= maxLag) best = std::max(best, nacf[static_cast<size_t>(lag)]);
        }
        if (best < 0.5) continue;
        // the shortest lag close to the best one (avoids octave errors)
        for (int lag = minLag + 1; lag <= maxLag; ++lag) {
            const double a = nacf[static_cast<size_t>(lag - 1)], b = nacf[static_cast<size_t>(lag)], d = nacf[static_cast<size_t>(lag + 1)];
            if (b >= 0.9 * best && b >= a && b >= d) {
                const double den = a - 2 * b + d;
                periods_[static_cast<size_t>(h)] = static_cast<float>(lag + (std::fabs(den) > 1e-12 ? 0.5 * (a - d) / den : 0.0));
                break;
            }
        }
    }
    slices_.clear();
    slices_.push_back(ChopSlice{0, frames_});
}

void ChopEngine::slice(ChopSlicing how, double sensitivity) {
    const auto old = slices_;
    std::vector<int> starts{0};
    if (frames_ <= 0) {
        slices_.clear();
        return;
    }
    if (how != ChopSlicing::onsets) {
        const int n = how == ChopSlicing::grid4 ? 4 : how == ChopSlicing::grid8 ? 8 : 16;
        for (int i = 1; i < n; ++i) starts.push_back(static_cast<int>(static_cast<long long>(frames_) * i / n));
    } else {
        // energy of the first difference (attacks are bright), in dB per hop
        const int hops = frames_ / kHop;
        std::vector<double> db(static_cast<size_t>(std::max(1, hops)), -120.0);
        for (int h = 0; h < hops; ++h) {
            double e = 0.0;
            for (int i = h * kHop + 1; i < std::min(frames_, (h + 1) * kHop); ++i) {
                const double x = 0.5 * (left_[static_cast<size_t>(i)] + right_[static_cast<size_t>(i)]);
                const double y = 0.5 * (left_[static_cast<size_t>(i - 1)] + right_[static_cast<size_t>(i - 1)]);
                e += (x - y) * (x - y);
            }
            db[static_cast<size_t>(h)] = 10.0 * std::log10(e / kHop + 1e-12);
        }
        const double rise = 12.0 - 9.0 * std::clamp(sensitivity, 0.0, 1.0);
        const int minGap = std::max(1, static_cast<int>(0.06 * sampleSr_ / kHop));
        struct On { int hop; double strength; };
        std::vector<On> on;
        for (int h = 2; h < hops; ++h) {
            const double d = db[static_cast<size_t>(h)] - std::min(db[static_cast<size_t>(h - 1)], db[static_cast<size_t>(h - 2)]);
            if (d < rise || db[static_cast<size_t>(h)] < -70.0) continue;
            if (!on.empty() && h - on.back().hop < minGap) {
                if (d > on.back().strength) on.back() = {h, d};
                continue;
            }
            on.push_back({h, d});
        }
        std::sort(on.begin(), on.end(), [](const On& a, const On& b) { return a.strength > b.strength; });
        if (static_cast<int>(on.size()) > kMaxSlices - 1) on.resize(kMaxSlices - 1);
        for (const auto& o : on) {
            // refine inside the hop before and the hop of the onset: where the attack starts rising
            const int a = std::max(1, (o.hop - 1) * kHop), b = std::min(frames_ - 1, (o.hop + 1) * kHop);
            std::vector<double> e(static_cast<size_t>(std::max(0, b - a)), 0.0);
            double run = 0.0, top = 0.0;
            for (int i = a; i < b; ++i) {
                const double x = 0.5 * (left_[static_cast<size_t>(i)] + right_[static_cast<size_t>(i)]);
                const double y = 0.5 * (left_[static_cast<size_t>(i - 1)] + right_[static_cast<size_t>(i - 1)]);
                run = 0.97 * run + 0.03 * (x - y) * (x - y);
                e[static_cast<size_t>(i - a)] = run;
                top = std::max(top, run);
            }
            int s = a;
            for (int i = a; i < b; ++i)
                if (e[static_cast<size_t>(i - a)] > 0.1 * top) {
                    s = std::max(0, i - 48);
                    break;
                }
            if (s > static_cast<int>(0.03 * sampleSr_)) starts.push_back(s);
        }
        std::sort(starts.begin(), starts.end());
    }
    slices_.clear();
    for (size_t i = 0; i < starts.size(); ++i) {
        ChopSlice s = i < old.size() ? old[i] : ChopSlice{};  // a slice keeps its settings by index
        s.start = starts[i];
        s.end = i + 1 < starts.size() ? starts[i + 1] : frames_;
        slices_.push_back(s);
    }
}

void ChopEngine::setSlice(int i, const ChopSlice& s) {
    if (i < 0 || i >= sliceCount()) return;
    auto& d = slices_[static_cast<size_t>(i)];
    d.reverse = s.reverse;
    d.semitones = std::clamp(s.semitones, -24.0, 24.0);
    d.stretch = std::clamp(s.stretch, 0.5, 2.0);
    d.filter = std::clamp(s.filter, -1.0, 1.0);
    d.gainDb = std::clamp(s.gainDb, -24.0, 12.0);
}

void ChopEngine::setSliceStart(int i, int start) {
    if (i <= 0 || i >= sliceCount()) return;
    const int lo = slices_[static_cast<size_t>(i - 1)].start + 64, hi = slices_[static_cast<size_t>(i)].end - 64;
    if (lo >= hi) return;
    start = std::clamp(start, lo, hi);
    slices_[static_cast<size_t>(i)].start = start;
    slices_[static_cast<size_t>(i - 1)].end = start;
}

bool ChopEngine::setSlices(const std::vector<ChopSlice>& in) {
    if (in.empty() || static_cast<int>(in.size()) > kMaxSlices || in.front().start != 0) return false;
    for (size_t i = 1; i < in.size(); ++i)
        if (in[i].start <= in[i - 1].start || in[i].start >= frames_) return false;
    slices_ = in;
    for (size_t i = 0; i < slices_.size(); ++i) {
        slices_[i].end = i + 1 < slices_.size() ? slices_[i + 1].start : frames_;
        setSlice(static_cast<int>(i), slices_[i]);
    }
    return true;
}

void ChopEngine::set(const ChopParams& p) {
    if (p.mode != p_.mode) allNotesOff();
    p_ = p;
}

double ChopEngine::periodAt(double pos) const {
    const int h = std::clamp(static_cast<int>(pos / kHop + 0.5), 0, static_cast<int>(periods_.size()) - 1);
    const double p = periods_.empty() ? 0.0 : periods_[static_cast<size_t>(h)];
    return p > 0.0 ? p : 0.006 * sampleSr_;  // unvoiced: short grains
}

double ChopEngine::read(const std::vector<float>& ch, double pos) const {
    if (pos < 0.0 || pos >= frames_ - 1) return 0.0;
    const int i = static_cast<int>(pos);
    const double f = pos - i;
    const auto at = [&](int k) { return k < 0 || k >= frames_ ? 0.0 : static_cast<double>(ch[static_cast<size_t>(k)]); };
    const double xm1 = at(i - 1), x0 = at(i), x1 = at(i + 1), x2 = at(i + 2);
    const double c1 = 0.5 * (x1 - xm1), c2 = xm1 - 2.5 * x0 + 2.0 * x1 - 0.5 * x2, c3 = 0.5 * (x2 - xm1) + 1.5 * (x0 - x1);
    return ((c3 * f + c2) * f + c1) * f + x0;
}

void ChopEngine::startVoice(Voice& v, int note, int slice, double ratio, double vel) {
    const ChopSlice whole{0, frames_};
    const ChopSlice& s = slice >= 0 ? slices_[static_cast<size_t>(slice)] : whole;
    v = Voice{};
    v.active = v.held = true;
    v.note = note;
    v.slice = slice;
    v.order = ++counter_;
    v.vel = vel;
    v.ratio = ratio * std::pow(2.0, s.semitones / 12.0);
    v.dir = s.reverse ? -1 : 1;
    v.start = s.start;
    v.end = s.end;
    v.pos = s.reverse ? s.end - 1 : s.start;
    v.gain = vel * std::pow(10.0, s.gainDb / 20.0);
}

void ChopEngine::noteOn(int note, double vel) {
    if (frames_ <= 0 || slices_.empty()) return;
    int slice = -1;
    double ratio = 1.0;
    if (p_.mode == ChopMode::pads) {
        slice = note - 36;
        if (slice < 0 || slice >= sliceCount()) return;
    } else {
        slice = p_.keysSlice >= 0 && p_.keysSlice < sliceCount() ? p_.keysSlice : -1;
        ratio = maqamFrequency(p_.maqam, p_.tonic, note, 0.0) / (440.0 * std::pow(2.0, (60 - 69) / 12.0));
    }
    // the same key again: the sounding one fades out fast (choke)
    for (auto& v : voices_)
        if (v.active && v.note == note) {
            v.held = true;  // a held voice in release fades in 5 ms
            v.releasing = true;
            v.note = -1;
        }
    Voice* best = nullptr;
    for (auto& v : voices_)
        if (!v.active) { best = &v; break; }
    if (best == nullptr)
        for (auto& v : voices_)
            if (best == nullptr || v.order < best->order) best = &v;
    startVoice(*best, note, slice, ratio, vel);
}

void ChopEngine::noteOff(int note) {
    const bool gate = p_.mode == ChopMode::keys || p_.gate;
    for (auto& v : voices_)
        if (v.active && v.note == note && v.held) {
            v.held = false;
            if (gate) v.releasing = true;
        }
}

void ChopEngine::allNotesOff() {
    for (auto& v : voices_)
        if (v.active) {
            v.held = false;
            v.releasing = true;
        }
}

void ChopEngine::renderVoice(Voice& v, double& outL, double& outR) {
    const double step = sampleSr_ / sr_;
    const double bendRatio = std::pow(2.0, bend_ / 12.0);
    const double ratio = v.ratio * bendRatio;
    const ChopSlice whole{0, frames_};
    const ChopSlice& s = v.slice >= 0 && v.slice < sliceCount() ? slices_[static_cast<size_t>(v.slice)] : whole;
    const bool inside = v.dir > 0 ? v.pos < v.end : v.pos >= v.start;
    double l = 0.0, r = 0.0;
    bool sounding = false;
    if (!p_.formant) {
        if (inside) {
            l = read(left_, v.pos);
            r = read(right_, v.pos);
            v.pos += v.dir * ratio * step;
            sounding = true;
        }
    } else {
        if (inside && v.nextGrain <= 0.0) {
            const double P = periodAt(v.pos);
            // grains sit a whole number of periods apart in the sound (same phase of the
            // waveform), so the new pitch comes from how often they are laid down
            double c = v.pos;
            if (v.lastCenter >= 0.0) c = v.lastCenter + P * std::round((v.pos - v.lastCenter) / P);
            v.lastCenter = c;
            for (auto& g : v.grains)
                if (!g.on) {
                    g = Grain{true, c, 0.0, 2.0 * P};
                    break;
                }
            v.nextGrain += P / step / ratio;
        }
        v.nextGrain -= 1.0;
        for (auto& g : v.grains) {
            if (!g.on) continue;
            const double w = 0.5 - 0.5 * std::cos(kTwoPi * g.k / g.len);
            const double at = v.dir > 0 ? g.center - 0.5 * g.len + g.k : g.center + 0.5 * g.len - g.k;
            if (at >= v.start && at < v.end - 1) {  // grains never reach outside their slice
                l += w * read(left_, at);
                r += w * read(right_, at);
            }
            g.k += step;
            if (g.k >= g.len) g.on = false;
            sounding = true;
        }
        l /= ratio;
        r /= ratio;
        if (inside) v.pos += v.dir * step / std::clamp(s.stretch, 0.5, 2.0);
    }
    // short fades at the slice's edges, so cuts never click
    const double dist = v.dir > 0 ? v.end - v.pos : v.pos - v.start;
    const double edge = std::clamp(dist / (0.004 * sampleSr_), 0.0, 1.0);
    // envelope
    const double att = std::max(0.001, p_.attack * 0.2);
    if (v.releasing) {
        const double rel = v.held ? 0.005 : 0.005 + 2.0 * p_.release * p_.release;
        v.env *= std::exp(-6.9 / (rel * sr_));
        if (v.env < 1e-4) v.active = false;
    } else {
        v.env = std::min(1.0, v.env + 1.0 / (att * sr_));
    }
    if (!sounding && !inside) v.active = false;
    double gl = l * v.env * edge * v.gain, gr = r * v.env * edge * v.gain;
    if (s.filter < -0.01) {
        const double fc = 20000.0 * std::pow(10.0, 2.3 * s.filter);
        v.fl.process(gl, fc, 0.707, sr_);
        v.fr.process(gr, fc, 0.707, sr_);
        gl = v.fl.low;
        gr = v.fr.low;
    } else if (s.filter > 0.01) {
        const double fc = 20.0 * std::pow(10.0, 2.5 * s.filter);
        v.fl.process(gl, fc, 0.707, sr_);
        v.fr.process(gr, fc, 0.707, sr_);
        gl = v.fl.high;
        gr = v.fr.high;
    }
    outL += gl;
    outR += gr;
}

void ChopEngine::render(float* left, float* right, int frames) {
    if (frames_ <= 0) return;
    const double gain = std::pow(10.0, p_.volumeDb / 20.0);
    for (int n = 0; n < frames; ++n) {
        double l = 0.0, r = 0.0;
        for (auto& v : voices_)
            if (v.active) renderVoice(v, l, r);
        left[n] += static_cast<float>(l * gain);
        right[n] += static_cast<float>(r * gain);
    }
}

int ChopEngine::activeVoices() const {
    int n = 0;
    for (const auto& v : voices_) n += v.active ? 1 : 0;
    return n;
}

int ChopEngine::playhead() const {
    const Voice* last = nullptr;
    for (const auto& v : voices_)
        if (v.active && (last == nullptr || v.order > last->order)) last = &v;
    return last != nullptr ? static_cast<int>(last->pos) : -1;
}

void chopDemoSound(double sr, std::vector<float>& left, std::vector<float>& right) {
    const double bpm = 96.0, seconds = 8 * 60.0 / bpm;  // two bars
    const int total = static_cast<int>(seconds * sr);
    left.assign(static_cast<size_t>(total), 0.0f);
    right.assign(static_cast<size_t>(total), 0.0f);
    BeatsEngine beats;
    beats.prepare(sr);
    auto bp = kBeatsPresets[5].p;  // raï groove
    bp.humanize = 0.0;
    beats.set(bp);
    KeysEngine keys;
    keys.prepare(sr);
    keys.set(kKeysPresets[6].p);  // oriental lead, Bayati on D
    // a short phrase on the beats: D E-half-flat F G A G F E-half-flat
    const int notes[] = {62, 64, 65, 67, 69, 67, 65, 64};
    const double beat = 60.0 / bpm;
    for (int pos = 0, block = 64; pos < total; pos += block) {
        const int len = std::min(block, total - pos);
        for (int k = 0; k < 8; ++k) {
            const int on = static_cast<int>(k * beat * sr), off = static_cast<int>((k + 0.8) * beat * sr);
            if (on >= pos && on < pos + len) keys.noteOn(notes[k], 0.8);
            if (off >= pos && off < pos + len) keys.noteOff(notes[k]);
        }
        beats.setClock(true, pos / sr * bpm / 60.0, bpm);
        beats.render(left.data() + pos, right.data() + pos, len);
        keys.render(left.data() + pos, right.data() + pos, len);
    }
}

} // namespace souq
