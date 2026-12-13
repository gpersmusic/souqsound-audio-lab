#pragma once

#include <functional>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "SouqInstrument.h"
#include "SouqLicenseUI.h"
#include "SouqLook.h"

// The sound's waveform with its cuts: click a slice to edit it, drag a cut to move it
class WaveView : public juce::Component {
public:
    explicit WaveView(ChopProcessor& p) : proc_(p) {}
    void paint(juce::Graphics&) override;
    void resized() override { refresh(); }
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void refresh();
    std::function<void(int)> onSelect;
    int selected = 0, playhead = -1;

private:
    int xOf(int sample) const;
    int sampleOf(int x) const;
    int cutNear(int x) const;
    ChopProcessor& proc_;
    std::vector<float> peaks_;
    std::vector<souq::ChopSlice> slices_;
    int frames_ = 0, dragging_ = -1;
};

class ChopEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer {
public:
    explicit ChopEditor(ChopProcessor&);
    ~ChopEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    bool isInterestedInFileDrag(const juce::StringArray&) override { return true; }
    void filesDropped(const juce::StringArray& files, int, int) override;

private:
    void timerCallback() override;
    void select(int slice);
    void pushSlice();
    void load(const juce::File& f);
    void toggle(const char* id);

    ChopProcessor& proc_;
    souqui::Look look_{souqui::kChopTheme};
    WaveView wave_{proc_};
    juce::TextButton load_, pads_, keys_, formant_, gate_, reverse_;
    juce::ComboBox slicing_, maqam_, tonic_, keysSlice_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> slicingA_, maqamA_, tonicA_, keysSliceA_;
    juce::Slider sensitivity_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sensitivityA_;
    std::array<juce::Slider, 4> sliceKnobs_;
    std::array<juce::Label, 4> sliceLabels_;
    std::array<souqui::Knob, 4> knobs_;
    souqui::InstrumentKeyboard keyboard_{proc_.keyboard, souqui::kChopTheme};
    std::unique_ptr<juce::FileChooser> chooser_;
    juce::String message_;
    int shownVersion_ = -1, selected_ = 0;
    souqui::LicenceGate gate{proc_.licence.manager(), "chop", "SouqSound Chop", souqui::kChopTheme};
};
