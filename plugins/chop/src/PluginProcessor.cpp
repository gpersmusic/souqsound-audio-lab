#include "PluginProcessor.h"

#include "PluginEditor.h"
#include "SouqInstrument.h"

using APVTS = juce::AudioProcessorValueTreeState;

namespace {
juce::StringArray noteNames() {
    juce::StringArray a;
    for (const char* n : {"Do", "Do#", "Ré", "Mib", "Mi", "Fa", "Fa#", "Sol", "Lab", "La", "Sib", "Si"}) a.add(juce::String::fromUTF8(n));
    return a;
}
constexpr double kMaxSeconds = 60.0;
}

ChopProcessor::ChopProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      params(*this, nullptr, "SouqSoundChop", layout()) {
    params.addParameterListener("slicing", this);
    params.addParameterListener("sensitivity", this);
    engine_.prepare(48000.0);
    loadDemo();
}

ChopProcessor::~ChopProcessor() {
    cancelPendingUpdate();
    params.removeParameterListener("slicing", this);
    params.removeParameterListener("sensitivity", this);
}

APVTS::ParameterLayout ChopProcessor::layout() {
    APVTS::ParameterLayout l;
    auto pct = [&](const char* id, const char* name, float def) {
        l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id, 1}, name, juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f), def,
                                                          juce::AudioParameterFloatAttributes().withLabel("%")));
    };
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"mode", 1}, "Mode", juce::StringArray{"Pads", "Keys"}, 0));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"slicing", 1}, "Slicing",
                                                       juce::StringArray{"Attacks", "4 parts", "8 parts", "16 parts"}, 0));
    pct("sensitivity", "Sensitivity", 50);
    l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"formant", 1}, "Keep formants", true));
    l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"gate", 1}, "Play while held", false));
    juce::StringArray slices{"Whole sound"};
    for (int i = 1; i <= souq::ChopEngine::kMaxSlices; ++i) slices.add("Slice " + juce::String(i));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"keysSlice", 1}, "Slice on the keys", slices, 0));
    juce::StringArray maqamat;
    for (int i = 0; i < static_cast<int>(souq::Maqam::count); ++i) maqamat.add(juce::String::fromUTF8(souq::maqamInfo(static_cast<souq::Maqam>(i)).name));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"maqam", 1}, "Maqam", maqamat, 0));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"tonic", 1}, "Tonic", noteNames(), 0));
    pct("attack", "Attack", 0);
    pct("release", "Release", 20);
    pct("reverb", "Reverb", 10);
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"volume", 1}, "Volume", juce::NormalisableRange<float>(-30.0f, 6.0f, 0.1f), -3.0f,
                                                      juce::AudioParameterFloatAttributes().withLabel("dB")));
    return l;
}

bool ChopProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

souq::ChopParams ChopProcessor::currentParams() const {
    auto v = [this](const char* id) { return params.getRawParameterValue(id)->load(); };
    souq::ChopParams p;
    p.mode = v("mode") > 0.5f ? souq::ChopMode::keys : souq::ChopMode::pads;
    p.formant = v("formant") > 0.5f;
    p.gate = v("gate") > 0.5f;
    p.keysSlice = static_cast<int>(v("keysSlice")) - 1;
    p.maqam = static_cast<souq::Maqam>(static_cast<int>(v("maqam")));
    p.tonic = static_cast<int>(v("tonic"));
    p.attack = v("attack") / 100.0;
    p.release = v("release") / 100.0;
    p.volumeDb = v("volume");
    return p;
}

void ChopProcessor::parameterChanged(const juce::String&, float) { triggerAsyncUpdate(); }

void ChopProcessor::handleAsyncUpdate() { reslice(); }

void ChopProcessor::reslice() {
    const int how = static_cast<int>(params.getRawParameterValue("slicing")->load());
    const double sens = params.getRawParameterValue("sensitivity")->load() / 100.0;
    {
        const juce::SpinLock::ScopedLockType sl(lock_);
        engine_.slice(static_cast<souq::ChopSlicing>(how), sens);
    }
    ++version;
}

void ChopProcessor::install(juce::AudioBuffer<float>&& audio, double rate, const juce::String& name, bool user) {
    audio_ = std::move(audio);
    audioRate_ = rate;
    userSound_ = user;
    name_ = name;
    {
        const juce::SpinLock::ScopedLockType sl(lock_);
        engine_.setSample(audio_.getReadPointer(0), audio_.getNumChannels() > 1 ? audio_.getReadPointer(1) : nullptr, audio_.getNumSamples(), rate);
    }
    reslice();
}

void ChopProcessor::loadDemo() {
    std::vector<float> l, r;
    souq::chopDemoSound(48000.0, l, r);
    juce::AudioBuffer<float> b(2, static_cast<int>(l.size()));
    b.copyFrom(0, 0, l.data(), b.getNumSamples());
    b.copyFrom(1, 0, r.data(), b.getNumSamples());
    install(std::move(b), 48000.0, juce::String::fromUTF8("Phrase de démo"), false);
}

bool ChopProcessor::loadFile(const juce::File& file, juce::String& error) {
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(file));
    if (reader == nullptr) {
        error = juce::String::fromUTF8("Format non reconnu (WAV, AIFF, FLAC, MP3 ou OGG).");
        return false;
    }
    const auto frames = static_cast<int>(std::min<juce::int64>(reader->lengthInSamples, static_cast<juce::int64>(kMaxSeconds * reader->sampleRate)));
    if (frames < 64) {
        error = juce::String::fromUTF8("Le fichier est vide.");
        return false;
    }
    juce::AudioBuffer<float> b(reader->numChannels > 1 ? 2 : 1, frames);
    reader->read(&b, 0, frames, 0, true, b.getNumChannels() > 1);
    install(std::move(b), reader->sampleRate, file.getFileNameWithoutExtension(), true);
    return true;
}

std::vector<float> ChopProcessor::peaks(int columns) {
    std::vector<float> out(static_cast<size_t>(columns) * 2, 0.0f);
    const int n = audio_.getNumSamples();
    if (n == 0 || columns <= 0) return out;
    for (int c = 0; c < columns; ++c) {
        const int a = static_cast<int>(static_cast<juce::int64>(n) * c / columns), b = static_cast<int>(static_cast<juce::int64>(n) * (c + 1) / columns);
        float lo = 0.0f, hi = 0.0f;
        for (int ch = 0; ch < audio_.getNumChannels(); ++ch) {
            const auto r = juce::FloatVectorOperations::findMinAndMax(audio_.getReadPointer(ch, a), juce::jmax(1, b - a));
            lo = juce::jmin(lo, r.getStart());
            hi = juce::jmax(hi, r.getEnd());
        }
        out[static_cast<size_t>(2 * c)] = lo;
        out[static_cast<size_t>(2 * c + 1)] = hi;
    }
    return out;
}

std::vector<souq::ChopSlice> ChopProcessor::slices() {
    const juce::SpinLock::ScopedLockType sl(lock_);
    std::vector<souq::ChopSlice> v;
    for (int i = 0; i < engine_.sliceCount(); ++i) v.push_back(engine_.sliceAt(i));
    return v;
}

void ChopProcessor::setSlice(int index, const souq::ChopSlice& s) {
    {
        const juce::SpinLock::ScopedLockType sl(lock_);
        engine_.setSlice(index, s);
    }
    ++version;
}

void ChopProcessor::moveCut(int index, int start) {
    {
        const juce::SpinLock::ScopedLockType sl(lock_);
        engine_.setSliceStart(index, start);
    }
    ++version;
}

int ChopProcessor::sampleFrames() { return audio_.getNumSamples(); }

void ChopProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    {
        const juce::SpinLock::ScopedLockType sl(lock_);
        engine_.prepare(sampleRate);
    }
    reverb_.prepare({sampleRate, static_cast<juce::uint32>(samplesPerBlock), 2});
    reverb_.reset();
    keyboard.reset();
}

void ChopProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    buffer.clear();
    keyboard.processNextMidiBuffer(midi, 0, n, true);
    const juce::SpinLock::ScopedTryLockType sl(lock_);
    if (!licence.allowed() || !sl.isLocked()) {  // a sound being loaded: one silent block
        midi.clear();
        return;
    }
    engine_.set(currentParams());
    float* l = buffer.getWritePointer(0);
    float* r = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr;
    souqui::forEachMidiSegment(
        midi, n,
        [&](int start, int len) {
            if (r != nullptr) engine_.render(l + start, r + start, len);
            else {
                engine_.render(l + start, l + start, len);
                juce::FloatVectorOperations::multiply(l + start, 0.5f, len);
            }
        },
        [&](const juce::MidiMessage& m) {
            if (m.isNoteOn()) engine_.noteOn(m.getNoteNumber(), m.getFloatVelocity());
            else if (m.isNoteOff()) engine_.noteOff(m.getNoteNumber());
            else if (m.isPitchWheel()) engine_.setPitchBend((m.getPitchWheelValue() - 8192) / 8192.0 * 2.0);
            else if (m.isAllNotesOff() || m.isAllSoundOff()) engine_.allNotesOff();
        });
    midi.clear();
    playhead = engine_.playhead();

    const float wet = params.getRawParameterValue("reverb")->load() / 100.0f;
    if (wet > 0.001f) {
        juce::dsp::Reverb::Parameters rp;
        rp.roomSize = 0.45f + 0.3f * wet;
        rp.damping = 0.5f;
        rp.wetLevel = 0.4f * wet;
        rp.dryLevel = 1.0f - 0.2f * wet;
        rp.width = 1.0f;
        reverb_.setParameters(rp);
        juce::dsp::AudioBlock<float> block(buffer);
        reverb_.process(juce::dsp::ProcessContextReplacing<float>(block));
    }
}

juce::AudioProcessorEditor* ChopProcessor::createEditor() { return new ChopEditor(*this); }

void ChopProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = params.copyState();
    juce::ValueTree chop("chop");
    chop.setProperty("name", name_, nullptr);
    if (userSound_) {
        // the user's sound travels with the session, losslessly compressed
        juce::MemoryBlock flac;
        {
            juce::FlacAudioFormat fmt;
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream>(flac, false);
            const auto opts = juce::AudioFormatWriterOptions{}
                                  .withSampleRate(audioRate_)
                                  .withNumChannels(audio_.getNumChannels())
                                  .withBitsPerSample(24);
            if (auto w = fmt.createWriterFor(stream, opts)) w->writeFromAudioSampleBuffer(audio_, 0, audio_.getNumSamples());
        }
        chop.setProperty("flac", flac.toBase64Encoding(), nullptr);
    }
    for (const auto& s : slices()) {
        juce::ValueTree t("slice");
        t.setProperty("start", s.start, nullptr);
        t.setProperty("reverse", s.reverse, nullptr);
        t.setProperty("semitones", s.semitones, nullptr);
        t.setProperty("stretch", s.stretch, nullptr);
        t.setProperty("filter", s.filter, nullptr);
        t.setProperty("gain", s.gainDb, nullptr);
        chop.appendChild(t, nullptr);
    }
    state.removeChild(state.getChildWithName("chop"), nullptr);
    state.appendChild(chop, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void ChopProcessor::setStateInformation(const void* data, int sizeInBytes) {
    auto xml = getXmlFromBinary(data, sizeInBytes);
    if (xml == nullptr || !xml->hasTagName(params.state.getType())) return;
    auto tree = juce::ValueTree::fromXml(*xml);
    const auto chop = tree.getChildWithName("chop");
    tree.removeChild(chop, nullptr);
    params.replaceState(tree);
    if (!chop.isValid()) return;
    const juce::String flac = chop.getProperty("flac").toString();
    if (flac.isNotEmpty()) {
        juce::MemoryBlock mb;
        if (mb.fromBase64Encoding(flac)) {
            juce::FlacAudioFormat fmt;
            std::unique_ptr<juce::AudioFormatReader> r(fmt.createReaderFor(new juce::MemoryInputStream(mb, true), true));
            if (r != nullptr && r->lengthInSamples > 64) {
                juce::AudioBuffer<float> b(static_cast<int>(r->numChannels), static_cast<int>(r->lengthInSamples));
                r->read(&b, 0, b.getNumSamples(), 0, true, true);
                install(std::move(b), r->sampleRate, chop.getProperty("name").toString(), true);
            }
        }
    }
    std::vector<souq::ChopSlice> saved;
    for (const auto& t : chop) {
        if (!t.hasType("slice")) continue;
        souq::ChopSlice s;
        s.start = t.getProperty("start");
        s.reverse = t.getProperty("reverse");
        s.semitones = t.getProperty("semitones");
        s.stretch = t.getProperty("stretch", 1.0);
        s.filter = t.getProperty("filter");
        s.gainDb = t.getProperty("gain");
        saved.push_back(s);
    }
    cancelPendingUpdate();  // the saved cuts win over a fresh slicing
    {
        const juce::SpinLock::ScopedLockType sl(lock_);
        engine_.setSlices(saved);
    }
    ++version;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ChopProcessor(); }
