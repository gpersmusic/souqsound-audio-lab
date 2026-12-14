// The studio's model: one Tracktion Engine and the song (a Tracktion Edit) being made.
// Everything the window does to a song goes through here, so the headless tests drive
// exactly the same code.
#pragma once

#include <atomic>
#include <functional>
#include <memory>

#include <tracktion_engine/tracktion_engine.h>

namespace souqstudio {

namespace te = tracktion;

// Songs are folders: "<Documents>/SouqSound Studio/<name>/<name>.souqsong" (a Tracktion
// Edit), recordings beside the song file.
inline constexpr const char* kSongExtension = ".souqsong";
juce::File songsFolder();
juce::File newSongFile(const juce::String& name);

enum class TrackKind { audio, instrument };

class StudioEngine {
public:
    // `ui` gives Tracktion the plugin windows and messages of the application;
    // nullptr in the tests. `hostedDevice`: instead of the computer's sound card, the
    // engine is fed by hand through te::HostedAudioDeviceInterface (headless tests:
    // one input, two outputs, 48 kHz, 512 samples, a single MIDI input).
    explicit StudioEngine(std::unique_ptr<te::UIBehaviour> ui = {}, bool hostedDevice = false);
    ~StudioEngine();

    te::Engine& engine() { return *engine_; }
    te::Edit& edit() { return *edit_; }
    bool hasSong() const { return edit_ != nullptr; }
    juce::File songFile() const;
    juce::String songName() const;

    // ---- song files
    void newSong(const juce::File& file);  // a voice track and a Keys track to start with
    void newEmptySong(const juce::File& file);
    bool openSong(const juce::File& file, juce::String& error);
    bool save();
    bool saveAs(const juce::File& file);
    std::function<void()> onSongChanged;  // after new / open

    // ---- tracks
    te::AudioTrack* addAudioTrack(const juce::String& name = {});
    te::AudioTrack* addInstrumentTrack(const juce::PluginDescription& instrument, const juce::String& name = {});
    te::AudioTrack* addSouqInstrumentTrack(const juce::String& souqId);
    void deleteTrack(te::AudioTrack& track);
    static TrackKind kindOf(te::AudioTrack& track);
    juce::Array<te::AudioTrack*> tracks() const;

    // ---- plugins (an effect goes before the track's volume and meter)
    te::Plugin::Ptr insertPlugin(te::AudioTrack& track, const juce::PluginDescription& desc, int index = -1);
    te::Plugin::Ptr insertMasterPlugin(const juce::PluginDescription& desc);
    static juce::Array<te::Plugin*> userPlugins(te::PluginList& list);  // without volume / meter

    // ---- clips
    te::WaveAudioClip::Ptr importAudio(te::AudioTrack& track, const juce::File& file, te::TimePosition at);
    te::MidiClip::Ptr addMidiClip(te::AudioTrack& track, te::TimeRange range);

    // ---- recording: an armed audio track records the first audio input, an armed
    // instrument track records the MIDI keyboards. The selected instrument track also
    // plays what comes in from the MIDI keyboards.
    void setArmed(te::AudioTrack& track, bool armed);
    bool isArmed(te::AudioTrack& track) const;
    void setMidiFocus(te::AudioTrack* track);
    void togglePlay();
    void toggleRecord();
    void stop();

    // ---- export: the whole song, master plugins included, to WAV
    bool exportWav(const juce::File& file, juce::String& error, std::atomic<float>* progress = nullptr, int bitDepth = 24,
                   double sampleRate = 48000.0, double tailSeconds = 2.0);
    te::TimeRange songRange(double tailSeconds = 2.0) const;

private:
    void attachSong(std::unique_ptr<te::Edit> edit);
    std::unique_ptr<te::Edit> makeEdit(const juce::ValueTree& state, te::ProjectItemID id, const juce::File& file);
    void prepareInputs();
    te::InputDeviceInstance* firstAudioInput() const;
    juce::Array<te::InputDeviceInstance*> midiInputs() const;

    std::unique_ptr<te::Engine> engine_;
    std::unique_ptr<te::Edit> edit_;
    std::shared_ptr<juce::File> songFile_ = std::make_shared<juce::File>();
    te::EditItemID midiFocus_;

    // MIDI keyboards appear a moment after start-up, or when plugged in: enable them and
    // point them at the selected instrument track
    struct DeviceWatcher : juce::ChangeListener {
        StudioEngine& owner;
        explicit DeviceWatcher(StudioEngine& o) : owner(o) {}
        void changeListenerCallback(juce::ChangeBroadcaster*) override { owner.devicesChanged(); }
    };
    std::unique_ptr<DeviceWatcher> deviceWatcher_;
    void devicesChanged();
};

}  // namespace souqstudio
