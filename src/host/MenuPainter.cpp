#include "host/MenuPainter.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <iterator>
#include <string_view>

#include <dwmapi.h>

namespace nppthemes {
namespace {

constexpr float sidePadding = 12.0f;
constexpr float iconColumn = 24.0f;
constexpr float textStart = sidePadding + iconColumn;
constexpr float shortcutGap = 32.0f;
constexpr float arrowColumn = 20.0f;
constexpr float itemPadding = 6.0f;
constexpr float separatorHeight = 9.0f;
const TextLook menuText{.size = 13.0f};
const TextLook defaultText{.size = 13.0f, .weight = Weight::Semibold};

[[nodiscard]] float scaleOf(HWND window) {
    return static_cast<float>(::GetDpiForWindow(window)) / 96.0f;
}

/// "&File" is shown as "File", "&&" as "&".
[[nodiscard]] std::wstring withoutAccessKey(const std::wstring& text) {
    std::wstring result;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == L'&' && i + 1 < text.size()) {
            ++i;
        }
        if (i < text.size()) {
            result += text[i];
        }
    }
    return result;
}

[[nodiscard]] wchar_t accessKey(const std::wstring& text) {
    for (std::size_t i = 0; i + 1 < text.size(); ++i) {
        if (text[i] == L'&') {
            if (text[i + 1] != L'&') {
                return static_cast<wchar_t>(std::towlower(text[i + 1]));
            }
            ++i;
        }
    }
    return 0;
}

/// The small pictures of the window menu are numbers rather than bitmaps.
[[nodiscard]] wchar_t systemSymbol(HBITMAP picture) {
    if (picture == HBMMENU_POPUP_CLOSE) {
        return symbol::close;
    }
    if (picture == HBMMENU_POPUP_RESTORE) {
        return symbol::restore;
    }
    if (picture == HBMMENU_POPUP_MAXIMIZE) {
        return symbol::maximize;
    }
    if (picture == HBMMENU_POPUP_MINIMIZE) {
        return symbol::minimize;
    }
    return 0;
}

[[nodiscard]] bool isRealBitmap(HBITMAP picture) {
    return reinterpret_cast<ULONG_PTR>(picture) > 16 && picture != HBMMENU_CALLBACK;
}

/// Asks the owner of a menu window to draw that window without the fade.
[[nodiscard]] UINT endFadeMessage() {
    static const UINT message = ::RegisterWindowMessageW(L"NppThemes.EndMenuFade");
    return message;
}

void endFade(HWND menuWindow) {
    wchar_t name[16]{};
    ::GetClassNameW(menuWindow, name, static_cast<int>(std::size(name)));
    if (std::wstring_view(name) != L"#32768") {
        return; // the menu is gone already
    }
    ::SetWindowLongPtrW(menuWindow, GWL_EXSTYLE, ::GetWindowLongPtrW(menuWindow, GWL_EXSTYLE) & ~WS_EX_LAYERED);
    ::RedrawWindow(menuWindow, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_UPDATENOW);
}

void drawBitmap(HDC dc, HBITMAP picture, const RECT& area) {
    BITMAP info{};
    if (::GetObjectW(picture, sizeof(info), &info) == 0) {
        return;
    }
    const HDC source = ::CreateCompatibleDC(dc);
    const HGDIOBJ previous = ::SelectObject(source, picture);
    const int x = area.left + (area.right - area.left - info.bmWidth) / 2;
    const int y = area.top + (area.bottom - area.top - info.bmHeight) / 2;
    if (info.bmBitsPixel == 32) {
        const BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        ::GdiAlphaBlend(dc, x, y, info.bmWidth, info.bmHeight, source, 0, 0, info.bmWidth, info.bmHeight, blend);
    } else {
        ::BitBlt(dc, x, y, info.bmWidth, info.bmHeight, source, 0, 0, SRCCOPY);
    }
    ::SelectObject(source, previous);
    ::DeleteDC(source);
}

} // namespace

void MenuPainter::setPalette(const Palette* palette) {
    palette_ = palette;
    if (background_ != nullptr) {
        ::DeleteObject(background_);
        background_ = nullptr;
    }
    if (palette_ != nullptr) {
        background_ = ::CreateSolidBrush(toColorRef((*palette_)[Slot::Window]));
    }
}

void MenuPainter::styleMenuWindow(HWND menuWindow) const {
    if (palette_ == nullptr) {
        return;
    }
    constexpr DWORD cornerPreference = 33;
    constexpr DWORD borderColor = 34;
    const DWORD rounded = 2;
    const COLORREF border = toColorRef((*palette_)[Slot::Border]);
    ::DwmSetWindowAttribute(menuWindow, cornerPreference, &rounded, sizeof(rounded));
    ::DwmSetWindowAttribute(menuWindow, borderColor, &border, sizeof(border));

    // Before a menu fades in, Windows has its entries drawn into a device context that all programs of the session
    // share. If one of them deletes it, every menu of every program opens blank until Windows restarts. Menus that do
    // not fade are drawn directly and still work.
    const auto entry = open_.find(reinterpret_cast<HMENU>(::SendMessageW(menuWindow, MN_GETHMENU, 0, 0)));
    const bool fading = (::GetWindowLongPtrW(menuWindow, GWL_EXSTYLE) & WS_EX_LAYERED) != 0;
    if (fading && entry != open_.end() && !entry->second.items.empty() && !entry->second.drawn) {
        ::PostMessageW(entry->second.owner, endFadeMessage(), reinterpret_cast<WPARAM>(menuWindow), 0);
    }
}

bool MenuPainter::owns(ULONG_PTR data) const {
    if (data == 0) {
        return false;
    }
    return std::any_of(open_.begin(), open_.end(), [data](const auto& entry) {
        const auto& items = entry.second.items;
        return std::any_of(items.begin(), items.end(),
                           [data](const auto& item) { return reinterpret_cast<ULONG_PTR>(item.get()) == data; });
    });
}

void MenuPainter::takeOver(HWND owner, HMENU menu) {
    if (open_.contains(menu)) {
        giveBack(menu);
    }
    open_[menu].owner = owner;
    auto& items = open_[menu].items;
    const int count = ::GetMenuItemCount(menu);
    for (int i = 0; i < count; ++i) {
        wchar_t text[512]{};
        MENUITEMINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_STRING | MIIM_SUBMENU | MIIM_DATA | MIIM_BITMAP;
        info.dwTypeData = text;
        info.cch = static_cast<UINT>(std::size(text));
        if (!::GetMenuItemInfoW(menu, static_cast<UINT>(i), TRUE, &info) || (info.fType & MFT_OWNERDRAW) != 0) {
            continue; // someone else draws it
        }
        auto item = std::make_unique<Item>();
        item->text = text;
        const auto tab = item->text.find(L'\t');
        item->label = withoutAccessKey(item->text.substr(0, tab));
        item->shortcut = tab == std::wstring::npos ? L"" : item->text.substr(tab + 1);
        item->separator = (info.fType & MFT_SEPARATOR) != 0;
        item->radio = (info.fType & MFT_RADIOCHECK) != 0;
        item->submenu = info.hSubMenu != nullptr;
        item->isDefault = (info.fState & MFS_DEFAULT) != 0;
        item->picture = info.hbmpItem;
        item->originalType = info.fType;
        item->originalData = info.dwItemData;
        item->accessible.dwMSAASignature = static_cast<DWORD>(MSAA_MENU_SIG);
        item->accessible.cchWText = static_cast<DWORD>(item->label.size());
        item->accessible.pszWText = item->label.data();

        MENUITEMINFOW change{};
        change.cbSize = sizeof(change);
        change.fMask = MIIM_FTYPE | MIIM_DATA;
        change.fType = info.fType | MFT_OWNERDRAW;
        change.dwItemData = reinterpret_cast<ULONG_PTR>(item.get());
        if (::SetMenuItemInfoW(menu, static_cast<UINT>(i), TRUE, &change)) {
            items.push_back(std::move(item));
        }
    }
    MENUINFO info{};
    info.cbSize = sizeof(info);
    info.fMask = MIM_BACKGROUND;
    info.hbrBack = background_;
    ::SetMenuInfo(menu, &info);
}

void MenuPainter::giveBack(HMENU menu) {
    const auto entry = open_.find(menu);
    if (entry == open_.end()) {
        return;
    }
    if (::IsMenu(menu)) {
        const int count = ::GetMenuItemCount(menu);
        for (int i = 0; i < count; ++i) {
            MENUITEMINFOW info{};
            info.cbSize = sizeof(info);
            info.fMask = MIIM_DATA;
            if (!::GetMenuItemInfoW(menu, static_cast<UINT>(i), TRUE, &info)) {
                continue;
            }
            for (const auto& item : entry->second.items) {
                if (reinterpret_cast<ULONG_PTR>(item.get()) == info.dwItemData) {
                    MENUITEMINFOW change{};
                    change.cbSize = sizeof(change);
                    // Only a new picture, even the same one, makes Windows measure the entry again. Without that, it
                    // leaves no room for the text of an entry that it has never drawn itself, and the entry stays
                    // blank.
                    change.fMask = MIIM_FTYPE | MIIM_DATA | MIIM_BITMAP;
                    change.fType = item->originalType;
                    change.dwItemData = item->originalData;
                    change.hbmpItem = item->picture;
                    ::SetMenuItemInfoW(menu, static_cast<UINT>(i), TRUE, &change);
                    break;
                }
            }
        }
        MENUINFO info{};
        info.cbSize = sizeof(info);
        info.fMask = MIM_BACKGROUND;
        ::SetMenuInfo(menu, &info);
    }
    open_.erase(entry);
}

bool MenuPainter::measure(HWND window, MEASUREITEMSTRUCT& request) {
    const auto& item = *reinterpret_cast<const Item*>(request.itemData);
    scale_ = scaleOf(window);
    const auto pixels = [this](float size) { return static_cast<UINT>(std::ceil(size * scale_)); };
    if (item.separator) {
        request.itemHeight = pixels(separatorHeight);
        request.itemWidth = 0;
        return true;
    }
    const Size label = canvas_.measure(item.label, item.isDefault ? defaultText : menuText);
    float width = textStart + label.w + sidePadding;
    if (!item.shortcut.empty()) {
        width += shortcutGap + canvas_.measure(item.shortcut, menuText).w;
    }
    if (item.submenu) {
        width += arrowColumn;
    }
    // Windows makes the menu a little wider still. How much is not documented, so nothing may depend on it.
    request.itemWidth = pixels(width);
    request.itemHeight = pixels(label.h + 2 * itemPadding);
    return true;
}

bool MenuPainter::draw(const DRAWITEMSTRUCT& request) {
    if (palette_ == nullptr) {
        return false;
    }
    const auto& item = *reinterpret_cast<const Item*>(request.itemData);
    const Palette& colors = *palette_;
    const RECT& area = request.rcItem;
    if (!canvas_.begin(request.hDC, area, scale_)) {
        return false;
    }
    if (const auto entry = open_.find(reinterpret_cast<HMENU>(request.hwndItem)); entry != open_.end()) {
        entry->second.drawn = true;
    }
    const Rect row{0, 0, static_cast<float>(area.right - area.left) / scale_,
                   static_cast<float>(area.bottom - area.top) / scale_};
    canvas_.fill(row, colors[Slot::Window]);
    if (item.separator) {
        const float y = canvas_.snap(row.h / 2);
        canvas_.fill(canvas_.snap(Rect{sidePadding, y, row.w - 2 * sidePadding, 1.0f}), colors[Slot::Border]);
        canvas_.end();
    } else {
        const bool disabled = (request.itemState & (ODS_DISABLED | ODS_GRAYED)) != 0;
        const bool selected = (request.itemState & ODS_SELECTED) != 0;
        if (selected && !disabled) {
            canvas_.fillRounded(row.inset(4, 1), 4, colors[Slot::Hover]);
        }
        const Color text = disabled ? colors[Slot::DisabledText] : colors[Slot::WindowText];
        const Rect iconArea{sidePadding - 4, 0, iconColumn, row.h};
        if ((request.itemState & ODS_CHECKED) != 0) {
            canvas_.icon(item.radio ? symbol::bullet : symbol::check, iconArea, 12,
                         disabled ? text : colors[Slot::Icons]);
        } else if (const wchar_t picture = systemSymbol(item.picture); picture != 0) {
            canvas_.icon(picture, iconArea, 10, text);
        }
        const Color quiet = disabled ? text : colors[Slot::MutedText];
        Rect content{textStart, 0, row.w - textStart - sidePadding, row.h};
        if (item.submenu) {
            canvas_.icon(symbol::chevronRight, row.rightPart(arrowColumn + sidePadding), 9, quiet);
            content.w -= arrowColumn;
        }
        if (!item.shortcut.empty()) {
            const float width = canvas_.measure(item.shortcut, menuText).w;
            canvas_.text(item.shortcut, content.rightPart(width), menuText, quiet);
            content.w -= width + shortcutGap;
        }
        canvas_.text(item.label, content, item.isDefault ? defaultText : menuText, text);
        canvas_.end();
        if (isRealBitmap(item.picture) && (request.itemState & ODS_CHECKED) == 0) {
            RECT pictureArea = area;
            pictureArea.left += static_cast<LONG>(iconArea.x * scale_);
            pictureArea.right = pictureArea.left + static_cast<LONG>(iconArea.w * scale_);
            drawBitmap(request.hDC, item.picture, pictureArea);
        }
    }
    // Windows draws its own black arrow for submenus afterwards, unless the item is cut out.
    ::ExcludeClipRect(request.hDC, area.left, area.top, area.right, area.bottom);
    return true;
}

std::optional<LRESULT> MenuPainter::chooseByLetter(HMENU menu, wchar_t letter) {
    const auto wanted = static_cast<wchar_t>(std::towlower(letter));
    std::vector<int> matches;
    int selected = -1;
    const int count = ::GetMenuItemCount(menu);
    for (int i = 0; i < count; ++i) {
        wchar_t text[256]{};
        MENUITEMINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = MIIM_STRING | MIIM_STATE;
        info.dwTypeData = text;
        info.cch = static_cast<UINT>(std::size(text));
        if (!::GetMenuItemInfoW(menu, static_cast<UINT>(i), TRUE, &info)) {
            continue;
        }
        if ((info.fState & MFS_HILITE) != 0) {
            selected = i;
        }
        if (accessKey(text) == wanted) {
            matches.push_back(i);
        }
    }
    if (matches.empty()) {
        return std::nullopt;
    }
    if (matches.size() == 1) {
        return MAKELRESULT(matches.front(), MNC_EXECUTE);
    }
    const auto next = std::find_if(matches.begin(), matches.end(), [selected](int i) { return i > selected; });
    return MAKELRESULT(next == matches.end() ? matches.front() : *next, MNC_SELECT);
}

std::optional<LRESULT> MenuPainter::handle(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == endFadeMessage()) {
        endFade(reinterpret_cast<HWND>(wParam));
        return 0;
    }
    switch (message) {
    case WM_INITMENUPOPUP: {
        // The window fills in its menu first.
        const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
        if (palette_ != nullptr) {
            takeOver(window, reinterpret_cast<HMENU>(wParam));
        }
        return result;
    }
    case WM_UNINITMENUPOPUP: {
        const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
        giveBack(reinterpret_cast<HMENU>(wParam));
        return result;
    }
    case WM_MEASUREITEM: {
        auto& request = *reinterpret_cast<MEASUREITEMSTRUCT*>(lParam);
        if (request.CtlType == ODT_MENU && owns(request.itemData) && measure(window, request)) {
            return TRUE;
        }
        break;
    }
    case WM_DRAWITEM: {
        const auto& request = *reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
        if (request.CtlType == ODT_MENU && owns(request.itemData) && draw(request)) {
            return TRUE;
        }
        break;
    }
    case WM_MENUCHAR:
        if (const auto menu = reinterpret_cast<HMENU>(lParam); open_.contains(menu)) {
            return chooseByLetter(menu, static_cast<wchar_t>(LOWORD(wParam)));
        }
        break;
    default:
        break;
    }
    return std::nullopt;
}

} // namespace nppthemes
