#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "SouqInstrument.h"
#include "SouqLicenseUI.h"
#include "SouqLook.h"

// A pad that plays its drum while pressed and lights up when the groove hits it
class BeatPad : public juce::Component {
public:
    BeatPad(BeatsProcessor& p, int pad, juce::String name) : proc_(p), pad_(pad), name_(std::move(name)) {}
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    float shown = 0.0f;

private:
    BeatsProcessor& proc_;
    int pad_;
    juce::String name_;
};

// The groove's pattern, one row per pad, with the step that is playing
class StepGrid : public juce::Component {
public:
    explicit StepGrid(BeatsProcessor& p) : proc_(p) {}
    void paint(juce::Graphics&) override;
    int shownStep = -1, shownGroove = -1;

private:
    BeatsProcessor& proc_;
};

class BeatsEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit BeatsEditor(BeatsProcessor&);
    ~BeatsEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    BeatsProcessor& proc_;
    souqui::Look look_{souqui::kBeatsTheme};
    souqui::PresetBar presets_{proc_};
    std::vector<std::unique_ptr<BeatPad>> pads_;
    StepGrid grid_{proc_};
    juce::ComboBox groove_, maqam_, tonic_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> grooveA_, maqamA_, tonicA_;
    juce::TextButton play_;
    juce::Slider tempo_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> tempoA_;
    std::array<souqui::Knob, 9> knobs_;
    std::array<juce::Slider, souq::kBeatsPads> levels_;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, souq::kBeatsPads> levelsA_;
    int shownProgram_ = -1;
    bool shownHost_ = false;
    souqui::LicenceGate gate_{proc_.licence.manager(), "beats", "SouqSound Beats", souqui::kBeatsTheme};
};
