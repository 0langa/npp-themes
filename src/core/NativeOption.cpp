#include "core/NativeOption.h"

#include <algorithm>
#include <iterator>
#include <utility>

#include "core/Controls.h"

namespace nppthemes {
namespace {

using Choice = NativeOption::Choice;
using Kind = NativeOption::Kind;
using Group = NativeOption::Group;

constexpr Choice toolbarSets[] = {{controls::toolbarSmall, L"Outline, small"},
                                  {controls::toolbarLarge, L"Outline, large"},
                                  {controls::toolbarFilledSmall, L"Filled, small"},
                                  {controls::toolbarFilledLarge, L"Filled, large"},
                                  {controls::toolbarStandard, L"Classic"}};
constexpr Choice caretShapes[] = {{0, L"Hidden"}, {1, L"Thin"},  {2, L"Medium"},
                                  {3, L"Thick"},  {4, L"Block"}, {5, L"Block after the letter"}};
constexpr Choice currentLineLooks[] = {{controls::currentLineNone, L"None"},
                                       {controls::currentLineBackground, L"Background"},
                                       {controls::currentLineFrame, L"Frame"}};
constexpr Choice foldLooks[] = {{controls::foldSimple, L"Plus and minus"},
                                {controls::foldArrow, L"Arrows"},
                                {controls::foldCircle, L"Circles"},
                                {controls::foldBox, L"Boxes"},
                                {controls::foldNone, L"Off"}};
constexpr Choice lineNumberWidths[] = {{controls::lineNumbersDynamic, L"As needed"},
                                       {controls::lineNumbersConstant, L"Fixed"}};
constexpr Choice wrapLooks[] = {{controls::wrapDefault, L"At the left edge"},
                                {controls::wrapAligned, L"Aligned"},
                                {controls::wrapIndented, L"Indented"}};
constexpr Choice lineEndLooks[] = {{controls::lineEndRounded, L"Badges"}, {controls::lineEndPlain, L"Plain text"}};
constexpr Choice invisibleLooks[] = {{controls::invisibleAbbreviation, L"Short names"},
                                     {controls::invisibleCodepoint, L"Code points"}};
constexpr Choice renderingModes[] = {{0, L"GDI, most compatible"},
                                     {1, L"DirectWrite"},
                                     {2, L"DirectWrite, keeps frames"},
                                     {3, L"DirectWrite, through GDI"},
                                     {4, L"DirectWrite, DirectX 11"}};
constexpr Choice dialogFontSizes[] = {{0, L"8"},  {1, L"9"},  {2, L"10"}, {3, L"11"}, {4, L"12"}, {5, L"14"},
                                      {6, L"16"}, {7, L"18"}, {8, L"20"}, {9, L"22"}, {10, L"24"}};

constexpr NativeOption table[] = {
    {"window.menuBar", Group::Window, Kind::Toggle, controls::hideMenuBar, L"Menu bar",
     L"When off, the Alt key brings it up", true},
    {"window.menuShortcuts",
     Group::Window,
     Kind::Toggle,
     controls::hideMenuShortcuts,
     L"Quick buttons in the menu bar",
     L"New file, list of tabs and close, at its right end",
     true,
     {},
     0,
     0,
     1,
     {},
     true},
    {"window.statusBar", Group::Window, Kind::Toggle, controls::hideStatusBar, L"Status bar", L"", true},
    {"window.shortTitle", Group::Window, Kind::Toggle, controls::shortTitle, L"Only the file name in the title bar",
     L""},

    {"toolbar.visible", Group::Toolbar, Kind::Toggle, controls::hideToolbar, L"Toolbar", L"", true},
    {"toolbar.icons",
     Group::Toolbar,
     Kind::Choice,
     controls::toolbarSmall,
     L"Icons",
     L"",
     false,
     toolbarSets,
     0,
     0,
     1,
     {},
     false,
     true},

    {"tabs.visible", Group::Tabs, Kind::Toggle, controls::hideTabs, L"Tab bar", L"", true},
    {"tabs.vertical", Group::Tabs, Kind::Toggle, controls::tabsVertical, L"Tabs on the left side", L""},
    {"tabs.multiLine", Group::Tabs, Kind::Toggle, controls::tabsMultiLine, L"Several rows of tabs",
     L"Instead of scrolling when there are many"},
    {"tabs.compact", Group::Tabs, Kind::Toggle, controls::tabsReduce, L"Small tabs", L""},
    {"tabs.colorBar", Group::Tabs, Kind::Toggle, controls::tabsColorBar, L"Accent line on the active tab", L""},
    {"tabs.inactive", Group::Tabs, Kind::Toggle, controls::tabsColorInactive, L"Darker inactive tabs", L""},
    {"tabs.alternateIcons",
     Group::Tabs,
     Kind::Toggle,
     controls::tabsAlternateIcons,
     L"Alternative file icons",
     L"",
     false,
     {},
     0,
     0,
     1,
     {},
     false,
     true},
    {"tabs.labelLength", Group::Tabs, Kind::Text, controls::tabsLabelLength, L"Longest tab name",
     L"Number of letters, 0 for no limit"},

    {"tabs.closeButton", Group::TabButtons, Kind::Toggle, controls::tabsCloseButton, L"Close button", L""},
    {"tabs.pinButton", Group::TabButtons, Kind::Toggle, controls::tabsPinButton, L"Pin button", L""},
    {"tabs.onlyPinned", Group::TabButtons, Kind::Toggle, controls::tabsOnlyPinned, L"Pin button only on pinned tabs",
     L""},
    {"tabs.buttonsOnInactive", Group::TabButtons, Kind::Toggle, controls::tabsButtonsOnInactive,
     L"Buttons on inactive tabs", L""},
    {"tabs.locked", Group::TabButtons, Kind::Toggle, controls::tabsLocked, L"Tabs can be moved", L"By dragging them",
     true},
    {"tabs.doubleClickCloses", Group::TabButtons, Kind::Toggle, controls::tabsDoubleClickCloses,
     L"Double-click closes a tab", L""},
    {"tabs.exitOnLast", Group::TabButtons, Kind::Toggle, controls::tabsExitOnLast,
     L"Closing the last tab exits Notepad++", L""},

    {"caret.shape", Group::Caret, Kind::List, controls::caretWidth, L"Caret", L"", false, caretShapes},
    {"caret.blinkRate",
     Group::Caret,
     Kind::Number,
     controls::caretBlinkRate,
     L"Blinking",
     L"Far right does not blink",
     false,
     {},
     50,
     2500,
     50,
     L"ms"},

    {"currentLine.look", Group::CurrentLine, Kind::Choice, controls::currentLineNone, L"Current line", L"", false,
     currentLineLooks},
    {"currentLine.frameWidth",
     Group::CurrentLine,
     Kind::Number,
     controls::currentLineFrameWidth,
     L"Frame width",
     L"",
     false,
     {},
     1,
     6,
     1,
     L"px"},

    {"margins.lineNumbers", Group::Margins, Kind::Toggle, controls::lineNumbers, L"Line numbers", L""},
    {"margins.lineNumberWidth", Group::Margins, Kind::Choice, controls::lineNumbersDynamic,
     L"Width of the line numbers", L"", false, lineNumberWidths},
    {"margins.fold", Group::Margins, Kind::Choice, controls::foldSimple, L"Fold markers", L"", false, foldLooks},
    {"margins.bookmarks", Group::Margins, Kind::Toggle, controls::bookmarkMargin, L"Margin for bookmarks", L""},
    {"margins.history",
     Group::Margins,
     Kind::Toggle,
     controls::historyInMargin,
     L"Changed lines in the margin",
     L"",
     false,
     {},
     0,
     0,
     1,
     {},
     true},
    {"margins.left",
     Group::Margins,
     Kind::Number,
     controls::paddingLeft,
     L"Space on the left",
     L"",
     false,
     {},
     0,
     30,
     1,
     L"px"},
    {"margins.right",
     Group::Margins,
     Kind::Number,
     controls::paddingRight,
     L"Space on the right",
     L"",
     false,
     {},
     0,
     30,
     1,
     L"px"},
    {"margins.border",
     Group::Margins,
     Kind::Number,
     controls::borderWidth,
     L"Gap around the text area",
     L"",
     false,
     {},
     0,
     30,
     1,
     L"px"},
    {"margins.edge", Group::Margins, Kind::Toggle, controls::borderHidden, L"Sunken edge around the text area", L"",
     true},
    {"margins.distractionFree",
     Group::Margins,
     Kind::Number,
     controls::distractionFreeWidth,
     L"Text width in distraction-free mode",
     L"A higher number gives more room to the text",
     false,
     {},
     3,
     9},

    {"marks.word", Group::Marks, Kind::Toggle, controls::highlightWord, L"Highlight other uses of the selected word",
     L""},
    {"marks.wordOtherView", Group::Marks, Kind::Toggle, controls::highlightWordOtherView, L"Also in the second view",
     L""},
    {"marks.tags", Group::Marks, Kind::Toggle, controls::highlightTags, L"Highlight matching tags",
     L"HTML, XML and PHP"},
    {"marks.tagAttributes", Group::Marks, Kind::Toggle, controls::highlightTagAttributes,
     L"Highlight their attributes too", L""},
    {"marks.historyInText",
     Group::Marks,
     Kind::Toggle,
     controls::historyInText,
     L"Underline changed text",
     L"",
     false,
     {},
     0,
     0,
     1,
     {},
     true},
    {"marks.edgeColumns", Group::Marks, Kind::Text, controls::edgeColumns, L"Vertical lines at columns",
     L"One or more numbers, such as 80 120"},
    {"marks.edgeAsBackground", Group::Marks, Kind::Toggle, controls::edgeAsBackground, L"Tint text beyond the column",
     L"Instead of a line, with a single column"},

    {"text.selectedColor", Group::Text, Kind::Toggle, controls::selectedTextColor, L"Own color for selected text",
     L"Otherwise selected text keeps its colors"},
    {"text.smoothFont", Group::Text, Kind::Toggle, controls::smoothFont, L"Smoother letters", L""},
    {"text.wrap", Group::Text, Kind::Choice, controls::wrapDefault, L"Wrapped lines start", L"", false, wrapLooks},
    {"text.scrollBeyondEnd", Group::Text, Kind::Toggle, controls::scrollBeyondEnd, L"Scroll past the last line", L""},
    {"text.lineEnds", Group::Text, Kind::Choice, controls::lineEndRounded, L"Line ends", L"When they are shown", false,
     lineEndLooks},
    {"text.lineEndColor", Group::Text, Kind::Toggle, controls::lineEndCustomColor, L"Quiet color for line ends", L""},
    {"text.invisible", Group::Text, Kind::Choice, controls::invisibleAbbreviation, L"Invisible characters",
     L"When they are shown", false, invisibleLooks},
    {"text.invisibleColor", Group::Text, Kind::Toggle, controls::invisibleCustomColor,
     L"Quiet color for invisible characters", L""},
    {"text.rendering",
     Group::Text,
     Kind::List,
     controls::renderingMode,
     L"Text drawing",
     L"",
     false,
     renderingModes,
     0,
     0,
     1,
     {},
     true},

    // What Notepad++ calls "Global override". The plugin's themes have plain text for it.
    {"overrides.text", Group::Overrides, Kind::Toggle, controls::overrideText, L"No syntax colors",
     L"All code in the color of plain text"},
    {"overrides.background", Group::Overrides, Kind::Toggle, controls::overrideBackground, L"No colored backgrounds",
     L""},
    {"overrides.bold", Group::Overrides, Kind::Toggle, controls::overrideBold, L"No bold text", L""},
    {"overrides.italic", Group::Overrides, Kind::Toggle, controls::overrideItalic, L"No italic text", L""},
    {"overrides.underline", Group::Overrides, Kind::Toggle, controls::overrideUnderline, L"No underlined text", L""},
    {"overrides.font", Group::Overrides, Kind::Toggle, controls::overrideFont, L"Only one font", L""},
    {"overrides.fontSize", Group::Overrides, Kind::Toggle, controls::overrideFontSize, L"Only one font size", L""},

    {"dialogs.fontSize",
     Group::Dialogs,
     Kind::List,
     controls::dialogFontSize,
     L"Font size in dialogs",
     L"",
     false,
     dialogFontSizes,
     0,
     0,
     1,
     {},
     true},
    {"dialogs.findMonospaced",
     Group::Dialogs,
     Kind::Toggle,
     controls::findMonospaced,
     L"Fixed-width font in the Find dialog",
     L"",
     false,
     {},
     0,
     0,
     1,
     {},
     true},
    {"dialogs.peekOnTab", Group::Dialogs, Kind::Toggle, controls::peekOnTab,
     L"Preview a document by pointing at its tab", L""},
    {"dialogs.peekOnMap", Group::Dialogs, Kind::Toggle, controls::peekOnMap,
     L"Preview while pointing at the document map", L""},
};

/// What is not 0 in a freshly installed Notepad++. Light mode starts with other toolbar icons than dark mode.
constexpr std::pair<std::string_view, std::string_view> freshValues[] = {
    {"option.window.menuBar", "1"},
    {"option.window.menuShortcuts", "1"},
    {"option.window.statusBar", "1"},
    {"option.toolbar.visible", "1"},
    {"light.option.toolbar.icons", "4"},
    {"option.tabs.visible", "1"},
    {"option.tabs.compact", "1"},
    {"option.tabs.colorBar", "1"},
    {"option.tabs.inactive", "1"},
    {"option.tabs.closeButton", "1"},
    {"option.tabs.pinButton", "1"},
    {"option.tabs.locked", "1"},
    {"option.caret.shape", "1"},
    {"option.caret.blinkRate", "600"},
    {"option.currentLine.look", "1"},
    {"option.currentLine.frameWidth", "1"},
    {"option.margins.lineNumbers", "1"},
    {"option.margins.fold", "3"},
    {"option.margins.bookmarks", "1"},
    {"option.margins.history", "1"},
    {"option.margins.border", "2"},
    {"option.margins.edge", "1"},
    {"option.margins.distractionFree", "4"},
    {"option.marks.word", "1"},
    {"option.marks.tags", "1"},
    {"option.marks.tagAttributes", "1"},
    {"option.marks.edgeColumns", ""},
    {"option.text.wrap", "1"},
    {"option.text.scrollBeyondEnd", "1"},
    {"option.text.rendering", "1"},
};

constexpr std::string_view dialogFont = "dialogFont";

} // namespace

std::span<const NativeOption> nativeOptions() {
    return table;
}

const NativeOption* findNativeOption(std::string_view id) {
    const auto found =
        std::find_if(std::begin(table), std::end(table), [id](const auto& entry) { return entry.id == id; });
    return found == std::end(table) ? nullptr : found;
}

bool isHabit(std::string_view id) {
    constexpr std::string_view habits[] = {"tabs.locked", "tabs.doubleClickCloses", "tabs.exitOnLast",
                                           "dialogs.peekOnTab", "dialogs.peekOnMap"};
    return std::find(std::begin(habits), std::end(habits), id) != std::end(habits);
}

std::string capturedName(const NativeOption& option, bool dark) {
    return std::string(!option.perMode ? "" : dark ? "dark." : "light.") + "option." + std::string(option.id);
}

bool namesOption(std::string_view capturedName) {
    return capturedName == dialogFont || capturedName.starts_with("option.") ||
           capturedName.starts_with("light.option.") || capturedName.starts_with("dark.option.");
}

const std::map<std::string, std::string>& freshOptions() {
    static const auto options = [] {
        std::map<std::string, std::string> all{{std::string(dialogFont), "MS Shell Dlg"}};
        for (const auto& option : table) {
            for (const bool dark : {false, true}) {
                all[capturedName(option, dark)] = "0";
            }
        }
        for (const auto& [name, value] : freshValues) {
            all.at(std::string(name)) = value;
        }
        return all;
    }();
    return options;
}

} // namespace nppthemes
