#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "SouqLicenseUI.h"
#include "SouqLook.h"

// One card of a style proposed by Learn: its name, how well it fits, why. Click: apply.
class SuggestionCard : public juce::Component {
public:
    std::function<void()> onClick;
    void set(int style, double match, juce::String why, bool current);
    void clear() { style_ = -1; repaint(); }
    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override { if (style_ >= 0 && onClick) onClick(); }
    void mouseEnter(const juce::MouseEvent&) override { hover_ = true; repaint(); }
    void mouseExit(const juce::MouseEvent&) override { hover_ = false; repaint(); }
    int style() const { return style_; }

private:
    int style_ = -1;
    double match_ = 0;
    juce::String why_;
    bool current_ = false, hover_ = false;
};

class VocalEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit VocalEditor(VocalProcessor&);
    ~VocalEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void showProfile();
    juce::Rectangle<int> learnArea() const { return {20, 76, 310, 300}; }
    juce::Rectangle<int> pitchArea() const { return {20, 388, 310, 200}; }
    juce::Rectangle<int> suggestArea() const { return {345, 76, 575, 186}; }
    juce::Rectangle<int> knobArea() const { return {345, 316, 575, 272}; }

    VocalProcessor& proc_;
    souqui::Look look_{souqui::kVocalTheme};
    juce::TextButton learn_;
    std::array<SuggestionCard, 3> cards_;
    juce::OwnedArray<juce::TextButton> styles_;
    juce::ComboBox key_, scale_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> keyA_, scaleA_;
    juce::Label keyL_, scaleL_, tempo_;
    std::array<souqui::Knob, 8> knobs_;
    float hz_ = 0, target_ = 0, cents_ = 0, progress_ = 0;
    bool learning_ = false;
    int style_ = -1;
    juce::String heard_;
    souqui::LicenceGate gate_{proc_.licence.manager(), "vocal_styles", "SouqSound Vocal Styles", souqui::kVocalTheme};
};
