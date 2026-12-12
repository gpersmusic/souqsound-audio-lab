#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"

class MasterEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit MasterEditor(MasterProcessor&);
    ~MasterEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    struct Knob {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };
    void timerCallback() override;
    void setupKnob(Knob&, const char* text, const char* paramId);
    juce::Rectangle<int> meterArea() const;

    MasterProcessor& proc_;
    juce::ComboBox profile_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> profileA_;
    std::array<Knob, 5> knobs_;
    juce::TextButton learn_, resetMeters_;
    juce::ToggleButton bypass_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassA_;
    juce::Label status_;
    float m_ = -INFINITY, s_ = -INFINITY, i_ = -INFINITY, tp_ = -INFINITY, comp_ = 0, lim_ = 0;
};
