// Shared parts of the SouqSound instruments: a themed on-screen keyboard that shows
// which keys the maqam lowers by a quarter tone, a preset bar, and the MIDI loop that
// splits a block at each event. Header-only, included by each instrument.
#pragma once

#include <functional>

#include <juce_audio_utils/juce_audio_utils.h>

#include "SouqLook.h"

namespace souqui {

// The on-screen keyboard, in the plugin's colours. `cents(note)` tells which keys are
// tuned off the equal grid: they get a mark and their offset ("-50").
class InstrumentKeyboard : public juce::MidiKeyboardComponent {
public:
    InstrumentKeyboard(juce::MidiKeyboardState& s, const Theme& t) : juce::MidiKeyboardComponent(s, horizontalKeyboard), t_(t) {
        setColour(whiteNoteColourId, juce::Colour(0xffe9e4ec));
        setColour(blackNoteColourId, juce::Colour(0xff120d14));
        setColour(keySeparatorLineColourId, juce::Colour(0x33000000));
        setColour(mouseOverKeyOverlayColourId, t.accent.withAlpha(0.25f));
        setColour(keyDownOverlayColourId, t.accent.withAlpha(0.75f));
        setColour(shadowColourId, juce::Colours::transparentBlack);
        setColour(upDownButtonBackgroundColourId, juce::Colours::white.withAlpha(0.06f));
        setColour(upDownButtonArrowColourId, kMuted);
        setKeyWidth(22.0f);
        setLowestVisibleKey(36);
        setScrollButtonsVisible(true);
    }
    std::function<double(int)> cents;

protected:
    void drawWhiteNote(int note, juce::Graphics& g, juce::Rectangle<float> area, bool down, bool over, juce::Colour line, juce::Colour text) override {
        juce::MidiKeyboardComponent::drawWhiteNote(note, g, area, down, over, line, text);
        mark(note, g, area, false);
    }
    void drawBlackNote(int note, juce::Graphics& g, juce::Rectangle<float> area, bool down, bool over, juce::Colour fill) override {
        juce::MidiKeyboardComponent::drawBlackNote(note, g, area, down, over, fill);
        mark(note, g, area, true);
    }

private:
    void mark(int note, juce::Graphics& g, juce::Rectangle<float> area, bool black) {
        if (!cents) return;
        const double c = cents(note);
        if (std::abs(c) < 1.0) return;
        const auto dot = area.withTrimmedTop(area.getHeight() - (black ? 18.0f : 22.0f)).withSizeKeepingCentre(10.0f, 10.0f);
        g.setColour(t_.glow);
        g.fillEllipse(dot);
        g.setColour(black ? t_.accent : t_.glow.darker(0.3f));
        g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
        g.drawText(juce::String(juce::roundToInt(c)), area.withTrimmedTop(area.getHeight() - (black ? 34.0f : 40.0f)).withHeight(12.0f),
                   juce::Justification::centred);
    }
    Theme t_;
};

// Previous / next arrows around a preset menu, wired to the processor's programs
class PresetBar : public juce::Component {
public:
    explicit PresetBar(juce::AudioProcessor& p) : p_(p) {
        prev_.setButtonText("<");
        next_.setButtonText(">");
        for (auto* b : {&prev_, &next_}) {
            b->getProperties().set("compact", true);
            addAndMakeVisible(b);
        }
        for (int i = 0; i < p.getNumPrograms(); ++i) box_.addItem(p.getProgramName(i), i + 1);
        box_.onChange = [this] {
            const int i = box_.getSelectedId() - 1;
            if (i >= 0 && i != p_.getCurrentProgram()) p_.setCurrentProgram(i);
        };
        prev_.onClick = [this] { step(-1); };
        next_.onClick = [this] { step(1); };
        addAndMakeVisible(box_);
        refresh();
    }
    void refresh() { box_.setSelectedId(p_.getCurrentProgram() + 1, juce::dontSendNotification); }
    void resized() override {
        auto r = getLocalBounds();
        prev_.setBounds(r.removeFromLeft(36));
        next_.setBounds(r.removeFromRight(36));
        box_.setBounds(r.reduced(6, 0));
    }

private:
    void step(int d) {
        const int n = p_.getNumPrograms();
        p_.setCurrentProgram((p_.getCurrentProgram() + d + n) % n);
        refresh();
    }
    juce::AudioProcessor& p_;
    juce::TextButton prev_, next_;
    juce::ComboBox box_;
};

// Runs `render(start, length)` between MIDI events and `event(message)` at each one
template <typename Render, typename Event>
void forEachMidiSegment(const juce::MidiBuffer& midi, int frames, Render&& render, Event&& event) {
    int pos = 0;
    for (const auto m : midi) {
        const int at = juce::jlimit(0, frames, m.samplePosition);
        if (at > pos) render(pos, at - pos);
        pos = juce::jmax(pos, at);
        event(m.getMessage());
    }
    if (pos < frames) render(pos, frames - pos);
}

} // namespace souqui
