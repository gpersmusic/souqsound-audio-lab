#include "PluginEditor.h"

using namespace souqui;

namespace {
const juce::Colour kAccent = kVocalTheme.accent;
const char* kNotes[] = {"Do", "Do#", "Ré", "Mib", "Mi", "Fa", "Fa#", "Sol", "Lab", "La", "Sib", "Si"};
const char* kScaleNames[] = {"chromatique", "majeur", "mineur", "mineur harmonique", "hijaz", "pentatonique mineur"};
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

// why a style suits the voice, in a few words
juce::String why(const souq::VocalProfile& p, int style) {
    juce::StringArray w;
    const bool sung = p.sustainSeconds > 0.35, rapped = p.sustainSeconds < 0.2;
    if (style == 6 && p.scale == souq::Scale::hijaz) w.add(tr("couleur hijaz dans ta mélodie"));
    if (style == 4 && p.scale == souq::Scale::major) w.add(tr("mélodie en majeur"));
    if ((style == 0 || style == 5 || style == 1) && (p.scale == souq::Scale::minor || p.scale == souq::Scale::harmonicMinor)) w.add(tr("mélodie en mineur"));
    if ((style == 4 || style == 5 || style == 0) && sung) w.add(tr("notes tenues"));
    if ((style == 2 || style == 3 || style == 1) && rapped) w.add(tr("phrasé court, rappé"));
    if ((style == 3 || style == 1) && p.driftCents > 18) w.add(tr("la justesse a besoin d'aide"));
    if (style == 4 && p.driftCents < 12) w.add(tr("voix déjà juste"));
    if (p.highMidi - p.lowMidi > 12 && (style == 4 || style == 5)) w.add(tr("grande tessiture"));
    if (w.isEmpty()) w.add(tr(kBlurbs[style]).upToFirstOccurrenceOf(":", false, false));
    return w.joinIntoString(", ");
}
}  // namespace

// ------------------------------------------------------------------ suggestion card
void SuggestionCard::set(int style, double match, juce::String why, bool current) {
    style_ = style;
    match_ = match;
    why_ = std::move(why);
    current_ = current;
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    repaint();
}

void SuggestionCard::paint(juce::Graphics& g) {
    if (style_ < 0) return;
    const auto r = getLocalBounds().toFloat().reduced(1.0f);
    g.setColour(juce::Colours::white.withAlpha(hover_ ? 0.09f : 0.05f));
    g.fillRoundedRectangle(r, 16.0f);
    g.setColour(current_ ? kAccent : juce::Colours::white.withAlpha(hover_ ? 0.3f : 0.12f));
    g.drawRoundedRectangle(r, 16.0f, current_ ? 2.0f : 1.0f);
    auto a = getLocalBounds().reduced(14, 12);
    g.setColour(kAccent);
    g.setFont(juce::FontOptions(26.0f, juce::Font::bold));
    g.drawText(juce::String(juce::roundToInt(match_ * 100)) + " %", a.removeFromTop(30), juce::Justification::left);
    g.setColour(kText);
    g.setFont(juce::FontOptions(16.0f, juce::Font::bold));
    g.drawText(juce::String::fromUTF8(souq::kVocalStyles[static_cast<size_t>(style_)].name), a.removeFromTop(22), juce::Justification::left);
    g.setColour(kMuted);
    g.setFont(juce::FontOptions(12.0f));
    g.drawFittedText(why_, a.removeFromTop(48), juce::Justification::topLeft, 3);
    g.setColour(current_ ? kAccent : kFaint);
    g.setFont(juce::FontOptions(11.0f, juce::Font::bold).withKerningFactor(0.1f));
    g.drawText(current_ ? tr("APPLIQUÉ") : tr("APPLIQUER"), a, juce::Justification::bottomLeft);
}

// ------------------------------------------------------------------ editor
VocalEditor::VocalEditor(VocalProcessor& p) : AudioProcessorEditor(&p), proc_(p) {
    setLookAndFeel(&look_);
    learn_.getProperties().set("primary", true);
    learn_.onClick = [this] {
        if (proc_.learning) {
            proc_.finishLearn();
            showProfile();
        } else {
            proc_.startLearn();
            heard_ = {};
            for (auto& c : cards_) c.clear();
        }
    };
    addAndMakeVisible(learn_);
    for (size_t i = 0; i < cards_.size(); ++i) {
        cards_[i].onClick = [this, i] {
            proc_.applySuggestion(cards_[i].style());
        };
        addAndMakeVisible(cards_[i]);
    }
    for (size_t i = 0; i < souq::kVocalStyles.size(); ++i) {
        auto* b = styles_.add(new juce::TextButton(juce::String::fromUTF8(souq::kVocalStyles[i].name)));
        b->onClick = [this, i] {
            if (proc_.profile.valid) {
                proc_.applySuggestion(static_cast<int>(i));  // keeps the key learnt from the voice
            } else {
                auto* prm = proc_.params.getParameter("style");
                prm->setValueNotifyingHost(prm->convertTo0to1(static_cast<float>(i)));
            }
        };
        b->getProperties().set("compact", true);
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
    if (proc_.profile.valid) showProfile();
    addChildComponent(gate_);
    setSize(940, 608);
    startTimerHz(20);
}

VocalEditor::~VocalEditor() {
    stopTimer();
    setLookAndFeel(nullptr);
}

void VocalEditor::showProfile() {
    const auto& p = proc_.profile;
    if (!p.valid) {
        heard_ = tr("Pas assez de voix entendue : relance l'écoute et chante ou rappe au moins quelques secondes.");
        for (auto& c : cards_) c.clear();
        repaint();
        return;
    }
    heard_ = tr(kNotes[p.key]) + " " + tr(kScaleNames[static_cast<int>(p.scale)]) + tr(" · tessiture ") + noteName(p.lowMidi)
           + tr(" à ") + noteName(p.highMidi);
    const int current = static_cast<int>(proc_.params.getRawParameterValue("style")->load());
    for (size_t i = 0; i < cards_.size(); ++i) {
        const int st = p.best[i];
        cards_[i].set(st, p.styleMatch[static_cast<size_t>(st)], why(p, st), st == current);
    }
    repaint();
}

void VocalEditor::timerCallback() {
    hz_ = proc_.detectedHz;
    target_ = proc_.targetMidi;
    cents_ = proc_.cents;
    const bool learning = proc_.learning;
    progress_ = proc_.learnProgress;
    if (learning && progress_ >= 1.0f) {  // heard enough: analyse and propose
        proc_.finishLearn();
        showProfile();
    }
    if (learning != learning_ || learn_.getButtonText().isEmpty()) {
        learning_ = proc_.learning;
        learn_.setButtonText(learning_ ? tr("Analyser maintenant") : (proc_.profile.valid ? tr("Réécouter ma voix") : tr("Écouter ma voix")));
    }
    const int st = static_cast<int>(proc_.params.getRawParameterValue("style")->load());
    if (st != style_) {
        style_ = st;
        for (int i = 0; i < styles_.size(); ++i) styles_[i]->setToggleState(i == st, juce::dontSendNotification);
        if (proc_.profile.valid) showProfile();
        repaint();
    }
    tempo_.setText(tr("Delay calé sur le tempo de ta session : ") + juce::String(juce::roundToInt(proc_.bpm.load())) + " BPM", juce::dontSendNotification);
    repaint(pitchArea());
    if (learning_) repaint(learnArea());
}

void VocalEditor::paint(juce::Graphics& g) {
    paintBackdrop(g, getLocalBounds(), kVocalTheme);
    drawHeader(g, tr("Chaîne vocale"), "SouqSound Vocal Styles", kVocalTheme);

    // ---- Learn
    const auto la = learnArea();
    fillPanel(g, la);
    auto r = la.reduced(18, 14);
    g.setColour(kMuted);
    g.setFont(juce::FontOptions(11.0f, juce::Font::bold).withKerningFactor(0.12f));
    g.drawText(tr("LEARN · ÉCOUTE TA VOIX"), r.removeFromTop(18), juce::Justification::left);
    const auto c = juce::Point<float>(static_cast<float>(la.getCentreX()), static_cast<float>(la.getY() + 120));
    drawRing(g, c, 62.0f, learning_ ? progress_ : (proc_.profile.valid ? 1.0f : 0.0f), kVocalTheme, 8.0f);
    g.setColour(kText);
    g.setFont(juce::FontOptions(24.0f, juce::Font::bold));
    const juce::String big = learning_ ? juce::String(juce::roundToInt(progress_ * 100)) + " %"
                                       : (proc_.profile.valid ? tr(kNotes[proc_.profile.key]) : juce::String("?"));
    g.drawText(big, juce::Rectangle<float>(c.x - 60, c.y - 16, 120, 30), juce::Justification::centred);
    g.setColour(kMuted);
    g.setFont(juce::FontOptions(12.5f));
    const auto text = juce::Rectangle<int>(la.getX() + 18, la.getY() + 196, la.getWidth() - 36, 44);
    if (learning_) {
        g.drawFittedText(tr("Lance la lecture de ta piste voix (ou chante) : j'écoute la tonalité, la tessiture et le timbre."), text,
                         juce::Justification::centredTop, 3);
    } else if (heard_.isNotEmpty()) {
        g.setColour(kText);
        g.drawFittedText(heard_, text, juce::Justification::centredTop, 3);
    } else {
        g.drawFittedText(tr("Fais écouter ta voix quelques secondes : je te propose les styles qui lui vont, déjà réglés dans ta tonalité."),
                         text, juce::Justification::centredTop, 3);
    }

    // ---- suggestions
    const auto sa = suggestArea();
    fillPanel(g, sa);
    g.setColour(kMuted);
    g.setFont(juce::FontOptions(11.0f, juce::Font::bold).withKerningFactor(0.12f));
    g.drawText(tr("STYLES PROPOSÉS POUR TA VOIX"), sa.getX() + 18, sa.getY() + 12, 400, 18, juce::Justification::left);
    if (cards_[0].style() < 0) {
        g.setColour(kFaint);
        g.setFont(juce::FontOptions(13.0f));
        g.drawFittedText(tr("Clique sur « Écouter ma voix » : les trois styles qui te vont le mieux apparaîtront ici. "
                            "Tu peux aussi choisir directement un style ci-dessous."),
                         sa.reduced(30, 50), juce::Justification::centred, 3);
    }

    fillPanel(g, knobArea());
    if (style_ >= 0) {
        g.setColour(kMuted);
        g.setFont(juce::FontOptions(12.0f));
        g.drawText(tr(kBlurbs[style_]), knobArea().getX() + 16, knobArea().getY() + 10, 540, 18, juce::Justification::left);
    }

    // ---- pitch
    const auto area = pitchArea();
    fillPanel(g, area);
    auto pr = area.reduced(18, 12);
    g.setColour(kMuted);
    g.setFont(juce::FontOptions(11.0f, juce::Font::bold).withKerningFactor(0.12f));
    g.drawText(tr("JUSTESSE EN DIRECT"), pr.removeFromTop(18), juce::Justification::left);
    const bool voiced = hz_ > 0;
    const double midi = voiced ? souq::hzToMidi(hz_) : 0.0;
    g.setColour(voiced ? kText : kFaint);
    g.setFont(juce::FontOptions(40.0f, juce::Font::bold));
    g.drawText(target_ > 0 ? noteName(target_) : (voiced ? noteName(midi) : juce::String("--")), pr.removeFromTop(56), juce::Justification::centred);
    // the correction as a bar: centre = in tune
    auto bar = pr.removeFromTop(14).reduced(20, 3).toFloat();
    g.setColour(juce::Colours::white.withAlpha(0.08f));
    g.fillRoundedRectangle(bar, 4.0f);
    const float v = juce::jlimit(-100.0f, 100.0f, cents_) / 100.0f;
    const float mid = bar.getCentreX(), w = bar.getWidth() * 0.5f * std::abs(v);
    g.setColour(kAccent);
    g.fillRoundedRectangle(v >= 0 ? juce::Rectangle<float>(mid, bar.getY(), w, bar.getHeight())
                                  : juce::Rectangle<float>(mid - w, bar.getY(), w, bar.getHeight()), 4.0f);
    g.setColour(kText);
    g.fillRect(juce::Rectangle<float>(mid - 1, bar.getY() - 3, 2, bar.getHeight() + 6));
    g.setColour(kMuted);
    g.setFont(juce::FontOptions(12.5f));
    pr.removeFromTop(8);
    g.drawText(voiced ? juce::String(juce::roundToInt(cents_)) + tr(" cents corrigés · voix ") + juce::String(hz_, 1) + " Hz"
                      : tr("En attente d'une voix…"),
               pr.removeFromTop(20), juce::Justification::centred);
}

void VocalEditor::resized() {
    gate_.setBounds(getLocalBounds());
    gate_.toFront(false);
    const auto la = learnArea();
    learn_.setBounds(la.getX() + 40, la.getBottom() - 56, la.getWidth() - 80, 40);

    auto sa = suggestArea().reduced(16, 0);
    sa.removeFromTop(36);
    sa.removeFromBottom(14);
    const int cw = (sa.getWidth() - 2 * 10) / 3;
    for (auto& c : cards_) {
        c.setBounds(sa.removeFromLeft(cw));
        sa.removeFromLeft(10);
    }

    // Pills sized to their names so none is cut.
    auto row = juce::Rectangle<int>(345, 272, 575, 32);
    const juce::Font pillFont(juce::FontOptions(12.5f, juce::Font::bold));
    std::vector<float> tw;
    float total = 0;
    for (auto* b : styles_) {
        juce::GlyphArrangement ga;
        ga.addLineOfText(pillFont, b->getButtonText(), 0, 0);
        tw.push_back(ga.getBoundingBox(0, -1, true).getWidth() + 14.0f);
        total += tw.back();
    }
    const float scale = static_cast<float>(row.getWidth() - 6 * (styles_.size() - 1)) / total;
    for (int i = 0; i < styles_.size(); ++i) {
        styles_[i]->setBounds(row.removeFromLeft(i == styles_.size() - 1 ? row.getWidth() : juce::roundToInt(tw[static_cast<size_t>(i)] * scale)));
        row.removeFromLeft(6);
    }

    auto right = knobArea().reduced(16, 10);
    right.removeFromTop(22);
    auto combos = right.removeFromTop(48);
    auto k = combos.removeFromLeft(130);
    keyL_.setBounds(k.removeFromTop(16));
    key_.setBounds(k.removeFromTop(28));
    combos.removeFromLeft(12);
    auto s = combos.removeFromLeft(220);
    scaleL_.setBounds(s.removeFromTop(16));
    scale_.setBounds(s.removeFromTop(28));
    right.removeFromTop(6);
    const int kw = right.getWidth() / 4;
    auto r1 = right.removeFromTop(92), r2 = right.removeFromTop(92);
    for (size_t i = 0; i < knobs_.size(); ++i) {
        auto& rowArea = i < 4 ? r1 : r2;
        knobs_[i].place(rowArea.removeFromLeft(kw).reduced(10, 0));
    }
    tempo_.setBounds(360, 588, 560, 18);
}
