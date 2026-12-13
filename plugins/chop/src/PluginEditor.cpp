#include "PluginEditor.h"

using namespace souqui;

namespace {
const Theme& T = kChopTheme;
const juce::Rectangle<int> kWave{24, 80, 912, 236}, kSlice{24, 330, 440, 150}, kGlobal{476, 330, 460, 150};
}

// --- waveform ---------------------------------------------------------------------

void WaveView::refresh() {
    peaks_ = proc_.peaks(juce::jmax(1, getWidth()));
    slices_ = proc_.slices();
    frames_ = proc_.sampleFrames();
    repaint();
}

int WaveView::xOf(int sample) const { return frames_ > 0 ? static_cast<int>(static_cast<juce::int64>(sample) * getWidth() / frames_) : 0; }

int WaveView::sampleOf(int x) const { return frames_ > 0 ? static_cast<int>(static_cast<juce::int64>(juce::jlimit(0, getWidth(), x)) * frames_ / juce::jmax(1, getWidth())) : 0; }

int WaveView::cutNear(int x) const {
    for (size_t i = 1; i < slices_.size(); ++i)
        if (std::abs(xOf(slices_[i].start) - x) <= 5) return static_cast<int>(i);
    return -1;
}

void WaveView::paint(juce::Graphics& g) {
    const auto b = getLocalBounds();
    g.setColour(juce::Colours::black.withAlpha(0.25f));
    g.fillRoundedRectangle(b.toFloat(), 10.0f);
    const float mid = b.getHeight() / 2.0f, h = b.getHeight() / 2.0f - 6.0f;
    for (size_t i = 0; i < slices_.size(); ++i) {
        const int x0 = xOf(slices_[i].start), x1 = xOf(slices_[i].end);
        if (static_cast<int>(i) == selected) {
            g.setColour(T.glow.withAlpha(0.22f));
            g.fillRect(x0, 0, x1 - x0, b.getHeight());
        }
    }
    for (int x = 0; x < static_cast<int>(peaks_.size() / 2); ++x) {
        bool sel = false;
        if (selected >= 0 && selected < static_cast<int>(slices_.size()))
            sel = x >= xOf(slices_[static_cast<size_t>(selected)].start) && x < xOf(slices_[static_cast<size_t>(selected)].end);
        g.setColour(sel ? T.accent : T.accent.withAlpha(0.55f));
        g.drawVerticalLine(x, mid - peaks_[static_cast<size_t>(2 * x + 1)] * h, mid - peaks_[static_cast<size_t>(2 * x)] * h + 1.0f);
    }
    for (size_t i = 0; i < slices_.size(); ++i) {
        const int x = xOf(slices_[i].start);
        g.setColour(kText.withAlpha(i == 0 ? 0.0f : 0.7f));
        g.drawVerticalLine(x, 0.0f, static_cast<float>(b.getHeight()));
        g.setColour(static_cast<int>(i) == selected ? kText : kMuted);
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText(juce::String(static_cast<int>(i) + 1), x + 4, 4, 24, 14, juce::Justification::left);
    }
    if (playhead >= 0) {
        g.setColour(kText);
        g.drawVerticalLine(xOf(playhead), 0.0f, static_cast<float>(b.getHeight()));
    }
}

void WaveView::mouseMove(const juce::MouseEvent& e) {
    setMouseCursor(cutNear(e.x) > 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::PointingHandCursor);
}

void WaveView::mouseDown(const juce::MouseEvent& e) {
    dragging_ = cutNear(e.x);
    if (dragging_ > 0) return;
    const int s = sampleOf(e.x);
    for (size_t i = 0; i < slices_.size(); ++i)
        if (s >= slices_[i].start && s < slices_[i].end && onSelect) onSelect(static_cast<int>(i));
}

void WaveView::mouseDrag(const juce::MouseEvent& e) {
    if (dragging_ <= 0) return;
    proc_.moveCut(dragging_, sampleOf(e.x));
    refresh();
}

// --- editor -----------------------------------------------------------------------

ChopEditor::ChopEditor(ChopProcessor& p) : AudioProcessorEditor(&p), proc_(p) {
    setLookAndFeel(&look_);
    addAndMakeVisible(wave_);
    wave_.onSelect = [this](int i) { select(i); };

    load_.setButtonText(tr("Charger un son"));
    load_.getProperties().set("primary", true);
    load_.onClick = [this] {
        chooser_ = std::make_unique<juce::FileChooser>(tr("Choisis un son"), juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
        chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& fc) {
            if (fc.getResult().existsAsFile()) load(fc.getResult());
        });
    };
    pads_.setButtonText("Pads");
    keys_.setButtonText(tr("Clavier"));
    pads_.onClick = [this] { proc_.params.getParameter("mode")->setValueNotifyingHost(0.0f); };
    keys_.onClick = [this] { proc_.params.getParameter("mode")->setValueNotifyingHost(1.0f); };
    formant_.setButtonText(tr("Formants gardés"));
    formant_.onClick = [this] { toggle("formant"); };
    gate_.setButtonText(tr("Tenu"));
    gate_.onClick = [this] { toggle("gate"); };
    for (auto* b : {&load_, &pads_, &keys_, &formant_, &gate_}) {
        b->getProperties().set("compact", true);
        addAndMakeVisible(b);
    }
    for (const auto& n : {tr("Attaques"), tr("4 parts"), tr("8 parts"), tr("16 parts")}) slicing_.addItem(n, slicing_.getNumItems() + 1);
    slicingA_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.params, "slicing", slicing_);
    sensitivity_.setSliderStyle(juce::Slider::LinearHorizontal);
    sensitivity_.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    sensitivity_.setColour(juce::Slider::trackColourId, T.accent);
    sensitivity_.setColour(juce::Slider::backgroundColourId, juce::Colours::white.withAlpha(0.1f));
    sensitivity_.setTooltip(tr("Sensibilité de la détection des attaques"));
    sensitivityA_ = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.params, "sensitivity", sensitivity_);
    for (const auto& n : p.params.getParameter("maqam")->getAllValueStrings()) maqam_.addItem(n, maqam_.getNumItems() + 1);
    for (const auto& n : p.params.getParameter("tonic")->getAllValueStrings()) tonic_.addItem(n, tonic_.getNumItems() + 1);
    keysSlice_.addItem(tr("Tout le son au clavier"), 1);
    for (int i = 1; i <= souq::ChopEngine::kMaxSlices; ++i) keysSlice_.addItem(tr("Tranche ") + juce::String(i) + tr(" au clavier"), i + 1);
    maqamA_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.params, "maqam", maqam_);
    tonicA_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.params, "tonic", tonic_);
    keysSliceA_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.params, "keysSlice", keysSlice_);
    for (auto* c : {&slicing_, &maqam_, &tonic_, &keysSlice_}) addAndMakeVisible(*c);
    addAndMakeVisible(sensitivity_);

    const char* sliceNames[] = {"Hauteur", "Étirement", "Filtre", "Niveau"};
    for (size_t i = 0; i < sliceKnobs_.size(); ++i) {
        auto& s = sliceKnobs_[i];
        s.setSliderStyle(juce::Slider::RotaryVerticalDrag);
        s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 74, 18);
        s.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.onValueChange = [this] { pushSlice(); };
        addAndMakeVisible(s);
        auto& l = sliceLabels_[i];
        l.setText(upper(tr(sliceNames[i])), juce::dontSendNotification);
        l.setJustificationType(juce::Justification::centred);
        l.setColour(juce::Label::textColourId, kMuted);
        l.setFont(juce::FontOptions(11.0f, juce::Font::bold).withKerningFactor(0.12f));
        addAndMakeVisible(l);
    }
    sliceKnobs_[0].setRange(-24.0, 24.0, 1.0);
    sliceKnobs_[0].setTextValueSuffix(" st");
    sliceKnobs_[1].setRange(0.5, 2.0, 0.01);
    sliceKnobs_[1].setSkewFactorFromMidPoint(1.0);
    sliceKnobs_[1].setTextValueSuffix(" x");
    sliceKnobs_[2].setRange(-100.0, 100.0, 1.0);
    sliceKnobs_[2].textFromValueFunction = [](double v) {
        if (std::abs(v) < 1.0) return tr("Ouvert");
        return (v < 0 ? tr("Grave ") : tr("Aigu ")) + juce::String(static_cast<int>(std::abs(v))) + "%";
    };
    sliceKnobs_[2].updateText();
    sliceKnobs_[3].setRange(-24.0, 12.0, 0.5);
    sliceKnobs_[3].setTextValueSuffix(" dB");
    reverse_.setButtonText(tr("Inverser"));
    reverse_.setClickingTogglesState(true);
    reverse_.onClick = [this] { pushSlice(); };
    addAndMakeVisible(reverse_);

    const char* labels[] = {"Attaque", "Relâche", "Réverb", "Volume"};
    const char* ids[] = {"attack", "release", "reverb", "volume"};
    for (size_t i = 0; i < knobs_.size(); ++i) knobs_[i].setup(*this, p.params, labels[i], ids[i]);

    keyboard_.cents = [this](int note) {
        const auto cp = proc_.currentParams();
        return cp.mode == souq::ChopMode::keys ? souq::maqamCents(cp.maqam, cp.tonic, note) : 0.0;
    };
    addAndMakeVisible(keyboard_);
    addChildComponent(gate);
    setSize(960, 620);
    select(0);
    startTimerHz(30);
}

ChopEditor::~ChopEditor() {
    stopTimer();
    setLookAndFeel(nullptr);
}

void ChopEditor::toggle(const char* id) {
    auto* prm = proc_.params.getParameter(id);
    prm->setValueNotifyingHost(prm->getValue() > 0.5f ? 0.0f : 1.0f);
}

void ChopEditor::load(const juce::File& f) {
    juce::String error;
    message_ = proc_.loadFile(f, error) ? juce::String() : error;
    select(0);
    repaint();
}

void ChopEditor::filesDropped(const juce::StringArray& files, int, int) {
    if (!files.isEmpty()) load(juce::File(files[0]));
}

void ChopEditor::select(int slice) {
    const auto all = proc_.slices();
    if (all.empty()) return;
    selected_ = juce::jlimit(0, static_cast<int>(all.size()) - 1, slice);
    const auto& s = all[static_cast<size_t>(selected_)];
    sliceKnobs_[0].setValue(s.semitones, juce::dontSendNotification);
    sliceKnobs_[1].setValue(s.stretch, juce::dontSendNotification);
    sliceKnobs_[2].setValue(s.filter * 100.0, juce::dontSendNotification);
    sliceKnobs_[3].setValue(s.gainDb, juce::dontSendNotification);
    reverse_.setToggleState(s.reverse, juce::dontSendNotification);
    wave_.selected = selected_;
    wave_.repaint();
    repaint(kSlice);
}

void ChopEditor::pushSlice() {
    souq::ChopSlice s;
    s.semitones = sliceKnobs_[0].getValue();
    s.stretch = sliceKnobs_[1].getValue();
    s.filter = sliceKnobs_[2].getValue() / 100.0;
    s.gainDb = sliceKnobs_[3].getValue();
    s.reverse = reverse_.getToggleState();
    proc_.setSlice(selected_, s);
}

void ChopEditor::timerCallback() {
    if (proc_.version.load() != shownVersion_) {
        shownVersion_ = proc_.version.load();
        wave_.refresh();
        if (selected_ >= static_cast<int>(proc_.slices().size())) select(0);
        repaint(kWave);
    }
    const int ph = proc_.playhead.load();
    if (ph != wave_.playhead) {
        wave_.playhead = ph;
        wave_.repaint();
    }
    const auto cp = proc_.currentParams();
    pads_.setToggleState(cp.mode == souq::ChopMode::pads, juce::dontSendNotification);
    keys_.setToggleState(cp.mode == souq::ChopMode::keys, juce::dontSendNotification);
    formant_.setToggleState(cp.formant, juce::dontSendNotification);
    gate_.setToggleState(cp.gate, juce::dontSendNotification);
    sensitivity_.setEnabled(static_cast<int>(proc_.params.getRawParameterValue("slicing")->load()) == 0);
    sliceKnobs_[1].setEnabled(cp.formant);  // stretch needs the formant-keeping playback
    sliceKnobs_[1].setAlpha(cp.formant ? 1.0f : 0.4f);
    keysSlice_.setEnabled(cp.mode == souq::ChopMode::keys);
    keyboard_.setLowestVisibleKey(cp.mode == souq::ChopMode::pads ? 36 : 48);
}

void ChopEditor::paint(juce::Graphics& g) {
    paintBackdrop(g, getLocalBounds(), T);
    drawHeader(g, tr("Échantillonneur"), "SouqSound Chop", T);
    g.setColour(kMuted);
    g.setFont(juce::FontOptions(13.0f));
    g.drawText(message_.isNotEmpty() ? message_ : proc_.sampleName() + tr("   ·   glisse un fichier ici"), 560, 30, 376, 24,
               juce::Justification::centredRight);
    auto title = [&](juce::Rectangle<int> panel, const juce::String& text) {
        g.setColour(kMuted);
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold).withKerningFactor(0.12f));
        g.drawText(text, panel.reduced(18, 14).removeFromTop(16), juce::Justification::left);
    };
    fillPanel(g, kWave);
    fillPanel(g, kSlice);
    title(kSlice, tr("TRANCHE ") + juce::String(selected_ + 1) + tr("  ·  PAD ") +
                      juce::MidiMessage::getMidiNoteName(36 + selected_, true, true, 3));
    fillPanel(g, kGlobal);
    title(kGlobal, tr("JEU"));
}

void ChopEditor::resized() {
    gate.setBounds(getLocalBounds());
    gate.toFront(false);
    auto w = kWave.reduced(18, 14);
    auto row = w.removeFromTop(30);
    load_.setBounds(row.removeFromLeft(140));
    row.removeFromLeft(14);
    pads_.setBounds(row.removeFromLeft(72));
    row.removeFromLeft(6);
    keys_.setBounds(row.removeFromLeft(84));
    row.removeFromLeft(14);
    slicing_.setBounds(row.removeFromLeft(130));
    row.removeFromLeft(8);
    sensitivity_.setBounds(row.removeFromLeft(110));
    row.removeFromLeft(14);
    gate_.setBounds(row.removeFromRight(70));
    row.removeFromRight(6);
    formant_.setBounds(row.removeFromRight(150));
    w.removeFromTop(10);
    wave_.setBounds(w);

    auto s = kSlice.reduced(14, 12);
    s.removeFromTop(22);
    reverse_.setBounds(s.removeFromRight(92).withSizeKeepingCentre(88, 32));
    const int kw = s.getWidth() / 4;
    for (size_t i = 0; i < sliceKnobs_.size(); ++i) {
        auto cell = s.removeFromLeft(kw);
        sliceLabels_[i].setBounds(cell.removeFromTop(18));
        cell.removeFromBottom(4);
        sliceKnobs_[i].setBounds(cell);
    }
    auto gl = kGlobal.reduced(14, 12);
    gl.removeFromTop(22);
    auto col = gl.removeFromLeft(176);
    maqam_.setBounds(col.removeFromTop(30));
    col.removeFromTop(6);
    tonic_.setBounds(col.removeFromTop(30).withWidth(90));
    col.removeFromTop(6);
    keysSlice_.setBounds(col.removeFromTop(30));
    gl.removeFromLeft(8);
    const int gw = gl.getWidth() / 4;
    for (auto& k : knobs_) k.place(gl.removeFromLeft(gw));
    keyboard_.setBounds(24, 494, 912, 106);
}
