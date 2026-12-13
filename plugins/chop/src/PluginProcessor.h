#pragma once

#include <atomic>

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>

#include "SouqLicense.h"

#include "souq/chop.h"

// SouqSound Chop: load a sound, cut it into slices (attacks or a grid) and play them on
// pads, or play one slice chromatically on the keyboard, maqam-tuned, with formants kept.
// The engine is souq::ChopEngine (plugins/dsp). The sound and the slices are saved in
// the session; until a sound is loaded, a short built-in phrase is there to play with.
class ChopProcessor : public juce::AudioProcessor,
                      private juce::AudioProcessorValueTreeState::Listener,
                      private juce::AsyncUpdater {
public:
    ChopProcessor();
    ~ChopProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    using AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "SouqSound Chop"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // message thread
    bool loadFile(const juce::File& file, juce::String& error);
    void loadDemo();
    juce::String sampleName() const { return name_; }
    std::vector<float> peaks(int columns);  // min,max per column of the mono sound
    std::vector<souq::ChopSlice> slices();
    void setSlice(int index, const souq::ChopSlice& s);
    void moveCut(int index, int start);
    int sampleFrames();
    std::atomic<int> version{0};  // bumps when the sound or its slices change
    std::atomic<int> playhead{-1};

    juce::AudioProcessorValueTreeState params;
    juce::MidiKeyboardState keyboard;
    souqlic::Gate licence{"chop"};

    souq::ChopParams currentParams() const;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void parameterChanged(const juce::String& id, float) override;
    void handleAsyncUpdate() override;
    void install(juce::AudioBuffer<float>&& audio, double rate, const juce::String& name, bool user);
    void reslice();

    juce::SpinLock lock_;  // the audio thread only tries it: never waits
    souq::ChopEngine engine_;
    juce::dsp::Reverb reverb_;
    juce::AudioBuffer<float> audio_;  // the sound as loaded (saved in the session if the user's)
    double audioRate_ = 48000.0;
    bool userSound_ = false;
    juce::String name_;
};
