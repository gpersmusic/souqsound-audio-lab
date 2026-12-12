// Test tool: runs the C++ DSP on a raw file of interleaved float64 samples so
// the Python test suite can compare it with packages/dsp.
//   souq_dsp_cli measure <in.f64> <sr> <channels>          -> JSON on stdout
//   souq_dsp_cli peaking <in> <out> <sr> <ch> <f> <gain> <q>
//   souq_dsp_cli shelf <low|high> <in> <out> <sr> <ch> <f> <gain>
//   souq_dsp_cli pass <low|high> <in> <out> <sr> <ch> <f> <order>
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
#include "souq/loudness.h"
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
