// The song being made: tracks, their clips and plugins, the master bus.
//
// Times are in seconds on the timeline. The audio thread reads the song while it plays;
// the window changes it only through AudioEngine, which takes its lock for anything that
// changes its structure (tracks, clips, plugin lists). Values the user moves all the time
// (volume, pan, mute...) are atomics and need no lock.
#pragma once

#include <atomic>
#include <memory>
#include <vector>

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>

namespace souqstudio {

enum class TrackKind { audio, instrument };

// An audio file decoded once, at the engine's sample rate, always two channels.
struct AudioSource {
    juce::File file;
    juce::AudioBuffer<float> buffer;
    double sampleRate = 0.0;
    std::vector<float> peaks;  // max |x| per kPeakBlock samples, for drawing
    static constexpr int kPeakBlock = 256;

    double lengthSeconds() const { return sampleRate > 0 ? buffer.getNumSamples() / sampleRate : 0.0; }
};
using AudioSourcePtr = std::shared_ptr<const AudioSource>;

// Decodes `file` and resamples it to `sampleRate`. Returns nullptr (and `error`) if the
// file cannot be read.
AudioSourcePtr loadAudioSource(const juce::File& file, double sampleRate, juce::String& error);

struct Clip {
    juce::String name;
    double start = 0.0;   // on the timeline
    double length = 0.0;
    double offset = 0.0;  // audio: where the clip starts in its file
    float gain = 1.0f;
    AudioSourcePtr audio;             // audio clip, or
    juce::MidiMessageSequence midi;   // instrument clip: times from the clip's start

    bool isMidi() const { return audio == nullptr; }
    double end() const { return start + length; }
};

struct Track {
    int id = 0;
    juce::String name;
    TrackKind kind = TrackKind::audio;
    juce::Colour colour;

    std::atomic<float> volumeDb{0.0f};
    std::atomic<float> pan{0.0f};  // -1 left .. +1 right
    std::atomic<bool> mute{false}, solo{false}, armed{false}, monitor{false};
    std::atomic<int> inputChannel{0};  // first device input recorded by an audio track

    // instrument tracks: plugins[0] is the instrument; then the effects, in order
    std::vector<std::unique_ptr<juce::AudioPluginInstance>> plugins;
    std::vector<Clip> clips;

    // levels after the fader, for the meters (written by the audio thread)
    std::atomic<float> peakL{0.0f}, peakR{0.0f};
    // delay that lines this track up with the track whose plugins are the slowest
    std::atomic<int> compensation{0};

    int latencySamples() const;
};

struct Song {
    juce::String name;
    juce::File file;  // empty until saved

    std::atomic<double> bpm{90.0};
    std::atomic<int> beatsPerBar{4};
    std::atomic<bool> metronome{true};
    std::atomic<float> masterVolumeDb{0.0f};
    std::atomic<float> masterPeakL{0.0f}, masterPeakR{0.0f};

    std::vector<std::unique_ptr<Track>> tracks;
    std::vector<std::unique_ptr<juce::AudioPluginInstance>> masterPlugins;
    int nextTrackId = 1;

    double lengthSeconds() const;  // end of the last clip
    Track* findTrack(int id) const;
    juce::File recordingsFolder() const;  // beside the song file
};

juce::Colour trackColour(int index);

}  // namespace souqstudio
