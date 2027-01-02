// The theme window with everything Windows adds to it: messages, the edit control, the keyboard focus.

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <ole2.h>
#include <oleacc.h>
#include <uiautomation.h>
#include <wrl/client.h>

#include "Check.h"
#include "HiddenDesktop.h"
#include "StandIn.h"
#include "core/BuiltInThemes.h"
#include "ui/Accessibility.h"
#include "ui/ThemeWindow.h"

namespace nppthemes {
namespace {

using Microsoft::WRL::ComPtr;
using testing::onHiddenDesktop;
using Clock = std::chrono::steady_clock;

struct OpenWindow {
    testing::TemporaryFolder folder;
    testing::StandIn editor;
    Controller controller{editor, folder.path(), builtInThemes()};
    HWND owner{::CreateWindowExW(0, L"STATIC", L"Owner", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 1200, 900, nullptr,
                                 nullptr, ::GetModuleHandleW(nullptr), nullptr)};
    ThemeWindow window{::GetModuleHandleW(nullptr), controller};

    explicit OpenWindow(Page page) {
        controller.use("nord");
        window.pages().show(page);
        window.show(owner);
        settle();
    }
    ~OpenWindow() {
        ::DestroyWindow(owner);
    }
    OpenWindow(const OpenWindow&) = delete;
    OpenWindow& operator=(const OpenWindow&) = delete;

    /// Lets the window work until nothing moves any more.
    void settle(std::chrono::milliseconds longest = std::chrono::seconds(5)) const {
        const auto limit = Clock::now() + longest;
        for (auto lastMessage = Clock::now(); Clock::now() < limit;) {
            MSG message{};
            if (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != FALSE) {
                // As Notepad++ does it.
                if (!::IsDialogMessageW(window.handle(), &message)) {
                    ::TranslateMessage(&message);
                    ::DispatchMessageW(&message);
                }
                lastMessage = Clock::now();
            } else if (Clock::now() - lastMessage > std::chrono::milliseconds(80)) {
                return; // the next frame would have been due long ago
            } else {
                ::MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
            }
        }
    }
    void press(WPARAM key, int repeats = 0) const {
        ::PostMessageW(::GetFocus(), WM_KEYDOWN, key, 1);
        settle();
        for (int i = 0; i < repeats; ++i) {
            ::PostMessageW(::GetFocus(), WM_KEYDOWN, key, 1 | 1 << 30);
            settle();
        }
        ::PostMessageW(::GetFocus(), WM_KEYUP, key, static_cast<LPARAM>(0xC0000001));
        settle();
    }
    void type(const std::string& letters) const {
        for (const char letter : letters) {
            press(static_cast<WPARAM>(::toupper(letter)));
        }
    }
    [[nodiscard]] float scale() const {
        return static_cast<float>(::GetDpiForWindow(window.handle())) / 96.0f;
    }
    void mouse(UINT message, Point at) const {
        ::SendMessageW(window.handle(), message, 0,
                       MAKELPARAM(static_cast<int>(at.x * scale()), static_cast<int>(at.y * scale())));
        settle(std::chrono::milliseconds(message == WM_LBUTTONUP ? 5000 : 300)); // while pressed, it never rests
    }
    void click(Point at) const {
        mouse(WM_LBUTTONDOWN, at);
        const HWND taken = ::GetCapture();
        if (taken != nullptr && taken != window.handle()) {
            ::SendMessageW(taken, WM_LBUTTONUP, 0, 0);
            settle();
        } else {
            mouse(WM_LBUTTONUP, at);
        }
    }
    void scroll(float distance) const {
        POINT at{static_cast<LONG>(600 * scale()), static_cast<LONG>(300 * scale())};
        ::ClientToScreen(window.handle(), &at);
        const int turn = static_cast<int>(distance / 96 * WHEEL_DELTA);
        ::SendMessageW(window.handle(), WM_MOUSEWHEEL, MAKEWPARAM(0, turn), MAKELPARAM(at.x, at.y));
        settle();
    }
    [[nodiscard]] float height() const {
        RECT client{};
        ::GetClientRect(window.handle(), &client);
        return static_cast<float>(client.bottom) / scale();
    }

    [[nodiscard]] const WidgetInfo* find(WidgetId id) {
        const auto& all = window.ui().widgets();
        const auto found = std::find_if(all.begin(), all.end(), [id](const auto& widget) { return widget.id == id; });
        return found == all.end() ? nullptr : &*found;
    }
    [[nodiscard]] WidgetId id(std::wstring_view name) {
        const auto& all = window.ui().widgets();
        const auto found = std::find_if(all.begin(), all.end(), [name](const auto& widget) {
            return widget.name == name && widget.role != WidgetRole::Heading;
        });
        CHECK(found != all.end());
        return found == all.end() ? 0 : found->id;
    }
    void focus(WidgetId id) {
        window.perform({.id = id, .onlyFocus = true});
        settle();
    }
    [[nodiscard]] static std::wstring textIn(HWND control) {
        wchar_t text[100]{};
        ::GetWindowTextW(control, text, 100);
        return text;
    }
    [[nodiscard]] bool layoutSaved(const std::string& name) const {
        const auto& layouts = controller.settings().layouts;
        return std::any_of(layouts.begin(), layouts.end(), [&name](const auto& layout) { return layout.name == name; });
    }
};

TEST(a_slider_can_be_dragged_past_the_edge_of_the_window) {
    onHiddenDesktop([] {
        OpenWindow stage(Page::Window);
        const auto opacity = [&stage] { return stage.controller.settings().frame.opacity; };
        stage.focus(stage.id(L"Opacity"));
        const Rect row = stage.find(stage.id(L"Opacity"))->area;
        const float y = row.center().y;
        const Rect control = row.inset(16, 0).rightPart(236); // the track and its value
        stage.mouse(WM_LBUTTONDOWN, {control.x + 85, y});
        const int dragged = opacity();
        CHECK(dragged > 60 && dragged < 80);
        stage.mouse(WM_MOUSELEAVE, {});
        CHECK(opacity() == dragged);
        stage.mouse(WM_MOUSEMOVE, {1500, y});
        CHECK(opacity() == 100);
        stage.mouse(WM_LBUTTONUP, {1500, y});
        CHECK(opacity() == 100);
    });
}

TEST(a_key_that_is_held_down_presses_once) {
    onHiddenDesktop([] {
        OpenWindow stage(Page::Toolbar);
        const auto* toolbar = findNativeOption("toolbar.visible");
        stage.focus(stage.id(L"Toolbar"));
        stage.press(VK_SPACE, 3);
        CHECK(stage.editor.option(*toolbar) == 0);
        stage.press(VK_RETURN, 2);
        CHECK(stage.editor.option(*toolbar) == 1);
    });
}

TEST(a_held_enter_opens_a_name_field_without_accepting_the_name) {
    onHiddenDesktop([] {
        OpenWindow stage(Page::Themes);
        stage.focus(stage.id(L"Save as\u2026"));
        stage.press(VK_RETURN, 3);
        CHECK(stage.controller.settings().theme == "nord");
        CHECK(stage.window.ui().textEdit());
        // Escape leaves the field. Holding it does not close the window as well.
        stage.press(VK_ESCAPE, 3);
        CHECK(!stage.window.ui().textEdit() && stage.window.visible());
        stage.press(VK_ESCAPE);
        CHECK(!stage.window.visible());
        CHECK(stage.controller.settings().theme == "nord");
    });
}

TEST(a_held_space_does_not_overwrite_the_field_it_opened) {
    onHiddenDesktop([] {
        OpenWindow stage(Page::Themes);
        stage.focus(stage.id(L"Save as\u2026"));
        stage.press(VK_SPACE, 3);
        CHECK(OpenWindow::textIn(::GetFocus()) == L"Nord (mine)");
        stage.press(VK_SPACE, 2);
        CHECK(OpenWindow::textIn(::GetFocus()) == L"   "); // now it is typing like any other
    });
}

TEST(half_typed_text_survives_scrolling_and_closing) {
    onHiddenDesktop([] {
        OpenWindow stage(Page::Window);
        const WidgetId field = stage.window.ui().id("layout.save");
        stage.focus(field);
        stage.type("abc");
        const HWND edit = ::GetFocus();
        CHECK(OpenWindow::textIn(edit) == L"abc");
        stage.scroll(-2000);
        CHECK(stage.find(field)->area.bottom() < 0);
        CHECK(::GetFocus() == edit && OpenWindow::textIn(edit) == L"abc");
        CHECK(!stage.layoutSaved("abc"));
        // Typing goes on where it stopped, and brings the field back.
        stage.type("d");
        CHECK(OpenWindow::textIn(::GetFocus()) == L"abcd");
        CHECK(stage.find(field)->area.y > 0);
        ::SendMessageW(stage.window.handle(), WM_CLOSE, 0, 0);
        CHECK(!stage.window.visible() && stage.layoutSaved("abcd"));
        CHECK(::GetActiveWindow() == stage.owner);
    });
}

TEST(what_is_not_accepted_gets_an_answer) {
    onHiddenDesktop([] {
        using testing::sounds;
        OpenWindow stage(Page::Toolbar);
        const auto type = [&stage](WidgetId field, const wchar_t* text) {
            stage.focus(field);
            stage.type("1");
            ::SetWindowTextW(::GetFocus(), text);
            stage.press(VK_RETURN);
        };
        // A key that a text field does not know. Those that it knows make no sound.
        stage.focus(stage.window.ui().id("search"));
        stage.type("tab");
        for (const WPARAM key : {VK_RETURN, VK_TAB, VK_ESCAPE, 1}) {
            ::SendMessageW(::GetFocus(), WM_CHAR, key, 1);
        }
        CHECK(sounds == 0);
        ::SendMessageW(::GetFocus(), WM_CHAR, 'N' - 'A' + 1, 1);
        CHECK(std::exchange(sounds, 0) == 1 && OpenWindow::textIn(::GetFocus()) == L"tab");
        stage.press(VK_ESCAPE);

        // Text where only numbers make sense.
        stage.window.pages().search({});
        stage.settle();
        const auto* length = findNativeOption("tabs.labelLength");
        type(stage.window.ui().id("tabs.labelLength"), L"12");
        CHECK(stage.editor.optionText(*length) == L"12" && sounds == 0);
        type(stage.window.ui().id("tabs.labelLength"), L"twelve");
        CHECK(stage.editor.optionText(*length) == L"12" && std::exchange(sounds, 0) == 1);

        // Something that is no color, and no name at all.
        stage.controller.duplicate("nord");
        stage.window.pages().show(Page::Colors);
        stage.settle();
        const Theme before = *stage.controller.active();
        stage.window.perform({.id = stage.window.ui().id("color.accent")});
        stage.settle();
        type(stage.window.ui().id("colorPickerValue"), L"blue");
        CHECK(std::exchange(sounds, 0) == 1);
        stage.press(VK_ESCAPE); // closes the color picker
        type(stage.window.ui().id("colors.name"), L"");
        CHECK(std::exchange(sounds, 0) == 1 && serializeTheme(*stage.controller.active()) == serializeTheme(before));
    });
}

TEST(a_click_beside_the_text_of_a_field_goes_on_typing) {
    onHiddenDesktop([] {
        OpenWindow stage(Page::Window);
        const WidgetId field = stage.window.ui().id("layout.save");
        stage.focus(field);
        stage.type("abc");
        const HWND edit = ::GetFocus();
        const Rect area = stage.find(field)->area;
        stage.click({area.x + 3, area.y + 3}); // the field is larger than the control in it
        CHECK(::GetFocus() == edit && OpenWindow::textIn(edit) == L"abc");
        CHECK(!stage.layoutSaved("abc"));
        stage.type("x");
        CHECK(OpenWindow::textIn(edit) == L"xabc");
        ::SendMessageW(stage.window.handle(), WM_SETCURSOR, reinterpret_cast<WPARAM>(stage.window.handle()),
                       MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
        CHECK(::GetCursor() == ::LoadCursorW(nullptr, IDC_IBEAM));
        stage.click({area.x - 100, area.center().y});
        CHECK(!stage.window.ui().textEdit() && stage.layoutSaved("xabc"));
    });
}

TEST(the_search_can_be_cleared_with_a_click) {
    onHiddenDesktop([] {
        OpenWindow stage(Page::Window);
        const WidgetId field = stage.window.ui().id("search");
        stage.focus(field);
        stage.type("opacity");
        stage.press(VK_RETURN);
        CHECK(!stage.window.ui().textEdit() && stage.find(field)->value == L"opacity");
        const Rect clear = stage.find(stage.id(L"Clear the search"))->area;
        stage.click(clear.center());
        CHECK(stage.find(field)->value.empty() && !stage.window.ui().textEdit());
        // The next search can be typed right away, and cleared while typing.
        stage.type("tab");
        CHECK(OpenWindow::textIn(::GetFocus()) == L"tab" && stage.find(field)->value == L"tab");
        stage.click(clear.center());
        CHECK(stage.find(field)->value.empty() && !stage.window.ui().textEdit());
    });
}

TEST(a_click_on_save_takes_the_typed_name) {
    onHiddenDesktop([] {
        OpenWindow stage(Page::Themes);
        const auto typeName = [&stage] {
            stage.window.perform({.id = stage.id(L"Save as\u2026")});
            stage.settle();
            stage.type("mine");
            CHECK(OpenWindow::textIn(::GetFocus()) == L"mine");
        };
        typeName();
        stage.click(stage.find(stage.id(L"Cancel"))->area.center());
        CHECK(!stage.window.ui().textEdit() && stage.controller.settings().theme == "nord");
        typeName();
        stage.click(stage.find(stage.id(L"Save"))->area.center());
        CHECK(!stage.window.ui().textEdit() && stage.controller.settings().theme == "own-mine");
    });
}

TEST(a_field_does_not_cover_what_lies_beside_the_page) {
    onHiddenDesktop([] {
        OpenWindow stage(Page::Editor);
        const WidgetId field = stage.window.ui().id("marks.edgeColumns");
        stage.editor.needsRestart = true; // shows a bar below the page
        stage.focus(field);
        stage.type("80");
        const HWND edit = ::GetFocus();
        const auto place = [&] { return stage.find(field)->area; };
        const auto cut = [&] { // where the visible part of the control ends
            RECT part{};
            RECT whole{};
            const bool uncut = ::GetWindowRgnBox(edit, &part) == ERROR;
            ::GetWindowRect(edit, &whole);
            ::MapWindowPoints(nullptr, stage.window.handle(), reinterpret_cast<POINT*>(&whole), 2);
            return static_cast<float>(uncut ? whole.bottom : whole.top + part.bottom) / stage.scale();
        };
        const float edge = stage.height() - 40;
        CHECK(place().bottom() < edge && cut() > place().center().y + 5);
        stage.scroll(edge - place().center().y);
        CHECK(std::fabs(place().center().y - edge) <= 2);
        CHECK(std::fabs(cut() - edge) <= 1);
        stage.scroll(100);
        RECT part{};
        CHECK(::GetWindowRgnBox(edit, &part) == NULLREGION);
        CHECK(::GetFocus() == edit);
        stage.type("0");
        CHECK(OpenWindow::textIn(edit) == L"800");
        CHECK(place().bottom() < edge && cut() > place().center().y + 5);
    });
}

TEST(a_typed_color_counts_when_a_click_closes_the_picker) {
    onHiddenDesktop([] {
        OpenWindow stage(Page::Colors);
        stage.window.perform({.id = stage.id(L"Accent")});
        stage.settle();
        CHECK(stage.window.ui().popupOpen());
        const Rect entry = stage.find(stage.id(L"Color value"))->area;
        stage.click(entry.center());
        stage.type("12ab34");
        CHECK(OpenWindow::textIn(::GetFocus()) == L"12ab34");
        stage.click({entry.x, entry.bottom() + 200 < stage.height() ? entry.bottom() + 200 : 4});
        CHECK(!stage.window.ui().popupOpen());
        CHECK(stage.controller.palette()[Slot::Accent] == rgb(0x12ab34));
    });
}

TEST(the_window_comes_and_goes_with_its_owner) {
    onHiddenDesktop([] {
        OpenWindow stage(Page::Window);
        stage.focus(stage.window.ui().id("layout.save"));
        stage.type("abc");
        stage.window.followOwner(false);
        stage.settle();
        CHECK(!stage.window.visible() && stage.layoutSaved("abc"));
        stage.window.followOwner(true);
        stage.settle();
        CHECK(stage.window.visible());
        stage.window.hide();
        stage.window.followOwner(false);
        stage.window.followOwner(true);
        CHECK(!stage.window.visible()); // it was closed before
    });
}

/// What a screen reader is told.
struct Reader {
    std::vector<Ui::Action> actions;
    OpenWindow& stage;
    Accessibility accessibility{stage.window.handle(), [this](const Ui::Action& action) { actions.push_back(action); }};

    explicit Reader(OpenWindow& open) : stage(open) {
        update();
    }
    void update() {
        accessibility.update(stage.window.ui().widgets(), stage.window.ui().focused(), stage.scale());
    }
    [[nodiscard]] static VARIANT property(IUnknown* element, PROPERTYID wanted) {
        ComPtr<IRawElementProviderSimple> provider;
        VARIANT value{};
        CHECK(element != nullptr && SUCCEEDED(element->QueryInterface(IID_PPV_ARGS(&provider))) &&
              SUCCEEDED(provider->GetPropertyValue(wanted, &value)));
        return value;
    }
    [[nodiscard]] static bool is(IUnknown* element, PROPERTYID wanted) {
        const VARIANT value = property(element, wanted);
        CHECK(value.vt == VT_BOOL);
        return value.boolVal != VARIANT_FALSE;
    }
    [[nodiscard]] static std::wstring name(IUnknown* element) {
        VARIANT value = property(element, UIA_NamePropertyId);
        const std::wstring text = value.vt == VT_BSTR ? value.bstrVal : L"";
        ::VariantClear(&value);
        return text;
    }
    [[nodiscard]] ComPtr<IRawElementProviderFragment> element(std::wstring_view wanted) const {
        ComPtr<IRawElementProviderFragment> root;
        ComPtr<IRawElementProviderFragment> next;
        CHECK(SUCCEEDED(accessibility.root().As(&root)));
        root->Navigate(NavigateDirection_FirstChild, &next);
        while (next != nullptr && name(next.Get()) != wanted) {
            const ComPtr<IRawElementProviderFragment> last = next;
            last->Navigate(NavigateDirection_NextSibling, next.ReleaseAndGetAddressOf());
        }
        CHECK(next != nullptr);
        return next;
    }
    [[nodiscard]] std::wstring nameAt(Point at) const {
        POINT origin{};
        ::ClientToScreen(stage.window.handle(), &origin);
        ComPtr<IRawElementProviderFragmentRoot> root;
        ComPtr<IRawElementProviderFragment> found;
        CHECK(SUCCEEDED(accessibility.root().As(&root)));
        root->ElementProviderFromPoint(origin.x + at.x * stage.scale(), origin.y + at.y * stage.scale(), &found);
        return found != nullptr ? name(found.Get()) : L"";
    }
};

TEST(screen_readers_find_nothing_that_is_out_of_view) {
    onHiddenDesktop([] {
        OpenWindow stage(Page::Window);
        stage.editor.needsRestart = true; // shows a bar below the page
        stage.window.refresh();
        stage.settle();
        // A row lies half behind the bar, wherever the size of the screen puts the bar.
        const float edge = stage.height() - 40;
        const auto& all = stage.window.ui().widgets();
        const auto below = std::find_if(all.begin(), all.end(), [edge](const auto& widget) {
            return widget.role == WidgetRole::Toggle && widget.area.y > edge;
        });
        if (below == all.end()) {
            throw std::runtime_error("no row below the page");
        }
        const WidgetInfo row = *below;
        stage.scroll(edge + 5 - row.area.center().y);
        Reader reader(stage);
        CHECK(reader.nameAt({row.area.x + 100, edge - 5}) == row.name);
        CHECK(reader.nameAt({row.area.x + 100, edge + 10}).empty());
        const auto font = reader.element(L"Font in dialogs");
        CHECK(Reader::is(font.Get(), UIA_IsOffscreenPropertyId));
        stage.focus(stage.id(L"Font in dialogs"));
        reader.update();
        CHECK(!Reader::is(font.Get(), UIA_IsOffscreenPropertyId));
        CHECK(reader.nameAt(stage.find(stage.id(L"Font in dialogs"))->area.center()) == L"Font in dialogs");
    });
}

TEST(screen_readers_know_what_a_field_is_for_and_can_fill_it_in) {
    onHiddenDesktop([] {
        OpenWindow stage(Page::Window);
        const WidgetId field = stage.window.ui().id("layout.save");
        stage.focus(field);
        stage.type("abc");
        // While typing, the focus is in a control of Windows.
        ComPtr<IAccessible> control;
        BSTR text = nullptr;
        VARIANT self{};
        self.vt = VT_I4;
        CHECK(SUCCEEDED(::AccessibleObjectFromWindow(::GetFocus(), static_cast<DWORD>(OBJID_CLIENT),
                                                     IID_PPV_ARGS(&control))) &&
              SUCCEEDED(control->get_accName(self, &text)) && text != nullptr);
        CHECK(text != nullptr && std::wstring(text) == L"Save the present layout");
        ::SysFreeString(text);

        Reader reader(stage);
        ComPtr<IValueProvider> value;
        CHECK(SUCCEEDED(reader.element(L"Save the present layout").As(&value)));
        BOOL readOnly = TRUE;
        CHECK(value->get_IsReadOnly(&readOnly) == S_OK && readOnly == FALSE);
        CHECK(value->SetValue(L"mine") == S_OK);
        CHECK(reader.actions.size() == 1 && reader.actions[0].text == L"mine");
        stage.window.perform(reader.actions.front());
        stage.settle();
        CHECK(stage.layoutSaved("mine") && !stage.layoutSaved("abc"));

        // A choice alone would not say what it is about.
        VARIANT help = Reader::property(reader.element(L"Merged with the menu").Get(), UIA_HelpTextPropertyId);
        CHECK(help.vt == VT_BSTR && std::wstring(help.bstrVal).starts_with(L"Title bar"));
        ::VariantClear(&help);
    });
}

TEST(screen_readers_wait_while_a_dialog_is_open) {
    onHiddenDesktop([] {
        OpenWindow stage(Page::Window);
        Reader reader(stage);
        const auto opacity = reader.element(L"Opacity");
        ComPtr<IRangeValueProvider> range;
        CHECK(SUCCEEDED(opacity.As(&range)));
        ComPtr<IRawElementProviderFragment> themes = reader.element(L"Themes");
        ComPtr<IInvokeProvider> invoke;
        CHECK(SUCCEEDED(themes.As(&invoke)));

        ::EnableWindow(stage.window.handle(), FALSE);
        CHECK(!Reader::is(opacity.Get(), UIA_IsEnabledPropertyId));
        CHECK(opacity->SetFocus() == static_cast<HRESULT>(UIA_E_ELEMENTNOTENABLED));
        CHECK(range->SetValue(50) == static_cast<HRESULT>(UIA_E_ELEMENTNOTENABLED));
        CHECK(invoke->Invoke() == static_cast<HRESULT>(UIA_E_ELEMENTNOTENABLED));
        CHECK(reader.actions.empty());

        ::EnableWindow(stage.window.handle(), TRUE);
        CHECK(Reader::is(opacity.Get(), UIA_IsEnabledPropertyId));
        CHECK(opacity->SetFocus() == S_OK && range->SetValue(50) == S_OK && invoke->Invoke() == S_OK);
        CHECK(reader.actions.size() == 3 && reader.actions[0].onlyFocus && reader.actions[1].number == 50.0f);
        // One small step has to be enough to change the value.
        double step = 0;
        CHECK(range->get_SmallChange(&step) == S_OK && step == 5);
    });
}

TEST(a_screen_reader_that_leaves_a_field_keeps_its_text) {
    onHiddenDesktop([] {
        OpenWindow stage(Page::Window);
        stage.focus(stage.window.ui().id("layout.save"));
        stage.type("abc");
        stage.window.perform({.id = stage.id(L"Themes")});
        stage.settle();
        CHECK(stage.window.pages().page() == Page::Themes);
        CHECK(stage.layoutSaved("abc"));
    });
}

} // namespace
} // namespace nppthemes
