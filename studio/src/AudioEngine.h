// SouqSound Studio's engine: plays the song, records, mixes and exports.
//
// One audio callback renders every track in turn: its clips (audio, or MIDI into its
// instrument), the live input when the track is armed and monitored, its plugin chain,
// a delay that lines it up with the slowest track (plugin latency compensation), then
// volume and pan; the sum goes through the master plugins and the master volume. The
// export runs exactly the same code offline, block by block, without the metronome.
//
// Threads: every public method is for the message thread. The audio thread only
// try-locks the song while the message thread changes its structure (that block is
// then silent), and writes recordings through lock-free FIFOs.
#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

#include <juce_audio_devices/juce_audio_devices.h>

#include "Song.h"
#include "SouqPlugins.h"

namespace souqstudio {

class AudioEngine : public juce::AudioIODeviceCallback, private juce::MidiInputCallback {
public:
    explicit AudioEngine(PluginHost& host);
    ~AudioEngine() override;

    // ---- device. Without one (tests), call prepare() and processBlock() directly.
    juce::String openDevice(const juce::XmlElement* savedState = nullptr);
    juce::AudioDeviceManager& devices() { return devices_; }
    void prepare(double sampleRate, int blockSize);
    double sampleRate() const { return sampleRate_; }
    int blockSize() const { return blockSize_; }

    // ---- the song
    Song& song() { return *song_; }
    void newSong(const juce::String& name);   // a voice track and a Keys track
    void setSong(std::unique_ptr<Song> song); // e.g. one loaded from a file
    std::function<void()> onSongReplaced;
    std::function<void()> onSongEdited;       // any structural change

    // ---- tracks, plugins, clips
    Track* addTrack(TrackKind kind, const juce::String& name);
    Track* addInstrumentTrack(const juce::PluginDescription& instrument, juce::String& error);
    void removeTrack(int trackId);
    bool insertPlugin(Track& track, const juce::PluginDescription& desc, int index, juce::String& error);
    bool insertMasterPlugin(const juce::PluginDescription& desc, juce::String& error);
    void removePlugin(Track* track, int index);  // track == nullptr: master
    void movePlugin(Track* track, int from, int to);
    std::unique_ptr<juce::AudioPluginInstance> createPlugin(const juce::PluginDescription& desc, juce::String& error);
    bool importAudio(Track& track, const juce::File& file, double at, juce::String& error);
    void addClip(Track& track, Clip clip);
    void removeClip(Track& track, int index);
    void moveClip(Track& track, int index, double newStart, Track* toTrack = nullptr);
    void edit(const std::function<void(Song&)>& change);  // any other change, under the lock

    // ---- transport
    void play();
    void stop();
    void record();  // starts playing and records every armed track
    bool isPlaying() const { return playing_.load(); }
    bool isRecording() const { return recording_.load(); }
    double position() const;
    void setPosition(double seconds);
    std::function<void()> onRecordingAdded;  // after stop(), when the takes became clips

    // ---- live MIDI: the computer's MIDI keyboards play this instrument track
    void setMidiTarget(int trackId) { midiTarget_.store(trackId); }
    int midiTarget() const { return midiTarget_.load(); }
    juce::MidiMessageCollector& liveMidi() { return liveMidi_; }

    // ---- processing (audio thread, or the tests)
    void processBlock(const float* const* inputs, int numInputs, float* const* outputs, int numOutputs, int numSamples);

    // ---- export: the whole song plus `tail` seconds, to WAV, at the engine's rate
    bool exportWav(const juce::File& file, int bitDepth, juce::String& error, std::atomic<float>* progress = nullptr,
                   double tailSeconds = 2.0);

    // reports, for the window's status line
    juce::String lastError;

private:
    // AudioIODeviceCallback
    void audioDeviceIOCallbackWithContext(const float* const* inputs, int numInputs, float* const* outputs,
                                          int numOutputs, int numSamples,
                                          const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart(juce::AudioIODevice* device) override;
    void audioDeviceStopped() override {}
    // MidiInputCallback
    void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& m) override;

    void preparePlugin(juce::AudioPluginInstance& p, TrackKind kind) const;
    void prepareSong(Song& s);
    void updateCompensation();
    void allocateTrackState();
    void renderTrack(Track& t, int64_t pos, int numSamples, const float* const* inputs, int numInputs, bool live,
                     bool anySolo);
    void readClips(Track& t, int64_t pos, int numSamples, juce::AudioBuffer<float>& out, juce::MidiBuffer& midi);
    void addMetronome(float* const* outputs, int numOutputs, int64_t pos, int numSamples);
    void startRecordings();
    void finishRecordings();

    PluginHost& host_;
    juce::AudioDeviceManager devices_;
    double sampleRate_ = 48000.0;
    int blockSize_ = 512;

    std::unique_ptr<Song> song_;
    juce::CriticalSection lock_;  // structure of the song; the audio thread only try-locks

    // transport
    std::atomic<bool> playing_{false}, recording_{false}, rendering_{false}, flushNotes_{false};
    std::atomic<int64_t> position_{0};  // samples
    int64_t recordStart_ = 0;
    double metronomePhase_ = 0.0;
    int metronomeLeft_ = 0;
    float metronomeFreq_ = 1000.0f;

    // per-track state of the audio thread, sized at prepare / when tracks change
    struct TrackState {
        int trackId = 0;
        juce::AudioBuffer<float> buffer;
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> delay;  // compensation delay line
        int delayWrite = 0;
        float gainL = 0.0f, gainR = 0.0f;  // last gains, ramped to the new ones
    };
    std::vector<std::unique_ptr<TrackState>> states_;
    juce::AudioBuffer<float> mix_;
    float masterGain_ = 1.0f;
    TrackState* stateFor(int trackId);

    // recording
    struct Take {
        int trackId = 0;
        bool midi = false;
        juce::File file;
        std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer;
        std::vector<std::pair<double, juce::MidiMessage>> events;  // seconds from the record start
        std::atomic<int> numEvents{0};
    };
    std::vector<std::unique_ptr<Take>> takes_;
    juce::TimeSliceThread writerThread_{"SouqSound Studio recorder"};
    int64_t recordLatency_ = 0;       // input + output latency of the device
    int64_t recordLatencyTotal_ = 0;  // ... plus the plugins', removed from the takes

    // live MIDI
    juce::MidiMessageCollector liveMidi_;
    std::atomic<int> midiTarget_{0};
    juce::MidiBuffer liveBlock_;
    std::vector<float> zeros_;
};

}  // namespace souqstudio
