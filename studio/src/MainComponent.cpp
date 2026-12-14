#include "SouqPlugins.h"
#include "StudioUI.h"

namespace souqstudio {

using souqui::kFaint;
using souqui::kLine;
using souqui::kMuted;
using souqui::kText;

namespace {
constexpr int kTopBar = 58, kHeaderWidth = 250, kRulerHeight = 24, kRackHeight = 112, kKeyboardHeight = 64;
constexpr const char* kKeyboardDevice = "Clavier SouqSound";

juce::String timeText(te::Edit& edit, te::TimePosition t) {
    auto bb = edit.tempoSequence.toBarsAndBeats(t);
    const auto secs = t.inSeconds();
    return juce::String(bb.bars + 1) + "." + juce::String(static_cast<int>(bb.getWholeBeats()) + 1) + "   " +
           juce::String::formatted("%d:%02d.%d", static_cast<int>(secs) / 60, static_cast<int>(secs) % 60,
                                   static_cast<int>(secs * 10.0) % 10);
}
}  // namespace

// ------------------------------------------------------------------ plugin windows
#if JUCE_LINUX
constexpr bool kAddPluginWindowToDesktop = false;
#else
constexpr bool kAddPluginWindowToDesktop = true;
#endif

PluginWindow::PluginWindow(te::Plugin& plugin)
    : juce::DocumentWindow(plugin.getName(), kPanelDark, juce::DocumentWindow::closeButton, kAddPluginWindowToDesktop),
      plugin_(plugin) {
    setUsingNativeTitleBar(true);
    editor_ = plugin.createEditor();
    if (editor_ != nullptr) setContentNonOwned(editor_.get(), true);
    setResizable(editor_ != nullptr && editor_->allowWindowResizing(), false);
    setBoundsConstrained(getLocalBounds() + plugin.windowState->choosePositionForPluginWindow());
#if JUCE_LINUX
    setAlwaysOnTop(true);
    addToDesktop();
#endif
}

PluginWindow::~PluginWindow() {
    plugin_.edit.flushPluginStateIfNeeded(plugin_);
    clearContentComponent();
    editor_.reset();
}

void PluginWindow::moved() {
    plugin_.windowState->lastWindowBounds = getBounds();
}

std::unique_ptr<juce::Component> PluginWindow::create(te::Plugin& plugin) {
    if (auto* ext = dynamic_cast<te::ExternalPlugin*>(&plugin))
        if (ext->getAudioPluginInstance() == nullptr) return {};
    auto w = std::make_unique<PluginWindow>(plugin);
    if (w->getContentComponent() == nullptr) return {};
    w->setVisible(true);
    w->toFront(true);
    return w;
}

std::unique_ptr<juce::Component> StudioUIBehaviour::createPluginWindow(te::PluginWindowState& state) {
    if (auto* ws = dynamic_cast<te::Plugin::WindowState*>(&state)) return PluginWindow::create(ws->plugin);
    return {};
}

void StudioUIBehaviour::recreatePluginWindowContentAsync(te::Plugin& p) {
    // simplest and safe: close and reopen the window
    if (p.windowState->isWindowShowing()) {
        p.windowState->closeWindowExplicitly();
        juce::MessageManager::callAsync([pp = te::Plugin::Ptr(&p)] { pp->showWindowExplicitly(); });
    }
}

void StudioUIBehaviour::showWarningAlert(const juce::String& title, const juce::String& message) {
    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, title, message);
}

void StudioUIBehaviour::showWarningMessage(const juce::String& message) {
    if (onStatus) onStatus(message);
}

void StudioUIBehaviour::showInfoMessage(const juce::String& message) {
    if (onStatus) onStatus(message);
}

void StudioUIBehaviour::runTaskWithProgressBar(te::ThreadPoolJobWithProgress& task) {
    while (task.runJob() == juce::ThreadPoolJob::jobNeedsRunningAgain) {}
}

// ------------------------------------------------------------------ rack
RackPanel::RackPanel(MainComponent& main) : main_(main) {
    trackTitle_.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    masterTitle_.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    masterTitle_.setText("MASTER", juce::dontSendNotification);
    for (auto* l : {&trackTitle_, &masterTitle_}) {
        l->setColour(juce::Label::textColourId, kMuted);
        addAndMakeVisible(l);
    }
    addEffect_.onClick = [this] {
        if (auto* t = main_.selectedTrack()) showAddMenu(t->pluginList, false);
    };
    addMaster_.onClick = [this] { showAddMenu(main_.studio.edit().getMasterPluginList(), true); };
    for (auto* b : {&addEffect_, &addMaster_}) {
        b->getProperties().set("compact", true);
        addAndMakeVisible(b);
    }
    masterVolume_.setRange(-60.0, 6.0, 0.1);
    masterVolume_.setTextValueSuffix(" dB");
    masterVolume_.setDoubleClickReturnValue(true, 0.0);
    masterVolume_.onValueChange = [this] {
        if (auto v = main_.studio.edit().getMasterVolumePlugin()) v->setVolumeDb(static_cast<float>(masterVolume_.getValue()));
    };
    addAndMakeVisible(masterVolume_);
}

juce::TextButton& RackPanel::addSlot(te::Plugin* plugin, te::PluginList* list, bool instrument) {
    auto* b = (list == &main_.studio.edit().getMasterPluginList() ? masterSlots_ : trackSlots_).add(new juce::TextButton());
    auto name = plugin->getName().replace("SouqSound ", "");
    if (!plugin->isEnabled()) name << " (off)";
    b->setButtonText(name);
    b->getProperties().set("compact", true);
    b->setTooltip(souqui::tr("Clic : ouvrir. Clic droit : désactiver, retirer."));
    if (instrument) b->setColour(juce::TextButton::buttonColourId, juce::Colour(0xffffcf6b).withAlpha(0.25f));
    b->onClick = [this, p = te::Plugin::Ptr(plugin), instrument] {
        if (juce::ModifierKeys::currentModifiers.isPopupMenu()) {
            juce::PopupMenu m;
            m.addItem(p->isEnabled() ? souqui::tr("Désactiver") : "Activer", [this, p] {
                p->setEnabled(!p->isEnabled());
                rebuild();
            });
            if (!instrument)
                m.addItem("Retirer", [this, p] {
                    p->deleteFromParent();
                    rebuild();
                });
            m.showMenuAsync({});
        } else {
            p->showWindowExplicitly();
        }
    };
    addAndMakeVisible(b);
    return *b;
}

void RackPanel::showAddMenu(te::PluginList& list, bool master) {
    juce::PopupMenu souq, others;
    for (auto& info : souqPlugins())
        if (!info.instrument)
            souq.addItem(juce::String(info.name).replace("SouqSound ", "") + "  -  " + souqui::tr(info.role), [this, &list, master, d = describe(info)] {
                te::Plugin::Ptr p;
                if (master) p = main_.studio.insertMasterPlugin(d);
                else if (auto* t = main_.selectedTrack()) p = main_.studio.insertPlugin(*t, d);
                if (p != nullptr) p->showWindowExplicitly();
                juce::ignoreUnused(list);
                rebuild();
            });
    for (auto& d : main_.studio.engine().getPluginManager().knownPluginList.getTypes())
        if (!isSouqDescription(d) && !d.isInstrument)
            others.addItem(d.name + "  (" + d.manufacturerName + ")", [this, master, d] {
                te::Plugin::Ptr p;
                if (master) p = main_.studio.insertMasterPlugin(d);
                else if (auto* t = main_.selectedTrack()) p = main_.studio.insertPlugin(*t, d);
                if (p != nullptr) p->showWindowExplicitly();
                rebuild();
            });
    juce::PopupMenu m;
    m.addSectionHeader("SouqSound");
    m.addSubMenu("Effets SouqSound", souq);
#if JUCE_MAC
    m.addSubMenu("Autres plugins (VST3, AU)", others, others.getNumItems() > 0);
#else
    m.addSubMenu("Autres plugins (VST3)", others, others.getNumItems() > 0);
#endif
    m.addSeparator();
    m.addItem(souqui::tr("Rechercher les plugins installés..."), [this] {
        auto& pm = main_.studio.engine().getPluginManager();
        auto& formats = pm.pluginFormatManager;
        for (auto* format : formats.getFormats()) {
            juce::PluginDirectoryScanner scanner(pm.knownPluginList, *format, format->getDefaultLocationsToSearch(), true,
                                                 juce::File(), true);
            juce::String name;
            main_.setStatus("Recherche des plugins " + format->getName() + "...");
            while (scanner.scanNextFile(true, name)) {}
        }
        main_.setStatus(juce::String(pm.knownPluginList.getNumTypes() - static_cast<int>(souqPlugins().size())) + souqui::tr(" plugins trouvés"));
    });
    m.showMenuAsync({});
}

void RackPanel::rebuild() {
    trackSlots_.clear();
    masterSlots_.clear();
    if (!main_.studio.hasSong()) return;
    if (auto* t = main_.selectedTrack()) {
        trackTitle_.setText(t->getName().toUpperCase(), juce::dontSendNotification);
        bool first = StudioEngine::kindOf(*t) == TrackKind::instrument;
        for (auto* p : StudioEngine::userPlugins(t->pluginList)) {
            addSlot(p, &t->pluginList, first && p->isSynth());
            first = false;
        }
        addEffect_.setEnabled(true);
    } else {
        trackTitle_.setText(souqui::tr("SÉLECTIONNEZ UNE PISTE"), juce::dontSendNotification);
        addEffect_.setEnabled(false);
    }
    for (auto* p : StudioEngine::userPlugins(main_.studio.edit().getMasterPluginList()))
        addSlot(p, &main_.studio.edit().getMasterPluginList(), false);
    if (auto v = main_.studio.edit().getMasterVolumePlugin()) masterVolume_.setValue(v->getVolumeDb(), juce::dontSendNotification);
    resized();
    repaint();
}

void RackPanel::paint(juce::Graphics& g) {
    g.fillAll(kPanelDark);
    g.setColour(kLine);
    g.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));
    g.drawVerticalLine(getWidth() * 2 / 3, 0.0f, static_cast<float>(getHeight()));
}

void RackPanel::resized() {
    auto r = getLocalBounds().reduced(10, 8);
    auto master = r.removeFromRight(getWidth() / 3 - 10).withTrimmedLeft(12);
    trackTitle_.setBounds(r.removeFromTop(20));
    auto row = r.removeFromTop(34);
    for (auto* b : trackSlots_) {
        b->setBounds(row.removeFromLeft(juce::jmin(170, juce::jmax(110, b->getBestWidthForHeight(30) + 20))).reduced(2));
        row.removeFromLeft(4);
    }
    addEffect_.setBounds(row.removeFromLeft(100).reduced(2));

    auto mt = master.removeFromTop(20);
    masterTitle_.setBounds(mt.removeFromLeft(70));
    masterVolume_.setBounds(mt);
    auto mrow = master.removeFromTop(34);
    for (auto* b : masterSlots_) {
        b->setBounds(mrow.removeFromLeft(110).reduced(2));
        mrow.removeFromLeft(4);
    }
    addMaster_.setBounds(mrow.removeFromLeft(130).reduced(2));
}

// ------------------------------------------------------------------ main
MainComponent::MainComponent(StudioEngine& s, StudioUIBehaviour& ui) : studio(s), ui_(ui) {
    ui_.onStatus = [this](const juce::String& m) { setStatus(m); };
    setWantsKeyboardFocus(true);

    songName_.setFont(juce::FontOptions(15.0f, juce::Font::bold));
    time_.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 18.0f, juce::Font::plain));
    time_.setJustificationType(juce::Justification::centred);
    time_.setColour(juce::Label::backgroundColourId, juce::Colours::black.withAlpha(0.35f));
    status_.setColour(juce::Label::textColourId, kMuted);
    status_.setFont(juce::FontOptions(12.0f));
    for (auto* l : {&songName_, &time_, &status_}) addAndMakeVisible(l);

    home_.setTooltip(souqui::tr("Retour au début (Origine)"));
    home_.onClick = [this] { studio.edit().getTransport().setPosition(te::TimePosition()); };
    play_.setTooltip("Lecture / stop (Espace)");
    play_.onClick = [this] { studio.togglePlay(); };
    record_.setTooltip(souqui::tr("Enregistrer les pistes armées (R)"));
    record_.setColour(juce::TextButton::buttonOnColourId, kRecord);
    record_.onClick = [this] { studio.toggleRecord(); };
    metronome_.setTooltip(souqui::tr("Métronome"));
    metronome_.setClickingTogglesState(true);
    metronome_.onClick = [this] { studio.edit().clickTrackEnabled = metronome_.getToggleState(); };
    tempo_.setSliderStyle(juce::Slider::LinearBar);
    // a draggable "96 BPM" box, like the position display (no half-filled bar)
    tempo_.setColour(juce::Slider::trackColourId, juce::Colours::transparentBlack);
    tempo_.setColour(juce::Slider::backgroundColourId, kPanelDark);
    tempo_.setColour(juce::Slider::textBoxBackgroundColourId, kPanelDark);
    tempo_.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    tempo_.setRange(40.0, 240.0, 1.0);
    tempo_.setTextValueSuffix(" BPM");
    tempo_.setTooltip("Tempo");
    tempo_.onValueChange = [this] { studio.edit().tempoSequence.getTempo(0)->setBpm(tempo_.getValue()); };

    newSong_.onClick = [this] { newSong(); };
    open_.onClick = [this] { openSong(); };
    save_.onClick = [this] {
        setStatus(studio.save() ? souqui::tr("Chanson enregistrée : ") + studio.songFile().getFullPathName() : souqui::tr("L'enregistrement a échoué"));
    };
    export_.onClick = [this] { exportSong(); };
    publish_.setEnabled(false);
    publish_.setTooltip(souqui::tr("Bientôt : publiez votre chanson sur les plateformes de streaming depuis le studio (abonnés SouqSound)"));
    audio_.onClick = [this] { showAudioSettings(); };
    addTrack_.onClick = [this] { showAddTrackMenu(); };
    for (auto* b : {&home_, &play_, &record_, &metronome_, &newSong_, &open_, &save_, &export_, &publish_, &audio_, &addTrack_}) {
        b->getProperties().set("compact", true);
        addAndMakeVisible(b);
    }
    addAndMakeVisible(tempo_);

    headerViewport_.setViewedComponent(&headerColumn_, false);
    headerViewport_.setScrollBarsShown(false, false);
    addAndMakeVisible(headerViewport_);
    arrangement_.addAndMakeVisible(ruler_);
    viewport_.setViewedComponent(&arrangement_, false);
    viewport_.setScrollBarsShown(true, true);
    addAndMakeVisible(viewport_);
    addAndMakeVisible(rack_);

    // the on-screen keyboard plays (and records into) the selected instrument track, like a
    // MIDI keyboard; the computer's keys play it too (Q S D F G H J K L..., W/X change octave)
    studio.engine().getDeviceManager().createVirtualMidiDevice(kKeyboardDevice);

    studio.onSongChanged = [this] { attachToSong(); };
    attachToSong();
    startTimerHz(30);
    setSize(1280, 800);
}

MainComponent::~MainComponent() {
    studio.onSongChanged = nullptr;
    if (watchedState_.isValid()) watchedState_.removeListener(this);
}

void MainComponent::attachToSong() {
    if (watchedState_.isValid()) watchedState_.removeListener(this);
    selectedClip_ = nullptr;
    selectedTrackId_ = {};
    if (!studio.hasSong()) return;
    watchedState_ = studio.edit().state;
    watchedState_.addListener(this);
    songName_.setText(studio.songName(), juce::dontSendNotification);
    tempo_.setValue(studio.edit().tempoSequence.getTempo(0)->getBpm(), juce::dontSendNotification);
    metronome_.setToggleState(studio.edit().clickTrackEnabled.get(), juce::dontSendNotification);
    for (auto* t : studio.tracks())
        if (StudioEngine::kindOf(*t) == TrackKind::instrument) {
            selectTrack(t);
            break;
        }
    rebuildTracks();
}

void MainComponent::handleAsyncUpdate() { rebuildTracks(); }

void MainComponent::rebuildTracks() {
    headers_.clear();
    lanes_.clear();
    if (!studio.hasSong()) return;
    for (auto* t : studio.tracks()) {
        headerColumn_.addAndMakeVisible(headers_.add(new TrackHeader(*this, *t)));
        arrangement_.addAndMakeVisible(lanes_.add(new TrackLane(*this, *t)));
    }
    if (selectedClip_ != nullptr && selectedClip_->getTrack() == nullptr) selectedClip_ = nullptr;
    rack_.rebuild();
    layoutArrangement();
}

double MainComponent::visibleSongLength() const {
    return studio.hasSong() ? juce::jmax(120.0, studio.edit().getLength().inSeconds() + 30.0) : 120.0;
}

void MainComponent::layoutArrangement() {
    const int h = laneHeight();
    const int width = juce::jmax(viewport_.getMaximumVisibleWidth(), juce::roundToInt(scale.xFor(visibleSongLength())));
    const int height = juce::jmax(viewport_.getMaximumVisibleHeight(), kRulerHeight + h * lanes_.size() + 40);
    arrangement_.setSize(width, height);
    ruler_.setBounds(0, 0, width, kRulerHeight);
    for (int i = 0; i < lanes_.size(); ++i) lanes_[i]->setBounds(0, kRulerHeight + i * h, width, h);
    headerColumn_.setSize(kHeaderWidth, height);
    for (int i = 0; i < headers_.size(); ++i) headers_[i]->setBounds(0, kRulerHeight + i * h, kHeaderWidth, h);
    addTrack_.setBounds(headerViewport_.getX() + 8, headerViewport_.getY() + kRulerHeight + h * headers_.size() + 8 - headerViewport_.getViewPositionY(),
                        kHeaderWidth - 16, 28);
    addTrack_.toFront(false);
    arrangement_.repaint();
}

void MainComponent::paint(juce::Graphics& g) {
    g.fillAll(kPanelDark);
    auto top = getLocalBounds().removeFromTop(kTopBar).toFloat();
    juce::ColourGradient grad(studioTheme().from, 0.0f, 0.0f, studioTheme().to, top.getWidth(), 0.0f, false);
    g.setGradientFill(grad);
    g.fillRect(top);
    g.setColour(studioTheme().accent);
    g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
    g.drawText("SOUQSOUND STUDIO", 14, 8, 160, 14, juce::Justification::centredLeft);
    g.setColour(kPanel);
    g.fillRect(0, kTopBar, kHeaderWidth, getHeight() - kTopBar - kRackHeight - kKeyboardHeight);
}

void MainComponent::resized() {
    auto r = getLocalBounds();
    auto top = r.removeFromTop(kTopBar).reduced(10, 10);
    auto left = top.removeFromLeft(220);
    songName_.setBounds(left.withTrimmedTop(12));
    auto transport = top.removeFromLeft(560);
    home_.setBounds(transport.removeFromLeft(40).reduced(2));
    play_.setBounds(transport.removeFromLeft(90).reduced(2));
    record_.setBounds(transport.removeFromLeft(110).reduced(2));
    time_.setBounds(transport.removeFromLeft(150).reduced(4, 2));
    metronome_.setBounds(transport.removeFromLeft(56).reduced(2));
    tempo_.setBounds(transport.removeFromLeft(110).reduced(2));
    for (auto* b : {&publish_, &export_, &audio_, &save_, &open_, &newSong_}) {
        b->setBounds(top.removeFromRight(b == &export_ ? 110 : (b == &newSong_ ? 86 : 74)).reduced(2));
    }
    status_.setBounds(top.reduced(6, 0));

    if (keyboard_ != nullptr) keyboard_->setBounds(r.removeFromBottom(kKeyboardHeight));
    else r.removeFromBottom(kKeyboardHeight);
    rack_.setBounds(r.removeFromBottom(kRackHeight));
    headerViewport_.setBounds(r.removeFromLeft(kHeaderWidth));
    viewport_.setBounds(r);
    layoutArrangement();
}

te::AudioTrack* MainComponent::selectedTrack() const {
    if (!studio.hasSong()) return nullptr;
    for (auto* t : studio.tracks())
        if (t->itemID == selectedTrackId_) return t;
    return nullptr;
}

void MainComponent::selectTrack(te::AudioTrack* t) {
    selectedTrackId_ = t != nullptr ? t->itemID : te::EditItemID();
    if (t != nullptr) studio.setMidiFocus(t);
    rack_.rebuild();
    for (auto* h : headers_) h->repaint();
    for (auto* l : lanes_) l->repaint();
}

void MainComponent::selectClip(te::Clip* c) {
    selectedClip_ = c;
    for (auto* l : lanes_) l->repaint();
    for (auto* l : lanes_)
        for (auto* child : l->getChildren()) child->repaint();
}

void MainComponent::setStatus(const juce::String& text) { status_.setText(text, juce::dontSendNotification); }

bool MainComponent::keyPressed(const juce::KeyPress& key) {
    if (!studio.hasSong()) return false;
    if (key == juce::KeyPress::spaceKey) {
        studio.togglePlay();
        return true;
    }
    if (key == juce::KeyPress::homeKey) {
        studio.edit().getTransport().setPosition(te::TimePosition());
        return true;
    }
    if ((key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey) && selectedClip_ != nullptr) {
        auto c = selectedClip_;
        selectClip(nullptr);
        c->removeFromParent();
        return true;
    }
    if (key.getModifiers().isCommandDown() && key.getKeyCode() == 'S') {
        save_.triggerClick();
        return true;
    }
    if (key.getModifiers().isCommandDown() && key.getKeyCode() == 'Z') {
        if (key.getModifiers().isShiftDown()) studio.edit().getUndoManager().redo();
        else studio.edit().getUndoManager().undo();
        return true;
    }
    return false;
}

void MainComponent::updateTransportButtons() {
    auto& transport = studio.edit().getTransport();
    play_.setButtonText(transport.isPlaying() ? "Stop" : "Lecture");
    record_.setToggleState(transport.isRecording(), juce::dontSendNotification);
    record_.setButtonText(transport.isRecording() ? souqui::tr("Arrêter") : "Enregistrer");
}

void MainComponent::timerCallback() {
    if (!studio.hasSong()) return;
    updateTransportButtons();
    time_.setText(timeText(studio.edit(), studio.edit().getTransport().getPosition()), juce::dontSendNotification);
    arrangement_.repaint();

    // headers follow the lanes' vertical scroll
    if (headerViewport_.getViewPositionY() != viewport_.getViewPositionY()) {
        headerViewport_.setViewPosition(0, viewport_.getViewPositionY());
        layoutArrangement();
    }
    // follow the playhead while playing
    auto& transport = studio.edit().getTransport();
    if (transport.isPlaying()) {
        const int x = juce::roundToInt(scale.xFor(transport.getPosition().inSeconds()));
        if (x > viewport_.getViewPositionX() + viewport_.getViewWidth() - 40 || x < viewport_.getViewPositionX())
            viewport_.setViewPosition(juce::jmax(0, x - 60), viewport_.getViewPositionY());
        if (x > arrangement_.getWidth() - 200) layoutArrangement();
    }
    if (repaintSoon_) {
        repaintSoon_ = false;
        for (auto* l : lanes_) l->resized();
        for (auto* h : headers_) h->repaint();
    }

    // the on-screen keyboard appears once its MIDI device exists
    if (keyboard_ == nullptr)
        for (auto& dev : studio.engine().getDeviceManager().getMidiInDevices())
            if (dev != nullptr && dev->getName() == kKeyboardDevice) {
                keyboard_ = std::make_unique<juce::MidiKeyboardComponent>(dev->keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard);
                keyboard_->setLowestVisibleKey(36);
                keyboard_->setKeyWidth(20.0f);
                keyboard_->setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, studioTheme().accent);
                keyboard_->setWantsKeyboardFocus(false);
                addAndMakeVisible(*keyboard_);
                resized();
                break;
            }
}

// ------------------------------------------------------------------ actions
void MainComponent::newSong() {
    studio.save();
    auto* w = new juce::AlertWindow("Nouvelle chanson", "Nom de la chanson :", juce::MessageBoxIconType::NoIcon);
    w->addTextEditor("name", "Nouvelle chanson");
    w->addButton(souqui::tr("Créer"), 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Annuler", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    w->enterModalState(true, juce::ModalCallbackFunction::create([this, w](int result) {
        if (result == 1) {
            studio.newSong(newSongFile(w->getTextEditorContents("name")));
            setStatus(souqui::tr("Chanson créée dans ") + studio.songFile().getParentDirectory().getFullPathName());
        }
    }), true);
}

void MainComponent::openSong() {
    studio.save();
    chooser_ = std::make_unique<juce::FileChooser>("Ouvrir une chanson", songsFolder(), juce::String("*") + kSongExtension);
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& fc) {
        const auto f = fc.getResult();
        if (f == juce::File()) return;
        juce::String error;
        if (!studio.openSong(f, error)) setStatus(error);
        else setStatus("Ouvert : " + f.getFileName());
    });
}

void MainComponent::saveSongAs() {
    chooser_ = std::make_unique<juce::FileChooser>("Enregistrer sous", studio.songFile(), juce::String("*") + kSongExtension);
    chooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this](const juce::FileChooser& fc) {
        const auto f = fc.getResult();
        if (f != juce::File()) setStatus(studio.saveAs(f.withFileExtension(kSongExtension)) ? souqui::tr("Enregistré") : souqui::tr("L'enregistrement a échoué"));
    });
}

void MainComponent::exportSong() {
    if (exporting_) return;
    const auto suggested = studio.songFile().getParentDirectory().getChildFile(studio.songName() + ".wav");
    chooser_ = std::make_unique<juce::FileChooser>("Exporter en WAV (24 bits, 48 kHz)", suggested, "*.wav");
    chooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this](const juce::FileChooser& fc) {
        auto f = fc.getResult();
        if (f == juce::File()) return;
        f = f.withFileExtension(".wav");
        exporting_ = true;
        setStatus("Export en cours...");
        juce::String error;
        const bool ok = studio.exportWav(f, error);
        exporting_ = false;
        if (ok) {
            setStatus(souqui::tr("Exporté : ") + f.getFullPathName());
            f.revealToUser();
        } else {
            setStatus(error);
        }
    });
}

void MainComponent::showAudioSettings() {
    juce::DialogWindow::LaunchOptions o;
    o.dialogTitle = souqui::tr("Réglages audio");
    o.dialogBackgroundColour = kPanelDark;
    auto* selector = new juce::AudioDeviceSelectorComponent(studio.engine().getDeviceManager().deviceManager, 0, 2, 1, 2, true, false, true, false);
    selector->setSize(520, 440);
    o.content.setOwned(selector);
    o.resizable = false;
    o.launchAsync();
}

void MainComponent::showAddTrackMenu() {
    juce::PopupMenu m;
    m.addItem("Piste audio (voix, guitare, micro)", [this] {
        if (auto* t = studio.addAudioTrack()) selectTrack(t);
    });
    m.addSeparator();
    m.addSectionHeader("Instruments SouqSound");
    for (auto& info : souqPlugins())
        if (info.instrument)
            m.addItem(juce::String(info.name).replace("SouqSound ", "") + "  -  " + souqui::tr(info.role), [this, id = juce::String(info.id)] {
                if (auto* t = studio.addSouqInstrumentTrack(id)) selectTrack(t);
            });
    juce::PopupMenu others;
    for (auto& d : studio.engine().getPluginManager().knownPluginList.getTypes())
        if (!isSouqDescription(d) && d.isInstrument)
            others.addItem(d.name + "  (" + d.manufacturerName + ")", [this, d] {
                if (auto* t = studio.addInstrumentTrack(d)) selectTrack(t);
            });
    m.addSubMenu("Autres instruments", others, others.getNumItems() > 0);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(addTrack_));
}

}  // namespace souqstudio
