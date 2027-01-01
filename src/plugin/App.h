#pragma once

#include <memory>

#include <windows.h>

#include "app/Controller.h"
#include "host/Host.h"
#include "plugin/NppBackend.h"
#include "plugin/PresetMenu.h"
#include "plugin/StartGuard.h"
#include "ui/ThemeWindow.h"

namespace nppthemes {

/// The plugin while Notepad++ runs.
class App {
  public:
    App() : backend_(host_) {}

    void setModule(HINSTANCE module) {
        module_ = module;
    }
    void attach(const NppData& data);
    void onNotification(const SCNotification& notification);

    void openWindow();
    void nextTheme();
    void previousTheme();
    void switchBrightness();
    void openPresets();
    void nextPreset();
    /// One of the first presets, in the order of the window.
    void usePreset(std::size_t index);
    void toggleMergedTitleBar();
    void useFreshLook();

    [[nodiscard]] FuncItem* commands(int* count);

  private:
    static void CALLBACK onTimer(HWND, UINT, UINT_PTR, DWORD);
    static LRESULT CALLBACK onMainWindow(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

    void prepare();
    void ready();
    void shutdown();
    void addToolbarIcon();
    void settle();
    void updateMenu();

    HINSTANCE module_{};
    Host host_;
    NppBackend backend_;
    std::unique_ptr<Controller> controller_;
    std::unique_ptr<ThemeWindow> window_;
    std::unique_ptr<StartGuard> guard_;
    PresetMenu presetMenu_;
    UINT_PTR timer_{};
    bool systemColorsChanged_{};
    double startedAt_{};
};

/// The one instance. Notepad++'s plugin interface has room for functions only.
[[nodiscard]] App& app();

} // namespace nppthemes
