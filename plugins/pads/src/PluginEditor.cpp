#include "PluginEditor.h"

using namespace souqui;

namespace {
const Theme& T = kPadsTheme;
const juce::Rectangle<int> kModels{24, 80, 290, 250}, kMood{330, 80, 250, 250}, kMaqam{596, 80, 340, 250}, kKnobs{24, 346, 912, 128};
const char* kModelNames[] = {"Voix", "Cordes", "Verre", "Souffle", "Nuit"};
const char* kModelHints[] = {"Un chœur lointain sur une voyelle ouverte.", "Un ensemble de cordes, large et soyeux.",
                             "Des harmoniques cristallines qui battent lentement.", "Le souffle d'un ney autour d'une note claire.",
                             "Un drone sombre avec une octave grave."};
const char* kNotes[] = {"Do", "Do#", "Ré", "Mib", "Mi", "Fa", "Fa#", "Sol", "Lab", "La", "Sib", "Si"};
}

PadsEditor::PadsEditor(PadsProcessor& p) : AudioProcessorEditor(&p), proc_(p) {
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
    const char* labels[] = {"Mouvement", "Densité", "Taille", "Dispersion", "Shimmer", "Réverb", "Attaque", "Relâche", "Volume"};
    const char* ids[] = {"motion", "density", "size", "spray", "shimmer", "reverb", "attack", "release", "volume"};
    for (size_t i = 0; i < knobs_.size(); ++i) knobs_[i].setup(*this, p.params, labels[i], ids[i]);
    mood_.setup(*this, p.params, "Humeur", "mood");
    mood_.label.setFont(juce::FontOptions(13.0f, juce::Font::bold).withKerningFactor(0.12f));
    mood_.label.setColour(juce::Label::textColourId, kText);
    keys_.cents = [this](int note) {
        const auto kp = proc_.currentParams();
        return souq::maqamCents(kp.maqam, kp.tonic, note);
    };
    addAndMakeVisible(keys_);
    addChildComponent(gate_);
    setSize(960, 620);
    startTimerHz(15);
}

PadsEditor::~PadsEditor() {
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::String PadsEditor::scaleText() const {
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

void PadsEditor::timerCallback() {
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

void PadsEditor::paint(juce::Graphics& g) {
    paintBackdrop(g, getLocalBounds(), T);
    drawHeader(g, tr("Textures et nappes"), "SouqSound Pads", T);

    fillPanel(g, kModels);
    g.setColour(kMuted);
    g.setFont(juce::FontOptions(11.0f, juce::Font::bold).withKerningFactor(0.12f));
    g.drawText(tr("TEXTURE"), kModels.reduced(18, 14).removeFromTop(16), juce::Justification::left);
    if (shownModel_ >= 0 && shownModel_ < 5) {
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
    g.setFont(juce::FontOptions(17.0f, juce::Font::bold));
    g.drawFittedText(shownScale_, r.removeFromTop(56), juce::Justification::centredLeft, 2);
    g.setColour(kFaint);
    g.setFont(juce::FontOptions(12.5f));
    g.drawFittedText(tr("Les touches marquées sonnent un quart de ton plus bas (-50 cents). "
                        "Tiens les accords : la texture évolue tant que les touches sont enfoncées."),
                     r.removeFromTop(64), juce::Justification::topLeft, 3);

    fillPanel(g, kMood);
    g.setColour(kFaint);
    g.setFont(juce::FontOptions(11.0f, juce::Font::bold).withKerningFactor(0.1f));
    auto mb = kMood.reduced(22, 16).removeFromBottom(16);
    g.drawText(tr("SOMBRE"), mb, juce::Justification::left);
    g.drawText(tr("LUMINEUX"), mb, juce::Justification::right);
    fillPanel(g, kKnobs);
}

void PadsEditor::resized() {
    gate_.setBounds(getLocalBounds());
    gate_.toFront(false);
    presets_.setBounds(560, 24, 376, 36);
    auto m = kModels.reduced(18, 14);
    m.removeFromTop(24);
    for (auto& b : models_) {
        b.setBounds(m.removeFromTop(28));
        m.removeFromTop(5);
    }
    mood_.place(kMood.reduced(20, 14).withTrimmedBottom(14));
    auto q = kMaqam.reduced(20, 14);
    q.removeFromTop(22);
    auto row = q.removeFromTop(36);
    maqam_.setBounds(row.removeFromLeft(180));
    row.removeFromLeft(10);
    tonic_.setBounds(row.removeFromLeft(120));
    auto k = kKnobs.reduced(10, 8);
    const int w = k.getWidth() / static_cast<int>(knobs_.size());
    for (auto& kn : knobs_) kn.place(k.removeFromLeft(w));
    keys_.setBounds(24, 488, 912, 112);
}
