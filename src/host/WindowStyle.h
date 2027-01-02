#pragma once

#include <functional>
#include <optional>

#include <windows.h>

#include "core/FrameOptions.h"
#include "core/Theme.h"
#include "host/Host.h"
#include "host/HostDialogs.h"
#include "host/IconTint.h"
#include "host/ListHeaders.h"
#include "host/MenuPainter.h"
#include "host/ScrollBars.h"
#include "host/TitleStrip.h"

namespace nppthemes {

/// Colors the parts of Notepad++'s windows that its own dark mode leaves to Windows: title bars, popup menus, and, for
/// light themes, the buttons, check boxes and scroll bars that would stay dark.
class WindowStyle {
  public:
    WindowStyle(const Host& host, HostDialogs& dialogs)
        : host_(host), dialogs_(dialogs), strip_(host), icons_(host), scrollBars_(host) {}
    ~WindowStyle() {
        stop();
    }
    WindowStyle(const WindowStyle&) = delete;
    WindowStyle& operator=(const WindowStyle&) = delete;

    void start(HINSTANCE module);
    void stop();

    void apply(const Palette& palette, const FrameOptions& options);
    /// Leaves everything to Notepad++ and Windows again.
    void reset();
    /// Notepad++ has redrawn itself for dark mode and undone parts of the styling.
    void refresh();

    [[nodiscard]] bool active() const {
        return active_;
    }
    [[nodiscard]] TitleStrip& strip() {
        return strip_;
    }

    /// Called when Windows switches between light and dark or a new day part may have started.
    std::function<void()> onSystemColorsChanged;

    [[nodiscard]] static bool highContrast();
    [[nodiscard]] static DWORD windowsBuild();
    [[nodiscard]] static bool titleBarColorsAvailable() {
        return windowsBuild() >= 22000;
    }

  private:
    static LRESULT CALLBACK mainProcedure(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    static LRESULT CALLBACK ownerProcedure(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    static LRESULT CALLBACK editorProcedure(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    static void CALLBACK windowShown(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD);

    void onWindowShown(HWND window);
    void styleWindow(HWND window) const;
    void styleTitleBar(HWND window, bool active) const;
    void styleControls(HWND window) const;
    void styleEverything() const;
    void styleEditors(bool on);
    void drawEditorFrame(HWND editor) const;
    void setControlMode(bool light);
    void giveWay();
    void adopt(HWND window);
    void setOpacity(int percent) const;

    const Host& host_;
    HostDialogs& dialogs_;
    MenuPainter menus_;
    TitleStrip strip_;
    IconTint icons_;
    ScrollBars scrollBars_;
    ListHeaders headers_;
    Palette palette_{};
    FrameOptions options_{};
    HINSTANCE module_{};
    HWINEVENTHOOK shownHook_{};
    bool active_{};
    bool wanted_{}; // stays set while a high contrast theme of Windows has precedence
    bool lightControls_{};
    bool controlModeUsed_{}; // Notepad++'s own styling is no longer all there is
};

} // namespace nppthemes
