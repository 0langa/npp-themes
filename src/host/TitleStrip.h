#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <windows.h>

#include "core/FrameOptions.h"
#include "core/Theme.h"
#include "host/Host.h"
#include "ui/Accessibility.h"
#include "ui/Canvas.h"

namespace nppthemes {

/// One slim row with the menu, the document's name and the window buttons, in place of title bar and menu bar.
///
/// The row is an extra band of Notepad++'s own toolbar area, so Notepad++ arranges everything below it by itself. The
/// window keeps its normal frame style, which keeps snapping, shadows and animations working.
class TitleStrip {
  public:
    explicit TitleStrip(const Host& host) : host_(host) {}
    ~TitleStrip() {
        detach();
    }
    TitleStrip(const TitleStrip&) = delete;
    TitleStrip& operator=(const TitleStrip&) = delete;

    bool attach(HINSTANCE module);
    void detach();
    [[nodiscard]] bool attached() const {
        return strip_ != nullptr;
    }
    void setLook(const Palette& palette, const FrameOptions& options);

    /// Gets the main window's messages first. Empty when they should take their normal way.
    [[nodiscard]] std::optional<LRESULT> handle(HWND window, UINT message, WPARAM wParam, LPARAM lParam);

    /// Opens a menu by its position, as a click on its name does.
    void openMenu(int index, bool fromKeyboard);

  private:
    struct Entry {
        std::wstring label;
        wchar_t accessKey{};
        int accessKeyAt{-1};
        int position{}; // in the menu
        UINT command{}; // for entries without a submenu
        wchar_t symbol{};
        Rect area;
        bool hidden{}; // does not fit

        /// The quick buttons are only symbols, this is what they do.
        [[nodiscard]] std::wstring name() const;
    };

    static LRESULT CALLBACK stripProcedure(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK bandProcedure(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    static LRESULT CALLBACK menuFilter(int code, WPARAM wParam, LPARAM lParam);

    [[nodiscard]] LRESULT onStripMessage(UINT message, WPARAM wParam, LPARAM lParam);
    [[nodiscard]] bool frameApplies() const;
    [[nodiscard]] int frameThickness() const;
    [[nodiscard]] float scale() const;
    [[nodiscard]] int hitTest(POINT client) const;
    [[nodiscard]] int entryAt(Point point) const;
    void dropMenuBar() const;
    void readMenu();
    void arrange();
    void paint(HDC dc);
    void drawTitle(const Rect& area);
    void drawWindowButton(int code, wchar_t symbol);
    void resizeBand();
    void setHot(int code);
    void pressButton(int code);
    void enterKeyboardMode();
    void leaveKeyboardMode(bool restoreFocus);
    void runEntry(int index, bool fromKeyboard);
    void showOverflow();
    [[nodiscard]] Rect buttonArea(int code) const;
    [[nodiscard]] std::vector<WidgetInfo> describe() const;
    void invalidate() const;

    const Host& host_;
    HWND strip_{};
    HWND bands_{};
    HMENU menu_{};
    bool menuHidden_{}; // by Notepad++'s own option. A button stands for the menu then.
    Palette palette_{};
    FrameOptions options_{};
    Canvas canvas_;
    BackBuffer buffer_;
    std::unique_ptr<Accessibility> accessibility_;
    std::vector<Entry> entries_;
    Rect overflowArea_{};
    Rect titleArea_{};
    float width_{};
    float height_{};

    int hotButton_{}; // HTMINBUTTON, HTMAXBUTTON or HTCLOSE
    int pressedButton_{};
    int hotEntry_{-1};
    int openEntry_{-1};
    int nextEntry_{-1};
    bool ignoreNextPress_{};
    bool keyboardMode_{};
    HWND previousFocus_{};
    HMENU selectedMenu_{};
    UINT selectedFlags_{};
    POINT menuOpenedAt_{};
    bool drawingBands_{};
};

} // namespace nppthemes
