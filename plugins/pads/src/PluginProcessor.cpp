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

PadsProcessor::PadsProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      params(*this, nullptr, "SouqSoundPads", layout()) {
    setCurrentProgram(0);
}

APVTS::ParameterLayout PadsProcessor::layout() {
    APVTS::ParameterLayout l;
    auto pct = [&](const char* id, const char* name, float def) {
        l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id, 1}, name, juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f), def,
                                                          juce::AudioParameterFloatAttributes().withLabel("%")));
    };
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"model", 1}, "Texture",
                                                       juce::StringArray{"Voice", "Strings", "Glass", "Breath", "Night"}, 0));
    juce::StringArray maqamat;
    for (int i = 0; i < static_cast<int>(souq::Maqam::count); ++i) maqamat.add(juce::String::fromUTF8(souq::maqamInfo(static_cast<souq::Maqam>(i)).name));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"maqam", 1}, "Maqam", maqamat, 1));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"tonic", 1}, "Tonic", noteNames(), 0));
    pct("mood", "Mood", 50);
    pct("motion", "Motion", 40);
    pct("density", "Density", 50);
    pct("size", "Grain size", 50);
    pct("spray", "Spray", 30);
    pct("shimmer", "Shimmer", 0);
    pct("reverb", "Reverb", 40);
    pct("attack", "Attack", 40);
    pct("release", "Release", 50);
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"volume", 1}, "Volume", juce::NormalisableRange<float>(-30.0f, 6.0f, 0.1f), -8.0f,
                                                      juce::AudioParameterFloatAttributes().withLabel("dB")));
    return l;
}

bool PadsProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

souq::PadsParams PadsProcessor::currentParams() const {
    auto v = [this](const char* id) { return static_cast<double>(params.getRawParameterValue(id)->load()); };
    souq::PadsParams p;
    p.texture = static_cast<souq::PadsTexture>(static_cast<int>(v("model")));
    p.maqam = static_cast<souq::Maqam>(static_cast<int>(v("maqam")));
    p.tonic = static_cast<int>(v("tonic"));
    p.mood = v("mood") / 100.0;
    p.motion = v("motion") / 100.0;
    p.density = v("density") / 100.0;
    p.size = v("size") / 100.0;
    p.spray = v("spray") / 100.0;
    p.shimmer = v("shimmer") / 100.0;
    p.reverb = v("reverb") / 100.0;
    p.attack = v("attack") / 100.0;
    p.release = v("release") / 100.0;
    p.volumeDb = v("volume");
    return p;
}

void PadsProcessor::setCurrentProgram(int index) {
    index = juce::jlimit(0, getNumPrograms() - 1, index);
    program_ = index;
    const auto& pr = souq::kPadsPresets[static_cast<size_t>(index)].p;
    auto set = [this](const char* id, float v) {
        auto* p = params.getParameter(id);
        p->setValueNotifyingHost(p->convertTo0to1(v));
    };
    set("model", static_cast<float>(pr.texture));
    set("maqam", static_cast<float>(pr.maqam));
    set("tonic", static_cast<float>(pr.tonic));
    set("mood", static_cast<float>(pr.mood * 100));
    set("motion", static_cast<float>(pr.motion * 100));
    set("density", static_cast<float>(pr.density * 100));
    set("size", static_cast<float>(pr.size * 100));
    set("spray", static_cast<float>(pr.spray * 100));
    set("shimmer", static_cast<float>(pr.shimmer * 100));
    set("reverb", static_cast<float>(pr.reverb * 100));
    set("attack", static_cast<float>(pr.attack * 100));
    set("release", static_cast<float>(pr.release * 100));
    set("volume", static_cast<float>(pr.volumeDb));
}

const juce::String PadsProcessor::getProgramName(int index) {
    if (index < 0 || index >= getNumPrograms()) return {};
    return juce::String::fromUTF8(souq::kPadsPresets[static_cast<size_t>(index)].name);
}

void PadsProcessor::prepareToPlay(double sampleRate, int) {
    engine_.prepare(sampleRate);
    engine_.set(currentParams());
    keyboard.reset();
}

void PadsProcessor::handle(const juce::MidiMessage& m) {
    if (m.isNoteOn()) engine_.noteOn(m.getNoteNumber(), m.getFloatVelocity());
    else if (m.isNoteOff()) engine_.noteOff(m.getNoteNumber());
    else if (m.isPitchWheel()) engine_.setPitchBend((m.getPitchWheelValue() - 8192) / 8192.0 * 2.0);
    else if (m.isController() && m.getControllerNumber() == 1) engine_.setModWheel(m.getControllerValue() / 127.0);
    else if (m.isSustainPedalOn()) engine_.setSustain(true);
    else if (m.isSustainPedalOff()) engine_.setSustain(false);
    else if (m.isAllNotesOff() || m.isAllSoundOff()) engine_.allNotesOff();
}

void PadsProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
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

    sounding = engine_.activeVoices();
}

juce::AudioProcessorEditor* PadsProcessor::createEditor() { return new PadsEditor(*this); }

void PadsProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = params.copyState();
    state.setProperty("program", program_, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void PadsProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(params.state.getType())) {
            auto tree = juce::ValueTree::fromXml(*xml);
            program_ = tree.getProperty("program", 0);  // the session's own knob values stay
            params.replaceState(tree);
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PadsProcessor(); }
