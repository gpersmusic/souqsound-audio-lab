#include "PluginEditor.h"

using namespace souqui;

namespace {
const Theme& T = kSynthTheme;
const juce::Rectangle<int> kMacros{24, 80, 600, 172}, kPlay{640, 80, 296, 172}, kSound{24, 264, 912, 216};
}

SynthEditor::SynthEditor(SynthProcessor& p) : AudioProcessorEditor(&p), proc_(p) {
    setLookAndFeel(&look_);
    addAndMakeVisible(presets_);
    const char* macroNames[] = {"Couleur", "Mouvement", "Espace", "Énergie"};
    const char* macroIds[] = {"colour", "motion", "space", "energy"};
    for (size_t i = 0; i < macros_.size(); ++i) {
        macros_[i].setup(*this, p.params, macroNames[i], macroIds[i]);
        macros_[i].label.setFont(juce::FontOptions(13.0f, juce::Font::bold).withKerningFactor(0.12f));
        macros_[i].label.setColour(juce::Label::textColourId, kText);
    }
    const char* names[] = {"Forme 1", "Forme 2", "Accord 2", "Niveau 2", "Désaccord", "Unisson", "Sub",
                           "Coupure", "Résonance", "Env. filtre", "Attaque", "Déclin", "Maintien", "Relâche"};
    const char* ids[] = {"shape1", "shape2", "semis2", "mix2", "detune", "unison", "sub",
                         "cutoff", "resonance", "filterEnv", "attack", "decay", "sustain", "release"};
    for (size_t i = 0; i < knobs_.size(); ++i) knobs_[i].setup(*this, p.params, names[i], ids[i]);
    for (size_t i : {size_t(0), size_t(1)}) {
        knobs_[i].slider.textFromValueFunction = [](double v) {
            const char* w[] = {"Sinus", "Triangle", "Scie", "Carré"};
            const int k = juce::roundToInt(v);
            return std::abs(v - k) < 0.05 ? tr(w[k]) : juce::String(v, 2);
        };
        knobs_[i].slider.updateText();
    }
    playKnobs_[0].setup(*this, p.params, "Glisse", "glide");
    playKnobs_[1].setup(*this, p.params, "Volume", "volume");
    for (const auto& n : p.params.getParameter("maqam")->getAllValueStrings()) maqam_.addItem(n, maqam_.getNumItems() + 1);
    for (const auto& n : p.params.getParameter("tonic")->getAllValueStrings()) tonic_.addItem(n, tonic_.getNumItems() + 1);
    maqamA_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.params, "maqam", maqam_);
    tonicA_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.params, "tonic", tonic_);
    addAndMakeVisible(maqam_);
    addAndMakeVisible(tonic_);
    poly_.setButtonText("Poly");
    mono_.setButtonText("Mono");
    poly_.onClick = [this] { proc_.params.getParameter("mono")->setValueNotifyingHost(0.0f); };
    mono_.onClick = [this] { proc_.params.getParameter("mono")->setValueNotifyingHost(1.0f); };
    for (auto* b : {&poly_, &mono_}) {
        b->getProperties().set("compact", true);
        addAndMakeVisible(b);
    }
    keys_.cents = [this](int note) {
        const auto sp = proc_.currentParams();
        return souq::maqamCents(sp.maqam, sp.tonic, note);
    };
    addAndMakeVisible(keys_);
    addChildComponent(gate_);
    setSize(960, 620);
    startTimerHz(15);
}

SynthEditor::~SynthEditor() {
    stopTimer();
    setLookAndFeel(nullptr);
}

void SynthEditor::timerCallback() {
    const bool mono = proc_.params.getRawParameterValue("mono")->load() > 0.5f;
    poly_.setToggleState(!mono, juce::dontSendNotification);
    mono_.setToggleState(mono, juce::dontSendNotification);
    if (proc_.getCurrentProgram() != shownProgram_) {
        shownProgram_ = proc_.getCurrentProgram();
        presets_.refresh();
        shownStyle_ = juce::String::fromUTF8(souq::kSynthPresets[static_cast<size_t>(shownProgram_)].style);
        repaint();
    }
    keys_.repaint();
}

void SynthEditor::paint(juce::Graphics& g) {
    paintBackdrop(g, getLocalBounds(), T);
    drawHeader(g, tr("Synthé moderne"), "SouqSound Synth", T);
    g.setColour(T.accent);
    g.setFont(juce::FontOptions(12.0f, juce::Font::bold).withKerningFactor(0.1f));
    g.drawText(upper(shownStyle_), 360, 30, 190, 24, juce::Justification::centredRight);
    auto title = [&](juce::Rectangle<int> r, const juce::String& text) {
        g.setColour(kMuted);
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold).withKerningFactor(0.12f));
        g.drawText(text, r, juce::Justification::left);
    };
    fillPanel(g, kMacros);
    title(kMacros.reduced(18, 14).removeFromTop(16), tr("MACROS"));
    fillPanel(g, kPlay);
    title(kPlay.reduced(18, 14).removeFromTop(16), tr("JEU ET MAQAM"));
    fillPanel(g, kSound);
    g.setColour(kLine);
    g.drawHorizontalLine(kSound.getCentreY(), static_cast<float>(kSound.getX() + 18), static_cast<float>(kSound.getRight() - 18));
}

void SynthEditor::resized() {
    gate_.setBounds(getLocalBounds());
    gate_.toFront(false);
    presets_.setBounds(560, 24, 376, 36);
    auto m = kMacros.reduced(14, 12);
    m.removeFromTop(20);
    const int mw = m.getWidth() / 4;
    for (auto& k : macros_) k.place(m.removeFromLeft(mw));
    auto p = kPlay.reduced(16, 12);
    p.removeFromTop(22);
    auto row = p.removeFromTop(30);
    maqam_.setBounds(row.removeFromLeft(150));
    row.removeFromLeft(8);
    tonic_.setBounds(row);
    p.removeFromTop(8);
    auto knobsRow = p;
    auto buttons = knobsRow.removeFromLeft(84);
    poly_.setBounds(buttons.removeFromTop(buttons.getHeight() / 2).withSizeKeepingCentre(76, 30));
    mono_.setBounds(buttons.withSizeKeepingCentre(76, 30));
    const int pw = knobsRow.getWidth() / 2;
    for (auto& k : playKnobs_) k.place(knobsRow.removeFromLeft(pw));
    auto s = kSound.reduced(10, 8);
    auto top = s.removeFromTop(s.getHeight() / 2);
    s.removeFromTop(6);
    const int kw = top.getWidth() / 7;
    for (size_t i = 0; i < 7; ++i) knobs_[i].place(top.removeFromLeft(kw));
    for (size_t i = 7; i < 14; ++i) knobs_[i].place(s.removeFromLeft(kw));
    keys_.setBounds(24, 492, 912, 108);
}
