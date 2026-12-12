#include "souq/room_correction.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <complex>
#include <sstream>

namespace souq {

namespace {
std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string trim(const std::string& s) {
    const auto a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    const auto b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}
// value that follows `key` (case-insensitive) in `line`, as a number
bool after(const std::string& lineLower, const std::string& original, const std::string& key, double& v) {
    const auto p = lineLower.find(key);
    if (p == std::string::npos) return false;
    std::istringstream is(original.substr(p + key.size()));
    is.imbue(std::locale::classic());
    return static_cast<bool>(is >> v);
}
}  // namespace

bool parseEqualizerApo(const std::string& text, RoomProfile& out) {
    out.left.clear();
    out.right.clear();
    out.preampDb = 0;
    enum { both, left, right, other } target = both;
    std::istringstream in(text);
    std::string raw;
    while (std::getline(in, raw)) {
        const auto line = trim(raw);
        if (line.empty() || line[0] == '#') continue;
        const auto lo = lower(line);
        if (lo.rfind("channel:", 0) == 0) {
            const auto ch = trim(lo.substr(8));
            target = (ch == "all") ? both : (ch == "l" || ch == "1") ? left : (ch == "r" || ch == "2") ? right : other;
            continue;
        }
        if (lo.rfind("preamp:", 0) == 0) {
            double v = 0;
            if (after(lo, line, "preamp:", v)) out.preampDb = std::min(0.0, v);
            continue;
        }
        if (lo.rfind("filter", 0) != 0 || lo.find(" on ") == std::string::npos) continue;
        if (lo.find(" pk ") == std::string::npos && lo.find(" peq ") == std::string::npos) continue;
        RoomFilter f;
        if (!after(lo, line, " fc ", f.freqHz) || !after(lo, line, " gain ", f.gainDb) || !after(lo, line, " q ", f.q)) continue;
        if (!(f.freqHz > 10 && f.freqHz < 24000) || !(f.q > 0.05 && f.q < 50) || !std::isfinite(f.gainDb)) continue;
        f.gainDb = std::clamp(f.gainDb, -24.0, 12.0);
        if (target == both || target == left) out.left.push_back(f);
        if (target == both || target == right) out.right.push_back(f);
    }
    return !out.empty();
}

double roomResponseDb(const std::vector<RoomFilter>& filters, double freqHz, double sampleRate, double amount) {
    const double w = 2.0 * 3.14159265358979323846 * freqHz / sampleRate;
    const std::complex<double> z1 = std::polar(1.0, -w), z2 = z1 * z1;
    double db = 0;
    for (const auto& f : filters) {
        const auto c = peaking(f.freqHz, f.gainDb * amount, f.q, sampleRate);
        const auto h = (c.b0 + c.b1 * z1 + c.b2 * z2) / (1.0 + c.a1 * z1 + c.a2 * z2);
        db += 20.0 * std::log10(std::abs(h));
    }
    return db;
}

void RoomCorrection::prepare(double sampleRate, int channels, const RoomProfile& profile, double amount) {
    channels_ = std::max(1, std::min(2, channels));
    preampLin_ = std::pow(10.0, profile.preampDb * amount / 20.0);
    chains_.assign(static_cast<size_t>(channels_), {});
    for (int c = 0; c < channels_; ++c) {
        const auto& list = (c == 0 || profile.right.empty()) ? (profile.left.empty() ? profile.right : profile.left) : profile.right;
        std::vector<BiquadCoefs> s;
        for (const auto& f : list)
            if (f.freqHz < sampleRate * 0.45) s.push_back(peaking(f.freqHz, f.gainDb * amount, f.q, sampleRate));
        chains_[static_cast<size_t>(c)].setSections(s);
    }
}

void RoomCorrection::reset() {
    for (auto& c : chains_) c.reset();
}

void RoomCorrection::process(double* const* ch, int frames) {
    for (int c = 0; c < channels_; ++c) {
        auto& f = chains_[static_cast<size_t>(c)];
        double* x = ch[c];
        for (int i = 0; i < frames; ++i) x[i] = f.process(x[i]) * preampLin_;
    }
}

} // namespace souq
