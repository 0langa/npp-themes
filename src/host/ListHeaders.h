#pragma once

#include <windows.h>

#include "core/Theme.h"
#include "ui/Canvas.h"

namespace nppthemes {

/// Draws the column headers of lists, which Windows only knows in black and in white.
class ListHeaders {
  public:
    /// No palette leaves them to Windows.
    void setPalette(const Palette* palette) {
        palette_ = palette;
    }
    /// Takes over the window if it is a header, or gives it back when there is no palette.
    void consider(HWND window);

  private:
    static LRESULT CALLBACK procedure(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    void paint(HWND header);

    const Palette* palette_{};
    BackBuffer buffer_;
};

} // namespace nppthemes
