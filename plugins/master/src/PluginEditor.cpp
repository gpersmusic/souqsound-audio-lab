#include "PluginEditor.h"

namespace {
// SouqSound site palette (emerald)
const juce::Colour kBg{0xff0b1512}, kPanel{0xff12211c}, kEmerald{0xff10b981}, kText{0xffe6f4ef},
    kMuted{0xff8fb3a6}, kWarn{0xfff59e0b};
constexpr int kMeterWidth = 250;

// JUCE reads a plain char* as ASCII: every UI text goes through this
juce::String tr(const char* utf8) { return juce::String::fromUTF8(utf8); }

juce::String fmt(float v, const char* unit) {
    return std::isfinite(v) ? juce::String(v, 1) + " " + unit : juce::String("--");
}
} // namespace

MasterEditor::MasterEditor(MasterProcessor& p) : AudioProcessorEditor(&p), proc_(p) {
    learn_.setButtonText(tr("Apprendre"));
    resetMeters_.setButtonText(tr("Remettre à zéro"));
    bypass_.setButtonText(tr("A/B à volume égal"));
    for (const auto& name : p.params.getParameter("profile")->getAllValueStrings())
        profile_.addItem(name, profile_.getNumItems() + 1);
    addAndMakeVisible(profile_);
    profileA_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.params, "profile", profile_);

    setupKnob(knobs_[0], "Entrée", "input");
    setupKnob(knobs_[1], "Glue", "glue");
    setupKnob(knobs_[2], "Largeur", "width");
    setupKnob(knobs_[3], "Volume", "loudness");
    setupKnob(knobs_[4], "Plafond", "ceiling");

    learn_.setClickingTogglesState(false);
    learn_.setColour(juce::TextButton::buttonColourId, kEmerald.darker(0.3f));
    learn_.onClick = [this] {
        if (!proc_.learning) {
            proc_.learning = true;
            learn_.setButtonText(tr("Arrêter et appliquer"));
            status_.setText("Lancez la lecture du morceau (ou du passage le plus fort)...", juce::dontSendNotification);
        } else {
            learn_.setButtonText("Apprendre");
            const auto gap = proc_.finishLearn();
            if (!gap) status_.setText(tr("Rien n'a été mesuré : lancez la lecture pendant l'apprentissage."), juce::dontSendNotification);
            else if (std::abs(*gap) <= 0.5) status_.setText(tr("Cible atteinte (écart ") + juce::String(*gap, 1) + " LU).", juce::dontSendNotification);
            else status_.setText(tr("Réglages appliqués. Écart mesuré ") + juce::String(*gap, 1) + " LU : rejouez une fois pour affiner.", juce::dontSendNotification);
        }
    };
    addAndMakeVisible(learn_);
    status_.setColour(juce::Label::textColourId, kMuted);
    status_.setFont(juce::FontOptions(13.0f));
    status_.setText(tr("Choisissez un profil, puis « Apprendre » et lancez la lecture."), juce::dontSendNotification);
    addAndMakeVisible(status_);

    addAndMakeVisible(bypass_);
    bypassA_ = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.params, "bypass", bypass_);
    addAndMakeVisible(resetMeters_);
    resetMeters_.onClick = [this] { proc_.resetRequested = true; };

    setSize(760, 400);
    startTimerHz(15);
}

MasterEditor::~MasterEditor() { stopTimer(); }

void MasterEditor::setupKnob(Knob& k, const char* text, const char* id) {
    k.slider.setSliderStyle(juce::Slider::RotaryVerticalDrag);
    k.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
    k.slider.setColour(juce::Slider::rotarySliderFillColourId, kEmerald);
    k.slider.setColour(juce::Slider::thumbColourId, kText);
    k.slider.setColour(juce::Slider::textBoxOutlineColourId, kPanel);
    k.label.setText(tr(text), juce::dontSendNotification);
    k.label.setJustificationType(juce::Justification::centred);
    k.label.setColour(juce::Label::textColourId, kMuted);
    addAndMakeVisible(k.slider);
    addAndMakeVisible(k.label);
    k.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc_.params, id, k.slider);
}

juce::Rectangle<int> MasterEditor::meterArea() const { return getLocalBounds().removeFromRight(kMeterWidth); }

void MasterEditor::timerCallback() {
    m_ = proc_.meters.momentary;
    s_ = proc_.meters.shortTerm;
    i_ = proc_.meters.integrated;
    tp_ = proc_.meters.truePeak;
    comp_ = proc_.meters.compGr;
    lim_ = proc_.meters.limiterGr;
    repaint(meterArea());
}

void MasterEditor::paint(juce::Graphics& g) {
    g.fillAll(kBg);
    g.setColour(kText);
    g.setFont(juce::FontOptions(20.0f, juce::Font::bold));
    g.drawText("SouqSound Master", 20, 12, 300, 28, juce::Justification::left);
    g.setColour(kEmerald);
    g.setFont(juce::FontOptions(12.0f));
    g.drawText("Audio Lab", 20, 36, 300, 16, juce::Justification::left);

    auto box = meterArea().reduced(16, 20);
    g.setColour(kPanel);
    g.fillRoundedRectangle(box.toFloat(), 10.0f);
    const float target = static_cast<float>(proc_.targetLufs());
    const float ceiling = proc_.params.getRawParameterValue("ceiling")->load();
    struct Row { const char* label; juce::String value; bool warn; };
    const Row rows[] = {
        {"Cible", juce::String(target, 1) + " LUFS", false},
        {"Intégré", fmt(i_, "LUFS"), std::isfinite(i_) && std::abs(i_ - target) > 1.0f},
        {"Court terme", fmt(s_, "LUFS"), false},
        {"Momentané", fmt(m_, "LUFS"), false},
        {"True peak", fmt(tp_, "dBTP"), tp_ > ceiling + 0.05f},
        {"Compression", juce::String(comp_, 1) + " dB", false},
        {"Limiteur", juce::String(lim_, 1) + " dB", lim_ > 6.0f},
    };
    auto r = box.reduced(14, 10).withTrimmedBottom(36);
    const int h = r.getHeight() / static_cast<int>(std::size(rows));
    for (const auto& row : rows) {
        auto line = r.removeFromTop(h);
        g.setColour(kMuted);
        g.setFont(juce::FontOptions(13.0f));
        g.drawText(tr(row.label), line.removeFromLeft(95), juce::Justification::centredLeft);
        g.setColour(row.warn ? kWarn : kText);
        g.setFont(juce::FontOptions(16.0f, juce::Font::bold));
        g.drawText(row.value, line, juce::Justification::centredRight);
    }
}

void MasterEditor::resized() {
    auto area = getLocalBounds().withTrimmedRight(kMeterWidth).reduced(20);
    area.removeFromTop(40);
    profile_.setBounds(area.removeFromTop(28));
    area.removeFromTop(14);
    auto row = area.removeFromTop(140);
    const int w = row.getWidth() / static_cast<int>(knobs_.size());
    for (auto& k : knobs_) {
        auto cell = row.removeFromLeft(w);
        k.label.setBounds(cell.removeFromTop(18));
        k.slider.setBounds(cell);
    }
    area.removeFromTop(14);
    auto buttons = area.removeFromTop(32);
    learn_.setBounds(buttons.removeFromLeft(200));
    buttons.removeFromLeft(16);
    bypass_.setBounds(buttons);
    area.removeFromTop(8);
    status_.setBounds(area.removeFromTop(40));
    resetMeters_.setBounds(meterArea().reduced(30, 0).removeFromBottom(54).removeFromTop(28));
}
