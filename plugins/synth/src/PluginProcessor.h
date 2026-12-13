#pragma once

#include <atomic>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>

#include "SouqLicense.h"

#include "souq/synth_engine.h"

// SouqSound Synth: two morphing oscillators with unison, sub, noise, a resonant filter
// and four macros (colour, motion, space, energy), tuned to the chosen maqam. The sound
// engine is souq::SynthEngine (plugins/dsp); this class adds the reverb of the Space macro.
class SynthProcessor : public juce::AudioProcessor {
public:
    SynthProcessor();

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    using AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "SouqSound Synth"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }
    int getNumPrograms() override { return static_cast<int>(souq::kSynthPresets.size()); }
    int getCurrentProgram() override { return program_; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState params;
    juce::MidiKeyboardState keyboard;  // the editor's on-screen keys
    souqlic::Gate licence{"synth"};     // without a licence for this plugin, it stays silent
    std::atomic<int> sounding{0};

    souq::SynthParams currentParams() const;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void handle(const juce::MidiMessage& m);

    souq::SynthEngine engine_;
    juce::dsp::Reverb reverb_;
    int program_ = 0;
};
