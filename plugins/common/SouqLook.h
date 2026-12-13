// Shared look of the SouqSound plugins. Each plugin wears the cover art of its card
// on souqsoundlab.com/plugins (apps/web/src/components/plugins/plugin-art.tsx): a dark
// gradient in its colour, a glow, a light film grain and the motif of the card
// (speaker wall, pulse, room, smoke), with frosted glass panels and glowing knobs.
// Header-only, included by each plugin.
#pragma once

#include <cmath>
#include <random>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace souqui {

inline const juce::Colour kText{0xffecf2ee}, kMuted{0xffa9bdb3}, kFaint{0xff7d9188}, kLine{0x1fffffff},
    kWarn{0xfff2b84b}, kBad{0xffef6b5b};

enum class Motif { speakers, pulse, room, smoke, keys, drum, strings, slices, scope, nebula };

// same colours as PLUGIN_THEME on the site
struct Theme {
    juce::Colour from, to, accent, glow;
    Motif motif;
};
inline const Theme kMasterTheme{juce::Colour(0xff04140d), juce::Colour(0xff0f5c3f), juce::Colour(0xff3ddc97), juce::Colour(0xff1fbf7e), Motif::speakers};
inline const Theme kDoctorTheme{juce::Colour(0xff03141a), juce::Colour(0xff0b5560), juce::Colour(0xff5fe3d3), juce::Colour(0xff22b5b0), Motif::pulse};
inline const Theme kRoomTheme{juce::Colour(0xff050e1c), juce::Colour(0xff163f63), juce::Colour(0xff7cc8f2), juce::Colour(0xff2f86c4), Motif::room};
inline const Theme kVocalTheme{juce::Colour(0xff1a0805), juce::Colour(0xff8a3414), juce::Colour(0xffffb36b), juce::Colour(0xfff06a2e), Motif::smoke};
// instruments
inline const Theme kKeysTheme{juce::Colour(0xff150716), juce::Colour(0xff5a1f5e), juce::Colour(0xffffcf6b), juce::Colour(0xffc2489a), Motif::keys};
inline const Theme kBeatsTheme{juce::Colour(0xff160606), juce::Colour(0xff6e1a12), juce::Colour(0xffff8a5c), juce::Colour(0xffd8402a), Motif::drum};
inline const Theme kStringsTheme{juce::Colour(0xff120c05), juce::Colour(0xff5c3b16), juce::Colour(0xffe8c27a), juce::Colour(0xffb7802f), Motif::strings};
inline const Theme kChopTheme{juce::Colour(0xff14051a), juce::Colour(0xff6a1460), juce::Colour(0xffff7ad9), juce::Colour(0xffd23fb0), Motif::slices};
inline const Theme kSynthTheme{juce::Colour(0xff060a1c), juce::Colour(0xff26206e), juce::Colour(0xff7cf0ff), juce::Colour(0xff6a4cff), Motif::scope};
inline const Theme kPadsTheme{juce::Colour(0xff070b18), juce::Colour(0xff2b3f70), juce::Colour(0xffc6b6ff), juce::Colour(0xff5d7fd8), Motif::nebula};

// JUCE reads a plain char* as ASCII: every UI text goes through this
inline juce::String tr(const char* utf8) { return juce::String::fromUTF8(utf8); }

// upper case that also handles the French accents
inline juce::String upper(const juce::String& s) {
    auto u = s.toUpperCase();
    const char* pairs[][2] = {{"é", "É"}, {"è", "È"}, {"ê", "Ê"}, {"à", "À"}, {"â", "Â"}, {"ç", "Ç"}, {"ô", "Ô"}, {"î", "Î"}, {"ù", "Ù"}, {"û", "Û"}, {"ï", "Ï"}};
    for (auto& p : pairs) u = u.replace(juce::String::fromUTF8(p[0]), juce::String::fromUTF8(p[1]));
    return u;
}

inline juce::String fmt(double v, const char* unit, int decimals = 1) {
    return std::isfinite(v) ? juce::String(v, decimals) + " " + unit : juce::String("--");
}

// ------------------------------------------------------------------ backdrop
inline const juce::Image& grainTile() {
    static const juce::Image img = [] {
        juce::Image im(juce::Image::ARGB, 160, 160, true);
        std::mt19937 rng(7);
        std::uniform_int_distribution<int> d(0, 255);
        for (int y = 0; y < 160; ++y)
            for (int x = 0; x < 160; ++x) im.setPixelAt(x, y, juce::Colour::fromRGBA(255, 255, 255, static_cast<juce::uint8>(d(rng) / 11)));
        return im;
    }();
    return img;
}

inline void drawCone(juce::Graphics& g, juce::Point<float> c, float r, juce::Colour accent, float alpha) {
    g.setColour(juce::Colour(0xff06100b).withAlpha(alpha));
    g.fillEllipse(c.x - r - 6, c.y - r - 6, 2 * (r + 6), 2 * (r + 6));
    g.setColour(accent.withAlpha(0.18f * alpha));
    g.drawEllipse(c.x - r - 6, c.y - r - 6, 2 * (r + 6), 2 * (r + 6), 1.0f);
    juce::ColourGradient cone(juce::Colour(0xff2a3b34).withAlpha(alpha), c.x - r * 0.2f, c.y - r * 0.2f,
                              juce::Colour(0xff040806).withAlpha(alpha), c.x + r, c.y + r, true);
    g.setGradientFill(cone);
    g.fillEllipse(c.x - r, c.y - r, 2 * r, 2 * r);
    g.setColour(juce::Colours::white.withAlpha(0.07f * alpha));
    g.drawEllipse(c.x - r * 0.55f, c.y - r * 0.55f, r * 1.1f, r * 1.1f, 1.0f);
    g.setColour(juce::Colour(0xff152019).withAlpha(alpha));
    g.fillEllipse(c.x - r * 0.22f, c.y - r * 0.22f, r * 0.44f, r * 0.44f);
    g.setColour(accent.withAlpha(0.35f * alpha));
    g.drawEllipse(c.x - r * 0.22f, c.y - r * 0.22f, r * 0.44f, r * 0.44f, 1.0f);
}

// a soft stroke: the same path drawn wide and faint, then narrower and brighter
inline void glowStroke(juce::Graphics& g, const juce::Path& p, juce::Colour c, float width, float strength = 1.0f) {
    for (int i = 4; i >= 1; --i) {
        g.setColour(c.withAlpha(0.06f * strength));
        g.strokePath(p, juce::PathStrokeType(width + static_cast<float>(i) * 7.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    g.setColour(c.withAlpha(0.5f * strength));
    g.strokePath(p, juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

inline void paintMotif(juce::Graphics& g, juce::Rectangle<float> b, const Theme& t) {
    const float w = b.getWidth(), h = b.getHeight();
    switch (t.motif) {
        case Motif::speakers: {  // a wall of speaker cones
            const float cell = 96.0f;
            for (int r = 0; r * cell < h + cell; ++r)
                for (int c = 0; c * cell < w + cell; ++c) {
                    const float x = b.getX() + c * cell + (r % 2 ? cell / 2 : 0.0f), y = b.getY() + r * cell * 0.9f + 20;
                    drawCone(g, {x, y}, r % 2 ? 30.0f : 34.0f, t.accent, 0.55f);
                }
            break;
        }
        case Motif::pulse: {  // grid, spectrum bars and a pulse line
            for (float y = b.getY() + 40; y < b.getBottom(); y += 40) {
                g.setColour(juce::Colours::white.withAlpha(0.04f));
                g.drawHorizontalLine(juce::roundToInt(y), b.getX(), b.getRight());
            }
            const int bars = static_cast<int>(w / 14);
            for (int i = 0; i < bars; ++i) {
                const float u = static_cast<float>(i) / bars;
                const float hh = h * (0.12f + 0.3f * std::exp(-std::pow((u - 0.28f) / 0.14f, 2.0f)) + 0.18f * std::exp(-std::pow((u - 0.7f) / 0.08f, 2.0f))
                                      + 0.04f * std::sin(i * 1.7f));
                g.setColour(t.accent.withAlpha(0.06f + 0.12f * hh / h));
                g.fillRoundedRectangle(b.getX() + i * 14.0f + 4, b.getBottom() - hh, 7.0f, hh, 3.5f);
            }
            // the pulse runs through the title band, on the right, so it never reads as data
            juce::Path p;
            const float y0 = b.getY() + 46.0f, a = 24.0f, x0 = b.getX() + w * 0.34f, span = w * 0.42f;
            p.startNewSubPath(x0, y0);
            p.lineTo(x0 + span * 0.20f, y0);
            p.lineTo(x0 + span * 0.26f, y0 - a * 0.6f);
            p.lineTo(x0 + span * 0.31f, y0 + a * 0.7f);
            p.lineTo(x0 + span * 0.37f, y0 - a);
            p.lineTo(x0 + span * 0.43f, y0 + a * 0.35f);
            p.lineTo(x0 + span * 0.48f, y0);
            p.lineTo(b.getRight(), y0);
            glowStroke(g, p, t.accent, 2.0f, 0.45f);
            break;
        }
        case Motif::room: {  // a room in perspective, the sound reaching the listening spot
            const juce::Point<float> vp(b.getCentreX(), b.getY() + h * 0.36f);
            for (int i = -6; i <= 6; ++i) {
                g.setColour(juce::Colours::white.withAlpha(0.06f));
                g.drawLine(vp.x, vp.y, b.getCentreX() + i * w * 0.18f, b.getBottom(), 1.0f);
            }
            for (int i = 0; i < 7; ++i) {
                const float y = vp.y + 14 + i * i * h * 0.018f;
                g.setColour(juce::Colours::white.withAlpha(0.05f));
                g.drawHorizontalLine(juce::roundToInt(y), b.getX(), b.getRight());
            }
            const juce::Point<float> spot(b.getCentreX(), b.getBottom() - h * 0.16f);
            for (int i = 0; i < 6; ++i) {
                g.setColour(t.accent.withAlpha(0.32f - i * 0.05f));
                g.drawEllipse(spot.x - (40 + i * 60), spot.y - (12 + i * 18), 2 * (40 + i * 60.0f), 2 * (12 + i * 18.0f), 1.4f);
            }
            break;
        }
        case Motif::smoke: {  // rising smoke ribbons
            const juce::Colour pink(0xffff7a59);
            for (int i = 0; i < 5; ++i) {
                juce::Path p;
                const float o = i * h * 0.12f;
                p.startNewSubPath(b.getX() - 20, b.getBottom() - h * 0.05f - o * 0.6f);
                p.cubicTo(b.getX() + w * 0.25f, b.getBottom() - h * 0.3f - o, b.getX() + w * 0.3f, b.getY() + h * 0.55f - o,
                          b.getX() + w * 0.5f, b.getY() + h * 0.45f - o * 0.5f);
                p.cubicTo(b.getX() + w * 0.7f, b.getY() + h * 0.35f - o * 0.4f, b.getX() + w * 0.8f, b.getY() + h * 0.1f - o * 0.2f,
                          b.getRight() + 20, b.getY() + h * 0.05f - o * 0.2f);
                glowStroke(g, p, i % 2 ? pink : t.accent, 1.2f, 0.75f - i * 0.1f);
            }
            break;
        }
        case Motif::keys: {  // a keyboard seen from above, fading into the night
            const float kw = 34.0f, top = b.getY() + h * 0.30f;
            for (int i = 0; i * kw < w + kw; ++i) {
                const float x = b.getX() + i * kw;
                g.setColour(juce::Colours::white.withAlpha(0.05f));
                g.fillRoundedRectangle(x + 1, top, kw - 2, h * 0.7f, 4.0f);
                const int pc = i % 7;
                if (pc != 2 && pc != 6) {
                    g.setColour(juce::Colour(0xff050208).withAlpha(0.55f));
                    g.fillRoundedRectangle(x + kw * 0.68f, top, kw * 0.64f, h * 0.42f, 3.0f);
                }
            }
            juce::Path p;
            p.startNewSubPath(b.getX(), top - 6);
            p.lineTo(b.getRight(), top - 6);
            glowStroke(g, p, t.accent, 1.5f, 0.5f);
            break;
        }
        case Motif::drum: {  // a drum skin: rings from a hit point
            const juce::Point<float> c(b.getX() + w * 0.72f, b.getY() + h * 0.5f);
            for (int i = 0; i < 9; ++i) {
                const float r = 40.0f + i * 46.0f;
                g.setColour(t.accent.withAlpha(0.16f - i * 0.015f));
                g.drawEllipse(c.x - r, c.y - r, 2 * r, 2 * r, i == 0 ? 2.0f : 1.2f);
            }
            break;
        }
        case Motif::strings: {  // strings running across, one vibrating
            for (int i = 0; i < 6; ++i) {
                juce::Path p;
                const float y = b.getY() + h * (0.25f + i * 0.1f);
                p.startNewSubPath(b.getX(), y);
                for (float x = 0; x <= w; x += 8.0f)
                    p.lineTo(b.getX() + x, y + (i == 2 ? 6.0f * std::sin(x * 0.05f) * std::sin(juce::MathConstants<float>::pi * x / w) : 0.0f));
                glowStroke(g, p, t.accent, 1.0f, i == 2 ? 0.7f : 0.3f);
            }
            break;
        }
        case Motif::slices: {  // a waveform cut into slices
            const int n = static_cast<int>(w / 4);
            for (int i = 0; i < n; ++i) {
                const float u = static_cast<float>(i) / n;
                const float a = h * 0.18f * std::abs(std::sin(u * 31.0f) * std::sin(u * 7.0f + 1.0f)) + 2.0f;
                g.setColour(t.accent.withAlpha(0.18f));
                g.fillRect(b.getX() + i * 4.0f, b.getY() + h * 0.5f - a, 2.0f, 2 * a);
            }
            for (int k = 1; k < 8; ++k) {
                g.setColour(juce::Colours::white.withAlpha(0.08f));
                g.drawVerticalLine(juce::roundToInt(b.getX() + w * k / 8.0f), b.getY() + h * 0.2f, b.getY() + h * 0.8f);
            }
            break;
        }
        case Motif::scope: {  // an oscilloscope grid with a morphing wave
            for (float x = b.getX(); x < b.getRight(); x += 48.0f) {
                g.setColour(juce::Colours::white.withAlpha(0.04f));
                g.drawVerticalLine(juce::roundToInt(x), b.getY(), b.getBottom());
            }
            for (int i = 0; i < 3; ++i) {
                juce::Path p;
                const float y0 = b.getY() + h * (0.4f + i * 0.08f);
                p.startNewSubPath(b.getX(), y0);
                for (float x = 0; x <= w; x += 4.0f) {
                    const float ph = x / w * 6.2831f * (2 + i);
                    p.lineTo(b.getX() + x, y0 + 24.0f * (std::sin(ph) + (i * 0.3f) * std::sin(3 * ph)));
                }
                glowStroke(g, p, t.accent, 1.2f, 0.55f - i * 0.15f);
            }
            break;
        }
        case Motif::nebula: {  // soft clouds and a few stars
            std::mt19937 rng(11);
            std::uniform_real_distribution<float> U(0.0f, 1.0f);
            for (int i = 0; i < 6; ++i) {
                const float cx = b.getX() + w * U(rng), cy = b.getY() + h * U(rng), r = 80.0f + 140.0f * U(rng);
                g.setGradientFill(juce::ColourGradient(t.glow.withAlpha(0.14f), cx, cy, t.glow.withAlpha(0.0f), cx + r, cy, true));
                g.fillEllipse(cx - r, cy - r, 2 * r, 2 * r);
            }
            for (int i = 0; i < 70; ++i) {
                g.setColour(juce::Colours::white.withAlpha(0.15f + 0.4f * U(rng)));
                const float sz = 1.0f + 1.5f * U(rng);
                g.fillEllipse(b.getX() + w * U(rng), b.getY() + h * U(rng), sz, sz);
            }
            break;
        }
    }
}

// The full background of a plugin window
inline void paintBackdrop(juce::Graphics& g, juce::Rectangle<int> bounds, const Theme& t) {
    const auto b = bounds.toFloat();
    g.setGradientFill(juce::ColourGradient(t.from, b.getX(), b.getY(), t.to, b.getX() + b.getWidth() * 0.6f, b.getBottom(), false));
    g.fillRect(b);
    juce::ColourGradient glow(t.glow.withAlpha(0.45f), b.getCentreX(), b.getY() + b.getHeight() * 0.42f,
                              t.glow.withAlpha(0.0f), b.getCentreX() + b.getWidth() * 0.6f, b.getY() + b.getHeight() * 0.42f, true);
    g.setGradientFill(glow);
    g.fillRect(b);
    paintMotif(g, b, t);
    g.setGradientFill(juce::ColourGradient(juce::Colours::black.withAlpha(0.0f), b.getX(), b.getY() + b.getHeight() * 0.45f,
                                           juce::Colours::black.withAlpha(0.6f), b.getX(), b.getBottom(), false));
    g.fillRect(b);
    g.setTiledImageFill(grainTile(), 0, 0, 1.0f);
    g.fillRect(b);
}

// Title like the cards: small spaced capitals in the plugin's colour, then the name
inline void drawHeader(juce::Graphics& g, const juce::String& tag, const juce::String& name, const Theme& t, int x = 24, int y = 16) {
    g.setColour(t.accent);
    g.setFont(juce::FontOptions(11.5f, juce::Font::bold).withKerningFactor(0.18f));
    g.drawText(upper(tag), x, y, 400, 16, juce::Justification::left);
    g.setColour(kText);
    g.setFont(juce::FontOptions(26.0f, juce::Font::bold));
    g.drawText(name, x, y + 16, 420, 32, juce::Justification::left);
}

// Frosted glass panel
inline void fillPanel(juce::Graphics& g, juce::Rectangle<int> r, float radius = 20.0f) {
    const auto f = r.toFloat();
    g.setColour(juce::Colour(0xff050a08).withAlpha(0.45f));
    g.fillRoundedRectangle(f, radius);
    g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.08f), f.getX(), f.getY(),
                                           juce::Colours::white.withAlpha(0.025f), f.getX(), f.getBottom(), false));
    g.fillRoundedRectangle(f, radius);
    g.setColour(juce::Colours::white.withAlpha(0.13f));
    g.drawRoundedRectangle(f.reduced(0.5f), radius, 1.0f);
}

// A glowing ring like the card's dial; value in 0..1
inline void drawRing(juce::Graphics& g, juce::Point<float> c, float r, float value, const Theme& t, float thickness = 10.0f) {
    const float start = juce::MathConstants<float>::pi * 1.2f, end = juce::MathConstants<float>::pi * 2.8f;
    g.setColour(t.glow.withAlpha(0.25f));
    g.fillEllipse(c.x - r * 1.15f, c.y - r * 1.15f, r * 2.3f, r * 2.3f);
    g.setColour(juce::Colour(0xff07100c));
    g.fillEllipse(c.x - r, c.y - r, 2 * r, 2 * r);
    g.setColour(t.accent.withAlpha(0.5f));
    g.drawEllipse(c.x - r, c.y - r, 2 * r, 2 * r, 1.5f);
    juce::Path track, val;
    const float rr = r - thickness - 4;
    track.addCentredArc(c.x, c.y, rr, rr, 0.0f, start, end, true);
    g.setColour(juce::Colours::white.withAlpha(0.1f));
    g.strokePath(track, juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    const float v = juce::jlimit(0.0f, 1.0f, value);
    if (v > 0.001f) {
        val.addCentredArc(c.x, c.y, rr, rr, 0.0f, start, start + v * (end - start), true);
        glowStroke(g, val, t.accent, thickness, 1.2f);
        g.setColour(t.accent);
        g.strokePath(val, juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    g.setColour(juce::Colour(0xff0e1713));
    g.fillEllipse(c.x - rr * 0.68f, c.y - rr * 0.68f, rr * 1.36f, rr * 1.36f);
    g.setColour(juce::Colours::white.withAlpha(0.08f));
    g.drawEllipse(c.x - rr * 0.68f, c.y - rr * 0.68f, rr * 1.36f, rr * 1.36f, 1.0f);
}

// ------------------------------------------------------------------ widgets
class Look : public juce::LookAndFeel_V4 {
public:
    explicit Look(const Theme& t) : t_(t) {
        setColour(juce::Slider::rotarySliderFillColourId, t.accent);
        setColour(juce::Slider::thumbColourId, kText);
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        setColour(juce::Slider::textBoxTextColourId, kText);
        setColour(juce::Label::textColourId, kText);
        setColour(juce::TextButton::buttonColourId, juce::Colours::white.withAlpha(0.07f));
        setColour(juce::TextButton::buttonOnColourId, t.accent);
        setColour(juce::TextButton::textColourOffId, kText);
        setColour(juce::TextButton::textColourOnId, juce::Colour(0xff07100c));
        setColour(juce::ComboBox::backgroundColourId, juce::Colours::white.withAlpha(0.07f));
        setColour(juce::ComboBox::outlineColourId, juce::Colours::white.withAlpha(0.15f));
        setColour(juce::ComboBox::textColourId, kText);
        setColour(juce::ComboBox::arrowColourId, kMuted);
        setColour(juce::PopupMenu::backgroundColourId, t.from.brighter(0.15f));
        setColour(juce::PopupMenu::textColourId, kText);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, t.accent.withAlpha(0.35f));
        setColour(juce::PopupMenu::highlightedTextColourId, kText);
        setColour(juce::ToggleButton::textColourId, kText);
        setColour(juce::ToggleButton::tickColourId, t.accent);
        setColour(juce::ToggleButton::tickDisabledColourId, kMuted);
        setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        setColour(juce::TextEditor::focusedOutlineColourId, t.accent.withAlpha(0.5f));
    }

    const Theme& theme() const { return t_; }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override {
        const auto b = juce::Rectangle<int>(x, y, w, h).toFloat().reduced(8.0f);
        const float r = juce::jmin(b.getWidth(), b.getHeight()) / 2.0f;
        const auto c = b.getCentre();
        const float a = start + pos * (end - start);
        juce::Path track, value;
        track.addCentredArc(c.x, c.y, r - 3, r - 3, 0.0f, start, end, true);
        value.addCentredArc(c.x, c.y, r - 3, r - 3, 0.0f, start, a, true);
        g.setColour(juce::Colours::white.withAlpha(0.1f));
        g.strokePath(track, juce::PathStrokeType(5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        glowStroke(g, value, t_.accent, 5.0f, 0.9f);
        g.setColour(t_.accent);
        g.strokePath(value, juce::PathStrokeType(5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const float ir = r - 12;
        juce::ColourGradient disc(juce::Colour(0xff2a3b34).interpolatedWith(t_.to, 0.25f), c.x - ir * 0.4f, c.y - ir * 0.5f,
                                  juce::Colour(0xff070d0a), c.x + ir, c.y + ir, true);
        g.setGradientFill(disc);
        g.fillEllipse(c.x - ir, c.y - ir, 2 * ir, 2 * ir);
        g.setColour(juce::Colours::white.withAlpha(0.1f));
        g.drawEllipse(c.x - ir, c.y - ir, 2 * ir, 2 * ir, 1.0f);
        const float len = ir - 7;
        const juce::Point<float> tip(c.x + len * std::sin(a), c.y - len * std::cos(a));
        g.setColour(t_.accent);
        g.drawLine(c.x + (len * 0.35f) * std::sin(a), c.y - (len * 0.35f) * std::cos(a), tip.x, tip.y, 3.5f);
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override {
        const auto f = b.getLocalBounds().toFloat().reduced(0.5f);
        const float rad = f.getHeight() / 2.0f;
        const bool primary = b.getToggleState() || b.getProperties()["primary"];
        if (primary) {
            g.setColour(t_.glow.withAlpha(0.35f));
            g.fillRoundedRectangle(f.expanded(2.0f), rad + 2);
            g.setColour(down ? t_.accent.darker(0.2f) : over ? t_.accent.brighter(0.15f) : t_.accent);
            g.fillRoundedRectangle(f, rad);
        } else {
            g.setColour(juce::Colours::white.withAlpha(down ? 0.16f : over ? 0.12f : 0.07f));
            g.fillRoundedRectangle(f, rad);
            g.setColour(juce::Colours::white.withAlpha(0.18f));
            g.drawRoundedRectangle(f, rad, 1.0f);
        }
    }

    void drawButtonText(juce::Graphics& g, juce::TextButton& b, bool, bool) override {
        const bool primary = b.getToggleState() || b.getProperties()["primary"];
        g.setColour(primary ? juce::Colour(0xff07100c) : (b.isEnabled() ? kText : kFaint));
        const bool compact = b.getProperties()["compact"];  // small pills in a dense row
        g.setFont(juce::FontOptions(compact ? 12.5f : 14.0f, juce::Font::bold));
        g.drawFittedText(b.getButtonText(), b.getLocalBounds().reduced(compact ? 6 : 12, 0), juce::Justification::centred, 1);
    }

    void drawComboBox(juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox&) override {
        const auto f = juce::Rectangle<float>(0, 0, static_cast<float>(w), static_cast<float>(h)).reduced(0.5f);
        g.setColour(juce::Colours::white.withAlpha(0.07f));
        g.fillRoundedRectangle(f, f.getHeight() / 2);
        g.setColour(juce::Colours::white.withAlpha(0.18f));
        g.drawRoundedRectangle(f, f.getHeight() / 2, 1.0f);
        juce::Path arrow;
        const float ax = static_cast<float>(w) - 20.0f, ay = static_cast<float>(h) / 2.0f;
        arrow.startNewSubPath(ax - 4, ay - 2);
        arrow.lineTo(ax, ay + 2);
        arrow.lineTo(ax + 4, ay - 2);
        g.setColour(kMuted);
        g.strokePath(arrow, juce::PathStrokeType(1.6f));
    }

    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override {
        label.setBounds(14, 1, box.getWidth() - 36, box.getHeight() - 2);
        label.setFont(juce::FontOptions(14.0f));
    }

    juce::Font getLabelFont(juce::Label& l) override { return l.getFont(); }

private:
    Theme t_;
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
        label.setText(upper(tr(text)), juce::dontSendNotification);
        label.setJustificationType(juce::Justification::centred);
        label.setColour(juce::Label::textColourId, kMuted);
        label.setFont(juce::FontOptions(11.0f, juce::Font::bold).withKerningFactor(0.12f));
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
