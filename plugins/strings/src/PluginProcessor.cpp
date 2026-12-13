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
}

StringsProcessor::StringsProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      params(*this, nullptr, "SouqSoundStrings", layout()) {
    setCurrentProgram(0);
}

APVTS::ParameterLayout StringsProcessor::layout() {
    APVTS::ParameterLayout l;
    auto pct = [&](const char* id, const char* name, float def) {
        l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id, 1}, name, juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f), def,
                                                          juce::AudioParameterFloatAttributes().withLabel("%")));
    };
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"model", 1}, "Instrument",
                                                       juce::StringArray{"Oud", "Qanun", "Saz", "Guitar"}, 0));
    juce::StringArray maqamat;
    for (int i = 0; i < static_cast<int>(souq::Maqam::count); ++i) maqamat.add(juce::String::fromUTF8(souq::maqamInfo(static_cast<souq::Maqam>(i)).name));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"maqam", 1}, "Maqam", maqamat, 1));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"tonic", 1}, "Tonic", noteNames(), 0));
    pct("tone", "Brightness", 45);
    pct("body", "Body", 60);
    pct("decay", "Sustain", 55);
    pct("tremolo", "Tremolo", 0);
    pct("vibrato", "Vibrato", 30);
    pct("width", "Width", 40);
    pct("drive", "Drive", 0);
    pct("reverb", "Reverb", 25);
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"volume", 1}, "Volume", juce::NormalisableRange<float>(-30.0f, 6.0f, 0.1f), -8.0f,
                                                      juce::AudioParameterFloatAttributes().withLabel("dB")));
    return l;
}

bool StringsProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

souq::StringsParams StringsProcessor::currentParams() const {
    auto v = [this](const char* id) { return static_cast<double>(params.getRawParameterValue(id)->load()); };
    souq::StringsParams p;
    p.model = static_cast<souq::StringsModel>(static_cast<int>(v("model")));
    p.maqam = static_cast<souq::Maqam>(static_cast<int>(v("maqam")));
    p.tonic = static_cast<int>(v("tonic"));
    p.tone = v("tone") / 100.0;
    p.body = v("body") / 100.0;
    p.decay = v("decay") / 100.0;
    p.tremolo = v("tremolo") / 100.0;
    p.vibrato = v("vibrato") / 100.0;
    p.width = v("width") / 100.0;
    p.drive = v("drive") / 100.0;
    p.volumeDb = v("volume");
    return p;
}

void StringsProcessor::setCurrentProgram(int index) {
    index = juce::jlimit(0, getNumPrograms() - 1, index);
    program_ = index;
    const auto& pr = souq::kStringsPresets[static_cast<size_t>(index)].p;
    auto set = [this](const char* id, float v) {
        auto* p = params.getParameter(id);
        p->setValueNotifyingHost(p->convertTo0to1(v));
    };
    set("model", static_cast<float>(pr.model));
    set("maqam", static_cast<float>(pr.maqam));
    set("tonic", static_cast<float>(pr.tonic));
    set("tone", static_cast<float>(pr.tone * 100));
    set("body", static_cast<float>(pr.body * 100));
    set("decay", static_cast<float>(pr.decay * 100));
    set("tremolo", static_cast<float>(pr.tremolo * 100));
    set("vibrato", static_cast<float>(pr.vibrato * 100));
    set("width", static_cast<float>(pr.width * 100));
    set("drive", static_cast<float>(pr.drive * 100));
    set("volume", static_cast<float>(pr.volumeDb));
}

const juce::String StringsProcessor::getProgramName(int index) {
    if (index < 0 || index >= getNumPrograms()) return {};
    return juce::String::fromUTF8(souq::kStringsPresets[static_cast<size_t>(index)].name);
}

void StringsProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    engine_.prepare(sampleRate);
    engine_.set(currentParams());
    reverb_.prepare({sampleRate, static_cast<juce::uint32>(samplesPerBlock), 2});
    reverb_.reset();
    keyboard.reset();
}

void StringsProcessor::handle(const juce::MidiMessage& m) {
    if (m.isNoteOn()) engine_.noteOn(m.getNoteNumber(), m.getFloatVelocity());
    else if (m.isNoteOff()) engine_.noteOff(m.getNoteNumber());
    else if (m.isPitchWheel()) engine_.setPitchBend((m.getPitchWheelValue() - 8192) / 8192.0 * 2.0);
    else if (m.isController() && m.getControllerNumber() == 1) engine_.setModWheel(m.getControllerValue() / 127.0);
    else if (m.isSustainPedalOn()) engine_.setSustain(true);
    else if (m.isSustainPedalOff()) engine_.setSustain(false);
    else if (m.isAllNotesOff() || m.isAllSoundOff()) engine_.allNotesOff();
}

void StringsProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    buffer.clear();
    keyboard.processNextMidiBuffer(midi, 0, n, true);
    if (!licence.allowed()) {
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
                // mono output: render both sides into the one channel at half level
                engine_.render(l + start, l + start, len);
                juce::FloatVectorOperations::multiply(l + start, 0.5f, len);
            }
        },
        [&](const juce::MidiMessage& m) { handle(m); });
    midi.clear();

    const float wet = params.getRawParameterValue("reverb")->load() / 100.0f;
    if (wet > 0.001f) {
        juce::dsp::Reverb::Parameters rp;
        rp.roomSize = 0.55f + 0.3f * wet;
        rp.damping = 0.45f;
        rp.wetLevel = 0.45f * wet;
        rp.dryLevel = 1.0f - 0.25f * wet;
        rp.width = 1.0f;
        reverb_.setParameters(rp);
        juce::dsp::AudioBlock<float> block(buffer);
        reverb_.process(juce::dsp::ProcessContextReplacing<float>(block));
    }
    sounding = engine_.activeVoices();
}

juce::AudioProcessorEditor* StringsProcessor::createEditor() { return new StringsEditor(*this); }

void StringsProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = params.copyState();
    state.setProperty("program", program_, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void StringsProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(params.state.getType())) {
            auto tree = juce::ValueTree::fromXml(*xml);
            program_ = tree.getProperty("program", 0);  // the session's own knob values stay
            params.replaceState(tree);
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new StringsProcessor(); }
