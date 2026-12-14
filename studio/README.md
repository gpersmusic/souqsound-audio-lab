# SouqSound Studio

A desktop DAW, included from the Artist plan, where artists record, use the SouqSound plugins as one unit, and
(phase 3) publish their song straight to the stores with their SouqSound subscription.

## What is in the MVP

- Audio tracks (record from the audio input, drop WAV/AIFF/FLAC/MP3 files) and
  instrument tracks (record from a MIDI keyboard or the on-screen keyboard, double-click
  for an empty 2-bar MIDI clip).
- The 10 SouqSound plugins are **built into the app**: Keys, Beats, Strings, Chop, Synth,
  Pads (instruments) and Vocal Styles, Mix Doctor, Master, Room (effects). No install
  or scan needed. Any other VST3/AU on the computer can be scanned and used too.
- Per-track volume, pan, mute, solo, arm and meter; effect rack per track and on the master.
- Clips can be moved (snap to the beat, Shift for free), moved to another track, deleted.
- Tempo, metronome, undo/redo, songs saved as `.souqsong` in `Documents/SouqSound Studio`.
  Imported audio is copied next to the song so a song folder is self-contained.
- Export to WAV (24-bit, 48 kHz, master plugins included).
- The "Publier" button is there but disabled: distribution is phase 3.

## Architecture

| Layer | Code |
| --- | --- |
| Audio engine (playback, recording, plugin hosting, rendering, edit file) | [Tracktion Engine](https://github.com/Tracktion/tracktion_engine) (pinned `develop` commit, v3.5) |
| Framework | JUCE 9 |
| SouqSound plugins as built-in processors | `src/SouqPlugins.*` (each plugin's `PluginProcessor.cpp` compiled into the app, wrapped as an `AudioPluginInstance` with the "SouqSound" format) |
| Song model on top of Tracktion (tracks, rack, export, recording) | `src/StudioEngine.*` |
| Interface | `src/MainComponent.cpp`, `src/TrackViews.cpp`, `src/StudioUI.h` (theme shared with the plugins: `plugins/common/SouqUI.h`) |
| Headless tests | `tests/StudioTests.cpp` |

The plugins still check the user's SouqSound licence, exactly as in a DAW. Build with
`-DSOUQ_CHECK_LICENCES=OFF` for a development build where they play without signing in
(the tests use this).

## Build

```sh
cmake -S studio -B studio/build -DCMAKE_BUILD_TYPE=Release
cmake --build studio/build --config Release --parallel 4 --target SouqSoundStudio
```

JUCE and Tracktion Engine are downloaded by CMake. On Linux install first:
`libasound2-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxext-dev libxi-dev libxcomposite-dev libfreetype-dev libfontconfig1-dev libgl-dev`.

Tests (render real audio through the engine, no sound card needed):

```sh
cmake -S studio -B studio/build-tests -DCMAKE_BUILD_TYPE=Release -DSOUQ_CHECK_LICENCES=OFF
cmake --build studio/build-tests --target souq_studio_tests
./studio/build-tests/souq_studio_tests_artefacts/Release/souq_studio_tests   # Linux: xvfb-run -a ...
```

CI: `.github/workflows/studio.yml` builds and tests on Windows, macOS (universal) and Linux
and uploads the unsigned app.

## Licences

- **Tracktion Engine** is GPLv3 or commercial. SouqSound Studio is closed source, so it
  needs the Tracktion commercial licence (free tier below a revenue threshold, then paid)
  before the first public release.
- **JUCE 9**: same terms as JUCE 8 (free Starter tier under the revenue limit).

## Next phases

1. Piano roll, automation, more editing (split, fades, loop).
2. Signed installers (Windows signing, macOS notarisation).
3. "Publier": send the exported master and metadata to the distribution partner for
   subscribers (Artist / Professional plans).
