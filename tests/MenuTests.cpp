// Popup menus, opened for real and drawn by the plugin.

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <commctrl.h>

#include "Check.h"
#include "HiddenDesktop.h"
#include "core/BuiltInThemes.h"
#include "host/MenuPainter.h"

namespace nppthemes {
namespace {

using testing::onHiddenDesktop;

struct Entry {
    std::wstring text;
    enum class Kind : std::uint8_t { Plain, Submenu, Default, Separator } kind{Kind::Plain};
};

struct Menu {
    explicit Menu(const std::vector<Entry>& entries) {
        for (const auto& entry : entries) {
            const auto id = static_cast<UINT>(::GetMenuItemCount(handle) + 1);
            if (entry.kind == Entry::Kind::Submenu) {
                ::AppendMenuW(handle, MF_POPUP, reinterpret_cast<UINT_PTR>(::CreatePopupMenu()), entry.text.c_str());
            } else {
                ::AppendMenuW(handle, entry.kind == Entry::Kind::Separator ? MF_SEPARATOR : MF_STRING, id,
                              entry.text.c_str());
            }
            if (entry.kind == Entry::Kind::Default) {
                ::SetMenuDefaultItem(handle, id, FALSE);
            }
        }
    }
    ~Menu() {
        ::DestroyMenu(handle);
    }
    Menu(const Menu&) = delete;
    Menu& operator=(const Menu&) = delete;

    HMENU handle{::CreatePopupMenu()};
};

/// An entry as it was drawn.
struct Row {
    int width{};
    int height{};
    std::vector<std::uint32_t> pixels;

    friend bool operator==(const Row&, const Row&) = default;

    /// Whether it looks like another one in the given number of columns, counted from the left edge.
    [[nodiscard]] bool startsLike(const Row& other, int columns) const {
        return sameColumns(other, 0, 0, columns);
    }
    /// The same, counted from the right edge.
    [[nodiscard]] bool endsLike(const Row& other, int columns) const {
        return sameColumns(other, width - columns, other.width - columns, columns);
    }

  private:
    [[nodiscard]] bool sameColumns(const Row& other, int left, int otherLeft, int columns) const {
        if (height != other.height || left < 0 || otherLeft < 0 || left + columns > width ||
            otherLeft + columns > other.width) {
            return false;
        }
        for (int y = 0; y < height; ++y) {
            const auto line = pixels.begin() + y * width + left;
            const auto otherLine = other.pixels.begin() + y * other.width + otherLeft;
            if (!std::equal(line, line + columns, otherLine)) {
                return false;
            }
        }
        return true;
    }
};

/// A window that opens menus.
class MenuOwner {
  public:
    MenuOwner() : palette_(resolve(parseTheme(builtInThemes().front()))) {
        painter_.setPalette(&palette_);
        ::SetWindowSubclass(window_, procedure, 1, reinterpret_cast<DWORD_PTR>(this));
    }
    ~MenuOwner() {
        ::DestroyWindow(window_);
    }
    MenuOwner(const MenuOwner&) = delete;
    MenuOwner& operator=(const MenuOwner&) = delete;

    /// Opens a menu, looks at it and closes it.
    [[nodiscard]] std::vector<Row> rowsOf(HMENU menu) {
        const auto count = static_cast<std::size_t>(::GetMenuItemCount(menu));
        open(menu, TPM_NOANIMATION);
        CHECK(rows_.size() == count);
        rows_.resize(count);
        return rows_;
    }
    [[nodiscard]] std::vector<Row> rowsOf(const std::vector<Entry>& entries) {
        return rowsOf(Menu(entries).handle);
    }

    /// From now on, Windows draws the menus.
    void turnOff() {
        painter_.setPalette(nullptr);
    }

    struct Fade {
        bool seen{};
        int drawnBefore{}; // entries drawn when the menu appeared
        int drawn{};
    };
    /// Lets Windows fade a menu in. If it is `broken`, the entries are not drawn beforehand.
    [[nodiscard]] Fade fadeIn(const std::vector<Entry>& entries, bool broken) {
        fade_ = {};
        broken_ = broken;
        opening_ = this;
        const HWINEVENTHOOK hook =
            ::SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, ::GetModuleHandleW(nullptr), windowShown,
                              ::GetCurrentProcessId(), ::GetCurrentThreadId(), WINEVENT_INCONTEXT);
        open(Menu(entries).handle, 0);
        ::UnhookWinEvent(hook);
        broken_ = false;
        return fade_;
    }

  private:
    void open(HMENU menu, UINT flags) {
        menu_ = menu;
        rows_.clear();
        ::SetForegroundWindow(window_);
        ::SetTimer(window_, 1, 30, nullptr);
        ::TrackPopupMenuEx(menu_, flags, 100, 100, window_, nullptr);
    }

    static void CALLBACK windowShown(HWINEVENTHOOK, DWORD, HWND window, LONG object, LONG, DWORD, DWORD) {
        if (object != OBJID_WINDOW || window != ::FindWindowW(L"#32768", nullptr)) {
            return;
        }
        auto& fade = opening_->fade_;
        fade.seen = (::GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_LAYERED) != 0;
        fade.drawnBefore = fade.drawn;
        opening_->broken_ = false;
        opening_->painter_.styleMenuWindow(window);
    }

    static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR,
                                      DWORD_PTR data) {
        auto& self = *reinterpret_cast<MenuOwner*>(data);
        if (message == WM_TIMER) {
            ::KillTimer(window, wParam);
            const int drawn = self.fade_.drawn;
            self.look();
            self.fade_.drawn = drawn;
            ::EndMenu();
            return 0;
        }
        if (message == WM_DRAWITEM) {
            if (self.broken_) {
                return TRUE;
            }
            ++self.fade_.drawn;
        }
        if (const auto handled = self.painter_.handle(window, message, wParam, lParam)) {
            return *handled;
        }
        return ::DefSubclassProc(window, message, wParam, lParam);
    }

    void look() {
        const HWND shown = ::FindWindowW(L"#32768", nullptr);
        RECT whole{};
        if (::GetWindowRect(shown, &whole) == FALSE) {
            return;
        }
        BackBuffer picture;
        const HDC screen = ::GetDC(nullptr);
        ::PrintWindow(shown, picture.prepare(screen, whole.right - whole.left, whole.bottom - whole.top), 0);
        ::ReleaseDC(nullptr, screen);
        ::GdiFlush();
        for (int i = 0; i < ::GetMenuItemCount(menu_); ++i) {
            RECT area{};
            ::GetMenuItemRect(nullptr, menu_, static_cast<UINT>(i), &area);
            ::OffsetRect(&area, -whole.left, -whole.top);
            Row row{area.right - area.left, area.bottom - area.top, {}};
            for (int y = area.top; y < area.bottom; ++y) {
                const auto* line = picture.pixels() + y * picture.width() + area.left;
                std::transform(line, line + row.width, std::back_inserter(row.pixels),
                               [](std::uint32_t pixel) { return pixel & 0xFFFFFF; });
            }
            rows_.push_back(std::move(row));
        }
    }

    Palette palette_;
    MenuPainter painter_;
    HWND window_{::CreateWindowExW(0, L"STATIC", L"Owner", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 800, 600, nullptr,
                                   nullptr, ::GetModuleHandleW(nullptr), nullptr)};
    HMENU menu_{};
    std::vector<Row> rows_;
    Fade fade_;
    bool broken_{};
    static inline MenuOwner* opening_{};
};

/// Whether menus fade in here. GitHub's machines are set up that way first.
[[nodiscard]] bool menusFade() {
    const bool mayChange = ::GetEnvironmentVariableW(L"GITHUB_ACTIONS", nullptr, 0) != 0;
    for (const auto& [get, set] :
         {std::pair{SPI_GETUIEFFECTS, SPI_SETUIEFFECTS}, std::pair{SPI_GETMENUANIMATION, SPI_SETMENUANIMATION},
          std::pair{SPI_GETMENUFADE, SPI_SETMENUFADE}}) {
        if (mayChange) {
            ::SystemParametersInfoW(set, 0, reinterpret_cast<void*>(TRUE), 0);
        }
        BOOL on = FALSE;
        ::SystemParametersInfoW(get, 0, &on, 0);
        if (on == FALSE) {
            return false;
        }
    }
    return true;
}

const std::wstring longer = L"An entry with much more text than any other in this menu";

TEST(a_menu_shows_a_doubled_ampersand_once) {
    CHECK(withoutAccessKey(L"&File") == L"File");
    CHECK(withoutAccessKey(L"Find && &replace") == L"Find & replace");
    CHECK(withoutAccessKey(L"Alone at the end &") == L"Alone at the end &");
    CHECK(withoutAccessKey(L"").empty());
}

TEST(the_longest_entry_of_a_menu_is_not_cut_off) {
    onHiddenDesktop([] {
        MenuOwner owner;
        for (const wchar_t* label : {L"Open Plugins Folder\u2026", L"Convert to UTF-16 BE BOM",
                                     L"Edit Popup ContextMenu", L"&Themes and layout", L"Word wrap", L"Go"}) {
            for (const auto kind : {Entry::Kind::Plain, Entry::Kind::Default}) {
                // Beside a longer entry, the same one has room to spare.
                const Row alone = owner.rowsOf({{label, kind}}).front();
                const Row roomy = owner.rowsOf({{label, kind}, {longer}}).front();
                CHECK(alone.width < roomy.width);
                CHECK(alone.startsLike(roomy, alone.width));
            }
        }
    });
}

TEST(shortcuts_and_submenus_have_their_own_room_in_a_menu) {
    onHiddenDesktop([] {
        MenuOwner owner;
        for (const std::wstring label : {L"Save &As\u2026", L"Reopen", L"Trim Trailing Space and Save"}) {
            const Row plain = owner.rowsOf({{label}}).front();
            for (const Entry& entry : {Entry{label + L"\tCtrl+Alt+S"}, Entry{label, Entry::Kind::Submenu}}) {
                const Row alone = owner.rowsOf({entry}).front();
                const Row roomy = owner.rowsOf({entry, {longer + L"\tCtrl+Alt+Shift+F12"}}).front();
                CHECK(alone.width > plain.width && alone.width < roomy.width);
                CHECK(alone.startsLike(plain, plain.width));
                CHECK(alone.endsLike(roomy, alone.width - plain.width));
            }
        }
    });
}

TEST(windows_draws_its_menus_as_before_once_the_painter_is_off) {
    onHiddenDesktop([] {
        const std::vector<Entry> entries{{L"&Undo\tCtrl+Z"},
                                         {L"", Entry::Kind::Separator},
                                         {L"Open Plugins Folder\u2026"},
                                         {L"&Themes and layout", Entry::Kind::Default},
                                         {L"Convert Case to", Entry::Kind::Submenu}};
        MenuOwner owner;
        const Menu used(entries);
        const auto themed = owner.rowsOf(used.handle);
        owner.turnOff();
        const auto expected = owner.rowsOf(entries);
        CHECK(themed != expected);
        CHECK(owner.rowsOf(used.handle) == expected);
        CHECK(owner.rowsOf(used.handle) == expected);
    });
}

TEST(a_long_entry_of_a_menu_keeps_all_of_its_text) {
    onHiddenDesktop([] {
        const std::wstring path = L"C:\\" + std::wstring(900, L'x') + L".txt";
        MenuOwner owner;
        const Menu menu({{path}});
        CHECK(owner.rowsOf(menu.handle).size() == 1);
        std::wstring text(2000, L'\0');
        text.resize(static_cast<std::size_t>(
            ::GetMenuStringW(menu.handle, 0, text.data(), static_cast<int>(text.size()), MF_BYPOSITION)));
        CHECK(text == path);
    });
}

TEST(a_menu_is_drawn_even_if_windows_cannot_fade_it_in) {
    onHiddenDesktop([] {
        if (!menusFade()) {
            return;
        }
        MenuOwner owner;
        const std::vector<Entry> entries{{L"New"}, {L"Open\u2026\tCtrl+O"}, {L"Reopen", Entry::Kind::Submenu}};
        for (const bool broken : {false, true}) {
            MenuOwner::Fade fade;
            // Only one menu of all programs fades at a time.
            for (int attempt = 0; attempt < 20 && !fade.seen; ++attempt) {
                fade = owner.fadeIn(entries, broken);
            }
            CHECK(fade.seen);
            CHECK(!broken || fade.drawnBefore == 0);
            CHECK(fade.drawn == 3); // and not a second time when all is well
        }
    });
}

} // namespace
} // namespace nppthemes
