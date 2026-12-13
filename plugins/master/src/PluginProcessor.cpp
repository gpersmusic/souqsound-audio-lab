#include "PluginProcessor.h"

#include "PluginEditor.h"

using APVTS = juce::AudioProcessorValueTreeState;

MasterProcessor::MasterProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      params(*this, nullptr, "SouqSoundMaster", layout()) {}

APVTS::ParameterLayout MasterProcessor::layout() {
    juce::StringArray names;
    for (const auto& p : souq::kProfiles) names.add(p.name);
    auto db = juce::AudioParameterFloatAttributes().withLabel("dB");
    APVTS::ParameterLayout l;
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"profile", 1}, "Profile", names, 0));
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"input", 1}, "Input trim",
                                                      juce::NormalisableRange<float>(-36.0f, 36.0f, 0.1f), 0.0f, db));
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"glue", 1}, "Glue",
                                                      juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 1.0f));
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"width", 1}, "Width",
                                                      juce::NormalisableRange<float>(0.0f, 2.0f, 0.01f), 1.0f));
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"loudness", 1}, "Loudness gain",
                                                      juce::NormalisableRange<float>(-12.0f, 24.0f, 0.1f), 4.0f, db));
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"ceiling", 1}, "Ceiling",
                                                      juce::NormalisableRange<float>(-6.0f, 0.0f, 0.1f), -1.0f,
                                                      juce::AudioParameterFloatAttributes().withLabel("dBTP")));
    l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"bypass", 1}, "Level-matched bypass", false));
    return l;
}

bool MasterProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono()) return false;
    return out == layouts.getMainInputChannelSet();
}

double MasterProcessor::targetLufs() const {
    return souq::kProfiles[static_cast<size_t>(currentSettings().profile)].targetLufs;
}

bool MasterProcessor::seProfile(int index) {
    // Master SE (Artist plan): four profiles, glue and width at their defaults
    const char* allowed[] = {"streaming", "pop", "modern-rap", "arabic-pop"};
    if (index < 0 || index >= static_cast<int>(souq::kProfiles.size())) return false;
    for (const auto* a : allowed)
        if (juce::String(souq::kProfiles[static_cast<size_t>(index)].slug) == a) return true;
    return false;
}

souq::MasterSettings MasterProcessor::currentSettings() const {
    auto v = [this](const char* id) { return static_cast<double>(params.getRawParameterValue(id)->load()); };
    souq::MasterSettings s{static_cast<int>(v("profile")), v("input"), v("glue"), v("width"), v("loudness"), v("ceiling")};
    if (isSE()) {
        if (!seProfile(s.profile)) s.profile = 0;
        s.glue = 1.0;
        s.width = 1.0;
    }
    return s;
}

void MasterProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    sampleRate_ = sampleRate;
    const int ch = juce::jmin(2, getTotalNumOutputChannels());
    work_.setSize(2, samplesPerBlock);
    chain_.prepare(sampleRate, ch, samplesPerBlock);
    chain_.set(currentSettings());
    setLatencySamples(chain_.latencySamples());
    dry_.assign(static_cast<size_t>(2 * chain_.latencySamples()), 0.0f);
    dryPos_ = 0;
}

void MasterProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    if (!licence.allowed()) return;
    const int n = buffer.getNumSamples();
    const int ch = juce::jmin(2, buffer.getNumChannels());
    const bool learn = learning.load();
    if (resetRequested.exchange(false) || (learn && !wasLearning_)) chain_.resetMeters();  // a learn pass starts fresh
    wasLearning_ = learn;

    chain_.set(currentSettings());
    if (work_.getNumSamples() < n) work_.setSize(2, n, false, false, true);  // only if the host exceeds its block size
    double* io[2] = {work_.getWritePointer(0), work_.getWritePointer(1)};
    for (int c = 0; c < ch; ++c) {
        const float* src = buffer.getReadPointer(c);
        for (int i = 0; i < n; ++i) io[c][i] = src[i];
    }
    chain_.process(io, ch, n);

    // dry path delayed by the same latency, for a level-matched comparison
    const bool bypass = params.getRawParameterValue("bypass")->load() > 0.5f;
    const float inL = meters.inputIntegrated.load(), outL = meters.integrated.load();
    const float match = (std::isfinite(inL) && std::isfinite(outL)) ? juce::Decibels::decibelsToGain(outL - inL) : 1.0f;
    const int lat = chain_.latencySamples();
    for (int i = 0; i < n; ++i) {
        for (int c = 0; c < ch; ++c) {
            float* d = buffer.getWritePointer(c);
            const size_t slot = static_cast<size_t>(dryPos_ * 2 + c);
            const float delayed = dry_[slot];
            dry_[slot] = d[i];
            d[i] = bypass ? delayed * match : static_cast<float>(io[c][i]);
        }
        dryPos_ = (dryPos_ + 1) % lat;
    }

    const auto& out = chain_.outputMeter();
    meters.momentary = static_cast<float>(out.momentaryLufs().value_or(-INFINITY));
    meters.shortTerm = static_cast<float>(out.shortTermLufs().value_or(-INFINITY));
    meters.truePeak = static_cast<float>(chain_.truePeakMeter().peakDbtp());
    meters.compGr = static_cast<float>(chain_.compressorGrDb());
    meters.limiterGr = static_cast<float>(chain_.limiterGrDb());
    samplesSinceIntegrated_ += n;
    if (samplesSinceIntegrated_ >= static_cast<int>(sampleRate_ / 4)) {  // histogram scans: a few times a second
        samplesSinceIntegrated_ = 0;
        meters.integrated = static_cast<float>(out.integratedLufs().value_or(-INFINITY));
        meters.inputIntegrated = static_cast<float>(chain_.inputMeter().integratedLufs().value_or(-INFINITY));
        preLimiterIntegrated_ = static_cast<float>(chain_.preLimiterMeter().integratedLufs().value_or(-INFINITY));
    }
}

std::optional<double> MasterProcessor::finishLearn() {
    learning = false;
    const double in = meters.inputIntegrated.load(), pre = preLimiterIntegrated_.load(), out = meters.integrated.load();
    if (!std::isfinite(in) || !std::isfinite(pre) || !std::isfinite(out)) return std::nullopt;  // too little was played
    const auto r = souq::learnStep(currentSettings(), {in, pre, out}, targetLufs(), learnHistory_);
    auto set = [this](const char* id, double v) {
        auto* p = params.getParameter(id);
        p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(v)));
    };
    set("input", r.inputTrimDb);
    set("loudness", r.loudnessDb);
    resetRequested = true;
    return r.gapLu;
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
