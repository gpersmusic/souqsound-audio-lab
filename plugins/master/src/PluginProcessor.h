#pragma once

#include <atomic>

#include <juce_audio_processors/juce_audio_processors.h>

#include "souq/biquad.h"
#include "souq/compressor.h"
#include "souq/loudness.h"
#include "souq/truepeak.h"

// First version of SouqSound Master: input gain, the profile's tone and glue
// compression (same DSP as the Lab), output gain, and BS.1770 meters on the
// output. The true-peak limiter and the "learn" loudness mode come next.
class MasterProcessor : public juce::AudioProcessor {
public:
    MasterProcessor();

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    using AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "SouqSound Master"; }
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

    // read by the editor (message thread), written by the audio thread
    struct Meters {
        std::atomic<float> momentary{-INFINITY}, shortTerm{-INFINITY}, integrated{-INFINITY};
        std::atomic<float> truePeak{-INFINITY}, gainReduction{0.0f};
    } meters;
    std::atomic<bool> resetRequested{false};

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void updateDsp();

    double sampleRate_ = 48000.0;
    int lastProfile_ = -1;
    std::array<souq::Cascade, 2> lowShelf_, highShelf_;
    souq::Compressor comp_;
    souq::LoudnessMeter loudness_;
    souq::TruePeakMeter truePeak_;
    juce::AudioBuffer<double> work_;
    int samplesSinceIntegrated_ = 0;
};
