#include "app/Session.h"
#include "ui/Cabin.h"

#include <cstdio>

namespace dj::app
{
class MainWindow final : public juce::DocumentWindow
{
  public:
    explicit MainWindow(Session &session)
        : DocumentWindow("DJ Desktop", ui::style::kWell, DocumentWindow::allButtons),
          cabin(session, true)
    {
        setUsingNativeTitleBar(true);
        setResizable(true, false);
        setResizeLimits(960, 660, 8192, 8192);
        cabin.setSize(1280, 800);
        setContentNonOwned(&cabin, true);
        auto area = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        centreWithSize(area ? std::min(1280, area->userArea.getWidth()) : 1280,
                       area ? std::min(800, area->userArea.getHeight() - 32) : 800);
        setVisible(true);
    }
    ~MainWindow() override { clearContentComponent(); }
    void activeWindowStatusChanged() override
    {
        juce::DocumentWindow::activeWindowStatusChanged();
        if (!isActiveWindow() && getContentComponent() == &cabin)
            cabin.releaseRolls();
    }

    void closeButtonPressed() override
    {
        juce::JUCEApplication::getInstance()->systemRequestedQuit();
    }

  private:
    ui::Cabin cabin;
};

class Application final : public juce::JUCEApplication
{
  public:
    auto getApplicationName() -> const juce::String override { return "DJ Desktop"; }
    auto getApplicationVersion() -> const juce::String override { return DJ_VERSION; }
    auto moreThanOneInstanceAllowed() -> bool override { return false; }
    void initialise(const juce::String &) override
    {
        session = std::make_unique<Session>();
        window = std::make_unique<MainWindow>(*session);
#if JUCE_MAC
        const auto args = getCommandLineParameterArray();
        if (args.size() == 2 && (args[0].startsWith("--fx-a=") || args[0].startsWith("--fx-b=")) &&
            args[1].startsWith("--fx-return="))
        {
            const auto level = args[1].substring(12);
            if (level.isEmpty() || level.length() > 3 || !level.containsOnly("0123456789") ||
                !session->openPlugins(args[0], static_cast<unsigned>(level.getIntValue())))
                std::fputs("DJ Desktop: revisa la salida de audio, el auxiliar y el nivel de "
                           "retorno (0-100).\n",
                           stderr);
        }
#endif
    }
    void shutdown() override
    {
        juce::PopupMenu::dismissAllActiveMenus();
        if (session)
            session->recording().stop();
        window.reset();
        session.reset();
    }

  private:
    std::unique_ptr<Session> session;
    std::unique_ptr<MainWindow> window;
};
} // namespace dj::app
START_JUCE_APPLICATION(dj::app::Application)
