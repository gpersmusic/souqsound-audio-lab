#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "SouqInstrument.h"
#include "SouqLicenseUI.h"
#include "SouqLook.h"

class PadsEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit PadsEditor(PadsProcessor&);
    ~PadsEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    juce::String scaleText() const;

    PadsProcessor& proc_;
    souqui::Look look_{souqui::kPadsTheme};
    souqui::PresetBar presets_{proc_};
    std::array<juce::TextButton, 5> models_;
    souqui::Knob mood_;
    juce::ComboBox maqam_, tonic_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> maqamA_, tonicA_;
    std::array<souqui::Knob, 9> knobs_;
    souqui::InstrumentKeyboard keys_{proc_.keyboard, souqui::kPadsTheme};
    int shownModel_ = -1, shownProgram_ = -1;
    juce::String shownScale_;
    souqui::LicenceGate gate_{proc_.licence.manager(), "pads", "SouqSound Pads", souqui::kPadsTheme};
};
