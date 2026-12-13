#include "PluginEditor.h"

#include <cstring>

using namespace souqui;

namespace {
const Theme& T = kBeatsTheme;
const juce::Rectangle<int> kPads{24, 80, 420, 250}, kGroove{460, 80, 476, 250}, kKnobs{24, 346, 912, 128}, kMix{24, 488, 912, 112};
const char* kPadNames[] = {"Kick", "808", "Caisse claire", "Clap", "Charley", "Charley ouvert", "Doum", "Tak", "Bendir", "Riq"};
const char* kShort[] = {"Kick", "808", "Snare", "Clap", "Hat", "Open", "Doum", "Tak", "Bendir", "Riq"};
}

void BeatPad::paint(juce::Graphics& g) {
    const auto b = getLocalBounds().toFloat().reduced(3.0f);
    const float a = juce::jlimit(0.0f, 1.0f, shown);
    g.setColour(T.glow.withAlpha(0.12f + 0.55f * a));
    g.fillRoundedRectangle(b, 12.0f);
    g.setColour(T.accent.withAlpha(0.25f + 0.75f * a));
    g.drawRoundedRectangle(b, 12.0f, 1.5f);
    g.setColour(a > 0.5f ? juce::Colour(0xff1a0806) : kText);
    g.setFont(juce::FontOptions(13.5f, juce::Font::bold));
    g.drawFittedText(tr(kPadNames[pad_]), b.reduced(6.0f).toNearestInt(), juce::Justification::centred, 2);
    g.setColour(kFaint);
    g.setFont(juce::FontOptions(10.0f));
    g.drawText(juce::MidiMessage::getMidiNoteName(souq::beatsNoteForPad(pad_), true, true, 3), b.reduced(8.0f, 6.0f).toNearestInt(),
               juce::Justification::bottomRight);
}

void BeatPad::mouseDown(const juce::MouseEvent& e) {
    const float vel = juce::jlimit(0.4f, 1.0f, 1.0f - static_cast<float>(e.y) / static_cast<float>(getHeight()) * 0.6f);
    proc_.pads.noteOn(1, souq::beatsNoteForPad(pad_), vel);
}

void BeatPad::mouseUp(const juce::MouseEvent&) { proc_.pads.noteOff(1, souq::beatsNoteForPad(pad_), 0.0f); }

void StepGrid::paint(juce::Graphics& g) {
    const auto& gi = souq::grooveInfo(static_cast<souq::Groove>(juce::jmax(0, shownGroove)));
    auto r = getLocalBounds();
    const int rowH = r.getHeight() / souq::kBeatsPads, labelW = 52;
    const int steps = juce::jmax(1, gi.steps);
    const float cw = static_cast<float>(r.getWidth() - labelW) / 16.0f;
    for (int pad = 0; pad < souq::kBeatsPads; ++pad) {
        auto row = r.removeFromTop(rowH);
        g.setColour(kFaint);
        g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
        g.drawText(kShort[pad], row.removeFromLeft(labelW), juce::Justification::centredLeft);
        const char* cells = gi.rows[static_cast<size_t>(pad)];
        const int len = cells != nullptr ? static_cast<int>(std::strlen(cells)) : 0;
        for (int s = 0; s < steps; ++s) {
            const auto cell = juce::Rectangle<float>(static_cast<float>(row.getX()) + s * cw, static_cast<float>(row.getY()), cw, static_cast<float>(rowH))
                                  .reduced(1.5f);
            const char c = s < len ? cells[s] : '.';
            float a = c == 'X' ? 1.0f : (c == 'x' || c == '5' || c == '8') ? 0.7f : c == 'o' ? 0.4f : 0.0f;
            const bool now = s == shownStep;
            g.setColour(juce::Colours::white.withAlpha(s % 4 == 0 ? 0.09f : 0.05f));
            g.fillRoundedRectangle(cell, 3.0f);
            if (a > 0.0f) {
                g.setColour((now ? T.accent : T.glow).withAlpha(now ? 1.0f : a));
                g.fillRoundedRectangle(cell, 3.0f);
            } else if (now) {
                g.setColour(T.accent.withAlpha(0.25f));
                g.fillRoundedRectangle(cell, 3.0f);
            }
        }
    }
}

BeatsEditor::BeatsEditor(BeatsProcessor& p) : AudioProcessorEditor(&p), proc_(p) {
    setLookAndFeel(&look_);
    addAndMakeVisible(presets_);
    for (int i = 0; i < souq::kBeatsPads; ++i) {
        pads_.push_back(std::make_unique<BeatPad>(p, i, tr(kPadNames[i])));
        addAndMakeVisible(*pads_.back());
    }
    addAndMakeVisible(grid_);
    for (auto* c : {&groove_, &maqam_, &tonic_}) addAndMakeVisible(*c);
    for (const auto& n : p.params.getParameter("groove")->getAllValueStrings()) groove_.addItem(n, groove_.getNumItems() + 1);
    for (const auto& n : p.params.getParameter("maqam")->getAllValueStrings()) maqam_.addItem(n, maqam_.getNumItems() + 1);
    for (const auto& n : p.params.getParameter("tonic")->getAllValueStrings()) tonic_.addItem(n, tonic_.getNumItems() + 1);
    grooveA_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.params, "groove", groove_);
    maqamA_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.params, "maqam", maqam_);
    tonicA_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.params, "tonic", tonic_);
    play_.setButtonText(tr("Jouer"));
    play_.onClick = [this] {
        auto* prm = proc_.params.getParameter("run");
        prm->setValueNotifyingHost(prm->getValue() > 0.5f ? 0.0f : 1.0f);
    };
    addAndMakeVisible(play_);
    tempo_.setSliderStyle(juce::Slider::LinearHorizontal);
    tempo_.setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 20);
    tempo_.setColour(juce::Slider::trackColourId, T.accent);
    tempo_.setColour(juce::Slider::backgroundColourId, juce::Colours::white.withAlpha(0.1f));
    tempo_.setTextValueSuffix(" BPM");
    addAndMakeVisible(tempo_);
    tempoA_ = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.params, "tempo", tempo_);
    const char* labels[] = {"Accord", "Longueur", "Punch", "Swing", "Humain", "Glisse 808", "Chaleur", "Réverb", "Volume"};
    const char* ids[] = {"tune", "decay", "punch", "swing", "humanize", "slide", "drive", "reverb", "volume"};
    for (size_t i = 0; i < knobs_.size(); ++i) knobs_[i].setup(*this, p.params, labels[i], ids[i]);
    for (size_t i = 0; i < levels_.size(); ++i) {
        auto& s = levels_[i];
        s.setSliderStyle(juce::Slider::RotaryVerticalDrag);
        s.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        s.setPopupDisplayEnabled(true, true, this);
        s.setTooltip(tr(kPadNames[i]));
        addAndMakeVisible(s);
        levelsA_[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.params, "level" + juce::String(static_cast<int>(i)), s);
    }
    addChildComponent(gate_);
    setSize(960, 620);
    startTimerHz(30);
}

BeatsEditor::~BeatsEditor() {
    stopTimer();
    setLookAndFeel(nullptr);
}

void BeatsEditor::timerCallback() {
    for (size_t i = 0; i < pads_.size(); ++i) {
        const float a = proc_.activity[i].load();
        if (std::abs(a - pads_[i]->shown) > 0.02f) {
            pads_[i]->shown = a;
            pads_[i]->repaint();
        }
    }
    const int st = proc_.step.load(), gr = static_cast<int>(proc_.params.getRawParameterValue("groove")->load());
    if (st != grid_.shownStep || gr != grid_.shownGroove) {
        grid_.shownStep = st;
        grid_.shownGroove = gr;
        grid_.repaint();
    }
    const bool run = proc_.params.getRawParameterValue("run")->load() > 0.5f;
    play_.setToggleState(run, juce::dontSendNotification);
    play_.setButtonText(run ? tr("Stop") : tr("Jouer"));
    if (proc_.hostPlaying.load() != shownHost_) {
        shownHost_ = proc_.hostPlaying.load();
        repaint(kGroove);
    }
    if (proc_.getCurrentProgram() != shownProgram_) {
        shownProgram_ = proc_.getCurrentProgram();
        presets_.refresh();
    }
}

void BeatsEditor::paint(juce::Graphics& g) {
    paintBackdrop(g, getLocalBounds(), T);
    drawHeader(g, tr("Percussions orientales"), "SouqSound Beats", T);
    auto title = [&](juce::Rectangle<int> panel, const char* text) {
        g.setColour(kMuted);
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold).withKerningFactor(0.12f));
        g.drawText(tr(text), panel.reduced(18, 14).removeFromTop(16), juce::Justification::left);
    };
    fillPanel(g, kPads);
    title(kPads, "PADS");
    fillPanel(g, kGroove);
    title(kGroove, "GROOVE");
    g.setColour(kFaint);
    g.setFont(juce::FontOptions(11.0f));
    g.drawText(shownHost_ ? tr("Suit le tempo de ton logiciel") : tr("Lance la lecture dans ton logiciel, ou clique sur Jouer"),
               kGroove.reduced(18, 14).removeFromTop(16), juce::Justification::right);
    fillPanel(g, kKnobs);
    fillPanel(g, kMix);
    auto m = kMix.reduced(18, 12);
    auto left = m.removeFromLeft(250);
    g.setColour(kMuted);
    g.setFont(juce::FontOptions(11.0f, juce::Font::bold).withKerningFactor(0.12f));
    g.drawText(tr("808 : MAQAM ET TONIQUE"), left.removeFromTop(16), juce::Justification::left);
    g.drawText(tr("NIVEAUX"), m.removeFromTop(16).withTrimmedLeft(24), juce::Justification::left);
    m.removeFromTop(2);
    g.setColour(kFaint);
    g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
    auto names = m.removeFromBottom(14).withTrimmedLeft(24);
    const int w = names.getWidth() / souq::kBeatsPads;
    for (int i = 0; i < souq::kBeatsPads; ++i) g.drawText(kShort[i], names.removeFromLeft(w), juce::Justification::centred);
}

void BeatsEditor::resized() {
    gate_.setBounds(getLocalBounds());
    gate_.toFront(false);
    presets_.setBounds(560, 24, 376, 36);
    auto p = kPads.reduced(18, 14);
    p.removeFromTop(24);
    const int cw = p.getWidth() / 5, ch = p.getHeight() / 2;
    for (int i = 0; i < souq::kBeatsPads; ++i) pads_[static_cast<size_t>(i)]->setBounds(p.getX() + (i % 5) * cw, p.getY() + (i / 5) * ch, cw, ch);
    auto gr = kGroove.reduced(18, 14);
    gr.removeFromTop(24);
    auto row = gr.removeFromTop(32);
    groove_.setBounds(row.removeFromLeft(170));
    row.removeFromLeft(8);
    play_.setBounds(row.removeFromLeft(80));
    row.removeFromLeft(8);
    tempo_.setBounds(row);
    gr.removeFromTop(10);
    grid_.setBounds(gr);
    auto k = kKnobs.reduced(10, 8);
    const int kw = k.getWidth() / static_cast<int>(knobs_.size());
    for (auto& kn : knobs_) kn.place(k.removeFromLeft(kw));
    auto m = kMix.reduced(18, 12);
    auto left = m.removeFromLeft(250);
    left.removeFromTop(22);
    maqam_.setBounds(left.removeFromTop(30).withWidth(150));
    tonic_.setBounds(maqam_.getBounds().getRight() + 8, maqam_.getY(), 80, 30);
    m.removeFromTop(18);
    m.removeFromBottom(14);
    m.removeFromLeft(24);
    const int w = m.getWidth() / souq::kBeatsPads;
    for (auto& s : levels_) s.setBounds(m.removeFromLeft(w).withSizeKeepingCentre(58, m.getHeight()));
}
