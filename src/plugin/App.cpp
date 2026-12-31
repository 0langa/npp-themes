#include "plugin/App.h"

#include <array>
#include <chrono>

#include <commctrl.h>

#include "core/BuiltInThemes.h"
#include "plugin/resource.h"

namespace nppthemes {
namespace {

enum Command {
    openCommand,
    firstSeparator,
    nextCommand,
    previousCommand,
    brightnessCommand,
    secondSeparator,
    mergeCommand,
    originalCommand,
    commandCount
};

constexpr UINT timerInterval = 5000;
constexpr double safeAfter = 8.0; // seconds after which a start counts as survived
constexpr UINT_PTR mainSubclass = 1;

std::array<FuncItem, commandCount> commandTable{};

[[nodiscard]] double secondsNow() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void setCommand(Command index, const wchar_t* name, PFUNCPLUGINCMD function) {
    auto& entry = commandTable[index];
    ::wcscpy_s(entry._itemName, name);
    entry._pFunc = function;
}

} // namespace

App& app() {
    static App instance;
    return instance;
}

FuncItem* App::commands(int* count) {
    *count = commandCount;
    return commandTable.data();
}

void App::attach(const NppData& data) {
    host_.attach(data);
    setCommand(openCommand, L"Themes and layout\u2026", [] { app().openWindow(); });
    setCommand(firstSeparator, L"-", nullptr);
    setCommand(nextCommand, L"Next theme", [] { app().nextTheme(); });
    setCommand(previousCommand, L"Previous theme", [] { app().previousTheme(); });
    setCommand(brightnessCommand, L"Switch between light and dark", [] { app().switchBrightness(); });
    setCommand(secondSeparator, L"-", nullptr);
    setCommand(mergeCommand, L"Merge the title bar with the menu", [] { app().toggleMergedTitleBar(); });
    setCommand(originalCommand, L"Back to Notepad++\u2019s own colors", [] { app().useOriginal(); });
    backend_.prepareStyleFile();
    ::SetWindowSubclass(host_.window(), onMainWindow, mainSubclass, 0);
}

LRESULT CALLBACK App::onMainWindow(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR) {
    if (message == WM_SHOWWINDOW) {
        const bool shown = wParam != FALSE;
        if (shown) {
            // Notepad++ tells its plugins that it is ready when its window is already on the screen. Styling it then
            // would show two different windows in a row.
            app().prepare();
        }
        if (lParam == 0 && app().window_) { // shown or hidden by itself, as for the notification area
            app().window_->followOwner(shown);
        }
    }
    return ::DefSubclassProc(window, message, wParam, lParam);
}

void App::onNotification(const SCNotification& notification) {
    switch (notification.nmhdr.code) {
    case NPPN_TBMODIFICATION:
        addToolbarIcon();
        break;
    case NPPN_READY:
        ready();
        break;
    case NPPN_BUFFERACTIVATED:
    case NPPN_LANGCHANGED:
    case NPPN_WORDSTYLESUPDATED:
        if (controller_) {
            backend_.documentChanged();
        }
        break;
    case NPPN_DARKMODECHANGED:
        if (controller_) {
            if (!backend_.darkModeChanged()) {
                controller_->leave();
            }
            if (window_) {
                window_->refresh();
            }
        }
        break;
    case NPPN_BEFORESHUTDOWN:
        if (controller_) {
            controller_->flush();
        }
        break;
    case NPPN_SHUTDOWN:
        shutdown();
        break;
    default:
        break;
    }
}

void App::prepare() {
    if (controller_) {
        return;
    }
    const auto folder = host_.pluginSettingsFolder();
    controller_ = std::make_unique<Controller>(backend_, folder, builtInThemes());
    guard_ = std::make_unique<StartGuard>(folder / L"starting");
    backend_.start(module_);
    backend_.windowStyle().onSystemColorsChanged = [this] {
        controller_->systemColorsChanged();
        settle();
    };
    if (controller_->active() == nullptr || controller_->settings().original.empty()) {
        return;
    }
    if (!guard_->begin()) {
        controller_->change([](Settings& settings) {
            settings.frame = {};
            settings.frame.titleBar = FrameOptions::TitleBar::Windows;
            settings.frame.menus = false;
            settings.frame.scrollBars = false;
        });
        controller_->say(
            L"Notepad++ ended unexpectedly twice. The own title bar, menus and scroll bars are off, just in "
            L"case.",
            true);
    }
    backend_.frameOnly(true);
    controller_->start();
    backend_.frameOnly(false);
}

void App::ready() {
    prepare(); // unless it has happened already
    if (!backend_.complete()) {
        controller_->start();
    }
    backend_.documentChanged();
    startedAt_ = secondsNow();
    timer_ = ::SetTimer(nullptr, 0, timerInterval, onTimer);
    updateMenu();
    // Notepad++ can start in the notification area. The welcome waits for a start that is seen.
    if (!controller_->settings().welcomed && ::IsWindowVisible(host_.window()) != FALSE) {
        openWindow();
    }
}

void App::shutdown() {
    ::RemoveWindowSubclass(host_.window(), onMainWindow, mainSubclass);
    if (timer_ != 0) {
        ::KillTimer(nullptr, timer_);
        timer_ = 0;
    }
    window_.reset();
    backend_.stop();
    if (controller_) {
        controller_->flush();
    }
    if (guard_) {
        guard_->passed();
    }
    controller_.reset();
}

void App::onTimer(HWND, UINT, UINT_PTR, DWORD) {
    auto& self = app();
    if (!self.controller_) {
        return;
    }
    const double now = secondsNow();
    if (now - self.startedAt_ > safeAfter) {
        self.guard_->passed();
    }
    if (!self.window_ || !self.window_->visible()) {
        self.settle();
    }
}

/// Carries out what the controller has put off, for changes that do not come from the window.
void App::settle() {
    (void)controller_->tick(secondsNow(), false);
    updateMenu();
    if (window_) {
        window_->refresh();
    }
}

void App::updateMenu() {
    const bool merged = controller_->settings().frame.titleBar == FrameOptions::TitleBar::Merged;
    host_.send(NPPM_SETMENUITEMCHECK, static_cast<WPARAM>(commandTable[mergeCommand]._cmdID), merged ? TRUE : FALSE);
}

void App::addToolbarIcon() {
    const auto load = [this](int id) {
        return static_cast<HICON>(::LoadImageW(module_, MAKEINTRESOURCEW(id), IMAGE_ICON, 0, 0, LR_DEFAULTCOLOR));
    };
    toolbarIconsWithDarkMode icons{};
    icons.hToolbarBmp = static_cast<HBITMAP>(
        ::LoadImageW(module_, MAKEINTRESOURCEW(IDB_TOOLBAR), IMAGE_BITMAP, 0, 0, LR_LOADMAP3DCOLORS));
    icons.hToolbarIcon = load(IDI_TOOLBAR_LIGHT);
    icons.hToolbarIconDarkMode = load(IDI_TOOLBAR_DARK);
    host_.send(NPPM_ADDTOOLBARICON_FORDARKMODE, static_cast<WPARAM>(commandTable[openCommand]._cmdID),
               reinterpret_cast<LPARAM>(&icons));
}

void App::openWindow() {
    if (!controller_) {
        return;
    }
    if (!window_) {
        window_ = std::make_unique<ThemeWindow>(module_, *controller_);
        window_->onRegister = [this](HWND window, bool add) {
            host_.send(NPPM_MODELESSDIALOG, add ? MODELESSDIALOGADD : MODELESSDIALOGREMOVE,
                       reinterpret_cast<LPARAM>(window));
        };
        window_->onShown = [this] { backend_.warmUp(); };
        window_->onChanged = [this] { updateMenu(); };
    }
    window_->show(host_.window());
}

void App::nextTheme() {
    if (controller_) {
        controller_->useNeighbor(1);
        settle();
    }
}

void App::previousTheme() {
    if (controller_) {
        controller_->useNeighbor(-1);
        settle();
    }
}

void App::switchBrightness() {
    if (controller_) {
        controller_->switchBrightness();
        settle();
    }
}

void App::toggleMergedTitleBar() {
    if (controller_) {
        controller_->change([](Settings& settings) {
            auto& bar = settings.frame.titleBar;
            bar = bar == FrameOptions::TitleBar::Merged ? FrameOptions::TitleBar::Colored
                                                        : FrameOptions::TitleBar::Merged;
        });
        settle();
    }
}

void App::useOriginal() {
    if (controller_ && controller_->active() != nullptr) {
        controller_->useOriginal(false);
        settle();
    }
}

} // namespace nppthemes
