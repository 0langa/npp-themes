#pragma once

#include <functional>
#include <memory>
#include <string>

#include <windows.h>

#include "app/Controller.h"
#include "ui/Accessibility.h"
#include "ui/Canvas.h"
#include "ui/Pages.h"
#include "ui/Ui.h"

namespace nppthemes {

/// The window the plugin opens. It draws itself in the colors of the theme in use.
class ThemeWindow {
  public:
    ThemeWindow(HINSTANCE module, Controller& controller);
    ~ThemeWindow();
    ThemeWindow(const ThemeWindow&) = delete;
    ThemeWindow& operator=(const ThemeWindow&) = delete;

    void show(HWND owner);
    void hide();
    /// For when Notepad++ goes to the notification area and comes back. Windows would leave this window on the screen.
    void followOwner(bool shown);
    [[nodiscard]] bool visible() const;
    [[nodiscard]] HWND handle() const {
        return window_;
    }
    [[nodiscard]] Pages& pages() {
        return pages_;
    }
    [[nodiscard]] Ui& ui() {
        return ui_;
    }
    /// Draws again, for changes that came from elsewhere.
    void refresh();

    /// Called with the window after it was created and before it is destroyed. Notepad++ has to know it, or it would
    /// take key presses such as Ctrl+C for its own.
    std::function<void(HWND, bool)> onRegister;
    /// Called once after the window has appeared, for work that would have delayed it.
    std::function<void()> onShown;
    /// Called after settings may have changed.
    std::function<void()> onChanged;

    /// Draws the content without a window, for tests and pictures.
    [[nodiscard]] const BackBuffer& render(int width, int height, float scale, const Ui::Input& input, double seconds);

    /// Presses a widget, as a screen reader does.
    void perform(const Ui::Action& action);

  private:
    static LRESULT CALLBACK windowProcedure(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK editProcedure(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

    LRESULT onMessage(UINT message, WPARAM wParam, LPARAM lParam);
    void create(HWND owner);
    void frame();
    void present(HDC dc);
    void requestFrame() const;
    void placeTextEdit();
    [[nodiscard]] bool passToTextEdit(UINT message, WPARAM wParam, LPARAM lParam) const;
    void finishTextEdit(bool keep, bool byEnter = false);
    void finishTyping();
    void carryOut(const Request& request);
    void styleFrame() const;
    void setIcons();
    void setMouse(LPARAM lParam);

    HINSTANCE module_{};
    Controller& controller_;
    Pages pages_;
    Canvas canvas_;
    BackBuffer buffer_;
    Ui ui_;
    Ui::Input input_{};
    std::unique_ptr<Accessibility> accessibility_;
    HWND window_{};
    HWND edit_{};
    HFONT editFont_{};
    HBRUSH editBrush_{};
    WidgetId editing_{};
    RECT editShown_{}; // the part of the edit control that is not cut off
    bool editFresh_{}; // the key that opened it may still be held down
    HICON smallIcon_{};
    HICON largeIcon_{};
    float scale_{1.0f};
    bool inFrame_{};
    bool missedFrame_{}; // asked for while another one was being drawn
    bool shownOnce_{};
    bool hiddenWithOwner_{};
    bool tracking_{};
    Color frameColor_{};
};

} // namespace nppthemes
