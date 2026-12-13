#pragma once

#include <atomic>
#include <memory>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "SouqLicense.h"

#include "souq/correction_chain.h"
#include "souq/mix_analysis.h"

// SouqSound Mix Doctor. Put it on the master bus, press "Soigner mon mix" and play the song:
// the same measurements and rules as the Lab's Mix Doctor (packages/dsp diagnose.py)
// run while it plays. Each finding that has a correction can be switched on; the
// corrections run in the Lab's order (DC, high-pass, bells, shelf, mono bass).
// After kAutoSeconds of music the analysis ends by itself and the corrections are
// switched on, so there is one button and nothing to apply by hand.
// The analysis runs on a worker thread fed by a lock-free FIFO; the audio thread
// only copies samples and runs the correction filters.
class DoctorProcessor : public juce::AudioProcessor, private juce::Thread, private juce::AsyncUpdater {
public:
    DoctorProcessor();
    ~DoctorProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    using AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "SouqSound Mix Doctor"; }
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
    souqlic::Gate licence{"mix_doctor"};  // without a licence for this plugin, audio passes through untouched

    static constexpr double kAutoSeconds = 30.0;  // music heard before the diagnosis is applied

    // message thread
    void startAnalysis();
    void stopAnalysis();
    bool analysing() const { return analysing_.load(); }
    double analysedSeconds() const { return seconds_.load(); }

    struct Finding {
        souq::MixIssue issue;
        bool enabled = false;
    };
    struct Snapshot {
        souq::MixMeasurements measurements;
        souq::MixDiagnosis diagnosis;
        std::vector<Finding> findings;
        bool valid = false;
    };
    Snapshot snapshot() const;          // copy for the editor
    void setFindingEnabled(int index, bool on);
    void setAllEnabled(bool on);

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void run() override;               // worker: feeds the analyser
    void publishDiagnosis();           // worker
    void publishFinal();               // worker, after Stop
    void rebuildChain();               // any thread but the audio one
    void handleAsyncUpdate() override; // message thread, after an automatic finish: corrections on

    double sampleRate_ = 48000.0;
    int channels_ = 2;
    std::atomic<bool> analysing_{false};
    std::atomic<bool> resetAnalyser_{false};
    std::atomic<bool> finalize_{false};
    std::atomic<double> seconds_{0.0};

    // audio -> worker
    juce::AbstractFifo fifo_{1 << 18};
    std::vector<float> fifoData_;      // interleaved stereo
    souq::MixAnalyzer analyser_;       // worker thread only
    juce::WaitableEvent dataReady_;

    mutable juce::CriticalSection snapLock_;
    Snapshot snap_;

    // corrections: built on the message thread, swapped under a spin lock held by the audio callback
    juce::SpinLock chainLock_;
    std::unique_ptr<souq::CorrectionChain> chain_;
    juce::AudioBuffer<double> work_;
};
