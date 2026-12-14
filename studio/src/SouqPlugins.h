// The SouqSound plugins inside the studio.
//
// The ten plugins of plugins/ are compiled into the application. The studio hosts every
// plugin as a juce::AudioPluginInstance, so each one is wrapped in a small instance that
// forwards audio, MIDI, parameters, state and editor to the plugin's own processor. Their
// descriptions use the format name "SouqSound", and a song that uses them reopens on any
// computer, with no scan and no install. Third-party VST3 / AU go through JUCE's formats.
#pragma once

#include <memory>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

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

// Creates any plugin: SouqSound ones directly, others through the VST3 / AU formats.
// Message thread only. `known` lists the third-party plugins found by scanning.
class PluginHost {
public:
    PluginHost();
    std::unique_ptr<juce::AudioPluginInstance> create(const juce::PluginDescription& desc, double sampleRate,
                                                      int blockSize, juce::String& error);
    juce::AudioPluginFormatManager& formats() { return formats_; }
    juce::KnownPluginList known;

private:
    juce::AudioPluginFormatManager formats_;
};

}  // namespace souqstudio
