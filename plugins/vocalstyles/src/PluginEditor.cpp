#include "PluginEditor.h"

using namespace souqui;

namespace {
const juce::Colour kAccent{0xffffb36b};
const char* kNotes[] = {"Do", "Do#", "Ré", "Mib", "Mi", "Fa", "Fa#", "Sol", "Lab", "La", "Sib", "Si"};
juce::String noteName(double midi) {
    if (midi <= 0) return "--";
    const int n = static_cast<int>(std::lround(midi));
    return tr(kNotes[((n % 12) + 12) % 12]) + juce::String(n / 12 - 1);
}
const char* kBlurbs[] = {
    "Sombre et planant : justesse marquée, delay à la noire, grande réverbe.",
    "Rap mélodique : correction rapide, delay à la croche, voix en avant.",
    "Ad-libs serrés : doublages larges, delay en triolets ping-pong.",
    "Correction franche et robotique, saturation, delay court.",
    "Naturel et lumineux : peu de correction, air et réverbe claire.",
    "R&B de nuit : doux, chaud, longue réverbe et delay pointé.",
    "Raï d'aujourd'hui : gamme hijaz, delay pointé ping-pong, chaleur.",
};
}

VocalEditor::VocalEditor(VocalProcessor& p) : AudioProcessorEditor(&p), proc_(p) {
    setLookAndFeel(&look_);
    for (size_t i = 0; i < souq::kVocalStyles.size(); ++i) {
        auto* b = styles_.add(new juce::TextButton(juce::String::fromUTF8(souq::kVocalStyles[i].name)));
        b->setClickingTogglesState(false);
        b->onClick = [this, i] {
            auto* prm = proc_.params.getParameter("style");
            prm->setValueNotifyingHost(prm->convertTo0to1(static_cast<float>(i)));
        };
        addAndMakeVisible(b);
    }
    for (const auto& name : p.params.getParameter("key")->getAllValueStrings()) key_.addItem(name, key_.getNumItems() + 1);
    for (const auto& name : p.params.getParameter("scale")->getAllValueStrings()) scale_.addItem(name, scale_.getNumItems() + 1);
    addAndMakeVisible(key_);
    addAndMakeVisible(scale_);
    keyA_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.params, "key", key_);
    scaleA_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.params, "scale", scale_);
    keyL_.setText(tr("Tonalité"), juce::dontSendNotification);
    scaleL_.setText(tr("Gamme"), juce::dontSendNotification);
    for (auto* l : {&keyL_, &scaleL_, &tempo_}) {
        l->setColour(juce::Label::textColourId, kMuted);
        l->setFont(juce::FontOptions(12.0f));
        addAndMakeVisible(l);
    }
    const char* labels[] = {"Justesse", "Doublages", "Delay", "Espace", "Chaleur", "De-esser", "Mix", "Sortie"};
    const char* ids[] = {"tune", "doubles", "delay", "space", "warmth", "deess", "mix", "output"};
    for (size_t i = 0; i < knobs_.size(); ++i) knobs_[i].setup(*this, p.params, labels[i], ids[i]);
    setSize(940, 560);
    startTimerHz(20);
}

VocalEditor::~VocalEditor() {
    stopTimer();
    setLookAndFeel(nullptr);
}

void VocalEditor::timerCallback() {
    hz_ = proc_.detectedHz;
    target_ = proc_.targetMidi;
    cents_ = proc_.cents;
    const int st = static_cast<int>(proc_.params.getRawParameterValue("style")->load());
    if (st != style_) {
        style_ = st;
        for (int i = 0; i < styles_.size(); ++i) {
            styles_[i]->setColour(juce::TextButton::buttonColourId, i == st ? kAccent.darker(0.55f) : kPanel2);
            styles_[i]->setColour(juce::TextButton::textColourOffId, i == st ? kText : kMuted);
        }
        repaint();
    }
    tempo_.setText(tr("Delay calé sur le tempo de ta session : ") + juce::String(juce::roundToInt(proc_.bpm.load())) + " BPM", juce::dontSendNotification);
    repaint(pitchArea());
}

void VocalEditor::paint(juce::Graphics& g) {
    g.fillAll(kBg);
    drawHeader(g, "SouqSound Vocal Styles", kAccent);
    if (style_ >= 0) {
        g.setColour(kMuted);
        g.setFont(juce::FontOptions(13.0f));
        g.drawText(tr(kBlurbs[style_]), 20, 116, 900, 20, juce::Justification::left);
    }

    // pitch panel: the note heard, the note aimed at, and how far the voice is being moved
    const auto area = pitchArea();
    fillPanel(g, area);
    auto r = area.reduced(16);
    g.setColour(kText);
    g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    g.drawText(tr("Justesse"), r.removeFromTop(22), juce::Justification::left);
    const bool voiced = hz_ > 0;
    const double midi = voiced ? souq::hzToMidi(hz_) : 0.0;
    g.setFont(juce::FontOptions(52.0f, juce::Font::bold));
    g.setColour(voiced ? kText : kFaint);
    g.drawText(target_ > 0 ? noteName(target_) : (voiced ? noteName(midi) : juce::String("--")), r.removeFromTop(80), juce::Justification::centred);
    g.setFont(juce::FontOptions(13.0f));
    g.setColour(kMuted);
    g.drawText(voiced ? tr("Voix : ") + juce::String(hz_, 1) + " Hz" : tr("En attente d'une voix…"), r.removeFromTop(20), juce::Justification::centred);
    r.removeFromTop(20);
    auto meter = r.removeFromTop(40).reduced(10, 10).toFloat();
    g.setColour(kLine);
    g.fillRoundedRectangle(meter, 6.0f);
    g.setColour(kMuted);
    g.drawVerticalLine(juce::roundToInt(meter.getCentreX()), meter.getY() - 4, meter.getBottom() + 4);
    const float c = juce::jlimit(-100.0f, 100.0f, cents_);
    const float x = meter.getCentreX() + meter.getWidth() / 2 * c / 100.0f;
    g.setColour(kAccent);
    g.fillRoundedRectangle(juce::Rectangle<float>(juce::jmin(x, meter.getCentreX()), meter.getY(), std::abs(x - meter.getCentreX()) + 2, meter.getHeight()), 4.0f);
    g.setColour(kMuted);
    g.drawText(tr("Correction : ") + juce::String(juce::roundToInt(cents_)) + " cents", r.removeFromTop(22), juce::Justification::centred);
}

void VocalEditor::resized() {
    auto row = juce::Rectangle<int>(20, 64, 900, 40);
    const int w = (row.getWidth() - 6 * 8) / 7;
    for (auto* b : styles_) {
        b->setBounds(row.removeFromLeft(w));
        row.removeFromLeft(8);
    }
    auto right = juce::Rectangle<int>(340, 150, 580, 360);
    auto combos = right.removeFromTop(48);
    auto k = combos.removeFromLeft(130);
    keyL_.setBounds(k.removeFromTop(16));
    key_.setBounds(k.removeFromTop(28));
    combos.removeFromLeft(12);
    auto s = combos.removeFromLeft(220);
    scaleL_.setBounds(s.removeFromTop(16));
    scale_.setBounds(s.removeFromTop(28));
    right.removeFromTop(14);
    const int kw = right.getWidth() / 4;
    auto r1 = right.removeFromTop(140), r2 = right.removeFromTop(140);
    for (size_t i = 0; i < knobs_.size(); ++i) {
        auto& rowArea = i < 4 ? r1 : r2;
        knobs_[i].place(rowArea.removeFromLeft(kw).reduced(6, 0));
    }
    tempo_.setBounds(20, 520, 900, 24);
}
