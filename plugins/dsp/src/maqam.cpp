#include "souq/maqam.h"

#include <algorithm>
#include <cmath>

namespace souq {

namespace {
constexpr double Q = -50.0;  // a quarter tone down
// pitch classes counted from the tonic: 0 tonic, 2 second, 3 minor third, 4 major third ...
const std::array<MaqamInfo, static_cast<size_t>(Maqam::count)> kMaqamat{{
    {"equal", "Tempéré", {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
     {true, false, true, false, true, true, false, true, false, true, false, true}},
    // Rast: 1 2 3(half-flat) 4 5 6 7(half-flat)
    {"rast", "Rast", {0, 0, 0, 0, Q, 0, 0, 0, 0, 0, 0, Q},
     {true, false, true, false, true, true, false, true, false, true, false, true}},
    // Bayati: 1 2(half-flat) b3 4 5 b6 b7
    {"bayati", "Bayati", {0, 0, Q, 0, 0, 0, 0, 0, 0, 0, 0, 0},
     {true, false, true, true, false, true, false, true, true, false, true, false}},
    // Saba: 1 2(half-flat) b3 b4 5 b6 b7
    {"saba", "Saba", {0, 0, Q, 0, 0, 0, 0, 0, 0, 0, 0, 0},
     {true, false, true, true, true, false, false, false, true, false, true, false}},
    // Sikah: the tonic itself is half-flat (e.g. E half-flat), with the fifth half-flat
    {"sikah", "Sikah", {Q, 0, 0, 0, 0, 0, 0, Q, 0, 0, 0, 0},
     {true, true, false, true, false, true, false, true, true, false, true, false}},
    // Hijaz, Nahawand, Kurd, Ajam: no quarter tones
    {"hijaz", "Hijaz", {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
     {true, true, false, false, true, false, false, true, true, false, true, false}},
    {"nahawand", "Nahawand", {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
     {true, false, true, true, false, true, false, true, true, false, false, true}},
    {"kurd", "Kurd", {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
     {true, true, false, true, false, true, false, true, true, false, true, false}},
    {"ajam", "Ajam", {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
     {true, false, true, false, true, true, false, true, false, true, false, true}},
}};
} // namespace

const MaqamInfo& maqamInfo(Maqam m) {
    const int i = std::clamp(static_cast<int>(m), 0, static_cast<int>(Maqam::count) - 1);
    return kMaqamat[static_cast<size_t>(i)];
}

double maqamCents(Maqam m, int tonic, int midiNote) {
    const int pc = (((midiNote - tonic) % 12) + 12) % 12;
    return maqamInfo(m).cents[static_cast<size_t>(pc)];
}

double maqamFrequency(Maqam m, int tonic, double midiNote, double bend) {
    // between two keys (glide), the offset moves smoothly from one to the other
    const double lo = std::floor(midiNote), frac = midiNote - lo;
    const int n = static_cast<int>(lo);
    const double cents = maqamCents(m, tonic, n) * (1.0 - frac) + maqamCents(m, tonic, n + 1) * frac;
    return 440.0 * std::pow(2.0, (midiNote - 69.0 + bend + cents / 100.0) / 12.0);
}

} // namespace souq
