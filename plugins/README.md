# SouqSound plugins

Real-time versions of the Lab's processing, for any DAW (VST3, AU on macOS,
AAX later). Plan: see the "Plugin VST SouqSound Audio Lab" study.

```
plugins/
  dsp/       real-time DSP in C++17, no JUCE dependency: RBJ EQ and shelves,
             Butterworth filters, stereo-linked compressor, BS.1770 loudness
             meter, true-peak meter. Same designs as packages/dsp.
  tools/     souq_dsp_cli, used by the tests to run the C++ DSP on raw files
  tests/     concordance tests: the C++ output must match packages/dsp
  master/    SouqSound Master (JUCE 8)
```

## Build

```
# DSP + test tool only
cmake -S plugins -B plugins/build && cmake --build plugins/build
SOUQ_DSP_CLI=plugins/build/souq_dsp_cli python -m pytest plugins/tests

# plugins (downloads JUCE 8)
cmake -S plugins -B plugins/build -DSOUQ_PLUGINS=ON
cmake --build plugins/build --config Release
# macOS universal: add -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
```

The `Plugins` GitHub workflow builds macOS (VST3 + AU, universal), Windows and
Linux (VST3), validates each with pluginval and uploads them as unsigned
artifacts. Signing (Apple Developer ID + notarisation, Windows code signing)
and installers come with the first public beta.

## Status of SouqSound Master

Chain (shared with the test tool in `dsp/master_chain`): input trim -> DC
removal -> 25 Hz high-pass -> mono bass / width -> glue compressor -> tone
shelves -> loudness gain -> look-ahead true-peak limiter, with the Lab's
profiles.

- The limiter computes the same gain as one pass of the Lab's offline limiter
  (tested to 1e-7). The BS.1770 true peak stays at the ceiling; the stricter 8x
  estimate can read about 0.2 dB higher, which the offline limiter removes by
  re-running the file, something a stream cannot do. Latency: 25 samples plus
  the 1.5 ms look-ahead, reported to the host.
- Mono bass uses a Linkwitz-Riley crossover (same magnitude as the Lab's
  zero-phase filter) applied to mid and side alike, so the image does not move.
- "Learn": play the song, stop learning, and the trim and loudness gain are set
  from what was measured (input, before and after the limiter). The output is
  within 0.5 LU of the profile's target after two or three passes, from quiet,
  normal or hot mixes (`test_learn_reaches_the_target_in_three_passes`).
- Level-matched A/B, delayed by the same latency.

Next: account sign-in and licence (Master SE for the Artist plan), then Room
and Mix Doctor.

## Licences

JUCE 8 is used under its commercial licence terms (the free Starter tier
applies below its revenue limit; check juce.com before the first sale).
The VST3 SDK is MIT-licensed since October 2025.
