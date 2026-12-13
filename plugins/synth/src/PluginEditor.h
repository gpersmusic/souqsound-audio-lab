#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "SouqInstrument.h"
#include "SouqLicenseUI.h"
#include "SouqLook.h"

class SynthEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit SynthEditor(SynthProcessor&);
    ~SynthEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    SynthProcessor& proc_;
    souqui::Look look_{souqui::kSynthTheme};
    souqui::PresetBar presets_{proc_};
    std::array<souqui::Knob, 4> macros_;
    std::array<souqui::Knob, 14> knobs_;
    std::array<souqui::Knob, 2> playKnobs_;
    juce::ComboBox maqam_, tonic_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> maqamA_, tonicA_;
    juce::TextButton poly_, mono_;
    souqui::InstrumentKeyboard keys_{proc_.keyboard, souqui::kSynthTheme};
    int shownProgram_ = -1;
    juce::String shownStyle_;
    souqui::LicenceGate gate_{proc_.licence.manager(), "synth", "SouqSound Synth", souqui::kSynthTheme};
};
