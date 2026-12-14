// Headless tests of SouqSound Studio: the same StudioEngine as the application, on
// Tracktion Engine, with the hosted audio device instead of a sound card.
// Build with -DSOUQ_CHECK_LICENCES=OFF so the plugins sound without signing in.
#include <cmath>
#include <cstdio>

#include "SouqPlugins.h"
#include "StudioEngine.h"

using namespace souqstudio;

namespace {

int failures = 0, checks = 0;

void check(bool ok, const juce::String& what) {
    ++checks;
    if (!ok) ++failures;
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8());
}

constexpr double kRate = 48000.0;
constexpr int kBlock = 512;

juce::File scratch() {
    static auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("souq_studio_tests_" + juce::String(juce::Time::currentTimeMillis()));
    dir.createDirectory();
    return dir;
}

juce::File writeWav(const juce::String& name, double rate, const std::function<float(int)>& signal, int n) {
    auto f = scratch().getChildFile(name);
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> out(f.createOutputStream());
    juce::WavAudioFormat wav;
    auto w = wav.createWriterFor(out, juce::AudioFormatWriterOptions{}
                                          .withSampleRate(rate)
                                          .withNumChannels(1)
                                          .withBitsPerSample(32)
                                          .withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    juce::AudioBuffer<float> b(1, n);
    for (int i = 0; i < n; ++i) b.setSample(0, i, signal(i));
    w->writeFromAudioSampleBuffer(b, 0, n);
    return f;
}

juce::File writeSine(const juce::String& name, double rate, double freq, double seconds, float amp) {
    return writeWav(name, rate, [=](int i) { return amp * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * freq * i / rate)); },
                    static_cast<int>(rate * seconds));
}

juce::AudioBuffer<float> readWav(const juce::File& f) {
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(f));
    juce::AudioBuffer<float> b;
    if (r == nullptr) return b;
    b.setSize(static_cast<int>(r->numChannels), static_cast<int>(r->lengthInSamples));
    r->read(&b, 0, b.getNumSamples(), 0, true, true);
    return b;
}

float rms(const juce::AudioBuffer<float>& b, int ch, double from, double to) {
    const int s0 = static_cast<int>(from * kRate), s1 = juce::jmin(b.getNumSamples(), static_cast<int>(to * kRate));
    return s1 > s0 && ch < b.getNumChannels() ? b.getRMSLevel(ch, s0, s1 - s0) : 0.0f;
}

int firstAbove(const juce::AudioBuffer<float>& b, float threshold) {
    for (int i = 0; i < b.getNumSamples(); ++i)
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            if (std::abs(b.getSample(ch, i)) > threshold) return i;
    return -1;
}

double zeroCrossingFrequency(const juce::AudioBuffer<float>& b, int from, int to) {
    int crossings = 0;
    for (int i = from + 1; i < to; ++i)
        if ((b.getSample(0, i - 1) < 0.0f) != (b.getSample(0, i) < 0.0f)) ++crossings;
    return crossings / 2.0 / ((to - from) / kRate);
}

void pump(int ms = 50) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); }

juce::PluginDescription souq(const char* id) { return describe(*findSouqPlugin(id)); }

struct Fixture {
    StudioEngine studio{nullptr, true};
    explicit Fixture(const juce::String& name = "Test", double bpm = 120.0) {
        pump();  // the hosted MIDI input appears on a timer
        studio.newEmptySong(scratch().getChildFile(name).getChildFile(name + kSongExtension));
        studio.edit().tempoSequence.getTempo(0)->setBpm(bpm);  // 120: a beat is 0.5 s
        studio.edit().clickTrackEnabled = false;
    }
    juce::AudioBuffer<float> render(const juce::String& name, double tail = 1.0) {
        auto f = scratch().getChildFile(name + ".wav");
        juce::String error;
        const bool ok = studio.exportWav(f, error, nullptr, 32, kRate, tail);
        if (!ok) std::printf("        export error: %s\n", error.toRawUTF8());
        return ok ? readWav(f) : juce::AudioBuffer<float>();
    }
};

te::MidiClip::Ptr addNote(StudioEngine& s, te::AudioTrack& t, int note, double startBeat, double beats, double clipSeconds) {
    auto clip = s.addMidiClip(t, {te::TimePosition(), te::TimePosition::fromSeconds(clipSeconds)});
    clip->getSequence().addNote(note, te::BeatPosition::fromBeats(startBeat), te::BeatDuration::fromBeats(beats), 100, 0, nullptr);
    return clip;
}

// ------------------------------------------------------------------ tests
void everySouqPluginLoadsAndProcesses() {
    std::printf("Every SouqSound plugin loads inside the studio and processes\n");
    Fixture fx;
    auto* track = fx.studio.addAudioTrack("Effets");
    for (auto& info : souqPlugins()) {
        auto p = createSouqInstance(describe(info));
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
            juce::MemoryBlock state;
            p->getStateInformation(state);
            ok = p->getName() == info.name && p->getPluginDescription().isInstrument == info.instrument && state.getSize() > 0;
        }
        // and through Tracktion's plugin path, as the window does it
        if (!info.instrument) {
            auto inTrack = fx.studio.insertPlugin(*track, describe(info));
            auto* ext = dynamic_cast<te::ExternalPlugin*>(inTrack.get());
            ok = ok && ext != nullptr && ext->getAudioPluginInstance() != nullptr;
        }
        check(ok, info.name);
    }
}

void instrumentTrackPlaysItsMidiClip() {
    std::printf("An instrument track plays its MIDI clip, in time\n");
    Fixture fx;
    auto* t = fx.studio.addSouqInstrumentTrack("keys");
    check(t != nullptr && StudioEngine::kindOf(*t) == TrackKind::instrument, "Keys track created");
    if (t == nullptr) return;
    addNote(fx.studio, *t, 69, 1.0, 2.0, 2.0);  // beat 1 = 0.5 s, for 1 s
    const auto out = fx.render("keys");
    check(out.getNumSamples() >= static_cast<int>(2.9 * kRate), "export covers the clip and the tail");
    check(rms(out, 0, 0.0, 0.45) < 1.0e-5f, "silent before the note");
    check(rms(out, 0, 0.7, 1.3) > 0.01f, "sound during the note");
    const int onset = firstAbove(out, 1.0e-3f);
    check(std::abs(onset - static_cast<int>(0.5 * kRate)) < static_cast<int>(0.01 * kRate),
          "note starts at 0.5 s (" + juce::String(onset / kRate, 4) + " s)");
}

void everyInstrumentSounds() {
    std::printf("Each of the six instruments sounds on its track\n");
    for (auto& info : souqPlugins()) {
        if (!info.instrument) continue;
        Fixture fx(info.id);
        auto* t = fx.studio.addSouqInstrumentTrack(info.id);
        if (t == nullptr) {
            check(false, info.name);
            continue;
        }
        // Beats: 36 is the kick; Chop: 36 is its first slice (pads mode); the others play A3
        const bool pads = juce::String(info.id) == "beats" || juce::String(info.id) == "chop";
        addNote(fx.studio, *t, pads ? 36 : 57, 0.0, 2.0, 1.5);
        const auto out = fx.render(info.id);
        const float level = rms(out, 0, 0.0, 1.0);
        check(level > 1.0e-3f, juce::String(info.name) + " (rms " + juce::String(level, 4) + ")");
    }
}

void audioClipPositionVolumeAndPan() {
    std::printf("Audio clips: position, volume and pan\n");
    Fixture fx;
    auto* t = fx.studio.addAudioTrack("Voix");
    check(fx.studio.importAudio(*t, writeSine("sine48.wav", kRate, 1000.0, 2.0, 0.5f), te::TimePosition::fromSeconds(1.0)) != nullptr,
          "import a WAV");
    const auto plain = fx.render("plain");
    check(rms(plain, 0, 0.0, 0.99) < 1.0e-6f, "silent before the clip");
    const int onset = firstAbove(plain, 1.0e-3f);
    check(std::abs(onset - 48000) <= 64, "clip starts at 1 s (sample " + juce::String(onset) + ")");
    const float centre = rms(plain, 0, 1.5, 2.5);
    check(centre > 0.1f, "audible (rms " + juce::String(centre, 4) + ")");

    t->getVolumePlugin()->setVolumeDb(-6.0f);
    const auto quieter = fx.render("quieter");
    const float db = juce::Decibels::gainToDecibels(rms(quieter, 0, 1.5, 2.5) / centre);
    check(std::abs(db + 6.0f) < 0.05f, "-6 dB on the fader is -6 dB out (" + juce::String(db, 3) + " dB)");

    t->getVolumePlugin()->setPan(-1.0f);
    const auto left = fx.render("left");
    check(rms(left, 1, 1.5, 2.5) < 1.0e-4f && rms(left, 0, 1.5, 2.5) > 0.05f, "panned hard left: right is silent");

    t->setMute(true);
    check(rms(fx.render("muted"), 0, 0.0, 3.0) < 1.0e-6f, "mute silences the track");
}

void importResamples() {
    std::printf("A 44.1 kHz file plays at the right pitch and length in a 48 kHz export\n");
    Fixture fx;
    auto* t = fx.studio.addAudioTrack("Sample");
    auto clip = fx.studio.importAudio(*t, writeSine("sine44.wav", 44100.0, 440.0, 2.0, 0.5f), te::TimePosition());
    check(clip != nullptr && std::abs(clip->getPosition().getLength().inSeconds() - 2.0) < 1.0e-6, "clip lasts 2 s");
    const auto out = fx.render("resampled");
    const double f = zeroCrossingFrequency(out, static_cast<int>(0.2 * kRate), static_cast<int>(1.8 * kRate));
    check(std::abs(f - 440.0) < 1.0, "440 Hz (" + juce::String(f, 2) + ")");
}

void pluginLatencyIsCompensated() {
    std::printf("Plugin latency is compensated between tracks\n");
    Fixture fx;
    const auto click = writeWav("click.wav", kRate,
                                [](int i) { return i >= 2000 && i < 2400 ? 0.5f * static_cast<float>(std::sin(i * 0.3)) : 0.0f; }, 24000);
    auto* a = fx.studio.addAudioTrack("A");
    auto* b = fx.studio.addAudioTrack("B");
    fx.studio.importAudio(*a, click, te::TimePosition::fromSeconds(1.0));
    fx.studio.importAudio(*b, click, te::TimePosition::fromSeconds(1.0));
    auto vocal = fx.studio.insertPlugin(*a, souq("vocalstyles"));

    a->setSolo(true);
    const auto onlyA = fx.render("onlyA");
    auto* ext = dynamic_cast<te::ExternalPlugin*>(vocal.get());
    const int latency = ext != nullptr && ext->getAudioPluginInstance() != nullptr ? ext->getAudioPluginInstance()->getLatencySamples() : 0;
    check(latency > 0, "Vocal Styles reports its latency (" + juce::String(latency) + " samples)");
    a->setSolo(false);
    b->setSolo(true);
    const auto onlyB = fx.render("onlyB");
    const int ta = firstAbove(onlyA, 0.01f), tb = firstAbove(onlyB, 0.01f);
    const int expected = static_cast<int>(kRate) + 2000;
    check(std::abs(ta - tb) <= 2, "both tracks line up (A " + juce::String(ta) + ", B " + juce::String(tb) + ")");
    check(std::abs(ta - expected) <= 2, "and on time (" + juce::String(ta) + ", expected " + juce::String(expected) + ")");
}

void songSavesAndReopensIdentically() {
    std::printf("A song saves and reopens identically\n");
    juce::File file;
    juce::AudioBuffer<float> before;
    {
        Fixture fx("Chanson", 98.0);
        auto* keys = fx.studio.addSouqInstrumentTrack("keys");
        if (auto* ext = dynamic_cast<te::ExternalPlugin*>(StudioEngine::userPlugins(keys->pluginList)[0]))
            ext->getAudioPluginInstance()->setCurrentProgram(3);
        addNote(fx.studio, *keys, 64, 0.5, 1.5, 1.2);
        auto* voice = fx.studio.addAudioTrack("Voix");
        fx.studio.importAudio(*voice, writeSine("voice.wav", kRate, 300.0, 1.0, 0.3f), te::TimePosition::fromSeconds(0.5));
        fx.studio.insertPlugin(*voice, souq("vocalstyles"));
        voice->getVolumePlugin()->setVolumeDb(-3.0f);
        voice->getVolumePlugin()->setPan(0.4f);
        fx.studio.insertMasterPlugin(souq("master"));
        before = fx.render("before");
        check(fx.studio.save(), "saved");
        file = fx.studio.songFile();
    }
    StudioEngine studio(nullptr, true);
    juce::String error;
    check(studio.openSong(file, error), "reopened " + error);
    if (!studio.hasSong()) return;
    auto tracks = studio.tracks();
    check(tracks.size() == 2 && StudioEngine::userPlugins(studio.edit().getMasterPluginList()).size() == 1, "tracks and master");
    if (tracks.size() != 2) return;
    check(std::abs(studio.edit().tempoSequence.getTempo(0)->getBpm() - 98.0) < 1e-9, "tempo");
    auto* keysPlugin = dynamic_cast<te::ExternalPlugin*>(StudioEngine::userPlugins(tracks[0]->pluginList)[0]);
    check(keysPlugin != nullptr && keysPlugin->getAudioPluginInstance()->getCurrentProgram() == 3, "Keys keeps its preset");
    check(std::abs(tracks[1]->getVolumePlugin()->getPan() - 0.4f) < 1e-6f, "voice keeps its pan");
    auto f = scratch().getChildFile("after.wav");
    studio.exportWav(f, error, nullptr, 32, kRate, 1.0);
    const auto after = readWav(f);
    std::printf("        DEBUG lengths %d %d first diff idx:", before.getNumSamples(), after.getNumSamples());
    for (int i = 0; i < juce::jmin(before.getNumSamples(), after.getNumSamples()); ++i)
        if (std::abs(before.getSample(0, i) - after.getSample(0, i)) > 1e-4f) { std::printf(" %d (%f vs %f)\n", i, before.getSample(0,i), after.getSample(0,i)); break; }
    float diff = before.getNumSamples() == after.getNumSamples() ? 0.0f : 1.0f;
    for (int ch = 0; ch < 2 && diff < 1.0f; ++ch)
        for (int i = 0; i < before.getNumSamples(); ++i) diff = juce::jmax(diff, std::abs(before.getSample(ch, i) - after.getSample(ch, i)));
    check(diff < 1.0e-5f, "the reopened song renders the same audio (max difference " + juce::String(diff, 8) + ")");
}

void recordingMakesClips() {
    std::printf("Recording: the voice and the MIDI keyboard become clips\n");
    Fixture fx("Prise");
    auto* voice = fx.studio.addAudioTrack("Voix");
    auto* keys = fx.studio.addSouqInstrumentTrack("keys");
    fx.studio.setArmed(*voice, true);
    fx.studio.setArmed(*keys, true);
    check(fx.studio.isArmed(*voice) && fx.studio.isArmed(*keys), "both tracks armed");
    pump();
    auto& device = fx.studio.engine().getDeviceManager().getHostedAudioDeviceInterface();
    auto& transport = fx.studio.edit().getTransport();
    transport.setPosition(te::TimePosition::fromSeconds(2.0));
    fx.studio.toggleRecord();
    pump();

    juce::AudioBuffer<float> io(2, kBlock);
    juce::MidiBuffer midi;
    int64_t n = 0;
    for (int b = 0; b < 2 * static_cast<int>(kRate) / kBlock; ++b) {  // about two seconds
        io.clear();
        for (int i = 0; i < kBlock; ++i, ++n) io.setSample(0, i, 0.25f * static_cast<float>(std::sin(n * 0.05)));
        midi.clear();
        if (b == 20) midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.9f), 0);
        if (b == 80) midi.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
        device.processBlock(io, midi);
        if (b % 8 == 0) pump(1);
    }
    check(transport.isRecording(), "recording while the audio runs");
    fx.studio.stop();
    pump(500);
    const auto voiceClips = voice->getClips();
    check(voiceClips.size() == 1, "one audio take (" + juce::String(voiceClips.size()) + ")");
    if (voiceClips.size() == 1) {
        auto pos = voiceClips[0]->getPosition();
        check(std::abs(pos.getStart().inSeconds() - 2.0) < 0.05,
              "starts where recording started (" + juce::String(pos.getStart().inSeconds(), 3) + " s)");
        check(pos.getLength().inSeconds() > 1.5, "about as long as the recording (" + juce::String(pos.getLength().inSeconds(), 3) + " s)");
    }
    bool hasNote = false;
    for (auto* c : keys->getClips())
        if (auto* mc = dynamic_cast<te::MidiClip*>(c))
            std::printf("        DEBUG midi clip %f notes %d events %d\n", mc->getPosition().getStart().inSeconds(), mc->getSequence().getNotes().size(), mc->getSequence().getControllerEvents().size());
    std::printf("        DEBUG keys clips %d\n", keys->getClips().size());
    for (auto* c : keys->getClips())
        if (auto* mc = dynamic_cast<te::MidiClip*>(c)) hasNote = hasNote || mc->getSequence().getNotes().size() == 1;
    check(hasNote, "one MIDI take with the note");
}

}  // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI juce;
    everySouqPluginLoadsAndProcesses();
    instrumentTrackPlaysItsMidiClip();
    everyInstrumentSounds();
    audioClipPositionVolumeAndPan();
    importResamples();
    pluginLatencyIsCompensated();
    songSavesAndReopensIdentically();
    recordingMakesClips();
    std::printf("\n%d checks, %d failed\n", checks, failures);
    scratch().deleteRecursively();
    return failures == 0 ? 0 : 1;
}
