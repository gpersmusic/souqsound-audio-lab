#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "SouqInstrument.h"
#include "SouqLicenseUI.h"
#include "SouqLook.h"

class KeysEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit KeysEditor(KeysProcessor&);
    ~KeysEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    juce::String scaleText() const;

    KeysProcessor& proc_;
    souqui::Look look_{souqui::kKeysTheme};
    souqui::PresetBar presets_{proc_};
    std::array<juce::TextButton, 4> models_;
    juce::ComboBox maqam_, tonic_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> maqamA_, tonicA_;
    std::array<souqui::Knob, 9> knobs_;
    souqui::InstrumentKeyboard keys_{proc_.keyboard, souqui::kKeysTheme};
    int shownModel_ = -1, shownProgram_ = -1;
    juce::String shownScale_;
    souqui::LicenceGate gate_{proc_.licence.manager(), "keys", "SouqSound Keys", souqui::kKeysTheme};
};
