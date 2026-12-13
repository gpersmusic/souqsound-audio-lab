#include "PluginProcessor.h"

#include "PluginEditor.h"

using APVTS = juce::AudioProcessorValueTreeState;

namespace {
const char* kKeys[] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
// French names of the scales, in souq::Scale order
const char* kScales[] = {"Chromatique", "Majeure", "Mineure", "Mineure harmonique", "Hijaz", "Pentatonique mineure"};
}

VocalProcessor::VocalProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      params(*this, nullptr, "SouqSoundVocalStyles", layout()) {
    params.addParameterListener("style", this);
}

VocalProcessor::~VocalProcessor() {
    params.removeParameterListener("style", this);
    cancelPendingUpdate();
}

APVTS::ParameterLayout VocalProcessor::layout() {
    juce::StringArray styles, keys, scales;
    for (const auto& s : souq::kVocalStyles) styles.add(juce::String::fromUTF8(s.name));
    for (auto* k : kKeys) keys.add(k);
    for (auto* s : kScales) scales.add(juce::String::fromUTF8(s));
    const auto& d = souq::kVocalStyles[0];
    auto pct = [](const char* id, const char* name, double v) {
        return std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id, 1}, name, juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f),
                                                           static_cast<float>(v * 100.0), juce::AudioParameterFloatAttributes().withLabel("%"));
    };
    APVTS::ParameterLayout l;
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"style", 1}, "Style", styles, 0));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"key", 1}, "Key", keys, 9));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"scale", 1}, "Scale", scales, static_cast<int>(d.scale)));
    l.add(pct("tune", "Tune", d.tune));
    l.add(pct("doubles", "Doubles", d.doubles));
    l.add(pct("delay", "Delay", d.delay));
    l.add(pct("space", "Space", d.space));
    l.add(pct("warmth", "Warmth", d.warmth));
    l.add(pct("deess", "De-esser", d.deess));
    l.add(pct("mix", "Mix", 1.0));
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"output", 1}, "Output", juce::NormalisableRange<float>(-18.0f, 12.0f, 0.1f), 0.0f,
                                                      juce::AudioParameterFloatAttributes().withLabel("dB")));
    return l;
}

bool VocalProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo()) return false;  // doubles and sends are stereo
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

souq::VocalSettings VocalProcessor::settings() const {
    auto v = [this](const char* id) { return static_cast<double>(params.getRawParameterValue(id)->load()); };
    souq::VocalSettings s;
    s.style = static_cast<int>(v("style"));
    s.key = static_cast<int>(v("key"));
    s.scale = static_cast<souq::Scale>(static_cast<int>(v("scale")));
    s.tune = v("tune") / 100.0;
    s.doubles = v("doubles") / 100.0;
    s.delay = v("delay") / 100.0;
    s.space = v("space") / 100.0;
    s.warmth = v("warmth") / 100.0;
    s.deess = v("deess") / 100.0;
    s.mix = v("mix") / 100.0;
    s.outputDb = v("output");
    s.bpm = bpm.load();
    return s;
}

void VocalProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    chain_.prepare(sampleRate);
    chain_.set(settings());
    {
        const juce::SpinLock::ScopedLockType lock(analyzerLock_);
        analyzer_.prepare(sampleRate);
    }
    mono_.assign(static_cast<size_t>(samplesPerBlock), 0.0);
    setLatencySamples(chain_.latencySamples());
    in_.setSize(2, samplesPerBlock);
    out_.setSize(2, samplesPerBlock);
}

void VocalProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    if (!licence.allowed()) return;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto b = pos->getBpm()) bpm = static_cast<float>(*b);
    chain_.set(settings());
    const int n = buffer.getNumSamples();
    const int inCh = juce::jmin(2, getTotalNumInputChannels());
    if (in_.getNumSamples() < n) { in_.setSize(2, n, false, false, true); out_.setSize(2, n, false, false, true); }
    for (int c = 0; c < inCh; ++c) {
        const float* src = buffer.getReadPointer(c);
        double* dst = in_.getWritePointer(c);
        for (int i = 0; i < n; ++i) dst[i] = src[i];
    }
    const double* in[2] = {in_.getReadPointer(0), in_.getReadPointer(inCh > 1 ? 1 : 0)};
    if (learning.load()) {
        const juce::SpinLock::ScopedTryLockType lock(analyzerLock_);
        if (lock.isLocked()) {
            for (int done = 0; done < n;) {  // the dry voice, before any processing
                const int m = juce::jmin(n - done, static_cast<int>(mono_.size()));
                if (m <= 0) break;
                for (int i = 0; i < m; ++i) mono_[static_cast<size_t>(i)] = 0.5 * (in[0][done + i] + in[1][done + i]);
                analyzer_.push(mono_.data(), m);
                done += m;
            }
            learnProgress = static_cast<float>(analyzer_.progress());
        }
    }
    chain_.process(in, inCh, out_.getWritePointer(0), out_.getWritePointer(1), n);
    for (int c = 0; c < juce::jmin(2, buffer.getNumChannels()); ++c) {
        float* dst = buffer.getWritePointer(c);
        const double* src = out_.getReadPointer(c);
        for (int i = 0; i < n; ++i) dst[i] = static_cast<float>(src[i]);
    }
    detectedHz = static_cast<float>(chain_.detectedHz());
    targetMidi = static_cast<float>(chain_.targetMidi());
    cents = static_cast<float>(chain_.correctionCents());
}

void VocalProcessor::parameterChanged(const juce::String& id, float value) {
    if (id != "style" || loadingState_) return;
    // set the other parameters from the message thread, never from inside the host's audio callback
    pendingStyle_ = static_cast<int>(value);
    triggerAsyncUpdate();
}

void VocalProcessor::startLearn() {
    {
        const juce::SpinLock::ScopedLockType lock(analyzerLock_);
        analyzer_.reset();
    }
    learnProgress = 0.0f;
    learning = true;
}

void VocalProcessor::finishLearn() {
    learning = false;
    const juce::SpinLock::ScopedLockType lock(analyzerLock_);
    profile = analyzer_.result();
}

void VocalProcessor::applySuggestion(int style) {
    style = juce::jlimit(0, 6, style);
    pendingAdjust_ = profile.settingsFor(style);
    auto* p = params.getParameter("style");
    if (static_cast<int>(params.getRawParameterValue("style")->load()) == style) {
        applyStyle(style);  // same style again: no parameter change to wait for
    } else {
        p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(style)));
    }
}

void VocalProcessor::applyStyle(int index) {
    const auto& s = souq::kVocalStyles[static_cast<size_t>(juce::jlimit(0, 6, index))];
    auto set = [this](const char* id, double v) {
        auto* p = params.getParameter(id);
        p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(v)));
    };
    set("tune", s.tune * 100);
    set("doubles", s.doubles * 100);
    set("delay", s.delay * 100);
    set("space", s.space * 100);
    set("warmth", s.warmth * 100);
    set("deess", s.deess * 100);
    set("scale", static_cast<int>(s.scale));
    if (pendingAdjust_ && pendingAdjust_->style == index) {  // what Learn heard in the voice
        const auto& a = *pendingAdjust_;
        set("key", a.key);
        set("scale", static_cast<int>(a.scale));
        set("tune", a.tune * 100);
        set("deess", a.deess * 100);
        set("warmth", a.warmth * 100);
    }
    pendingAdjust_.reset();
}

int VocalProcessor::getCurrentProgram() { return static_cast<int>(params.getRawParameterValue("style")->load()); }

void VocalProcessor::setCurrentProgram(int i) {
    auto* p = params.getParameter("style");
    p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(juce::jlimit(0, 6, i))));
}

const juce::String VocalProcessor::getProgramName(int i) {
    return juce::String::fromUTF8(souq::kVocalStyles[static_cast<size_t>(juce::jlimit(0, 6, i))].name);
}

juce::AudioProcessorEditor* VocalProcessor::createEditor() { return new VocalEditor(*this); }

void VocalProcessor::getStateInformation(juce::MemoryBlock& destData) {
    if (auto xml = params.copyState().createXml()) copyXmlToBinary(*xml, destData);
}

void VocalProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(params.state.getType())) {
            loadingState_ = true;  // a saved session keeps its own knob values
            params.replaceState(juce::ValueTree::fromXml(*xml));
            loadingState_ = false;
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new VocalProcessor(); }
