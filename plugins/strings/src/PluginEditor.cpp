#include "PluginEditor.h"

using namespace souqui;

namespace {
const Theme& T = kStringsTheme;
const juce::Rectangle<int> kModels{24, 80, 290, 250}, kMaqam{330, 80, 606, 250}, kKnobs{24, 346, 912, 128};
const char* kModelNames[] = {"Oud", "Qanun", "Saz", "Guitare"};
const char* kModelHints[] = {"Luth sans frettes, cordes doublées, caisse ronde et chaude.",
                             "Cithare pincée, cordes triplées, brillante et longue.",
                             "Luth à long manche, métallique, avec sa corde à l'octave.",
                             "Guitare nylon, pour le raï et les lignes flamencas."};
const char* kNotes[] = {"Do", "Do#", "Ré", "Mib", "Mi", "Fa", "Fa#", "Sol", "Lab", "La", "Sib", "Si"};
}

StringsEditor::StringsEditor(StringsProcessor& p) : AudioProcessorEditor(&p), proc_(p) {
    setLookAndFeel(&look_);
    addAndMakeVisible(presets_);
    for (size_t i = 0; i < models_.size(); ++i) {
        auto& b = models_[i];
        b.setButtonText(tr(kModelNames[i]));
        b.onClick = [this, i] {
            auto* prm = proc_.params.getParameter("model");
            prm->setValueNotifyingHost(prm->convertTo0to1(static_cast<float>(i)));
        };
        addAndMakeVisible(b);
    }
    for (const auto& n : p.params.getParameter("maqam")->getAllValueStrings()) maqam_.addItem(n, maqam_.getNumItems() + 1);
    for (const auto& n : p.params.getParameter("tonic")->getAllValueStrings()) tonic_.addItem(n, tonic_.getNumItems() + 1);
    addAndMakeVisible(maqam_);
    addAndMakeVisible(tonic_);
    maqamA_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.params, "maqam", maqam_);
    tonicA_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.params, "tonic", tonic_);
    const char* labels[] = {"Brillance", "Caisse", "Sustain", "Trémolo", "Vibrato", "Largeur", "Chaleur", "Réverb", "Volume"};
    const char* ids[] = {"tone", "body", "decay", "tremolo", "vibrato", "width", "drive", "reverb", "volume"};
    for (size_t i = 0; i < knobs_.size(); ++i) knobs_[i].setup(*this, p.params, labels[i], ids[i]);
    keys_.cents = [this](int note) {
        const auto kp = proc_.currentParams();
        return souq::maqamCents(kp.maqam, kp.tonic, note);
    };
    addAndMakeVisible(keys_);
    addChildComponent(gate_);
    setSize(960, 620);
    startTimerHz(15);
}

StringsEditor::~StringsEditor() {
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::String StringsEditor::scaleText() const {
    const auto kp = proc_.currentParams();
    const auto& info = souq::maqamInfo(kp.maqam);
    juce::StringArray out;
    for (int d = 0; d < 12; ++d) {
        if (!info.inScale[static_cast<size_t>(d)]) continue;
        const int pc = (kp.tonic + d) % 12;
        auto s = tr(kNotes[pc]);
        if (info.cents[static_cast<size_t>(d)] < -1.0) s << tr(" (-¼)");
        out.add(s);
    }
    return out.joinIntoString("  ·  ");
}

void StringsEditor::timerCallback() {
    const int model = static_cast<int>(proc_.params.getRawParameterValue("model")->load());
    if (model != shownModel_) {
        shownModel_ = model;
        for (size_t i = 0; i < models_.size(); ++i) models_[i].setToggleState(static_cast<int>(i) == model, juce::dontSendNotification);
        repaint();
    }
    if (proc_.getCurrentProgram() != shownProgram_) {
        shownProgram_ = proc_.getCurrentProgram();
        presets_.refresh();
    }
    const auto sc = scaleText();
    if (sc != shownScale_) {
        shownScale_ = sc;
        keys_.repaint();
        repaint(kMaqam);
    }
}

void StringsEditor::paint(juce::Graphics& g) {
    paintBackdrop(g, getLocalBounds(), T);
    drawHeader(g, tr("Cordes orientales"), "SouqSound Strings", T);

    fillPanel(g, kModels);
    g.setColour(kMuted);
    g.setFont(juce::FontOptions(11.0f, juce::Font::bold).withKerningFactor(0.12f));
    g.drawText(tr("INSTRUMENT"), kModels.reduced(18, 14).removeFromTop(16), juce::Justification::left);
    if (shownModel_ >= 0 && shownModel_ < 4) {
        g.setColour(kFaint);
        g.setFont(juce::FontOptions(12.0f));
        g.drawFittedText(tr(kModelHints[shownModel_]), kModels.reduced(18, 12).removeFromBottom(34), juce::Justification::topLeft, 2);
    }

    fillPanel(g, kMaqam);
    auto r = kMaqam.reduced(20, 14);
    g.setColour(kMuted);
    g.setFont(juce::FontOptions(11.0f, juce::Font::bold).withKerningFactor(0.12f));
    g.drawText(tr("MAQAM ET TONIQUE"), r.removeFromTop(16), juce::Justification::left);
    r.removeFromTop(52);
    g.setColour(T.accent);
    g.setFont(juce::FontOptions(20.0f, juce::Font::bold));
    g.drawFittedText(shownScale_, r.removeFromTop(56), juce::Justification::centredLeft, 2);
    g.setColour(kFaint);
    g.setFont(juce::FontOptions(12.5f));
    g.drawFittedText(tr("Les touches marquées sonnent un quart de ton plus bas (-50 cents), comme sur le manche d'un oud. "
                        "Garde une touche enfoncée avec le Trémolo pour la faire vibrer à la risha. Pitch bend et molette marchent aussi."),
                     r.removeFromTop(64), juce::Justification::topLeft, 3);

    fillPanel(g, kKnobs);
}

void StringsEditor::resized() {
    gate_.setBounds(getLocalBounds());
    gate_.toFront(false);
    presets_.setBounds(560, 24, 376, 36);
    auto m = kModels.reduced(18, 14);
    m.removeFromTop(24);
    for (auto& b : models_) {
        b.setBounds(m.removeFromTop(32));
        m.removeFromTop(6);
    }
    auto q = kMaqam.reduced(20, 14);
    q.removeFromTop(22);
    auto row = q.removeFromTop(36);
    maqam_.setBounds(row.removeFromLeft(220));
    row.removeFromLeft(10);
    tonic_.setBounds(row.removeFromLeft(120));
    auto k = kKnobs.reduced(10, 8);
    const int w = k.getWidth() / static_cast<int>(knobs_.size());
    for (auto& kn : knobs_) kn.place(k.removeFromLeft(w));
    keys_.setBounds(24, 488, 912, 112);
}
