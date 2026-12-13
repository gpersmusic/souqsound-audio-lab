#include "PluginEditor.h"

using namespace souqui;

namespace {
const Theme& T = kMasterTheme;
const juce::Rectangle<int> kDial{24, 78, 330, 300};
const juce::Rectangle<int> kMeters{370, 78, 506, 300};
}

MasterEditor::MasterEditor(MasterProcessor& p) : AudioProcessorEditor(&p), proc_(p) {
    setLookAndFeel(&look_);
    auto_.setButtonText(tr("AUTO"));
    auto_.setClickingTogglesState(true);
    resetMeters_.setButtonText(tr("Réécouter"));
    bypass_.setButtonText(tr("A/B à volume égal"));
    bypass_.setClickingTogglesState(true);
    for (const auto& name : p.params.getParameter("profile")->getAllValueStrings())
        profile_.addItem(name, profile_.getNumItems() + 1);
    addAndMakeVisible(profile_);
    profileA_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.params, "profile", profile_);
    profileL_.setText(tr("PROFIL"), juce::dontSendNotification);
    profileL_.setColour(juce::Label::textColourId, kMuted);
    profileL_.setFont(juce::FontOptions(11.0f, juce::Font::bold).withKerningFactor(0.12f));
    addAndMakeVisible(profileL_);

    knobs_[0].setup(*this, p.params, "Entrée", "input");
    knobs_[1].setup(*this, p.params, "Glue", "glue");
    knobs_[2].setup(*this, p.params, "Largeur", "width");
    knobs_[3].setup(*this, p.params, "Volume", "loudness");
    knobs_[4].setup(*this, p.params, "Plafond", "ceiling");

    intensity_.setup(*this, p.params, "Intensité", "intensity");
    intensity_.label.setFont(juce::FontOptions(12.0f, juce::Font::bold).withKerningFactor(0.12f));
    intensity_.label.setColour(juce::Label::textColourId, T.accent);
    intensity_.slider.setTextValueSuffix(" %");

    addAndMakeVisible(auto_);
    autoA_ = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.params, "auto", auto_);
    status_.setColour(juce::Label::textColourId, kMuted);
    status_.setFont(juce::FontOptions(13.0f));
    addAndMakeVisible(status_);

    addAndMakeVisible(bypass_);
    bypassA_ = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.params, "bypass", bypass_);
    addAndMakeVisible(resetMeters_);
    resetMeters_.onClick = [this] {
        proc_.restartAuto();
        proc_.resetRequested = true;
    };

    addChildComponent(gate_);
    gate_.onLevelChange = [this] { applyEdition(); };
    applyEdition();
    setSize(900, 600);
    startTimerHz(15);
}

// Master SE: the profiles and knobs outside the edition are greyed out
void MasterEditor::applyEdition() {
    const bool se = proc_.isSE();
    for (int i = 0; i < profile_.getNumItems(); ++i)
        profile_.setItemEnabled(i + 1, !se || MasterProcessor::seProfile(i));
    for (int k : {1, 2}) {
        knobs_[static_cast<size_t>(k)].slider.setEnabled(!se);
        knobs_[static_cast<size_t>(k)].slider.setAlpha(se ? 0.4f : 1.0f);
    }
    repaint();
}

// one line that says what Auto is doing, so there is nothing to learn
void MasterEditor::showAuto() {
    using S = MasterProcessor::AutoState;
    const auto st = proc_.autoState.load();
    const juce::String target = juce::String(proc_.targetLufs(), 1) + " LUFS";
    juce::String t;
    switch (st) {
        case S::off: t = tr("Auto désactivé : règle Entrée et Volume à la main, ou rallume AUTO."); break;
        case S::waiting: t = tr("AUTO prêt : lance la lecture, j'écoute ton morceau et je le règle tout seul (cible ") + target + ")."; break;
        case S::listening:
            t = tr("J'écoute et j'ajuste… ") + juce::String(juce::roundToInt(proc_.autoProgress * 100.0f)) + tr(" %. Cible ") + target + ".";
            break;
        case S::locked:
            t = tr("Calé sur la cible ") + target + tr(". Je continue d'écouter. Monte l'Intensité pour un son plus dense et plus brillant.");
            break;
    }
    if (status_.getText() != t) status_.setText(t, juce::dontSendNotification);
    auto_.getProperties().set("primary", auto_.getToggleState());
}

MasterEditor::~MasterEditor() {
    stopTimer();
    setLookAndFeel(nullptr);
}

void MasterEditor::timerCallback() {
    m_ = proc_.meters.momentary;
    s_ = proc_.meters.shortTerm;
    i_ = proc_.meters.integrated;
    tp_ = proc_.meters.truePeak;
    comp_ = proc_.meters.compGr;
    lim_ = proc_.meters.limiterGr;
    showAuto();
    repaint(kDial);
    repaint(kMeters);
}

void MasterEditor::paint(juce::Graphics& g) {
    paintBackdrop(g, getLocalBounds(), T);
    drawHeader(g, tr("Mastering"), proc_.isSE() ? "SouqSound Master SE" : "SouqSound Master", T);

    // the card's dial: the integrated loudness of the output against the profile's target
    fillPanel(g, kDial);
    const float target = static_cast<float>(proc_.targetLufs());
    const auto c = kDial.toFloat().getCentre().translated(0, 6);
    const float shown = std::isfinite(i_) ? i_ : (std::isfinite(s_) ? s_ : -INFINITY);
    const float v = std::isfinite(shown) ? (shown + 30.0f) / 30.0f : 0.0f;  // -30 .. 0 LUFS
    drawRing(g, c, 108.0f, v, T, 11.0f);
    // the target as a tick on the ring
    const float start = juce::MathConstants<float>::pi * 1.2f, end = juce::MathConstants<float>::pi * 2.8f;
    const float ta = start + juce::jlimit(0.0f, 1.0f, (target + 30.0f) / 30.0f) * (end - start);
    g.setColour(kText);
    g.drawLine(c.x + 80 * std::sin(ta), c.y - 80 * std::cos(ta), c.x + 104 * std::sin(ta), c.y - 104 * std::cos(ta), 2.5f);
    g.setColour(kText);
    g.setFont(juce::FontOptions(40.0f, juce::Font::bold));
    g.drawText(std::isfinite(shown) ? juce::String(shown, 1) : juce::String("--"), juce::Rectangle<float>(c.x - 80, c.y - 34, 160, 44), juce::Justification::centred);
    g.setColour(T.accent);
    g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
    g.drawText("LUFS", juce::Rectangle<float>(c.x - 60, c.y + 8, 120, 18), juce::Justification::centred);
    g.setColour(kMuted);
    g.setFont(juce::FontOptions(12.0f));
    g.drawText(tr("Cible ") + juce::String(target, 1), juce::Rectangle<float>(c.x - 60, c.y + 28, 120, 16), juce::Justification::centred);

    // meters
    fillPanel(g, kMeters);
    const float ceiling = proc_.params.getRawParameterValue("ceiling")->load();
    struct Row { const char* label; juce::String value; bool warn; float bar; };
    const Row rows[] = {
        {"Intégré", fmt(i_, "LUFS"), std::isfinite(i_) && std::abs(i_ - target) > 1.0f, std::isfinite(i_) ? (i_ + 30) / 30 : 0},
        {"Court terme", fmt(s_, "LUFS"), false, std::isfinite(s_) ? (s_ + 30) / 30 : 0},
        {"Momentané", fmt(m_, "LUFS"), false, std::isfinite(m_) ? (m_ + 30) / 30 : 0},
        {"True peak", fmt(tp_, "dBTP"), tp_ > ceiling + 0.05f, std::isfinite(tp_) ? (tp_ + 12) / 12 : 0},
        {"Compression", juce::String(comp_, 1) + " dB", false, comp_ / 12},
        {"Limiteur", juce::String(lim_, 1) + " dB", lim_ > 6.0f, lim_ / 12},
    };
    auto r = kMeters.reduced(22, 18);
    const int h = r.getHeight() / static_cast<int>(std::size(rows));
    for (const auto& row : rows) {
        auto line = r.removeFromTop(h);
        auto text = line.removeFromTop(h - 12);
        g.setColour(kMuted);
        g.setFont(juce::FontOptions(13.0f));
        g.drawText(tr(row.label), text.removeFromLeft(140), juce::Justification::centredLeft);
        g.setColour(row.warn ? kWarn : kText);
        g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
        g.drawText(row.value, text, juce::Justification::centredRight);
        auto bar = line.removeFromTop(4).toFloat();
        g.setColour(juce::Colours::white.withAlpha(0.08f));
        g.fillRoundedRectangle(bar, 2.0f);
        g.setColour(row.warn ? kWarn : T.accent);
        g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * juce::jlimit(0.0f, 1.0f, row.bar)), 2.0f);
    }

    // controls strip
    fillPanel(g, {24, 394, 852, 150});
}

void MasterEditor::resized() {
    gate_.setBounds(getLocalBounds());
    gate_.toFront(false);
    auto top = juce::Rectangle<int>(24, 22, 852, 36);
    auto_.setBounds(top.removeFromRight(150));
    top.removeFromRight(10);
    bypass_.setBounds(top.removeFromRight(180));
    top.removeFromRight(10);
    resetMeters_.setBounds(top.removeFromRight(130));

    auto strip = juce::Rectangle<int>(24, 394, 852, 150).reduced(18, 12);
    auto left = strip.removeFromLeft(200);
    left.removeFromTop(36);
    profileL_.setBounds(left.removeFromTop(18));
    profile_.setBounds(left.removeFromTop(34));
    strip.removeFromLeft(10);
    intensity_.place(strip.removeFromLeft(140));
    strip.removeFromLeft(10);
    const int w = strip.getWidth() / static_cast<int>(knobs_.size());
    for (auto& k : knobs_) k.place(strip.removeFromLeft(w).reduced(0, 14));
    status_.setBounds(24, 554, 852, 30);
}
