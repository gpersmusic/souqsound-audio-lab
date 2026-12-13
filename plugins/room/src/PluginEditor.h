#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "SouqLicenseUI.h"
#include "SouqLook.h"

class RoomEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit RoomEditor(RoomProcessor&);
    ~RoomEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void openFile();
    juce::Rectangle<int> curveArea() const { return {20, 140, 620, 300}; }

    RoomProcessor& proc_;
    souqui::Look look_{souqui::kRoomTheme};
    juce::TextButton load_, clear_;
    juce::ToggleButton bypass_, offline_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassA_, offlineA_;
    souqui::Knob amount_;
    juce::Label status_;
    std::unique_ptr<juce::FileChooser> chooser_;
    souq::RoomProfile shown_;
    bool offlineShown_ = false;
    souqui::LicenceGate gate_{proc_.licence.manager(), "room", "SouqSound Room", souqui::kRoomTheme};
};
