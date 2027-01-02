#include "plugin/App.h"

#include <array>
#include <chrono>
#include <utility>

#include <commctrl.h>

#include "core/BuiltInThemes.h"
#include "plugin/resource.h"

namespace nppthemes {
namespace {

constexpr int presetCommands = 9;

// Notepad++ remembers the keys of a command by its place in this list, so new ones go to the end after a release.
enum Command {
    openCommand,
    firstSeparator,
    nextCommand,
    previousCommand,
    brightnessCommand,
    presetsCommand,
    nextPresetCommand,
    firstPresetCommand,
    secondSeparator = firstPresetCommand + presetCommands,
    mergeCommand,
    freshCommand,
    commandCount
};

constexpr UINT timerInterval = 5000;
constexpr double safeAfter = 8.0; // seconds after which a start counts as survived
constexpr UINT_PTR mainSubclass = 1;

std::array<FuncItem, commandCount> commandTable{};

[[nodiscard]] double secondsNow() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void setCommand(std::size_t index, const wchar_t* name, PFUNCPLUGINCMD function) {
    auto& entry = commandTable[index];
    ::wcscpy_s(entry._itemName, name);
    entry._pFunc = function;
}

/// A command has no arguments, so each preset needs a function of its own.
template <std::size_t... index> void setPresetCommands(std::index_sequence<index...>) {
    (setCommand(firstPresetCommand + index, (L"Preset " + std::to_wstring(index + 1)).c_str(),
                [] { app().usePreset(index); }),
     ...);
}

/// Whether someone is in the middle of something that a change of the window would disturb: a menu, a dialog that has
/// to be answered first, moving the window.
[[nodiscard]] bool busy(HWND window) {
    GUITHREADINFO info{};
    info.cbSize = sizeof(info);
    constexpr DWORD modes = GUI_INMENUMODE | GUI_POPUPMENUMODE | GUI_SYSTEMMENUMODE | GUI_INMOVESIZE;
    return ::IsWindowEnabled(window) == FALSE ||
           (::GetGUIThreadInfo(::GetCurrentThreadId(), &info) != FALSE && (info.flags & modes) != 0);
}

[[nodiscard]] PresetMenu::Commands presetMenuCommands() {
    static std::array<int, presetCommands> presets{};
    for (std::size_t i = 0; i < presets.size(); ++i) {
        presets[i] = commandTable[firstPresetCommand + i]._cmdID;
    }
    return {presets, commandTable[nextPresetCommand]._cmdID, commandTable[presetsCommand]._cmdID};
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
    setCommand(presetsCommand, L"Save or manage presets\u2026", [] { app().openPresets(); });
    setCommand(nextPresetCommand, L"Next preset", [] { app().nextPreset(); });
    setPresetCommands(std::make_index_sequence<presetCommands>{});
    setCommand(secondSeparator, L"-", nullptr);
    setCommand(mergeCommand, L"Merge the title bar with the menu", [] { app().toggleMergedTitleBar(); });
    setCommand(freshCommand, L"Notepad++\u2019s own look", [] { app().useFreshLook(); });
    backend_.prepareStyleFiles();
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
    } else if (message == WM_INITMENUPOPUP && app().presetMenu_.is(reinterpret_cast<HMENU>(wParam)) &&
               app().controller_) {
        app().presetMenu_.fill(app().host_, presetMenuCommands(), app().controller_->settings());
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
        systemColorsChanged_ = true;
        if (timer_ != 0) { // before that, `ready` is still to come
            settle();
        }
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
    controller_->start(true);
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
    presetMenu_.create(host_, presetMenuCommands(), commandTable[brightnessCommand]._cmdID);
    presetMenu_.fill(host_, presetMenuCommands(), controller_->settings());
    settle();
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
    if (self.systemColorsChanged_ || !self.window_ || !self.window_->visible()) {
        self.settle();
    } else if (!busy(self.host_.window())) {
        self.window_->refresh(); // its next frame does the same
    }
}

/// Carries out what the controller has put off, for changes that do not come from the window.
void App::settle() {
    if (busy(host_.window())) {
        return; // the timer comes back
    }
    if (std::exchange(systemColorsChanged_, false)) {
        controller_->systemColorsChanged();
    }
    if (controller_->tick(secondsNow(), false)) {
        (void)controller_->tick(secondsNow(), false); // it was time for another theme or preset
    }
    if (!window_ || !window_->visible()) {
        controller_->forgetNews();
    }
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

void App::openPresets() {
    openWindow();
    if (window_) {
        window_->pages().show(Page::Presets);
        window_->pages().search({});
        window_->refresh();
    }
}

void App::nextPreset() {
    if (controller_) {
        controller_->useNextPreset();
        settle();
    }
}

void App::usePreset(std::size_t index) {
    if (controller_ && index < controller_->settings().presets.size()) {
        controller_->usePreset(std::string(controller_->settings().presets[index].name));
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

void App::useFreshLook() {
    if (controller_) {
        controller_->useFreshLook();
        settle();
    }
}

} // namespace nppthemes
