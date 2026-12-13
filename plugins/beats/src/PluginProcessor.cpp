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
juce::String levelId(int pad) { return "level" + juce::String(pad); }
}

BeatsProcessor::BeatsProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      params(*this, nullptr, "SouqSoundBeats", layout()) {
    for (auto& a : activity) a = 0.0f;
    setCurrentProgram(0);
}

APVTS::ParameterLayout BeatsProcessor::layout() {
    APVTS::ParameterLayout l;
    auto pct = [&](const juce::String& id, const juce::String& name, float def, float max = 100.0f) {
        l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id, 1}, name, juce::NormalisableRange<float>(0.0f, max, 1.0f), def,
                                                          juce::AudioParameterFloatAttributes().withLabel("%")));
    };
    juce::StringArray grooves;
    for (int i = 0; i < static_cast<int>(souq::Groove::count); ++i) grooves.add(juce::String::fromUTF8(souq::grooveInfo(static_cast<souq::Groove>(i)).name));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"groove", 1}, "Groove", grooves, 1));
    juce::StringArray maqamat;
    for (int i = 0; i < static_cast<int>(souq::Maqam::count); ++i) maqamat.add(juce::String::fromUTF8(souq::maqamInfo(static_cast<souq::Maqam>(i)).name));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"maqam", 1}, "Maqam", maqamat, 1));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"tonic", 1}, "Tonic", noteNames(), 0));
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"tune", 1}, "Tune", juce::NormalisableRange<float>(-12.0f, 12.0f, 1.0f), 0.0f,
                                                      juce::AudioParameterFloatAttributes().withLabel("st")));
    pct("decay", "Length", 50);
    pct("punch", "Punch", 50);
    pct("swing", "Swing", 10);
    pct("humanize", "Humanize", 15);
    pct("slide", "808 glide", 30);
    pct("drive", "Drive", 20);
    pct("reverb", "Reverb", 10);
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"volume", 1}, "Volume", juce::NormalisableRange<float>(-30.0f, 6.0f, 0.1f), -6.0f,
                                                      juce::AudioParameterFloatAttributes().withLabel("dB")));
    l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"run", 1}, "Play without host", false));
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"tempo", 1}, "Tempo", juce::NormalisableRange<float>(60.0f, 200.0f, 1.0f), 100.0f,
                                                      juce::AudioParameterFloatAttributes().withLabel("BPM")));
    const char* names[] = {"Kick", "808", "Snare", "Clap", "Hat", "Open hat", "Doum", "Tak", "Bendir", "Riq"};
    for (int i = 0; i < souq::kBeatsPads; ++i) pct(levelId(i), juce::String(names[i]) + " level", 100, 150);
    return l;
}

bool BeatsProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

souq::BeatsParams BeatsProcessor::currentParams() const {
    auto v = [this](const juce::String& id) { return static_cast<double>(params.getRawParameterValue(id)->load()); };
    souq::BeatsParams p;
    p.groove = static_cast<souq::Groove>(static_cast<int>(v("groove")));
    p.maqam = static_cast<souq::Maqam>(static_cast<int>(v("maqam")));
    p.tonic = static_cast<int>(v("tonic"));
    p.tune = v("tune");
    p.decay = v("decay") / 100.0;
    p.punch = v("punch") / 100.0;
    p.swing = v("swing") / 100.0;
    p.humanize = v("humanize") / 100.0;
    p.slide = v("slide") / 100.0;
    p.drive = v("drive") / 100.0;
    p.volumeDb = v("volume");
    for (int i = 0; i < souq::kBeatsPads; ++i) p.level[static_cast<size_t>(i)] = v(levelId(i)) / 100.0;
    return p;
}

void BeatsProcessor::setCurrentProgram(int index) {
    index = juce::jlimit(0, getNumPrograms() - 1, index);
    program_ = index;
    const auto& pr = souq::kBeatsPresets[static_cast<size_t>(index)].p;
    auto set = [this](const juce::String& id, float v) {
        auto* p = params.getParameter(id);
        p->setValueNotifyingHost(p->convertTo0to1(v));
    };
    set("groove", static_cast<float>(pr.groove));
    set("maqam", static_cast<float>(pr.maqam));
    set("tonic", static_cast<float>(pr.tonic));
    set("tune", static_cast<float>(pr.tune));
    set("decay", static_cast<float>(pr.decay * 100));
    set("punch", static_cast<float>(pr.punch * 100));
    set("swing", static_cast<float>(pr.swing * 100));
    set("humanize", static_cast<float>(pr.humanize * 100));
    set("slide", static_cast<float>(pr.slide * 100));
    set("drive", static_cast<float>(pr.drive * 100));
    set("volume", static_cast<float>(pr.volumeDb));
    for (int i = 0; i < souq::kBeatsPads; ++i) set(levelId(i), static_cast<float>(pr.level[static_cast<size_t>(i)] * 100));
}

const juce::String BeatsProcessor::getProgramName(int index) {
    if (index < 0 || index >= getNumPrograms()) return {};
    return juce::String::fromUTF8(souq::kBeatsPresets[static_cast<size_t>(index)].name);
}

void BeatsProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    sr_ = sampleRate;
    engine_.prepare(sampleRate);
    engine_.set(currentParams());
    reverb_.prepare({sampleRate, static_cast<juce::uint32>(samplesPerBlock), 2});
    reverb_.reset();
    pads.reset();
    freePpq_ = 0.0;
}

void BeatsProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    buffer.clear();
    pads.processNextMidiBuffer(midi, 0, n, true);
    if (!licence.allowed()) {
        midi.clear();
        step = -1;
        return;
    }
    engine_.set(currentParams());

    // the groove follows the host transport; without one (standalone, or stopped),
    // the Play button runs it at the plugin's own tempo
    bool playing = false;
    double ppq = 0.0, bpm = params.getRawParameterValue("tempo")->load();
    if (auto* head = getPlayHead())
        if (auto pos = head->getPosition()) {
            if (pos->getIsPlaying() && pos->getPpqPosition().hasValue()) {
                playing = true;
                ppq = *pos->getPpqPosition();
                if (pos->getBpm().hasValue()) bpm = *pos->getBpm();
            }
        }
    hostPlaying = playing;
    const bool run = params.getRawParameterValue("run")->load() > 0.5f;
    if (!playing && run) {
        playing = true;
        ppq = freePpq_;
        freePpq_ += n / sr_ * bpm / 60.0;
    } else if (!run) {
        freePpq_ = 0.0;
    }
    engine_.setClock(playing, ppq, bpm);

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
        });
    midi.clear();

    const float wet = params.getRawParameterValue("reverb")->load() / 100.0f;
    if (wet > 0.001f) {
        juce::dsp::Reverb::Parameters rp;
        rp.roomSize = 0.35f + 0.3f * wet;
        rp.damping = 0.55f;
        rp.wetLevel = 0.4f * wet;
        rp.dryLevel = 1.0f - 0.2f * wet;
        rp.width = 1.0f;
        reverb_.setParameters(rp);
        juce::dsp::AudioBlock<float> block(buffer);
        reverb_.process(juce::dsp::ProcessContextReplacing<float>(block));
    }
    step = engine_.currentStep();
    for (int i = 0; i < souq::kBeatsPads; ++i) activity[static_cast<size_t>(i)] = static_cast<float>(engine_.padActivity(i));
}

juce::AudioProcessorEditor* BeatsProcessor::createEditor() { return new BeatsEditor(*this); }

void BeatsProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = params.copyState();
    state.setProperty("program", program_, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void BeatsProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(params.state.getType())) {
            auto tree = juce::ValueTree::fromXml(*xml);
            program_ = tree.getProperty("program", 0);
            params.replaceState(tree);
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BeatsProcessor(); }
