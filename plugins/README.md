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

Done: profiles from the Lab (tone shelves and glue compressor), input/output
gain, momentary / short-term / integrated LUFS and true peak on the output.

Next: true-peak limiter with look-ahead (reported latency), mono bass and
width, "learn" mode that sets the gain to hit the profile's loudness target,
level-matched A/B, then account sign-in and licence.

## Licences

JUCE 8 is used under its commercial licence terms (the free Starter tier
applies below its revenue limit; check juce.com before the first sale).
The VST3 SDK is MIT-licensed since October 2025.
