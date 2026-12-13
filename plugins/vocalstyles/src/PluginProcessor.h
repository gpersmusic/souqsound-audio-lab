#pragma once

#include <atomic>
#include <cmath>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include <optional>

#include "SouqLicense.h"

#include "souq/vocal.h"

// SouqSound Vocal Styles. A whole vocal chain on the vocal track: pitch correction
// in a key and scale, de-esser, presence and air, compression, warmth, doubles,
// a delay locked to the host tempo and a reverb. Seven styles set the knobs and
// the voicing behind them (souq::kVocalStyles).
class VocalProcessor : public juce::AudioProcessor,
                       private juce::AudioProcessorValueTreeState::Listener,
                       private juce::AsyncUpdater {
public:
    VocalProcessor();
    ~VocalProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    using AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "SouqSound Vocal Styles"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }
    int getNumPrograms() override { return static_cast<int>(souq::kVocalStyles.size()); }
    int getCurrentProgram() override;
    void setCurrentProgram(int) override;
    const juce::String getProgramName(int i) override;
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState params;
    souqlic::Gate licence{"vocal_styles"};  // without a licence for this plugin, audio passes through untouched
    void applyStyle(int index);  // message thread: moves the big knobs to the style's values

    std::atomic<float> detectedHz{0.0f}, targetMidi{0.0f}, cents{0.0f}, bpm{120.0f};

    // Learn: listens to the voice, then proposes the styles that suit it (message thread)
    void startLearn();
    void finishLearn();                 // analyses what was heard so far
    void applySuggestion(int style);    // the style, with the key and settings learnt from the voice
    std::atomic<bool> learning{false};
    std::atomic<float> learnProgress{0.0f};
    souq::VocalProfile profile;         // the last analysis (valid == false before)

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void parameterChanged(const juce::String& id, float value) override;
    void handleAsyncUpdate() override { applyStyle(pendingStyle_.load()); }
    std::atomic<int> pendingStyle_{0};
    souq::VocalSettings settings() const;

    souq::VocalChain chain_;
    souq::VocalAnalyzer analyzer_;
    juce::SpinLock analyzerLock_;
    std::vector<double> mono_;
    std::optional<souq::VocalSettings> pendingAdjust_;  // applied right after the style's own values
    juce::AudioBuffer<double> in_, out_;
    bool loadingState_ = false;
};
