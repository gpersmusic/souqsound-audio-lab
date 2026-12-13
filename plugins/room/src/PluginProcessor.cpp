#include "PluginProcessor.h"

#include "PluginEditor.h"

using APVTS = juce::AudioProcessorValueTreeState;

RoomProcessor::RoomProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      params(*this, nullptr, "SouqSoundRoom", layout()) {
    params.addParameterListener("amount", this);
}

RoomProcessor::~RoomProcessor() {
    params.removeParameterListener("amount", this);
    cancelPendingUpdate();
}

APVTS::ParameterLayout RoomProcessor::layout() {
    APVTS::ParameterLayout l;
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"amount", 1}, "Correction amount",
                                                      juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f), 100.0f,
                                                      juce::AudioParameterFloatAttributes().withLabel("%")));
    l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"bypass", 1}, "Bypass", false));
    l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"offline", 1}, "Bypass during export", true));
    return l;
}

bool RoomProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono()) return false;
    return out == layouts.getMainInputChannelSet();
}

void RoomProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    sampleRate_ = sampleRate;
    channels_ = juce::jmin(2, getTotalNumOutputChannels());
    work_.setSize(2, samplesPerBlock);
    rebuild();
}

void RoomProcessor::parameterChanged(const juce::String&, float) {
    // the host may change automation from any thread; rebuilding allocates, so do it on the message thread
    triggerAsyncUpdate();
}

void RoomProcessor::rebuild() {
    auto next = std::make_unique<souq::RoomCorrection>();
    {
        const juce::ScopedLock sl(profileLock_);
        next->prepare(sampleRate_, channels_, profile_, params.getRawParameterValue("amount")->load() / 100.0);
    }
    const juce::SpinLock::ScopedLockType lock(lock_);
    std::swap(correction_, next);
}

void RoomProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    if (!licence.allowed()) return;
    const bool offline = isNonRealtime() && params.getRawParameterValue("offline")->load() > 0.5f;
    offlineBypassed = offline;
    if (offline || params.getRawParameterValue("bypass")->load() > 0.5f) return;
    const int n = buffer.getNumSamples();
    const int ch = juce::jmin(2, buffer.getNumChannels());
    const juce::SpinLock::ScopedLockType lock(lock_);
    if (!correction_) return;
    if (work_.getNumSamples() < n) work_.setSize(2, n, false, false, true);
    double* io[2] = {work_.getWritePointer(0), work_.getWritePointer(1)};
    for (int c = 0; c < ch; ++c) {
        const float* src = buffer.getReadPointer(c);
        for (int i = 0; i < n; ++i) io[c][i] = src[i];
    }
    correction_->process(io, n);
    for (int c = 0; c < ch; ++c) {
        float* dst = buffer.getWritePointer(c);
        for (int i = 0; i < n; ++i) dst[i] = static_cast<float>(io[c][i]);
    }
}

bool RoomProcessor::loadProfile(const juce::String& text, const juce::String& name) {
    souq::RoomProfile p;
    if (!souq::parseEqualizerApo(text.toStdString(), p)) return false;
    p.name = name.toStdString();
    {
        const juce::ScopedLock sl(profileLock_);
        profile_ = p;
        sourceText_ = text;
    }
    rebuild();
    return true;
}

void RoomProcessor::clearProfile() {
    {
        const juce::ScopedLock sl(profileLock_);
        profile_ = {};
        sourceText_ = {};
    }
    rebuild();
}

souq::RoomProfile RoomProcessor::profile() const {
    const juce::ScopedLock sl(profileLock_);
    return profile_;
}

juce::AudioProcessorEditor* RoomProcessor::createEditor() { return new RoomEditor(*this); }

void RoomProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = params.copyState();
    {
        const juce::ScopedLock sl(profileLock_);
        state.setProperty("profileText", sourceText_, nullptr);
        state.setProperty("profileName", juce::String(profile_.name), nullptr);
    }
    if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void RoomProcessor::setStateInformation(const void* data, int sizeInBytes) {
    auto xml = getXmlFromBinary(data, sizeInBytes);
    if (!xml || !xml->hasTagName(params.state.getType())) return;
    auto tree = juce::ValueTree::fromXml(*xml);
    const auto text = tree.getProperty("profileText").toString();
    const auto name = tree.getProperty("profileName").toString();
    params.replaceState(tree);
    if (text.isNotEmpty()) loadProfile(text, name);
    else clearProfile();
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new RoomProcessor(); }
