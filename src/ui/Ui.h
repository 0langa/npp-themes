#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/Theme.h"
#include "ui/Canvas.h"

namespace nppthemes {

using WidgetId = std::uint32_t;

/// The colors of the plugin's own window. They come from the active theme, so the window previews it.
struct UiColors {
    Color sidebar;
    Color background;
    Color surface;
    Color surfaceHover;
    Color border;
    Color text;
    Color muted;
    Color disabled;
    Color accent;
    Color onAccent;
    Color danger;
    bool dark{true};

    [[nodiscard]] static UiColors from(const Palette& palette);
    /// The background of text fields.
    [[nodiscard]] Color field() const {
        return mix(background, text, dark ? 0.02 : 0.0);
    }
};

/// What a widget is, for screen readers and for tests.
enum class WidgetRole : std::uint8_t {
    Button,
    Toggle,
    Choice,
    List,
    Slider,
    TextField,
    Color,
    Tab,
    Card,
    Text,
    Heading
};

struct WidgetInfo {
    WidgetId id{};
    WidgetRole role{};
    Rect area;  // in the window, after scrolling
    Rect shown; // the part of it that is in view
    std::wstring name;
    std::wstring value;
    std::wstring help; // what else its row says
    bool enabled{true};
    bool on{};
    bool focusable{true};
    float number{};
    float minimum{};
    float maximum{};
    float step{};
};

enum class ButtonLook : std::uint8_t { Normal, Primary, Quiet, Danger };

/// A small immediate-mode toolkit: every frame, the window describes what it shows and gets the answers right away.
/// It draws through `Canvas`, supports keyboard and mouse, and keeps a list of its widgets for screen readers.
class Ui {
  public:
    struct Input {
        Point mouse{-1, -1};
        bool pressed{};
        bool released{};
        bool down{};
        bool doubleClicked{};
        float wheel{};
        int key{}; // virtual key code
        wchar_t letter{};
        bool shift{};
        bool control{};
    };
    /// An action from a screen reader or a test, carried out in the next frame.
    struct Action {
        WidgetId id{};
        std::optional<float> number{};
        std::optional<std::wstring> text{};
        bool onlyFocus{}; // goes there without pressing it
    };
    struct TextEdit {
        WidgetId id{};
        Rect field; // the whole of it takes clicks
        Rect area;  // where the text goes
        Rect shown; // the part of that which is in view
        std::wstring name;
        std::wstring text;
        bool live{}; // report every change rather than the final text
    };

    static constexpr float rowHeight = 56.0f;
    static constexpr float gap = 4.0f;

    // ---- Frame
    void begin(Canvas& canvas, Size size, const UiColors& colors, const Input& input, double time);
    /// True when something is still moving and another frame should follow soon.
    [[nodiscard]] bool end();
    void perform(Action action) {
        action_ = action;
    }
    void focus(WidgetId id) {
        focused_ = id;
    }

    [[nodiscard]] Canvas& canvas() {
        return *canvas_;
    }
    [[nodiscard]] const UiColors& colors() const {
        return colors_;
    }
    [[nodiscard]] const std::vector<WidgetInfo>& widgets() const {
        return widgets_;
    }
    [[nodiscard]] WidgetId focused() const {
        return focused_;
    }
    [[nodiscard]] bool popupOpen() const {
        return popup_ != 0;
    }
    void closePopup() {
        popup_ = 0;
    }
    [[nodiscard]] bool wantsHandCursor() const {
        return handCursor_;
    }
    [[nodiscard]] bool wantsTextCursor() const {
        return textCursor_;
    }
    /// Reads the color under the mouse, anywhere on the screen.
    std::function<Color()> screenColor;

    // ---- Text fields are edited by a real edit control, which the window places where the ui asks for it.
    [[nodiscard]] const std::optional<TextEdit>& textEdit() const {
        return textEdit_;
    }
    /// `byEnter` when Enter ended the typing rather than a click elsewhere.
    void textChanged(const std::wstring& text, bool finished, bool byEnter = false);
    void cancelText();
    /// Why something that was typed has not been accepted, once.
    [[nodiscard]] std::optional<std::wstring> takeComplaint() {
        return std::exchange(complaint_, std::nullopt);
    }
    /// Whether Escape closes something in the window rather than the window itself.
    [[nodiscard]] bool wantsEscape() const {
        return popup_ != 0 || nameRow_ != 0;
    }

    // ---- Layout: a column that grows downwards
    void setColumn(const Rect& area);
    [[nodiscard]] const Rect& column() const {
        return column_;
    }
    [[nodiscard]] Rect take(float height, float after = gap);
    void space(float height) {
        column_.y += height;
    }
    void beginScroll(WidgetId id, const Rect& viewport, float padding);
    void endScroll();
    [[nodiscard]] bool visible(const Rect& area) const {
        return area.overlaps(clip_);
    }

    // ---- Search: rows that do not match the words disappear
    void setSearch(std::wstring words);
    [[nodiscard]] bool searching() const {
        return !search_.empty();
    }
    [[nodiscard]] bool matches(std::wstring_view label, std::wstring_view hint = {}) const;

    // ---- Widgets
    void heading(std::wstring_view text);
    /// A section title that waits for the first row after it. While searching it only appears above a match.
    void section(std::wstring_view text);
    /// A section title right away.
    void title(std::wstring_view text);
    void paragraph(std::wstring_view text, float size = 13.0f);
    /// The logo with a name and a line about it.
    void logoRow(std::wstring_view name, std::wstring_view details);

    bool button(std::string_view key, const Rect& area, std::wstring_view text, ButtonLook look = ButtonLook::Normal,
                wchar_t symbol = 0, bool enabled = true);
    bool iconButton(std::string_view key, const Rect& area, wchar_t symbol, std::wstring_view name, bool on = false);
    bool navigation(std::string_view key, const Rect& area, std::wstring_view text, wchar_t symbol, bool selected);
    /// One of a few choices, side by side at the right end of `area`.
    bool segments(std::string_view key, const Rect& area, std::span<const std::wstring_view> texts, int& selected);
    [[nodiscard]] float segmentsWidth(std::span<const std::wstring_view> texts);

    // Rows: a label on the left, the control on the right. All return true when the user changed the value.
    bool toggleRow(std::string_view key, std::wstring_view label, std::wstring_view hint, bool& value,
                   bool enabled = true);
    bool segmentRow(std::string_view key, std::wstring_view label, std::wstring_view hint,
                    std::span<const std::wstring_view> texts, int& selected);
    bool listRow(std::string_view key, std::wstring_view label, std::wstring_view hint,
                 std::span<const std::wstring> texts, int& selected, bool previewFonts = false);
    /// `shown` replaces the number on display.
    bool sliderRow(std::string_view key, std::wstring_view label, std::wstring_view hint, int& value, int minimum,
                   int maximum, int step, std::wstring_view unit, std::wstring_view shown = {});
    /// A slider on one line. A double-click sets it back to zero.
    bool miniSlider(std::string_view key, const Rect& area, std::wstring_view label, int& value, int minimum,
                    int maximum);
    bool textRow(std::string_view key, std::wstring_view label, std::wstring_view hint, std::wstring& value,
                 float width = 160.0f);
    bool buttonRow(std::string_view key, std::wstring_view label, std::wstring_view hint, std::wstring_view text,
                   ButtonLook look = ButtonLook::Normal, bool enabled = true);
    enum class NameAnswer : std::uint8_t { None, Accepted, Canceled };
    /// Asks for a name. The caret is in the field from the start, Enter accepts and Escape cancels.
    NameAnswer nameRow(std::string_view key, std::wstring_view label, std::wstring_view hint, std::wstring& name,
                       std::wstring_view accept);

    /// A color with its name. Opens a picker; `suggestions` are offered in it.
    bool colorCell(std::string_view key, const Rect& area, std::wstring_view label, std::wstring_view hint,
                   Color& value, std::span<const Color> suggestions);
    /// A button with a letter in the style it stands for, such as a bold B.
    bool letterToggle(std::string_view key, const Rect& area, std::wstring_view letter, const TextLook& look,
                      std::wstring_view name, bool on);
    /// `name` is for screen readers, `placeholder` shows while the field is empty. A button of the caller's can take up
    /// the last part of the field, `reserved` wide.
    bool textField(std::string_view key, const Rect& area, std::wstring_view name, std::wstring_view placeholder,
                   std::wstring& value, bool live, wchar_t symbol = 0, float reserved = 0);

    /// Something of the caller's own making that can be clicked.
    struct Contact {
        bool clicked{};
        bool hovered{};
        bool focused{};
        float hover{}; // 0 to 1, animated
    };
    Contact contact(std::string_view key, const Rect& area, WidgetRole role, std::wstring_view name, bool on = false);
    /// A small button inside a color cell that makes the color automatic again. Asked before the cell, drawn after it,
    /// so that a click on it is not a click on the cell.
    Contact cellReset(std::string_view key, const Rect& cell, std::wstring_view name);
    void drawCellReset(const Rect& cell, const Contact& state);

    /// Opens a small menu at a place; `menuResult` reports the chosen entry once.
    void openMenu(std::string_view key, Point at, std::vector<std::wstring> entries);
    [[nodiscard]] std::optional<int> menuResult(std::string_view key);

    [[nodiscard]] WidgetId id(std::string_view key) const;
    [[nodiscard]] float animate(WidgetId id, float target, float seconds = 0.12f);

  private:
    struct Interaction {
        bool hot{};
        bool active{};
        bool clicked{};
        bool focused{};
    };
    struct Scroll {
        float offset{};
        float target{};
        float content{};
    };
    struct Popup {
        Rect area;
        std::function<void(const Rect&)> draw;
    };

    /// Something changed after parts of this frame were drawn, so another one has to follow.
    void drawAgain() {
        animating_ = true;
    }
    Interaction interact(WidgetId id, const Rect& area, bool enabled = true);
    WidgetInfo& describe(WidgetId id, WidgetRole role, const Rect& area, std::wstring_view name);
    /// Tells what the last widgets belong to, for those whose own names do not say it.
    void explain(std::size_t count, std::wstring_view label, std::wstring_view hint);
    void focusRing(const Rect& area, float radius, bool focused);
    [[nodiscard]] Rect rowBack(WidgetId id, std::wstring_view label, std::wstring_view hint, float controlWidth,
                               bool enabled);
    void drawToggle(const Rect& area, WidgetId id, bool on, bool enabled);
    /// Handles mouse and keys of a slider. Returns true when the value changed.
    bool slide(WidgetId id, const Rect& track, const Rect& reach, int& value, int minimum, int maximum, int step,
               Interaction& state);
    void drawTrack(const Rect& track, WidgetId id, float part, float origin, bool hot);
    [[nodiscard]] Rect popupBelow(const Rect& anchor, Size size) const;
    void drawList(const Rect& area, WidgetId id, std::span<const std::wstring> texts, int selected, bool previewFonts);
    void drawColorPicker(const Rect& area, WidgetId id, Color value, std::span<const Color> suggestions);
    [[nodiscard]] bool popupKey(int key);
    void moveFocus(int direction);
    /// Scrolls the page so far that `area` can be seen when it has come to rest.
    void bringIntoView(const Rect& area);

    Canvas* canvas_{};
    UiColors colors_{};
    Input input_{};
    Input outer_{}; // the real input while a popup takes the mouse
    Size size_{};
    double time_{};
    double lastTime_{};
    bool animating_{};
    bool handCursor_{};
    bool textCursor_{};
    bool keyboardUsed_{};

    std::vector<WidgetInfo> widgets_;
    WidgetId active_{};
    WidgetId focused_{};
    std::optional<Action> action_;
    std::unordered_map<WidgetId, float> animations_;

    Rect column_{};
    Rect clip_{};
    std::unordered_map<WidgetId, Scroll> scrolls_;
    WidgetId scroll_{};
    Rect scrollView_{};
    float scrollStart_{};
    float scrolled_{}; // how far the page is on display, in whole pixels

    std::wstring search_;
    std::wstring pendingSection_;

    WidgetId popup_{};
    bool popupFresh_{};
    std::optional<Popup> popupContent_;
    float popupScroll_{};
    int popupIndex_{};
    std::wstring popupTyped_;
    double popupTypedAt_{};
    bool popupLetterDrawn_{}; // in the last frame
    std::optional<std::pair<WidgetId, int>> chosen_;
    std::optional<std::pair<WidgetId, Color>> picked_;
    Hsv pickerColor_{};
    int pickerDrag_{};
    Point menuAt_{};
    std::vector<std::wstring> menuEntries_;

    std::optional<TextEdit> textEdit_;
    bool textEditDrawn_{}; // in this frame, even if out of view
    bool revealText_{};    // the field has just been opened or typed into
    std::optional<std::pair<WidgetId, std::wstring>> typed_;
    bool typedFinished_{};
    bool typedByEnter_{};
    std::optional<std::wstring> complaint_;
    WidgetId canceledText_{}; // the field that Escape was pressed in
    WidgetId nameRow_{};      // on display since the last frame
    bool nameRowShown_{};
    bool nameRowOpens_{}; // until it can be seen, then typing starts
};

} // namespace nppthemes
