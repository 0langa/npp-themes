#pragma once

#include <cstdint>

namespace nppthemes {

/// Everything about the window frame that the plugin itself takes care of.
struct FrameOptions {
    enum class TitleBar : std::uint8_t {
        Windows, // as Windows draws it
        Colored, // in the theme's colors (Windows 11)
        Merged,  // title, menu and window buttons share one row
    };
    enum class Corners : std::uint8_t { Windows, Square, Round, SlightlyRound };
    enum class TitleText : std::uint8_t { FileAndFolder, File, FullPath, Nothing };
    enum class Border : std::uint8_t { Theme, Accent, Windows };

    TitleBar titleBar{TitleBar::Colored};
    Border border{Border::Theme};
    Corners corners{Corners::Windows};
    int opacity{100}; // percent
    bool menus{true};
    bool scrollBars{true};
    bool scrollMarks{true}; // bookmarks, changes and found words in the scroll bar

    int rowHeight{36}; // of the merged title bar
    bool icon{true};
    TitleText titleText{TitleText::FileAndFolder};

    friend bool operator==(const FrameOptions&, const FrameOptions&) = default;
};

} // namespace nppthemes
