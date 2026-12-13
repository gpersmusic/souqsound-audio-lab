#pragma once

#include <array>
#include <atomic>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>

#include "SouqLicense.h"

#include "souq/beats.h"

// SouqSound Beats: ten synthesised pads (kick, 808, snare, clap, hats, darbuka doum and
// tak, bendir, riq) and built-in oriental grooves that follow the host's tempo. The
// sound engine is souq::BeatsEngine (plugins/dsp); this class feeds it MIDI, the
// transport and the parameters, and adds a small room.
class BeatsProcessor : public juce::AudioProcessor {
public:
    BeatsProcessor();

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    using AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "SouqSound Beats"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }
    int getNumPrograms() override { return static_cast<int>(souq::kBeatsPresets.size()); }
    int getCurrentProgram() override { return program_; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState params;
    juce::MidiKeyboardState pads;       // the editor's pads send notes through here
    souqlic::Gate licence{"beats"};     // without a licence for this plugin, it stays silent
    std::atomic<int> step{-1};          // groove step playing, for the editor
    std::atomic<bool> hostPlaying{false};
    std::array<std::atomic<float>, souq::kBeatsPads> activity{};

    souq::BeatsParams currentParams() const;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();

    souq::BeatsEngine engine_;
    juce::dsp::Reverb reverb_;
    double sr_ = 48000.0, freePpq_ = 0.0;
    int program_ = 0;
};
