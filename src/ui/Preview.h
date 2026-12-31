#pragma once

#include <string_view>

#include "core/FrameOptions.h"
#include "core/Theme.h"
#include "ui/Canvas.h"

namespace nppthemes {

/// Which parts of the window a small preview shows.
struct PreviewParts {
    FrameOptions::TitleBar titleBar{FrameOptions::TitleBar::Merged};
    bool toolbar{};
    bool tabs{true};
    bool compactTabs{};
    bool statusBar{true};
};

/// A small picture of the window with a theme, made of simple shapes.
void drawWindowPreview(Canvas& canvas, const Rect& area, const Palette& palette, const PreviewParts& parts = {});

enum class Sample : std::uint8_t { Cpp, Python, Html, Json };
/// A piece of code in the theme's colors, with margins, selection and current line.
void drawCodePreview(Canvas& canvas, const Rect& area, const Palette& palette, Sample sample,
                     std::wstring_view fontFamily);

} // namespace nppthemes
