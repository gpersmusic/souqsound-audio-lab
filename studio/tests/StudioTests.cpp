// Headless tests of SouqSound Studio's engine: the same code as the application, driven
// without an audio device. Build with -DSOUQ_CHECK_LICENCES=OFF so the plugins sound.
//   studio/build/souq_studio_tests_artefacts/Release/souq_studio_tests
#include <cmath>
#include <cstdio>

#include "AudioEngine.h"
#include "SongFile.h"

using namespace souqstudio;

namespace {

int failures = 0, checks = 0;

void check(bool ok, const juce::String& what) {
    ++checks;
    if (!ok) {
        ++failures;
        std::printf("  FAIL  %s\n", what.toRawUTF8());
    } else {
        std::printf("  ok    %s\n", what.toRawUTF8());
    }
}

constexpr double kRate = 48000.0;
constexpr int kBlock = 512;

juce::File scratch() {
    static auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("souq_studio_tests_" + juce::String(juce::Time::currentTimeMillis()));
    dir.createDirectory();
    return dir;
}

juce::File writeSine(const juce::String& name, double rate, double freq, double seconds, float amp) {
    auto f = scratch().getChildFile(name);
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> out(f.createOutputStream());
    juce::WavAudioFormat wav;
    auto w = wav.createWriterFor(out, juce::AudioFormatWriterOptions{}.withSampleRate(rate).withNumChannels(1).withBitsPerSample(32)
                                          .withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    const int n = static_cast<int>(rate * seconds);
    juce::AudioBuffer<float> b(1, n);
    for (int i = 0; i < n; ++i) b.setSample(0, i, amp * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * freq * i / rate)));
    w->writeFromAudioSampleBuffer(b, 0, n);
    return f;
}

juce::AudioBuffer<float> readWav(const juce::File& f, double* rate = nullptr) {
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(f));
    juce::AudioBuffer<float> b;
    if (r == nullptr) return b;
    b.setSize(static_cast<int>(r->numChannels), static_cast<int>(r->lengthInSamples));
    r->read(&b, 0, b.getNumSamples(), 0, true, true);
    if (rate != nullptr) *rate = r->sampleRate;
    return b;
}

float rms(const juce::AudioBuffer<float>& b, int ch, double from, double to, double rate = kRate) {
    const int s0 = static_cast<int>(from * rate), s1 = juce::jmin(b.getNumSamples(), static_cast<int>(to * rate));
    return s1 > s0 ? b.getRMSLevel(ch, s0, s1 - s0) : 0.0f;
}

int firstAbove(const juce::AudioBuffer<float>& b, float threshold) {
    for (int i = 0; i < b.getNumSamples(); ++i)
        if (std::abs(b.getSample(0, i)) > threshold || std::abs(b.getSample(1, i)) > threshold) return i;
    return -1;
}

double zeroCrossingFrequency(const juce::AudioBuffer<float>& b, int ch, int from, int to, double rate) {
    int crossings = 0;
    for (int i = from + 1; i < to; ++i)
        if ((b.getSample(ch, i - 1) < 0.0f) != (b.getSample(ch, i) < 0.0f)) ++crossings;
    return crossings / 2.0 / ((to - from) / rate);
}

juce::PluginDescription souq(const char* id) { return describe(*findSouqPlugin(id)); }

struct Fixture {
    PluginHost host;
    AudioEngine engine{host};
    Fixture() {
        engine.prepare(kRate, kBlock);
        auto s = std::make_unique<Song>();
        s->name = "Test";
        s->metronome.store(false);
        engine.setSong(std::move(s));
    }
    juce::AudioBuffer<float> render(const juce::String& name, double tail = 1.0) {
        auto f = scratch().getChildFile(name + ".wav");
        juce::String error;
        const bool ok = engine.exportWav(f, 32, error, nullptr, tail);
        if (!ok) std::printf("        export error: %s\n", error.toRawUTF8());
        return ok ? readWav(f) : juce::AudioBuffer<float>();
    }
};

Clip noteClip(int note, double start, double noteLength, double clipLength) {
    Clip c;
    c.name = "notes";
    c.start = start;
    c.length = clipLength;
    c.midi.addEvent(juce::MidiMessage::noteOn(1, note, 0.8f).withTimeStamp(0.0));
    c.midi.addEvent(juce::MidiMessage::noteOff(1, note).withTimeStamp(noteLength));
    c.midi.updateMatchedPairs();
    return c;
}

// ------------------------------------------------------------------ tests
void everySouqPluginLoadsAndProcesses() {
    std::printf("Every SouqSound plugin loads inside the studio and processes\n");
    Fixture fx;
    for (auto& info : souqPlugins()) {
        juce::String error;
        auto p = fx.engine.createPlugin(describe(info), error);
        bool ok = p != nullptr;
        if (ok) {
            p->enableAllBuses();
            p->prepareToPlay(kRate, kBlock);
            juce::AudioBuffer<float> b(juce::jmax(2, p->getTotalNumOutputChannels(), p->getTotalNumInputChannels()), kBlock);
            juce::MidiBuffer midi;
            for (int i = 0; i < 20; ++i) {
                b.clear();
                p->processBlock(b, midi);
            }
            ok = ok && p->getName() == info.name && p->getPluginDescription().isInstrument == info.instrument;
            juce::MemoryBlock state;
            p->getStateInformation(state);
            ok = ok && state.getSize() > 0;
        }
        check(ok, juce::String(info.name) + (error.isNotEmpty() ? " (" + error + ")" : juce::String()));
    }
}

void instrumentTrackPlaysItsMidiClip() {
    std::printf("An instrument track plays its MIDI clip, in time\n");
    Fixture fx;
    juce::String error;
    auto* t = fx.engine.addInstrumentTrack(souq("keys"), error);
    check(t != nullptr && t->kind == TrackKind::instrument && t->plugins.size() == 1, "Keys track created " + error);
    fx.engine.addClip(*t, noteClip(69, 0.5, 1.0, 2.0));
    const auto out = fx.render("keys");
    check(out.getNumSamples() > static_cast<int>(2.5 * kRate), "export length covers the clip and the tail");
    check(rms(out, 0, 0.0, 0.45) < 1.0e-5f, "silent before the note");
    check(rms(out, 0, 0.7, 1.3) > 0.01f, "sound during the note");
    const int onset = firstAbove(out, 1.0e-3f);
    check(std::abs(onset - static_cast<int>(0.5 * kRate)) < static_cast<int>(0.01 * kRate),
          "note starts at 0.5 s (got " + juce::String(onset / kRate, 4) + " s)");
}

void everyInstrumentSounds() {
    std::printf("Each of the six instruments sounds on its track\n");
    for (auto& info : souqPlugins()) {
        if (!info.instrument) continue;
        Fixture fx;
        juce::String error;
        auto* t = fx.engine.addInstrumentTrack(describe(info), error);
        if (t == nullptr) {
            check(false, juce::String(info.name) + ": " + error);
            continue;
        }
        // Beats: 36 is the kick; Chop: 36 is its first slice (pads mode); the others play A3
        const bool pads = juce::String(info.id) == "beats" || juce::String(info.id) == "chop";
        const int note = pads ? 36 : 57;
        fx.engine.addClip(*t, noteClip(note, 0.0, 1.0, 1.5));
        const auto out = fx.render(info.id);
        check(out.getNumSamples() > 0 && rms(out, 0, 0.0, 1.0) > 1.0e-3f,
              juce::String(info.name) + " (rms " + juce::String(rms(out, 0, 0.0, 1.0), 4) + ")");
    }
}

void audioClipVolumeAndPan() {
    std::printf("Audio clips: position, volume and pan\n");
    Fixture fx;
    auto* t = fx.engine.addTrack(TrackKind::audio, "Voix");
    juce::String error;
    check(fx.engine.importAudio(*t, writeSine("sine48.wav", kRate, 1000.0, 2.0, 0.5f), 1.0, error), "import a WAV " + error);
    t->volumeDb.store(-6.0f);
    t->pan.store(-1.0f);  // hard left
    const auto out = fx.render("audio");
    check(rms(out, 0, 0.0, 0.99) < 1.0e-6f, "silent before the clip");
    const int onset = firstAbove(out, 1.0e-4f);
    check(std::abs(onset - 48000) <= 2, "clip starts at sample 48000 (got " + juce::String(onset) + ")");
    const float expected = 0.5f / std::sqrt(2.0f) * juce::Decibels::decibelsToGain(-6.0f);
    check(std::abs(rms(out, 0, 1.5, 2.5) - expected) < 1.0e-3f,
          "left at -6 dB (rms " + juce::String(rms(out, 0, 1.5, 2.5), 5) + ", expected " + juce::String(expected, 5) + ")");
    check(rms(out, 1, 1.5, 2.5) < 1.0e-6f, "right silent when panned hard left");
    t->mute.store(true);
    const auto muted = fx.render("muted");
    check(rms(muted, 0, 0.0, 3.0) < 1.0e-6f, "mute silences the track");
}

void importResamples() {
    std::printf("A 44.1 kHz file plays at the right pitch and length in a 48 kHz song\n");
    Fixture fx;
    auto* t = fx.engine.addTrack(TrackKind::audio, "Sample");
    juce::String error;
    check(fx.engine.importAudio(*t, writeSine("sine44.wav", 44100.0, 440.0, 2.0, 0.5f), 0.0, error), "import " + error);
    check(std::abs(t->clips[0].length - 2.0) < 1.0 / kRate * 2, "length 2.000 s (" + juce::String(t->clips[0].length, 6) + ")");
    const auto out = fx.render("resampled");
    const double f = zeroCrossingFrequency(out, 0, static_cast<int>(0.2 * kRate), static_cast<int>(1.8 * kRate), kRate);
    check(std::abs(f - 440.0) < 1.0, "440 Hz (" + juce::String(f, 2) + ")");
    const int onset = firstAbove(out, 0.02f);
    check(onset >= 0 && onset < 64, "starts at the clip start, not delayed by the resampler (" + juce::String(onset) + ")");
}

void pluginLatencyIsCompensated() {
    std::printf("Plugin latency is compensated between tracks\n");
    Fixture fx;
    auto click = scratch().getChildFile("click.wav");
    {
        click.deleteFile();
        std::unique_ptr<juce::OutputStream> out(click.createOutputStream());
        juce::WavAudioFormat wav;
        auto w = wav.createWriterFor(out, juce::AudioFormatWriterOptions{}.withSampleRate(kRate).withNumChannels(1).withBitsPerSample(24));
        juce::AudioBuffer<float> b(1, 24000);
        b.clear();
        for (int i = 2000; i < 2400; ++i) b.setSample(0, i, 0.5f * static_cast<float>(std::sin(i * 0.3)));
        w->writeFromAudioSampleBuffer(b, 0, b.getNumSamples());
    }
    auto* a = fx.engine.addTrack(TrackKind::audio, "A");
    auto* b = fx.engine.addTrack(TrackKind::audio, "B");
    juce::String error;
    fx.engine.importAudio(*a, click, 1.0, error);
    fx.engine.importAudio(*b, click, 1.0, error);
    check(fx.engine.insertPlugin(*a, souq("vocalstyles"), -1, error), "Vocal Styles on track A " + error);
    const int latency = a->latencySamples();
    check(latency > 0, "Vocal Styles reports latency (" + juce::String(latency) + " samples)");
    check(b->compensation.load() == latency && a->compensation.load() == 0, "track B is delayed by the same amount");

    a->solo.store(true);
    const auto onlyA = fx.render("onlyA");
    a->solo.store(false);
    b->solo.store(true);
    const auto onlyB = fx.render("onlyB");
    const int ta = firstAbove(onlyA, 0.01f), tb = firstAbove(onlyB, 0.01f);
    const int expected = static_cast<int>(kRate) + 2000;
    check(std::abs(ta - tb) <= 2, "both tracks line up (A " + juce::String(ta) + ", B " + juce::String(tb) + ")");
    check(std::abs(tb - expected) <= 2, "and the export starts on time (" + juce::String(tb) + ", expected " + juce::String(expected) + ")");
}

void songSavesAndReopensIdentically() {
    std::printf("A song saves and reopens identically\n");
    juce::File file = scratch().getChildFile("Chanson").getChildFile("Chanson.souqsong");
    juce::AudioBuffer<float> before;
    {
        Fixture fx;
        juce::String error;
        auto* keys = fx.engine.addInstrumentTrack(souq("keys"), error);
        keys->plugins[0]->setCurrentProgram(3);
        fx.engine.addClip(*keys, noteClip(64, 0.25, 0.8, 1.2));
        auto* voice = fx.engine.addTrack(TrackKind::audio, "Voix");
        fx.engine.importAudio(*voice, writeSine("voice.wav", kRate, 300.0, 1.0, 0.3f), 0.5, error);
        fx.engine.insertPlugin(*voice, souq("vocalstyles"), -1, error);
        voice->volumeDb.store(-3.0f);
        voice->pan.store(0.4f);
        fx.engine.insertMasterPlugin(souq("master"), error);
        fx.engine.song().bpm.store(98.0);
        before = fx.render("before");
        check(saveSong(fx.engine.song(), file, error), "saved " + error);
    }
    Fixture fx;
    juce::StringArray warnings;
    juce::String error;
    auto song = loadSong(file, fx.engine, warnings, error);
    check(song != nullptr && warnings.isEmpty(), "reopened " + error + warnings.joinIntoString("; "));
    if (song == nullptr) return;
    fx.engine.setSong(std::move(song));
    auto& s = fx.engine.song();
    check(s.tracks.size() == 2 && s.masterPlugins.size() == 1 && std::abs(s.bpm.load() - 98.0) < 1e-9, "tracks, master and tempo");
    check(s.tracks[0]->plugins[0]->getCurrentProgram() == 3, "Keys keeps its preset");
    check(s.tracks[1]->plugins.size() == 1 && std::abs(s.tracks[1]->pan.load() - 0.4f) < 1e-6f, "voice keeps its plugin and pan");
    const auto after = fx.render("after");
    float diff = before.getNumSamples() == after.getNumSamples() ? 0.0f : 1.0f;
    for (int ch = 0; ch < 2 && diff < 1.0f; ++ch)
        for (int i = 0; i < before.getNumSamples(); ++i)
            diff = juce::jmax(diff, std::abs(before.getSample(ch, i) - after.getSample(ch, i)));
    check(diff < 1.0e-5f, "the reopened song renders the same audio (max difference " + juce::String(diff, 8) + ")");
}

void recordingMakesClips() {
    std::printf("Recording: audio input and MIDI become clips at the right place\n");
    Fixture fx;
    auto* voice = fx.engine.addTrack(TrackKind::audio, "Voix");
    juce::String error;
    auto* keys = fx.engine.addInstrumentTrack(souq("keys"), error);
    voice->armed.store(true);
    keys->armed.store(true);
    fx.engine.setPosition(2.0);
    fx.engine.record();
    check(fx.engine.isRecording(), "recording");

    juce::AudioBuffer<float> in(1, kBlock), out(2, kBlock);
    const int blocks = static_cast<int>(kRate / kBlock);  // about one second
    int64_t n = 0;
    for (int b = 0; b < blocks; ++b) {
        for (int i = 0; i < kBlock; ++i, ++n) in.setSample(0, i, 0.25f * static_cast<float>(std::sin(n * 0.05)));
        if (b == 10) fx.engine.liveMidi().addMessageToQueue(juce::MidiMessage::noteOn(1, 60, 0.9f).withTimeStamp(juce::Time::getMillisecondCounterHiRes() * 0.001));
        if (b == 40) fx.engine.liveMidi().addMessageToQueue(juce::MidiMessage::noteOff(1, 60).withTimeStamp(juce::Time::getMillisecondCounterHiRes() * 0.001));
        const float* ins[1] = {in.getReadPointer(0)};
        float* outs[2] = {out.getWritePointer(0), out.getWritePointer(1)};
        fx.engine.processBlock(ins, 1, outs, 2, kBlock);
    }
    fx.engine.stop();
    check(voice->clips.size() == 1, "one audio take");
    if (voice->clips.size() == 1) {
        const auto& c = voice->clips[0];
        check(std::abs(c.start - 2.0) < 1e-9, "starts where recording started");
        check(std::abs(c.length - blocks * kBlock / kRate) < 1e-6, "as long as the recording");
        bool same = true;
        for (int i = 0; i < c.audio->buffer.getNumSamples() && same; i += 97)
            same = std::abs(c.audio->buffer.getSample(0, i) - 0.25f * static_cast<float>(std::sin(i * 0.05))) < 1e-4f;
        check(same, "holds exactly what came in");
    }
    check(keys->clips.size() == 1 && keys->clips[0].midi.getNumEvents() == 2, "one MIDI take with the note on and off");
}

}  // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI juce;
    everySouqPluginLoadsAndProcesses();
    instrumentTrackPlaysItsMidiClip();
    everyInstrumentSounds();
    audioClipVolumeAndPan();
    importResamples();
    pluginLatencyIsCompensated();
    songSavesAndReopensIdentically();
    recordingMakesClips();
    std::printf("\n%d checks, %d failed\n", checks, failures);
    scratch().deleteRecursively();
    return failures == 0 ? 0 : 1;
}
