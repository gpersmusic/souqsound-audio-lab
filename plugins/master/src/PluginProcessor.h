#pragma once

#include <atomic>
#include <optional>
#include <cmath>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "SouqLicense.h"

#include "souq/master_chain.h"

// SouqSound Master. Same chain as the Lab's mastering (packages/dsp master.py):
//   input trim (brings the mix to the -18 LUFS working level the profiles expect)
//   -> DC removal -> 25 Hz high-pass -> mono bass -> glue compressor -> tone shelves
//   -> loudness gain -> look-ahead true-peak limiter
// "Auto" listens while the song plays: short passes measure the input and the output,
// then set the trim and the loudness gain so the output reaches the target (the
// offline Lab searches that gain exactly over the whole file; here each pass refines
// it). Once on target it keeps listening and only corrects a real drift (another
// song, another section much louder). "Intensity" is the one creative control.
class MasterProcessor : public juce::AudioProcessor, private juce::Timer {
public:
    MasterProcessor();
    ~MasterProcessor() override { stopTimer(); }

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
    souqlic::Gate licence{"master"};  // without a licence for this plugin, audio passes through untouched

    // written by the audio thread, read by the editor
    struct Meters {
        std::atomic<float> momentary{-INFINITY}, shortTerm{-INFINITY}, integrated{-INFINITY};
        std::atomic<float> inputIntegrated{-INFINITY}, truePeak{-INFINITY};
        std::atomic<float> compGr{0.0f}, limiterGr{0.0f};
    } meters;
    std::atomic<bool> resetRequested{false};

    // what Auto is doing, for the editor
    enum class AutoState { off, waiting, listening, locked };
    std::atomic<AutoState> autoState{AutoState::off};
    std::atomic<float> autoProgress{0.0f};  // of the current pass
    std::atomic<float> autoGap{0.0f};       // LU, after the last pass
    void restartAuto();                     // message thread

    double targetLufs() const;
    bool isSE() const { return licence.level() == souqlic::Level::se; }
    static bool seProfile(int index);

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    souq::MasterSettings currentSettings() const;
    void timerCallback() override;  // runs the Auto passes on the message thread

    double sampleRate_ = 48000.0;
    souq::MasterChain chain_;
    souq::LearnHistory learnHistory_;
    std::atomic<float> preLimiterIntegrated_{-INFINITY};
    juce::AudioBuffer<double> work_;
    std::vector<float> dry_;  // latency-aligned dry signal for level-matched bypass
    int dryPos_ = 0;
    int samplesSinceIntegrated_ = 0;
    std::atomic<long long> musicSamples_{0};  // samples with signal, counted by the audio thread
    // Auto, message thread only
    int passes_ = 0;
    long long passStart_ = 0;
    double lastInput_ = NAN;
    juce::String lastKey_;
};
