// The studio's window: transport bar, tracks with their clips, the selected track's
// plugins, the master bus and an on-screen keyboard. Everything it changes goes through
// StudioEngine or Tracktion's model; it redraws from the model.
#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include "SouqLook.h"
#include "StudioEngine.h"

namespace souqstudio {

class MainComponent;

// Colours of the studio, from the plugins' emerald theme
inline const souqui::Theme& studioTheme() { return souqui::kMasterTheme; }
inline const juce::Colour kPanel{0xff0b1a14}, kPanelDark{0xff06110c}, kLane{0xff0e2019}, kRecord{0xffef4b4b};

// ------------------------------------------------------------------ plugin windows
// Tracktion asks for plugin windows through its UIBehaviour
class PluginWindow : public juce::DocumentWindow {
public:
    explicit PluginWindow(te::Plugin& plugin);
    ~PluginWindow() override;
    static std::unique_ptr<juce::Component> create(te::Plugin& plugin);

private:
    void closeButtonPressed() override { plugin_.windowState->closeWindowExplicitly(); }
    void moved() override;
    te::Plugin& plugin_;
    std::unique_ptr<te::Plugin::EditorComponent> editor_;
};

class StudioUIBehaviour : public te::UIBehaviour {
public:
    std::unique_ptr<juce::Component> createPluginWindow(te::PluginWindowState& state) override;
    void recreatePluginWindowContentAsync(te::Plugin& p) override;
    void showWarningAlert(const juce::String& title, const juce::String& message) override;
    void showWarningMessage(const juce::String& message) override;
    void showInfoMessage(const juce::String& message) override;
    void runTaskWithProgressBar(te::ThreadPoolJobWithProgress& task) override;
    std::function<void(const juce::String&)> onStatus;
};

// ------------------------------------------------------------------ arrangement
struct TimeScale {
    double pixelsPerSecond = 60.0;
    double xFor(double seconds) const { return seconds * pixelsPerSecond; }
    double secondsAt(double x) const { return juce::jmax(0.0, x / pixelsPerSecond); }
};

class ClipView : public juce::Component {
public:
    ClipView(MainComponent& main, te::Clip& clip);
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    te::Clip::Ptr clip;

private:
    MainComponent& main_;
    std::unique_ptr<te::SmartThumbnail> thumbnail_;
    double dragStart_ = 0.0;
    bool dragging_ = false;
};

class TrackLane : public juce::Component, public juce::FileDragAndDropTarget {
public:
    TrackLane(MainComponent& main, te::AudioTrack& track);
    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;
    void rebuildClips();
    te::AudioTrack::Ptr track;

private:
    MainComponent& main_;
    juce::OwnedArray<ClipView> clips_;
};

class TrackHeader : public juce::Component, private juce::Timer {
public:
    TrackHeader(MainComponent& main, te::AudioTrack& track);
    ~TrackHeader() override;
    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    te::AudioTrack::Ptr track;

private:
    void timerCallback() override;
    MainComponent& main_;
    juce::Label name_;
    juce::TextButton arm_{"R"}, mute_{"M"}, solo_{"S"};
    juce::Slider volume_{juce::Slider::LinearHorizontal, juce::Slider::NoTextBox};
    juce::Slider pan_{juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox};
    te::LevelMeasurer::Client meter_;
    float level_[2]{-100.0f, -100.0f};
};

class Ruler : public juce::Component {
public:
    explicit Ruler(MainComponent& main) : main_(main) {}
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;

private:
    MainComponent& main_;
};

// the lanes, the ruler and the playhead, scrolled together
class Arrangement : public juce::Component {
public:
    explicit Arrangement(MainComponent& main) : main_(main) {}
    void paintOverChildren(juce::Graphics& g) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override;

private:
    MainComponent& main_;
};

// ------------------------------------------------------------------ rack
// The selected track's instrument and effects, and the master bus
class RackPanel : public juce::Component {
public:
    explicit RackPanel(MainComponent& main);
    void paint(juce::Graphics& g) override;
    void resized() override;
    void rebuild();

private:
    juce::TextButton& addSlot(te::Plugin* plugin, te::PluginList* list, bool instrument);
    void showAddMenu(te::PluginList& list, bool master);
    MainComponent& main_;
    juce::OwnedArray<juce::TextButton> trackSlots_, masterSlots_;
    juce::TextButton addEffect_{"+ Effet"}, addMaster_{"+ Effet master"};
    juce::Label trackTitle_, masterTitle_;
    juce::Slider masterVolume_{juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight};
};

// ------------------------------------------------------------------ main
class MainComponent : public juce::Component,
                      private juce::Timer,
                      private juce::ValueTree::Listener,
                      private juce::AsyncUpdater {
public:
    MainComponent(StudioEngine& studio, StudioUIBehaviour& ui);
    ~MainComponent() override;
    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;

    StudioEngine& studio;
    TimeScale scale;
    te::AudioTrack* selectedTrack() const;
    void selectTrack(te::AudioTrack* t);
    te::Clip* selectedClip() const { return selectedClip_.get(); }
    void selectClip(te::Clip* c);
    void setStatus(const juce::String& text);
    void songStructureChanged() { triggerAsyncUpdate(); }
    void layoutArrangement();
    int laneHeight() const { return 76; }
    double visibleSongLength() const;

    // file actions
    void newSong();
    void openSong();
    void saveSongAs();
    void exportSong();
    void showAudioSettings();
    void showAddTrackMenu();

private:
    void timerCallback() override;
    void handleAsyncUpdate() override;
    void valueTreeChildAdded(juce::ValueTree&, juce::ValueTree&) override { triggerAsyncUpdate(); }
    void valueTreeChildRemoved(juce::ValueTree&, juce::ValueTree&, int) override { triggerAsyncUpdate(); }
    void valueTreeChildOrderChanged(juce::ValueTree&, int, int) override { triggerAsyncUpdate(); }
    void valueTreePropertyChanged(juce::ValueTree&, const juce::Identifier&) override { repaintSoon_ = true; }
    void rebuildTracks();
    void attachToSong();
    void updateTransportButtons();

    StudioUIBehaviour& ui_;
    std::unique_ptr<juce::FileChooser> chooser_;

    // transport bar
    juce::TextButton home_{"|<"}, play_{"Lecture"}, record_{"Enregistrer"}, metronome_{"Clic"};
    juce::Slider tempo_{juce::Slider::IncDecButtons, juce::Slider::TextBoxLeft};
    juce::Label time_, songName_, status_;
    juce::TextButton newSong_{"Nouvelle"}, open_{"Ouvrir"}, save_{"Sauver"}, export_{"Exporter WAV"},
        publish_{"Publier"}, audio_{"Audio"}, addTrack_{"+ Piste"};

    // arrangement
    juce::Component headerColumn_;
    juce::Viewport headerViewport_;
    juce::OwnedArray<TrackHeader> headers_;
    juce::Viewport viewport_;
    Arrangement arrangement_{*this};
    Ruler ruler_{*this};
    juce::OwnedArray<TrackLane> lanes_;

    RackPanel rack_{*this};
    std::unique_ptr<juce::MidiKeyboardComponent> keyboard_;

    te::EditItemID selectedTrackId_;
    te::Clip::Ptr selectedClip_;
    juce::ValueTree watchedState_;
    bool repaintSoon_ = false;
    bool exporting_ = false;
};

}  // namespace souqstudio
