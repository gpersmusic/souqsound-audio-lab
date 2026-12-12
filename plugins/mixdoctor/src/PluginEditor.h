#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "SouqLook.h"

class DoctorEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit DoctorEditor(DoctorProcessor&);
    ~DoctorEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void syncFindings();
    void paintSpectrum(juce::Graphics&, juce::Rectangle<int>);
    void paintFindings(juce::Graphics&, juce::Rectangle<int>);
    juce::Rectangle<int> spectrumArea() const;
    juce::Rectangle<int> findingsArea() const;

    DoctorProcessor& proc_;
    souqui::Look look_{juce::Colour(0xff5fe3d3)};
    juce::TextButton analyse_;
    juce::ToggleButton correct_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> correctA_;
    juce::TextButton allOn_, allOff_;
    juce::OwnedArray<juce::ToggleButton> toggles_;
    juce::Label status_;
    DoctorProcessor::Snapshot snap_;
    juce::String shownKey_;
};
