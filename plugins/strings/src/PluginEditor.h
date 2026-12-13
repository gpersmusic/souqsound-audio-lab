#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "SouqInstrument.h"
#include "SouqLicenseUI.h"
#include "SouqLook.h"

class StringsEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit StringsEditor(StringsProcessor&);
    ~StringsEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    juce::String scaleText() const;

    StringsProcessor& proc_;
    souqui::Look look_{souqui::kStringsTheme};
    souqui::PresetBar presets_{proc_};
    std::array<juce::TextButton, 4> models_;
    juce::ComboBox maqam_, tonic_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> maqamA_, tonicA_;
    std::array<souqui::Knob, 9> knobs_;
    souqui::InstrumentKeyboard keys_{proc_.keyboard, souqui::kStringsTheme};
    int shownModel_ = -1, shownProgram_ = -1;
    juce::String shownScale_;
    souqui::LicenceGate gate_{proc_.licence.manager(), "strings", "SouqSound Strings", souqui::kStringsTheme};
};
