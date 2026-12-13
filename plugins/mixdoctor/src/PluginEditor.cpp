#include "PluginEditor.h"

using namespace souqui;

namespace {
const juce::Colour kAccent = kDoctorTheme.accent;

juce::String title(const std::string& t) {
    if (t == "boom") return tr("Basses qui débordent");
    if (t == "mud") return tr("Bas-médiums boueux");
    if (t == "boxy") return tr("Médiums qui sonnent en boîte");
    if (t == "harsh") return tr("Haut-médiums durs");
    if (t == "dull") return tr("Aigus ternes");
    if (t == "rumble") return tr("Grondement sous 20 Hz");
    if (t == "wide_low_end") return tr("Grave pas centré");
    if (t == "phase") return tr("Passages en opposition de phase");
    if (t == "dc_offset") return tr("Décalage DC");
    if (t == "clipping") return tr("Saturation numérique");
    if (t == "over_compression") return tr("Mix déjà très limité");
    return juce::String(t);
}

juce::String hz(double f) { return f >= 1000 ? juce::String(f / 1000.0, f >= 10000 ? 0 : 1) + " kHz" : juce::String(juce::roundToInt(f)) + " Hz"; }

juce::String detail(const souq::MixIssue& i) {
    const auto& c = i.correction;
    const auto d1 = [](double v) { return juce::String(v, 1); };
    const std::string& t = i.type;
    if (t == "boom" || t == "mud" || t == "boxy" || t == "harsh")
        return tr("Vers ") + hz(c.freqHz) + tr(", +") + d1(i.measured) + tr(" dB au-dessus de la tendance du mix. Correction : cloche ") + d1(c.gainDb) + tr(" dB à ") + hz(c.freqHz) + ".";
    if (t == "dull")
        return tr("Entre 8 et 12,5 kHz, ") + d1(-i.measured) + tr(" dB sous la pente du mix. Correction : plateau +") + d1(c.gainDb) + tr(" dB dès 10 kHz.");
    if (t == "rumble")
        return tr("Sous 20 Hz : ") + d1(i.measured) + tr(" dB de l'énergie totale, inaudible mais gourmand. Correction : coupe-bas 20 Hz.");
    if (t == "wide_low_end")
        return tr("Corrélation sous 150 Hz : ") + juce::String(i.measured, 2) + tr(". Correction : basses en mono sous 120 Hz.");
    if (t == "phase")
        return d1(i.measured) + tr(" % du morceau s'annule en mono. À corriger sur la piste en cause dans la session.");
    if (t == "dc_offset") return tr("Décalage de ") + d1(i.measured) + tr(" dBFS. Correction : coupe-bas 5 Hz.");
    if (t == "clipping")
        return juce::String(juce::roundToInt(i.measured)) + tr(" passages écrêtés. Réexporte le mix avec le master plus bas (crêtes vers -6 dBFS).");
    if (t == "over_compression")
        return tr("PLR ") + d1(i.measured) + tr(" dB. Retire le limiteur du bus mix avant le mastering.");
    return {};
}

juce::Colour severityColour(souq::Severity s) {
    return s == souq::Severity::high ? kBad : s == souq::Severity::medium ? kWarn : kAccent;
}
constexpr int kRowH = 62;
} // namespace

DoctorEditor::DoctorEditor(DoctorProcessor& p) : AudioProcessorEditor(&p), proc_(p) {
    setLookAndFeel(&look_);
    analyse_.setButtonText(tr("Analyser"));
    analyse_.getProperties().set("primary", true);
    analyse_.onClick = [this] {
        if (proc_.analysing()) proc_.stopAnalysis();
        else proc_.startAnalysis();
        shownKey_ = {};
    };
    addAndMakeVisible(analyse_);
    correct_.setButtonText(tr("Appliquer les corrections"));
    addAndMakeVisible(correct_);
    correctA_ = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.params, "correct", correct_);
    allOn_.setButtonText(tr("Tout corriger"));
    allOff_.setButtonText(tr("Rien"));
    allOn_.onClick = [this] { proc_.setAllEnabled(true); shownKey_ = {}; };
    allOff_.onClick = [this] { proc_.setAllEnabled(false); shownKey_ = {}; };
    addAndMakeVisible(allOn_);
    addAndMakeVisible(allOff_);
    status_.setColour(juce::Label::textColourId, kMuted);
    status_.setFont(juce::FontOptions(13.0f));
    addAndMakeVisible(status_);
    addChildComponent(gate_);
    setSize(940, 600);
    timerCallback();
    startTimerHz(10);
}

DoctorEditor::~DoctorEditor() {
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::Rectangle<int> DoctorEditor::spectrumArea() const { return {20, 150, 520, 380}; }
juce::Rectangle<int> DoctorEditor::findingsArea() const { return {556, 150, 364, 380}; }

void DoctorEditor::timerCallback() {
    snap_ = proc_.snapshot();
    const bool on = proc_.analysing();
    analyse_.setButtonText(on ? tr("Arrêter l'analyse") : tr("Analyser"));
    const int secs = juce::roundToInt(on ? proc_.analysedSeconds() : snap_.measurements.seconds);
    const auto t = juce::String(secs / 60) + ":" + juce::String(secs % 60).paddedLeft('0', 2);
    if (on) status_.setText(tr("Analyse en cours : ") + t + tr(" écoutées. Laisse jouer tout le morceau, puis arrête l'analyse."), juce::dontSendNotification);
    else if (snap_.valid) status_.setText(tr("Diagnostic sur ") + t + tr(" de musique. Active les corrections voulues, compare avec « Appliquer les corrections »."), juce::dontSendNotification);
    else status_.setText(tr("Place le plugin sur le bus master, clique sur « Analyser » et lance la lecture."), juce::dontSendNotification);
    syncFindings();
    repaint();
}

void DoctorEditor::syncFindings() {
    juce::String key = proc_.analysing() ? "A" : "S";
    for (const auto& f : snap_.findings) key << f.issue.type << (f.enabled ? "1" : "0");
    if (key == shownKey_) return;
    shownKey_ = key;
    toggles_.clear();
    auto area = findingsArea().reduced(12).withTrimmedTop(34);
    for (size_t i = 0; i < snap_.findings.size(); ++i) {
        const auto& f = snap_.findings[i];
        auto* b = toggles_.add(new juce::ToggleButton(tr("Corriger")));
        const auto row = area.removeFromTop(kRowH);
        b->setBounds(row.getRight() - 92, row.getY() + 2, 92, 22);
        b->setToggleState(f.enabled, juce::dontSendNotification);
        const bool can = f.issue.correction.type != souq::CorrectionType::none && !proc_.analysing();
        b->setEnabled(can);
        b->setVisible(f.issue.correction.type != souq::CorrectionType::none && row.getBottom() <= findingsArea().getBottom());
        const int idx = static_cast<int>(i);
        b->onClick = [this, idx, b] { proc_.setFindingEnabled(idx, b->getToggleState()); shownKey_ = {}; };
        addAndMakeVisible(b);
    }
}

void DoctorEditor::paint(juce::Graphics& g) {
    paintBackdrop(g, getLocalBounds(), kDoctorTheme);
    drawHeader(g, tr("Diagnostic du mix"), "SouqSound Mix Doctor", kDoctorTheme);

    // metric tiles
    const auto& m = snap_.measurements;
    auto opt = [](const std::optional<double>& v) { return v ? *v : NAN; };
    struct Tile { const char* label; juce::String value; bool warn; };
    const Tile tiles[] = {
        {"Intégré", fmt(opt(m.integratedLufs), "LUFS"), false},
        {"Plage (LRA)", fmt(opt(m.loudnessRangeLu), "LU"), m.loudnessRangeLu && *m.loudnessRangeLu < 4},
        {"True peak", fmt(opt(m.truePeakDbtp), "dBTP"), m.truePeakDbtp && *m.truePeakDbtp > -0.1},
        {"PLR", fmt(opt(m.plrDb), "dB"), m.plrDb && *m.plrDb < 8},
        {"Corrélation", m.correlation ? juce::String(*m.correlation, 2) : juce::String("--"), m.correlation && *m.correlation < 0.2},
        {"Grave < 150 Hz", m.lowBandCorrelation ? juce::String(*m.lowBandCorrelation, 2) : juce::String("--"), m.lowBandCorrelation && *m.lowBandCorrelation < 0.5},
    };
    auto row = juce::Rectangle<int>(20, 76, 900, 62);
    const int w = (row.getWidth() - 5 * 10) / 6;
    for (const auto& t : tiles) {
        auto r = row.removeFromLeft(w);
        row.removeFromLeft(10);
        fillPanel(g, r);
        g.setColour(kMuted);
        g.setFont(juce::FontOptions(12.0f));
        g.drawText(tr(t.label), r.reduced(12, 8).removeFromTop(16), juce::Justification::left);
        g.setColour(t.warn ? kWarn : kText);
        g.setFont(juce::FontOptions(19.0f, juce::Font::bold));
        g.drawText(t.value, r.reduced(12, 8).withTrimmedTop(20), juce::Justification::left);
    }
    paintSpectrum(g, spectrumArea());
    paintFindings(g, findingsArea());
}

void DoctorEditor::paintSpectrum(juce::Graphics& g, juce::Rectangle<int> area) {
    fillPanel(g, area);
    auto r = area.reduced(14);
    g.setColour(kText);
    g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    g.drawText(tr("Spectre et tendance du mix"), r.removeFromTop(22), juce::Justification::left);
    auto plot = r.withTrimmedBottom(18).toFloat();
    const auto& c = snap_.measurements.bandCentersHz;
    const auto& lv = snap_.measurements.bandLevelsDbfs;
    const auto& tr_ = snap_.diagnosis.trendDbfs;
    auto xOf = [&](double f) { return plot.getX() + plot.getWidth() * static_cast<float>(std::log(f / 20.0) / std::log(1000.0)); };
    // grid
    g.setFont(juce::FontOptions(11.0f));
    for (double f : {50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0}) {
        const float x = xOf(f);
        g.setColour(kLine);
        g.drawVerticalLine(juce::roundToInt(x), plot.getY(), plot.getBottom());
        g.setColour(kFaint);
        g.drawText(hz(f), juce::Rectangle<float>(x - 30, plot.getBottom() + 2, 60, 14), juce::Justification::centred);
    }
    double hi = -1e9;
    for (const auto& v : lv) if (v) hi = std::max(hi, *v);
    if (hi < -1e8) {
        g.setColour(kFaint);
        g.drawText(tr("Le spectre apparaît après quelques secondes d'analyse."), plot, juce::Justification::centred);
        return;
    }
    const double top = std::ceil(hi / 6.0) * 6.0 + 3.0, range = 60.0;
    auto yOf = [&](double db) { return plot.getY() + plot.getHeight() * static_cast<float>(juce::jlimit(0.0, 1.0, (top - db) / range)); };
    // regions where the mix sits above its trend
    for (size_t i = 0; i < c.size() && i < lv.size() && i < tr_.size(); ++i)
        if (lv[i] && tr_[i] && *lv[i] - *tr_[i] > 2.0) {
            const float x0 = xOf(c[i] / std::pow(2.0, 1.0 / 12.0)), x1 = xOf(c[i] * std::pow(2.0, 1.0 / 12.0));
            g.setColour(kWarn.withAlpha(0.16f));
            g.fillRect(juce::Rectangle<float>(x0, yOf(*lv[i]), x1 - x0, yOf(*tr_[i]) - yOf(*lv[i])));
        }
    juce::Path level, trend;
    bool l0 = false, t0 = false;
    for (size_t i = 0; i < c.size(); ++i) {
        if (i < lv.size() && lv[i]) { const auto pt = juce::Point<float>(xOf(c[i]), yOf(*lv[i])); if (!l0) level.startNewSubPath(pt); else level.lineTo(pt); l0 = true; }
        if (i < tr_.size() && tr_[i]) { const auto pt = juce::Point<float>(xOf(c[i]), yOf(*tr_[i])); if (!t0) trend.startNewSubPath(pt); else trend.lineTo(pt); t0 = true; }
    }
    g.setColour(kAccent);
    g.strokePath(level, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    juce::Path dashed;
    const float dash[] = {6.0f, 5.0f};
    juce::PathStrokeType(1.6f).createDashedStroke(dashed, trend, dash, 2);
    g.setColour(kText.withAlpha(0.7f));
    g.fillPath(dashed);
    g.setColour(kMuted);
    g.setFont(juce::FontOptions(11.0f));
    g.drawText(tr("— mix   - - tendance   zones orange : au-dessus de la tendance"), area.reduced(14).removeFromTop(22), juce::Justification::right);
}

void DoctorEditor::paintFindings(juce::Graphics& g, juce::Rectangle<int> area) {
    fillPanel(g, area);
    auto r = area.reduced(12);
    g.setColour(kText);
    g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    g.drawText(tr("Diagnostic"), r.removeFromTop(22), juce::Justification::left);
    r.removeFromTop(12);
    if (!snap_.valid) {
        g.setColour(kFaint);
        g.setFont(juce::FontOptions(13.0f));
        g.drawFittedText(tr("Aucun diagnostic pour l'instant."), r, juce::Justification::centredTop, 3);
        return;
    }
    if (snap_.findings.empty()) {
        g.setColour(kAccent);
        g.setFont(juce::FontOptions(14.0f));
        g.drawFittedText(tr("Aucun problème détecté par les règles du Lab. Ton mix est prêt pour le mastering."), r, juce::Justification::centredTop, 3);
        return;
    }
    for (const auto& f : snap_.findings) {
        auto row = r.removeFromTop(kRowH);
        if (row.getBottom() > area.getBottom()) break;
        g.setColour(severityColour(f.issue.severity));
        g.fillEllipse(static_cast<float>(row.getX()), static_cast<float>(row.getY() + 6), 9.0f, 9.0f);
        g.setColour(kText);
        g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        g.drawText(title(f.issue.type), row.getX() + 16, row.getY(), row.getWidth() - 110, 20, juce::Justification::left);
        g.setColour(kMuted);
        g.setFont(juce::FontOptions(12.0f));
        g.drawFittedText(detail(f.issue), juce::Rectangle<int>(row.getX() + 16, row.getY() + 21, row.getWidth() - 16, kRowH - 24), juce::Justification::topLeft, 3);
    }
}

void DoctorEditor::resized() {
    gate_.setBounds(getLocalBounds());
    gate_.toFront(false);
    auto top = juce::Rectangle<int>(20, 24, 900, 36);
    analyse_.setBounds(top.removeFromRight(170));
    top.removeFromRight(16);
    correct_.setBounds(top.removeFromRight(220));
    auto bottom = juce::Rectangle<int>(20, 542, 900, 40);
    allOff_.setBounds(bottom.removeFromRight(70).reduced(0, 6));
    bottom.removeFromRight(8);
    allOn_.setBounds(bottom.removeFromRight(120).reduced(0, 6));
    status_.setBounds(bottom);
    shownKey_ = {};
}
