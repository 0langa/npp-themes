#include "ui/ThemeWindow.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iterator>
#include <utility>

#include <commctrl.h>
#include <dwmapi.h>
#include <ole2.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <uiautomation.h>
#include <windowsx.h>
#include <wrl/client.h>

#include "core/Files.h"
#include "core/Name.h"
#include "ui/Logo.h"

namespace nppthemes {
namespace {

using Microsoft::WRL::ComPtr;

constexpr wchar_t windowClass[] = L"NppThemesWindow";
constexpr UINT_PTR frameTimer = 1;
constexpr UINT_PTR editSubclass = 1;
constexpr UINT shownMessage = WM_APP + 1;
constexpr UINT editDoneMessage = WM_APP + 2;
constexpr float normalWidth = 1080;
constexpr float normalHeight = 760;
constexpr float smallestWidth = 860;
constexpr float smallestHeight = 560;

[[nodiscard]] double secondsNow() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

/// Whether a key message comes from holding the key down.
[[nodiscard]] bool isRepeated(LPARAM lParam) {
    return (HIWORD(lParam) & KF_REPEAT) != 0;
}

/// A key that presses, accepts or closes something does so once, however long it is held down.
[[nodiscard]] bool isHeldPress(WPARAM key, LPARAM lParam) {
    return isRepeated(lParam) && (key == VK_RETURN || key == VK_SPACE || key == VK_ESCAPE);
}

struct FileKind {
    const wchar_t* label;
    const wchar_t* pattern;
};

/// Shows the Windows dialog for opening or saving a file. Empty when the user cancels.
[[nodiscard]] std::filesystem::path askForFile(HWND owner, bool save, const std::wstring& name,
                                               std::initializer_list<FileKind> kinds) {
    ComPtr<IFileDialog> dialog;
    if (FAILED(::CoCreateInstance(save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&dialog)))) {
        return {};
    }
    std::vector<COMDLG_FILTERSPEC> filters;
    for (const auto& kind : kinds) {
        filters.push_back({kind.label, kind.pattern});
    }
    dialog->SetFileTypes(static_cast<UINT>(filters.size()), filters.data());
    if (save) {
        dialog->SetDefaultExtension(L"json");
        dialog->SetFileName(name.c_str());
    }
    ComPtr<IShellItem> item;
    PWSTR path = nullptr;
    if (FAILED(dialog->Show(owner)) || FAILED(dialog->GetResult(&item)) ||
        FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
        return {};
    }
    std::filesystem::path result(path);
    ::CoTaskMemFree(path);
    return result;
}

} // namespace

ThemeWindow::ThemeWindow(HINSTANCE module, Controller& controller)
    : module_(module), controller_(controller), pages_(controller) {
    ui_.screenColor = [] {
        POINT point{};
        ::GetCursorPos(&point);
        const HDC screen = ::GetDC(nullptr);
        const COLORREF color = ::GetPixel(screen, point.x, point.y);
        ::ReleaseDC(nullptr, screen);
        return color == CLR_INVALID ? Color{} : fromColorRef(color);
    };
}

ThemeWindow::~ThemeWindow() {
    if (window_ != nullptr) {
        if (onRegister) {
            onRegister(window_, false);
        }
        ::DestroyWindow(window_);
    }
    ::DestroyIcon(smallIcon_);
    ::DestroyIcon(largeIcon_);
    if (editFont_ != nullptr) {
        ::DeleteObject(editFont_);
    }
    if (editBrush_ != nullptr) {
        ::DeleteObject(editBrush_);
    }
    ::UnregisterClassW(windowClass, module_);
}

void ThemeWindow::create(HWND owner) {
    WNDCLASSEXW description{};
    description.cbSize = sizeof(description);
    description.style = CS_DBLCLKS;
    description.lpfnWndProc = windowProcedure;
    description.hInstance = module_;
    description.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
    description.lpszClassName = windowClass;
    ::RegisterClassExW(&description);

    // In the middle of the owner, but never larger than the screen it is on.
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    ::GetMonitorInfoW(::MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &monitor);
    RECT around{};
    if (owner == nullptr || ::IsIconic(owner) || !::GetWindowRect(owner, &around)) {
        around = monitor.rcWork;
    }
    const float scale = static_cast<float>(owner != nullptr ? ::GetDpiForWindow(owner) : ::GetDpiForSystem()) / 96.0f;
    const int workWidth = monitor.rcWork.right - monitor.rcWork.left;
    const int workHeight = monitor.rcWork.bottom - monitor.rcWork.top;
    const int width = std::min(static_cast<int>(normalWidth * scale), workWidth);
    const int height = std::min(static_cast<int>(normalHeight * scale), workHeight);
    const int x =
        std::clamp<int>((around.left + around.right - width) / 2, monitor.rcWork.left, monitor.rcWork.right - width);
    const int y =
        std::clamp<int>((around.top + around.bottom - height) / 2, monitor.rcWork.top, monitor.rcWork.bottom - height);
    ::CreateWindowExW(WS_EX_ACCEPTFILES, windowClass, NPP_THEMES_NAME,
                      WS_OVERLAPPEDWINDOW & ~static_cast<DWORD>(WS_MINIMIZEBOX) | WS_CLIPCHILDREN, x, y, width, height,
                      owner, nullptr, module_, this);
    if (window_ == nullptr) {
        return;
    }
    setIcons();
    if (onRegister) {
        onRegister(window_, true);
    }
}

void ThemeWindow::show(HWND owner) {
    if (window_ == nullptr) {
        create(owner);
    }
    if (window_ == nullptr) {
        return;
    }
    styleFrame();
    hiddenWithOwner_ = false;
    ::ShowWindow(window_, ::IsZoomed(window_) ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);
    ::SetForegroundWindow(window_);
    requestFrame();
    if (!std::exchange(shownOnce_, true)) {
        ::PostMessageW(window_, shownMessage, 0, 0);
    }
}

void ThemeWindow::hide() {
    finishTyping();
    controller_.change([](Settings& settings) { settings.welcomed = true; });
    controller_.flush();
    hiddenWithOwner_ = false;
    if (visible()) {
        // While it still has the keyboard, it can hand it over. Later, Windows may refuse and nobody would have it.
        ::SetActiveWindow(::GetWindow(window_, GW_OWNER));
        ::ShowWindow(window_, SW_HIDE);
    }
}

void ThemeWindow::followOwner(bool shown) {
    if (shown && std::exchange(hiddenWithOwner_, false)) {
        ::ShowWindow(window_, SW_SHOWNA);
        requestFrame();
    } else if (!shown && visible()) {
        finishTyping();
        hiddenWithOwner_ = true;
        ::ShowWindow(window_, SW_HIDE);
    }
}

bool ThemeWindow::visible() const {
    return window_ != nullptr && ::IsWindowVisible(window_) != FALSE;
}

void ThemeWindow::refresh() {
    if (visible()) {
        styleFrame();
        requestFrame();
    }
}

void ThemeWindow::requestFrame() const {
    ::InvalidateRect(window_, nullptr, FALSE);
}

void ThemeWindow::perform(const Ui::Action& action) {
    if (editing_ != action.id) {
        finishTyping();
    }
    ui_.perform(action);
    frame();
    requestFrame();
}

void ThemeWindow::setIcons() {
    const UINT dpi = ::GetDpiForWindow(window_);
    const auto set = [this, dpi](WPARAM kind, int measure, HICON& icon) {
        const HICON next = loadLogo(::GetSystemMetricsForDpi(measure, dpi));
        ::SendMessageW(window_, WM_SETICON, kind, reinterpret_cast<LPARAM>(next));
        ::DestroyIcon(std::exchange(icon, next));
    };
    set(ICON_SMALL, SM_CXSMICON, smallIcon_);
    set(ICON_BIG, SM_CXICON, largeIcon_);
}

/// The title bar continues the sidebar's color.
void ThemeWindow::styleFrame() const {
    const auto colors = UiColors::from(controller_.palette());
    const BOOL dark = colors.dark ? TRUE : FALSE;
    const COLORREF caption = toColorRef(colors.sidebar);
    const COLORREF text = toColorRef(ensureContrast(colors.text, colors.sidebar, 4.5));
    ::DwmSetWindowAttribute(window_, 20, &dark, sizeof(dark));
    ::DwmSetWindowAttribute(window_, 35, &caption, sizeof(caption));
    ::DwmSetWindowAttribute(window_, 36, &text, sizeof(text));
}

const BackBuffer& ThemeWindow::render(int width, int height, float scale, const Ui::Input& input, double seconds) {
    const HDC target = buffer_.prepare(nullptr, width, height);
    const RECT area{0, 0, width, height};
    if (target != nullptr && canvas_.begin(target, area, scale)) {
        const Size size{static_cast<float>(width) / scale, static_cast<float>(height) / scale};
        pages_.setTime(seconds);
        ui_.begin(canvas_, size, UiColors::from(controller_.palette()), input, seconds);
        pages_.draw(ui_, size);
        (void)ui_.end();
        canvas_.end();
    }
    return buffer_;
}

void ThemeWindow::frame() {
    if (std::exchange(inFrame_, true)) {
        missedFrame_ = true;
        return;
    }
    RECT client{};
    ::GetClientRect(window_, &client);
    if (client.right > 0 && client.bottom > 0) {
        const HDC dc = ::GetDC(window_);
        const HDC target = buffer_.prepare(dc, client.right, client.bottom);
        const double now = secondsNow();
        bool moving = false;
        if (target != nullptr && canvas_.begin(target, client, scale_)) {
            const Size size{static_cast<float>(client.right) / scale_, static_cast<float>(client.bottom) / scale_};
            pages_.setTime(now);
            ui_.begin(canvas_, size, UiColors::from(controller_.palette()), input_, now);
            pages_.draw(ui_, size);
            moving = ui_.end();
            canvas_.end();
            if (accessibility_) {
                accessibility_->update(ui_.widgets(), ui_.focused(), scale_);
            }
        }
        // Presses and keys count once.
        input_.pressed = input_.released = input_.doubleClicked = false;
        input_.wheel = 0;
        input_.key = 0;
        input_.letter = 0;
        present(dc);
        ::ReleaseDC(window_, dc);
        placeTextEdit();

        const bool pending = controller_.tick(now, input_.down);
        if (onChanged && !input_.down) {
            onChanged();
        }
        if (frameColor_ != UiColors::from(controller_.palette()).sidebar) {
            frameColor_ = UiColors::from(controller_.palette()).sidebar;
            styleFrame();
            requestFrame();
        }
        if (moving || pending) {
            ::SetTimer(window_, frameTimer, 15, nullptr);
        } else {
            ::KillTimer(window_, frameTimer);
        }
    }
    inFrame_ = false;
    if (std::exchange(missedFrame_, false)) {
        requestFrame();
    }
    if (const auto request = pages_.takeRequest()) {
        carryOut(*request);
        requestFrame();
    }
}

void ThemeWindow::present(HDC dc) {
    ::BitBlt(dc, 0, 0, buffer_.width(), buffer_.height(), buffer_.prepare(dc, buffer_.width(), buffer_.height()), 0, 0,
             SRCCOPY);
}

void ThemeWindow::carryOut(const Request& request) {
    switch (request.kind) {
    case Request::Kind::ImportTheme: {
        const auto file = askForFile(window_, false, {},
                                     {{L"Themes (Visual Studio Code, Notepad++, this plugin)", L"*.json;*.jsonc;*.xml"},
                                      {L"All files", L"*.*"}});
        if (!file.empty()) {
            controller_.importFile(file);
        }
        break;
    }
    case Request::Kind::ExportTheme: {
        const Theme* theme = controller_.library().find(request.subject);
        if (theme == nullptr) {
            break;
        }
        const auto file =
            askForFile(window_, true, fromUtf8(makeThemeId(theme->name)) + L".json", {{L"Theme", L"*.json"}});
        if (!file.empty()) {
            (void)controller_.exportTheme(request.subject, file);
        }
        break;
    }
    case Request::Kind::ImportPreset: {
        const auto file = askForFile(window_, false, {}, {{L"Presets", L"*.json"}});
        if (!file.empty()) {
            controller_.importFile(file);
        }
        break;
    }
    case Request::Kind::ExportPreset: {
        const auto file = askForFile(window_, true, fromUtf8(makeThemeId(request.subject)) + L"-preset.json",
                                     {{L"Preset", L"*.json"}});
        if (!file.empty()) {
            (void)controller_.exportPreset(request.subject, file);
        }
        break;
    }
    case Request::Kind::ImportSettings: {
        const auto file = askForFile(window_, false, {}, {{L"Settings", L"*.json"}});
        if (!file.empty()) {
            controller_.importFile(file);
        }
        break;
    }
    case Request::Kind::ExportSettings: {
        const auto file = askForFile(window_, true, NPP_THEMES_NAME L" settings.json", {{L"Settings", L"*.json"}});
        if (!file.empty()) {
            (void)controller_.exportSettings(file);
        }
        break;
    }
    case Request::Kind::OpenFolder:
    case Request::Kind::OpenLink:
        ::ShellExecuteW(window_, L"open", request.text.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        break;
    case Request::Kind::Close:
        hide();
        break;
    }
}

// ---- Text input ----------------------------------------------------------------------------------------------------

/// Text fields are drawn, but typing happens in a real edit control. It brings the caret, selection, clipboard, undo
/// and input methods that people expect.
void ThemeWindow::placeTextEdit() {
    const auto& wanted = ui_.textEdit();
    if (!wanted) {
        if (edit_ != nullptr) {
            finishTextEdit(false);
        }
        return;
    }
    if (edit_ != nullptr && editing_ != wanted->id) {
        finishTextEdit(false);
    }
    const auto pixels = [this](float value) { return static_cast<LONG>(std::lround(value * scale_)); };
    const int fontHeight = pixels(13);
    const Rect& area = wanted->area;
    const int width = pixels(area.right()) - pixels(area.x);
    const int height = static_cast<int>(std::lround(fontHeight * 1.45));
    const int left = pixels(area.x);
    const int top = pixels(area.center().y) - height / 2;
    const RECT place{left, top, left + width, top + height};
    const bool opens = edit_ == nullptr;
    if (opens) {
        editing_ = wanted->id;
        if (editFont_ != nullptr) {
            ::DeleteObject(editFont_);
        }
        editFont_ = ::CreateFontW(-fontHeight, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                  OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_NATURAL_QUALITY, DEFAULT_PITCH,
                                  Canvas::interfaceFont().c_str());
        edit_ = ::CreateWindowExW(0, WC_EDITW, wanted->text.c_str(), WS_CHILD | ES_AUTOHSCROLL, left, top, width,
                                  height, window_, nullptr, module_, nullptr);
        editShown_ = {0, 0, width, height};
        editFresh_ = true;
        ::SetWindowSubclass(edit_, editProcedure, editSubclass, reinterpret_cast<DWORD_PTR>(this));
        ::SendMessageW(edit_, WM_SETFONT, reinterpret_cast<WPARAM>(editFont_), FALSE);
        ::SendMessageW(edit_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
        ::SendMessageW(edit_, EM_SETSEL, 0, -1);
        Accessibility::setName(edit_, wanted->name);
    } else {
        RECT now{};
        ::GetWindowRect(edit_, &now);
        ::MapWindowPoints(nullptr, window_, reinterpret_cast<POINT*>(&now), 2);
        if (::EqualRect(&now, &place) == FALSE) {
            ::SetWindowPos(edit_, nullptr, left, top, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
    // A page that scrolls takes the control along, but not over what lies beside the page. Nobody sees a control whose
    // field is out of view, and it keeps the focus and the text all the same.
    const Rect& shown = wanted->shown;
    const RECT page{pixels(shown.x), pixels(shown.y), pixels(shown.right()), pixels(shown.bottom())};
    RECT part{};
    if (::IntersectRect(&part, &place, &page) != FALSE) {
        ::OffsetRect(&part, -left, -top);
    }
    if (::EqualRect(&part, &editShown_) == FALSE) {
        editShown_ = part;
        ::SetWindowRgn(edit_, ::CreateRectRgnIndirect(&part), TRUE);
    }
    if (opens) {
        ::ShowWindow(edit_, SW_SHOWNA);
        ::SetFocus(edit_);
    }
}

/// The edit control only covers the text. A click into the rest of the field is meant for it all the same.
bool ThemeWindow::passToTextEdit(UINT message, WPARAM wParam, LPARAM lParam) const {
    const auto& wanted = ui_.textEdit();
    if (edit_ == nullptr || !wanted || !wanted->field.contains(input_.mouse)) {
        return false;
    }
    POINT at{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    ::MapWindowPoints(window_, edit_, &at, 1);
    RECT inside{};
    ::GetClientRect(edit_, &inside);
    at.x = std::clamp(at.x, inside.left, std::max(inside.left, inside.right - 1));
    at.y = std::clamp(at.y, inside.top, std::max(inside.top, inside.bottom - 1));
    ::SendMessageW(edit_, message, wParam, MAKELPARAM(at.x, at.y));
    return true;
}

/// Hands what has been typed to the page, as leaving the field does.
void ThemeWindow::finishTyping() {
    if (edit_ != nullptr) {
        finishTextEdit(true);
        frame();
    }
}

void ThemeWindow::finishTextEdit(bool keep, bool byEnter) {
    const HWND edit = std::exchange(edit_, nullptr);
    if (edit == nullptr) {
        return;
    }
    if (keep) {
        std::wstring text(static_cast<std::size_t>(::GetWindowTextLengthW(edit)) + 1, L'\0');
        text.resize(static_cast<std::size_t>(::GetWindowTextW(edit, text.data(), static_cast<int>(text.size()))));
        ui_.textChanged(text, true, byEnter);
    }
    const bool hadFocus = ::GetFocus() == edit;
    ::DestroyWindow(edit);
    if (hadFocus) {
        ::SetFocus(window_);
    }
    requestFrame();
}

LRESULT CALLBACK ThemeWindow::editProcedure(HWND edit, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id,
                                            DWORD_PTR data) {
    auto& self = *reinterpret_cast<ThemeWindow*>(data);
    switch (message) {
    case WM_GETDLGCODE:
        return DLGC_WANTALLKEYS | DLGC_WANTCHARS | DLGC_HASSETSEL;
    case WM_KEYDOWN:
        if (isHeldPress(wParam, lParam)) {
            return 0;
        }
        if (wParam == VK_RETURN || wParam == VK_TAB) {
            ::PostMessageW(self.window_, editDoneMessage, TRUE, static_cast<LPARAM>(wParam));
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            ::PostMessageW(self.window_, editDoneMessage, FALSE, 0);
            return 0;
        }
        if (wParam == 'A' && ::GetKeyState(VK_CONTROL) < 0) {
            ::SendMessageW(edit, EM_SETSEL, 0, -1);
            return 0;
        }
        break;
    case WM_CHAR:
        // Copy, delete, paste, cut and undo are all that a field knows. Any other key with Ctrl would only beep.
        if (wParam < VK_SPACE &&
            std::wstring_view(L"\x03\x08\x16\x18\x1A").find(static_cast<wchar_t>(wParam)) == std::wstring_view::npos) {
            return 0;
        }
        if (self.editFresh_ && isRepeated(lParam)) {
            return 0; // the space that opened the field would replace what is in it
        }
        self.editFresh_ = false;
        break;
    case WM_KILLFOCUS:
        if (self.edit_ == edit) {
            ::PostMessageW(self.window_, editDoneMessage, TRUE, 0);
        }
        break;
    case WM_DESTROY:
        Accessibility::clearName(edit);
        break;
    case WM_NCDESTROY:
        ::RemoveWindowSubclass(edit, editProcedure, id);
        break;
    default:
        break;
    }
    return ::DefSubclassProc(edit, message, wParam, lParam);
}

// ---- Messages ------------------------------------------------------------------------------------------------------

LRESULT CALLBACK ThemeWindow::windowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        auto* self = static_cast<ThemeWindow*>(reinterpret_cast<const CREATESTRUCTW*>(lParam)->lpCreateParams);
        self->window_ = window;
        self->scale_ = static_cast<float>(::GetDpiForWindow(window)) / 96.0f;
        ::SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto* self = reinterpret_cast<ThemeWindow*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
    if (self == nullptr) {
        return ::DefWindowProcW(window, message, wParam, lParam);
    }
    if (message == WM_NCDESTROY) {
        self->accessibility_.reset();
        self->window_ = nullptr;
        self->edit_ = nullptr;
        ::SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        return ::DefWindowProcW(window, message, wParam, lParam);
    }
    return self->onMessage(message, wParam, lParam);
}

void ThemeWindow::setMouse(LPARAM lParam) {
    input_.mouse = {static_cast<float>(GET_X_LPARAM(lParam)) / scale_,
                    static_cast<float>(GET_Y_LPARAM(lParam)) / scale_};
}

LRESULT ThemeWindow::onMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_GETDLGCODE:
        return DLGC_WANTALLKEYS;
    case WM_GETOBJECT:
        if (static_cast<LONG>(lParam) == UiaRootObjectId) {
            if (!accessibility_) {
                accessibility_ =
                    std::make_unique<Accessibility>(window_, [this](const Ui::Action& action) { perform(action); });
                accessibility_->update(ui_.widgets(), ui_.focused(), scale_);
            }
            return accessibility_->answer(wParam, lParam);
        }
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT area{};
        ::BeginPaint(window_, &area);
        ::EndPaint(window_, &area);
        frame();
        return 0;
    }
    case WM_PRINTCLIENT:
        present(reinterpret_cast<HDC>(wParam));
        return 0;
    case WM_TIMER:
        if (wParam == frameTimer) {
            frame();
            return 0;
        }
        break;
    case WM_SIZE:
        requestFrame();
        ::UpdateWindow(window_);
        return 0;
    case WM_GETMINMAXINFO: {
        auto& limits = *reinterpret_cast<MINMAXINFO*>(lParam);
        limits.ptMinTrackSize = {static_cast<LONG>(smallestWidth * scale_), static_cast<LONG>(smallestHeight * scale_)};
        return 0;
    }
    case WM_DPICHANGED: {
        scale_ = static_cast<float>(HIWORD(wParam)) / 96.0f;
        finishTextEdit(true);
        const auto& suggested = *reinterpret_cast<const RECT*>(lParam);
        ::SetWindowPos(window_, nullptr, suggested.left, suggested.top, suggested.right - suggested.left,
                       suggested.bottom - suggested.top, SWP_NOZORDER | SWP_NOACTIVATE);
        setIcons();
        return 0;
    }
    case WM_MOUSEMOVE:
        setMouse(lParam);
        if (!std::exchange(tracking_, true)) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window_, 0};
            ::TrackMouseEvent(&track);
        }
        requestFrame();
        return 0;
    case WM_MOUSELEAVE:
        tracking_ = false;
        if (!input_.down) { // something that is being dragged still follows the mouse
            input_.mouse = {-1, -1};
        }
        requestFrame();
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        setMouse(lParam);
        if (passToTextEdit(message, wParam, lParam)) {
            return 0;
        }
        finishTyping(); // before the click closes what the field belongs to
        if (::GetFocus() != window_) {
            ::SetFocus(window_);
        }
        ::SetCapture(window_);
        input_.down = true;
        input_.pressed = true;
        input_.doubleClicked = message == WM_LBUTTONDBLCLK;
        frame();
        requestFrame();
        return 0;
    case WM_LBUTTONUP:
        setMouse(lParam);
        input_.released =
            std::exchange(input_.down, false); // before giving up the mouse, which looks like a loss of it
        if (::GetCapture() == window_) {
            ::ReleaseCapture();
        }
        frame();
        requestFrame();
        return 0;
    case WM_CAPTURECHANGED:
        if (input_.down && reinterpret_cast<HWND>(lParam) != window_) {
            input_.down = false;
            input_.released = true;
            input_.mouse = {-1, -1};
            requestFrame();
        }
        return 0;
    case WM_MOUSEWHEEL: {
        POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ::ScreenToClient(window_, &point);
        input_.mouse = {static_cast<float>(point.x) / scale_, static_cast<float>(point.y) / scale_};
        input_.wheel += static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) / WHEEL_DELTA;
        requestFrame();
        return 0;
    }
    case WM_KEYDOWN:
        if (isHeldPress(wParam, lParam)) {
            return 0;
        }
        input_.shift = ::GetKeyState(VK_SHIFT) < 0;
        input_.control = ::GetKeyState(VK_CONTROL) < 0;
        if (wParam == VK_ESCAPE && !ui_.wantsEscape()) {
            hide();
            return 0;
        }
        if (input_.control && (wParam == 'Z' || wParam == 'Y')) {
            wParam == 'Z' ? controller_.undo() : controller_.redo();
            requestFrame();
            return 0;
        }
        if (input_.control && wParam == 'F') {
            ui_.perform({ui_.id("search"), std::nullopt});
        } else {
            input_.key = static_cast<int>(wParam);
        }
        frame();
        requestFrame();
        // Notepad++ passes messages through IsDialogMessage, which drops letters meant for the window itself rather
        // than for one of its controls. So they are taken before Notepad++ sees them.
        for (MSG typed{}; ::PeekMessageW(&typed, window_, WM_CHAR, WM_CHAR, PM_REMOVE) != FALSE;) {
            onMessage(WM_CHAR, typed.wParam, typed.lParam);
        }
        return 0;
    case WM_CHAR:
        if (wParam >= L' ' && (::GetKeyState(VK_CONTROL) >= 0 || ::GetKeyState(VK_MENU) < 0)) {
            const bool editing = edit_ != nullptr;
            input_.letter = static_cast<wchar_t>(wParam);
            frame();
            requestFrame();
            if (!editing && edit_ != nullptr) {
                ::SendMessageW(edit_, WM_CHAR, wParam, lParam); // the letter that opened the field belongs into it
            }
        }
        return 0;
    case WM_COMMAND:
        if (HIWORD(wParam) == EN_CHANGE && edit_ != nullptr && reinterpret_cast<HWND>(lParam) == edit_) {
            std::wstring text(static_cast<std::size_t>(::GetWindowTextLengthW(edit_)) + 1, L'\0');
            text.resize(static_cast<std::size_t>(::GetWindowTextW(edit_, text.data(), static_cast<int>(text.size()))));
            ui_.textChanged(text, false);
            requestFrame();
        }
        return 0;
    case editDoneMessage:
        if (edit_ != nullptr) {
            const bool keep = wParam != FALSE;
            if (!keep) {
                ui_.cancelText();
            }
            finishTextEdit(keep, lParam == VK_RETURN);
            if (lParam == VK_TAB) {
                input_.shift = ::GetKeyState(VK_SHIFT) < 0;
                input_.key = VK_TAB;
            }
            frame();
        }
        return 0;
    case WM_CTLCOLOREDIT: {
        const auto colors = UiColors::from(controller_.palette());
        const Color fill = colors.field();
        const HDC dc = reinterpret_cast<HDC>(wParam);
        ::SetTextColor(dc, toColorRef(colors.text));
        ::SetBkColor(dc, toColorRef(fill));
        if (editBrush_ != nullptr) {
            ::DeleteObject(editBrush_);
        }
        editBrush_ = ::CreateSolidBrush(toColorRef(fill));
        return reinterpret_cast<LRESULT>(editBrush_);
    }
    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT && reinterpret_cast<HWND>(wParam) == window_) {
            ::SetCursor(::LoadCursorW(nullptr, ui_.wantsTextCursor()   ? IDC_IBEAM
                                               : ui_.wantsHandCursor() ? IDC_HAND
                                                                       : IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_DROPFILES: {
        const auto drop = reinterpret_cast<HDROP>(wParam);
        const UINT count = ::DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < count; ++i) {
            wchar_t path[2048]{};
            ::DragQueryFileW(drop, i, path, static_cast<UINT>(std::size(path)));
            controller_.importFile(path);
        }
        ::DragFinish(drop);
        requestFrame();
        return 0;
    }
    case shownMessage:
        ::UpdateWindow(window_);
        if (onShown) {
            onShown();
            requestFrame();
        }
        return 0;
    case WM_CLOSE:
        hide();
        return 0;
    case WM_ACTIVATE:
        requestFrame();
        break;
    default:
        break;
    }
    return ::DefWindowProcW(window_, message, wParam, lParam);
}

} // namespace nppthemes
