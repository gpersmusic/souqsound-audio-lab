#include "SongFile.h"

namespace souqstudio {

namespace {
const juce::Identifier kSong{"SouqSong"}, kTrack{"Track"}, kPlugin{"Plugin"}, kClip{"Clip"}, kMaster{"Master"};
constexpr int kFormatVersion = 1;

juce::ValueTree pluginToValueTree(juce::AudioPluginInstance& p) {
    juce::ValueTree v(kPlugin);
    if (auto xml = p.getPluginDescription().createXml()) v.setProperty("description", xml->toString(juce::XmlElement::TextFormat().singleLine()), nullptr);
    juce::MemoryBlock state;
    p.getStateInformation(state);
    v.setProperty("state", state.toBase64Encoding(), nullptr);
    v.setProperty("bypassed", p.isSuspended(), nullptr);
    return v;
}

std::unique_ptr<juce::AudioPluginInstance> pluginFromValueTree(const juce::ValueTree& v, AudioEngine& engine,
                                                               juce::StringArray& warnings) {
    juce::PluginDescription desc;
    auto xml = juce::parseXML(v["description"].toString());
    if (xml == nullptr || !desc.loadFromXml(*xml)) {
        warnings.add("Un plugin illisible a été ignoré.");
        return {};
    }
    juce::String error;
    auto p = engine.createPlugin(desc, error);
    if (p == nullptr) {
        warnings.add(desc.name + " introuvable sur cet ordinateur" + (error.isNotEmpty() ? " (" + error + ")" : juce::String()));
        return {};
    }
    juce::MemoryBlock state;
    if (state.fromBase64Encoding(v["state"].toString()) && state.getSize() > 0)
        p->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    p->suspendProcessing(static_cast<bool>(v["bypassed"]));
    return p;
}

// MIDI: one line per event, "seconds hex-bytes"
juce::String midiToText(const juce::MidiMessageSequence& seq) {
    juce::StringArray lines;
    for (auto* e : seq)
        lines.add(juce::String(e->message.getTimeStamp(), 6) + " " +
                  juce::String::toHexString(e->message.getRawData(), e->message.getRawDataSize(), 0));
    return lines.joinIntoString("\n");
}

juce::MidiMessageSequence midiFromText(const juce::String& text) {
    juce::MidiMessageSequence seq;
    for (auto& line : juce::StringArray::fromLines(text)) {
        const auto t = line.upToFirstOccurrenceOf(" ", false, false).getDoubleValue();
        juce::MemoryBlock bytes;
        bytes.loadFromHexString(line.fromFirstOccurrenceOf(" ", false, false));
        if (bytes.getSize() == 0 || bytes.getSize() > 3) continue;
        seq.addEvent(juce::MidiMessage(bytes.getData(), static_cast<int>(bytes.getSize()), t));
    }
    seq.sort();
    seq.updateMatchedPairs();
    return seq;
}
}  // namespace

juce::File songsFolder() {
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("SouqSound Studio");
}

juce::File newSongFile(const juce::String& name) {
    const auto clean = juce::File::createLegalFileName(name.trim().isEmpty() ? juce::String("Nouvelle chanson") : name.trim());
    auto folder = songsFolder().getNonexistentChildFile(clean, {}, false);
    return folder.getChildFile(folder.getFileName() + kSongExtension);
}

juce::ValueTree songToValueTree(Song& song, const juce::File& songFile) {
    const auto folder = songFile.getParentDirectory();
    juce::ValueTree root(kSong);
    root.setProperty("version", kFormatVersion, nullptr);
    root.setProperty("app", juce::String("SouqSound Studio ") + JUCE_APPLICATION_VERSION_STRING, nullptr);
    root.setProperty("name", song.name, nullptr);
    root.setProperty("bpm", song.bpm.load(), nullptr);
    root.setProperty("beatsPerBar", song.beatsPerBar.load(), nullptr);
    root.setProperty("metronome", song.metronome.load(), nullptr);
    root.setProperty("masterVolume", song.masterVolumeDb.load(), nullptr);

    for (auto& t : song.tracks) {
        juce::ValueTree tv(kTrack);
        tv.setProperty("name", t->name, nullptr);
        tv.setProperty("kind", t->kind == TrackKind::instrument ? "instrument" : "audio", nullptr);
        tv.setProperty("colour", t->colour.toString(), nullptr);
        tv.setProperty("volume", t->volumeDb.load(), nullptr);
        tv.setProperty("pan", t->pan.load(), nullptr);
        tv.setProperty("mute", t->mute.load(), nullptr);
        tv.setProperty("solo", t->solo.load(), nullptr);
        tv.setProperty("input", t->inputChannel.load(), nullptr);
        for (auto& p : t->plugins) tv.appendChild(pluginToValueTree(*p), nullptr);
        for (auto& c : t->clips) {
            juce::ValueTree cv(kClip);
            cv.setProperty("name", c.name, nullptr);
            cv.setProperty("start", c.start, nullptr);
            cv.setProperty("length", c.length, nullptr);
            cv.setProperty("offset", c.offset, nullptr);
            cv.setProperty("gain", c.gain, nullptr);
            if (c.audio != nullptr) {
                const auto& f = c.audio->file;
                cv.setProperty("file", f.isAChildOf(folder) ? f.getRelativePathFrom(folder) : f.getFullPathName(), nullptr);
            } else {
                cv.setProperty("midi", midiToText(c.midi), nullptr);
            }
            tv.appendChild(cv, nullptr);
        }
        root.appendChild(tv, nullptr);
    }
    juce::ValueTree master(kMaster);
    for (auto& p : song.masterPlugins) master.appendChild(pluginToValueTree(*p), nullptr);
    root.appendChild(master, nullptr);
    return root;
}

bool saveSong(Song& song, const juce::File& file, juce::String& error) {
    file.getParentDirectory().createDirectory();
    auto xml = songToValueTree(song, file).createXml();
    if (xml == nullptr || !xml->writeTo(file)) {
        error = "Impossible d'enregistrer " + file.getFullPathName();
        return false;
    }
    song.file = file;
    song.name = file.getFileNameWithoutExtension();
    return true;
}

std::unique_ptr<Song> loadSong(const juce::File& file, AudioEngine& engine, juce::StringArray& warnings, juce::String& error) {
    auto xml = juce::parseXML(file);
    if (xml == nullptr || !xml->hasTagName(kSong.toString())) {
        error = file.getFileName() + " n'est pas une chanson SouqSound Studio.";
        return {};
    }
    const auto root = juce::ValueTree::fromXml(*xml);
    const auto folder = file.getParentDirectory();
    auto song = std::make_unique<Song>();
    song->file = file;
    song->name = file.getFileNameWithoutExtension();
    song->bpm.store(juce::jlimit(20.0, 400.0, static_cast<double>(root.getProperty("bpm", 90.0))));
    song->beatsPerBar.store(juce::jlimit(1, 16, static_cast<int>(root.getProperty("beatsPerBar", 4))));
    song->metronome.store(root.getProperty("metronome", true));
    song->masterVolumeDb.store(root.getProperty("masterVolume", 0.0f));

    for (const auto& tv : root) {
        if (tv.hasType(kMaster)) {
            for (const auto& pv : tv)
                if (auto p = pluginFromValueTree(pv, engine, warnings)) song->masterPlugins.push_back(std::move(p));
            continue;
        }
        if (!tv.hasType(kTrack)) continue;
        auto t = std::make_unique<Track>();
        t->id = song->nextTrackId++;
        t->name = tv["name"].toString();
        t->kind = tv["kind"].toString() == "instrument" ? TrackKind::instrument : TrackKind::audio;
        t->colour = tv.hasProperty("colour") ? juce::Colour::fromString(tv["colour"].toString())
                                             : trackColour(static_cast<int>(song->tracks.size()));
        t->volumeDb.store(tv.getProperty("volume", 0.0f));
        t->pan.store(tv.getProperty("pan", 0.0f));
        t->mute.store(tv.getProperty("mute", false));
        t->solo.store(tv.getProperty("solo", false));
        t->inputChannel.store(tv.getProperty("input", 0));
        for (const auto& cv : tv) {
            if (cv.hasType(kPlugin)) {
                if (auto p = pluginFromValueTree(cv, engine, warnings)) t->plugins.push_back(std::move(p));
                continue;
            }
            if (!cv.hasType(kClip)) continue;
            Clip c;
            c.name = cv["name"].toString();
            c.start = cv["start"];
            c.length = cv["length"];
            c.offset = cv["offset"];
            c.gain = cv.getProperty("gain", 1.0f);
            if (cv.hasProperty("file")) {
                const auto path = cv["file"].toString();
                const auto f = juce::File::isAbsolutePath(path) ? juce::File(path) : folder.getChildFile(path);
                juce::String loadError;
                c.audio = loadAudioSource(f, engine.sampleRate(), loadError);
                if (c.audio == nullptr) {
                    warnings.add("Fichier audio manquant : " + path);
                    continue;
                }
            } else {
                c.midi = midiFromText(cv["midi"].toString());
            }
            t->clips.push_back(std::move(c));
        }
        song->tracks.push_back(std::move(t));
    }
    return song;
}

}  // namespace souqstudio
