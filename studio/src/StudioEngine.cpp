#include "StudioEngine.h"

#include "SouqPlugins.h"

namespace souqstudio {

juce::File songsFolder() {
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("SouqSound Studio");
}

juce::File newSongFile(const juce::String& name) {
    const auto clean = juce::File::createLegalFileName(name.trim().isEmpty() ? juce::String("Nouvelle chanson") : name.trim());
    auto folder = songsFolder().getNonexistentChildFile(clean, {}, false);
    return folder.getChildFile(folder.getFileName() + kSongExtension);
}

namespace {
struct HostedBehaviour : te::EngineBehaviour {
    bool autoInitialiseDeviceManager() override { return false; }
    bool addSystemAudioIODeviceTypes() override { return false; }
};
}  // namespace

StudioEngine::StudioEngine(std::unique_ptr<te::UIBehaviour> ui, bool hostedDevice)
    : engine_(std::make_unique<te::Engine>("SouqSound Studio", std::move(ui),
                                           hostedDevice ? std::make_unique<HostedBehaviour>() : nullptr)) {
    if (hostedDevice) {
        te::HostedAudioDeviceInterface::Parameters p;
        p.sampleRate = 48000.0;
        p.blockSize = 512;
        p.inputChannels = 1;
        p.outputChannels = 2;
        auto& hosted = engine_->getDeviceManager().getHostedAudioDeviceInterface();
        hosted.initialise(p);
        hosted.prepareToPlay(p.sampleRate, p.blockSize);
    }
    registerSouqPlugins(*engine_);
    engine_->getDeviceManager().rescanMidiDeviceList();  // not done by itself at start-up
    deviceWatcher_ = std::make_unique<DeviceWatcher>(*this);
    engine_->getDeviceManager().addChangeListener(deviceWatcher_.get());
}

void StudioEngine::devicesChanged() {
    if (edit_ == nullptr) return;
    prepareInputs();
    for (auto* t : tracks())
        if (t->itemID == midiFocus_) setMidiFocus(t);
}

StudioEngine::~StudioEngine() {
    engine_->getDeviceManager().removeChangeListener(deviceWatcher_.get());
    if (edit_ != nullptr) edit_->getTransport().stop(false, true);
    edit_.reset();
    engine_.reset();
}

juce::File StudioEngine::songFile() const {
    return edit_ != nullptr ? te::EditFileOperations(*edit_).getEditFile() : juce::File();
}

juce::String StudioEngine::songName() const { return songFile().getFileNameWithoutExtension(); }

// ------------------------------------------------------------------ song files
std::unique_ptr<te::Edit> StudioEngine::makeEdit(const juce::ValueTree& state, te::ProjectItemID id, const juce::File& file) {
    *songFile_ = file;
    // Tracktion writes media paths relative to the edit file itself (getRelativePathFrom on
    // the file) and, without a project, has no folder to read them back from: resolve them
    // from the song file, the exact inverse, so a song opens from wherever it is moved.
    auto current = songFile_;
    te::Edit::Options o{*engine_, state, id};
    o.role = te::Edit::forEditing;
    o.numUndoLevelsToStore = te::Edit::getDefaultNumUndoLevels();
    o.editFileRetriever = [current] { return *current; };
    o.filePathResolver = [current](const juce::String& path) -> juce::File {
        if (juce::File::isAbsolutePath(path)) return juce::File(path);
        return *current == juce::File() ? juce::File() : current->getChildFile(path);
    };
    o.numAudioTracks = 0;
    o.defaultMasterVolumedB = 0.0f;
    return te::Edit::createEdit(std::move(o));
}

void StudioEngine::attachSong(std::unique_ptr<te::Edit> edit) {
    if (edit_ != nullptr) edit_->getTransport().stop(false, true);
    edit_ = std::move(edit);
    edit_->playInStopEnabled = true;
    edit_->clickTrackEnabled = true;
    prepareInputs();
    if (onSongChanged) onSongChanged();
}

void StudioEngine::newEmptySong(const juce::File& file) {
    file.getParentDirectory().createDirectory();
    if (edit_ != nullptr) edit_->getTransport().stop(false, true);
    edit_.reset();
    const auto id = te::ProjectItemID::createNewID(te::ProjectID{});
    auto edit = makeEdit(te::loadEditFromFile(*engine_, juce::File(), id), id, file);
    edit->tempoSequence.getTempo(0)->setBpm(90.0);
    for (auto* t : te::getAudioTracks(*edit)) edit->deleteTrack(t);
    attachSong(std::move(edit));
}

void StudioEngine::newSong(const juce::File& file) {
    newEmptySong(file);
    addAudioTrack("Voix");
    addSouqInstrumentTrack("keys");
    save();
}

bool StudioEngine::openSong(const juce::File& file, juce::String& error) {
    if (!file.existsAsFile()) {
        error = "Fichier introuvable : " + file.getFullPathName();
        return false;
    }
    auto state = te::loadEditFromFile(*engine_, file, te::ProjectItemID{});
    if (!state.isValid()) {
        error = file.getFileName() + " n'est pas une chanson SouqSound Studio.";
        return false;
    }
    if (edit_ != nullptr) edit_->getTransport().stop(false, true);
    edit_.reset();
    auto id = te::ProjectItemID::fromProperty(state, te::IDs::projectID);
    if (!id.isValid()) id = te::ProjectItemID::createNewID(te::ProjectID{});
    auto edit = makeEdit(state, id, file);
    if (edit == nullptr) {
        error = "Impossible d'ouvrir " + file.getFileName();
        return false;
    }
    attachSong(std::move(edit));
    return true;
}

bool StudioEngine::save() {
    if (edit_ == nullptr) return false;
    bool saved = false;  // without a dialog the callback is called before save() returns
    te::EditFileOperations(*edit_).save(false, true, false, [&saved](bool ok) { saved = ok; });
    return saved;
}

bool StudioEngine::saveAs(const juce::File& file) {
    if (edit_ == nullptr) return false;
    file.getParentDirectory().createDirectory();
    *songFile_ = file;  // the edit reads its file through songFile_
    return save();
}

// ------------------------------------------------------------------ tracks
juce::Array<te::AudioTrack*> StudioEngine::tracks() const {
    return edit_ != nullptr ? te::getAudioTracks(*edit_) : juce::Array<te::AudioTrack*>();
}

te::AudioTrack* StudioEngine::addAudioTrack(const juce::String& name) {
    auto track = edit_->insertNewAudioTrack(te::TrackInsertPoint::getEndOfTracks(*edit_), nullptr);
    if (track == nullptr) return nullptr;
    track->setName(name.isNotEmpty() ? name : "Audio " + juce::String(tracks().size()));
    return track.get();
}

te::AudioTrack* StudioEngine::addInstrumentTrack(const juce::PluginDescription& instrument, const juce::String& name) {
    auto track = edit_->insertNewAudioTrack(te::TrackInsertPoint::getEndOfTracks(*edit_), nullptr);
    if (track == nullptr) return nullptr;
    track->setName(name.isNotEmpty() ? name : instrument.name.replace("SouqSound ", ""));
    insertPlugin(*track, instrument, 0);
    setMidiFocus(track.get());
    return track.get();
}

te::AudioTrack* StudioEngine::addSouqInstrumentTrack(const juce::String& souqId) {
    const auto* info = findSouqPlugin(souqId);
    return info != nullptr && info->instrument ? addInstrumentTrack(describe(*info)) : nullptr;
}

void StudioEngine::deleteTrack(te::AudioTrack& track) { edit_->deleteTrack(&track); }

TrackKind StudioEngine::kindOf(te::AudioTrack& track) {
    for (auto* p : track.pluginList.getPlugins())
        if (p->isSynth()) return TrackKind::instrument;
    return TrackKind::audio;
}

// ------------------------------------------------------------------ plugins
juce::Array<te::Plugin*> StudioEngine::userPlugins(te::PluginList& list) {
    juce::Array<te::Plugin*> out;
    for (auto* p : list.getPlugins())
        if (dynamic_cast<te::VolumeAndPanPlugin*>(p) == nullptr && dynamic_cast<te::LevelMeterPlugin*>(p) == nullptr)
            out.add(p);
    return out;
}

te::Plugin::Ptr StudioEngine::insertPlugin(te::AudioTrack& track, const juce::PluginDescription& desc, int index) {
    auto plugin = edit_->getPluginCache().createNewPlugin(te::ExternalPlugin::xmlTypeName, desc);
    if (plugin == nullptr) return {};
    if (index < 0) {
        // effects go before the volume fader and the meter
        index = track.pluginList.size();
        for (int i = 0; i < track.pluginList.size(); ++i)
            if (dynamic_cast<te::VolumeAndPanPlugin*>(track.pluginList[i]) != nullptr) {
                index = i;
                break;
            }
    }
    track.pluginList.insertPlugin(plugin, index, nullptr);
    return plugin;
}

te::Plugin::Ptr StudioEngine::insertMasterPlugin(const juce::PluginDescription& desc) {
    auto plugin = edit_->getPluginCache().createNewPlugin(te::ExternalPlugin::xmlTypeName, desc);
    if (plugin == nullptr) return {};
    auto& list = edit_->getMasterPluginList();
    list.insertPlugin(plugin, list.size(), nullptr);
    return plugin;
}

// ------------------------------------------------------------------ clips
te::WaveAudioClip::Ptr StudioEngine::importAudio(te::AudioTrack& track, const juce::File& original, te::TimePosition at) {
    // a copy goes into the song's "Audio" folder, so the song folder holds everything
    auto file = original;
    const auto folder = songFile().getParentDirectory().getChildFile("Audio");
    if (songFile() != juce::File() && !original.isAChildOf(songFile().getParentDirectory())) {
        folder.createDirectory();
        file = folder.getNonexistentChildFile(original.getFileNameWithoutExtension(), original.getFileExtension(), false);
        if (!original.copyFileTo(file)) file = original;
    }
    te::AudioFile audio(*engine_, file);
    if (!audio.isValid()) return {};
    const auto length = te::TimeDuration::fromSeconds(audio.getLength());
    return track.insertWaveClip(file.getFileNameWithoutExtension(), file, {{at, at + length}, {}}, false);
}

te::MidiClip::Ptr StudioEngine::addMidiClip(te::AudioTrack& track, te::TimeRange range) {
    return track.insertMIDIClip(track.getName(), range, nullptr);  // named after the track, not "New MIDI Clip"
}

// ------------------------------------------------------------------ inputs and transport
void StudioEngine::prepareInputs() {
    auto& dm = engine_->getDeviceManager();
    for (int i = 0; i < dm.getNumWaveInDevices(); ++i)
        if (auto* wip = dm.getWaveInDevice(i)) {
            wip->setStereoPair(false);
            wip->setMonitorMode(te::InputDevice::MonitorMode::automatic);
            wip->setEnabled(true);
        }
    for (auto& midi : dm.getMidiInDevices())
        if (midi != nullptr) {
            midi->setMonitorMode(te::InputDevice::MonitorMode::automatic);
            midi->setEnabled(true);
        }
    edit_->getTransport().ensureContextAllocated();
}

te::InputDeviceInstance* StudioEngine::firstAudioInput() const {
    if (edit_ == nullptr) return nullptr;
    for (auto* in : edit_->getAllInputDevices())
        if (in->getInputDevice().getDeviceType() == te::InputDevice::waveDevice) return in;
    return nullptr;
}

juce::Array<te::InputDeviceInstance*> StudioEngine::midiInputs() const {
    // every keyboard, but not Tracktion's "All MIDI Ins", which merges them (a note would
    // arrive twice)
    juce::Array<te::InputDeviceInstance*> out;
    if (edit_ == nullptr) return out;
    for (auto* in : edit_->getAllInputDevices())
        if (in->getInputDevice().isMidi() && in->getInputDevice().getDeviceID() != "all_midi_in") out.add(in);
    return out;
}

void StudioEngine::setArmed(te::AudioTrack& track, bool armed) {
    auto& um = edit_->getUndoManager();
    if (kindOf(track) == TrackKind::instrument) {
        if (armed) midiFocus_ = track.itemID;
        for (auto* in : midiInputs()) {
            if (armed) [[maybe_unused]] auto r = in->setTarget(track.itemID, true, &um);
            in->setRecordingEnabled(track.itemID, armed);
        }
    } else if (auto* in = firstAudioInput()) {
        if (armed) [[maybe_unused]] auto r = in->setTarget(track.itemID, false, &um);
        in->setRecordingEnabled(track.itemID, armed);
    }
}

bool StudioEngine::isArmed(te::AudioTrack& track) const {
    for (auto* in : edit_->getAllInputDevices())
        if (in->getTargets().contains(track.itemID) && in->isRecordingEnabled(track.itemID)) return true;
    return false;
}

void StudioEngine::setMidiFocus(te::AudioTrack* track) {
    if (track == nullptr || kindOf(*track) != TrackKind::instrument) return;
    midiFocus_ = track->itemID;
    for (auto* in : midiInputs())
        if (!in->getTargets().contains(track->itemID)) {
            bool wasArmed = false;
            for (auto id : in->getTargets()) wasArmed = wasArmed || in->isRecordingEnabled(id);
            [[maybe_unused]] auto r = in->setTarget(track->itemID, true, &edit_->getUndoManager());
            in->setRecordingEnabled(track->itemID, wasArmed);
        }
}

void StudioEngine::togglePlay() {
    auto& transport = edit_->getTransport();
    if (transport.isPlaying()) stop();
    else transport.play(false);
}

void StudioEngine::toggleRecord() {
    auto& transport = edit_->getTransport();
    if (transport.isRecording()) stop();
    else transport.record(false);
}

void StudioEngine::stop() {
    auto& transport = edit_->getTransport();
    const bool wasRecording = transport.isRecording();
    transport.stop(false, false);
    if (wasRecording) save();
}

// ------------------------------------------------------------------ export
te::TimeRange StudioEngine::songRange(double tailSeconds) const {
    edit_->invalidateStoredLength();
    const auto end = te::TimePosition() + edit_->getLength();
    return {te::TimePosition(), end + te::TimeDuration::fromSeconds(tailSeconds)};  // room for reverb tails
}

bool StudioEngine::exportWav(const juce::File& file, juce::String& error, std::atomic<float>* progress, int bitDepth,
                             double sampleRate, double tailSeconds) {
    if (edit_ == nullptr) {
        error = "Aucune chanson ouverte";
        return false;
    }
    if (edit_->getLength() <= te::TimeDuration()) {
        error = "La chanson est vide : enregistrez ou ajoutez un clip avant d'exporter.";
        return false;
    }
    // frees the live playback graph for the time of the render (Tracktion renders on its own graph)
    const te::Edit::ScopedRenderStatus renderStatus(*edit_, true);
    te::TransportControl::stopAllTransports(*engine_, false, true);
    for (auto* plugin : te::getAllPlugins(*edit_, true))
        if (auto* ext = dynamic_cast<te::ExternalPlugin*>(plugin))
            if (auto* instance = ext->getAudioPluginInstance()) clearPluginState(*instance);

    te::Renderer::Parameters p(*edit_);
    p.destFile = file;
    p.audioFormat = engine_->getAudioFileFormatManager().getWavFormat();
    p.bitDepth = bitDepth;
    p.sampleRateForAudio = sampleRate;
    p.blockSizeForAudio = 512;
    p.time = songRange(tailSeconds);
    p.tracksToDo = te::toBitSet(te::getAllTracks(*edit_));
    p.usePlugins = true;
    p.useMasterPlugins = true;
    p.canRenderInMono = false;
    p.ditheringEnabled = bitDepth < 32;

    file.deleteFile();
    file.getParentDirectory().createDirectory();
    std::atomic<float> localProgress{0.0f};
    auto task = te::render_utils::createRenderTask(p, "Export", progress != nullptr ? progress : &localProgress, nullptr);
    if (task == nullptr) {
        error = juce::String::fromUTF8("Rien à exporter : aucune piste ne produit de son.");
        return false;
    }
    while (task->runJob() == juce::ThreadPoolJob::jobNeedsRunningAgain) {}
    if (task->errorMessage.isNotEmpty()) {
        error = task->errorMessage;
        file.deleteFile();
        return false;
    }
    if (!file.existsAsFile()) {
        error = juce::String::fromUTF8("L'export n'a pas écrit de fichier.");
        return false;
    }
    return true;
}

}  // namespace souqstudio
