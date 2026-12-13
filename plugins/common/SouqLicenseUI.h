// The sign-in panel laid over a plugin's window while it has no licence for this plugin.
// Header-only, included by each plugin's editor.
#pragma once

#include "SouqLicense.h"
#include "SouqLook.h"

namespace souqui {

class LicenceGate : public juce::Component, private juce::ChangeListener {
public:
    LicenceGate(souqlic::Manager& m, juce::String pluginId, juce::String pluginName, const Theme& theme)
        : m_(m), id_(std::move(pluginId)), name_(std::move(pluginName)), theme_(theme) {
        signIn_.getProperties().set("primary", true);
        for (auto* b : {&signIn_, &open_, &cancel_, &plans_, &switch_}) addChildComponent(b);
        signIn_.onClick = [this] { m_.signIn(id_); };
        open_.setButtonText(tr("Rouvrir la page"));
        open_.onClick = [this] { m_.openActivationPage(); };
        cancel_.setButtonText(tr("Annuler"));
        cancel_.onClick = [this] { m_.cancel(); };
        plans_.setButtonText(tr("Voir les offres"));
        plans_.getProperties().set("primary", true);
        plans_.onClick = [this] { juce::URL(souqlic::siteUrl() + "/plugins").launchInDefaultBrowser(); };
        switch_.setButtonText(tr("Changer de compte"));
        switch_.onClick = [this] { m_.signOut(); };
        m_.addChangeListener(this);
        refresh();
    }
    ~LicenceGate() override { m_.removeChangeListener(this); }

    // the plugin's editor calls this after creating the gate, and the gate keeps itself up to date
    std::function<void()> onLevelChange;

    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colour(0xf2040806));
        const auto card = cardBounds();
        fillPanel(g, card);
        auto r = card.reduced(32, 28);
        g.setColour(theme_.accent);
        g.setFont(juce::FontOptions(12.0f, juce::Font::bold).withKerningFactor(0.14f));
        g.drawText(upper(name_), r.removeFromTop(18), juce::Justification::centredLeft);
        r.removeFromTop(6);
        g.setColour(kText);
        g.setFont(juce::FontOptions(24.0f, juce::Font::bold));
        g.drawText(title(), r.removeFromTop(34), juce::Justification::centredLeft);
        r.removeFromTop(8);
        g.setColour(kMuted);
        g.setFont(juce::FontOptions(14.0f));
        g.drawFittedText(body(), r.removeFromTop(70), juce::Justification::topLeft, 4);
        if (m_.state() == souqlic::Manager::State::waitingForApproval) {
            r.removeFromTop(4);
            g.setColour(kText);
            g.setFont(juce::FontOptions(34.0f, juce::Font::bold).withKerningFactor(0.08f));
            g.drawText(m_.userCode(), r.removeFromTop(44), juce::Justification::centredLeft);
        }
    }

    void resized() override {
        auto r = cardBounds().reduced(32, 28);
        auto row = r.removeFromBottom(38);
        for (auto* b : {&signIn_, &plans_, &open_}) b->setBounds(row.removeFromLeft(190));
        row.removeFromLeft(10);
        for (auto* b : {&cancel_, &switch_}) b->setBounds(row.removeFromLeft(170));
    }

private:
    juce::Rectangle<int> cardBounds() const { return getLocalBounds().withSizeKeepingCentre(juce::jmin(560, getWidth() - 40), 290); }

    juce::String title() const {
        using S = souqlic::Manager::State;
        if (m_.state() == S::waitingForApproval) return tr("Confirme sur le site");
        if (m_.state() == S::signedIn && m_.expired()) return tr("Licence à renouveler");
        if (m_.state() == S::signedIn) return tr("Plugin non inclus");
        return tr("Connecte ton compte Audio Lab");
    }

    juce::String body() const {
        using S = souqlic::Manager::State;
        switch (m_.state()) {
            case S::waitingForApproval:
                return tr("La page d'activation s'est ouverte dans ton navigateur. Connecte-toi et vérifie que ce code s'affiche :");
            case S::signedIn:
                if (m_.expired())
                    return tr("Ta licence n'a pas pu être vérifiée depuis plus de 30 jours. Connecte cet ordinateur à Internet puis reconnecte-toi.");
                return tr("Le compte ") + m_.email() + tr(" n'a pas accès à ") + name_
                     + tr(". Achète-le à vie, prends le bundle, ou passe à l'offre Professional.");
            case S::error:
                return m_.message();
            case S::signedOut:
            default:
                return (m_.message().isNotEmpty() ? m_.message() + "\n" : juce::String())
                     + tr("Une seule connexion suffit pour tous les plugins SouqSound de cet ordinateur (3 ordinateurs par compte).");
        }
    }

    void refresh() {
        using S = souqlic::Manager::State;
        const auto st = m_.state();
        const bool waiting = st == S::waitingForApproval;
        const bool noAccess = st == S::signedIn && !m_.expired();
        signIn_.setButtonText(st == S::signedIn ? tr("Se reconnecter") : tr("Se connecter"));
        signIn_.setVisible(!waiting && !noAccess);
        plans_.setVisible(noAccess);
        switch_.setVisible(st == S::signedIn);
        open_.setVisible(waiting);
        cancel_.setVisible(waiting);
        setVisible(m_.level(id_) == souqlic::Level::none);
        repaint();
    }

    void changeListenerCallback(juce::ChangeBroadcaster*) override {
        refresh();
        if (onLevelChange) onLevelChange();
    }

    souqlic::Manager& m_;
    juce::String id_, name_;
    const Theme& theme_;
    juce::TextButton signIn_, open_, cancel_, plans_, switch_;
};

} // namespace souqui
