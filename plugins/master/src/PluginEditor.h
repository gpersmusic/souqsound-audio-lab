#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "SouqLicenseUI.h"
#include "SouqLook.h"

class MasterEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit MasterEditor(MasterProcessor&);
    ~MasterEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void applyEdition();
    void showAuto();

    MasterProcessor& proc_;
    souqui::Look look_{souqui::kMasterTheme};
    juce::ComboBox profile_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> profileA_;
    souqui::Knob intensity_;
    std::array<souqui::Knob, 5> knobs_;
    juce::TextButton auto_, resetMeters_, bypass_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassA_, autoA_;
    juce::Label status_, profileL_;
    float m_ = -INFINITY, s_ = -INFINITY, i_ = -INFINITY, tp_ = -INFINITY, comp_ = 0, lim_ = 0;
    souqui::LicenceGate gate_{proc_.licence.manager(), "master", "SouqSound Master", souqui::kMasterTheme};
};
