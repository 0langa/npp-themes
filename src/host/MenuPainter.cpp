#include "host/MenuPainter.h"

#include <algorithm>
#include <cwctype>
#include <iterator>

#include <dwmapi.h>

namespace nppthemes {
namespace {

constexpr float sidePadding = 12.0f;
constexpr float iconColumn = 24.0f;
constexpr float shortcutGap = 32.0f;
constexpr float arrowColumn = 20.0f;
constexpr float itemPadding = 6.0f;
constexpr float separatorHeight = 9.0f;
const TextLook menuText{.size = 13.0f};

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
}

bool MenuPainter::owns(ULONG_PTR data) const {
    if (data == 0) {
        return false;
    }
    return std::any_of(open_.begin(), open_.end(), [data](const auto& entry) {
        return std::any_of(entry.second.begin(), entry.second.end(),
                           [data](const auto& item) { return reinterpret_cast<ULONG_PTR>(item.get()) == data; });
    });
}

void MenuPainter::takeOver(HMENU menu) {
    if (open_.contains(menu)) {
        giveBack(menu);
    }
    auto& items = open_[menu];
    const int count = ::GetMenuItemCount(menu);
    for (int i = 0; i < count; ++i) {
        wchar_t text[512]{};
        MENUITEMINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = MIIM_FTYPE | MIIM_STRING | MIIM_SUBMENU | MIIM_DATA | MIIM_BITMAP;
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
            for (const auto& item : entry->second) {
                if (reinterpret_cast<ULONG_PTR>(item.get()) == info.dwItemData) {
                    MENUITEMINFOW change{};
                    change.cbSize = sizeof(change);
                    change.fMask = MIIM_FTYPE | MIIM_DATA;
                    change.fType = item->originalType;
                    change.dwItemData = item->originalData;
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
    if (item.separator) {
        request.itemHeight = static_cast<UINT>(separatorHeight * scale_);
        request.itemWidth = 0;
        return true;
    }
    const Size label = canvas_.measure(item.label, menuText);
    float width = sidePadding + iconColumn + label.w + arrowColumn + sidePadding;
    if (!item.shortcut.empty()) {
        width += shortcutGap + canvas_.measure(item.shortcut, menuText).w;
    }
    // Windows adds the width of a check mark by itself.
    width -= static_cast<float>(::GetSystemMetrics(SM_CXMENUCHECK)) / scale_;
    request.itemWidth = static_cast<UINT>(width * scale_);
    request.itemHeight = static_cast<UINT>((label.h + 2 * itemPadding) * scale_);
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
        const Rect content{sidePadding + iconColumn, 0, row.w - 2 * sidePadding - iconColumn - arrowColumn, row.h};
        TextLook look = menuText;
        if ((request.itemState & ODS_DEFAULT) != 0) {
            look.weight = Weight::Semibold;
        }
        canvas_.text(item.label, content, look, text);
        if (!item.shortcut.empty()) {
            TextLook right = menuText;
            right.align = Align::Right;
            canvas_.text(item.shortcut, {content.x, 0, content.w + arrowColumn, row.h}, right,
                         disabled ? text : colors[Slot::MutedText]);
        }
        if (item.submenu) {
            canvas_.icon(symbol::chevronRight, row.rightPart(sidePadding + arrowColumn), 9,
                         disabled ? text : colors[Slot::MutedText]);
        }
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
    switch (message) {
    case WM_INITMENUPOPUP: {
        // The window fills in its menu first.
        const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
        if (palette_ != nullptr) {
            takeOver(reinterpret_cast<HMENU>(wParam));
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
