#include "host/TitleStrip.h"

#include <cmath>
#include <cwctype>
#include <iterator>

#include <commctrl.h>
#include <ole2.h>
#include <shellapi.h>
#include <uiautomation.h>
#include <windowsx.h>

namespace nppthemes {
namespace {

constexpr wchar_t stripClass[] = L"NppThemesTitleStrip";
constexpr UINT bandId = 0x4E54; // "NT"
constexpr UINT_PTR bandSubclassId = 0x4E54;
constexpr float windowButtonWidth = 46.0f;
constexpr float iconWidth = 38.0f;
constexpr float entryPadding = 9.0f;
constexpr int overflowEntry = 1000;
constexpr WidgetId firstButtonId = 2000;    // for screen readers, after the entries of the menu
constexpr UINT performMessage = WM_APP + 1; // carries out what a screen reader asked for
const TextLook entryLook{.size = 12.5f, .align = Align::Center};

TitleStrip* openStrip = nullptr; // the strip whose menu is open, for the message filter

struct BandSearch {
    HWND found{};
};

/// Notepad++ has two band areas, for the toolbar above and the incremental search below.
[[nodiscard]] HWND findToolbarBands(HWND window) {
    BandSearch search;
    ::EnumChildWindows(
        window,
        [](HWND child, LPARAM parameter) -> BOOL {
            wchar_t name[32]{};
            ::GetClassNameW(child, name, static_cast<int>(std::size(name)));
            if (std::wstring_view(name) == REBARCLASSNAMEW &&
                ::FindWindowExW(child, nullptr, TOOLBARCLASSNAMEW, nullptr) != nullptr) {
                reinterpret_cast<BandSearch*>(parameter)->found = child;
                return FALSE;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&search));
    return search.found;
}

void setLineBreak(HWND bands, int index, bool on) {
    REBARBANDINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = RBBIM_STYLE;
    if (::SendMessageW(bands, RB_GETBANDINFOW, static_cast<WPARAM>(index), reinterpret_cast<LPARAM>(&info)) == 0) {
        return;
    }
    info.fStyle = on ? info.fStyle | RBBS_BREAK : info.fStyle & ~static_cast<UINT>(RBBS_BREAK);
    ::SendMessageW(bands, RB_SETBANDINFOW, static_cast<WPARAM>(index), reinterpret_cast<LPARAM>(&info));
}

/// A hidden taskbar cannot slide in over a window that covers its edge completely, so that edge stays free.
[[nodiscard]] bool taskbarHidesAt(UINT edge, const RECT& monitor) {
    APPBARDATA data{};
    data.cbSize = sizeof(data);
    data.uEdge = edge;
    data.rc = monitor;
    return ::SHAppBarMessage(ABM_GETAUTOHIDEBAREX, &data) != 0;
}

} // namespace

bool TitleStrip::attach(HINSTANCE module) {
    if (attached()) {
        return true;
    }
    const HWND window = host_.window();
    if ((::GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0) {
        return false; // right-to-left languages keep the normal title bar
    }
    bands_ = findToolbarBands(window);
    menu_ = host_.mainMenu();
    if (bands_ == nullptr || menu_ == nullptr) {
        return false;
    }

    WNDCLASSEXW description{};
    description.cbSize = sizeof(description);
    description.style = CS_DBLCLKS;
    description.lpfnWndProc = stripProcedure;
    description.hInstance = module;
    description.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
    description.lpszClassName = stripClass;
    ::RegisterClassExW(&description); // fails harmlessly when it is registered already

    strip_ = ::CreateWindowExW(0, stripClass, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 100, 10, bands_,
                               nullptr, module, this);
    if (strip_ == nullptr) {
        return false;
    }
    ::SetWindowSubclass(bands_, bandProcedure, bandSubclassId, reinterpret_cast<DWORD_PTR>(this));

    menuHidden_ = ::GetMenu(window) == nullptr;
    dropMenuBar();
    setLineBreak(bands_, 0, true);
    REBARBANDINFOW band{};
    band.cbSize = sizeof(band);
    band.fMask = RBBIM_STYLE | RBBIM_CHILD | RBBIM_CHILDSIZE | RBBIM_ID | RBBIM_SIZE;
    band.fStyle = RBBS_NOGRIPPER | RBBS_FIXEDSIZE;
    band.hwndChild = strip_;
    band.wID = bandId;
    band.cx = 4000;
    band.cyMinChild = static_cast<UINT>(std::lround(static_cast<float>(options_.rowHeight) * scale()));
    ::SendMessageW(bands_, RB_INSERTBANDW, 0, reinterpret_cast<LPARAM>(&band));

    readMenu();
    ::SetWindowPos(window, nullptr, 0, 0, 0, 0,
                   SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    ::SendMessageW(window, WM_SIZE, 0, 0);
    return true;
}

void TitleStrip::detach() {
    if (!attached()) {
        return;
    }
    const HWND window = host_.window();
    accessibility_.reset();
    const HWND strip = std::exchange(strip_, nullptr);
    if (::IsWindow(bands_)) {
        ::RemoveWindowSubclass(bands_, bandProcedure, bandSubclassId);
        const auto index = ::SendMessageW(bands_, RB_IDTOINDEX, bandId, 0);
        if (index != -1) {
            ::SendMessageW(bands_, RB_DELETEBAND, static_cast<WPARAM>(index), 0);
        }
        setLineBreak(bands_, 0, false);
    }
    ::DestroyWindow(strip);
    if (::IsWindow(window)) {
        if (!menuHidden_ && ::GetMenu(window) == nullptr) {
            ::SetMenu(window, menu_);
        }
        ::SetWindowPos(window, nullptr, 0, 0, 0, 0,
                       SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        ::SendMessageW(window, WM_SIZE, 0, 0);
    }
}

void TitleStrip::setLook(const Palette& palette, const FrameOptions& options) {
    palette_ = palette;
    const bool resized = options_.rowHeight != options.rowHeight;
    options_ = options;
    if (attached()) {
        if (resized) {
            resizeBand();
        }
        invalidate();
    }
}

float TitleStrip::scale() const {
    return static_cast<float>(::GetDpiForWindow(host_.window())) / 96.0f;
}

void TitleStrip::resizeBand() {
    const auto index = ::SendMessageW(bands_, RB_IDTOINDEX, bandId, 0);
    if (index == -1) {
        return;
    }
    REBARBANDINFOW band{};
    band.cbSize = sizeof(band);
    band.fMask = RBBIM_CHILDSIZE;
    band.cyMinChild = static_cast<UINT>(std::lround(static_cast<float>(options_.rowHeight) * scale()));
    ::SendMessageW(bands_, RB_SETBANDINFOW, static_cast<WPARAM>(index), reinterpret_cast<LPARAM>(&band));
    ::SendMessageW(host_.window(), WM_SIZE, 0, 0);
}

void TitleStrip::invalidate() const {
    ::InvalidateRect(strip_, nullptr, FALSE);
}

/// Full screen and Post-it mode take the whole frame away, then there is nothing to replace.
bool TitleStrip::frameApplies() const {
    return attached() && (::GetWindowLongPtrW(host_.window(), GWL_STYLE) & WS_CAPTION) == WS_CAPTION;
}

int TitleStrip::frameThickness() const {
    const UINT dpi = ::GetDpiForWindow(host_.window());
    return ::GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) + ::GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
}

/// Takes the menu bar out of the window. Notepad++'s own setting stays "shown", so it is back without the plugin.
void TitleStrip::dropMenuBar() const {
    if (::GetMenu(host_.window()) != nullptr) {
        ::SetMenu(host_.window(), nullptr);
    }
}

// ---- Layout --------------------------------------------------------------------------------------------------------

void TitleStrip::readMenu() {
    entries_.clear();
    const int count = ::GetMenuItemCount(menu_);
    for (int i = 0; i < count; ++i) {
        wchar_t text[128]{};
        MENUITEMINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = MIIM_STRING | MIIM_SUBMENU | MIIM_ID;
        info.dwTypeData = text;
        info.cch = static_cast<UINT>(std::size(text));
        if (!::GetMenuItemInfoW(menu_, static_cast<UINT>(i), TRUE, &info)) {
            continue;
        }
        Entry entry;
        entry.position = i;
        const std::wstring_view raw(text);
        for (std::size_t at = 0; at < raw.size(); ++at) {
            if (raw[at] == L'&' && at + 1 < raw.size()) {
                ++at;
                if (raw[at] != L'&' && entry.accessKeyAt < 0) {
                    entry.accessKey = static_cast<wchar_t>(std::towlower(raw[at]));
                    entry.accessKeyAt = static_cast<int>(entry.label.size());
                }
            }
            entry.label += raw[at];
        }
        entry.command = info.hSubMenu == nullptr ? info.wID : 0;
        // Notepad++'s quick buttons: new file, list of tabs and close.
        entry.symbol = entry.label == L"\uFF0B"   ? symbol::add
                       : entry.label == L"\u25BC" ? symbol::chevronDown
                       : entry.label == L"\u2715" ? symbol::cancel
                                                  : L'\0';
        if (!entry.label.empty()) {
            entries_.push_back(std::move(entry));
        }
    }
}

Rect TitleStrip::buttonArea(int code) const {
    const float index = code == HTCLOSE ? 1.0f : code == HTMAXBUTTON ? 2.0f : 3.0f;
    return {width_ - index * windowButtonWidth, 0, windowButtonWidth, height_};
}

void TitleStrip::arrange() {
    const float buttons = width_ - 3 * windowButtonWidth;
    float x = options_.icon ? iconWidth : 6.0f;
    const float top = std::max(2.0f, (height_ - 28.0f) / 2);
    const float entryHeight = height_ - 2 * top;
    overflowArea_ = {};
    bool full = menuHidden_ && !keyboardMode_;
    for (auto& entry : entries_) {
        const float entryWidth =
            entry.symbol != 0 ? 28.0f : canvas_.measure(entry.label, entryLook).w + 2 * entryPadding;
        // Room for the overflow button has to remain.
        full = full || x + entryWidth > buttons - 36.0f;
        entry.hidden = full;
        if (full) {
            continue;
        }
        entry.area = {x, top, entryWidth, entryHeight};
        x += entryWidth;
    }
    if (full) {
        overflowArea_ = {x, top, 30.0f, entryHeight};
        x += 30.0f;
    }
    x += 14.0f;
    const float space = buttons - 14.0f - x;
    titleArea_ = space > 60.0f ? Rect{x, 0, space, height_} : Rect{};
}

int TitleStrip::entryAt(Point point) const {
    if (overflowArea_.contains(point)) {
        return overflowEntry;
    }
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        if (!entries_[i].hidden && entries_[i].area.contains(point)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int TitleStrip::hitTest(POINT client) const {
    const Point point{static_cast<float>(client.x) / scale(), static_cast<float>(client.y) / scale()};
    const bool maximized = ::IsZoomed(host_.window()) != FALSE;
    if (!maximized && client.y < frameThickness() - 1 && point.x < width_ - 3 * windowButtonWidth) {
        return HTTOP;
    }
    for (const int code : {HTCLOSE, HTMAXBUTTON, HTMINBUTTON}) {
        if (buttonArea(code).contains(point)) {
            return !maximized && client.y < 2 ? HTTOP : code;
        }
    }
    if (entryAt(point) >= 0) {
        return HTCLIENT;
    }
    if (options_.icon && point.x < iconWidth) {
        return HTSYSMENU;
    }
    return HTCAPTION;
}

// ---- Drawing -------------------------------------------------------------------------------------------------------

void TitleStrip::drawTitle(const Rect& area) {
    if (options_.titleText == FrameOptions::TitleText::Nothing || area.w <= 0) {
        return;
    }
    wchar_t raw[1024]{};
    ::GetWindowTextW(host_.window(), raw, static_cast<int>(std::size(raw)));
    std::wstring title(raw);
    if (const auto suffix = title.rfind(L" - Notepad++"); suffix != std::wstring::npos) {
        title.erase(suffix);
    }
    const bool modified = !title.empty() && title.front() == L'*';
    if (modified) {
        title.erase(0, 1);
    }
    std::wstring folder;
    if (const auto slash = title.find_last_of(L"\\/");
        slash != std::wstring::npos && options_.titleText != FrameOptions::TitleText::FullPath) {
        folder = title.substr(0, slash);
        title.erase(0, slash + 1);
        if (options_.titleText == FrameOptions::TitleText::File) {
            folder.clear();
        }
    }
    const bool active = ::GetForegroundWindow() == host_.window() || ::GetActiveWindow() != nullptr;
    const Color strong = active ? palette_[Slot::TitleText] : palette_[Slot::MutedText];
    const TextLook nameLook{.size = 12.5f, .weight = Weight::Medium};
    const TextLook folderLook{.size = 12.0f};

    const float dotWidth = modified ? 14.0f : 0.0f;
    const float nameWidth = std::min(canvas_.measure(title, nameLook).w + 1, area.w - dotWidth);
    float folderWidth = folder.empty() ? 0.0f : canvas_.measure(folder, folderLook).w + 1;
    const float gap = folder.empty() ? 0.0f : 10.0f;
    const float room = area.w - nameWidth - dotWidth - gap;
    if (folderWidth > room) {
        folderWidth = room > 70.0f ? room : 0.0f;
    }
    const float total = dotWidth + nameWidth + (folderWidth > 0 ? gap + folderWidth : 0.0f);
    // In the middle of the window when there is room, otherwise in the middle of the free space.
    float x = std::clamp((width_ - total) / 2, area.x, std::max(area.x, area.right() - total));
    if (modified) {
        canvas_.fillCircle({x + 4, height_ / 2 + 0.5f}, 3.5f, palette_[Slot::Accent]);
        x += dotWidth;
    }
    canvas_.text(title, {x, 0, nameWidth, height_}, nameLook, strong);
    if (folderWidth > 0) {
        canvas_.text(folder, {x + nameWidth + gap, 0, folderWidth, height_}, folderLook, palette_[Slot::MutedText]);
    }
}

void TitleStrip::drawWindowButton(int code, wchar_t glyph) {
    const Rect area = buttonArea(code);
    const bool hot = hotButton_ == code;
    const bool pressed = hot && pressedButton_ == code;
    Color text = palette_[Slot::TitleText];
    if (hot) {
        const Color fill = code == HTCLOSE ? rgb(0xC42B1C) : palette_[Slot::Hover];
        canvas_.fill(area, fill, pressed ? 0.8f : 1.0f);
        if (code == HTCLOSE) {
            text = rgb(0xffffff);
        }
    }
    canvas_.icon(glyph, area, 10, text);
}

void TitleStrip::paint(HDC dc) {
    RECT client{};
    ::GetClientRect(strip_, &client);
    if (client.right <= 0 || client.bottom <= 0) {
        return;
    }
    const float factor = scale();
    width_ = static_cast<float>(client.right) / factor;
    height_ = static_cast<float>(client.bottom) / factor;
    const HDC target = buffer_.prepare(dc, client.right, client.bottom);
    if (target == nullptr || !canvas_.begin(target, client, factor)) {
        return;
    }
    arrange();
    canvas_.fill({0, 0, width_, height_}, palette_[Slot::TitleBar]);

    const auto drawEntryBack = [&](const Rect& area, bool hot, bool open) {
        if (hot || open) {
            canvas_.fillRounded(area, 4, palette_[Slot::Hover]);
        }
    };
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        const Entry& entry = entries_[i];
        if (entry.hidden) {
            continue;
        }
        const int index = static_cast<int>(i);
        drawEntryBack(entry.area, hotEntry_ == index, openEntry_ == index);
        if (entry.symbol != 0) {
            canvas_.icon(entry.symbol, entry.area, 10, palette_[Slot::MutedText]);
            continue;
        }
        canvas_.text(entry.label, entry.area, entryLook, palette_[Slot::TitleText]);
        if (keyboardMode_ && entry.accessKeyAt >= 0) {
            TextLook left = entryLook;
            left.align = Align::Left;
            const auto at = static_cast<std::size_t>(entry.accessKeyAt);
            const float before = canvas_.measure(std::wstring_view(entry.label).substr(0, at), left).w;
            const float letter = canvas_.measure(std::wstring_view(entry.label).substr(at, 1), left).w;
            const float whole = canvas_.measure(entry.label, left).w;
            const float start = entry.area.x + (entry.area.w - whole) / 2 + (at == 0 ? 0 : before - 1);
            canvas_.fill(canvas_.snap(Rect{start, height_ / 2 + 7, letter, 1}), palette_[Slot::TitleText]);
        }
    }
    if (overflowArea_.w > 0) {
        drawEntryBack(overflowArea_, hotEntry_ == overflowEntry, openEntry_ == overflowEntry);
        canvas_.icon(menuHidden_ ? symbol::menu : symbol::more, overflowArea_, 12, palette_[Slot::TitleText]);
    }
    drawTitle(titleArea_);
    drawWindowButton(HTMINBUTTON, symbol::minimize);
    drawWindowButton(HTMAXBUTTON, ::IsZoomed(host_.window()) ? symbol::restore : symbol::maximize);
    drawWindowButton(HTCLOSE, symbol::close);
    canvas_.end();

    if (options_.icon) {
        const int size = static_cast<int>(std::lround(16 * factor));
        auto icon = reinterpret_cast<HICON>(::SendMessageW(host_.window(), WM_GETICON, ICON_SMALL2, 0));
        if (icon == nullptr) {
            icon = reinterpret_cast<HICON>(::GetClassLongPtrW(host_.window(), GCLP_HICONSM));
        }
        if (icon == nullptr) {
            icon = reinterpret_cast<HICON>(::GetClassLongPtrW(host_.window(), GCLP_HICON));
        }
        const int x = static_cast<int>(std::lround((iconWidth - 16) / 2 * factor));
        ::DrawIconEx(target, x, (client.bottom - size) / 2, icon, size, size, 0, nullptr, DI_NORMAL);
    }
    ::BitBlt(dc, 0, 0, client.right, client.bottom, target, 0, 0, SRCCOPY);
    if (accessibility_) {
        accessibility_->update(describe(), keyboardMode_ ? static_cast<WidgetId>(hotEntry_ + 1) : 0, factor);
    }
}

std::wstring TitleStrip::Entry::name() const {
    return symbol == symbol::add           ? L"New document"
           : symbol == symbol::chevronDown ? L"Open documents"
           : symbol == symbol::cancel      ? L"Close document"
                                           : label;
}

/// What the row shows, in words.
std::vector<WidgetInfo> TitleStrip::describe() const {
    std::vector<WidgetInfo> widgets;
    const auto add = [&widgets](WidgetId id, std::wstring name, const Rect& area) {
        WidgetInfo widget;
        widget.id = id;
        widget.role = WidgetRole::Button;
        widget.name = std::move(name);
        widget.area = widget.shown = area;
        widgets.push_back(std::move(widget));
    };
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        const Entry& entry = entries_[i];
        if (!entry.hidden) {
            add(static_cast<WidgetId>(i + 1), entry.symbol != 0 ? entry.name() : entry.label + L" menu", entry.area);
        }
    }
    if (overflowArea_.w > 0) {
        add(overflowEntry + 1, menuHidden_ ? L"Menu" : L"More menus", overflowArea_);
    }
    add(firstButtonId + HTMINBUTTON, L"Minimize", buttonArea(HTMINBUTTON));
    add(firstButtonId + HTMAXBUTTON, ::IsZoomed(host_.window()) ? L"Restore" : L"Maximize", buttonArea(HTMAXBUTTON));
    add(firstButtonId + HTCLOSE, L"Close", buttonArea(HTCLOSE));
    return widgets;
}

// ---- Menus ---------------------------------------------------------------------------------------------------------

LRESULT CALLBACK TitleStrip::menuFilter(int code, WPARAM wParam, LPARAM lParam) {
    auto* self = openStrip;
    if (code != MSGF_MENU || self == nullptr) {
        return ::CallNextHookEx(nullptr, code, wParam, lParam);
    }
    const auto& message = *reinterpret_cast<const MSG*>(lParam);
    const auto step = [self](int direction) {
        const int count = static_cast<int>(self->entries_.size());
        for (int next = self->openEntry_ + direction; next >= 0 && next < count; next += direction) {
            if (!self->entries_[static_cast<std::size_t>(next)].hidden &&
                self->entries_[static_cast<std::size_t>(next)].command == 0) {
                return next;
            }
        }
        return -1;
    };
    const auto hovered = [&] {
        POINT point = message.pt;
        ::ScreenToClient(self->strip_, &point);
        return self->entryAt(
            {static_cast<float>(point.x) / self->scale(), static_cast<float>(point.y) / self->scale()});
    };
    switch (message.message) {
    case WM_MOUSEMOVE: {
        if (message.pt.x == self->menuOpenedAt_.x && message.pt.y == self->menuOpenedAt_.y) {
            break;
        }
        const int entry = hovered();
        const bool isMenu =
            entry == overflowEntry || (entry >= 0 && self->entries_[static_cast<std::size_t>(entry)].command == 0);
        if (isMenu && entry != self->openEntry_) {
            self->nextEntry_ = entry;
            ::EndMenu();
            return 1;
        }
        break;
    }
    case WM_LBUTTONDOWN:
        if (hovered() == self->openEntry_) {
            self->ignoreNextPress_ = true; // a second click on the name only closes the menu
        }
        break;
    case WM_KEYDOWN: {
        const bool inSubmenu =
            self->selectedMenu_ != nullptr && self->openEntry_ >= 0 && self->openEntry_ != overflowEntry &&
            self->selectedMenu_ !=
                ::GetSubMenu(self->menu_, self->entries_[static_cast<std::size_t>(self->openEntry_)].position);
        int next = -1;
        if (message.wParam == VK_LEFT && !inSubmenu) {
            next = step(-1);
        } else if (message.wParam == VK_RIGHT && (self->selectedFlags_ & MF_POPUP) == 0) {
            next = step(1);
        }
        if (next >= 0) {
            self->nextEntry_ = next;
            ::EndMenu();
            return 1;
        }
        break;
    }
    default:
        break;
    }
    return ::CallNextHookEx(nullptr, code, wParam, lParam);
}

void TitleStrip::openMenu(int index, bool fromKeyboard) {
    if (!attached() || openStrip != nullptr) {
        return;
    }
    openStrip = this;
    const HHOOK filter = ::SetWindowsHookExW(WH_MSGFILTER, menuFilter, nullptr, ::GetCurrentThreadId());
    const HWND window = host_.window();
    bool selectFirst = fromKeyboard;
    openEntry_ = index;
    while (openEntry_ >= 0 && attached()) {
        nextEntry_ = -1;
        selectedMenu_ = nullptr;
        selectedFlags_ = 0;
        HMENU popup = nullptr;
        HMENU overflow = nullptr;
        Rect area = overflowArea_;
        if (openEntry_ == overflowEntry) {
            overflow = ::CreatePopupMenu();
            for (const auto& entry : entries_) {
                if (!entry.hidden) {
                    continue;
                }
                if (const HMENU sub = ::GetSubMenu(menu_, entry.position); sub != nullptr) {
                    ::AppendMenuW(overflow, MF_POPUP, reinterpret_cast<UINT_PTR>(sub), entry.name().c_str());
                } else {
                    ::AppendMenuW(overflow, MF_STRING, entry.command, entry.name().c_str());
                }
            }
            popup = overflow;
        } else {
            const Entry& entry = entries_[static_cast<std::size_t>(openEntry_)];
            popup = ::GetSubMenu(menu_, entry.position);
            area = entry.area;
        }
        if (popup == nullptr) {
            break;
        }
        invalidate();
        ::UpdateWindow(strip_);
        const float factor = scale();
        RECT exclude{static_cast<LONG>(area.x * factor), static_cast<LONG>(area.y * factor),
                     static_cast<LONG>(area.right() * factor), static_cast<LONG>(area.bottom() * factor)};
        ::MapWindowPoints(strip_, nullptr, reinterpret_cast<POINT*>(&exclude), 2);
        TPMPARAMS parameters{};
        parameters.cbSize = sizeof(parameters);
        parameters.rcExclude = exclude;
        ::GetCursorPos(&menuOpenedAt_);
        if (std::exchange(selectFirst, false)) {
            ::PostMessageW(window, WM_KEYDOWN, VK_DOWN, 0);
        }
        ::TrackPopupMenuEx(popup, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_LEFTBUTTON | TPM_VERTICAL, exclude.left,
                           exclude.bottom + 2, window, &parameters);
        if (overflow != nullptr) {
            while (::GetMenuItemCount(overflow) > 0) {
                ::RemoveMenu(overflow, 0, MF_BYPOSITION); // the submenus belong to Notepad++
            }
            ::DestroyMenu(overflow);
        }
        openEntry_ = nextEntry_;
    }
    openEntry_ = -1;
    openStrip = nullptr;
    if (filter != nullptr) {
        ::UnhookWindowsHookEx(filter);
    }
    if (attached()) {
        invalidate();
    }
}

void TitleStrip::runEntry(int index, bool fromKeyboard) {
    if (index == overflowEntry) {
        openMenu(index, fromKeyboard);
        return;
    }
    const Entry entry = entries_[static_cast<std::size_t>(index)];
    if (entry.command != 0) {
        host_.send(WM_COMMAND, entry.command);
    } else {
        openMenu(index, fromKeyboard);
    }
}

void TitleStrip::enterKeyboardMode() {
    if (keyboardMode_ || entries_.empty()) {
        return;
    }
    keyboardMode_ = true;
    hotEntry_ = 0;
    previousFocus_ = ::SetFocus(strip_);
    invalidate();
}

void TitleStrip::leaveKeyboardMode(bool restoreFocus) {
    if (!std::exchange(keyboardMode_, false)) {
        return;
    }
    hotEntry_ = -1;
    if (restoreFocus && previousFocus_ != nullptr && ::IsWindow(previousFocus_)) {
        ::SetFocus(previousFocus_);
    }
    previousFocus_ = nullptr;
    invalidate();
}

// ---- Messages ------------------------------------------------------------------------------------------------------

LRESULT CALLBACK TitleStrip::stripProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto& created = *reinterpret_cast<const CREATESTRUCTW*>(lParam);
        ::SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(created.lpCreateParams));
        return ::DefWindowProcW(window, message, wParam, lParam);
    }
    auto* self = reinterpret_cast<TitleStrip*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
    if (self == nullptr || self->strip_ != window) {
        return ::DefWindowProcW(window, message, wParam, lParam);
    }
    return self->onStripMessage(message, wParam, lParam);
}

LRESULT TitleStrip::onStripMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    const auto pointFrom = [&] {
        return Point{static_cast<float>(GET_X_LPARAM(lParam)) / scale(),
                     static_cast<float>(GET_Y_LPARAM(lParam)) / scale()};
    };
    switch (message) {
    case WM_WINDOWPOSCHANGING: {
        // The band leaves a small margin, but the row has to reach the window's edges.
        auto& position = *reinterpret_cast<WINDOWPOS*>(lParam);
        RECT bands{};
        ::GetClientRect(bands_, &bands);
        position.flags &= ~static_cast<UINT>(SWP_NOMOVE | SWP_NOSIZE);
        position.x = 0;
        position.y = 0;
        position.cx = bands.right;
        position.cy = static_cast<int>(std::lround(static_cast<float>(options_.rowHeight) * scale()));
        return 0;
    }
    case WM_GETOBJECT:
        if (static_cast<LONG>(lParam) == UiaRootObjectId) {
            if (!accessibility_) {
                accessibility_ = std::make_unique<Accessibility>(strip_, [this](const Ui::Action& action) {
                    if (!action.onlyFocus) { // reading the row must not open menus or close Notepad++
                        ::PostMessageW(strip_, performMessage, action.id, 0); // a menu would keep the caller waiting
                    }
                });
                accessibility_->update(describe(), 0, scale());
            }
            return accessibility_->answer(wParam, lParam);
        }
        break;
    case performMessage:
        if (wParam > firstButtonId) {
            pressButton(static_cast<int>(wParam - firstButtonId));
        } else if (wParam - 1 < entries_.size() || wParam - 1 == overflowEntry) {
            runEntry(static_cast<int>(wParam - 1), true);
        }
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT area{};
        const HDC dc = ::BeginPaint(strip_, &area);
        paint(dc);
        ::EndPaint(strip_, &area);
        return 0;
    }
    case WM_PRINTCLIENT:
        paint(reinterpret_cast<HDC>(wParam));
        return 0;
    case WM_NCHITTEST: {
        POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ::ScreenToClient(strip_, &point);
        return frameApplies() && hitTest(point) != HTCLIENT ? HTTRANSPARENT : HTCLIENT;
    }
    case WM_MOUSEMOVE: {
        const int entry = entryAt(pointFrom());
        if (entry != hotEntry_ && !keyboardMode_) {
            hotEntry_ = entry;
            invalidate();
        }
        setHot(0);
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, strip_, 0};
        ::TrackMouseEvent(&track);
        return 0;
    }
    case WM_MOUSELEAVE:
        if (!keyboardMode_ && hotEntry_ != -1) {
            hotEntry_ = -1;
            invalidate();
        }
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        const int entry = entryAt(pointFrom());
        if (std::exchange(ignoreNextPress_, false) || entry < 0) {
            return 0;
        }
        leaveKeyboardMode(true);
        runEntry(entry, false);
        return 0;
    }
    case WM_KEYDOWN: {
        if (!keyboardMode_) {
            break;
        }
        const int count = static_cast<int>(entries_.size());
        const auto move = [&](int direction) {
            for (int i = 1; i <= count; ++i) {
                const int next = ((hotEntry_ + direction * i) % count + count) % count;
                if (!entries_[static_cast<std::size_t>(next)].hidden) {
                    hotEntry_ = next;
                    break;
                }
            }
            invalidate();
        };
        switch (wParam) {
        case VK_LEFT:
            move(-1);
            break;
        case VK_RIGHT:
            move(1);
            break;
        case VK_ESCAPE:
            leaveKeyboardMode(true);
            break;
        case VK_DOWN:
        case VK_UP:
        case VK_RETURN:
        case VK_SPACE: {
            const int entry = hotEntry_;
            leaveKeyboardMode(true);
            runEntry(entry, true);
            break;
        }
        default:
            break;
        }
        return 0;
    }
    case WM_CHAR: {
        const auto letter = static_cast<wchar_t>(std::towlower(static_cast<wchar_t>(wParam)));
        for (std::size_t i = 0; keyboardMode_ && i < entries_.size(); ++i) {
            if (entries_[i].accessKey == letter && !entries_[i].hidden) {
                leaveKeyboardMode(true);
                runEntry(static_cast<int>(i), true);
                break;
            }
        }
        return 0;
    }
    case WM_KILLFOCUS:
        leaveKeyboardMode(false);
        return 0;
    default:
        break;
    }
    return ::DefWindowProcW(strip_, message, wParam, lParam);
}

LRESULT CALLBACK TitleStrip::bandProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR,
                                           DWORD_PTR data) {
    auto& self = *reinterpret_cast<TitleStrip*>(data);
    if (message == WM_NCHITTEST && self.attached()) {
        RECT strip{};
        ::GetWindowRect(self.strip_, &strip);
        if (::PtInRect(&strip, {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)})) {
            return HTTRANSPARENT;
        }
    }
    if (message == RB_SETBANDINFOW && self.attached() && lParam != 0) {
        // Notepad++ describes its toolbar anew when the icons change. It has to stay on a line of its own.
        auto info = *reinterpret_cast<const REBARBANDINFOW*>(lParam);
        if ((info.fMask & RBBIM_STYLE) != 0 && ::SendMessageW(window, RB_IDTOINDEX, bandId, 0) == 0 && wParam == 1) {
            info.fStyle |= RBBS_BREAK;
            return ::DefSubclassProc(window, message, wParam, reinterpret_cast<LPARAM>(&info));
        }
    }
    // While drawing, Notepad++ asks for the first band and expects its toolbar there.
    if (message == RB_GETBANDINFOW && self.drawingBands_ && wParam == 0) {
        wParam = 1;
    }
    return ::DefSubclassProc(window, message, wParam, lParam);
}

void TitleStrip::setHot(int code) {
    if (hotButton_ != code) {
        hotButton_ = code;
        if (code == 0) {
            pressedButton_ = 0;
        }
        invalidate();
    }
}

void TitleStrip::pressButton(int code) {
    const WPARAM command = code == HTCLOSE              ? SC_CLOSE
                           : code == HTMINBUTTON        ? SC_MINIMIZE
                           : ::IsZoomed(host_.window()) ? SC_RESTORE
                                                        : SC_MAXIMIZE;
    setHot(0);
    ::PostMessageW(host_.window(), WM_SYSCOMMAND, command, 0);
}

std::optional<LRESULT> TitleStrip::handle(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (!attached()) {
        return std::nullopt;
    }
    const auto isButton = [](WPARAM code) { return code == HTMINBUTTON || code == HTMAXBUTTON || code == HTCLOSE; };
    switch (message) {
    case WM_NCCALCSIZE: {
        if (wParam == FALSE || !frameApplies()) {
            break;
        }
        auto& area = reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam)->rgrc[0];
        const LONG top = area.top;
        ::DefSubclassProc(window, message, wParam, lParam);
        area.top = top; // the row takes the place of the title bar
        if (::IsZoomed(window)) {
            area.top += frameThickness(); // a maximized window reaches past the screen's edge
            MONITORINFO monitor{};
            monitor.cbSize = sizeof(monitor);
            if (::GetMonitorInfoW(::MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor)) {
                if (taskbarHidesAt(ABE_TOP, monitor.rcMonitor)) {
                    area.top += 2;
                } else if (taskbarHidesAt(ABE_BOTTOM, monitor.rcMonitor)) {
                    area.bottom -= 2;
                }
            }
        }
        return 0;
    }
    case WM_NCHITTEST: {
        const LRESULT normal = ::DefSubclassProc(window, message, wParam, lParam);
        if (normal != HTCLIENT || !frameApplies()) {
            return normal;
        }
        const POINT screen{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        RECT strip{};
        ::GetWindowRect(strip_, &strip);
        if (!::PtInRect(&strip, screen)) {
            return normal;
        }
        const int code = hitTest({screen.x - strip.left, screen.y - strip.top});
        if (code == HTTOP) {
            const int corner = frameThickness() * 2;
            return screen.x < strip.left + corner ? HTTOPLEFT : screen.x >= strip.right - corner ? HTTOPRIGHT : HTTOP;
        }
        return code;
    }
    case WM_NCMOUSEMOVE: {
        setHot(isButton(wParam) ? static_cast<int>(wParam) : 0);
        if (hotButton_ != 0) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE | TME_NONCLIENT, window, 0};
            ::TrackMouseEvent(&track);
            return 0;
        }
        break;
    }
    case WM_NCMOUSELEAVE:
        setHot(0);
        break;
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONDBLCLK:
        leaveKeyboardMode(true);
        if (isButton(wParam)) {
            hotButton_ = pressedButton_ = static_cast<int>(wParam);
            invalidate();
            return 0;
        }
        break;
    case WM_NCLBUTTONUP:
        if (isButton(wParam)) {
            if (std::exchange(pressedButton_, 0) == static_cast<int>(wParam)) {
                pressButton(static_cast<int>(wParam));
            }
            return 0;
        }
        break;
    case WM_SYSCOMMAND:
        if ((wParam & 0xFFF0) == SC_KEYMENU && frameApplies()) {
            const auto letter = static_cast<wchar_t>(std::towlower(static_cast<wchar_t>(lParam)));
            if (letter == L' ') {
                break; // the window menu
            }
            if (letter == 0) {
                if (keyboardMode_) {
                    leaveKeyboardMode(true);
                } else {
                    enterKeyboardMode();
                }
                return 0;
            }
            for (std::size_t i = 0; i < entries_.size(); ++i) {
                if (entries_[i].accessKey == letter && !entries_[i].hidden) {
                    runEntry(static_cast<int>(i), true);
                    return 0;
                }
            }
        }
        break;
    case WM_MENUSELECT:
        selectedMenu_ = reinterpret_cast<HMENU>(lParam);
        selectedFlags_ = HIWORD(wParam);
        break;
    case WM_NOTIFY: {
        const auto& header = *reinterpret_cast<const NMHDR*>(lParam);
        if (header.hwndFrom == bands_ && header.code == static_cast<UINT>(NM_CUSTOMDRAW)) {
            drawingBands_ = true;
            const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
            drawingBands_ = false;
            return result;
        }
        break;
    }
    case WM_SETTEXT:
    case WM_NCACTIVATE:
    case WM_ACTIVATE:
    case WM_SIZE: {
        const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
        if (attached()) {
            if (message == WM_SIZE) {
                ::SetWindowPos(strip_, nullptr, 0, 0, 0, 0, SWP_NOZORDER | SWP_NOACTIVATE);
                dropMenuBar(); // Notepad++ may have put it back
            }
            invalidate();
        }
        return result;
    }
    case NPPM_HIDEMENU: {
        const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
        menuHidden_ = lParam == TRUE;
        dropMenuBar();
        invalidate();
        return result;
    }
    case WM_DPICHANGED: {
        const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
        resizeBand();
        return result;
    }
    default:
        break;
    }
    return std::nullopt;
}

} // namespace nppthemes
