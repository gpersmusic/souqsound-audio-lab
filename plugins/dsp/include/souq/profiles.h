// Mastering profiles, same values as PROFILES in
// packages/dsp/src/souqlab_dsp/master.py (chain, loudness target, limiter release).
#pragma once

#include <array>

namespace souq {

struct MasterProfile {
    const char* slug;
    const char* name;
    double targetLufs, ceilingDbtp;
    double compThreshold, compRatio, compAttack, compRelease;
    double monoBassHz;  // 0 = off
    double lowShelfDb, highShelfHz, highShelfDb;
    double limiterReleaseMs;
};

inline constexpr std::array<MasterProfile, 12> kProfiles{{
    {"streaming", "Streaming, balanced", -14, -1, -14, 1.5, 30, 200, 0, 0, 0, 0, 120},
    {"pop", "Pop", -11, -1, -16, 2.0, 20, 150, 0, 0, 10000, 1.0, 80},
    {"boom-bap", "Hip-hop / Boom bap", -10, -1, -15, 2.0, 30, 150, 100, 0, 0, 0, 80},
    {"trap", "Trap", -9, -1, -16, 2.0, 30, 100, 120, 0, 0, 0, 60},
    {"modern-rap", "Modern rap", -9, -1, -16, 2.0, 30, 120, 120, 0.5, 0, 0, 60},
    {"drill", "Drill", -9, -1, -16, 2.0, 20, 100, 120, 0, 0, 0, 50},
    {"rnb", "R&B", -11, -1, -16, 1.8, 30, 200, 0, 0, 10000, 0.5, 120},
    {"electronic", "Electronic / Club", -8, -1, -16, 2.5, 10, 100, 150, 0, 0, 0, 50},
    {"rock", "Rock", -10, -1, -15, 2.0, 30, 150, 0, 0, 0, 0, 80},
    {"arabic-pop", "Arabic pop / Rai / Chaabi", -10, -1, -15, 1.8, 25, 150, 0, 0, 9000, 0.5, 80},
    {"acoustic", "Acoustic / Jazz / Classical", -16, -1, -12, 1.3, 40, 300, 0, 0, 0, 0, 150},
    {"loud", "Loud master", -8, -1, -16, 2.5, 10, 100, 0, 0, 0, 0, 50},
}};

} // namespace souq
