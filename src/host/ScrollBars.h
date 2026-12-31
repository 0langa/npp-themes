#pragma once

#include <array>
#include <vector>

#include <windows.h>

#include "core/Theme.h"
#include "host/Host.h"
#include "ui/Canvas.h"

namespace nppthemes {

/// Scroll bars in the theme's colors for the text areas. Windows only has a black and a light gray kind.
///
/// Notepad++'s own scroll bars stay where they are and keep doing the counting. A small window of the same size lies on
/// each of them and shows the same thing in other colors.
class ScrollBars {
  public:
    explicit ScrollBars(const Host& host) : host_(host) {}
    ~ScrollBars() {
        stop();
    }
    ScrollBars(const ScrollBars&) = delete;
    ScrollBars& operator=(const ScrollBars&) = delete;

    /// `marks` adds small lines where bookmarks, changes and found words are.
    void start(HINSTANCE module, const Palette& palette, bool marks);
    void stop();

  private:
    struct Mark {
        float place{}; // 0 at the top, 1 at the bottom
        Color color;
        bool right{}; // changes are on the left side, everything else on the right

        friend bool operator==(const Mark&, const Mark&) = default;
    };
    struct Bar {
        HWND window{};
        HWND editor{};
        bool vertical{};
        bool hot{};
        bool dragging{};
        float grab{}; // where in the thumb the mouse took it
        SCROLLINFO shown{};
        std::vector<Mark> marks;
    };

    static LRESULT CALLBACK barProcedure(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK editorProcedure(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

    LRESULT onBarMessage(Bar& bar, UINT message, WPARAM wParam, LPARAM lParam);
    void place(Bar& bar);
    void follow(HWND editor);
    void paint(Bar& bar, HDC dc);
    void scrollTo(Bar& bar, int position) const;
    void collectMarks(Bar& bar) const;
    /// The thumb's start and length along the bar, in pixels.
    [[nodiscard]] static std::pair<float, float> thumb(const Bar& bar);

    const Host& host_;
    Palette palette_{};
    bool marks_{};
    bool active_{};
    std::array<Bar, 4> bars_{};
    Canvas canvas_;
    BackBuffer buffer_;
};

} // namespace nppthemes
