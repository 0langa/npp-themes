#include "host/ScrollBars.h"

#include <algorithm>
#include <cmath>

#include <commctrl.h>
#include <windowsx.h>

#include "Scintilla.h"

namespace nppthemes {
namespace {

constexpr wchar_t barClass[] = L"NppThemesScrollBar";
constexpr UINT_PTR editorSubclass = 0x4E59;
constexpr UINT_PTR marksTimer = 1;
constexpr UINT marksDelay = 250; // milliseconds after the last change on screen
constexpr int mostMarks = 3000;

// Numbers of Notepad++'s markers and indicators, see ScintillaEditView.h.
constexpr int bookmarkMarker = 20;
constexpr int historyRevertedMarker = 21;
constexpr int historySavedMarker = 22;
constexpr int historyModifiedMarker = 23;
constexpr int historyRevertedModifiedMarker = 24;

struct IndicatorColor {
    int indicator;
    Slot slot;
};
constexpr IndicatorColor indicators[] = {
    {31, Slot::MarkedText}, {28, Slot::SearchMatch}, {29, Slot::WordHighlight}, {25, Slot::Mark1},
    {24, Slot::Mark2},      {23, Slot::Mark3},       {22, Slot::Mark4},         {21, Slot::Mark5},
};

[[nodiscard]] SCROLLINFO scrollInfo(HWND editor, bool vertical) {
    SCROLLINFO info{};
    info.cbSize = sizeof(info);
    info.fMask = SIF_PAGE | SIF_POS | SIF_RANGE;
    ::GetScrollInfo(editor, vertical ? SB_VERT : SB_HORZ, &info);
    return info;
}

[[nodiscard]] bool sameScroll(const SCROLLINFO& a, const SCROLLINFO& b) {
    return a.nMin == b.nMin && a.nMax == b.nMax && a.nPage == b.nPage && a.nPos == b.nPos;
}

} // namespace

void ScrollBars::start(HINSTANCE module, const Palette& palette, bool marks) {
    palette_ = palette;
    const bool marksChanged = marks_ != marks;
    marks_ = marks;
    if (!active_) {
        WNDCLASSEXW description{};
        description.cbSize = sizeof(description);
        description.lpfnWndProc = barProcedure;
        description.hInstance = module;
        description.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
        description.lpszClassName = barClass;
        ::RegisterClassExW(&description); // fails harmlessly when it is registered already
        for (std::size_t i = 0; i < bars_.size(); ++i) {
            auto& bar = bars_[i];
            bar = {};
            bar.editor = host_.editor(static_cast<int>(i / 2));
            bar.vertical = i % 2 == 0;
            bar.window =
                ::CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_NOPARENTNOTIFY, barClass, L"", WS_CHILD | WS_CLIPSIBLINGS, 0,
                                  0, 1, 1, ::GetParent(bar.editor), nullptr, module, this);
            // Otherwise the original would draw over its cover.
            ::SetWindowLongPtrW(bar.editor, GWL_STYLE, ::GetWindowLongPtrW(bar.editor, GWL_STYLE) | WS_CLIPSIBLINGS);
        }
        active_ = true;
        for (const int view : {0, 1}) {
            ::SetWindowSubclass(host_.editor(view), editorProcedure, editorSubclass, reinterpret_cast<DWORD_PTR>(this));
        }
    }
    for (auto& bar : bars_) {
        if (marksChanged && bar.vertical) {
            collectMarks(bar);
        }
        place(bar);
        ::InvalidateRect(bar.window, nullptr, FALSE);
    }
}

void ScrollBars::stop() {
    if (!std::exchange(active_, false)) {
        return;
    }
    for (const int view : {0, 1}) {
        const HWND editor = host_.editor(view);
        ::RemoveWindowSubclass(editor, editorProcedure, editorSubclass);
        ::RedrawWindow(editor, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME);
    }
    for (auto& bar : bars_) {
        const HWND window = std::exchange(bar.window, nullptr);
        if (window != nullptr && ::IsWindow(window)) {
            ::DestroyWindow(window);
        }
    }
}

// ---- Following the originals ---------------------------------------------------------------------------------------

LRESULT CALLBACK ScrollBars::editorProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id,
                                             DWORD_PTR data) {
    if (message == WM_NCDESTROY) {
        ::RemoveWindowSubclass(window, editorProcedure, id);
        return ::DefSubclassProc(window, message, wParam, lParam);
    }
    const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
    switch (message) {
    case WM_PAINT: // whatever scrolls, the text is drawn anew
    case WM_NCPAINT:
    case WM_SIZE:
    case WM_WINDOWPOSCHANGED:
    case WM_SHOWWINDOW:
        reinterpret_cast<ScrollBars*>(data)->follow(window);
        break;
    default:
        break;
    }
    return result;
}

void ScrollBars::follow(HWND editor) {
    for (auto& bar : bars_) {
        if (bar.editor != editor || bar.window == nullptr) {
            continue;
        }
        place(bar);
        if (!sameScroll(scrollInfo(editor, bar.vertical), bar.shown)) {
            ::InvalidateRect(bar.window, nullptr, FALSE);
        }
        if (marks_ && bar.vertical) {
            ::SetTimer(bar.window, marksTimer, marksDelay, nullptr);
        }
    }
}

/// Puts the cover exactly over the original, or hides it when there is none.
void ScrollBars::place(Bar& bar) {
    SCROLLBARINFO info{};
    info.cbSize = sizeof(info);
    const bool shown = ::IsWindowVisible(bar.editor) != FALSE &&
                       ::GetScrollBarInfo(bar.editor, bar.vertical ? OBJID_VSCROLL : OBJID_HSCROLL, &info) != FALSE &&
                       (info.rgstate[0] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_OFFSCREEN)) == 0;
    if (!shown) {
        if (::IsWindowVisible(bar.window)) {
            ::ShowWindow(bar.window, SW_HIDE);
        }
        return;
    }
    const HWND parent = ::GetParent(bar.editor);
    if (::GetParent(bar.window) != parent) {
        ::SetParent(bar.window, parent); // the text area moves into another window with two views
    }
    RECT wanted = info.rcScrollBar;
    ::MapWindowPoints(nullptr, parent, reinterpret_cast<POINT*>(&wanted), 2);
    RECT present{};
    ::GetWindowRect(bar.window, &present);
    ::MapWindowPoints(nullptr, parent, reinterpret_cast<POINT*>(&present), 2);
    if (!::EqualRect(&wanted, &present) || !::IsWindowVisible(bar.window) ||
        ::GetWindow(bar.editor, GW_HWNDPREV) == nullptr) {
        ::SetWindowPos(bar.window, HWND_TOP, wanted.left, wanted.top, wanted.right - wanted.left,
                       wanted.bottom - wanted.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        ::InvalidateRect(bar.window, nullptr, FALSE);
    }
}

std::pair<float, float> ScrollBars::thumb(const Bar& bar) {
    RECT client{};
    ::GetClientRect(bar.window, &client);
    const auto track = static_cast<float>(bar.vertical ? client.bottom : client.right);
    const auto range = static_cast<float>(bar.shown.nMax - bar.shown.nMin + 1);
    const auto page = static_cast<float>(bar.shown.nPage);
    if (range <= page || range <= 0) {
        return {0.0f, 0.0f}; // everything is in view
    }
    const float smallest = 28.0f * static_cast<float>(::GetDpiForWindow(bar.window)) / 96.0f;
    const float length = std::clamp(track * page / range, std::min(smallest, track), track);
    const float part = static_cast<float>(bar.shown.nPos - bar.shown.nMin) / (range - page);
    return {(track - length) * std::clamp(part, 0.0f, 1.0f), length};
}

// ---- Drawing -------------------------------------------------------------------------------------------------------

void ScrollBars::paint(Bar& bar, HDC dc) {
    RECT client{};
    ::GetClientRect(bar.window, &client);
    if (client.right <= 0 || client.bottom <= 0) {
        return;
    }
    bar.shown = scrollInfo(bar.editor, bar.vertical);
    const float scale = static_cast<float>(::GetDpiForWindow(bar.window)) / 96.0f;
    const HDC target = buffer_.prepare(dc, client.right, client.bottom);
    if (target == nullptr || !canvas_.begin(target, client, scale)) {
        return;
    }
    const Color background = palette_[Slot::Background];
    const Color text = palette_[Slot::Foreground];
    const float width = static_cast<float>(client.right) / scale;
    const float height = static_cast<float>(client.bottom) / scale;
    canvas_.fill({0, 0, width, height}, background);
    for (const auto& mark : bar.marks) {
        const float y = canvas_.snap(mark.place * (height - 3));
        canvas_.fill(mark.right ? Rect{width - 6, y, 6, 3} : Rect{0, y, 4, 3}, mark.color);
    }
    if (const auto [start, length] = thumb(bar); length > 0) {
        const float thickness = bar.hot || bar.dragging ? 10.0f : 6.0f;
        const float across = (bar.vertical ? width : height) - thickness - 3.0f;
        const float from = start / scale + 2;
        const float along = length / scale - 4;
        const Rect area = bar.vertical ? Rect{across, from, thickness, along} : Rect{from, across, along, thickness};
        const float strength = bar.dragging ? 0.55f : bar.hot ? 0.42f : 0.27f;
        canvas_.fillRounded(area, thickness / 2, text, strength);
    }
    canvas_.end();
    ::BitBlt(dc, 0, 0, client.right, client.bottom, target, 0, 0, SRCCOPY);
}

/// Finds out where in the document something is marked.
void ScrollBars::collectMarks(Bar& bar) const {
    std::vector<Mark> found;
    if (marks_) {
        const HWND editor = bar.editor;
        const auto ask = [editor](UINT message, WPARAM wParam = 0, LPARAM lParam = 0) {
            return ::SendMessageW(editor, message, wParam, lParam);
        };
        const auto lines = ask(SCI_GETLINECOUNT);
        const auto rows =
            static_cast<float>(std::max<LRESULT>(1, ask(SCI_VISIBLEFROMDOCLINE, static_cast<WPARAM>(lines))));
        const auto add = [&](LRESULT line, Color color, bool right) {
            const auto row = static_cast<float>(ask(SCI_VISIBLEFROMDOCLINE, static_cast<WPARAM>(line)));
            const Mark mark{row / rows, color, right};
            if (found.empty() || !(found.back() == mark)) {
                found.push_back(mark);
            }
        };
        struct MarkerColor {
            int marker;
            Color color;
            bool right;
        };
        const MarkerColor markers[] = {{historySavedMarker, palette_[Slot::HistorySaved], false},
                                       {historyRevertedMarker, palette_[Slot::HistoryReverted], false},
                                       {historyRevertedModifiedMarker, palette_[Slot::HistoryRevertedModified], false},
                                       {historyModifiedMarker, palette_[Slot::HistoryModified], false},
                                       {bookmarkMarker, palette_[Slot::Accent], true}};
        for (const auto& marker : markers) {
            int count = 0;
            for (auto line = ask(SCI_MARKERNEXT, 0, 1LL << marker.marker); line >= 0 && count < mostMarks; ++count) {
                add(line, marker.color, marker.right);
                line = ask(SCI_MARKERNEXT, static_cast<WPARAM>(line + 1), 1LL << marker.marker);
            }
        }
        const auto length = ask(SCI_GETLENGTH);
        for (const auto& [indicator, slot] : indicators) {
            const auto number = static_cast<WPARAM>(indicator);
            LRESULT position = 0;
            for (int count = 0; position < length && count < mostMarks; ++count) {
                if (ask(SCI_INDICATORVALUEAT, number, position) != 0) {
                    add(ask(SCI_LINEFROMPOSITION, static_cast<WPARAM>(position)), palette_[slot], true);
                }
                const auto end = ask(SCI_INDICATOREND, number, position);
                if (end <= position) {
                    break;
                }
                position = end;
            }
        }
    }
    if (found != bar.marks) {
        bar.marks = std::move(found);
        ::InvalidateRect(bar.window, nullptr, FALSE);
    }
}

// ---- Mouse ---------------------------------------------------------------------------------------------------------

void ScrollBars::scrollTo(Bar& bar, int position) const {
    if (bar.vertical) {
        ::SendMessageW(bar.editor, SCI_SETFIRSTVISIBLELINE, static_cast<WPARAM>(std::max(0, position)), 0);
    } else {
        ::SendMessageW(bar.editor, SCI_SETXOFFSET, static_cast<WPARAM>(std::max(0, position)), 0);
    }
    ::UpdateWindow(bar.editor);
}

LRESULT CALLBACK ScrollBars::barProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        ::SetWindowLongPtrW(window, GWLP_USERDATA,
                            reinterpret_cast<LONG_PTR>(reinterpret_cast<const CREATESTRUCTW*>(lParam)->lpCreateParams));
        return ::DefWindowProcW(window, message, wParam, lParam);
    }
    if (auto* self = reinterpret_cast<ScrollBars*>(::GetWindowLongPtrW(window, GWLP_USERDATA)); self != nullptr) {
        for (auto& bar : self->bars_) {
            if (bar.window == window) {
                return self->onBarMessage(bar, message, wParam, lParam);
            }
        }
    }
    return ::DefWindowProcW(window, message, wParam, lParam);
}

LRESULT ScrollBars::onBarMessage(Bar& bar, UINT message, WPARAM wParam, LPARAM lParam) {
    const auto along = [&bar](LPARAM point) {
        return static_cast<float>(bar.vertical ? GET_Y_LPARAM(point) : GET_X_LPARAM(point));
    };
    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT area{};
        const HDC dc = ::BeginPaint(bar.window, &area);
        paint(bar, dc);
        ::EndPaint(bar.window, &area);
        return 0;
    }
    case WM_PRINTCLIENT:
        paint(bar, reinterpret_cast<HDC>(wParam));
        return 0;
    case WM_TIMER:
        ::KillTimer(bar.window, marksTimer);
        collectMarks(bar);
        return 0;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_MOUSEMOVE: {
        if (!std::exchange(bar.hot, true)) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, bar.window, 0};
            ::TrackMouseEvent(&track);
            ::InvalidateRect(bar.window, nullptr, FALSE);
        }
        if (bar.dragging) {
            RECT client{};
            ::GetClientRect(bar.window, &client);
            const auto track = static_cast<float>(bar.vertical ? client.bottom : client.right);
            const auto [start, length] = thumb(bar);
            const float part = std::clamp((along(lParam) - bar.grab) / std::max(1.0f, track - length), 0.0f, 1.0f);
            const auto range =
                static_cast<float>(bar.shown.nMax - bar.shown.nMin + 1 - static_cast<int>(bar.shown.nPage));
            scrollTo(bar, bar.shown.nMin + static_cast<int>(std::lround(part * range)));
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        bar.hot = false;
        ::InvalidateRect(bar.window, nullptr, FALSE);
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        const auto [start, length] = thumb(bar);
        if (length <= 0) {
            return 0;
        }
        const float at = along(lParam);
        // Beside the thumb, the text jumps to that place and the thumb can be dragged from there.
        bar.grab = at >= start && at < start + length ? at - start : length / 2;
        bar.dragging = true;
        ::SetCapture(bar.window);
        ::SendMessageW(bar.window, WM_MOUSEMOVE, wParam, lParam);
        ::InvalidateRect(bar.window, nullptr, FALSE);
        return 0;
    }
    case WM_LBUTTONUP:
        if (bar.dragging) {
            ::ReleaseCapture();
        }
        return 0;
    case WM_CAPTURECHANGED:
        bar.dragging = false;
        ::InvalidateRect(bar.window, nullptr, FALSE);
        return 0;
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
        return ::SendMessageW(bar.editor, message, wParam, lParam);
    default:
        break;
    }
    return ::DefWindowProcW(bar.window, message, wParam, lParam);
}

} // namespace nppthemes
