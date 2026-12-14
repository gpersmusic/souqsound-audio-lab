#include "AudioEngine.h"

namespace souqstudio {

namespace {
constexpr int kMaxPluginChannels = 8;   // track buffers; plugins with side-chains get silence there
constexpr int kDelayLength = 1 << 17;   // compensation delay line, ~2.7 s at 48 kHz
constexpr int kClipFade = 64;           // samples faded at the edges of audio clips
constexpr size_t kMaxTakeEvents = 1 << 16;

float dbToGain(float db) { return db <= -60.0f ? 0.0f : juce::Decibels::decibelsToGain(db); }

bool recordableMidi(const juce::MidiMessage& m) {
    return m.isNoteOnOrOff() || m.isController() || m.isPitchWheel() || m.isAftertouch() || m.isChannelPressure();
}
}  // namespace

AudioEngine::AudioEngine(PluginHost& host) : host_(host), song_(std::make_unique<Song>()) {
    song_->name = "Nouvelle chanson";
    liveMidi_.reset(sampleRate_);
    writerThread_.startThread();
    prepare(sampleRate_, blockSize_);
}

AudioEngine::~AudioEngine() {
    devices_.removeAudioCallback(this);
    for (auto& d : juce::MidiInput::getAvailableDevices()) devices_.removeMidiInputDeviceCallback(d.identifier, this);
    devices_.closeAudioDevice();
    if (recording_) finishRecordings();
    writerThread_.stopThread(2000);
    const juce::ScopedLock sl(lock_);
    song_.reset();
}

// ------------------------------------------------------------------ device
juce::String AudioEngine::openDevice(const juce::XmlElement* savedState) {
    auto error = devices_.initialise(2, 2, savedState, true);
    for (auto& d : juce::MidiInput::getAvailableDevices()) {
        devices_.setMidiInputDeviceEnabled(d.identifier, true);
        devices_.addMidiInputDeviceCallback(d.identifier, this);
    }
    devices_.addAudioCallback(this);
    return error;
}

void AudioEngine::audioDeviceAboutToStart(juce::AudioIODevice* device) {
    const juce::ScopedLock sl(lock_);
    recordLatency_ = device->getInputLatencyInSamples() + device->getOutputLatencyInSamples();
    prepare(device->getCurrentSampleRate(), device->getCurrentBufferSizeSamples());
}

void AudioEngine::prepare(double sampleRate, int blockSize) {
    const juce::ScopedLock sl(lock_);
    const bool rateChanged = std::abs(sampleRate - sampleRate_) > 0.5;
    sampleRate_ = sampleRate;
    blockSize_ = juce::jmax(16, blockSize);
    liveMidi_.reset(sampleRate_);
    liveBlock_.ensureSize(4096);
    zeros_.assign(static_cast<size_t>(blockSize_), 0.0f);
    mix_.setSize(kMaxPluginChannels, blockSize_);
    if (rateChanged) position_.store(0);
    prepareSong(*song_);
    allocateTrackState();
    updateCompensation();
}

void AudioEngine::preparePlugin(juce::AudioPluginInstance& p, TrackKind kind) const {
    // stereo in and out (no input for an instrument), else whatever the plugin prefers
    juce::AudioProcessor::BusesLayout stereo;
    if (p.getBusCount(true) > 0 && kind == TrackKind::audio) stereo.inputBuses.add(juce::AudioChannelSet::stereo());
    else if (p.getBusCount(true) > 0) stereo.inputBuses.add(juce::AudioChannelSet::disabled());
    for (int i = 1; i < p.getBusCount(true); ++i) stereo.inputBuses.add(juce::AudioChannelSet::disabled());
    stereo.outputBuses.add(juce::AudioChannelSet::stereo());
    for (int i = 1; i < p.getBusCount(false); ++i) stereo.outputBuses.add(juce::AudioChannelSet::disabled());
    if (!p.setBusesLayout(stereo)) p.enableAllBuses();
    p.setRateAndBufferSizeDetails(sampleRate_, blockSize_);
    p.prepareToPlay(sampleRate_, blockSize_);
}

void AudioEngine::prepareSong(Song& s) {
    for (auto& t : s.tracks) {
        for (size_t i = 0; i < t->plugins.size(); ++i)
            preparePlugin(*t->plugins[i], i == 0 && t->kind == TrackKind::instrument ? TrackKind::instrument : TrackKind::audio);
        for (auto& c : t->clips)
            if (c.audio != nullptr && std::abs(c.audio->sampleRate - sampleRate_) > 0.5) {
                juce::String error;
                if (auto reloaded = loadAudioSource(c.audio->file, sampleRate_, error)) c.audio = reloaded;
            }
    }
    for (auto& p : s.masterPlugins) preparePlugin(*p, TrackKind::audio);
}

void AudioEngine::allocateTrackState() {
    std::vector<std::unique_ptr<TrackState>> next;
    for (auto& t : song_->tracks) {
        std::unique_ptr<TrackState> st;
        for (auto& old : states_)
            if (old != nullptr && old->trackId == t->id) st = std::move(old);
        if (st == nullptr) {
            st = std::make_unique<TrackState>();
            st->trackId = t->id;
        }
        st->buffer.setSize(kMaxPluginChannels, blockSize_, false, false, true);
        st->midi.ensureSize(2048);
        if (st->delay.getNumSamples() != kDelayLength) {
            st->delay.setSize(2, kDelayLength);
            st->delay.clear();
            st->delayWrite = 0;
        }
        next.push_back(std::move(st));
    }
    states_ = std::move(next);
}

AudioEngine::TrackState* AudioEngine::stateFor(int trackId) {
    for (auto& s : states_)
        if (s->trackId == trackId) return s.get();
    return nullptr;
}

void AudioEngine::updateCompensation() {
    int slowest = 0;
    for (auto& t : song_->tracks) slowest = juce::jmax(slowest, t->latencySamples());
    for (auto& t : song_->tracks)
        t->compensation.store(juce::jlimit(0, kDelayLength - blockSize_ - 1, slowest - t->latencySamples()));
}

// ------------------------------------------------------------------ song
void AudioEngine::newSong(const juce::String& name) {
    auto s = std::make_unique<Song>();
    s->name = name;
    setSong(std::move(s));
    auto* voice = addTrack(TrackKind::audio, "Voix");
    voice->monitor.store(false);
    juce::String error;
    if (auto* info = findSouqPlugin("keys")) addInstrumentTrack(describe(*info), error);
}

void AudioEngine::setSong(std::unique_ptr<Song> s) {
    stop();
    prepareSong(*s);
    std::unique_ptr<Song> old;
    {
        const juce::ScopedLock sl(lock_);
        old = std::move(song_);
        song_ = std::move(s);
        position_.store(0);
        allocateTrackState();
        updateCompensation();
    }
    old.reset();  // plugins deleted outside the lock
    if (onSongReplaced) onSongReplaced();
}

void AudioEngine::edit(const std::function<void(Song&)>& change) {
    {
        const juce::ScopedLock sl(lock_);
        change(*song_);
        allocateTrackState();
        updateCompensation();
    }
    if (onSongEdited) onSongEdited();
}

// ------------------------------------------------------------------ tracks, plugins, clips
Track* AudioEngine::addTrack(TrackKind kind, const juce::String& name) {
    Track* added = nullptr;
    edit([&](Song& s) {
        auto t = std::make_unique<Track>();
        t->id = s.nextTrackId++;
        t->kind = kind;
        t->name = name.isNotEmpty() ? name : (kind == TrackKind::audio ? "Audio " : "Instrument ") + juce::String(t->id);
        t->colour = trackColour(static_cast<int>(s.tracks.size()));
        added = t.get();
        s.tracks.push_back(std::move(t));
    });
    return added;
}

std::unique_ptr<juce::AudioPluginInstance> AudioEngine::createPlugin(const juce::PluginDescription& desc, juce::String& error) {
    return host_.create(desc, sampleRate_, blockSize_, error);
}

Track* AudioEngine::addInstrumentTrack(const juce::PluginDescription& instrument, juce::String& error) {
    auto plugin = createPlugin(instrument, error);
    if (plugin == nullptr) return nullptr;
    preparePlugin(*plugin, TrackKind::instrument);
    Track* added = nullptr;
    edit([&](Song& s) {
        auto t = std::make_unique<Track>();
        t->id = s.nextTrackId++;
        t->kind = TrackKind::instrument;
        t->name = instrument.name.replace("SouqSound ", "");
        t->colour = trackColour(static_cast<int>(s.tracks.size()));
        t->plugins.push_back(std::move(plugin));
        added = t.get();
        s.tracks.push_back(std::move(t));
    });
    if (midiTarget_.load() == 0 || song_->findTrack(midiTarget_.load()) == nullptr) midiTarget_.store(added->id);
    return added;
}

void AudioEngine::removeTrack(int trackId) {
    std::unique_ptr<Track> removed;
    edit([&](Song& s) {
        for (auto it = s.tracks.begin(); it != s.tracks.end(); ++it)
            if ((*it)->id == trackId) {
                removed = std::move(*it);
                s.tracks.erase(it);
                break;
            }
    });
    if (midiTarget_.load() == trackId) midiTarget_.store(0);
}

bool AudioEngine::insertPlugin(Track& track, const juce::PluginDescription& desc, int index, juce::String& error) {
    auto plugin = createPlugin(desc, error);
    if (plugin == nullptr) return false;
    if (plugin->getPluginDescription().isInstrument || desc.isInstrument) {
        error = desc.name + " est un instrument : créez une piste instrument pour lui.";
        return false;
    }
    preparePlugin(*plugin, TrackKind::audio);
    edit([&](Song&) {
        const int first = track.kind == TrackKind::instrument ? 1 : 0;
        const int n = static_cast<int>(track.plugins.size());
        const int at = index < 0 ? n : juce::jlimit(first, n, index);
        track.plugins.insert(track.plugins.begin() + at, std::move(plugin));
    });
    return true;
}

bool AudioEngine::insertMasterPlugin(const juce::PluginDescription& desc, juce::String& error) {
    auto plugin = createPlugin(desc, error);
    if (plugin == nullptr) return false;
    if (desc.isInstrument) {
        error = desc.name + " est un instrument.";
        return false;
    }
    preparePlugin(*plugin, TrackKind::audio);
    edit([&](Song& s) { s.masterPlugins.push_back(std::move(plugin)); });
    return true;
}

void AudioEngine::removePlugin(Track* track, int index) {
    std::unique_ptr<juce::AudioPluginInstance> removed;
    edit([&](Song& s) {
        auto& list = track != nullptr ? track->plugins : s.masterPlugins;
        if (index < 0 || index >= static_cast<int>(list.size())) return;
        if (track != nullptr && track->kind == TrackKind::instrument && index == 0) return;  // the instrument stays
        removed = std::move(list[static_cast<size_t>(index)]);
        list.erase(list.begin() + index);
    });
}

void AudioEngine::movePlugin(Track* track, int from, int to) {
    edit([&](Song& s) {
        auto& list = track != nullptr ? track->plugins : s.masterPlugins;
        const int first = track != nullptr && track->kind == TrackKind::instrument ? 1 : 0;
        const int n = static_cast<int>(list.size());
        if (from < first || from >= n || to < first || to >= n || from == to) return;
        auto p = std::move(list[static_cast<size_t>(from)]);
        list.erase(list.begin() + from);
        list.insert(list.begin() + to, std::move(p));
    });
}

bool AudioEngine::importAudio(Track& track, const juce::File& file, double at, juce::String& error) {
    if (track.kind != TrackKind::audio) {
        error = "Déposez les fichiers audio sur une piste audio.";
        return false;
    }
    auto source = loadAudioSource(file, sampleRate_, error);
    if (source == nullptr) return false;
    Clip c;
    c.name = file.getFileNameWithoutExtension();
    c.start = juce::jmax(0.0, at);
    c.length = source->lengthSeconds();
    c.audio = source;
    addClip(track, std::move(c));
    return true;
}

void AudioEngine::addClip(Track& track, Clip clip) {
    edit([&](Song&) { track.clips.push_back(std::move(clip)); });
}

void AudioEngine::removeClip(Track& track, int index) {
    edit([&](Song&) {
        if (index >= 0 && index < static_cast<int>(track.clips.size())) track.clips.erase(track.clips.begin() + index);
    });
    flushNotes_.store(true);
}

void AudioEngine::moveClip(Track& track, int index, double newStart, Track* toTrack) {
    edit([&](Song&) {
        if (index < 0 || index >= static_cast<int>(track.clips.size())) return;
        auto& c = track.clips[static_cast<size_t>(index)];
        c.start = juce::jmax(0.0, newStart);
        if (toTrack != nullptr && toTrack != &track && (toTrack->kind == TrackKind::instrument) == c.isMidi()) {
            toTrack->clips.push_back(std::move(c));
            track.clips.erase(track.clips.begin() + index);
        }
    });
    flushNotes_.store(true);
}

// ------------------------------------------------------------------ transport
double AudioEngine::position() const { return static_cast<double>(position_.load()) / sampleRate_; }

void AudioEngine::setPosition(double seconds) {
    if (recording_) return;
    position_.store(static_cast<int64_t>(std::llround(juce::jmax(0.0, seconds) * sampleRate_)));
    flushNotes_.store(true);
}

void AudioEngine::play() {
    {
        const juce::ScopedLock sl(lock_);
        updateCompensation();
    }
    metronomeLeft_ = 0;
    playing_.store(true);
}

void AudioEngine::stop() {
    const bool wasRecording = recording_.load();
    playing_.store(false);
    flushNotes_.store(true);
    if (wasRecording) finishRecordings();
}

void AudioEngine::record() {
    if (recording_) return;
    startRecordings();
    playing_.store(true);
}

void AudioEngine::startRecordings() {
    const juce::ScopedLock sl(lock_);
    updateCompensation();
    takes_.clear();
    const auto folder = song_->recordingsFolder();
    folder.createDirectory();
    int slowest = 0;
    for (auto& t : song_->tracks) slowest = juce::jmax(slowest, t->latencySamples());
    int master = 0;
    for (auto& p : song_->masterPlugins) master += juce::jmax(0, p->getLatencySamples());

    for (auto& t : song_->tracks) {
        if (!t->armed.load()) continue;
        auto take = std::make_unique<Take>();
        take->trackId = t->id;
        if (t->kind == TrackKind::instrument) {
            take->midi = true;
            take->events.reserve(kMaxTakeEvents);
            midiTarget_.store(t->id);
        } else {
            take->file = folder.getNonexistentChildFile(juce::File::createLegalFileName(t->name) + " - prise", ".wav", false);
            std::unique_ptr<juce::OutputStream> out(take->file.createOutputStream());
            if (out == nullptr) continue;
            juce::WavAudioFormat wav;
            auto writer = wav.createWriterFor(out, juce::AudioFormatWriterOptions{}
                                                       .withSampleRate(sampleRate_)
                                                       .withNumChannels(1)
                                                       .withBitsPerSample(24));
            if (writer == nullptr) continue;
            take->writer = std::make_unique<juce::AudioFormatWriter::ThreadedWriter>(writer.release(), writerThread_,
                                                                                    static_cast<int>(sampleRate_ * 4));
        }
        takes_.push_back(std::move(take));
    }
    // what the singer hears is late by the device and the plugins: take that off the takes
    recordStart_ = position_.load();
    recordLatencyTotal_ = recordLatency_ + slowest + master;
    recording_.store(true);
}

void AudioEngine::finishRecordings() {
    recording_.store(false);
    std::vector<std::unique_ptr<Take>> takes;
    int64_t stopPos = 0;
    {
        const juce::ScopedLock sl(lock_);
        takes = std::move(takes_);
        takes_.clear();
        stopPos = position_.load();
    }
    const double start = static_cast<double>(recordStart_) / sampleRate_;
    const double latency = static_cast<double>(recordLatencyTotal_) / sampleRate_;
    bool added = false;
    for (auto& take : takes) {
        auto* track = song_->findTrack(take->trackId);
        if (track == nullptr) continue;
        Clip c;
        if (take->midi) {
            for (auto& [t, m] : take->events) {
                auto msg = m;
                msg.setTimeStamp(juce::jmax(0.0, t - latency));
                c.midi.addEvent(msg);
            }
            if (c.midi.getNumEvents() == 0) continue;
            c.midi.sort();
            c.midi.updateMatchedPairs();
            c.name = track->name + " - prise";
            c.start = start;
            c.length = juce::jmax(c.midi.getEndTime() + 0.05, static_cast<double>(stopPos - recordStart_) / sampleRate_);
        } else {
            take->writer.reset();  // flushes and closes the file
            juce::String error;
            auto source = loadAudioSource(take->file, sampleRate_, error);
            if (source == nullptr) continue;
            c.name = take->file.getFileNameWithoutExtension();
            c.audio = source;
            c.start = start;
            c.offset = juce::jmin(latency, source->lengthSeconds());
            c.length = source->lengthSeconds() - c.offset;
            if (c.length <= 0.0) continue;
        }
        addClip(*track, std::move(c));
        added = true;
    }
    if (added && onRecordingAdded) onRecordingAdded();
}

// ------------------------------------------------------------------ live MIDI
void AudioEngine::handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& m) {
    liveMidi_.addMessageToQueue(m);
}

// ------------------------------------------------------------------ processing
void AudioEngine::audioDeviceIOCallbackWithContext(const float* const* inputs, int numInputs, float* const* outputs,
                                                   int numOutputs, int numSamples,
                                                   const juce::AudioIODeviceCallbackContext&) {
    for (int ch = 0; ch < numOutputs; ++ch)
        if (outputs[ch] != nullptr) juce::FloatVectorOperations::clear(outputs[ch], numSamples);
    if (rendering_.load()) return;

    // in steps of at most the prepared block size
    int done = 0;
    while (done < numSamples) {
        const int n = juce::jmin(blockSize_, numSamples - done);
        const float* in[kMaxPluginChannels]{};
        float* out[kMaxPluginChannels]{};
        const int numIn = juce::jmin(numInputs, kMaxPluginChannels);
        const int numOut = juce::jmin(numOutputs, kMaxPluginChannels);
        for (int ch = 0; ch < numIn; ++ch) in[ch] = inputs[ch] != nullptr ? inputs[ch] + done : nullptr;
        for (int ch = 0; ch < numOut; ++ch) out[ch] = outputs[ch] != nullptr ? outputs[ch] + done : nullptr;
        processBlock(in, numIn, out, numOut, n);
        done += n;
    }
}

void AudioEngine::readClips(Track& t, int64_t pos, int numSamples, juce::AudioBuffer<float>& out, juce::MidiBuffer& midi) {
    const int64_t blockEnd = pos + numSamples;
    for (auto& c : t.clips) {
        const auto cs = static_cast<int64_t>(std::llround(c.start * sampleRate_));
        const auto ce = static_cast<int64_t>(std::llround(c.end() * sampleRate_));
        if (ce <= pos || cs >= blockEnd) continue;
        const int64_t from = juce::jmax(pos, cs), to = juce::jmin(blockEnd, ce);

        if (c.audio != nullptr) {
            const auto& src = c.audio->buffer;
            const int64_t srcOffset = static_cast<int64_t>(std::llround(c.offset * sampleRate_));
            for (int64_t s = from; s < to; ++s) {
                const int64_t si = s - cs + srcOffset;
                if (si < 0 || si >= src.getNumSamples()) continue;
                float g = c.gain;
                const int64_t fromStart = s - cs, toEnd = ce - 1 - s;
                if (fromStart < kClipFade) g *= static_cast<float>(fromStart) / kClipFade;
                if (toEnd < kClipFade) g *= static_cast<float>(toEnd) / kClipFade;
                const int o = static_cast<int>(s - pos);
                out.addSample(0, o, src.getSample(0, static_cast<int>(si)) * g);
                out.addSample(1, o, src.getSample(1, static_cast<int>(si)) * g);
            }
        } else {
            const double clipFrom = static_cast<double>(from - cs) / sampleRate_;
            for (int i = c.midi.getNextIndexAtTime(clipFrom - 1.0e-9); i < c.midi.getNumEvents(); ++i) {
                const auto& m = c.midi.getEventPointer(i)->message;
                const auto at = cs + static_cast<int64_t>(std::llround(m.getTimeStamp() * sampleRate_));
                if (at >= to) break;
                if (at < from) continue;
                midi.addEvent(m, static_cast<int>(at - pos));
            }
            if (ce > pos && ce <= blockEnd)  // the clip ends here: no note may hang on
                for (int ch = 1; ch <= 16; ++ch)
                    midi.addEvent(juce::MidiMessage::allNotesOff(ch), juce::jmax(0, static_cast<int>(ce - pos) - 1));
        }
    }
}

void AudioEngine::renderTrack(Track& t, int64_t pos, int numSamples, const float* const* inputs, int numInputs, bool live,
                              bool anySolo) {
    auto* st = stateFor(t.id);
    if (st == nullptr) return;
    auto& buf = st->buffer;
    buf.clear(0, numSamples);
    st->midi.clear();

    if (flushNotes_.load())
        for (int ch = 1; ch <= 16; ++ch) st->midi.addEvent(juce::MidiMessage::allNotesOff(ch), 0);
    if (playing_.load()) readClips(t, pos, numSamples, buf, st->midi);
    if (live && t.kind == TrackKind::instrument && t.id == midiTarget_.load()) st->midi.addEvents(liveBlock_, 0, numSamples, 0);
    if (live && t.kind == TrackKind::audio && t.armed.load() && t.monitor.load()) {
        const int ch = t.inputChannel.load();
        if (ch >= 0 && ch < numInputs && inputs[ch] != nullptr) {
            buf.addFrom(0, 0, inputs[ch], numSamples);
            buf.addFrom(1, 0, inputs[ch], numSamples);
        }
    }

    for (auto& p : t.plugins) {
        if (p->isSuspended()) continue;
        const int nch = juce::jlimit(2, kMaxPluginChannels, juce::jmax(p->getTotalNumInputChannels(), p->getTotalNumOutputChannels()));
        for (int ch = 2; ch < nch; ++ch) buf.clear(ch, 0, numSamples);
        juce::AudioBuffer<float> view(buf.getArrayOfWritePointers(), nch, numSamples);
        const juce::ScopedLock pl(p->getCallbackLock());
        p->processBlock(view, st->midi);
    }

    // latency compensation
    if (const int d = t.compensation.load(); d > 0) {
        for (int i = 0; i < numSamples; ++i) {
            const int w = (st->delayWrite + i) & (kDelayLength - 1);
            const int r = (w - d) & (kDelayLength - 1);
            for (int ch = 0; ch < 2; ++ch) {
                st->delay.setSample(ch, w, buf.getSample(ch, i));
                buf.setSample(ch, i, st->delay.getSample(ch, r));
            }
        }
        st->delayWrite = (st->delayWrite + numSamples) & (kDelayLength - 1);
    }

    const bool audible = !t.mute.load() && (!anySolo || t.solo.load());
    const float g = audible ? dbToGain(t.volumeDb.load()) : 0.0f;
    const float pan = juce::jlimit(-1.0f, 1.0f, t.pan.load());
    const float gl = g * juce::jmin(1.0f, 1.0f - pan), gr = g * juce::jmin(1.0f, 1.0f + pan);
    buf.applyGainRamp(0, 0, numSamples, st->gainL, gl);
    buf.applyGainRamp(1, 0, numSamples, st->gainR, gr);
    st->gainL = gl;
    st->gainR = gr;
    t.peakL.store(juce::jmax(t.peakL.load() * 0.9f, buf.getMagnitude(0, 0, numSamples)));
    t.peakR.store(juce::jmax(t.peakR.load() * 0.9f, buf.getMagnitude(1, 0, numSamples)));
    mix_.addFrom(0, 0, buf, 0, 0, numSamples);
    mix_.addFrom(1, 0, buf, 1, 0, numSamples);
}

void AudioEngine::addMetronome(float* const* outputs, int numOutputs, int64_t pos, int numSamples) {
    const double beat = 60.0 / juce::jlimit(20.0, 400.0, song_->bpm.load()) * sampleRate_;
    const int perBar = juce::jmax(1, song_->beatsPerBar.load());
    for (int i = 0; i < numSamples; ++i) {
        const int64_t s = pos + i;
        const double b = static_cast<double>(s) / beat;
        const auto beatIndex = static_cast<int64_t>(std::floor(b));
        if (static_cast<int64_t>(std::floor(static_cast<double>(s - 1) / beat)) != beatIndex || s == 0) {
            metronomeLeft_ = static_cast<int>(0.04 * sampleRate_);
            metronomeFreq_ = beatIndex % perBar == 0 ? 1600.0f : 1000.0f;
            metronomePhase_ = 0.0;
        }
        if (metronomeLeft_ > 0) {
            const float env = static_cast<float>(metronomeLeft_) / static_cast<float>(0.04 * sampleRate_);
            const float v = 0.3f * env * env * static_cast<float>(std::sin(metronomePhase_));
            metronomePhase_ += juce::MathConstants<double>::twoPi * metronomeFreq_ / sampleRate_;
            --metronomeLeft_;
            for (int ch = 0; ch < juce::jmin(2, numOutputs); ++ch)
                if (outputs[ch] != nullptr) outputs[ch][i] += v;
        }
    }
}

void AudioEngine::processBlock(const float* const* inputs, int numInputs, float* const* outputs, int numOutputs,
                               int numSamples) {
    for (int ch = 0; ch < numOutputs; ++ch)
        if (outputs[ch] != nullptr) juce::FloatVectorOperations::clear(outputs[ch], numSamples);
    const juce::ScopedTryLock sl(lock_);
    if (!sl.isLocked() || numSamples > blockSize_ || song_ == nullptr) return;

    const bool live = !rendering_.load();
    liveBlock_.clear();
    if (live) liveMidi_.removeNextBlockOfMessages(liveBlock_, numSamples);
    const bool playing = playing_.load();
    const int64_t pos = position_.load();

    // recordings: the raw input of armed audio tracks, the live MIDI of the armed instrument
    if (live && playing && recording_.load()) {
        for (auto& take : takes_) {
            if (take->midi) {
                for (const auto meta : liveBlock_) {
                    const auto m = meta.getMessage();
                    if (recordableMidi(m) && take->events.size() < take->events.capacity())
                        take->events.emplace_back(static_cast<double>(pos - recordStart_ + meta.samplePosition) / sampleRate_, m);
                }
            } else if (take->writer != nullptr) {
                const auto* track = song_->findTrack(take->trackId);
                const int ch = track != nullptr ? track->inputChannel.load() : 0;
                const float* data = ch >= 0 && ch < numInputs && inputs[ch] != nullptr ? inputs[ch] : zeros_.data();
                take->writer->write(&data, numSamples);
            }
        }
    }

    bool anySolo = false;
    for (auto& t : song_->tracks) anySolo = anySolo || t->solo.load();
    mix_.clear(0, numSamples);
    for (auto& t : song_->tracks) renderTrack(*t, pos, numSamples, inputs, numInputs, live, anySolo);
    flushNotes_.store(false);

    for (auto& p : song_->masterPlugins) {
        if (p->isSuspended()) continue;
        const int nch = juce::jlimit(2, kMaxPluginChannels, juce::jmax(p->getTotalNumInputChannels(), p->getTotalNumOutputChannels()));
        for (int ch = 2; ch < nch; ++ch) mix_.clear(ch, 0, numSamples);
        juce::AudioBuffer<float> view(mix_.getArrayOfWritePointers(), nch, numSamples);
        juce::MidiBuffer none;
        const juce::ScopedLock pl(p->getCallbackLock());
        p->processBlock(view, none);
    }
    const float mg = dbToGain(song_->masterVolumeDb.load());
    mix_.applyGainRamp(0, 0, numSamples, masterGain_, mg);
    mix_.applyGainRamp(1, 0, numSamples, masterGain_, mg);
    masterGain_ = mg;
    song_->masterPeakL.store(juce::jmax(song_->masterPeakL.load() * 0.9f, mix_.getMagnitude(0, 0, numSamples)));
    song_->masterPeakR.store(juce::jmax(song_->masterPeakR.load() * 0.9f, mix_.getMagnitude(1, 0, numSamples)));

    for (int ch = 0; ch < juce::jmin(2, numOutputs); ++ch)
        if (outputs[ch] != nullptr) juce::FloatVectorOperations::copy(outputs[ch], mix_.getReadPointer(ch), numSamples);
    if (numOutputs == 1 && outputs[0] != nullptr) {  // mono device: both sides
        juce::FloatVectorOperations::add(outputs[0], mix_.getReadPointer(1), numSamples);
        juce::FloatVectorOperations::multiply(outputs[0], 0.5f, numSamples);
    }

    if (playing) {
        if (live && song_->metronome.load()) addMetronome(outputs, numOutputs, pos, numSamples);
        position_.store(pos + numSamples);
    }
}

// ------------------------------------------------------------------ export
bool AudioEngine::exportWav(const juce::File& file, int bitDepth, juce::String& error, std::atomic<float>* progress,
                            double tailSeconds) {
    if (recording_) stop();
    const juce::ScopedLock sl(lock_);
    const double length = song_->lengthSeconds();
    if (length <= 0.0) {
        error = "La chanson est vide : enregistrez ou ajoutez un clip avant d'exporter.";
        return false;
    }
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> out(file.createOutputStream());
    if (out == nullptr) {
        error = "Impossible d'écrire " + file.getFullPathName();
        return false;
    }
    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor(out, juce::AudioFormatWriterOptions{}
                                               .withSampleRate(sampleRate_)
                                               .withNumChannels(2)
                                               .withBitsPerSample(bitDepth));
    if (writer == nullptr) {
        error = "Format WAV non disponible en " + juce::String(bitDepth) + " bits";
        return false;
    }

    // the same processing, offline: from the start, every plugin reset and told so
    const bool wasPlaying = playing_.load();
    const int64_t wasAt = position_.load();
    rendering_.store(true);
    auto forEachPlugin = [this](const std::function<void(juce::AudioPluginInstance&)>& f) {
        for (auto& t : song_->tracks)
            for (auto& p : t->plugins) f(*p);
        for (auto& p : song_->masterPlugins) f(*p);
    };
    forEachPlugin([](juce::AudioPluginInstance& p) {
        p.setNonRealtime(true);
        p.reset();
    });
    for (auto& s : states_) {
        s->delay.clear();
        s->delayWrite = 0;
    }
    updateCompensation();
    int master = 0;
    for (auto& p : song_->masterPlugins) master += juce::jmax(0, p->getLatencySamples());
    int slowest = 0;
    for (auto& t : song_->tracks) slowest = juce::jmax(slowest, t->latencySamples());
    const int latency = slowest + master;  // dropped from the start of the file

    position_.store(0);
    playing_.store(true);
    flushNotes_.store(true);
    const auto total = static_cast<int64_t>(std::ceil((length + tailSeconds) * sampleRate_)) + latency;
    juce::AudioBuffer<float> block(2, blockSize_);
    int64_t done = 0;
    bool ok = true;
    while (done < total) {
        const int n = static_cast<int>(juce::jmin<int64_t>(blockSize_, total - done));
        float* outs[2] = {block.getWritePointer(0), block.getWritePointer(1)};
        processBlock(nullptr, 0, outs, 2, n);
        const int skip = static_cast<int>(juce::jlimit<int64_t>(0, n, latency - done));
        if (n - skip > 0) {
            const float* chans[2] = {block.getReadPointer(0) + skip, block.getReadPointer(1) + skip};
            ok = ok && writer->writeFromFloatArrays(chans, 2, n - skip);
        }
        done += n;
        if (progress != nullptr) progress->store(static_cast<float>(done) / static_cast<float>(total));
    }
    writer.reset();

    forEachPlugin([](juce::AudioPluginInstance& p) {
        p.setNonRealtime(false);
        p.reset();
    });
    playing_.store(wasPlaying);
    position_.store(wasAt);
    flushNotes_.store(true);
    rendering_.store(false);
    if (!ok) {
        error = "Erreur d'écriture pendant l'export.";
        file.deleteFile();
    }
    return ok;
}

}  // namespace souqstudio
