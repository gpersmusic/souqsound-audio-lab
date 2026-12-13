// Test tool: runs the C++ DSP on a raw file of interleaved float64 samples so
// the Python test suite can compare it with packages/dsp.
//   souq_dsp_cli measure <in.f64> <sr> <channels>          -> JSON on stdout
//   souq_dsp_cli peaking <in> <out> <sr> <ch> <f> <gain> <q>
//   souq_dsp_cli shelf <low|high> <in> <out> <sr> <ch> <f> <gain>
//   souq_dsp_cli pass <low|high> <in> <out> <sr> <ch> <f> <order>
//   souq_dsp_cli limiter <in> <out> <sr> <ch> <ceiling_dbtp> <release_ms> <lookahead_ms>
//     (output is aligned: the latency is removed, zeros are fed after the end)
//   souq_dsp_cli doctor <in> <sr> <ch>                    -> Mix Doctor measurements + diagnosis (JSON)
//   souq_dsp_cli room <apo.txt> <in> <out> <sr> <ch> <amount>  -> applies a Room correction file
//   souq_dsp_cli voicelearn <in> <sr>                     -> what Vocal Styles' Learn hears (mono file)
//   souq_dsp_cli pitch <in> <sr>                          -> median detected pitch (mono file)
//   souq_dsp_cli vocal <in> <out> <sr> <ch> <style> <key> <scale> <tune> <doubles> <delay> <space> <warmth> <deess> <mix>
//     (stereo output; latency on stderr)
//   souq_dsp_cli keys <out> <sr> <model> <maqam> <tonic> <notes,comma> <held_s> <total_s> [<tone> <vibrato>]
//     (stereo; JSON with the voices still sounding at the end)
//   souq_dsp_cli keysseq <out> <sr> <preset> <total_s> <start:note:len,...>  -> a phrase with a preset (stereo)
//   souq_dsp_cli strings <out> <sr> <model> <maqam> <tonic> <notes,comma> <held_s> <total_s> [<tone> <tremolo>]
//   souq_dsp_cli stringsseq <out> <sr> <preset> <total_s> <start:note:len,...>
//   souq_dsp_cli chop <in.f64> <in_sr> <ch> <out> <sr> <mode> <formant> <slicing> <sensitivity> <total_s> <start:note:len,...>
//        [<slice> <reverse> <semitones> <stretch> <filter> [<maqam> <tonic>]]   (stereo; JSON with the slice starts)
//   souq_dsp_cli chopdemo <out> <sr>                      -> the sampler's built-in sound (stereo)
//   souq_dsp_cli synth <out> <sr> <preset> <notes,comma> <held_s> <total_s> [name=value ...]
//     (overrides: shape1 shape2 semis2 mix2 detune unison sub noise cutoff resonance filterEnv
//      attack decay sustain release glide mono maqam tonic colour motion space energy volume)
//   souq_dsp_cli synthseq <out> <sr> <preset> <total_s> <start:note:len,...>
//   souq_dsp_cli pads <out> <sr> <preset> <notes,comma> <held_s> <total_s> [name=value ...]
//     (overrides: texture mood motion density size spray shimmer reverb attack release maqam tonic volume)
//   souq_dsp_cli padsseq <out> <sr> <preset> <total_s> <start:note:len,...>
//   souq_dsp_cli beats <out> <sr> <preset> <bpm> <seconds> [<groove> <swing> <humanize>]
//     (the preset's groove playing from bar 1; stereo; JSON with the step count fired)
//   souq_dsp_cli beatseq <out> <sr> <preset> <seconds> <time:note:velocity,...> [<maqam> <tonic> <tune> <decay>]
//     (hits as MIDI notes, transport stopped; stereo; JSON with the voices still sounding)
//   souq_dsp_cli maqam <maqam> <tonic> <note>             -> cents offset and frequency
//   souq_dsp_cli compressor <in> <out> <sr> <ch> <thr> <ratio> <att> <rel> <knee> <makeup> <mix>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "souq/biquad.h"
#include "souq/compressor.h"
#include "souq/limiter.h"
#include "souq/loudness.h"
#include "souq/master_chain.h"
#include "souq/mix_analysis.h"
#include "souq/correction_chain.h"
#include "souq/room_correction.h"
#include "souq/vocal.h"
#include "souq/beats.h"
#include "souq/chop.h"
#include "souq/keys.h"
#include "souq/strings.h"
#include "souq/synth_engine.h"
#include "souq/maqam.h"
#include "souq/pads.h"
#include <algorithm>
#include <sstream>
#include "souq/stereo.h"
#include "souq/truepeak.h"

using namespace souq;

static std::vector<double> readRaw(const char* path) {
    std::ifstream f(path, std::ios::binary);
    f.seekg(0, std::ios::end);
    const auto bytes = static_cast<size_t>(f.tellg());
    f.seekg(0);
    std::vector<double> v(bytes / sizeof(double));
    f.read(reinterpret_cast<char*>(v.data()), static_cast<std::streamsize>(v.size() * sizeof(double)));
    return v;
}

static void writeRaw(const char* path, const std::vector<double>& v) {
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(v.data()), static_cast<std::streamsize>(v.size() * sizeof(double)));
}

static std::string num(std::optional<double> v) {
    if (!v || !std::isfinite(*v)) return "null";
    char b[64];
    std::snprintf(b, sizeof b, "%.6f", *v);
    return b;
}

static void filterAll(std::vector<double>& x, int ch, const std::vector<BiquadCoefs>& sections) {
    std::vector<Cascade> f(ch);
    for (auto& c : f) c.setSections(sections);
    const size_t frames = x.size() / ch;
    for (size_t i = 0; i < frames; ++i)
        for (int c = 0; c < ch; ++c) x[i * ch + c] = f[c].process(x[i * ch + c]);
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const std::string cmd = argv[1];
    try {
        if (cmd == "measure") {
            auto x = readRaw(argv[2]);
            const double sr = std::atof(argv[3]);
            const int ch = std::atoi(argv[4]);
            const int frames = static_cast<int>(x.size() / ch);
            LoudnessMeter lm;
            lm.prepare(sr, ch);
            TruePeakMeter tp;
            tp.prepare(sr, ch);
            // feed in odd-sized blocks like a host would
            for (int start = 0; start < frames; start += 517) {
                const int n = std::min(517, frames - start);
                lm.processInterleaved(x.data() + static_cast<long long>(start) * ch, n);
                tp.processInterleaved(x.data() + static_cast<long long>(start) * ch, n);
            }
            std::cout << "{\"integrated_lufs\":" << num(lm.integratedLufs())
                      << ",\"loudness_range_lu\":" << num(lm.loudnessRangeLu())
                      << ",\"max_momentary_lufs\":" << num(lm.maxMomentaryLufs())
                      << ",\"max_short_term_lufs\":" << num(lm.maxShortTermLufs())
                      << ",\"true_peak_dbtp\":" << num(tp.peakDbtp()) << "}\n";
            return 0;
        }
        if (cmd == "peaking" || cmd == "shelf" || cmd == "pass") {
            const int o = cmd == "peaking" ? 0 : 1;
            auto x = readRaw(argv[2 + o]);
            const double sr = std::atof(argv[4 + o]);
            const int ch = std::atoi(argv[5 + o]);
            const double f = std::atof(argv[6 + o]);
            std::vector<BiquadCoefs> s;
            if (cmd == "peaking") s = {peaking(f, std::atof(argv[7]), std::atof(argv[8]), sr)};
            else if (cmd == "shelf")
                s = {std::strcmp(argv[2], "low") == 0 ? lowShelf(f, std::atof(argv[8]), sr)
                                                       : highShelf(f, std::atof(argv[8]), sr)};
            else
                s = butterworth(std::strcmp(argv[2], "low") == 0 ? PassKind::lowpass : PassKind::highpass, f,
                                std::atoi(argv[8]), sr);
            filterAll(x, ch, s);
            writeRaw(argv[3 + o], x);
            return 0;
        }
        if (cmd == "keys") {
            const double sr = std::atof(argv[3]);
            KeysParams kp;
            kp.model = static_cast<KeysModel>(std::atoi(argv[4]));
            kp.maqam = static_cast<Maqam>(std::atoi(argv[5]));
            kp.tonic = std::atoi(argv[6]);
            kp.vibrato = 0.0;
            kp.motion = 0.0;
            kp.drive = 0.0;
            if (argc > 10) kp.tone = std::atof(argv[10]);
            if (argc > 11) kp.vibrato = std::atof(argv[11]);
            KeysEngine e;
            e.prepare(sr);
            e.set(kp);
            std::vector<int> notes;
            std::stringstream ss(argv[7]);
            for (std::string t; std::getline(ss, t, ',');) notes.push_back(std::atoi(t.c_str()));
            const int held = static_cast<int>(std::atof(argv[8]) * sr), total = static_cast<int>(std::atof(argv[9]) * sr);
            std::vector<float> l(static_cast<size_t>(total), 0.0f), r(static_cast<size_t>(total), 0.0f);
            for (int n : notes) e.noteOn(n, 0.8);
            int pos = 0;
            while (pos < total) {
                if (pos == held) for (int n : notes) e.noteOff(n);
                const int end = pos < held ? std::min(held, total) : total;
                const int len = std::min(256, end - pos);
                e.render(l.data() + pos, r.data() + pos, len);
                pos += len;
            }
            std::vector<double> y(static_cast<size_t>(total) * 2);
            for (size_t i = 0; i < static_cast<size_t>(total); ++i) { y[2 * i] = l[i]; y[2 * i + 1] = r[i]; }
            writeRaw(argv[2], y);
            std::cout << "{\"active\":" << e.activeVoices() << "}\n";
            return 0;
        }
        if (cmd == "keysseq") {
            const double sr = std::atof(argv[3]);
            const auto& pr = kKeysPresets[static_cast<size_t>(std::clamp(std::atoi(argv[4]), 0, static_cast<int>(kKeysPresets.size()) - 1))];
            const int total = static_cast<int>(std::atof(argv[5]) * sr);
            struct Ev { int at; int note; bool on; };
            std::vector<Ev> ev;
            std::stringstream ss(argv[6]);
            for (std::string t; std::getline(ss, t, ',');) {
                double a = 0, len = 0;
                int note = 0;
                if (std::sscanf(t.c_str(), "%lf:%d:%lf", &a, &note, &len) == 3) {
                    ev.push_back({static_cast<int>(a * sr), note, true});
                    ev.push_back({static_cast<int>((a + len) * sr), note, false});
                }
            }
            std::sort(ev.begin(), ev.end(), [](const Ev& x, const Ev& y) { return x.at < y.at || (x.at == y.at && !x.on && y.on); });
            KeysEngine e;
            e.prepare(sr);
            e.set(pr.p);
            std::vector<float> l(static_cast<size_t>(total), 0.0f), r(static_cast<size_t>(total), 0.0f);
            int pos = 0;
            size_t k = 0;
            while (pos < total) {
                while (k < ev.size() && ev[k].at <= pos) {
                    if (ev[k].on) e.noteOn(ev[k].note, 0.8); else e.noteOff(ev[k].note);
                    ++k;
                }
                int end = total;
                if (k < ev.size()) end = std::min(end, std::max(pos + 1, ev[k].at));
                const int len = std::min(256, end - pos);
                e.render(l.data() + pos, r.data() + pos, len);
                pos += len;
            }
            std::vector<double> y(static_cast<size_t>(total) * 2);
            for (size_t i = 0; i < static_cast<size_t>(total); ++i) { y[2 * i] = l[i]; y[2 * i + 1] = r[i]; }
            writeRaw(argv[2], y);
            return 0;
        }
        if (cmd == "strings") {
            const double sr = std::atof(argv[3]);
            StringsParams kp;
            kp.model = static_cast<StringsModel>(std::atoi(argv[4]));
            kp.maqam = static_cast<Maqam>(std::atoi(argv[5]));
            kp.tonic = std::atoi(argv[6]);
            kp.vibrato = 0.0;
            kp.drive = 0.0;
            if (argc > 10) kp.tone = std::atof(argv[10]);
            if (argc > 11) kp.tremolo = std::atof(argv[11]);
            StringsEngine e;
            e.prepare(sr);
            e.set(kp);
            std::vector<int> notes;
            std::stringstream ss(argv[7]);
            for (std::string t; std::getline(ss, t, ',');) notes.push_back(std::atoi(t.c_str()));
            const int held = static_cast<int>(std::atof(argv[8]) * sr), total = static_cast<int>(std::atof(argv[9]) * sr);
            std::vector<float> l(static_cast<size_t>(total), 0.0f), r(static_cast<size_t>(total), 0.0f);
            for (int n : notes) e.noteOn(n, 0.8);
            int pos = 0;
            while (pos < total) {
                if (pos == held) for (int n : notes) e.noteOff(n);
                const int end = pos < held ? std::min(held, total) : total;
                const int len = std::min(256, end - pos);
                e.render(l.data() + pos, r.data() + pos, len);
                pos += len;
            }
            std::vector<double> y(static_cast<size_t>(total) * 2);
            for (size_t i = 0; i < static_cast<size_t>(total); ++i) { y[2 * i] = l[i]; y[2 * i + 1] = r[i]; }
            writeRaw(argv[2], y);
            std::cout << "{\"active\":" << e.activeVoices() << "}\n";
            return 0;
        }
        if (cmd == "stringsseq") {
            const double sr = std::atof(argv[3]);
            const auto& pr = kStringsPresets[static_cast<size_t>(std::clamp(std::atoi(argv[4]), 0, static_cast<int>(kStringsPresets.size()) - 1))];
            const int total = static_cast<int>(std::atof(argv[5]) * sr);
            struct Ev { int at; int note; bool on; };
            std::vector<Ev> ev;
            std::stringstream ss(argv[6]);
            for (std::string t; std::getline(ss, t, ',');) {
                double a = 0, len = 0;
                int note = 0;
                if (std::sscanf(t.c_str(), "%lf:%d:%lf", &a, &note, &len) == 3) {
                    ev.push_back({static_cast<int>(a * sr), note, true});
                    ev.push_back({static_cast<int>((a + len) * sr), note, false});
                }
            }
            std::sort(ev.begin(), ev.end(), [](const Ev& x, const Ev& y) { return x.at < y.at || (x.at == y.at && !x.on && y.on); });
            StringsEngine e;
            e.prepare(sr);
            e.set(pr.p);
            std::vector<float> l(static_cast<size_t>(total), 0.0f), r(static_cast<size_t>(total), 0.0f);
            int pos = 0;
            size_t k = 0;
            while (pos < total) {
                while (k < ev.size() && ev[k].at <= pos) {
                    if (ev[k].on) e.noteOn(ev[k].note, 0.8); else e.noteOff(ev[k].note);
                    ++k;
                }
                int end = total;
                if (k < ev.size()) end = std::min(end, std::max(pos + 1, ev[k].at));
                const int len = std::min(256, end - pos);
                e.render(l.data() + pos, r.data() + pos, len);
                pos += len;
            }
            std::vector<double> y(static_cast<size_t>(total) * 2);
            for (size_t i = 0; i < static_cast<size_t>(total); ++i) { y[2 * i] = l[i]; y[2 * i + 1] = r[i]; }
            writeRaw(argv[2], y);
            return 0;
        }
        if (cmd == "beats" || cmd == "beatseq") {
            const double sr = std::atof(argv[3]);
            BeatsParams bp = kBeatsPresets[static_cast<size_t>(std::clamp(std::atoi(argv[4]), 0, static_cast<int>(kBeatsPresets.size()) - 1))].p;
            const bool seq = cmd == "beats";
            const double bpm = seq ? std::atof(argv[5]) : 120.0;
            const int total = static_cast<int>(std::atof(argv[seq ? 6 : 5]) * sr);
            struct Ev { int at; int note; double vel; };
            std::vector<Ev> ev;
            if (seq) {
                bp.humanize = 0.0;
                if (argc > 7) bp.groove = static_cast<Groove>(std::atoi(argv[7]));
                if (argc > 8) bp.swing = std::atof(argv[8]);
                if (argc > 9) bp.humanize = std::atof(argv[9]);
            } else {
                std::stringstream ss(argv[6]);
                for (std::string t; std::getline(ss, t, ',');) {
                    double a = 0, v = 0;
                    int note = 0;
                    if (std::sscanf(t.c_str(), "%lf:%d:%lf", &a, &note, &v) == 3) ev.push_back({static_cast<int>(a * sr), note, v});
                }
                std::sort(ev.begin(), ev.end(), [](const Ev& x, const Ev& y) { return x.at < y.at; });
                if (argc > 7) bp.maqam = static_cast<Maqam>(std::atoi(argv[7]));
                if (argc > 8) bp.tonic = std::atoi(argv[8]);
                if (argc > 9) bp.tune = std::atof(argv[9]);
                if (argc > 10) bp.decay = std::atof(argv[10]);
            }
            BeatsEngine e;
            e.prepare(sr);
            e.set(bp);
            std::vector<float> l(static_cast<size_t>(total), 0.0f), r(static_cast<size_t>(total), 0.0f);
            int pos = 0, steps = 0, lastStep = -1;
            size_t k = 0;
            while (pos < total) {
                while (k < ev.size() && ev[k].at <= pos) {
                    e.noteOn(ev[k].note, ev[k].vel);
                    ++k;
                }
                int end = total;
                if (k < ev.size()) end = std::min(end, std::max(pos + 1, ev[k].at));
                const int len = std::min(seq ? 64 : 256, end - pos);
                if (seq) e.setClock(true, pos / sr * bpm / 60.0, bpm);
                e.render(l.data() + pos, r.data() + pos, len);
                if (e.currentStep() != lastStep) { lastStep = e.currentStep(); ++steps; }
                pos += len;
            }
            std::vector<double> y(static_cast<size_t>(total) * 2);
            for (size_t i = 0; i < static_cast<size_t>(total); ++i) { y[2 * i] = l[i]; y[2 * i + 1] = r[i]; }
            writeRaw(argv[2], y);
            std::cout << "{\"active\":" << e.activeVoices() << ",\"steps\":" << steps << "}\n";
            return 0;
        }
        if (cmd == "chopdemo") {
            const double sr = std::atof(argv[3]);
            std::vector<float> l, r;
            chopDemoSound(sr, l, r);
            std::vector<double> y(l.size() * 2);
            for (size_t i = 0; i < l.size(); ++i) { y[2 * i] = l[i]; y[2 * i + 1] = r[i]; }
            writeRaw(argv[2], y);
            return 0;
        }
        if (cmd == "chop") {
            const auto x = readRaw(argv[2]);
            const double inSr = std::atof(argv[3]);
            const int ch = std::atoi(argv[4]);
            const double sr = std::atof(argv[6]);
            const size_t frames = x.size() / static_cast<size_t>(ch);
            std::vector<float> l(frames), r(frames);
            for (size_t i = 0; i < frames; ++i) {
                l[i] = static_cast<float>(x[i * ch]);
                r[i] = static_cast<float>(x[i * ch + (ch > 1 ? 1 : 0)]);
            }
            ChopEngine e;
            e.prepare(sr);
            e.setSample(l.data(), r.data(), static_cast<int>(frames), inSr);
            e.slice(static_cast<ChopSlicing>(std::atoi(argv[9])), std::atof(argv[10]));
            ChopParams cp;
            cp.mode = static_cast<ChopMode>(std::atoi(argv[7]));
            cp.formant = std::atoi(argv[8]) != 0;
            cp.volumeDb = 0.0;
            cp.release = 0.1;
            if (argc > 19) {
                cp.maqam = static_cast<Maqam>(std::atoi(argv[18]));
                cp.tonic = std::atoi(argv[19]);
            }
            e.set(cp);
            if (argc > 17) {
                const int k = std::atoi(argv[13]);
                if (k >= 0 && k < e.sliceCount()) {
                    ChopSlice sl = e.sliceAt(k);
                    sl.reverse = std::atoi(argv[14]) != 0;
                    sl.semitones = std::atof(argv[15]);
                    sl.stretch = std::atof(argv[16]);
                    sl.filter = std::atof(argv[17]);
                    e.setSlice(k, sl);
                }
            }
            const int total = static_cast<int>(std::atof(argv[11]) * sr);
            struct Ev { int at; int note; bool on; };
            std::vector<Ev> ev;
            std::stringstream ss(argv[12]);
            for (std::string t; std::getline(ss, t, ',');) {
                double a = 0, len = 0;
                int note = 0;
                if (std::sscanf(t.c_str(), "%lf:%d:%lf", &a, &note, &len) == 3) {
                    ev.push_back({static_cast<int>(a * sr), note, true});
                    ev.push_back({static_cast<int>((a + len) * sr), note, false});
                }
            }
            std::sort(ev.begin(), ev.end(), [](const Ev& p, const Ev& q) { return p.at < q.at || (p.at == q.at && !p.on && q.on); });
            std::vector<float> ol(static_cast<size_t>(total), 0.0f), orr(static_cast<size_t>(total), 0.0f);
            int pos = 0;
            size_t k = 0;
            while (pos < total) {
                while (k < ev.size() && ev[k].at <= pos) {
                    if (ev[k].on) e.noteOn(ev[k].note, 1.0); else e.noteOff(ev[k].note);
                    ++k;
                }
                int end = total;
                if (k < ev.size()) end = std::min(end, std::max(pos + 1, ev[k].at));
                const int len = std::min(256, end - pos);
                e.render(ol.data() + pos, orr.data() + pos, len);
                pos += len;
            }
            std::vector<double> y(static_cast<size_t>(total) * 2);
            for (size_t i = 0; i < static_cast<size_t>(total); ++i) { y[2 * i] = ol[i]; y[2 * i + 1] = orr[i]; }
            writeRaw(argv[5], y);
            std::cout << "{\"active\":" << e.activeVoices() << ",\"slices\":[";
            for (int i = 0; i < e.sliceCount(); ++i) std::cout << (i ? "," : "") << e.sliceAt(i).start;
            std::cout << "]}\n";
            return 0;
        }
        if (cmd == "synth" || cmd == "synthseq") {
            const double sr = std::atof(argv[3]);
            SynthParams sp = kSynthPresets[static_cast<size_t>(std::clamp(std::atoi(argv[4]), 0, static_cast<int>(kSynthPresets.size()) - 1))].p;
            const bool seq = cmd == "synthseq";
            struct Ev { int at; int note; bool on; };
            std::vector<Ev> ev;
            int total = 0;
            if (seq) {
                total = static_cast<int>(std::atof(argv[5]) * sr);
                std::stringstream ss(argv[6]);
                for (std::string t; std::getline(ss, t, ',');) {
                    double a = 0, len = 0;
                    int note = 0;
                    if (std::sscanf(t.c_str(), "%lf:%d:%lf", &a, &note, &len) == 3) {
                        ev.push_back({static_cast<int>(a * sr), note, true});
                        ev.push_back({static_cast<int>((a + len) * sr), note, false});
                    }
                }
            } else {
                const int held = static_cast<int>(std::atof(argv[6]) * sr);
                total = static_cast<int>(std::atof(argv[7]) * sr);
                std::stringstream ss(argv[5]);
                for (std::string t; std::getline(ss, t, ',');) {
                    ev.push_back({0, std::atoi(t.c_str()), true});
                    ev.push_back({held, std::atoi(t.c_str()), false});
                }
                for (int a = 8; a < argc; ++a) {
                    const std::string kv = argv[a];
                    const auto eq = kv.find('=');
                    if (eq == std::string::npos) continue;
                    const std::string k = kv.substr(0, eq);
                    const double x = std::atof(kv.c_str() + eq + 1);
                    if (k == "shape1") sp.shape1 = x; else if (k == "shape2") sp.shape2 = x; else if (k == "semis2") sp.semis2 = x;
                    else if (k == "mix2") sp.mix2 = x; else if (k == "detune") sp.detune = x; else if (k == "unison") sp.unison = static_cast<int>(x);
                    else if (k == "sub") sp.sub = x; else if (k == "noise") sp.noise = x; else if (k == "cutoff") sp.cutoff = x;
                    else if (k == "resonance") sp.resonance = x; else if (k == "filterEnv") sp.filterEnv = x; else if (k == "attack") sp.attack = x;
                    else if (k == "decay") sp.decay = x; else if (k == "sustain") sp.sustain = x; else if (k == "release") sp.release = x;
                    else if (k == "glide") sp.glide = x; else if (k == "mono") sp.mono = x > 0.5; else if (k == "maqam") sp.maqam = static_cast<Maqam>(static_cast<int>(x));
                    else if (k == "tonic") sp.tonic = static_cast<int>(x); else if (k == "colour") sp.macros[0] = x; else if (k == "motion") sp.macros[1] = x;
                    else if (k == "space") sp.macros[2] = x; else if (k == "energy") sp.macros[3] = x; else if (k == "volume") sp.volumeDb = x;
                }
            }
            std::sort(ev.begin(), ev.end(), [](const Ev& p, const Ev& q) { return p.at < q.at || (p.at == q.at && !p.on && q.on); });
            SynthEngine e;
            e.prepare(sr);
            e.set(sp);
            std::vector<float> l(static_cast<size_t>(total), 0.0f), r(static_cast<size_t>(total), 0.0f);
            int pos = 0;
            size_t k = 0;
            while (pos < total) {
                while (k < ev.size() && ev[k].at <= pos) {
                    if (ev[k].on) e.noteOn(ev[k].note, 0.8); else e.noteOff(ev[k].note);
                    ++k;
                }
                int end = total;
                if (k < ev.size()) end = std::min(end, std::max(pos + 1, ev[k].at));
                const int len = std::min(256, end - pos);
                e.render(l.data() + pos, r.data() + pos, len);
                pos += len;
            }
            std::vector<double> y(static_cast<size_t>(total) * 2);
            for (size_t i = 0; i < static_cast<size_t>(total); ++i) { y[2 * i] = l[i]; y[2 * i + 1] = r[i]; }
            writeRaw(argv[2], y);
            std::cout << "{\"active\":" << e.activeVoices() << "}\n";
            return 0;
        }
        if (cmd == "pads" || cmd == "padsseq") {
            const double sr = std::atof(argv[3]);
            PadsParams sp = kPadsPresets[static_cast<size_t>(std::clamp(std::atoi(argv[4]), 0, static_cast<int>(kPadsPresets.size()) - 1))].p;
            const bool seq = cmd == "padsseq";
            struct Ev { int at; int note; bool on; };
            std::vector<Ev> ev;
            int total = 0;
            if (seq) {
                total = static_cast<int>(std::atof(argv[5]) * sr);
                std::stringstream ss(argv[6]);
                for (std::string t; std::getline(ss, t, ',');) {
                    double a = 0, len = 0;
                    int note = 0;
                    if (std::sscanf(t.c_str(), "%lf:%d:%lf", &a, &note, &len) == 3) {
                        ev.push_back({static_cast<int>(a * sr), note, true});
                        ev.push_back({static_cast<int>((a + len) * sr), note, false});
                    }
                }
            } else {
                const int held = static_cast<int>(std::atof(argv[6]) * sr);
                total = static_cast<int>(std::atof(argv[7]) * sr);
                std::stringstream ss(argv[5]);
                for (std::string t; std::getline(ss, t, ',');) {
                    ev.push_back({0, std::atoi(t.c_str()), true});
                    ev.push_back({held, std::atoi(t.c_str()), false});
                }
                for (int a = 8; a < argc; ++a) {
                    const std::string kv = argv[a];
                    const auto eq = kv.find('=');
                    if (eq == std::string::npos) continue;
                    const std::string k = kv.substr(0, eq);
                    const double x = std::atof(kv.c_str() + eq + 1);
                    if (k == "texture") sp.texture = static_cast<PadsTexture>(static_cast<int>(x)); else if (k == "mood") sp.mood = x;
                    else if (k == "motion") sp.motion = x; else if (k == "density") sp.density = x; else if (k == "size") sp.size = x;
                    else if (k == "spray") sp.spray = x; else if (k == "shimmer") sp.shimmer = x; else if (k == "reverb") sp.reverb = x;
                    else if (k == "attack") sp.attack = x; else if (k == "release") sp.release = x; else if (k == "volume") sp.volumeDb = x;
                    else if (k == "maqam") sp.maqam = static_cast<Maqam>(static_cast<int>(x)); else if (k == "tonic") sp.tonic = static_cast<int>(x);
                }
            }
            std::sort(ev.begin(), ev.end(), [](const Ev& p, const Ev& q) { return p.at < q.at || (p.at == q.at && !p.on && q.on); });
            PadsEngine e;
            e.prepare(sr);
            e.set(sp);
            std::vector<float> l(static_cast<size_t>(total), 0.0f), r(static_cast<size_t>(total), 0.0f);
            int pos = 0;
            size_t k = 0;
            while (pos < total) {
                while (k < ev.size() && ev[k].at <= pos) {
                    if (ev[k].on) e.noteOn(ev[k].note, 0.8); else e.noteOff(ev[k].note);
                    ++k;
                }
                int end = total;
                if (k < ev.size()) end = std::min(end, std::max(pos + 1, ev[k].at));
                const int len = std::min(256, end - pos);
                e.render(l.data() + pos, r.data() + pos, len);
                pos += len;
            }
            std::vector<double> y(static_cast<size_t>(total) * 2);
            for (size_t i = 0; i < static_cast<size_t>(total); ++i) { y[2 * i] = l[i]; y[2 * i + 1] = r[i]; }
            writeRaw(argv[2], y);
            std::cout << "{\"active\":" << e.activeVoices() << "}\n";
            return 0;
        }
        if (cmd == "maqam") {
            const auto m = static_cast<Maqam>(std::atoi(argv[2]));
            const int tonic = std::atoi(argv[3]), note = std::atoi(argv[4]);
            std::cout << "{\"cents\":" << maqamCents(m, tonic, note) << ",\"hz\":" << maqamFrequency(m, tonic, note) << "}\n";
            return 0;
        }
        if (cmd == "master") {  // master <in> <out> <sr> <profile> <trim> <glue> <width> <loudness> <ceiling> [<intensity>]
            auto x = readRaw(argv[2]);
            const double sr = std::atof(argv[4]);
            const size_t frames = x.size() / 2;
            MasterChain mc;
            mc.prepare(sr, 2, 512);
            mc.set({std::atoi(argv[5]), std::atof(argv[6]), std::atof(argv[7]), std::atof(argv[8]),
                    std::atof(argv[9]), std::atof(argv[10]), argc > 11 ? std::atof(argv[11]) : 0.5});
            const size_t lat = static_cast<size_t>(mc.latencySamples());
            std::vector<double> l(frames + lat, 0.0), r(frames + lat, 0.0);
            for (size_t i = 0; i < frames; ++i) { l[i] = x[2 * i]; r[i] = x[2 * i + 1]; }
            for (size_t start = 0; start < frames + lat; start += 512) {
                double* ch[2] = {l.data() + start, r.data() + start};
                mc.process(ch, 2, static_cast<int>(std::min<size_t>(512, frames + lat - start)));
            }
            std::vector<double> y(frames * 2);
            for (size_t i = 0; i < frames; ++i) { y[2 * i] = l[i + lat]; y[2 * i + 1] = r[i + lat]; }
            writeRaw(argv[3], y);
            std::cout << "{\"input_lufs\":" << num(mc.inputMeter().integratedLufs())
                      << ",\"pre_limiter_lufs\":" << num(mc.preLimiterMeter().integratedLufs())
                      << ",\"output_lufs\":" << num(mc.outputMeter().integratedLufs())
                      << ",\"true_peak_dbtp\":" << num(mc.truePeakMeter().peakDbtp())
                      << ",\"comp_gr_db\":" << mc.compressorGrDb() << "}\n";
            return 0;
        }
        if (cmd == "learn") {  // learn <trim> <loud> <in> <pre> <out> <target> [<h_trim> <h_loud> <h_out>]
            MasterSettings used;
            used.inputTrimDb = std::atof(argv[2]);
            used.loudnessDb = std::atof(argv[3]);
            LearnHistory h;
            if (argc > 10) h = {true, std::atof(argv[8]), std::atof(argv[9]), std::atof(argv[10])};
            const auto r = learnStep(used, {std::atof(argv[4]), std::atof(argv[5]), std::atof(argv[6])},
                                     std::atof(argv[7]), h);
            std::cout << "{\"trim\":" << r.inputTrimDb << ",\"loudness\":" << r.loudnessDb
                      << ",\"gap\":" << r.gapLu << ",\"history_valid\":" << (h.valid ? "true" : "false") << "}\n";
            return 0;
        }
        if (cmd == "stereo") {  // stereo <in> <out> <sr> <bass_hz> <amount> <width>
            auto x = readRaw(argv[2]);
            const size_t frames = x.size() / 2;
            std::vector<double> l(frames), r(frames);
            for (size_t i = 0; i < frames; ++i) { l[i] = x[2 * i]; r[i] = x[2 * i + 1]; }
            StereoTools st;
            st.prepare(std::atof(argv[4]));
            st.setBassMono(std::atof(argv[5]), std::atof(argv[6]));
            st.setWidth(std::atof(argv[7]));
            st.process(l.data(), r.data(), static_cast<int>(frames));
            for (size_t i = 0; i < frames; ++i) { x[2 * i] = l[i]; x[2 * i + 1] = r[i]; }
            writeRaw(argv[3], x);
            return 0;
        }
        if (cmd == "limiter") {
            auto x = readRaw(argv[2]);
            const double sr = std::atof(argv[4]);
            const int ch = std::atoi(argv[5]);
            TruePeakLimiter lim;
            lim.prepare(sr, ch, std::atof(argv[8]));
            lim.setCeilingDbtp(std::atof(argv[6]));
            lim.setReleaseMs(std::atof(argv[7]));
            const size_t lat = static_cast<size_t>(lim.latencySamples());
            const size_t frames = x.size() / ch;
            x.resize((frames + lat) * ch, 0.0);
            for (size_t start = 0; start < frames + lat; start += 512) {
                const int n = static_cast<int>(std::min<size_t>(512, frames + lat - start));
                lim.processInterleaved(x.data() + start * ch, ch, n);
            }
            std::vector<double> y(x.begin() + static_cast<long>(lat * ch), x.end());
            writeRaw(argv[3], y);
            std::cerr << "latency " << lat << " max_gr " << lim.maxGainReductionDb() << "\n";
            return 0;
        }
        if (cmd == "doctor") {
            auto x = readRaw(argv[2]);
            const double sr = std::atof(argv[3]);
            const int ch = std::atoi(argv[4]);
            const int frames = static_cast<int>(x.size() / ch);
            MixAnalyzer a;
            a.prepare(sr, ch);
            std::vector<std::vector<double>> buf(ch, std::vector<double>(997));
            std::vector<const double*> ptr(ch);
            for (int start = 0; start < frames; start += 997) {
                const int n = std::min(997, frames - start);
                for (int c = 0; c < ch; ++c) {
                    for (int i = 0; i < n; ++i) buf[c][i] = x[static_cast<size_t>(start + i) * ch + c];
                    ptr[c] = buf[c].data();
                }
                a.process(ptr.data(), n);
            }
            const auto m = a.measurements();
            const auto d = diagnoseMix(m);
            auto arr = [](const std::vector<std::optional<double>>& v) {
                std::string o = "[";
                for (size_t i = 0; i < v.size(); ++i) o += (i ? "," : "") + num(v[i]);
                return o + "]";
            };
            std::vector<std::optional<double>> centers(m.bandCentersHz.begin(), m.bandCentersHz.end());
            std::cout << "{\"integrated_lufs\":" << num(m.integratedLufs) << ",\"lra\":" << num(m.loudnessRangeLu)
                      << ",\"true_peak\":" << num(m.truePeakDbtp) << ",\"plr\":" << num(m.plrDb)
                      << ",\"centers\":" << arr(centers) << ",\"levels\":" << arr(m.bandLevelsDbfs)
                      << ",\"correlation\":" << num(m.correlation) << ",\"low_corr\":" << num(m.lowBandCorrelation)
                      << ",\"neg_share\":" << num(m.negativeCorrelationShare) << ",\"dc\":" << arr(m.dcOffsetDbfs)
                      << ",\"clips\":" << m.clipEvents << ",\"infrasonic\":" << num(m.infrasonicShareDb)
                      << ",\"bandwidth\":" << num(d.bandwidthLimitHz) << ",\"trend\":" << arr(d.trendDbfs)
                      << ",\"deviation\":" << arr(d.deviationDb) << ",\"issues\":[";
            for (size_t i = 0; i < d.issues.size(); ++i) {
                const auto& is = d.issues[i];
                const char* sev[] = {"high", "medium", "low"};
                std::cout << (i ? "," : "") << "{\"type\":\"" << is.type << "\",\"severity\":\"" << sev[static_cast<int>(is.severity)]
                          << "\",\"measured\":" << num(is.measured) << ",\"freq\":" << num(is.correction.freqHz)
                          << ",\"gain\":" << num(is.correction.gainDb) << ",\"q\":" << num(is.correction.q) << "}";
            }
            std::cout << "]}" << std::endl;
            return 0;
        }
        if (cmd == "chain") {  // chain <in> <out> <sr> <ch> <type:freq:gain:q:order>...
            auto x = readRaw(argv[2]);
            const double sr = std::atof(argv[4]);
            const int ch = std::atoi(argv[5]);
            std::vector<Correction> mods;
            for (int k = 6; k < argc; ++k) {
                char t[32]; double f, g, q; int o;
                if (std::sscanf(argv[k], "%31[^:]:%lf:%lf:%lf:%d", t, &f, &g, &q, &o) != 5) return 3;
                const std::string ts = t;
                Correction c;
                c.type = ts == "peaking_eq" ? CorrectionType::peakingEq : ts == "high_shelf" ? CorrectionType::highShelf
                       : ts == "highpass" ? CorrectionType::highpass : ts == "dc_remove" ? CorrectionType::dcRemove
                       : ts == "bass_mono" ? CorrectionType::bassMono : CorrectionType::none;
                c.freqHz = f; c.gainDb = g; c.q = q; c.order = o; c.amount = 1.0;
                mods.push_back(c);
            }
            CorrectionChain chain;
            chain.prepare(sr, ch);
            chain.configure(mods);
            const int frames = static_cast<int>(x.size() / ch);
            std::vector<std::vector<double>> buf(ch, std::vector<double>(frames));
            for (int i = 0; i < frames; ++i) for (int c = 0; c < ch; ++c) buf[c][i] = x[static_cast<size_t>(i) * ch + c];
            std::vector<double*> ptr(ch);
            for (int c = 0; c < ch; ++c) ptr[c] = buf[c].data();
            chain.process(ptr.data(), frames);
            for (int i = 0; i < frames; ++i) for (int c = 0; c < ch; ++c) x[static_cast<size_t>(i) * ch + c] = buf[c][i];
            writeRaw(argv[3], x);
            return 0;
        }
        if (cmd == "room") {
            std::ifstream f(argv[2]);
            std::stringstream ss;
            ss << f.rdbuf();
            RoomProfile prof;
            if (!parseEqualizerApo(ss.str(), prof)) return 4;
            auto x = readRaw(argv[3]);
            const double sr = std::atof(argv[5]);
            const int ch = std::atoi(argv[6]);
            RoomCorrection rc;
            rc.prepare(sr, ch, prof, std::atof(argv[7]));
            const int frames = static_cast<int>(x.size() / ch);
            std::vector<std::vector<double>> buf(ch, std::vector<double>(frames));
            for (int i = 0; i < frames; ++i) for (int c = 0; c < ch; ++c) buf[c][i] = x[static_cast<size_t>(i) * ch + c];
            std::vector<double*> ptr(ch);
            for (int c = 0; c < ch; ++c) ptr[c] = buf[c].data();
            rc.process(ptr.data(), frames);
            for (int i = 0; i < frames; ++i) for (int c = 0; c < ch; ++c) x[static_cast<size_t>(i) * ch + c] = buf[c][i];
            writeRaw(argv[4], x);
            std::cerr << prof.left.size() << " " << prof.right.size() << std::endl;
            return 0;
        }
        if (cmd == "voicelearn") {
            auto x = readRaw(argv[2]);
            VocalAnalyzer a;
            a.prepare(std::atof(argv[3]));
            a.push(x.data(), static_cast<int>(x.size()));
            const auto p = a.result();
            std::cout << "{\"valid\":" << (p.valid ? "true" : "false") << ",\"key\":" << p.key
                      << ",\"scale\":" << static_cast<int>(p.scale) << ",\"confidence\":" << num(p.keyConfidence)
                      << ",\"low\":" << num(p.lowMidi) << ",\"high\":" << num(p.highMidi)
                      << ",\"sustain\":" << num(p.sustainSeconds) << ",\"drift\":" << num(p.driftCents)
                      << ",\"brightness\":" << num(p.brightness) << ",\"sibilance\":" << num(p.sibilance)
                      << ",\"seconds\":" << num(p.voicedSeconds) << ",\"best\":[" << p.best[0] << "," << p.best[1] << "," << p.best[2] << "]}"
                      << std::endl;
            return 0;
        }
        if (cmd == "pitch") {
            auto x = readRaw(argv[2]);
            PitchDetector d;
            d.prepare(std::atof(argv[3]));
            std::vector<double> f;
            for (double v : x) if (d.push(v) && d.frequencyHz() > 0) f.push_back(d.frequencyHz());
            if (f.empty()) { std::cout << "{\"hz\":null,\"voiced\":0}" << std::endl; return 0; }
            std::sort(f.begin(), f.end());
            std::cout << "{\"hz\":" << num(f[f.size() / 2]) << ",\"voiced\":" << f.size() << "}" << std::endl;
            return 0;
        }
        if (cmd == "vocal") {
            auto x = readRaw(argv[2]);
            const double sr = std::atof(argv[4]);
            const int ch = std::atoi(argv[5]);
            VocalSettings vs;
            vs.style = std::atoi(argv[6]);
            vs.key = std::atoi(argv[7]);
            vs.scale = static_cast<Scale>(std::atoi(argv[8]));
            vs.tune = std::atof(argv[9]); vs.doubles = std::atof(argv[10]); vs.delay = std::atof(argv[11]);
            vs.space = std::atof(argv[12]); vs.warmth = std::atof(argv[13]); vs.deess = std::atof(argv[14]); vs.mix = std::atof(argv[15]);
            VocalChain vc;
            vc.prepare(sr);
            vc.set(vs);
            const int frames = static_cast<int>(x.size() / ch);
            std::vector<double> out(static_cast<size_t>(frames) * 2);
            std::vector<double> l(512), r(512), ol(512), orr(512);
            for (int start = 0; start < frames; start += 512) {
                const int n = std::min(512, frames - start);
                for (int i = 0; i < n; ++i) {
                    l[i] = x[static_cast<size_t>(start + i) * ch];
                    r[i] = x[static_cast<size_t>(start + i) * ch + (ch > 1 ? 1 : 0)];
                }
                const double* in[2] = {l.data(), r.data()};
                vc.process(in, ch, ol.data(), orr.data(), n);
                for (int i = 0; i < n; ++i) { out[static_cast<size_t>(start + i) * 2] = ol[i]; out[static_cast<size_t>(start + i) * 2 + 1] = orr[i]; }
            }
            writeRaw(argv[3], out);
            std::cerr << vc.latencySamples() << std::endl;
            return 0;
        }
        if (cmd == "compressor") {
            auto x = readRaw(argv[2]);
            const double sr = std::atof(argv[4]);
            const int ch = std::atoi(argv[5]);
            Compressor c;
            c.prepare(sr);
            c.setParams({std::atof(argv[6]), std::atof(argv[7]), std::atof(argv[8]), std::atof(argv[9]),
                         std::atof(argv[10]), std::atof(argv[11]), std::atof(argv[12])});
            c.processInterleaved(x.data(), ch, static_cast<int>(x.size() / ch));
            writeRaw(argv[3], x);
            return 0;
        }
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
    return 2;
}
