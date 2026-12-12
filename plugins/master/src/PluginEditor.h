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
    void timerCallback() override;

    MasterProcessor& proc_;
    juce::ComboBox profile_;
    juce::Slider input_, glue_, output_;
    juce::Label inputLabel_, glueLabel_, outputLabel_;
    juce::ToggleButton bypass_{"Bypass"};
    juce::TextButton resetMeters_{"Reset"};
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> profileA_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> inputA_, glueA_, outputA_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassA_;
    float m_ = -INFINITY, s_ = -INFINITY, i_ = -INFINITY, tp_ = -INFINITY, gr_ = 0;
};
