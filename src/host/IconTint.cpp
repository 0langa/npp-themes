#include "host/IconTint.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string_view>
#include <vector>

namespace nppthemes {
namespace {

constexpr UINT_PTR toolbarSubclass = 0x4E56;
constexpr UINT_PTR tabsSubclass = 0x4E57;
constexpr int firstVersionThatPrintsTabs = 8700;

struct ListMessages {
    UINT set;
    UINT get;
};
constexpr std::array<ListMessages, 4> listMessages{{{TB_SETIMAGELIST, TB_GETIMAGELIST},
                                                    {TB_SETHOTIMAGELIST, TB_GETHOTIMAGELIST},
                                                    {TB_SETDISABLEDIMAGELIST, TB_GETDISABLEDIMAGELIST},
                                                    {TB_SETPRESSEDIMAGELIST, TB_GETPRESSEDIMAGELIST}}};

[[nodiscard]] bool isClass(HWND window, std::wstring_view wanted) {
    wchar_t name[64]{};
    ::GetClassNameW(window, name, static_cast<int>(std::size(name)));
    return wanted == name;
}

/// Reads a bitmap as 32-bit pixels, top row first.
[[nodiscard]] std::vector<std::uint32_t> readPixels(HDC dc, HBITMAP bitmap, int width, int height) {
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    std::vector<std::uint32_t> pixels(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    ::GetDIBits(dc, bitmap, 0, static_cast<UINT>(height), pixels.data(), &info, DIB_RGB_COLORS);
    return pixels;
}

[[nodiscard]] Color colorOf(std::uint32_t pixel) {
    return rgb(pixel & 0xFFFFFF);
}

/// How colorful a pixel is, 0 for gray and 1 for a clear color.
[[nodiscard]] double colorfulness(Color c) {
    const int spread = std::max({c.r, c.g, c.b}) - std::min({c.r, c.g, c.b});
    return std::clamp((spread - 20) / 50.0, 0.0, 1.0);
}

} // namespace

void IconTint::start(const Palette& palette) {
    palette_ = palette;
    active_ = true;
    for (auto& [window, toolbar] : toolbars_) {
        (void)toolbar;
        setLists(window);
    }
    ::EnumChildWindows(
        host_.window(),
        [](HWND child, LPARAM self) -> BOOL {
            reinterpret_cast<IconTint*>(self)->consider(child);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(this));
}

void IconTint::stop() {
    active_ = false;
    for (auto& [window, toolbar] : toolbars_) {
        ::RemoveWindowSubclass(window, toolbarProcedure, toolbarSubclass);
        for (std::size_t kind = 0; kind < KindCount; ++kind) {
            if (toolbar.tinted[kind] != nullptr) {
                ::SendMessageW(window, listMessages[kind].set, 0, reinterpret_cast<LPARAM>(toolbar.original[kind]));
                ::ImageList_Destroy(toolbar.tinted[kind]);
            }
        }
    }
    toolbars_.clear();
    for (HWND child = ::GetWindow(host_.window(), GW_CHILD); child != nullptr;
         child = ::GetWindow(child, GW_HWNDNEXT)) {
        if (::RemoveWindowSubclass(child, tabsProcedure, tabsSubclass)) {
            ::InvalidateRect(child, nullptr, TRUE);
        }
    }
}

void IconTint::consider(HWND window) {
    if (!active_) {
        return;
    }
    if (isClass(window, TOOLBARCLASSNAMEW)) {
        if (!toolbars_.contains(window)) {
            toolbars_.emplace(window, Toolbar{});
            ::SetWindowSubclass(window, toolbarProcedure, toolbarSubclass, reinterpret_cast<DWORD_PTR>(this));
            setLists(window);
        }
    } else if (isClass(window, WC_TABCONTROLW) && ::GetParent(window) == host_.window() &&
               host_.version() >= firstVersionThatPrintsTabs) {
        ::SetWindowSubclass(window, tabsProcedure, tabsSubclass, reinterpret_cast<DWORD_PTR>(this));
        ::InvalidateRect(window, nullptr, FALSE);
    }
}

// ---- Toolbars ------------------------------------------------------------------------------------------------------

/// Replaces the pictures of a toolbar with tinted copies. The originals stay untouched, they belong to Notepad++.
void IconTint::setLists(HWND window) {
    auto& toolbar = toolbars_[window];
    passing_ = true;
    for (std::size_t kind = 0; kind < KindCount; ++kind) {
        const auto current = reinterpret_cast<HIMAGELIST>(::SendMessageW(window, listMessages[kind].get, 0, 0));
        if (current != nullptr && current != toolbar.tinted[kind]) {
            toolbar.original[kind] = current;
        }
        const HIMAGELIST old = toolbar.tinted[kind];
        toolbar.tinted[kind] = toolbar.original[kind] != nullptr ? tint(toolbar.original[kind]) : nullptr;
        if (toolbar.tinted[kind] != nullptr) {
            ::SendMessageW(window, listMessages[kind].set, 0, reinterpret_cast<LPARAM>(toolbar.tinted[kind]));
        }
        if (old != nullptr) {
            ::ImageList_Destroy(old);
        }
    }
    passing_ = false;
    ::InvalidateRect(window, nullptr, TRUE);
}

HIMAGELIST IconTint::tint(HIMAGELIST original) const {
    int width = 0;
    int height = 0;
    const int count = ::ImageList_GetImageCount(original);
    if (!::ImageList_GetIconSize(original, &width, &height) || count == 0) {
        return nullptr;
    }
    const HIMAGELIST result = ::ImageList_Create(width, height, ILC_COLOR32 | ILC_MASK, count, 0);
    const HDC dc = ::GetDC(nullptr);
    const Color background = palette_[Slot::Window];
    const Color line = mix(background, palette_[Slot::WindowText], 0.85);
    for (int i = 0; i < count; ++i) {
        const HICON icon = ::ImageList_GetIcon(original, i, ILD_TRANSPARENT);
        ICONINFO parts{};
        if (icon == nullptr || !::GetIconInfo(icon, &parts)) {
            ::ImageList_AddIcon(result, icon);
            continue;
        }
        if (parts.hbmColor != nullptr) {
            auto pixels = readPixels(dc, parts.hbmColor, width, height);
            for (auto& pixel : pixels) {
                const std::uint32_t alpha = pixel >> 24;
                if (alpha == 0) {
                    continue;
                }
                const Color before = colorOf(pixel);
                const double lightness = (before.r + before.g + before.b) / 765.0;
                const Color quiet = mix(background, line, lightness);
                const Color after = mix(quiet, ensureContrast(before, background, 3.0), colorfulness(before));
                pixel = alpha << 24 | static_cast<std::uint32_t>(after.r) << 16 |
                        static_cast<std::uint32_t>(after.g) << 8 | after.b;
            }
            const HBITMAP changed = ::CreateBitmap(width, height, 1, 32, pixels.data());
            ICONINFO made{TRUE, 0, 0, parts.hbmMask, changed};
            const HICON tinted = ::CreateIconIndirect(&made);
            ::ImageList_AddIcon(result, tinted != nullptr ? tinted : icon);
            if (tinted != nullptr) {
                ::DestroyIcon(tinted);
            }
            ::DeleteObject(changed);
            ::DeleteObject(parts.hbmColor);
        } else {
            ::ImageList_AddIcon(result, icon);
        }
        ::DeleteObject(parts.hbmMask);
        ::DestroyIcon(icon);
    }
    ::ReleaseDC(nullptr, dc);
    return result;
}

LRESULT CALLBACK IconTint::toolbarProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id,
                                            DWORD_PTR data) {
    auto& self = *reinterpret_cast<IconTint*>(data);
    if (message == WM_NCDESTROY) {
        ::RemoveWindowSubclass(window, toolbarProcedure, id);
        if (const auto found = self.toolbars_.find(window); found != self.toolbars_.end()) {
            for (const HIMAGELIST list : found->second.tinted) {
                if (list != nullptr) {
                    ::ImageList_Destroy(list);
                }
            }
            self.toolbars_.erase(found);
        }
        return ::DefSubclassProc(window, message, wParam, lParam);
    }
    if (wParam == 0 && !self.passing_) {
        for (std::size_t kind = 0; kind < KindCount; ++kind) {
            if (message == listMessages[kind].get) {
                return reinterpret_cast<LRESULT>(self.toolbars_[window].original[kind]);
            }
            if (message == listMessages[kind].set) {
                auto& toolbar = self.toolbars_[window];
                const HIMAGELIST before = std::exchange(toolbar.original[kind], reinterpret_cast<HIMAGELIST>(lParam));
                const HIMAGELIST old = toolbar.tinted[kind];
                toolbar.tinted[kind] = lParam != 0 ? self.tint(toolbar.original[kind]) : nullptr;
                ::DefSubclassProc(window, message, wParam, reinterpret_cast<LPARAM>(toolbar.tinted[kind]));
                if (old != nullptr) {
                    ::ImageList_Destroy(old);
                }
                return reinterpret_cast<LRESULT>(before);
            }
        }
    }
    return ::DefSubclassProc(window, message, wParam, lParam);
}

// ---- Tabs ----------------------------------------------------------------------------------------------------------

LRESULT CALLBACK IconTint::tabsProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id,
                                         DWORD_PTR data) {
    if (message == WM_NCDESTROY) {
        ::RemoveWindowSubclass(window, tabsProcedure, id);
    } else if (message == WM_PAINT) {
        reinterpret_cast<IconTint*>(data)->paintTabs(window);
        return 0;
    } else if (message == WM_ERASEBKGND) {
        return TRUE; // painted together with the tabs
    }
    return ::DefSubclassProc(window, message, wParam, lParam);
}

/// Lets Notepad++ draw its tabs into a picture and strengthens the faint close and pin buttons there.
void IconTint::paintTabs(HWND window) {
    PAINTSTRUCT area{};
    const HDC dc = ::BeginPaint(window, &area);
    RECT client{};
    ::GetClientRect(window, &client);
    const HDC target = buffer_.prepare(dc, client.right, client.bottom);
    if (target != nullptr && client.right > 0 && client.bottom > 0) {
        const HBRUSH brush = ::CreateSolidBrush(toColorRef(palette_[Slot::Window]));
        ::FillRect(target, &client, brush);
        ::DeleteObject(brush);
        ::DefSubclassProc(window, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(target), PRF_CLIENT);
        ::GdiFlush();

        // Two buttons of 16 units with 4 between them, centered in the thickness of the tab, at its right or upper end.
        const bool vertical = (::GetWindowLongPtrW(window, GWL_STYLE) & TCS_VERTICAL) != 0;
        const auto scaled = [dpi = static_cast<int>(::GetDpiForWindow(window))](int value) {
            return ::MulDiv(value, dpi, 96);
        };
        const int count = static_cast<int>(::SendMessageW(window, TCM_GETITEMCOUNT, 0, 0));
        for (int i = 0; i < count; ++i) {
            RECT tab{};
            ::SendMessageW(window, TCM_GETITEMRECT, static_cast<WPARAM>(i), reinterpret_cast<LPARAM>(&tab));
            const int thickness = vertical ? tab.right - tab.left : tab.bottom - tab.top;
            const int border = std::max(0, (thickness - scaled(16)) / 2);
            if (vertical) {
                tab.bottom = std::min<LONG>(tab.bottom, tab.top + border + scaled(36));
                ::InflateRect(&tab, -border, 0);
            } else {
                tab.left = std::max<LONG>(tab.left, tab.right - border - scaled(36));
                ::InflateRect(&tab, 0, -border);
                ::OffsetRect(&tab, 0, scaled(2)); // the accent line pushes everything down a little
            }
            RECT shown{};
            if (::IntersectRect(&shown, &tab, &client)) {
                strengthen(shown, buffer_);
            }
        }
        const RECT& changed = area.rcPaint;
        ::BitBlt(dc, changed.left, changed.top, changed.right - changed.left, changed.bottom - changed.top, target,
                 changed.left, changed.top, SRCCOPY);
    }
    ::EndPaint(window, &area);
}

/// Moves pixels further away from the background if they hardly differ from it.
void IconTint::strengthen(const RECT& area, const BackBuffer& picture) const {
    auto* pixels = const_cast<std::uint32_t*>(picture.pixels());
    const auto at = [&](LONG x, LONG y) -> std::uint32_t& { return pixels[y * picture.width() + x]; };
    // The most frequent color is the tab's own.
    std::unordered_map<std::uint32_t, int> counts;
    for (LONG y = area.top; y < area.bottom; ++y) {
        for (LONG x = area.left; x < area.right; ++x) {
            ++counts[at(x, y) & 0xFFFFFF];
        }
    }
    const auto most = std::max_element(counts.begin(), counts.end(),
                                       [](const auto& a, const auto& b) { return a.second < b.second; });
    if (most == counts.end()) {
        return;
    }
    const Color background = colorOf(most->first);
    const auto stronger = [](int value, int base) {
        constexpr int faint = 70;
        constexpr double factor = 2.6;
        const int difference = value - base;
        const double wanted =
            std::abs(difference) < faint
                ? difference * factor
                : std::copysign(std::max(faint * factor, std::abs(static_cast<double>(difference))), difference);
        return static_cast<std::uint32_t>(std::clamp(base + static_cast<int>(wanted), 0, 255));
    };
    for (LONG y = area.top; y < area.bottom; ++y) {
        for (LONG x = area.left; x < area.right; ++x) {
            auto& pixel = at(x, y);
            const Color c = colorOf(pixel);
            if (c != background) {
                pixel =
                    stronger(c.r, background.r) << 16 | stronger(c.g, background.g) << 8 | stronger(c.b, background.b);
            }
        }
    }
}

} // namespace nppthemes
