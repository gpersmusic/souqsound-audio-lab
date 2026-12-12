#include "PluginEditor.h"

namespace {
const juce::Colour kBg{0xff0b1512}, kPanel{0xff12211c}, kEmerald{0xff10b981}, kText{0xffe6f4ef},
    kMuted{0xff8fb3a6};

juce::String fmt(float v, const char* unit) {
    return std::isfinite(v) ? juce::String(v, 1) + " " + unit : juce::String("--");
}
} // namespace

MasterEditor::MasterEditor(MasterProcessor& p) : AudioProcessorEditor(&p), proc_(p) {
    for (const auto& name : p.params.getParameter("profile")->getAllValueStrings()) profile_.addItem(name, profile_.getNumItems() + 1);
    addAndMakeVisible(profile_);
    profileA_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.params, "profile", profile_);

    auto knob = [&](juce::Slider& s, juce::Label& l, const char* text, const char* id,
                    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>& a) {
        s.setSliderStyle(juce::Slider::RotaryVerticalDrag);
        s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
        s.setColour(juce::Slider::rotarySliderFillColourId, kEmerald);
        l.setText(text, juce::dontSendNotification);
        l.setJustificationType(juce::Justification::centred);
        l.setColour(juce::Label::textColourId, kMuted);
        addAndMakeVisible(s);
        addAndMakeVisible(l);
        a = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.params, id, s);
    };
    knob(input_, inputLabel_, "Input", "input", inputA_);
    knob(glue_, glueLabel_, "Glue", "glue", glueA_);
    knob(output_, outputLabel_, "Output", "output", outputA_);
    addAndMakeVisible(bypass_);
    bypassA_ = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.params, "bypass", bypass_);
    addAndMakeVisible(resetMeters_);
    resetMeters_.onClick = [this] { proc_.resetRequested = true; };

    setSize(560, 340);
    startTimerHz(15);
}

MasterEditor::~MasterEditor() { stopTimer(); }

void MasterEditor::timerCallback() {
    m_ = proc_.meters.momentary;
    s_ = proc_.meters.shortTerm;
    i_ = proc_.meters.integrated;
    tp_ = proc_.meters.truePeak;
    gr_ = proc_.meters.gainReduction;
    repaint(getLocalBounds().removeFromRight(220));
}

void MasterEditor::paint(juce::Graphics& g) {
    g.fillAll(kBg);
    g.setColour(kText);
    g.setFont(juce::FontOptions(20.0f, juce::Font::bold));
    g.drawText("SouqSound Master", 20, 12, 300, 28, juce::Justification::left);

    auto meters = getLocalBounds().removeFromRight(220).reduced(16, 52);
    g.setColour(kPanel);
    g.fillRoundedRectangle(meters.toFloat(), 10.0f);
    const std::pair<const char*, juce::String> rows[] = {
        {"Momentary", fmt(m_, "LUFS")}, {"Short-term", fmt(s_, "LUFS")}, {"Integrated", fmt(i_, "LUFS")},
        {"True peak", fmt(tp_, "dBTP")}, {"Compression", juce::String(gr_, 1) + " dB"}};
    auto r = meters.reduced(14, 10);
    const int h = r.getHeight() / 5;
    for (const auto& [label, value] : rows) {
        auto row = r.removeFromTop(h);
        g.setColour(kMuted);
        g.setFont(juce::FontOptions(13.0f));
        g.drawText(label, row.removeFromLeft(90), juce::Justification::centredLeft);
        g.setColour(juce::String(label) == "True peak" && tp_ > -1.0f ? juce::Colours::orange : kText);
        g.setFont(juce::FontOptions(16.0f, juce::Font::bold));
        g.drawText(value, row, juce::Justification::centredRight);
    }
}

void MasterEditor::resized() {
    auto area = getLocalBounds().withTrimmedRight(220).reduced(20);
    area.removeFromTop(36);
    profile_.setBounds(area.removeFromTop(28));
    area.removeFromTop(16);
    auto knobs = area.removeFromTop(150);
    const int w = knobs.getWidth() / 3;
    const std::pair<juce::Slider*, juce::Label*> pairs[] = {
        {&input_, &inputLabel_}, {&glue_, &glueLabel_}, {&output_, &outputLabel_}};
    for (const auto& [slider, label] : pairs) {
        auto k = knobs.removeFromLeft(w);
        label->setBounds(k.removeFromTop(18));
        slider->setBounds(k);
    }
    area.removeFromTop(12);
    auto bottom = area.removeFromTop(28);
    bypass_.setBounds(bottom.removeFromLeft(100));
    resetMeters_.setBounds(getLocalBounds().removeFromRight(220).reduced(16, 0).removeFromBottom(44).removeFromTop(28));
}
