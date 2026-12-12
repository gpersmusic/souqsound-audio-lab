// Shared look of the SouqSound plugins: the site's emerald palette, French text
// helpers and a few drawing routines. Header-only, included by each plugin.
#pragma once

#include <cmath>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace souqui {

inline const juce::Colour kBg{0xff0b1512}, kPanel{0xff12211c}, kPanel2{0xff182b24}, kLine{0xff22382f},
    kEmerald{0xff10b981}, kBrand{0xff3ddc97}, kText{0xffe6f4ef}, kMuted{0xff8fb3a6}, kFaint{0xff5f7d72},
    kWarn{0xfff59e0b}, kBad{0xffef6b5b};

// JUCE reads a plain char* as ASCII: every UI text goes through this
inline juce::String tr(const char* utf8) { return juce::String::fromUTF8(utf8); }

inline juce::String fmt(double v, const char* unit, int decimals = 1) {
    return std::isfinite(v) ? juce::String(v, decimals) + " " + unit : juce::String("--");
}

// Title block at the top left: plugin name, "Audio Lab" in the plugin's colour
inline void drawHeader(juce::Graphics& g, const juce::String& name, juce::Colour accent, int x = 20, int y = 12) {
    g.setColour(kText);
    g.setFont(juce::FontOptions(20.0f, juce::Font::bold));
    g.drawText(name, x, y, 360, 28, juce::Justification::left);
    g.setColour(accent);
    g.setFont(juce::FontOptions(12.0f));
    g.drawText("Audio Lab", x, y + 24, 300, 16, juce::Justification::left);
}

inline void fillPanel(juce::Graphics& g, juce::Rectangle<int> r, juce::Colour c = kPanel, float radius = 10.0f) {
    g.setColour(c);
    g.fillRoundedRectangle(r.toFloat(), radius);
}

// Rotary knobs and buttons in the plugin's colour
class Look : public juce::LookAndFeel_V4 {
public:
    explicit Look(juce::Colour accent = kEmerald) : accent_(accent) {
        setColour(juce::Slider::rotarySliderFillColourId, accent);
        setColour(juce::Slider::thumbColourId, kText);
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::Slider::textBoxTextColourId, kText);
        setColour(juce::Label::textColourId, kText);
        setColour(juce::TextButton::buttonColourId, kPanel2);
        setColour(juce::TextButton::buttonOnColourId, accent.darker(0.35f));
        setColour(juce::TextButton::textColourOffId, kText);
        setColour(juce::TextButton::textColourOnId, kText);
        setColour(juce::ComboBox::backgroundColourId, kPanel2);
        setColour(juce::ComboBox::outlineColourId, kLine);
        setColour(juce::ComboBox::textColourId, kText);
        setColour(juce::ComboBox::arrowColourId, kMuted);
        setColour(juce::PopupMenu::backgroundColourId, kPanel);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, accent.darker(0.4f));
        setColour(juce::ToggleButton::textColourId, kText);
        setColour(juce::ToggleButton::tickColourId, accent);
        setColour(juce::ToggleButton::tickDisabledColourId, kMuted);
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override {
        const auto b = juce::Rectangle<int>(x, y, w, h).toFloat().reduced(6.0f);
        const float r = juce::jmin(b.getWidth(), b.getHeight()) / 2.0f;
        const auto c = b.getCentre();
        const float a = start + pos * (end - start);
        juce::Path track, value;
        track.addCentredArc(c.x, c.y, r - 3, r - 3, 0.0f, start, end, true);
        value.addCentredArc(c.x, c.y, r - 3, r - 3, 0.0f, start, a, true);
        g.setColour(kLine);
        g.strokePath(track, juce::PathStrokeType(4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(accent_);
        g.strokePath(value, juce::PathStrokeType(4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(kPanel2);
        g.fillEllipse(c.x - r + 9, c.y - r + 9, 2 * (r - 9), 2 * (r - 9));
        g.setColour(kText);
        const float len = r - 14;
        g.drawLine(c.x, c.y, c.x + len * std::sin(a), c.y - len * std::cos(a), 3.0f);
    }

private:
    juce::Colour accent_;
};

// A labelled rotary knob attached to a parameter
struct Knob {
    juce::Slider slider;
    juce::Label label;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;

    void setup(juce::Component& parent, juce::AudioProcessorValueTreeState& params, const char* text, const char* id) {
        slider.setSliderStyle(juce::Slider::RotaryVerticalDrag);
        slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 74, 18);
        slider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        slider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        label.setText(tr(text), juce::dontSendNotification);
        label.setJustificationType(juce::Justification::centred);
        label.setColour(juce::Label::textColourId, kMuted);
        parent.addAndMakeVisible(slider);
        parent.addAndMakeVisible(label);
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(params, id, slider);
    }
    void place(juce::Rectangle<int> cell) {
        label.setBounds(cell.removeFromTop(18));
        cell.removeFromBottom(8);
        slider.setBounds(cell);
    }
};

} // namespace souqui
