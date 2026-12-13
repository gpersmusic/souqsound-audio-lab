#pragma once

#include <atomic>
#include <memory>

#include <juce_audio_processors/juce_audio_processors.h>

#include "SouqLicense.h"

#include "souq/room_correction.h"

// SouqSound Room. Loads the room correction measured in the Lab (the Equalizer APO
// file from Room Calibration) and applies it to the monitoring on the master bus.
// It is for listening only: during an offline export (bounce) it bypasses itself
// unless the user turns that off.
class RoomProcessor : public juce::AudioProcessor,
                      private juce::AudioProcessorValueTreeState::Listener,
                      private juce::AsyncUpdater {
public:
    RoomProcessor();
    ~RoomProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    using AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "SouqSound Room"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState params;
    souqlic::Gate licence{"room"};  // without a licence for this plugin, audio passes through untouched

    // message thread
    bool loadProfile(const juce::String& text, const juce::String& name);
    void clearProfile();
    souq::RoomProfile profile() const;
    double sampleRate() const { return sampleRate_; }
    std::atomic<bool> offlineBypassed{false};  // set while a bounce runs, for the editor

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void parameterChanged(const juce::String&, float) override;
    void handleAsyncUpdate() override { rebuild(); }
    void rebuild();

    double sampleRate_ = 48000.0;
    int channels_ = 2;
    mutable juce::CriticalSection profileLock_;
    souq::RoomProfile profile_;
    juce::String sourceText_;

    juce::SpinLock lock_;
    std::unique_ptr<souq::RoomCorrection> correction_;
    juce::AudioBuffer<double> work_;
};
