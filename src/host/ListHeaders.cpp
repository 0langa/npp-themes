#include "host/ListHeaders.h"

#include <iterator>
#include <string_view>

#include <commctrl.h>

namespace nppthemes {
namespace {

constexpr UINT_PTR subclassId = 0x4E5A;

void fill(HDC dc, const RECT& area, Color color) {
    const HBRUSH brush = ::CreateSolidBrush(toColorRef(color));
    ::FillRect(dc, &area, brush);
    ::DeleteObject(brush);
}

} // namespace

void ListHeaders::consider(HWND window) {
    wchar_t name[32]{};
    ::GetClassNameW(window, name, static_cast<int>(std::size(name)));
    if (std::wstring_view(name) != WC_HEADERW) {
        return;
    }
    if (palette_ != nullptr) {
        ::SetWindowSubclass(window, procedure, subclassId, reinterpret_cast<DWORD_PTR>(this));
    } else {
        ::RemoveWindowSubclass(window, procedure, subclassId);
    }
    ::InvalidateRect(window, nullptr, TRUE);
}

LRESULT CALLBACK ListHeaders::procedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id,
                                        DWORD_PTR data) {
    auto& self = *reinterpret_cast<ListHeaders*>(data);
    if (message == WM_NCDESTROY) {
        ::RemoveWindowSubclass(window, procedure, id);
    } else if (message == WM_ERASEBKGND && self.palette_ != nullptr) {
        return TRUE;
    } else if (message == WM_PAINT && self.palette_ != nullptr) {
        self.paint(window);
        return 0;
    }
    return ::DefSubclassProc(window, message, wParam, lParam);
}

void ListHeaders::paint(HWND header) {
    const Palette& colors = *palette_;
    PAINTSTRUCT area{};
    const HDC dc = ::BeginPaint(header, &area);
    RECT client{};
    ::GetClientRect(header, &client);
    const HDC target =
        client.right > 0 && client.bottom > 0 ? buffer_.prepare(dc, client.right, client.bottom) : nullptr;
    if (target != nullptr) {
        const int dpi = static_cast<int>(::GetDpiForWindow(header));
        fill(target, client, colors[Slot::Window]);
        const auto font = reinterpret_cast<HFONT>(::SendMessageW(header, WM_GETFONT, 0, 0));
        const HGDIOBJ previous = ::SelectObject(target, font != nullptr ? font : ::GetStockObject(DEFAULT_GUI_FONT));
        ::SetBkMode(target, TRANSPARENT);
        const int count = static_cast<int>(::SendMessageW(header, HDM_GETITEMCOUNT, 0, 0));
        for (int i = 0; i < count; ++i) {
            RECT cell{};
            wchar_t text[256]{};
            HDITEMW item{};
            item.mask = HDI_TEXT | HDI_FORMAT;
            item.pszText = text;
            item.cchTextMax = static_cast<int>(std::size(text));
            ::SendMessageW(header, HDM_GETITEMRECT, static_cast<WPARAM>(i), reinterpret_cast<LPARAM>(&cell));
            ::SendMessageW(header, HDM_GETITEMW, static_cast<WPARAM>(i), reinterpret_cast<LPARAM>(&item));
            fill(target, {cell.right - 1, cell.top, cell.right, cell.bottom}, colors[Slot::Border]);
            const int padding = ::MulDiv(6, dpi, 96);
            ::InflateRect(&cell, -padding, 0);
            if ((item.fmt & (HDF_SORTUP | HDF_SORTDOWN)) != 0) {
                // A small triangle at the right end.
                const int size = ::MulDiv(4, dpi, 96);
                const int x = cell.right - size;
                const int y = (cell.top + cell.bottom) / 2;
                const int direction = (item.fmt & HDF_SORTUP) != 0 ? -1 : 1;
                const POINT corners[] = {{x - size, y - direction * size / 2},
                                         {x + size, y - direction * size / 2},
                                         {x, y + direction * size / 2}};
                const HGDIOBJ pen = ::SelectObject(target, ::GetStockObject(NULL_PEN));
                const HBRUSH brush = ::CreateSolidBrush(toColorRef(colors[Slot::MutedText]));
                const HGDIOBJ oldBrush = ::SelectObject(target, brush);
                ::Polygon(target, corners, 3);
                ::SelectObject(target, oldBrush);
                ::SelectObject(target, pen);
                ::DeleteObject(brush);
                cell.right -= 3 * size;
            }
            const UINT align = (item.fmt & HDF_JUSTIFYMASK) == HDF_RIGHT    ? DT_RIGHT
                               : (item.fmt & HDF_JUSTIFYMASK) == HDF_CENTER ? DT_CENTER
                                                                            : DT_LEFT;
            ::SetTextColor(target, toColorRef(colors[Slot::WindowText]));
            ::DrawTextW(target, text, -1, &cell, align | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        fill(target, {0, client.bottom - 1, client.right, client.bottom}, colors[Slot::Border]);
        ::SelectObject(target, previous);
        ::BitBlt(dc, 0, 0, client.right, client.bottom, target, 0, 0, SRCCOPY);
    }
    ::EndPaint(header, &area);
}

} // namespace nppthemes
