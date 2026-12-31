#include "host/WindowStyle.h"

#include <algorithm>
#include <iterator>
#include <string_view>

#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>

namespace nppthemes {
namespace {

constexpr UINT_PTR mainSubclassId = 0x4E54;
constexpr UINT_PTR ownerSubclassId = 0x4E55;
constexpr UINT_PTR editorSubclassId = 0x4E58;

// Attributes of DwmSetWindowAttribute that older Windows SDKs do not name.
constexpr DWORD immersiveDarkMode = 20;
constexpr DWORD cornerPreference = 33;
constexpr DWORD borderColor = 34;
constexpr DWORD captionColor = 35;
constexpr DWORD captionTextColor = 36;
constexpr COLORREF defaultColor = 0xFFFFFFFF;

WindowStyle* running = nullptr;

[[nodiscard]] bool isClass(HWND window, std::wstring_view wanted) {
    wchar_t name[64]{};
    ::GetClassNameW(window, name, static_cast<int>(std::size(name)));
    return wanted == name;
}

/// Asks the main window to style another window again, once whoever opened that one has finished with it.
[[nodiscard]] UINT styleAgainMessage() {
    static const UINT message = ::RegisterWindowMessageW(L"NppThemes.StyleAgain");
    return message;
}

[[nodiscard]] bool isOwnWindow(HWND window) {
    wchar_t name[64]{};
    ::GetClassNameW(window, name, static_cast<int>(std::size(name)));
    return std::wstring_view(name).starts_with(L"NppThemes");
}

/// Windows has no documented switch between light and dark standard controls. These are the functions Notepad++ itself
/// uses for its dark mode, known by number only.
struct ControlModeFunctions {
    using AllowDarkMode = bool(WINAPI*)(HWND, bool);
    using SetAppMode = int(WINAPI*)(int);
    using FlushMenus = void(WINAPI*)();

    AllowDarkMode allowDarkMode{};
    SetAppMode setAppMode{};
    FlushMenus flushMenus{};

    ControlModeFunctions() {
        if (const HMODULE library = ::GetModuleHandleW(L"uxtheme.dll"); library != nullptr) {
            const auto find = [library](int number) { return ::GetProcAddress(library, MAKEINTRESOURCEA(number)); };
            allowDarkMode = reinterpret_cast<AllowDarkMode>(find(133));
            setAppMode = reinterpret_cast<SetAppMode>(find(135));
            flushMenus = reinterpret_cast<FlushMenus>(find(136));
        }
    }
    [[nodiscard]] bool available() const {
        return allowDarkMode != nullptr && setAppMode != nullptr && flushMenus != nullptr;
    }
};

[[nodiscard]] const ControlModeFunctions& controlMode() {
    static const ControlModeFunctions functions;
    return functions;
}

template <typename Callback> void forEachChild(HWND window, Callback callback) {
    ::EnumChildWindows(
        window,
        [](HWND child, LPARAM parameter) -> BOOL {
            (*reinterpret_cast<Callback*>(parameter))(child);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&callback));
}

template <typename Callback> void forEachThreadWindow(Callback callback) {
    ::EnumThreadWindows(
        ::GetCurrentThreadId(),
        [](HWND window, LPARAM parameter) -> BOOL {
            (*reinterpret_cast<Callback*>(parameter))(window);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&callback));
}

} // namespace

DWORD WindowStyle::windowsBuild() {
    static const DWORD build = [] {
        using GetVersion = LONG(WINAPI*)(OSVERSIONINFOW*);
        OSVERSIONINFOW version{};
        version.dwOSVersionInfoSize = sizeof(version);
        const auto library = ::GetModuleHandleW(L"ntdll.dll");
        const auto get =
            library != nullptr ? reinterpret_cast<GetVersion>(::GetProcAddress(library, "RtlGetVersion")) : nullptr;
        return get != nullptr && get(&version) == 0 ? version.dwBuildNumber : 0;
    }();
    return build;
}

bool WindowStyle::highContrast() {
    HIGHCONTRASTW info{};
    info.cbSize = sizeof(info);
    return ::SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(info), &info, 0) != FALSE &&
           (info.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

void WindowStyle::start(HINSTANCE module) {
    if (running != nullptr) {
        return;
    }
    running = this;
    module_ = module;
    ::SetWindowSubclass(host_.window(), mainProcedure, mainSubclassId, reinterpret_cast<DWORD_PTR>(this));
    // New dialogs and menus are styled the moment they appear, before they are drawn.
    shownHook_ = ::SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, module, windowShown, ::GetCurrentProcessId(),
                                   ::GetCurrentThreadId(), WINEVENT_INCONTEXT);
}

void WindowStyle::stop() {
    if (running != this) {
        return;
    }
    strip_.detach();
    icons_.stop();
    scrollBars_.stop();
    styleEditors(false);
    if (shownHook_ != nullptr) {
        ::UnhookWinEvent(shownHook_);
        shownHook_ = nullptr;
    }
    menus_.setPalette(nullptr);
    headers_.setPalette(nullptr);
    ::RemoveWindowSubclass(host_.window(), mainProcedure, mainSubclassId);
    forEachThreadWindow([this](HWND window) {
        ::RemoveWindowSubclass(window, ownerProcedure, ownerSubclassId);
        forEachChild(window, [this](HWND child) {
            ::RemoveWindowSubclass(child, ownerProcedure, ownerSubclassId);
            headers_.consider(child);
        });
    });
    active_ = false;
    running = nullptr;
}

void WindowStyle::apply(const Palette& palette, const FrameOptions& options) {
    palette_ = palette;
    options_ = options;
    wanted_ = true;
    if (highContrast()) {
        giveWay();
        return;
    }
    active_ = true;
    menus_.setPalette(options.menus ? &palette_ : nullptr);
    setControlMode(!palette.dark);
    if (palette.dark) {
        icons_.stop();
    } else {
        icons_.start(palette_);
    }

    strip_.setLook(palette_, options_);
    if (options.titleBar == FrameOptions::TitleBar::Merged) {
        strip_.attach(module_);
    } else {
        strip_.detach();
    }
    setOpacity(options.opacity);
    headers_.setPalette(&palette_);
    forEachThreadWindow([this](HWND window) {
        adopt(window);
        forEachChild(window, [this](HWND child) { adopt(child); });
    });
    styleEditors(true);
    if (options.scrollBars) {
        scrollBars_.start(module_, palette_, options.scrollMarks);
    } else {
        scrollBars_.stop();
    }
    styleEverything();
}

void WindowStyle::reset() {
    wanted_ = false;
    giveWay();
}

void WindowStyle::giveWay() {
    if (!active_) {
        return;
    }
    strip_.detach();
    icons_.stop();
    menus_.setPalette(nullptr);
    setControlMode(false);
    scrollBars_.stop();
    styleEditors(false);
    headers_.setPalette(nullptr);
    forEachThreadWindow(
        [this](HWND window) { forEachChild(window, [this](HWND child) { headers_.consider(child); }); });
    setOpacity(100);
    active_ = false;
    forEachThreadWindow([this](HWND window) {
        if (::GetWindow(window, GW_OWNER) == nullptr || (::GetWindowLongPtrW(window, GWL_STYLE) & WS_CAPTION) != 0) {
            for (const DWORD attribute : {borderColor, captionColor, captionTextColor}) {
                ::DwmSetWindowAttribute(window, attribute, &defaultColor, sizeof(defaultColor));
            }
            constexpr DWORD standard = 0;
            ::DwmSetWindowAttribute(window, cornerPreference, &standard, sizeof(standard));
            const BOOL dark = host_.darkMode();
            ::DwmSetWindowAttribute(window, immersiveDarkMode, &dark, sizeof(dark));
        }
    });
}

void WindowStyle::refresh() {
    if (!active_) {
        return;
    }
    if (lightControls_) {
        lightControls_ = false; // Notepad++ has just made the controls dark
        setControlMode(true);
    }
    styleEverything();
}

// ---- Text areas ----------------------------------------------------------------------------------------------------

void WindowStyle::styleEditors(bool on) {
    for (const int view : {0, 1}) {
        const HWND editor = host_.editor(view);
        if (on) {
            ::SetWindowSubclass(editor, editorProcedure, editorSubclassId, reinterpret_cast<DWORD_PTR>(this));
        } else {
            ::RemoveWindowSubclass(editor, editorProcedure, editorSubclassId);
        }
        ::RedrawWindow(editor, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME);
    }
}

LRESULT CALLBACK WindowStyle::editorProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id,
                                              DWORD_PTR data) {
    if (message == WM_NCDESTROY) {
        ::RemoveWindowSubclass(window, editorProcedure, id);
    }
    const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
    if (message == WM_NCPAINT) {
        reinterpret_cast<const WindowStyle*>(data)->drawEditorFrame(window);
    }
    return result;
}

/// Windows draws the line around the text in a fixed gray, and the corner between the scroll bars lighter than both.
void WindowStyle::drawEditorFrame(HWND editor) const {
    const auto style = ::GetWindowLongPtrW(editor, GWL_STYLE);
    RECT outer{};
    ::GetWindowRect(editor, &outer);
    const int width = outer.right - outer.left;
    const int height = outer.bottom - outer.top;
    const HDC dc = ::GetWindowDC(editor);
    if (dc == nullptr) {
        return;
    }
    if ((style & WS_BORDER) != 0) {
        const RECT frame{0, 0, width, height};
        const HBRUSH brush = ::CreateSolidBrush(toColorRef(palette_[Slot::Border]));
        ::FrameRect(dc, &frame, brush);
        ::DeleteObject(brush);
    }
    if ((style & WS_VSCROLL) != 0 && (style & WS_HSCROLL) != 0) {
        RECT inner{};
        ::GetClientRect(editor, &inner);
        ::MapWindowPoints(editor, nullptr, reinterpret_cast<POINT*>(&inner), 2);
        ::OffsetRect(&inner, -outer.left, -outer.top);
        const int line = (style & WS_BORDER) != 0 ? 1 : 0;
        const RECT corner{inner.right, inner.bottom, width - line, height - line};
        const COLORREF track = options_.scrollBars ? toColorRef(palette_[Slot::Background])
                                                   : ::GetPixel(dc, corner.left + 1, corner.top - 2);
        if (track != CLR_INVALID && corner.right > corner.left && corner.bottom > corner.top) {
            const HBRUSH brush = ::CreateSolidBrush(track);
            ::FillRect(dc, &corner, brush);
            ::DeleteObject(brush);
        }
    }
    ::ReleaseDC(editor, dc);
}

void WindowStyle::styleEverything() const {
    forEachThreadWindow([this](HWND window) { styleWindow(window); });
}

void WindowStyle::styleWindow(HWND window) const {
    const auto style = ::GetWindowLongPtrW(window, GWL_STYLE);
    if ((style & WS_CAPTION) == WS_CAPTION) {
        styleTitleBar(window, true);
    }
}

void WindowStyle::styleTitleBar(HWND window, bool active) const {
    const bool main = window == host_.window();
    const bool colored = options_.titleBar != FrameOptions::TitleBar::Windows;
    const BOOL dark = palette_.dark ? TRUE : FALSE;
    ::DwmSetWindowAttribute(window, immersiveDarkMode, &dark, sizeof(dark));

    // The rest needs Windows 11. Windows 10 refuses the calls, which does no harm.
    const auto set = [window](DWORD attribute, COLORREF color) {
        ::DwmSetWindowAttribute(window, attribute, &color, sizeof(color));
    };
    set(captionColor, colored ? toColorRef(palette_[Slot::TitleBar]) : defaultColor);
    set(captionTextColor,
        colored ? toColorRef(active ? palette_[Slot::TitleText] : palette_[Slot::MutedText]) : defaultColor);
    switch (options_.border) {
    case FrameOptions::Border::Theme:
        set(borderColor, toColorRef(palette_[Slot::WindowBorder]));
        break;
    case FrameOptions::Border::Accent:
        set(borderColor, toColorRef(active ? palette_[Slot::Accent] : palette_[Slot::WindowBorder]));
        break;
    case FrameOptions::Border::Windows:
        set(borderColor, defaultColor);
        break;
    }
    if (main) {
        const auto corners = static_cast<DWORD>(options_.corners);
        ::DwmSetWindowAttribute(window, cornerPreference, &corners, sizeof(corners));
    }
}

void WindowStyle::styleControls(HWND window) const {
    const auto& functions = controlMode();
    if (!functions.available() || isOwnWindow(window)) {
        return;
    }
    functions.allowDarkMode(window, !lightControls_);
    const wchar_t* theme = lightControls_ ? L"Explorer" : L"DarkMode_Explorer";
    if (isClass(window, WC_BUTTONW) || isClass(window, WC_EDITW) || isClass(window, WC_LISTBOXW) ||
        isClass(window, L"ComboLBox") || isClass(window, L"Scintilla") || isClass(window, WC_SCROLLBARW) ||
        isClass(window, UPDOWN_CLASSW) || isClass(window, WC_TREEVIEWW) || isClass(window, TOOLTIPS_CLASSW) ||
        isClass(window, L"RichEdit20W") || isClass(window, L"RICHEDIT50W") || isClass(window, L"BABYGRID")) {
        ::SetWindowTheme(window, theme, nullptr);
    } else if (isClass(window, WC_COMBOBOXW)) {
        ::SetWindowTheme(window, L"CFD", nullptr);
        COMBOBOXINFO info{};
        info.cbSize = sizeof(info);
        if (::GetComboBoxInfo(window, &info) && info.hwndList != nullptr) {
            ::SetWindowTheme(info.hwndList, theme, nullptr);
        }
    } else if (isClass(window, WC_LISTVIEWW)) {
        ::SetWindowTheme(window, L"Explorer", nullptr);
    } else if (isClass(window, WC_HEADERW)) {
        ::SetWindowTheme(window, lightControls_ ? nullptr : L"ItemsView", nullptr);
    }
}

void WindowStyle::setControlMode(bool light) {
    const auto& functions = controlMode();
    if (light == lightControls_ || !functions.available()) {
        return;
    }
    lightControls_ = light;
    constexpr int forceDark = 2;
    constexpr int forceLight = 3;
    controlModeUsed_ = true;
    functions.setAppMode(light ? forceLight : forceDark);
    functions.flushMenus();
    // Hidden dialogs have hundreds of controls. Their turn comes when they are opened.
    forEachThreadWindow([this](HWND window) {
        if (::IsWindowVisible(window) != FALSE) {
            styleControls(window);
            forEachChild(window, [this](HWND child) { styleControls(child); });
            ::RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
        }
    });
}

void WindowStyle::setOpacity(int percent) const {
    const HWND window = host_.window();
    const auto style = ::GetWindowLongPtrW(window, GWL_EXSTYLE);
    if (percent >= 100) {
        if ((style & WS_EX_LAYERED) != 0) {
            ::SetWindowLongPtrW(window, GWL_EXSTYLE, style & ~static_cast<LONG_PTR>(WS_EX_LAYERED));
            ::RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
        }
        return;
    }
    ::SetWindowLongPtrW(window, GWL_EXSTYLE, style | WS_EX_LAYERED);
    ::SetLayeredWindowAttributes(window, 0, static_cast<BYTE>(std::clamp(percent, 40, 100) * 255 / 100), LWA_ALPHA);
}

void CALLBACK WindowStyle::windowShown(HWINEVENTHOOK, DWORD, HWND window, LONG object, LONG, DWORD, DWORD) {
    if (object == OBJID_WINDOW && window != nullptr && running != nullptr) {
        running->onWindowShown(window);
    }
}

/// Looks after parts of a window that are drawn or asked for later.
void WindowStyle::adopt(HWND window) {
    if (isOwnWindow(window)) {
        return;
    }
    // Dialogs and panels have context menus of their own.
    if (window != host_.window() && isClass(window, L"#32770")) {
        ::SetWindowSubclass(window, ownerProcedure, ownerSubclassId, reinterpret_cast<DWORD_PTR>(this));
    }
    headers_.consider(window);
}

void WindowStyle::onWindowShown(HWND window) {
    if (!active_ || isOwnWindow(window)) {
        return;
    }
    icons_.consider(window);
    if (isClass(window, L"#32768")) {
        menus_.styleMenuWindow(window);
        return;
    }
    if ((::GetWindowLongPtrW(window, GWL_STYLE) & WS_CHILD) == 0) {
        styleWindow(window);
    }
    adopt(window);
    forEachChild(window, [this](HWND child) { headers_.consider(child); });
    if (controlModeUsed_) {
        styleControls(window);
        forEachChild(window, [this](HWND child) { styleControls(child); });
        if (isClass(window, L"#32770")) {
            // Some dialogs appear first and get Notepad++'s dark controls afterwards.
            ::PostMessageW(host_.window(), styleAgainMessage(), reinterpret_cast<WPARAM>(window), 0);
        }
    }
}

LRESULT CALLBACK WindowStyle::ownerProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id,
                                             DWORD_PTR data) {
    if (message == WM_NCDESTROY) {
        ::RemoveWindowSubclass(window, ownerProcedure, id);
        return ::DefSubclassProc(window, message, wParam, lParam);
    }
    if (const auto handled = reinterpret_cast<WindowStyle*>(data)->menus_.handle(window, message, wParam, lParam)) {
        return *handled;
    }
    return ::DefSubclassProc(window, message, wParam, lParam);
}

LRESULT CALLBACK WindowStyle::mainProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id,
                                            DWORD_PTR data) {
    auto& self = *reinterpret_cast<WindowStyle*>(data);
    if (message == WM_NCDESTROY) {
        ::RemoveWindowSubclass(window, mainProcedure, id);
        return ::DefSubclassProc(window, message, wParam, lParam);
    }
    if (message == HostDialogs::redrawMessage() && self.dialogs_.holdsRedraw(wParam)) {
        return 0;
    }
    if (message == styleAgainMessage()) {
        if (const auto other = reinterpret_cast<HWND>(wParam); self.active_ && ::IsWindow(other)) {
            self.styleControls(other);
            forEachChild(other, [&self](HWND child) { self.styleControls(child); });
        }
        return 0;
    }
    if (const auto handled = self.menus_.handle(window, message, wParam, lParam)) {
        return *handled;
    }
    if (const auto handled = self.strip_.handle(window, message, wParam, lParam)) {
        return *handled;
    }
    const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
    switch (message) {
    case WM_NCACTIVATE:
        if (self.active_ && self.options_.titleBar != FrameOptions::TitleBar::Windows) {
            self.styleTitleBar(window, wParam != FALSE);
        }
        break;
    case WM_SETTINGCHANGE:
        if (lParam != 0 && self.onSystemColorsChanged &&
            std::wstring_view(reinterpret_cast<const wchar_t*>(lParam)) == L"ImmersiveColorSet") {
            self.onSystemColorsChanged();
        }
        break;
    case WM_SYSCOLORCHANGE:
        if (self.wanted_ && self.active_ == highContrast()) {
            self.apply(self.palette_, self.options_);
        }
        break;
    default:
        break;
    }
    return result;
}

} // namespace nppthemes
