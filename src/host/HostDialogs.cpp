#include "host/HostDialogs.h"

#include <algorithm>
#include <climits>
#include <cwchar>
#include <iterator>
#include <utility>

#include <commctrl.h>

#include "core/Controls.h"

namespace nppthemes {
namespace {

constexpr UINT refreshDarkMode = WM_USER + 59;   // NPPM_INTERNAL_REFRESHDARKMODE
constexpr UINT colorPicked = WM_USER + 6000 + 1; // WM_PICKUP_COLOR, what its color popup sends to a color button
constexpr int openPreferences = 48011;           // IDM_SETTING_PREFERENCE
constexpr int openStyleConfigurator = 46001;     // IDM_LANGSTYLE_CONFIG_DLG
constexpr UINT_PTR stayHiddenId = 1;
constexpr int firstVersionWithoutPopup = 8890;
// Before this one, the buttons beside the labels for content and for dialogs each change the color of the other.
constexpr int firstVersionWithRightLabels = 8800;

[[nodiscard]] std::wstring className(HWND window) {
    wchar_t buffer[64]{};
    ::GetClassNameW(window, buffer, static_cast<int>(std::size(buffer)));
    return buffer;
}

LRESULT CALLBACK stayHidden(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR) {
    if (message == WM_WINDOWPOSCHANGING) {
        auto& position = *reinterpret_cast<WINDOWPOS*>(lParam);
        position.flags = (position.flags & ~static_cast<UINT>(SWP_SHOWWINDOW)) | SWP_NOACTIVATE;
    } else if (message == WM_NCDESTROY) {
        ::RemoveWindowSubclass(window, stayHidden, id);
    }
    return ::DefSubclassProc(window, message, wParam, lParam);
}

/// While it lives, nothing takes the focus and message boxes are skipped. One dialog may open if it is expected, but it
/// does not appear.
class QuietScope {
  public:
    explicit QuietScope(bool expectsDialog = false) : previous_(current_), expectsDialog_(expectsDialog) {
        current_ = this;
        if (previous_ == nullptr) { // one hook serves all nested scopes
            hook_ = ::SetWindowsHookExW(WH_CBT, hookProcedure, nullptr, ::GetCurrentThreadId());
        }
    }
    ~QuietScope() {
        if (hook_ != nullptr) {
            ::UnhookWindowsHookEx(hook_);
        }
        if (dialog_ != nullptr) {
            ::RemoveWindowSubclass(dialog_, stayHidden, stayHiddenId);
        }
        current_ = previous_;
    }
    QuietScope(const QuietScope&) = delete;
    QuietScope& operator=(const QuietScope&) = delete;

    [[nodiscard]] HWND dialog() const {
        return dialog_;
    }

  private:
    static LRESULT CALLBACK hookProcedure(int code, WPARAM wParam, LPARAM lParam) {
        auto* self = current_;
        if (self != nullptr && code == HCBT_CREATEWND) {
            const auto window = reinterpret_cast<HWND>(wParam);
            const auto& created = *reinterpret_cast<CBT_CREATEWNDW*>(lParam)->lpcs;
            if ((created.style & WS_CHILD) == 0 && className(window) == L"#32770") {
                if (self->expectsDialog_ && self->dialog_ == nullptr) {
                    self->dialog_ = window;
                    ::SetWindowSubclass(window, stayHidden, stayHiddenId, 0);
                } else {
                    return 1;
                }
            }
        }
        if (self != nullptr && (code == HCBT_ACTIVATE || code == HCBT_SETFOCUS)) {
            return 1;
        }
        return ::CallNextHookEx(nullptr, code, wParam, lParam);
    }

    static inline thread_local QuietScope* current_{};
    QuietScope* previous_{};
    HWND dialog_{};
    HHOOK hook_{};
    bool expectsDialog_{};
};

struct ControlSearch {
    int id{};
    HWND found{};
};

[[nodiscard]] HWND findControl(HWND parent, int id) {
    ControlSearch search{id, nullptr};
    ::EnumChildWindows(
        parent,
        [](HWND window, LPARAM parameter) -> BOOL {
            auto& state = *reinterpret_cast<ControlSearch*>(parameter);
            if (::GetDlgCtrlID(window) == state.id) {
                state.found = window;
                return FALSE;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&search));
    return search.found;
}

struct DialogSearch {
    int first{};
    int second{};
    HWND found{};
};

/// A dialog of this thread that already exists and contains both controls.
[[nodiscard]] HWND findDialog(int first, int second) {
    DialogSearch search{first, second, nullptr};
    ::EnumThreadWindows(
        ::GetCurrentThreadId(),
        [](HWND window, LPARAM parameter) -> BOOL {
            auto& state = *reinterpret_cast<DialogSearch*>(parameter);
            if (className(window) == L"#32770" && findControl(window, state.first) != nullptr &&
                findControl(window, state.second) != nullptr) {
                state.found = window;
                return FALSE;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&search));
    return search.found;
}

[[nodiscard]] RECT screenRect(HWND window) {
    RECT rect{};
    ::GetWindowRect(window, &rect);
    return rect;
}

/// The color buttons have no numbers of their own. Each belongs to the text it stands next to, on its left side in
/// the list of window colors and on its right side for the toolbar.
[[nodiscard]] HWND colorButtonAt(HWND page, HWND label, bool leftOfText) {
    const RECT text = screenRect(label);
    HWND best = nullptr;
    long bestDistance = LONG_MAX;
    for (HWND child = ::GetWindow(page, GW_CHILD); child != nullptr; child = ::GetWindow(child, GW_HWNDNEXT)) {
        if (::GetDlgCtrlID(child) != 0 || className(child) != L"Button") {
            continue;
        }
        const RECT button = screenRect(child);
        const long vertical = std::labs((button.top + button.bottom) - (text.top + text.bottom)) / 2;
        const long horizontal = std::labs(leftOfText ? text.left - button.right : button.left - text.right);
        const long distance = vertical * 10 + horizontal;
        if (distance < bestDistance) {
            bestDistance = distance;
            best = child;
        }
    }
    return best;
}

[[nodiscard]] bool isRadioButton(HWND window) {
    const auto type = ::GetWindowLongPtrW(window, GWL_STYLE) & BS_TYPEMASK;
    return className(window) == L"Button" && (type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON);
}

/// The chosen entry of a combo box.
[[nodiscard]] std::optional<std::wstring> selectedText(HWND combo) {
    const auto index = combo != nullptr ? ::SendMessageW(combo, CB_GETCURSEL, 0, 0) : CB_ERR;
    const auto length =
        index != CB_ERR ? ::SendMessageW(combo, CB_GETLBTEXTLEN, static_cast<WPARAM>(index), 0) : CB_ERR;
    if (length == CB_ERR) {
        return std::nullopt;
    }
    std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
    ::SendMessageW(combo, CB_GETLBTEXT, static_cast<WPARAM>(index), reinterpret_cast<LPARAM>(text.data()));
    text.resize(std::wcslen(text.c_str()));
    return text;
}

} // namespace

UINT HostDialogs::redrawMessage() {
    return refreshDarkMode;
}

bool HostDialogs::holdsRedraw(WPARAM kind) {
    if (!holdRedraw_ || kind != 0) {
        return false; // a switch between light and dark mode does more than redraw
    }
    redrawPending_ = true;
    return true;
}

HWND HostDialogs::preferences() {
    if (preferences_ != nullptr && ::IsWindow(preferences_)) {
        return preferences_;
    }
    controls_.clear();
    popups_.clear();
    preferences_ = findDialog(controls::pageList, controls::darkModeCustom);
    if (preferences_ == nullptr) {
        const QuietScope quiet(true);
        host_.send(WM_COMMAND, openPreferences);
        preferences_ = quiet.dialog();
    }
    return preferences_;
}

HWND HostDialogs::styleConfigurator() {
    if (styleConfigurator_ != nullptr && ::IsWindow(styleConfigurator_)) {
        return styleConfigurator_;
    }
    controls_.clear();
    styleConfigurator_ = findDialog(controls::themeList, controls::saveStyles);
    if (styleConfigurator_ == nullptr) {
        const QuietScope quiet(true);
        host_.send(WM_COMMAND, openStyleConfigurator);
        styleConfigurator_ = quiet.dialog();
    }
    return styleConfigurator_;
}

HWND HostDialogs::control(int id) {
    const HWND dialog = controls::inStyleConfigurator(id) ? styleConfigurator() : preferences();
    if (dialog == nullptr) {
        return nullptr;
    }
    const auto [entry, added] = controls_.try_emplace(id, nullptr);
    if (added) {
        entry->second = findControl(dialog, id);
    }
    return entry->second;
}

HWND HostDialogs::control(int id, const wchar_t* wanted) {
    const HWND window = control(id);
    return window != nullptr && ::_wcsicmp(className(window).c_str(), wanted) == 0 ? window : nullptr;
}

bool HostDialogs::has(int id) {
    return control(id) != nullptr;
}

void HostDialogs::notify(HWND window, WORD code) const {
    ::SendMessageW(::GetParent(window), WM_COMMAND, MAKEWPARAM(::GetDlgCtrlID(window), code),
                   reinterpret_cast<LPARAM>(window));
}

/// Does what happens when the user picks a color in the popup of a color button.
void HostDialogs::pickColor(HWND button, Color color) {
    // Older versions rely on the popup being there. A click creates it, once for each button.
    if (host_.version() < firstVersionWithoutPopup && popups_.insert(button).second) {
        const QuietScope quiet(true);
        ::SendMessageW(button, WM_LBUTTONDOWN, MK_LBUTTON, 0);
    }
    ::SendMessageW(button, colorPicked, toColorRef(color), 0);
}

/// Notepad++ asks what to do with unsaved changes to its styles before it takes other ones. That question would be
/// skipped and the changes lost, and all that anyone noticed would be its warning sound.
void HostDialogs::saveStyles() const {
    const HWND dialog = findDialog(controls::themeList, controls::saveStyles);
    const HWND button = dialog != nullptr ? findControl(dialog, controls::saveStyles) : nullptr;
    if (button != nullptr && ::IsWindowEnabled(button) != FALSE) {
        const QuietScope quiet;
        ::SendMessageW(dialog, WM_COMMAND, controls::saveStyles, reinterpret_cast<LPARAM>(button));
    }
}

std::optional<bool> HostDialogs::checked(int id) {
    const HWND button = control(id, WC_BUTTONW);
    if (button == nullptr) {
        return std::nullopt;
    }
    return ::SendMessageW(button, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

bool HostDialogs::setChecked(int id, bool on) {
    const HWND button = control(id, WC_BUTTONW);
    if (button == nullptr) {
        return false;
    }
    if ((::SendMessageW(button, BM_GETCHECK, 0, 0) == BST_CHECKED) == on) {
        return true;
    }
    const QuietScope quiet;
    ::SendMessageW(button, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0);
    notify(button, BN_CLICKED);
    return true;
}

bool HostDialogs::choose(int id) {
    const HWND button = control(id, WC_BUTTONW);
    if (button == nullptr) {
        return false;
    }
    if (::SendMessageW(button, BM_GETCHECK, 0, 0) == BST_CHECKED) {
        return true;
    }
    if (id >= controls::darkModeOff && id <= controls::darkModeFollowWindows) {
        saveStyles(); // light and dark mode have styles of their own
    }
    const QuietScope quiet;
    const HWND page = ::GetParent(button);
    for (HWND other = ::GetNextDlgGroupItem(page, button, FALSE); other != nullptr && other != button;
         other = ::GetNextDlgGroupItem(page, other, FALSE)) {
        if (isRadioButton(other)) { // groups may contain check boxes too
            ::SendMessageW(other, BM_SETCHECK, BST_UNCHECKED, 0);
        }
    }
    ::SendMessageW(button, BM_SETCHECK, BST_CHECKED, 0);
    notify(button, BN_CLICKED);
    return true;
}

std::optional<int> HostDialogs::comboIndex(int id) {
    const HWND combo = control(id, WC_COMBOBOXW);
    if (combo == nullptr) {
        return std::nullopt;
    }
    const auto index = ::SendMessageW(combo, CB_GETCURSEL, 0, 0);
    return index == CB_ERR ? std::nullopt : std::optional(static_cast<int>(index));
}

std::optional<std::wstring> HostDialogs::comboText(int id) {
    return selectedText(control(id, WC_COMBOBOXW));
}

bool HostDialogs::setComboIndex(int id, int index) {
    const HWND combo = control(id, WC_COMBOBOXW);
    if (combo == nullptr || index < 0 || index >= ::SendMessageW(combo, CB_GETCOUNT, 0, 0)) {
        return false;
    }
    if (::SendMessageW(combo, CB_GETCURSEL, 0, 0) == index) {
        return true;
    }
    const QuietScope quiet;
    ::SendMessageW(combo, CB_SETCURSEL, static_cast<WPARAM>(index), 0);
    notify(combo, CBN_SELCHANGE);
    return true;
}

bool HostDialogs::setComboText(int id, const std::wstring& text) {
    const HWND combo = control(id, WC_COMBOBOXW);
    if (combo == nullptr) {
        return false;
    }
    const auto index =
        ::SendMessageW(combo, CB_FINDSTRINGEXACT, static_cast<WPARAM>(-1), reinterpret_cast<LPARAM>(text.c_str()));
    return index != CB_ERR && setComboIndex(id, static_cast<int>(index));
}

std::optional<int> HostDialogs::sliderValue(int id) {
    const HWND slider = control(id, TRACKBAR_CLASSW);
    if (slider == nullptr) {
        return std::nullopt;
    }
    return static_cast<int>(::SendMessageW(slider, TBM_GETPOS, 0, 0));
}

bool HostDialogs::setSliderValue(int id, int value) {
    const HWND slider = control(id, TRACKBAR_CLASSW);
    if (slider == nullptr) {
        return false;
    }
    if (::SendMessageW(slider, TBM_GETPOS, 0, 0) == value) {
        return true;
    }
    const QuietScope quiet;
    ::SendMessageW(slider, TBM_SETPOS, TRUE, value);
    ::SendMessageW(::GetParent(slider), WM_HSCROLL, MAKEWPARAM(TB_THUMBPOSITION, value),
                   reinterpret_cast<LPARAM>(slider));
    return true;
}

std::optional<std::wstring> HostDialogs::text(int id) {
    const HWND edit = control(id, WC_EDITW);
    if (edit == nullptr) {
        return std::nullopt;
    }
    std::wstring value(static_cast<std::size_t>(::GetWindowTextLengthW(edit)) + 1, L'\0');
    const int length = ::GetWindowTextW(edit, value.data(), static_cast<int>(value.size()));
    value.resize(static_cast<std::size_t>(length));
    return value;
}

bool HostDialogs::setText(int id, const std::wstring& value, WORD notification) {
    const HWND edit = control(id, WC_EDITW);
    if (edit == nullptr) {
        return false;
    }
    const QuietScope quiet;
    ::SetWindowTextW(edit, value.c_str());
    if (notification != EN_CHANGE) {
        notify(edit, notification); // changing the text has already sent EN_CHANGE
    }
    return true;
}

bool HostDialogs::setColors(const HostColors& colors) {
    if (control(controls::darkModeCustom, WC_BUTTONW) == nullptr) {
        return false;
    }
    if (!host_.darkMode() && !choose(controls::darkModeOn)) {
        return false;
    }
    if (const auto follows = checked(controls::darkModeFollowWindows); follows.value_or(false)) {
        choose(controls::darkModeOn); // Notepad++ would switch back to light mode by itself
    }
    if (!choose(controls::darkModeCustom)) {
        return false;
    }

    struct Entry {
        int label;
        HostColor color;
    };
    const bool mixedUp = host_.version() < firstVersionWithRightLabels;
    const Entry entries[] = {
        {mixedUp ? controls::colorDialog : controls::colorContent, HostColor::Content},
        {controls::colorHover, HostColor::Hover},
        {controls::colorControl, HostColor::Control},
        {mixedUp ? controls::colorContent : controls::colorDialog, HostColor::Dialog},
        {controls::colorError, HostColor::Error},
        {controls::colorText, HostColor::Text},
        {controls::colorDarkerText, HostColor::DarkerText},
        {controls::colorDisabledText, HostColor::DisabledText},
        {controls::colorEdge, HostColor::Edge},
        {controls::colorLink, HostColor::Link},
        {controls::colorHoverEdge, HostColor::HoverEdge},
        {controls::colorDisabledEdge, HostColor::DisabledEdge},
    };
    const auto before = host_.colors();
    if (!before) {
        return false;
    }
    {
        const QuietScope quiet;
        holdRedraw_ = true;
        redrawPending_ = false;
        for (const auto& entry : entries) {
            const auto index = static_cast<std::size_t>(entry.color);
            if ((*before)[index] == colors[index]) {
                continue;
            }
            const HWND label = control(entry.label);
            const HWND button = label != nullptr ? colorButtonAt(::GetParent(label), label, true) : nullptr;
            if (button != nullptr) {
                pickColor(button, colors[index]);
            }
        }
        holdRedraw_ = false;
        if (std::exchange(redrawPending_, false)) {
            host_.send(refreshDarkMode, 0, 0);
        }
    }
    return host_.colors() == colors;
}

HWND HostDialogs::toolbarColorButton() {
    const HWND custom = control(controls::toolbarColorCustom, WC_BUTTONW);
    return custom != nullptr ? colorButtonAt(::GetParent(custom), custom, false) : nullptr;
}

bool HostDialogs::setToolbarColor(Color color, bool whole) {
    const HWND button = toolbarColorButton();
    if (button == nullptr) {
        return false;
    }
    const QuietScope quiet;
    choose(whole ? controls::toolbarColorWhole : controls::toolbarColorPartial);
    choose(controls::toolbarColorCustom);
    pickColor(button, color);
    return true;
}

std::optional<Color> HostDialogs::toolbarColor() {
    const HWND button = checked(controls::toolbarColorCustom).value_or(false) ? toolbarColorButton() : nullptr;
    if (button == nullptr) {
        return std::nullopt;
    }
    // A color button fills itself with its color, wherever it is asked to paint.
    const HDC screen = ::GetDC(nullptr);
    const HDC memory = ::CreateCompatibleDC(screen);
    const RECT area = screenRect(button);
    const SIZE size{area.right - area.left, area.bottom - area.top};
    const HBITMAP bitmap = ::CreateCompatibleBitmap(screen, size.cx, size.cy);
    const HGDIOBJ before = ::SelectObject(memory, bitmap);
    ::SendMessageW(button, WM_ERASEBKGND, reinterpret_cast<WPARAM>(memory), 0);
    const COLORREF color = ::GetPixel(memory, size.cx / 2, size.cy / 2);
    ::SelectObject(memory, before);
    ::DeleteObject(bitmap);
    ::DeleteDC(memory);
    ::ReleaseDC(nullptr, screen);
    return color == CLR_INVALID ? std::nullopt : std::optional(fromColorRef(color));
}

std::optional<std::wstring> HostDialogs::selectedTheme() {
    const HWND dialog = styleConfigurator();
    return selectedText(dialog != nullptr ? findControl(dialog, controls::themeList) : nullptr);
}

bool HostDialogs::selectTheme(const std::wstring& name) {
    const HWND dialog = styleConfigurator();
    const HWND list = dialog != nullptr ? findControl(dialog, controls::themeList) : nullptr;
    if (list == nullptr) {
        return false;
    }
    const auto index =
        ::SendMessageW(list, CB_FINDSTRINGEXACT, static_cast<WPARAM>(-1), reinterpret_cast<LPARAM>(name.c_str()));
    if (index == CB_ERR) {
        return false;
    }
    saveStyles();
    const QuietScope quiet;
    ::SendMessageW(list, CB_SETCURSEL, static_cast<WPARAM>(index), 0);
    notify(list, CBN_SELCHANGE);
    // Without saving, Notepad++ goes back to the previous theme at the next start.
    ::SendMessageW(dialog, WM_COMMAND, controls::saveStyles,
                   reinterpret_cast<LPARAM>(findControl(dialog, controls::saveStyles)));
    return true;
}

} // namespace nppthemes
