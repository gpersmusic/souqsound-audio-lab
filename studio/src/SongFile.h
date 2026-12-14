// Songs on disk: "<name>.souqsong", an XML file beside the song's recordings.
// Plugins are stored with their description and their own state; audio clips point to
// their file, relative to the song's folder when it is inside it.
#pragma once

#include "AudioEngine.h"

namespace souqstudio {

inline constexpr const char* kSongExtension = ".souqsong";

juce::File songsFolder();                            // Documents/SouqSound Studio
juce::File newSongFile(const juce::String& name);    // a new folder in songsFolder()

juce::ValueTree songToValueTree(Song& song, const juce::File& songFile);
bool saveSong(Song& song, const juce::File& file, juce::String& error);  // sets song.file

// Builds a song from a file. Plugins or audio files that cannot be found are reported in
// `warnings` and left out; the song still opens.
std::unique_ptr<Song> loadSong(const juce::File& file, AudioEngine& engine, juce::StringArray& warnings,
                               juce::String& error);

}  // namespace souqstudio
