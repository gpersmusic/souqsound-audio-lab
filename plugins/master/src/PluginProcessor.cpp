#include "PluginProcessor.h"

#include "PluginEditor.h"
#include "Profiles.h"

using APVTS = juce::AudioProcessorValueTreeState;

MasterProcessor::MasterProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      params(*this, nullptr, "SouqSoundMaster", layout()) {}

APVTS::ParameterLayout MasterProcessor::layout() {
    juce::StringArray names;
    for (const auto& p : souq::kProfiles) names.add(p.name);
    APVTS::ParameterLayout l;
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"profile", 1}, "Profile", names, 0));
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"input", 1}, "Input gain",
                                                      juce::NormalisableRange<float>(-24.0f, 24.0f, 0.1f), 0.0f,
                                                      juce::AudioParameterFloatAttributes().withLabel("dB")));
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"glue", 1}, "Glue amount",
                                                      juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 1.0f));
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"output", 1}, "Output gain",
                                                      juce::NormalisableRange<float>(-24.0f, 12.0f, 0.1f), 0.0f,
                                                      juce::AudioParameterFloatAttributes().withLabel("dB")));
    l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"bypass", 1}, "Bypass", false));
    return l;
}

bool MasterProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono()) return false;
    return out == layouts.getMainInputChannelSet();
}

void MasterProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    sampleRate_ = sampleRate;
    const int ch = getTotalNumOutputChannels();
    work_.setSize(ch, samplesPerBlock);
    comp_.prepare(sampleRate);
    loudness_.prepare(sampleRate, ch);
    truePeak_.prepare(sampleRate, ch);
    lastProfile_ = -1;
    updateDsp();
}

void MasterProcessor::updateDsp() {
    const int idx = static_cast<int>(params.getRawParameterValue("profile")->load());
    const float glue = params.getRawParameterValue("glue")->load();
    const auto& p = souq::kProfiles[static_cast<size_t>(juce::jlimit(0, (int)souq::kProfiles.size() - 1, idx))];
    if (idx != lastProfile_) {
        for (auto& f : lowShelf_)
            f.setSections({p.lowShelfDb > 0.0 || p.lowShelfDb < 0.0 ? souq::lowShelf(80.0, p.lowShelfDb, sampleRate_) : souq::BiquadCoefs{}});
        for (auto& f : highShelf_)
            f.setSections({p.highShelfDb > 0.0 || p.highShelfDb < 0.0 ? souq::highShelf(p.highShelfHz, p.highShelfDb, sampleRate_)
                                              : souq::BiquadCoefs{}});
        lastProfile_ = idx;
    }
    // "Glue amount" scales the ratio towards 1:1 (0 = no compression)
    comp_.setParams({p.compThreshold, 1.0 + (p.compRatio - 1.0) * glue, p.compAttack, p.compRelease, 6.0, 0.0, 1.0});
}

void MasterProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int ch = juce::jmin(2, buffer.getNumChannels());
    if (resetRequested.exchange(false)) {
        loudness_.reset();
        truePeak_.reset();
    }
    const bool bypass = params.getRawParameterValue("bypass")->load() > 0.5f;
    if (!bypass) {
        updateDsp();
        const double in = juce::Decibels::decibelsToGain((double)params.getRawParameterValue("input")->load());
        const double out = juce::Decibels::decibelsToGain((double)params.getRawParameterValue("output")->load());
        if (work_.getNumSamples() < n) work_.setSize(ch, n, false, false, true);
        for (int c = 0; c < ch; ++c) {
            const float* src = buffer.getReadPointer(c);
            double* dst = work_.getWritePointer(c);
            for (int i = 0; i < n; ++i) dst[i] = highShelf_[(size_t)c].process(lowShelf_[(size_t)c].process(src[i] * in));
        }
        comp_.process(work_.getArrayOfWritePointers(), ch, n);
        for (int c = 0; c < ch; ++c) {
            const double* src = work_.getReadPointer(c);
            float* dst = buffer.getWritePointer(c);
            for (int i = 0; i < n; ++i) dst[i] = static_cast<float>(src[i] * out);
        }
    }
    loudness_.process(buffer.getArrayOfReadPointers(), n);
    truePeak_.process(buffer.getArrayOfReadPointers(), n);
    meters.momentary = static_cast<float>(loudness_.momentaryLufs().value_or(-INFINITY));
    meters.shortTerm = static_cast<float>(loudness_.shortTermLufs().value_or(-INFINITY));
    meters.truePeak = static_cast<float>(truePeak_.peakDbtp());
    meters.gainReduction = static_cast<float>(bypass ? 0.0 : comp_.gainReductionDb());
    // integrated loudness scans 8000 histogram bins: a few times per second is plenty
    samplesSinceIntegrated_ += n;
    if (samplesSinceIntegrated_ >= static_cast<int>(sampleRate_ / 4)) {
        samplesSinceIntegrated_ = 0;
        meters.integrated = static_cast<float>(loudness_.integratedLufs().value_or(-INFINITY));
    }
}

juce::AudioProcessorEditor* MasterProcessor::createEditor() { return new MasterEditor(*this); }

void MasterProcessor::getStateInformation(juce::MemoryBlock& destData) {
    if (auto xml = params.copyState().createXml()) copyXmlToBinary(*xml, destData);
}

void MasterProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(params.state.getType())) params.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MasterProcessor(); }
