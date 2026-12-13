#include "PluginEditor.h"

using namespace souqui;

namespace {
const juce::Colour kAccent = kRoomTheme.accent, kRight{0xffffb36b};
}

RoomEditor::RoomEditor(RoomProcessor& p) : AudioProcessorEditor(&p), proc_(p) {
    setLookAndFeel(&look_);
    fetch_.setButtonText(tr("Charger ma calibration"));
    fetch_.getProperties().set("primary", true);
    fetch_.onClick = [this] { fetchFromAccount(); };
    addAndMakeVisible(fetch_);
    load_.setButtonText(tr("Fichier…"));
    load_.onClick = [this] { openFile(); };
    clear_.setButtonText(tr("Retirer"));
    clear_.onClick = [this] { proc_.clearProfile(); };
    addAndMakeVisible(load_);
    addAndMakeVisible(clear_);
    bypass_.setButtonText(tr("Contourner"));
    offline_.setButtonText(tr("Couper pendant l'export"));
    addAndMakeVisible(bypass_);
    addAndMakeVisible(offline_);
    bypassA_ = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.params, "bypass", bypass_);
    offlineA_ = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.params, "offline", offline_);
    amount_.setup(*this, p.params, "Dosage", "amount");
    amount_.slider.onValueChange = [this] { repaint(curveArea()); };
    status_.setColour(juce::Label::textColourId, kMuted);
    status_.setFont(juce::FontOptions(13.0f));
    addAndMakeVisible(status_);
    addChildComponent(gate_);
    setSize(860, 520);
    timerCallback();
    startTimerHz(4);
}

RoomEditor::~RoomEditor() {
    stopTimer();
    setLookAndFeel(nullptr);
}

void RoomEditor::fetchFromAccount() {
    if (fetching_.exchange(true)) return;
    note_ = {};
    juce::Component::SafePointer<RoomEditor> self(this);
    juce::Thread::launch([self] {
        juce::String error;
        const auto r = souqlic::Manager::callForAccount("/v1/plugin-room/correction", error);
        juce::MessageManager::callAsync([self, r, error] {
            if (self == nullptr) return;
            self->fetching_ = false;
            if (r.isVoid() || r.isUndefined()) {
                self->note_ = error;
            } else if (!self->proc_.loadProfile(r.getProperty("text", {}).toString(), r.getProperty("name", {}).toString())) {
                self->note_ = tr("La calibration de ton compte n'est pas lisible. Refais la mesure dans le Lab.");
            }
            self->timerCallback();
        });
    });
}

void RoomEditor::openFile() {
    chooser_ = std::make_unique<juce::FileChooser>(tr("Correction exportée depuis le Lab (Equalizer APO)"), juce::File(), "*.txt");
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& fc) {
        const auto f = fc.getResult();
        if (!f.existsAsFile()) return;
        auto name = f.getFileNameWithoutExtension().replace("souqsoundlab - ", "").replace(" - Equalizer APO", "");
        if (!proc_.loadProfile(f.loadFileAsString(), name))
            status_.setText(tr("Ce fichier ne contient pas de correction lisible. Exporte-la depuis Calibration de la pièce dans le Lab."), juce::dontSendNotification);
        timerCallback();
    });
}

void RoomEditor::timerCallback() {
    const auto p = proc_.profile();
    const bool off = proc_.offlineBypassed.load();
    const bool changed = p.name != shown_.name || p.left.size() != shown_.left.size() || p.right.size() != shown_.right.size() || off != offlineShown_;
    shown_ = p;
    offlineShown_ = off;
    clear_.setEnabled(!p.empty());
    // first opening, signed in, nothing loaded yet: fetch the account's calibration without a click
    if (!autoFetched_ && p.empty() && proc_.licence.allowed()) {
        autoFetched_ = true;
        fetchFromAccount();
    }
    fetch_.setButtonText(fetching_ ? tr("Chargement…") : p.empty() ? tr("Charger ma calibration") : tr("Recharger ma calibration"));
    if (fetching_) status_.setText(tr("Je récupère la calibration de ta pièce sur ton compte…"), juce::dontSendNotification);
    else if (note_.isNotEmpty() && p.empty()) status_.setText(note_, juce::dontSendNotification);
    else if (off) status_.setText(tr("Export en cours : la correction est coupée pour ne pas marquer ton morceau."), juce::dontSendNotification);
    else if (p.empty()) status_.setText(tr("Clique sur « Charger ma calibration » : la mesure de ta pièce faite dans le Lab arrive ici directement."), juce::dontSendNotification);
    else status_.setText(tr("Correction active sur ton écoute. Elle ne s'applique qu'en écoute : coupée automatiquement pendant l'export."), juce::dontSendNotification);
    if (changed) repaint();
}

void RoomEditor::paint(juce::Graphics& g) {
    paintBackdrop(g, getLocalBounds(), kRoomTheme);
    drawHeader(g, tr("Correction de la pièce"), "SouqSound Room", kRoomTheme);
    // profile card
    auto card = juce::Rectangle<int>(20, 76, 820, 54);
    fillPanel(g, card);
    g.setColour(kMuted);
    g.setFont(juce::FontOptions(12.0f));
    g.drawText(tr("Correction chargée"), card.reduced(14, 8).removeFromTop(16), juce::Justification::left);
    g.setColour(shown_.empty() ? kFaint : kText);
    g.setFont(juce::FontOptions(17.0f, juce::Font::bold));
    const auto nm = shown_.empty() ? tr("Aucune") : juce::String::fromUTF8(shown_.name.c_str()) + "   ·   " + juce::String(static_cast<int>(shown_.left.size())) + tr(" filtres à gauche, ")
        + juce::String(static_cast<int>(shown_.right.size())) + tr(" à droite");
    g.drawText(nm, card.reduced(14, 8).withTrimmedTop(18), juce::Justification::left);

    // curves
    const auto area = curveArea();
    fillPanel(g, area);
    auto r = area.reduced(14);
    g.setColour(kText);
    g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    g.drawText(tr("Courbe de correction"), r.removeFromTop(22), juce::Justification::left);
    g.setFont(juce::FontOptions(11.0f));
    g.setColour(kAccent);
    g.drawText(tr("— gauche"), r.getRight() - 150, area.getY() + 14, 70, 22, juce::Justification::right);
    g.setColour(kRight);
    g.drawText(tr("— droite"), r.getRight() - 75, area.getY() + 14, 75, 22, juce::Justification::right);
    auto plot = r.withTrimmedBottom(16).toFloat();
    // 20 Hz .. 20 kHz on a log axis; the Lab's corrections live below 300 Hz
    auto xLog = [&](double f) { return plot.getX() + plot.getWidth() * static_cast<float>(std::log(f / 20.0) / std::log(1000.0)); };
    auto yOf = [&](double db) { return plot.getY() + plot.getHeight() * static_cast<float>(juce::jlimit(0.0, 1.0, (6.0 - db) / 24.0)); };
    for (double db : {0.0, -6.0, -12.0}) {
        g.setColour(db > -0.5 ? kMuted.withAlpha(0.5f) : kLine);
        g.drawHorizontalLine(juce::roundToInt(yOf(db)), plot.getX(), plot.getRight());
        g.setColour(kFaint);
        g.drawText(juce::String(juce::roundToInt(db)) + " dB", juce::Rectangle<float>(plot.getX() + 2, yOf(db) - 14, 50, 12), juce::Justification::left);
    }
    for (double f : {50.0, 100.0, 200.0, 500.0, 1000.0, 5000.0}) {
        const float x = xLog(f);
        g.setColour(kLine);
        g.drawVerticalLine(juce::roundToInt(x), plot.getY(), plot.getBottom());
        g.setColour(kFaint);
        g.drawText(f >= 1000 ? juce::String(juce::roundToInt(f / 1000)) + " kHz" : juce::String(juce::roundToInt(f)) + " Hz",
                   juce::Rectangle<float>(x - 30, plot.getBottom() + 2, 60, 14), juce::Justification::centred);
    }
    if (shown_.empty()) return;
    const double amount = proc_.params.getRawParameterValue("amount")->load() / 100.0;
    const double sr = proc_.sampleRate() > 0 ? proc_.sampleRate() : 48000.0;
    auto curve = [&](const std::vector<souq::RoomFilter>& fs, juce::Colour c) {
        if (fs.empty()) return;
        juce::Path path;
        for (int i = 0; i <= 300; ++i) {
            const double f = 20.0 * std::pow(1000.0, i / 300.0);
            const auto pt = juce::Point<float>(xLog(f), yOf(souq::roomResponseDb(fs, f, sr, amount)));
            if (i == 0) path.startNewSubPath(pt); else path.lineTo(pt);
        }
        g.setColour(c);
        g.strokePath(path, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    curve(shown_.left, kAccent);
    curve(shown_.right, kRight);
}

void RoomEditor::resized() {
    gate_.setBounds(getLocalBounds());
    gate_.toFront(false);
    auto top = juce::Rectangle<int>(20, 24, 820, 36);
    fetch_.setBounds(top.removeFromRight(230));
    top.removeFromRight(10);
    load_.setBounds(top.removeFromRight(100));
    top.removeFromRight(10);
    clear_.setBounds(top.removeFromRight(90));
    auto side = juce::Rectangle<int>(656, 140, 184, 300);
    amount_.place(side.removeFromTop(150).reduced(10, 0));
    side.removeFromTop(20);
    bypass_.setBounds(side.removeFromTop(30));
    side.removeFromTop(6);
    offline_.setBounds(side.removeFromTop(30));
    status_.setBounds(20, 452, 820, 50);
}
