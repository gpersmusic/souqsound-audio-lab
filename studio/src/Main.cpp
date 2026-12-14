// SouqSound Studio: the free SouqSound DAW.
#include "SouqLook.h"
#include "StudioUI.h"

namespace souqstudio {

class MainWindow : public juce::DocumentWindow {
public:
    MainWindow(StudioEngine& studio, StudioUIBehaviour& ui)
        : juce::DocumentWindow("SouqSound Studio", kPanelDark, juce::DocumentWindow::allButtons) {
        setUsingNativeTitleBar(true);
        setContentOwned(new MainComponent(studio, ui), true);
        setResizable(true, false);
        setResizeLimits(960, 600, 10000, 10000);
        centreWithSize(getWidth(), getHeight());
        setVisible(true);
    }
    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
};

class StudioApplication : public juce::JUCEApplication {
public:
    const juce::String getApplicationName() override { return "SouqSound Studio"; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise(const juce::String& commandLine) override {
        juce::LookAndFeel::setDefaultLookAndFeel(&look_);
        auto ui = std::make_unique<StudioUIBehaviour>();
        ui_ = ui.get();
        studio_ = std::make_unique<StudioEngine>(std::move(ui));

        // a song given on the command line (double-click on a .souqsong), else the last one, else a new one
        juce::File song(commandLine.unquoted().trim());
        if (!song.hasFileExtension(kSongExtension)) {
            const auto last = lastSongNote().loadFileAsString().trim();
            if (juce::File::isAbsolutePath(last)) song = juce::File(last);
        }
        juce::String error;
        if (!(song.existsAsFile() && studio_->openSong(song, error))) studio_->newSong(newSongFile(souqui::tr("Ma première chanson")));
        window_ = std::make_unique<MainWindow>(*studio_, *ui_);
    }

    void shutdown() override {
        if (studio_ != nullptr && studio_->hasSong()) {
            studio_->save();
            lastSongNote().getParentDirectory().createDirectory();
            lastSongNote().replaceWithText(studio_->songFile().getFullPathName());
        }
        window_.reset();
        studio_.reset();
        juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    }

    void systemRequestedQuit() override { quit(); }
    void anotherInstanceStarted(const juce::String& commandLine) override {
        juce::File song(commandLine.unquoted().trim());
        juce::String error;
        if (studio_ != nullptr && song.hasFileExtension(kSongExtension)) {
            studio_->save();
            studio_->openSong(song, error);
        }
    }

private:
    static juce::File lastSongNote() {
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
            .getChildFile("SouqSound")
            .getChildFile("studio-last-song.txt");
    }

    souqui::Look look_{studioTheme()};
    StudioUIBehaviour* ui_ = nullptr;
    std::unique_ptr<StudioEngine> studio_;
    std::unique_ptr<MainWindow> window_;
};

}  // namespace souqstudio

START_JUCE_APPLICATION(souqstudio::StudioApplication)
