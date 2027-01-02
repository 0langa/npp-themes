#pragma once

/// Numbers of the controls in Notepad++'s Preferences dialog and Style Configurator. Notepad++'s translation files use
/// the same numbers. Compared in the sources of 13 releases from 8.5.8 to 8.9.9.1: none of them has changed.
namespace nppthemes::controls {

inline constexpr int pageList = 6002;

// General
inline constexpr int hideMenuBar = 6122;
inline constexpr int hideMenuShortcuts = 6132;
inline constexpr int hideStatusBar = 6134;
inline constexpr int dialogFontSize = 7167;
inline constexpr int dialogFontName = 7169;

// Toolbar
inline constexpr int hideToolbar = 6102;
inline constexpr int toolbarSmall = 6103;
inline constexpr int toolbarLarge = 6104;
inline constexpr int toolbarFilledSmall = 6129;
inline constexpr int toolbarFilledLarge = 6130;
inline constexpr int toolbarStandard = 6105;
inline constexpr int toolbarColorWhole = 6012;
inline constexpr int toolbarColorPartial = 6013;
inline constexpr int toolbarColorDefault = 6015;
inline constexpr int toolbarColorCustom = 6024;

// Tab bar
inline constexpr int hideTabs = 6118;
inline constexpr int tabsVertical = 6120;
inline constexpr int tabsMultiLine = 6119;
inline constexpr int tabsLocked = 6108;
inline constexpr int tabsDoubleClickCloses = 6113;
inline constexpr int tabsExitOnLast = 6121;
inline constexpr int tabsLabelLength = 6137;
inline constexpr int tabsReduce = 6107;
inline constexpr int tabsAlternateIcons = 6128;
inline constexpr int tabsColorInactive = 6109;
inline constexpr int tabsColorBar = 6110;
inline constexpr int tabsCloseButton = 6112;
inline constexpr int tabsPinButton = 6115;
inline constexpr int tabsOnlyPinned = 6135;
inline constexpr int tabsButtonsOnInactive = 6111;

// Editing
inline constexpr int currentLineNone = 6652;
inline constexpr int currentLineBackground = 6653;
inline constexpr int currentLineFrame = 6654;
inline constexpr int currentLineFrameWidth = 6656;
inline constexpr int caretWidth = 6218;
inline constexpr int caretBlinkRate = 6220;
inline constexpr int wrapDefault = 6228;
inline constexpr int wrapAligned = 6229;
inline constexpr int wrapIndented = 6230;
inline constexpr int smoothFont = 6215;
inline constexpr int scrollBeyondEnd = 6236;
inline constexpr int selectedTextColor = 6225;
inline constexpr int lineEndRounded = 6248;
inline constexpr int lineEndPlain = 6249;
inline constexpr int lineEndCustomColor = 6250;
inline constexpr int invisibleAbbreviation = 6254;
inline constexpr int invisibleCodepoint = 6255;
inline constexpr int invisibleCustomColor = 6256;

// Dark mode
inline constexpr int darkModeOff = 7131;
inline constexpr int darkModeOn = 7132;
inline constexpr int darkModeFollowWindows = 7133;
inline constexpr int darkModeFirstTone = 7102; // black, red, green, blue, -, purple, cyan, olive
inline constexpr int darkModeCustom = 7115;
inline constexpr int colorContent = 7116;
inline constexpr int colorHover = 7117;
inline constexpr int colorControl = 7118;
inline constexpr int colorDialog = 7119;
inline constexpr int colorError = 7120;
inline constexpr int colorText = 7121;
inline constexpr int colorDarkerText = 7122;
inline constexpr int colorDisabledText = 7123;
inline constexpr int colorEdge = 7124;
inline constexpr int colorLink = 7125;
inline constexpr int colorHoverEdge = 7126;
inline constexpr int colorDisabledEdge = 7127;

// Margins, border and edge
inline constexpr int foldSimple = 6202;
inline constexpr int foldArrow = 6203;
inline constexpr int foldCircle = 6204;
inline constexpr int foldBox = 6205;
inline constexpr int foldNone = 6226;
inline constexpr int borderWidth = 6233;
inline constexpr int borderHidden = 6235;
inline constexpr int edgeColumns = 6238;
inline constexpr int edgeAsBackground = 6213;
inline constexpr int historyInMargin = 6223;
inline constexpr int historyInText = 6296;
inline constexpr int lineNumbers = 6206;
inline constexpr int lineNumbersDynamic = 6292;
inline constexpr int lineNumbersConstant = 6293;
inline constexpr int paddingLeft = 6240;
inline constexpr int paddingRight = 6241;
inline constexpr int distractionFreeWidth = 6224;
inline constexpr int bookmarkMargin = 6207;

// Highlighting, searching and miscellaneous
inline constexpr int highlightWord = 6326;
inline constexpr int highlightWordOtherView = 6340;
inline constexpr int highlightTags = 6327;
inline constexpr int highlightTagAttributes = 6328;
inline constexpr int findMonospaced = 6902;
inline constexpr int renderingMode = 6362;
inline constexpr int shortTitle = 6331;
inline constexpr int peekOnTab = 6345;
inline constexpr int peekOnMap = 6346;

// Style Configurator
inline constexpr int themeList = 2307;
inline constexpr int saveStyles = 2301;
inline constexpr int overrideText = 2226;
inline constexpr int overrideBackground = 2227;
inline constexpr int overrideFont = 2228;
inline constexpr int overrideFontSize = 2229;
inline constexpr int overrideBold = 2230;
inline constexpr int overrideItalic = 2231;
inline constexpr int overrideUnderline = 2232;

[[nodiscard]] constexpr bool inStyleConfigurator(int control) {
    return control >= 2200 && control < 2400;
}

} // namespace nppthemes::controls
