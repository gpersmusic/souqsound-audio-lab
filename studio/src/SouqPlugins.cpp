#include "SouqPlugins.h"

#include <tracktion_engine/tracktion_engine.h>


// Each plugin's createPluginFilter(), renamed by CMake (studio/CMakeLists.txt)
juce::AudioProcessor* JUCE_CALLTYPE souqCreate_master();
juce::AudioProcessor* JUCE_CALLTYPE souqCreate_mixdoctor();
juce::AudioProcessor* JUCE_CALLTYPE souqCreate_room();
juce::AudioProcessor* JUCE_CALLTYPE souqCreate_vocalstyles();
juce::AudioProcessor* JUCE_CALLTYPE souqCreate_keys();
juce::AudioProcessor* JUCE_CALLTYPE souqCreate_beats();
juce::AudioProcessor* JUCE_CALLTYPE souqCreate_strings();
juce::AudioProcessor* JUCE_CALLTYPE souqCreate_chop();
juce::AudioProcessor* JUCE_CALLTYPE souqCreate_synth();
juce::AudioProcessor* JUCE_CALLTYPE souqCreate_pads();

namespace souqstudio {

const std::vector<SouqPluginInfo>& souqPlugins() {
    static const std::vector<SouqPluginInfo> list{
        {"keys", "SouqSound Keys", "Orgue, piano \xc3\xa9lectrique, lead oriental, accord\xc3\xa9on", true, &souqCreate_keys},
        {"beats", "SouqSound Beats", "Batterie orientale et 808", true, &souqCreate_beats},
        {"strings", "SouqSound Strings", "Oud, qanun, saz, guitare", true, &souqCreate_strings},
        {"chop", "SouqSound Chop", "Sampler : d\xc3\xa9""coupe un son en tranches", true, &souqCreate_chop},
        {"synth", "SouqSound Synth", "Synth\xc3\xa9tiseur trap, ra\xc3\xaf, pop arabe, afro", true, &souqCreate_synth},
        {"pads", "SouqSound Pads", "Nappes et textures granulaires", true, &souqCreate_pads},
        {"vocalstyles", "SouqSound Vocal Styles", "Cha\xc3\xaene voix : justesse, de-esser, effets", false, &souqCreate_vocalstyles},
        {"mixdoctor", "SouqSound Mix Doctor", "Diagnostic et correction du mix", false, &souqCreate_mixdoctor},
        {"master", "SouqSound Master", "Mastering au niveau streaming", false, &souqCreate_master},
        {"room", "SouqSound Room", "Correction de la pi\xc3\xa8""ce d'\xc3\xa9""coute", false, &souqCreate_room},
    };
    return list;
}

const SouqPluginInfo* findSouqPlugin(const juce::String& id) {
    for (auto& p : souqPlugins())
        if (id == p.id) return &p;
    return nullptr;
}

juce::PluginDescription describe(const SouqPluginInfo& info) {
    juce::PluginDescription d;
    d.name = d.descriptiveName = info.name;
    d.pluginFormatName = kFormatName;
    d.category = info.instrument ? "Instrument" : "Effet";
    d.manufacturerName = "SouqSound";
    d.version = JUCE_APPLICATION_VERSION_STRING;
    d.fileOrIdentifier = juce::String("souqsound:") + info.id;
    d.uniqueId = d.deprecatedUid = static_cast<int>(juce::String(info.id).hashCode() & 0x7fffffff);
    d.isInstrument = info.instrument;
    d.numInputChannels = info.instrument ? 0 : 2;
    d.numOutputChannels = 2;
    d.hasSharedContainer = false;
    d.hasARAExtension = false;
    return d;
}

bool isSouqDescription(const juce::PluginDescription& d) {
    return d.pluginFormatName == kFormatName && d.fileOrIdentifier.startsWith("souqsound:");
}

namespace {

// A parameter of the wrapper that reads and writes the plugin's own parameter, and
// passes on the changes the plugin's editor makes.
class ForwardedParameter : public juce::AudioPluginInstance::HostedParameter,
                           private juce::AudioProcessorParameter::Listener {
public:
    explicit ForwardedParameter(juce::AudioProcessorParameter& inner) : inner_(inner) {
        id_ = "p" + juce::String(inner.getParameterIndex());
        if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(&inner)) id_ = withId->paramID;
        inner_.addListener(this);
    }
    ~ForwardedParameter() override { inner_.removeListener(this); }

    juce::String getParameterID() const override { return id_; }
    float getValue() const override { return inner_.getValue(); }
    void setValue(float v) override { inner_.setValue(v); }
    float getDefaultValue() const override { return inner_.getDefaultValue(); }
    juce::String getName(int maxLength) const override { return inner_.getName(maxLength); }
    juce::String getLabel() const override { return inner_.getLabel(); }
    int getNumSteps() const override { return inner_.getNumSteps(); }
    bool isDiscrete() const override { return inner_.isDiscrete(); }
    bool isBoolean() const override { return inner_.isBoolean(); }
    juce::String getText(float v, int maxLength) const override { return inner_.getText(v, maxLength); }
    float getValueForText(const juce::String& t) const override { return inner_.getValueForText(t); }
    bool isOrientationInverted() const override { return inner_.isOrientationInverted(); }
    bool isAutomatable() const override { return inner_.isAutomatable(); }
    bool isMetaParameter() const override { return inner_.isMetaParameter(); }
    juce::StringArray getAllValueStrings() const override { return inner_.getAllValueStrings(); }

private:
    void parameterValueChanged(int, float v) override { sendValueChangedMessageToListeners(v); }
    void parameterGestureChanged(int, bool starting) override {
        if (starting) beginChangeGesture();
        else endChangeGesture();
    }

    juce::AudioProcessorParameter& inner_;
    juce::String id_;
};

// Holds the plugin's own editor; deleting this deletes it first.
class ForwardedEditor : public juce::AudioProcessorEditor {
public:
    ForwardedEditor(juce::AudioProcessor& wrapper, juce::AudioProcessor& inner)
        : juce::AudioProcessorEditor(wrapper), inner_(inner) {
        editor_.reset(inner.createEditorIfNeeded());
        if (editor_ == nullptr) editor_ = std::make_unique<juce::GenericAudioProcessorEditor>(inner);
        addAndMakeVisible(*editor_);
        setResizable(editor_->isResizable(), false);
        setSize(editor_->getWidth(), editor_->getHeight());
    }
    ~ForwardedEditor() override { editor_.reset(); }

    void resized() override {
        if (editor_ != nullptr && !resizingFromChild_) editor_->setBounds(getLocalBounds());
    }
    void childBoundsChanged(juce::Component* c) override {
        if (c != editor_.get()) return;
        const juce::ScopedValueSetter<bool> guard(resizingFromChild_, true);
        setSize(editor_->getWidth(), editor_->getHeight());
    }

private:
    juce::AudioProcessor& inner_;
    std::unique_ptr<juce::AudioProcessorEditor> editor_;
    bool resizingFromChild_ = false;
};

// Owns the plugin's processor. A base class, so that it is built before the wrapper and
// deleted after it (the wrapper's parameters listen to the processor's until the end).
struct InnerHolder {
    explicit InnerHolder(std::unique_ptr<juce::AudioProcessor> p) : inner_(std::move(p)) {}
    std::unique_ptr<juce::AudioProcessor> inner_;
};

class SouqInstance : private InnerHolder, public juce::AudioPluginInstance, private juce::AudioProcessorListener {
public:
    SouqInstance(const SouqPluginInfo& info, std::unique_ptr<juce::AudioProcessor> inner)
        : InnerHolder(std::move(inner)), juce::AudioPluginInstance(busesOf(*inner_)), info_(info) {
        for (auto* p : inner_->getParameters()) addHostedParameter(std::make_unique<ForwardedParameter>(*p));
        inner_->addListener(this);
        setLatencySamples(inner_->getLatencySamples());
    }
    ~SouqInstance() override { inner_->removeListener(this); }

    void fillInPluginDescription(juce::PluginDescription& d) const override { d = describe(info_); }
    const juce::String getName() const override { return info_.name; }

    void prepareToPlay(double sampleRate, int blockSize) override {
        lastRate_ = sampleRate;
        lastBlock_ = blockSize;
        inner_->setBusesLayout(getBusesLayout());
        inner_->setRateAndBufferSizeDetails(sampleRate, blockSize);
        inner_->prepareToPlay(sampleRate, blockSize);
        setLatencySamples(inner_->getLatencySamples());
    }
    void releaseResources() override { inner_->releaseResources(); }
    using juce::AudioPluginInstance::processBlock;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override {
        inner_->processBlock(buffer, midi);
    }
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override {
        return inner_->checkBusesLayoutSupported(layouts);
    }
    void setPlayHead(juce::AudioPlayHead* ph) override {
        juce::AudioPluginInstance::setPlayHead(ph);
        inner_->setPlayHead(ph);
    }
    void setNonRealtime(bool nonRealtime) noexcept override {
        juce::AudioPluginInstance::setNonRealtime(nonRealtime);
        inner_->setNonRealtime(nonRealtime);
    }
    void reset() override { inner_->reset(); }

    double getTailLengthSeconds() const override { return inner_->getTailLengthSeconds(); }
    bool acceptsMidi() const override { return inner_->acceptsMidi(); }
    bool producesMidi() const override { return inner_->producesMidi(); }
    bool isMidiEffect() const override { return inner_->isMidiEffect(); }

    juce::AudioProcessorEditor* createEditor() override { return new ForwardedEditor(*this, *inner_); }
    bool hasEditor() const override { return true; }

    int getNumPrograms() override { return inner_->getNumPrograms(); }
    int getCurrentProgram() override { return inner_->getCurrentProgram(); }
    void setCurrentProgram(int i) override { inner_->setCurrentProgram(i); }
    const juce::String getProgramName(int i) override { return inner_->getProgramName(i); }
    void changeProgramName(int i, const juce::String& n) override { inner_->changeProgramName(i, n); }
    void getStateInformation(juce::MemoryBlock& dest) override { inner_->getStateInformation(dest); }
    void setStateInformation(const void* data, int size) override { inner_->setStateInformation(data, size); }

    juce::AudioProcessor& inner() { return *inner_; }
    void clearState() {
        const juce::ScopedLock sl(getCallbackLock());
        inner_->reset();
        if (lastRate_ > 0.0) {
            inner_->releaseResources();
            inner_->prepareToPlay(lastRate_, lastBlock_);
        }
    }

    static BusesProperties busesOf(const juce::AudioProcessor& p) {
        BusesProperties props;
        for (int i = 0; i < p.getBusCount(true); ++i)
            if (auto* b = p.getBus(true, i)) props.addBus(true, b->getName(), b->getDefaultLayout(), b->isEnabledByDefault());
        for (int i = 0; i < p.getBusCount(false); ++i)
            if (auto* b = p.getBus(false, i)) props.addBus(false, b->getName(), b->getDefaultLayout(), b->isEnabledByDefault());
        return props;
    }

private:
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const juce::AudioProcessorListener::ChangeDetails& details) override {
        if (details.latencyChanged) setLatencySamples(inner_->getLatencySamples());
        updateHostDisplay(details);
    }

    const SouqPluginInfo& info_;
    double lastRate_ = 0.0;
    int lastBlock_ = 512;
};

}  // namespace

std::unique_ptr<juce::AudioPluginInstance> createSouqInstance(const juce::PluginDescription& desc) {
    if (!isSouqDescription(desc)) return {};
    const auto* info = findSouqPlugin(desc.fileOrIdentifier.fromFirstOccurrenceOf(":", false, false));
    if (info == nullptr) return {};
    return std::make_unique<SouqInstance>(*info, std::unique_ptr<juce::AudioProcessor>(info->create()));
}

void clearPluginState(juce::AudioPluginInstance& p) {
    if (auto* souq = dynamic_cast<SouqInstance*>(&p)) souq->clearState();
    else p.reset();
}

void registerSouqPlugins(tracktion::Engine& engine) {
    auto& pm = engine.getPluginManager();
    for (auto& info : souqPlugins()) pm.knownPluginList.addType(describe(info));

    auto fallback = pm.createPluginInstance;
    pm.createPluginInstance = [fallback](const juce::PluginDescription& d, double rate, int block, juce::String& error)
        -> std::unique_ptr<juce::AudioPluginInstance> {
        if (isSouqDescription(d)) {
            auto instance = createSouqInstance(d);
            if (instance == nullptr) error = "Plugin SouqSound inconnu : " + d.fileOrIdentifier;
            return instance;
        }
        return fallback(d, rate, block, error);
    };
}

}  // namespace souqstudio
