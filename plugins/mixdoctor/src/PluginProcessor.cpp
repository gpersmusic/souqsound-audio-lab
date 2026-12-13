#include "PluginProcessor.h"

#include "PluginEditor.h"

using APVTS = juce::AudioProcessorValueTreeState;

DoctorProcessor::DoctorProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      juce::Thread("SouqSound Mix Doctor analysis"),
      params(*this, nullptr, "SouqSoundMixDoctor", layout()) {
    fifoData_.assign(static_cast<size_t>(fifo_.getTotalSize()) * 2, 0.0f);
    chain_ = std::make_unique<souq::CorrectionChain>();
    startThread(juce::Thread::Priority::low);
}

DoctorProcessor::~DoctorProcessor() {
    cancelPendingUpdate();
    signalThreadShouldExit();
    dataReady_.signal();
    stopThread(2000);
}

APVTS::ParameterLayout DoctorProcessor::layout() {
    APVTS::ParameterLayout l;
    l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"correct", 1}, "Apply corrections", true));
    return l;
}

bool DoctorProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono()) return false;
    return out == layouts.getMainInputChannelSet();
}

void DoctorProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    const bool changed = std::abs(sampleRate - sampleRate_) > 1e-6 || juce::jmin(2, getTotalNumOutputChannels()) != channels_;
    sampleRate_ = sampleRate;
    channels_ = juce::jmin(2, getTotalNumOutputChannels());
    work_.setSize(2, samplesPerBlock);
    if (changed) resetAnalyser_ = true;
    rebuildChain();
}

void DoctorProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    if (!licence.allowed()) return;
    const int n = buffer.getNumSamples();
    const int ch = juce::jmin(2, buffer.getNumChannels());

    float peak = 0.0f;
    for (int c = 0; c < ch; ++c) peak = std::max(peak, buffer.getMagnitude(c, 0, n));
    if (analysing_.load() && peak > 1.0e-4f) {  // copy the music (not the silence) for the worker; drop a block rather than wait
        int s1, z1, s2, z2;
        fifo_.prepareToWrite(n, s1, z1, s2, z2);
        auto put = [&](int start, int size, int offset) {
            for (int i = 0; i < size; ++i)
                for (int c = 0; c < 2; ++c)
                    fifoData_[static_cast<size_t>((start + i) * 2 + c)] = buffer.getReadPointer(juce::jmin(c, ch - 1))[offset + i];
        };
        if (z1 + z2 == n) {
            put(s1, z1, 0);
            put(s2, z2, z1);
            fifo_.finishedWrite(z1 + z2);
            dataReady_.signal();
        }
    }

    if (params.getRawParameterValue("correct")->load() < 0.5f) return;
    const juce::SpinLock::ScopedLockType lock(chainLock_);
    if (!chain_ || chain_->empty()) return;
    if (work_.getNumSamples() < n) work_.setSize(2, n, false, false, true);
    double* io[2] = {work_.getWritePointer(0), work_.getWritePointer(1)};
    for (int c = 0; c < ch; ++c) {
        const float* src = buffer.getReadPointer(c);
        for (int i = 0; i < n; ++i) io[c][i] = src[i];
    }
    chain_->process(io, n);
    for (int c = 0; c < ch; ++c) {
        float* dst = buffer.getWritePointer(c);
        for (int i = 0; i < n; ++i) dst[i] = static_cast<float>(io[c][i]);
    }
}

// ------------------------------------------------------------------ worker
void DoctorProcessor::run() {
    std::vector<double> l(4096), r(4096);
    double lastPublish = 0.0;
    bool prepared = false;
    while (!threadShouldExit()) {
        dataReady_.wait(200);
        if (resetAnalyser_.exchange(false) || !prepared) {
            analyser_.prepare(sampleRate_, channels_);
            prepared = true;
            lastPublish = 0.0;
            seconds_ = 0.0;
        }
        bool any = false;
        while (fifo_.getNumReady() > 0) {
            int s1, z1, s2, z2;
            fifo_.prepareToRead(juce::jmin(4096, fifo_.getNumReady()), s1, z1, s2, z2);
            int k = 0;
            for (int part = 0; part < 2; ++part) {
                const int s = part ? s2 : s1, z = part ? z2 : z1;
                for (int i = 0; i < z; ++i, ++k) {
                    l[static_cast<size_t>(k)] = fifoData_[static_cast<size_t>((s + i) * 2)];
                    r[static_cast<size_t>(k)] = fifoData_[static_cast<size_t>((s + i) * 2 + 1)];
                }
            }
            fifo_.finishedRead(z1 + z2);
            const double* ptr[2] = {l.data(), r.data()};
            analyser_.process(ptr, k);
            any = true;
        }
        if (finalize_.exchange(false)) {
            publishFinal();
            continue;
        }
        if (any && analysing_.load() && analyser_.seconds() >= kAutoSeconds) {  // heard enough: diagnose and correct
            analysing_ = false;
            seconds_ = analyser_.seconds();
            publishFinal();
            triggerAsyncUpdate();
            continue;
        }
        if (any) {
            seconds_ = analyser_.seconds();
            if (analyser_.seconds() - lastPublish >= 1.0) {  // a fresh diagnosis every second of music
                lastPublish = analyser_.seconds();
                publishDiagnosis();
            }
        }
    }
}

void DoctorProcessor::publishDiagnosis() {
    auto m = analyser_.measurements();
    auto d = souq::diagnoseMix(m);
    const juce::ScopedLock sl(snapLock_);
    // keep the user's switches for findings that are still there
    std::vector<Finding> f;
    for (const auto& is : d.issues) {
        Finding x{is, false};
        for (const auto& old : snap_.findings)
            if (old.issue.type == is.type) x.enabled = old.enabled;
        f.push_back(x);
    }
    snap_.measurements = std::move(m);
    snap_.diagnosis = std::move(d);
    snap_.findings = std::move(f);
    snap_.valid = true;
}

// ----------------------------------------------------------- message thread
void DoctorProcessor::startAnalysis() {
    resetAnalyser_ = true;
    {
        const juce::ScopedLock sl(snapLock_);
        snap_.valid = false;
    }
    fifo_.reset();
    analysing_ = true;
    dataReady_.signal();
}

void DoctorProcessor::stopAnalysis() {
    analysing_ = false;
    triggerAsyncUpdate();  // finishing by hand also switches the corrections on
    finalize_ = true;  // the worker drains the FIFO, then publishes the final diagnosis
    dataReady_.signal();
}

void DoctorProcessor::publishFinal() {
    if (analyser_.seconds() > 0.5) {
        auto m = analyser_.measurements();
        auto d = souq::diagnoseMix(m);
        const juce::ScopedLock sl(snapLock_);
        std::vector<Finding> f;
        for (const auto& is : d.issues) f.push_back({is, is.correction.type != souq::CorrectionType::none});  // corrections on by default
        snap_.measurements = std::move(m);
        snap_.diagnosis = std::move(d);
        snap_.findings = std::move(f);
        snap_.valid = true;
    }
    rebuildChain();
}

DoctorProcessor::Snapshot DoctorProcessor::snapshot() const {
    const juce::ScopedLock sl(snapLock_);
    return snap_;
}

void DoctorProcessor::setFindingEnabled(int index, bool on) {
    {
        const juce::ScopedLock sl(snapLock_);
        if (index < 0 || index >= static_cast<int>(snap_.findings.size())) return;
        snap_.findings[static_cast<size_t>(index)].enabled = on;
    }
    rebuildChain();
}

void DoctorProcessor::setAllEnabled(bool on) {
    {
        const juce::ScopedLock sl(snapLock_);
        for (auto& f : snap_.findings) f.enabled = on && f.issue.correction.type != souq::CorrectionType::none;
    }
    rebuildChain();
}

void DoctorProcessor::rebuildChain() {
    std::vector<souq::Correction> mods;
    {
        const juce::ScopedLock sl(snapLock_);
        if (!analysing_.load())
            for (const auto& f : snap_.findings)
                if (f.enabled && f.issue.correction.type != souq::CorrectionType::none) mods.push_back(f.issue.correction);
    }
    auto next = std::make_unique<souq::CorrectionChain>();
    next->prepare(sampleRate_, channels_);
    next->configure(mods);
    {
        const juce::SpinLock::ScopedLockType lock(chainLock_);
        std::swap(chain_, next);
    }
}

void DoctorProcessor::handleAsyncUpdate() {
    auto* p = params.getParameter("correct");
    p->setValueNotifyingHost(1.0f);
}

juce::AudioProcessorEditor* DoctorProcessor::createEditor() { return new DoctorEditor(*this); }

// ------------------------------------------------------------------ state
namespace {
const char* kTypes[] = {"none", "peaking", "high_shelf", "highpass", "dc_remove", "bass_mono"};
}

void DoctorProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = params.copyState();
    juce::ValueTree findings("Findings");
    const auto s = snapshot();
    if (s.valid) {
        auto num = [](const std::optional<double>& v) { return v ? juce::var(*v) : juce::var(); };
        findings.setProperty("seconds", s.measurements.seconds, nullptr);
        findings.setProperty("integrated", num(s.measurements.integratedLufs), nullptr);
        findings.setProperty("lra", num(s.measurements.loudnessRangeLu), nullptr);
        findings.setProperty("tp", num(s.measurements.truePeakDbtp), nullptr);
        findings.setProperty("plr", num(s.measurements.plrDb), nullptr);
        findings.setProperty("corr", num(s.measurements.correlation), nullptr);
        findings.setProperty("lowcorr", num(s.measurements.lowBandCorrelation), nullptr);
        for (const auto& f : s.findings) {
            juce::ValueTree t("Finding");
            const auto& i = f.issue;
            t.setProperty("type", juce::String(i.type), nullptr);
            t.setProperty("severity", static_cast<int>(i.severity), nullptr);
            t.setProperty("measured", i.measured, nullptr);
            t.setProperty("threshold", i.threshold, nullptr);
            t.setProperty("lo", i.freqLowHz, nullptr);
            t.setProperty("hi", i.freqHighHz, nullptr);
            t.setProperty("ctype", kTypes[static_cast<int>(i.correction.type)], nullptr);
            t.setProperty("freq", i.correction.freqHz, nullptr);
            t.setProperty("gain", i.correction.gainDb, nullptr);
            t.setProperty("q", i.correction.q, nullptr);
            t.setProperty("order", i.correction.order, nullptr);
            t.setProperty("enabled", f.enabled, nullptr);
            findings.appendChild(t, nullptr);
        }
    }
    state.removeChild(state.getChildWithName("Findings"), nullptr);
    state.appendChild(findings, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void DoctorProcessor::setStateInformation(const void* data, int sizeInBytes) {
    auto xml = getXmlFromBinary(data, sizeInBytes);
    if (!xml || !xml->hasTagName(params.state.getType())) return;
    auto tree = juce::ValueTree::fromXml(*xml);
    const auto findings = tree.getChildWithName("Findings");
    params.replaceState(tree);
    Snapshot s;
    if (findings.isValid() && findings.hasProperty("seconds")) {
        auto opt = [&](const char* k) {
            const auto v = findings.getProperty(k);
            return v.isVoid() ? std::optional<double>() : std::optional<double>(static_cast<double>(v));
        };
        s.measurements.seconds = findings.getProperty("seconds");
        s.measurements.integratedLufs = opt("integrated");
        s.measurements.loudnessRangeLu = opt("lra");
        s.measurements.truePeakDbtp = opt("tp");
        s.measurements.plrDb = opt("plr");
        s.measurements.correlation = opt("corr");
        s.measurements.lowBandCorrelation = opt("lowcorr");
        for (const auto& t : findings) {
            Finding f;
            f.issue.type = t.getProperty("type").toString().toStdString();
            f.issue.severity = static_cast<souq::Severity>(static_cast<int>(t.getProperty("severity")));
            f.issue.measured = t.getProperty("measured");
            f.issue.threshold = t.getProperty("threshold");
            f.issue.freqLowHz = t.getProperty("lo");
            f.issue.freqHighHz = t.getProperty("hi");
            const auto ct = t.getProperty("ctype").toString();
            for (int k = 0; k < 6; ++k)
                if (ct == kTypes[k]) f.issue.correction.type = static_cast<souq::CorrectionType>(k);
            f.issue.correction.freqHz = t.getProperty("freq");
            f.issue.correction.gainDb = t.getProperty("gain");
            f.issue.correction.q = t.getProperty("q");
            f.issue.correction.order = t.getProperty("order");
            f.enabled = t.getProperty("enabled");
            s.findings.push_back(f);
        }
        s.valid = true;
    }
    {
        const juce::ScopedLock sl(snapLock_);
        snap_ = std::move(s);
    }
    rebuildChain();
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DoctorProcessor(); }
