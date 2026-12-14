#include "SouqPlugins.h"
#include "StudioUI.h"

namespace souqstudio {

using souqui::kFaint;
using souqui::kLine;
using souqui::kMuted;
using souqui::kText;

namespace {
juce::Colour colourFor(te::AudioTrack& t) {
    return StudioEngine::kindOf(t) == TrackKind::instrument ? juce::Colour(0xffffcf6b) : studioTheme().accent;
}
}  // namespace

// ------------------------------------------------------------------ clips
ClipView::ClipView(MainComponent& main, te::Clip& c) : clip(&c), main_(main) {
    if (auto* wave = dynamic_cast<te::WaveAudioClip*>(&c))
        thumbnail_ = std::make_unique<te::SmartThumbnail>(c.edit.engine, wave->getPlaybackFile(), *this, &c.edit);
}

void ClipView::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat().reduced(0.5f, 2.0f);
    auto* track = dynamic_cast<te::AudioTrack*>(clip->getTrack());
    const auto colour = track != nullptr ? colourFor(*track) : studioTheme().accent;
    const bool selected = main_.selectedClip() == clip.get();
    g.setColour(colour.withAlpha(selected ? 0.38f : 0.22f));
    g.fillRoundedRectangle(r, 5.0f);
    g.setColour(selected ? kText : colour.withAlpha(0.7f));
    g.drawRoundedRectangle(r, 5.0f, selected ? 1.6f : 1.0f);

    auto body = r.reduced(3.0f).withTrimmedTop(14.0f).toNearestInt();
    if (thumbnail_ != nullptr) {
        auto* wave = static_cast<te::WaveAudioClip*>(clip.get());
        const auto offset = wave->getPosition().getOffset();
        const auto length = wave->getPosition().getLength();
        g.setColour(colour.withAlpha(0.9f));
        thumbnail_->drawChannels(g, body, {te::TimePosition() + offset, te::TimePosition() + offset + length}, 1.0f);
    } else if (auto* midi = dynamic_cast<te::MidiClip*>(clip.get())) {
        auto& notes = midi->getSequence().getNotes();
        int lo = 127, hi = 0;
        for (auto* n : notes) {
            lo = juce::jmin(lo, n->getNoteNumber());
            hi = juce::jmax(hi, n->getNoteNumber());
        }
        const auto start = clip->getPosition().getStart();
        const double pps = main_.scale.pixelsPerSecond;
        g.setColour(colour);
        for (auto* n : notes) {
            const auto t0 = midi->getTimeOfContentBeat(n->getStartBeat());
            const auto t1 = midi->getTimeOfContentBeat(n->getStartBeat() + n->getLengthBeats());
            const float x0 = static_cast<float>((t0 - start).inSeconds() * pps), x1 = static_cast<float>((t1 - start).inSeconds() * pps);
            const float span = static_cast<float>(juce::jmax(12, hi - lo + 1));
            const float y = body.getBottom() - (n->getNoteNumber() - lo + 1) * body.getHeight() / span;
            g.fillRect(juce::Rectangle<float>(x0, y, juce::jmax(2.0f, x1 - x0), juce::jmax(2.0f, body.getHeight() / span - 1.0f)));
        }
    }
    g.setColour(kText);
    g.setFont(juce::FontOptions(11.0f));
    g.drawText(clip->getName(), r.reduced(6.0f, 1.0f).removeFromTop(14.0f), juce::Justification::centredLeft, true);
}

void ClipView::mouseDown(const juce::MouseEvent& e) {
    main_.selectClip(clip.get());
    dragStart_ = clip->getPosition().getStart().inSeconds();
    dragging_ = false;
    if (e.mods.isPopupMenu()) {
        juce::PopupMenu m;
        m.addItem("Supprimer le clip", [this, c = clip] {
            main_.selectClip(nullptr);
            c->removeFromParent();
        });
        m.showMenuAsync({});
    }
}

void ClipView::mouseDrag(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu()) return;
    if (!dragging_ && e.getDistanceFromDragStart() < 4) return;
    dragging_ = true;
    // snap to the beat unless Shift is held
    double t = dragStart_ + e.getDistanceFromDragStartX() / main_.scale.pixelsPerSecond;
    t = juce::jmax(0.0, t);
    if (!e.mods.isShiftDown()) {
        auto& ts = clip->edit.tempoSequence;
        const auto beat = std::round(ts.toBeats(te::TimePosition::fromSeconds(t)).inBeats());
        t = ts.toTime(te::BeatPosition::fromBeats(beat)).inSeconds();
    }
    clip->setStart(te::TimePosition::fromSeconds(t), false, true);
}

void ClipView::mouseUp(const juce::MouseEvent& e) {
    if (!dragging_) return;
    // dropped on another lane of the same kind: move it there
    auto* parent = getParentComponent();
    if (parent == nullptr || parent->getParentComponent() == nullptr) return;
    const auto at = e.getEventRelativeTo(parent->getParentComponent()).getPosition();
    for (auto* c : parent->getParentComponent()->getChildren())
        if (auto* lane = dynamic_cast<TrackLane*>(c); lane != nullptr && lane != parent && lane->getBounds().contains(at)) {
            auto* from = dynamic_cast<te::AudioTrack*>(clip->getTrack());
            if (from != nullptr && StudioEngine::kindOf(*from) == StudioEngine::kindOf(*lane->track)) clip->moveTo(*lane->track);
            break;
        }
}

// ------------------------------------------------------------------ lanes
TrackLane::TrackLane(MainComponent& main, te::AudioTrack& t) : track(&t), main_(main) { rebuildClips(); }

void TrackLane::rebuildClips() {
    clips_.clear();
    for (auto* c : track->getClips()) addAndMakeVisible(clips_.add(new ClipView(main_, *c)));
    resized();
}

void TrackLane::paint(juce::Graphics& g) {
    g.fillAll(main_.selectedTrack() == track.get() ? kLane.brighter(0.08f) : kLane);
    // bar lines
    auto& ts = track->edit.tempoSequence;
    const int perBar = juce::jmax(1, ts.getTimeSig(0)->numerator.get());
    for (int beat = 0;; ++beat) {
        const auto x = static_cast<float>(main_.scale.xFor(ts.toTime(te::BeatPosition::fromBeats(beat)).inSeconds()));
        if (x > getWidth()) break;
        g.setColour(beat % perBar == 0 ? juce::Colours::white.withAlpha(0.08f) : juce::Colours::white.withAlpha(0.03f));
        g.drawVerticalLine(juce::roundToInt(x), 0.0f, static_cast<float>(getHeight()));
    }
    g.setColour(kLine);
    g.drawHorizontalLine(getHeight() - 1, 0.0f, static_cast<float>(getWidth()));
    if (track->getClips().isEmpty()) {
        g.setColour(kFaint);
        g.setFont(juce::FontOptions(12.0f));
        g.drawText(StudioEngine::kindOf(*track) == TrackKind::instrument
                       ? "Armez (R) et jouez au clavier, ou double-cliquez pour un clip MIDI"
                       : souqui::tr("Armez (R) pour enregistrer, ou déposez un fichier audio ici"),
                   getLocalBounds().reduced(12, 0), juce::Justification::centredLeft);
    }
}

void TrackLane::resized() {
    for (auto* v : clips_) {
        const auto pos = v->clip->getPosition();
        const int x = juce::roundToInt(main_.scale.xFor(pos.getStart().inSeconds()));
        const int w = juce::jmax(4, juce::roundToInt(main_.scale.xFor(pos.getLength().inSeconds())));
        v->setBounds(x, 1, w, getHeight() - 2);
    }
}

void TrackLane::mouseDown(const juce::MouseEvent& e) {
    main_.selectTrack(track.get());
    main_.selectClip(nullptr);
    if (!e.mods.isPopupMenu()) track->edit.getTransport().setPosition(te::TimePosition::fromSeconds(main_.scale.secondsAt(e.x)));
}

void TrackLane::mouseDoubleClick(const juce::MouseEvent& e) {
    if (StudioEngine::kindOf(*track) != TrackKind::instrument) return;
    // an empty two-bar clip at the bar under the mouse
    auto& ts = track->edit.tempoSequence;
    const auto perBar = juce::jmax(1, ts.getTimeSig(0)->numerator.get());
    const auto beat = std::floor(ts.toBeats(te::TimePosition::fromSeconds(main_.scale.secondsAt(e.x))).inBeats() / perBar) * perBar;
    const auto start = ts.toTime(te::BeatPosition::fromBeats(beat));
    const auto end = ts.toTime(te::BeatPosition::fromBeats(beat + 2 * perBar));
    if (auto clip = main_.studio.addMidiClip(*track, {start, end})) main_.selectClip(clip.get());
}

bool TrackLane::isInterestedInFileDrag(const juce::StringArray& files) {
    if (StudioEngine::kindOf(*track) != TrackKind::audio) return false;
    for (auto& f : files)
        if (juce::File(f).hasFileExtension("wav;aif;aiff;flac;mp3;ogg")) return true;
    return false;
}

void TrackLane::filesDropped(const juce::StringArray& files, int x, int) {
    auto at = te::TimePosition::fromSeconds(main_.scale.secondsAt(x));
    for (auto& f : files) {
        if (auto clip = main_.studio.importAudio(*track, juce::File(f), at)) at = clip->getPosition().getEnd();
        else main_.setStatus("Impossible de lire " + juce::File(f).getFileName());
    }
}

// ------------------------------------------------------------------ headers
TrackHeader::TrackHeader(MainComponent& main, te::AudioTrack& t) : track(&t), main_(main) {
    name_.setText(t.getName(), juce::dontSendNotification);
    name_.setEditable(false, true);
    name_.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    name_.onTextChange = [this] { track->setName(name_.getText()); };
    addAndMakeVisible(name_);

    arm_.setTooltip("Armer pour l'enregistrement");
    arm_.setClickingTogglesState(true);
    arm_.setColour(juce::TextButton::buttonOnColourId, kRecord);
    arm_.setToggleState(main_.studio.isArmed(t), juce::dontSendNotification);
    arm_.onClick = [this] {
        main_.studio.setArmed(*track, arm_.getToggleState());
        main_.selectTrack(track.get());
    };
    mute_.setTooltip("Muet");
    mute_.setClickingTogglesState(true);
    mute_.setToggleState(t.isMuted(false), juce::dontSendNotification);
    mute_.onClick = [this] { track->setMute(mute_.getToggleState()); };
    solo_.setTooltip("Solo");
    solo_.setClickingTogglesState(true);
    solo_.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xffffcf6b));
    solo_.setToggleState(t.isSolo(false), juce::dontSendNotification);
    solo_.onClick = [this] { track->setSolo(solo_.getToggleState()); };
    for (auto* b : {&arm_, &mute_, &solo_}) {
        b->getProperties().set("compact", true);
        addAndMakeVisible(b);
    }

    auto* vol = t.getVolumePlugin();
    volume_.setRange(-60.0, 6.0, 0.1);
    volume_.setDoubleClickReturnValue(true, 0.0);
    volume_.setValue(vol != nullptr ? vol->getVolumeDb() : 0.0, juce::dontSendNotification);
    volume_.setTooltip("Volume (double-clic : 0 dB)");
    volume_.onValueChange = [this] {
        if (auto* v = track->getVolumePlugin()) v->setVolumeDb(static_cast<float>(volume_.getValue()));
    };
    pan_.setRange(-1.0, 1.0, 0.01);
    pan_.setDoubleClickReturnValue(true, 0.0);
    pan_.setValue(vol != nullptr ? vol->getPan() : 0.0, juce::dontSendNotification);
    pan_.setTooltip("Panoramique (double-clic : centre)");
    pan_.onValueChange = [this] {
        if (auto* v = track->getVolumePlugin()) v->setPan(static_cast<float>(pan_.getValue()));
    };
    addAndMakeVisible(volume_);
    addAndMakeVisible(pan_);

    if (auto* meter = t.getLevelMeterPlugin()) meter->measurer.addClient(meter_);
    startTimerHz(24);
}

TrackHeader::~TrackHeader() {
    if (auto* meter = track->getLevelMeterPlugin()) meter->measurer.removeClient(meter_);
}

void TrackHeader::timerCallback() {
    for (int ch = 0; ch < 2; ++ch) level_[ch] = juce::jmax(level_[ch] - 1.5f, meter_.getAndClearAudioLevel(ch).dB);
    const bool armed = main_.studio.isArmed(*track);
    if (arm_.getToggleState() != armed) arm_.setToggleState(armed, juce::dontSendNotification);
    repaint(getLocalBounds().removeFromRight(10));
}

void TrackHeader::paint(juce::Graphics& g) {
    const bool selected = main_.selectedTrack() == track.get();
    g.fillAll(selected ? kPanel.brighter(0.12f) : kPanel);
    g.setColour(colourFor(*track));
    g.fillRect(0, 0, 4, getHeight());
    g.setColour(kMuted);
    g.setFont(juce::FontOptions(10.0f));
    auto plugins = StudioEngine::userPlugins(track->pluginList);
    juce::String kind = StudioEngine::kindOf(*track) == TrackKind::instrument && !plugins.isEmpty()
                            ? plugins.getFirst()->getName()
                            : juce::String("Audio");
    g.drawText(kind, 12, 26, getWidth() - 40, 14, juce::Justification::centredLeft);
    g.setColour(kLine);
    g.drawHorizontalLine(getHeight() - 1, 0.0f, static_cast<float>(getWidth()));

    // meter
    auto m = getLocalBounds().removeFromRight(10).reduced(2, 6);
    for (int ch = 0; ch < 2; ++ch) {
        auto bar = m.removeFromLeft(3);
        m.removeFromLeft(1);
        g.setColour(juce::Colours::black.withAlpha(0.4f));
        g.fillRect(bar);
        const float p = juce::jlimit(0.0f, 1.0f, (level_[ch] + 60.0f) / 66.0f);
        g.setColour(level_[ch] > -0.5f ? kRecord : studioTheme().accent);
        g.fillRect(bar.removeFromBottom(juce::roundToInt(p * bar.getHeight())));
    }
}

void TrackHeader::resized() {
    auto r = getLocalBounds().reduced(8, 4).withTrimmedLeft(4).withTrimmedRight(10);
    auto top = r.removeFromTop(22);
    for (auto* b : {&solo_, &mute_, &arm_}) {
        b->setBounds(top.removeFromRight(28).reduced(1));
        top.removeFromRight(2);
    }
    name_.setBounds(top);
    r.removeFromTop(16);
    auto bottom = r.removeFromTop(26);
    pan_.setBounds(bottom.removeFromRight(28));
    volume_.setBounds(bottom);
}

void TrackHeader::mouseDown(const juce::MouseEvent& e) {
    main_.selectTrack(track.get());
    if (e.mods.isPopupMenu()) {
        juce::PopupMenu m;
        m.addItem("Renommer", [this] { name_.showEditor(); });
        m.addItem("Supprimer la piste", [this, t = track] {
            main_.selectTrack(nullptr);
            main_.studio.deleteTrack(*t);
        });
        m.showMenuAsync({});
    }
}

// ------------------------------------------------------------------ ruler and playhead
void Ruler::paint(juce::Graphics& g) {
    g.fillAll(kPanelDark);
    if (!main_.studio.hasSong()) return;
    auto& ts = main_.studio.edit().tempoSequence;
    const int perBar = juce::jmax(1, ts.getTimeSig(0)->numerator.get());
    g.setFont(juce::FontOptions(11.0f));
    for (int beat = 0;; beat += perBar) {
        const auto x = juce::roundToInt(main_.scale.xFor(ts.toTime(te::BeatPosition::fromBeats(beat)).inSeconds()));
        if (x > getWidth()) break;
        g.setColour(kMuted);
        g.drawVerticalLine(x, getHeight() * 0.45f, static_cast<float>(getHeight()));
        g.drawText(juce::String(beat / perBar + 1), x + 4, 2, 40, getHeight() - 4, juce::Justification::centredLeft);
    }
    g.setColour(kLine);
    g.drawHorizontalLine(getHeight() - 1, 0.0f, static_cast<float>(getWidth()));
}

void Ruler::mouseDown(const juce::MouseEvent& e) {
    main_.studio.edit().getTransport().setPosition(te::TimePosition::fromSeconds(main_.scale.secondsAt(e.x)));
}

void Ruler::mouseDrag(const juce::MouseEvent& e) { mouseDown(e); }

void Arrangement::paintOverChildren(juce::Graphics& g) {
    if (!main_.studio.hasSong()) return;
    auto& transport = main_.studio.edit().getTransport();
    const auto x = static_cast<float>(main_.scale.xFor(transport.getPosition().inSeconds()));
    g.setColour(transport.isRecording() ? kRecord : kText);
    g.drawLine(x, 0.0f, x, static_cast<float>(getHeight()), 1.5f);
}

void Arrangement::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    if (e.mods.isCommandDown() || e.mods.isCtrlDown()) {  // zoom around the mouse
        const double at = main_.scale.secondsAt(e.x);
        main_.scale.pixelsPerSecond = juce::jlimit(8.0, 600.0, main_.scale.pixelsPerSecond * (w.deltaY > 0 ? 1.2 : 1.0 / 1.2));
        main_.layoutArrangement();
        juce::ignoreUnused(at);
        return;
    }
    Component::mouseWheelMove(e, w);
}

}  // namespace souqstudio
