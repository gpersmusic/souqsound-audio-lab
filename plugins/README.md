# SouqSound plugins

Real-time versions of the Lab's processing, for any DAW (VST3, AU on macOS,
AAX later). Plan: see the "Plugin VST SouqSound Audio Lab" study.

```
plugins/
  dsp/         real-time DSP in C++17, no JUCE dependency: RBJ EQ and shelves,
               Butterworth filters, stereo-linked compressor, BS.1770 loudness
               meter, true-peak meter, Mix Doctor analysis and rules, room
               correction, vocal chain. Same designs as packages/dsp.
  tools/       souq_dsp_cli, used by the tests to run the C++ DSP on raw files
  tests/       concordance tests: the C++ output must match packages/dsp
  common/      shared look of the plugins (emerald palette, knobs, French text)
  master/      SouqSound Master (JUCE 8)
  mixdoctor/   SouqSound Mix Doctor
  room/        SouqSound Room
  vocalstyles/ SouqSound Vocal Styles
  keys/        SouqSound Keys (instrument)
  beats/       SouqSound Beats (instrument)
  strings/     SouqSound Strings (instrument)
  chop/        SouqSound Chop (instrument)
  synth/       SouqSound Synth (instrument)
  pads/        SouqSound Pads (instrument)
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

## SouqSound Mix Doctor

On the master bus: Analyse, play the song, stop. The measurements of the Lab's
report (1/6-octave Welch spectrum, BS.1770 loudness and range, true peak, PLR,
correlations, DC, clipping, energy below 20 Hz) are accumulated on a worker
thread and `diagnose.py`'s rules run on them (`dsp/mix_analysis`). Findings
and their corrections match the Lab on the test mixes
(`test_mix_doctor_matches_lab`: band levels within 0.01 dB, same findings,
same bells and shelves). Resonances and sibilance, which need the whole file,
stay in the Lab. Each correction can be switched on; the chain runs in the
Lab's order with the same filters (`test_correction_chain_matches_lab`).

## SouqSound Room

Opens the Equalizer APO file that Room Calibration exports and applies its
left and right filters to the monitoring (`dsp/room_correction`, tested
against the Lab's filters to 1e-9). Amount 0-100 %. It bypasses itself
during an offline export (`isNonRealtime()`), unless switched off.

## SouqSound Vocal Styles

One plugin on the vocal track (`dsp/vocal`): pitch correction (YIN detection
within 3 cents, two-tap delay-line shifter, notes of a key and scale including
hijaz), high-pass, de-esser, presence and air, compressor, warmth, two
modulated doubles, a delay locked to the host tempo and a reverb. Seven styles
(Neon Night, Melodic Glide, Ad-lib Triplets, Wild Pitch, Gospel Bright, Late
Night R&B, Raï Street) set the knobs and the voicing behind them; the names
are descriptive and no artist's name or voice is used. Latency: 12.5 ms
(the shifter's half grain), reported to the host; the dry signal of the Mix
knob is delayed by the same amount.

## Instruments

The instruments share `dsp/maqam` (nine maqamat: the keys of the half-flat
degrees sound 50 cents low, e.g. Rast on C lowers E and B), `dsp/synth`
(band-limited oscillators, state-variable filter, envelopes, chorus) and
`common/SouqInstrument.h` (on-screen keyboard that marks the lowered keys,
preset bar, MIDI loop). Everything is synthesised: no samples.

**SouqSound Keys** (`dsp/keys`): organ (additive drawbars, percussion), electric
piano (two-operator FM with a tine), oriental lead (mono, glide, vibrato that
comes in after the attack) and accordion (detuned musette reeds, bellows
formant). Twelve presets, named after uses. `tests/test_instruments.py` checks
the tuning of every model to 5 cents, levels, release and glide.

**SouqSound Beats** (`dsp/beats`): ten synthesised pads (kick, 808, snare, clap,
closed and open hats, darbuka doum and tak, bendir with its snares, riq) and
eight grooves written from the darbuka's spoken rhythms (maqsoum, baladi,
saïdi, malfuf, chaabi 6/8, raï, trap, mahraganat). The grooves follow the host
transport; standalone, a Play button runs them at the plugin's tempo. The 808
plays the maqam's notes (MIDI 24 to 35) and glides from a sounding note to the
next. Notes: 36 kick, 37 808, 38 snare, 39 clap, 42 hat, 46 open hat, 47 doum,
48 tak, 50 bendir, 51 riq. Tests check each pad's level and tail, the 808's
tuning and glide, groove timing and swing.

**SouqSound Strings** (`dsp/strings`): plucked strings by physical modelling
(extended Karplus-Strong: a shaped pluck into a delay line with a damping
filter, Hermite fractional delay so every note is in tune, a few body
resonances). Oud (double courses, warm bowl), qanun (triple courses, long
ring), saz (metallic, octave string) and nylon guitar. Tremolo re-plucks a held
note with alternating strokes. Tests check the tuning of every model on
quarter tones to 5 cents, levels and release, tremolo rate and brightness.

**SouqSound Chop** (`dsp/chop`): a sampler. A sound (WAV, AIFF, FLAC, MP3, OGG,
up to 60 s, dropped on the window or loaded) is cut at its attacks or into 4,
8 or 16 equal parts; cuts can be dragged. Pads mode puts the slices on MIDI 36
upward; keys mode plays a slice (or the whole sound) chromatically from C3,
maqam-tuned. Each slice has its pitch, direction, stretch, filter and level.
"Formants kept" plays with PSOLA (grains one pitch period long, laid at the new
period), so voices keep their vowels and stretch keeps the pitch; "classic" is
tape-style resampling. The sound and its slices are saved in the session
(FLAC). Until a sound is loaded, a short phrase made by the Beats and Keys
engines is there to play with. Tests check onset positions, grids, pads,
tuning, formant position, reverse and stretch.

**SouqSound Synth** (`dsp/synth_engine`): two oscillators morphing sine,
triangle, saw and square (band-limited), up to five unison copies spread in
stereo, a sub an octave below, noise, a resonant low-pass with its envelope,
chorus, ping-pong delay and drive. Four macros (colour, motion, space, energy)
move several settings at once; space also feeds the plugin's reverb. Poly or
mono with legato glide. Sixteen presets grouped by style (trap, raï, Arabic
pop, afro, bass). Tests check tuning of every shape on quarter tones, the sub,
the unison's stereo, the colour macro, mono glide and every preset's level and
release.

**SouqSound Pads** (`dsp/pads`): granular textures. Five sources are
synthesised when the plugin starts (voice with vowel formants, string ensemble,
glass, breath over a soft tone, a dark drone with its sub); each note plays
clouds of Hann grains from its source, resampled to the note (maqam-tuned),
with drift, spray and stereo spread. Mood goes from dark (filter, some grains
an octave below) to bright (sparkles an octave above). The reverb is a 4-line
FDN; shimmer sends its tail, an octave up and band-limited, back into it (each
trip climbs into the low-pass, so the tail always dies). Tests check tuning,
levels and release of every preset, mood, reverb and shimmer tails, and that a
full shimmer on a big chord stays bounded and ends.

## Sign-in and licences

Each plugin opens with a sign-in panel until the computer is signed in with an
Audio Lab account (`common/SouqLicense.h`, `common/SouqLicenseUI.h`). "Se
connecter" asks the server for a code, opens `/activate?code=…` in the browser
and waits for the user to confirm it there. The server then hands over a licence
signed with RSA (PKCS#1 v1.5, SHA-256) that names the computer and, per plugin,
`full` or `se`. It is stored once for all the plugins (user application data,
`SouqSound/licence.txt`), checked offline against the public modulus in
`common/license_public_key.txt`, and refreshed online once a day; offline it
lasts 30 days (a year for lifetime purchases only). 3 computers per account,
removable from the Downloads page. Without a licence for a plugin, audio passes
through untouched. Master SE (Artist plan): four profiles (Streaming, Pop,
Modern rap, Arabic pop), glue and width at their defaults.

A build without `license_public_key.txt` is a development build and checks no
licence. `tests/test_license.py` checks the server's signatures with the
plugins' code (`souq_license_check`).

Next: signed installers (.exe, .pkg).

## Licences

JUCE 8 is used under its commercial licence terms (the free Starter tier
applies below its revenue limit; check juce.com before the first sale).
The VST3 SDK is MIT-licensed since October 2025.
