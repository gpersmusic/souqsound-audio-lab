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

SynthProcessor::SynthProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      params(*this, nullptr, "SouqSoundSynth", layout()) {
    setCurrentProgram(0);
}

APVTS::ParameterLayout SynthProcessor::layout() {
    APVTS::ParameterLayout l;
    auto pct = [&](const char* id, const char* name, float def, float lo = 0.0f) {
        l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id, 1}, name, juce::NormalisableRange<float>(lo, 100.0f, 1.0f), def,
                                                          juce::AudioParameterFloatAttributes().withLabel("%")));
    };
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"shape1", 1}, "Osc 1 shape", juce::NormalisableRange<float>(0.0f, 3.0f, 0.01f), 2.0f));
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"shape2", 1}, "Osc 2 shape", juce::NormalisableRange<float>(0.0f, 3.0f, 0.01f), 3.0f));
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"semis2", 1}, "Osc 2 tune", juce::NormalisableRange<float>(-24.0f, 24.0f, 1.0f), 0.0f,
                                                      juce::AudioParameterFloatAttributes().withLabel("st")));
    pct("mix2", "Osc 2 level", 50);
    pct("detune", "Detune", 15);
    l.add(std::make_unique<juce::AudioParameterInt>(juce::ParameterID{"unison", 1}, "Unison", 1, souq::SynthEngine::kUnison, 1));
    pct("sub", "Sub", 0);
    pct("noise", "Noise", 0);
    pct("cutoff", "Cutoff", 70);
    pct("resonance", "Resonance", 20);
    pct("filterEnv", "Filter envelope", 30, -100.0f);
    pct("attack", "Attack", 0);
    pct("decay", "Decay", 40);
    pct("sustain", "Sustain", 70);
    pct("release", "Release", 25);
    pct("glide", "Glide", 0);
    l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"mono", 1}, "Mono", false));
    juce::StringArray maqamat;
    for (int i = 0; i < static_cast<int>(souq::Maqam::count); ++i) maqamat.add(juce::String::fromUTF8(souq::maqamInfo(static_cast<souq::Maqam>(i)).name));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"maqam", 1}, "Maqam", maqamat, 0));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"tonic", 1}, "Tonic", noteNames(), 0));
    pct("colour", "Colour", 50);
    pct("motion", "Motion", 0);
    pct("space", "Space", 0);
    pct("energy", "Energy", 0);
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"volume", 1}, "Volume", juce::NormalisableRange<float>(-30.0f, 6.0f, 0.1f), -8.0f,
                                                      juce::AudioParameterFloatAttributes().withLabel("dB")));
    return l;
}

bool SynthProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

namespace {
// parameter id, field: values in percent map to 0..1, the others are taken as they are
struct Field {
    const char* id;
    double souq::SynthParams::*field;
    double scale;
};
const Field kFields[] = {{"shape1", &souq::SynthParams::shape1, 1.0},   {"shape2", &souq::SynthParams::shape2, 1.0},
                         {"semis2", &souq::SynthParams::semis2, 1.0},   {"mix2", &souq::SynthParams::mix2, 100.0},
                         {"detune", &souq::SynthParams::detune, 100.0}, {"sub", &souq::SynthParams::sub, 100.0},
                         {"noise", &souq::SynthParams::noise, 100.0},   {"cutoff", &souq::SynthParams::cutoff, 100.0},
                         {"resonance", &souq::SynthParams::resonance, 100.0}, {"filterEnv", &souq::SynthParams::filterEnv, 100.0},
                         {"attack", &souq::SynthParams::attack, 100.0}, {"decay", &souq::SynthParams::decay, 100.0},
                         {"sustain", &souq::SynthParams::sustain, 100.0}, {"release", &souq::SynthParams::release, 100.0},
                         {"glide", &souq::SynthParams::glide, 100.0},   {"volume", &souq::SynthParams::volumeDb, 1.0}};
const char* kMacroIds[] = {"colour", "motion", "space", "energy"};
}

souq::SynthParams SynthProcessor::currentParams() const {
    auto v = [this](const char* id) { return static_cast<double>(params.getRawParameterValue(id)->load()); };
    souq::SynthParams p;
    for (const auto& f : kFields) p.*(f.field) = v(f.id) / f.scale;
    p.unison = static_cast<int>(v("unison"));
    p.mono = v("mono") > 0.5;
    p.maqam = static_cast<souq::Maqam>(static_cast<int>(v("maqam")));
    p.tonic = static_cast<int>(v("tonic"));
    for (size_t i = 0; i < 4; ++i) p.macros[i] = v(kMacroIds[i]) / 100.0;
    return p;
}

void SynthProcessor::setCurrentProgram(int index) {
    index = juce::jlimit(0, getNumPrograms() - 1, index);
    program_ = index;
    const auto& pr = souq::kSynthPresets[static_cast<size_t>(index)].p;
    auto set = [this](const char* id, float v) {
        auto* p = params.getParameter(id);
        p->setValueNotifyingHost(p->convertTo0to1(v));
    };
    for (const auto& f : kFields) set(f.id, static_cast<float>(pr.*(f.field) * f.scale));
    set("unison", static_cast<float>(pr.unison));
    set("mono", pr.mono ? 1.0f : 0.0f);
    set("maqam", static_cast<float>(pr.maqam));
    set("tonic", static_cast<float>(pr.tonic));
    for (size_t i = 0; i < 4; ++i) set(kMacroIds[i], static_cast<float>(pr.macros[i] * 100.0));
}

const juce::String SynthProcessor::getProgramName(int index) {
    if (index < 0 || index >= getNumPrograms()) return {};
    return juce::String::fromUTF8(souq::kSynthPresets[static_cast<size_t>(index)].name);
}

void SynthProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    engine_.prepare(sampleRate);
    engine_.set(currentParams());
    reverb_.prepare({sampleRate, static_cast<juce::uint32>(samplesPerBlock), 2});
    reverb_.reset();
    keyboard.reset();
}

void SynthProcessor::handle(const juce::MidiMessage& m) {
    if (m.isNoteOn()) engine_.noteOn(m.getNoteNumber(), m.getFloatVelocity());
    else if (m.isNoteOff()) engine_.noteOff(m.getNoteNumber());
    else if (m.isPitchWheel()) engine_.setPitchBend((m.getPitchWheelValue() - 8192) / 8192.0 * 2.0);
    else if (m.isController() && m.getControllerNumber() == 1) engine_.setModWheel(m.getControllerValue() / 127.0);
    else if (m.isSustainPedalOn()) engine_.setSustain(true);
    else if (m.isSustainPedalOff()) engine_.setSustain(false);
    else if (m.isAllNotesOff() || m.isAllSoundOff()) engine_.allNotesOff();
}

void SynthProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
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

    const float wet = 0.6f * params.getRawParameterValue("space")->load() / 100.0f;  // the Space macro also sends to the reverb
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

juce::AudioProcessorEditor* SynthProcessor::createEditor() { return new SynthEditor(*this); }

void SynthProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = params.copyState();
    state.setProperty("program", program_, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void SynthProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(params.state.getType())) {
            auto tree = juce::ValueTree::fromXml(*xml);
            program_ = tree.getProperty("program", 0);  // the session's own knob values stay
            params.replaceState(tree);
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SynthProcessor(); }
