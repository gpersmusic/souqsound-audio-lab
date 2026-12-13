#pragma once

#include <atomic>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>

#include "SouqLicense.h"

#include "souq/pads.h"

// SouqSound Pads: granular textures (voice, strings, glass, breath, night) with a Mood
// control, shimmer and reverb, tuned to the chosen maqam (quarter tones). The sound
// engine is souq::PadsEngine (plugins/dsp), reverb and shimmer included.
class PadsProcessor : public juce::AudioProcessor {
public:
    PadsProcessor();

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    using AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "SouqSound Pads"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; }
    int getNumPrograms() override { return static_cast<int>(souq::kPadsPresets.size()); }
    int getCurrentProgram() override { return program_; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState params;
    juce::MidiKeyboardState keyboard;  // the editor's on-screen keys
    souqlic::Gate licence{"pads"};     // without a licence for this plugin, it stays silent
    std::atomic<int> sounding{0};

    souq::PadsParams currentParams() const;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void handle(const juce::MidiMessage& m);

    souq::PadsEngine engine_;
    int program_ = 0;
};
