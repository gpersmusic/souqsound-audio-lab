#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "SouqLook.h"

class VocalEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit VocalEditor(VocalProcessor&);
    ~VocalEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    juce::Rectangle<int> pitchArea() const { return {20, 150, 300, 300}; }

    VocalProcessor& proc_;
    souqui::Look look_{juce::Colour(0xffffb36b)};
    juce::OwnedArray<juce::TextButton> styles_;
    juce::ComboBox key_, scale_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> keyA_, scaleA_;
    juce::Label keyL_, scaleL_, tempo_;
    std::array<souqui::Knob, 8> knobs_;
    float hz_ = 0, target_ = 0, cents_ = 0;
    int style_ = -1;
};
