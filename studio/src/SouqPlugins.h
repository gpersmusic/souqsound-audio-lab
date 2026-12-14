// The SouqSound plugins inside the studio.
//
// The ten plugins of plugins/ are compiled into the application. The studio hosts every
// plugin as a juce::AudioPluginInstance, so each one is wrapped in a small instance that
// forwards audio, MIDI, parameters, state and editor to the plugin's own processor. Their
// descriptions use the format name "SouqSound", and a song that uses them reopens on any
// computer, with no scan and no install. Third-party VST3 / AU go through Tracktion's
// usual plugin path.
#pragma once

#include <memory>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

namespace tracktion { inline namespace engine { class Engine; } }

namespace souqstudio {

inline constexpr const char* kFormatName = "SouqSound";

struct SouqPluginInfo {
    const char* id;          // "keys", also the licence key
    const char* name;        // "SouqSound Keys"
    const char* role;        // short French description for the menus
    bool instrument;
    juce::AudioProcessor* (*create)();
};

// the ten plugins, instruments first
const std::vector<SouqPluginInfo>& souqPlugins();
const SouqPluginInfo* findSouqPlugin(const juce::String& id);

juce::PluginDescription describe(const SouqPluginInfo&);
bool isSouqDescription(const juce::PluginDescription&);

// creates the hosted instance of a SouqSound plugin (nullptr if `desc` is not one)
std::unique_ptr<juce::AudioPluginInstance> createSouqInstance(const juce::PluginDescription& desc);

// Brings a plugin back to the state it had just after loading its settings: voices,
// reverb tails and delay lines emptied. SouqSound plugins are prepared again (they keep
// their sound state in prepareToPlay); others get reset(). Message thread, transport
// stopped: used before an export so that every export of a song is identical.
void clearPluginState(juce::AudioPluginInstance&);

// Adds the descriptions to the engine's plugin list and routes their creation to
// createSouqInstance; other formats (VST3, AU) keep the engine's default path.
void registerSouqPlugins(tracktion::Engine&);

}  // namespace souqstudio
