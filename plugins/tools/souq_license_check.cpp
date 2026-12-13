// Checks a plugin licence the way the plugins do (common/SouqLicense.h), for the tests:
//   souq_license_check <modulus-hex> <licence> [plugin]
// prints {"valid": bool, "email": ..., "mid": ..., "level": "none|se|full"}.
#include <juce_core/juce_core.h>

#include "SouqLicense.h"

int main(int argc, char* argv[]) {
    if (argc == 2 && juce::String(argv[1]) == "--machine-id") {  // this computer, as the plugins see it
        std::printf("%s\n", souqlic::machineId().toRawUTF8());
        return 0;
    }
    if (argc < 3) {
        std::fprintf(stderr, "usage: souq_license_check <modulus-hex> <licence> [plugin]\n");
        return 2;
    }
    const auto l = souqlic::parseLicence(juce::String::fromUTF8(argv[2]), juce::String::fromUTF8(argv[1]));
    const auto plugin = juce::String(argc > 3 ? argv[3] : "master");
    const auto lv = l.levelFor(plugin);
    auto* o = new juce::DynamicObject();
    o->setProperty("valid", l.valid);
    o->setProperty("email", l.email);
    o->setProperty("mid", l.machine);
    o->setProperty("exp", l.expires);
    o->setProperty("level", lv == souqlic::Level::full ? "full" : lv == souqlic::Level::se ? "se" : "none");
    std::printf("%s\n", juce::JSON::toString(juce::var(o), true).toRawUTF8());
    return 0;
}
