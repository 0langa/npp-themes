// A second plugin for tests in a real Notepad++. It runs inside the process, follows a script and writes down what it
// sees. The environment variable NPPTHEMES_TEST names the script; without it the plugin does nothing. Sounds of Windows
// are written down too instead of being heard.
//
//   place <x> <y> <width> <height>   moves the main window without activating it
//   wait <milliseconds>
//   run <text>                       chooses the command of NppThemes whose name contains the text
//   commands <menu>                  writes the entries of a submenu in the plugin's menu to the log
//   command <id>                     chooses a command of Notepad++
//   open <file>                      opens a file
//   editor <message> <number> <number>   sends a message to the text area in use and writes the answer to the log
//   insert <text>                    writes at the caret
//   keymenu <letter>                 opens a menu as Alt and the letter do
//   textmenu                         opens the menu of the text area as a right click does
//   endmenu                          closes the menu. Where a test may not open menus (MenuFade.h), all steps from
//                                    the opening to this one are left out.
//   syscommand <number>              for example 61488 to maximize
//   post <main|themes> <message> <first> <second>   posts a message to one of the two windows
//   windows                          writes to the log which of the two are on the screen
//   focus                            writes the class of the window with the keyboard focus to the log
//   press <name>                     presses a button, card, option or page of the theme window by its name, the way
//                                    a screen reader does
//   chosen                           writes the names of all cards, options and pages in use to the log
//   picture <main|menu|themes|dialog> <file>   lets the window draw itself into a file
//   screen <main|menu|themes|dialog> <file>    copies what is on the screen
//   menubar                          writes the names in the menu bar to the log
//   texts                            counts the entries of the open menu, and those that show no text
//   state                            writes colors, modes and window measures to the log
//   look                             writes what is chosen in the dialogs of Notepad++ to the log
//   strip                            writes what a screen reader finds in the merged title bar to the log, going to
//                                    each entry on the way
//   striprun <name>                  presses one of these
//   click <name>                     clicks a widget of the theme window with the mouse
//   type <text>                      types into whatever has the focus, letters and digits only
//   chord <letter>                   presses Ctrl and a letter
//   key <number>                     presses the key with this virtual-key code
//   documents                        writes the number of open documents to the log
//   choose <number>                  selects a radio button of Notepad++'s Preferences, as the user would
//   resources                        writes the number of Windows objects and the memory in use to the log
//   contrast <on|off>                turns the high contrast of Windows on or off, on GitHub's machines only
//   options                          changes every option there and back and logs what did not work
//   close <menu|themes|dialog>       closes a window
//   exit                             closes Notepad++
//   crash                            ends Notepad++ on the spot, before it can save its settings

#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <windows.h>

#include <dbghelp.h>
#include <ole2.h>
#include <psapi.h>
#include <uiautomation.h>

#include "MenuFade.h"
#include "PluginInterface.h"
#include "Png.h"
#include "Scintilla.h"
#include "Silence.h"
#include "core/Controls.h"
#include "core/Files.h"
#include "core/Name.h"
#include "host/Host.h"
#include "host/HostDialogs.h"
#include "host/MenuPainter.h"
#include "host/NativeOptions.h"
#include "ui/Canvas.h"

namespace {

using namespace nppthemes;

Host host;
std::array<FuncItem, 1> commands{};
std::vector<std::string> script;
std::size_t position = 0;
std::ofstream logFile;
std::filesystem::path folder;
double pauseUntil = 0;
bool stepping = false;
void* exceptionHandler = nullptr;
std::optional<testing::Silence> silence;
std::atomic<bool> pressing = false;

[[nodiscard]] double now() {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void note(const std::string& text) {
    logFile << text << std::endl;
}

void noteSound(UINT kind) {
    const std::string latest = position > 0 && position <= script.size() ? script[position - 1] : "the start";
    note("sound " + std::to_string(kind) + " after " + latest);
}

struct Search {
    const wchar_t* className;
    HWND found;
};

[[nodiscard]] HWND findWindow(const wchar_t* className) {
    Search search{className, nullptr};
    ::EnumThreadWindows(
        ::GetCurrentThreadId(),
        [](HWND window, LPARAM parameter) -> BOOL {
            auto& wanted = *reinterpret_cast<Search*>(parameter);
            wchar_t name[64]{};
            ::GetClassNameW(window, name, 64);
            if (::IsWindowVisible(window) && ::wcscmp(name, wanted.className) == 0) {
                wanted.found = window;
            }
            return wanted.found == nullptr;
        },
        reinterpret_cast<LPARAM>(&search));
    return search.found;
}

/// Lets a window draw itself, or copies what is on the screen.
[[nodiscard]] bool readWindow(HWND window, BackBuffer& buffer, bool fromScreen) {
    RECT area{};
    if (window == nullptr || !::GetWindowRect(window, &area)) {
        return false;
    }
    const HDC screen = ::GetDC(nullptr);
    const HDC target = buffer.prepare(screen, area.right - area.left, area.bottom - area.top);
    if (fromScreen) {
        ::BitBlt(target, 0, 0, buffer.width(), buffer.height(), screen, area.left, area.top, SRCCOPY | CAPTUREBLT);
    } else {
        constexpr UINT fullContent = 2; // PW_RENDERFULLCONTENT, which leaves menus black
        ::PrintWindow(window, target, window == findWindow(L"#32768") ? 0 : fullContent);
    }
    ::GdiFlush();
    ::ReleaseDC(nullptr, screen);
    return true;
}

void takePicture(HWND window, const std::filesystem::path& file, bool fromScreen) {
    BackBuffer buffer;
    if (!readWindow(window, buffer, fromScreen)) {
        note("no window for " + file.filename().string());
    } else if (!testing::writePng(buffer.pixels(), buffer.width(), buffer.height(), file)) {
        note("could not write " + file.string());
    }
}

void countTexts() {
    const HWND window = findWindow(L"#32768");
    BackBuffer picture;
    if (!readWindow(window, picture, false)) {
        note("no window of a menu");
        return;
    }
    RECT whole{};
    ::GetWindowRect(window, &whole);
    const auto menu = reinterpret_cast<HMENU>(::SendMessageW(window, MN_GETHMENU, 0, 0));
    int entries = 0;
    int blank = 0;
    for (int i = 0; i < ::GetMenuItemCount(menu); ++i) {
        MENUITEMINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = MIIM_FTYPE;
        RECT area{};
        if (!::GetMenuItemInfoW(menu, static_cast<UINT>(i), TRUE, &info) || (info.fType & MFT_SEPARATOR) != 0 ||
            !::GetMenuItemRect(nullptr, menu, static_cast<UINT>(i), &area)) {
            continue;
        }
        ::OffsetRect(&area, -whole.left, -whole.top);
        const int width = area.right - area.left;
        const int height = area.bottom - area.top;
        // Between check marks and shortcuts, and away from the edge of the chosen entry.
        const RECT middle{area.left + width / 10, area.top + height / 3, area.right - width * 2 / 5,
                          area.bottom - height / 3};
        if (middle.left < 0 || middle.top < 0 || middle.right > picture.width() || middle.bottom > picture.height()) {
            continue; // scrolled out of sight
        }
        const auto pixel = [&picture](int x, int y) { return picture.pixels()[y * picture.width() + x] & 0xFFFFFF; };
        bool written = false;
        for (int y = middle.top; y < middle.bottom; ++y) {
            for (int x = middle.left; x < middle.right; ++x) {
                written = written || pixel(x, y) != pixel(middle.left, middle.top);
            }
        }
        ++entries;
        blank += written ? 0 : 1;
    }
    note("texts entries=" + std::to_string(entries) + " blank=" + std::to_string(blank));
}

/// Writes down where a crash happened. The symbol files have to lie beside the plugins.
LONG CALLBACK onException(EXCEPTION_POINTERS* exception) {
    static std::atomic<bool> reported = false;
    const DWORD code = exception->ExceptionRecord->ExceptionCode;
    const bool serious = code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_ILLEGAL_INSTRUCTION ||
                         code == EXCEPTION_STACK_OVERFLOW || code == EXCEPTION_INT_DIVIDE_BY_ZERO;
    if (!serious || reported.exchange(true)) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    const HANDLE process = ::GetCurrentProcess();
    std::ostringstream text;
    text << "exception " << std::hex << code;
    ::SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    ::SymInitialize(process, (folder / "app/plugins/NppThemes").string().c_str(), TRUE);
    CONTEXT context = *exception->ContextRecord;
    STACKFRAME64 frame{};
    frame.AddrPC.Mode = frame.AddrFrame.Mode = frame.AddrStack.Mode = AddrModeFlat;
#if defined(_M_X64)
    constexpr DWORD machine = IMAGE_FILE_MACHINE_AMD64;
    frame.AddrPC.Offset = context.Rip;
    frame.AddrFrame.Offset = context.Rbp;
    frame.AddrStack.Offset = context.Rsp;
#elif defined(_M_ARM64)
    constexpr DWORD machine = IMAGE_FILE_MACHINE_ARM64;
    frame.AddrPC.Offset = context.Pc;
    frame.AddrFrame.Offset = context.Fp;
    frame.AddrStack.Offset = context.Sp;
#else
    constexpr DWORD machine = IMAGE_FILE_MACHINE_I386;
    frame.AddrPC.Offset = context.Eip;
    frame.AddrFrame.Offset = context.Ebp;
    frame.AddrStack.Offset = context.Esp;
#endif
    for (int i = 0; i < 40 && ::StackWalk64(machine, process, ::GetCurrentThread(), &frame, &context, nullptr,
                                            ::SymFunctionTableAccess64, ::SymGetModuleBase64, nullptr);
         ++i) {
        const DWORD64 address = frame.AddrPC.Offset;
        alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 512]{};
        auto& symbol = *reinterpret_cast<SYMBOL_INFO*>(buffer);
        symbol.SizeOfStruct = sizeof(SYMBOL_INFO);
        symbol.MaxNameLen = 511;
        IMAGEHLP_MODULE64 module{};
        module.SizeOfStruct = sizeof(module);
        IMAGEHLP_LINE64 line{};
        line.SizeOfStruct = sizeof(line);
        DWORD64 offset = 0;
        DWORD column = 0;
        ::SymGetModuleInfo64(process, address, &module);
        text << "\n    " << module.ModuleName << "!"
             << (::SymFromAddr(process, address, &offset, &symbol) ? symbol.Name : "?") << "+" << offset;
        if (::SymGetLineFromAddr64(process, address, &column, &line)) {
            text << "  " << std::filesystem::path(line.FileName).filename().string() << ":" << std::dec
                 << line.LineNumber << std::hex;
        }
    }
    note(text.str());
    return EXCEPTION_CONTINUE_SEARCH;
}

/// Finds a command of NppThemes in the Plugins menu.
/// The menu of the plugin, or the one of that name in it. Both have been filled in as if they were opened.
[[nodiscard]] HMENU pluginMenu(HMENU menu, std::wstring_view wanted) {
    for (int i = 0; i < ::GetMenuItemCount(menu); ++i) {
        wchar_t label[256]{};
        ::GetMenuStringW(menu, static_cast<UINT>(i), label, 256, MF_BYPOSITION);
        const HMENU sub = ::GetSubMenu(menu, i);
        if (sub != nullptr && withoutAccessKey(label) == wanted) {
            host.send(WM_INITMENUPOPUP, reinterpret_cast<WPARAM>(sub));
            host.send(WM_UNINITMENUPOPUP, reinterpret_cast<WPARAM>(sub));
            return sub;
        }
        if (const HMENU found = sub != nullptr ? pluginMenu(sub, wanted) : nullptr) {
            return found;
        }
    }
    return nullptr;
}

void writeCommands(const std::wstring& menu) {
    const HMENU plugin = pluginMenu(host.mainMenu(), NPP_THEMES_NAME);
    const HMENU found = menu.empty() ? plugin : pluginMenu(plugin, menu);
    std::string text;
    for (int i = 0; i < ::GetMenuItemCount(found); ++i) {
        wchar_t label[256]{};
        ::GetMenuStringW(found, static_cast<UINT>(i), label, 256, MF_BYPOSITION);
        const bool on = (::GetMenuState(found, static_cast<UINT>(i), MF_BYPOSITION) & MF_CHECKED) != 0;
        text += (i == 0 ? "" : "|") + std::string(on ? "*" : "") + toUtf8(label);
    }
    note("commands " + text);
}

[[nodiscard]] UINT findCommand(HMENU menu, const std::wstring& text, bool inside) {
    for (int i = 0; i < ::GetMenuItemCount(menu); ++i) {
        wchar_t label[256]{};
        ::GetMenuStringW(menu, static_cast<UINT>(i), label, 256, MF_BYPOSITION);
        const std::wstring_view name(label);
        if (const HMENU sub = ::GetSubMenu(menu, i)) {
            if (const UINT found = findCommand(sub, text, inside || withoutAccessKey(name) == NPP_THEMES_NAME)) {
                return found;
            }
        } else if (inside && name.find(text) != std::wstring_view::npos) {
            return ::GetMenuItemID(menu, i);
        }
    }
    return 0;
}

void writeState() {
    const HWND window = host.window();
    std::ostringstream line;
    line << "state dark=" << host.darkMode() << " version=" << host.version() << " colors=";
    if (const auto colors = host.colors()) {
        for (const Color color : *colors) {
            line << toHex(color);
        }
    }
    const auto color = [](LRESULT value) { return toHex(fromColorRef(static_cast<std::uint32_t>(value))); };
    line << " text=" << color(host.send(NPPM_GETEDITORDEFAULTFOREGROUNDCOLOR))
         << " background=" << color(host.send(NPPM_GETEDITORDEFAULTBACKGROUNDCOLOR));
    RECT outer{};
    RECT inner{};
    ::GetWindowRect(window, &outer);
    ::GetClientRect(window, &inner);
    POINT origin{};
    ::ClientToScreen(window, &origin);
    line << " window=" << outer.left << "," << outer.top << "," << outer.right << "," << outer.bottom
         << " client=" << origin.x << "," << origin.y << "," << inner.right << "," << inner.bottom
         << " menu=" << (::GetMenu(window) != nullptr) << " zoomed=" << ::IsZoomed(window) << " style=" << std::hex
         << ::GetWindowLongPtrW(window, GWL_STYLE);
    note(line.str());
    ::EnumThreadWindows(
        ::GetCurrentThreadId(),
        [](HWND dialog, LPARAM) -> BOOL {
            wchar_t name[64]{};
            ::GetClassNameW(dialog, name, 64);
            if (::IsWindowVisible(dialog) && ::wcscmp(name, L"#32770") == 0) {
                std::wstring text;
                ::EnumChildWindows(
                    dialog,
                    [](HWND child, LPARAM result) -> BOOL {
                        wchar_t part[256]{};
                        ::GetWindowTextW(child, part, 256);
                        *reinterpret_cast<std::wstring*>(result) += std::wstring(L" | ") + part;
                        return TRUE;
                    },
                    reinterpret_cast<LPARAM>(&text));
                wchar_t title[256]{};
                ::GetWindowTextW(dialog, title, 256);
                note("dialog " + toUtf8(title) + toUtf8(text.substr(0, 400)));
            }
            return TRUE;
        },
        0);
}

/// Runs on a thread of its own, because the window has to answer in the meantime.
void pressWidget(HWND window, std::wstring name) {
    using Microsoft::WRL::ComPtr;
    std::string problem = "could not press " + toUtf8(name);
    if (SUCCEEDED(::CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
        {
            ComPtr<IUIAutomation2> automation;
            ComPtr<IUIAutomationElement> root;
            ComPtr<IUIAutomationCondition> condition;
            VARIANT wanted{};
            wanted.vt = VT_BSTR;
            wanted.bstrVal = ::SysAllocString(name.c_str());
            // On a desktop that nobody sees, Windows would wait two seconds for the window to get the focus.
            if (SUCCEEDED(::CoCreateInstance(CLSID_CUIAutomation8, nullptr, CLSCTX_INPROC_SERVER,
                                             IID_PPV_ARGS(&automation))) &&
                SUCCEEDED(automation->put_AutoSetFocus(FALSE)) &&
                SUCCEEDED(automation->ElementFromHandle(window, &root)) &&
                SUCCEEDED(automation->CreatePropertyCondition(UIA_NamePropertyId, wanted, &condition))) {
                ComPtr<IUIAutomationElementArray> found;
                int count = 0;
                if (SUCCEEDED(root->FindAll(TreeScope_Descendants, condition.Get(), &found)) && found) {
                    found->get_Length(&count);
                }
                for (int i = 0; i < count && !problem.empty(); ++i) {
                    ComPtr<IUIAutomationElement> candidate;
                    ComPtr<IUIAutomationInvokePattern> invoke;
                    ComPtr<IUIAutomationTogglePattern> toggle;
                    ComPtr<IUIAutomationSelectionItemPattern> select;
                    found->GetElement(i, &candidate);
                    candidate->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&invoke));
                    candidate->GetCurrentPatternAs(UIA_TogglePatternId, IID_PPV_ARGS(&toggle));
                    candidate->GetCurrentPatternAs(UIA_SelectionItemPatternId, IID_PPV_ARGS(&select));
                    if ((invoke && SUCCEEDED(invoke->Invoke())) || (toggle && SUCCEEDED(toggle->Toggle())) ||
                        (select && SUCCEEDED(select->Select()))) {
                        problem.clear();
                    }
                }
            }
            ::SysFreeString(wanted.bstrVal);
        }
        ::CoUninitialize();
    }
    if (!problem.empty()) {
        note(problem);
    }
    pressing = false;
}

/// Lists what is in use in the theme window.
void readChosen(HWND window) {
    using Microsoft::WRL::ComPtr;
    std::string names;
    if (SUCCEEDED(::CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
        {
            ComPtr<IUIAutomation> automation;
            ComPtr<IUIAutomationElement> root;
            ComPtr<IUIAutomationCondition> condition;
            ComPtr<IUIAutomationElementArray> all;
            VARIANT yes{};
            yes.vt = VT_BOOL;
            yes.boolVal = VARIANT_TRUE;
            int count = 0;
            if (SUCCEEDED(::CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER,
                                             IID_PPV_ARGS(&automation))) &&
                SUCCEEDED(automation->ElementFromHandle(window, &root)) &&
                SUCCEEDED(
                    automation->CreatePropertyCondition(UIA_SelectionItemIsSelectedPropertyId, yes, &condition)) &&
                SUCCEEDED(root->FindAll(TreeScope_Descendants, condition.Get(), &all)) && all) {
                all->get_Length(&count);
            }
            for (int i = 0; i < count; ++i) {
                ComPtr<IUIAutomationElement> element;
                BSTR text = nullptr;
                all->GetElement(i, &element);
                element->get_CurrentName(&text);
                names += (names.empty() ? "" : "|") + toUtf8(text != nullptr ? text : L"");
                ::SysFreeString(text);
            }
        }
        ::CoUninitialize();
    }
    note("chosen " + names);
    pressing = false;
}

/// Lists what the merged title bar offers to screen readers, or presses the entry of that name.
void readStrip(HWND window, std::wstring name) {
    using Microsoft::WRL::ComPtr;
    std::string found;
    if (SUCCEEDED(::CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
        {
            ComPtr<IUIAutomation> automation;
            ComPtr<IUIAutomationElement> root;
            ComPtr<IUIAutomationCondition> condition;
            ComPtr<IUIAutomationElementArray> all;
            int count = 0;
            if (SUCCEEDED(::CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER,
                                             IID_PPV_ARGS(&automation))) &&
                SUCCEEDED(automation->ElementFromHandle(window, &root)) &&
                SUCCEEDED(automation->CreateTrueCondition(&condition)) &&
                SUCCEEDED(root->FindAll(TreeScope_Children, condition.Get(), &all)) && all) {
                all->get_Length(&count);
            }
            for (int i = 0; i < count; ++i) {
                ComPtr<IUIAutomationElement> element;
                BSTR text = nullptr;
                all->GetElement(i, &element);
                element->get_CurrentName(&text);
                const std::wstring label(text != nullptr ? text : L"");
                ::SysFreeString(text);
                found += (found.empty() ? "" : ", ") + toUtf8(label);
                ComPtr<IUIAutomationInvokePattern> invoke;
                if (label == name &&
                    SUCCEEDED(element->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&invoke)))) {
                    invoke->Invoke();
                } else if (name.empty()) {
                    element->SetFocus();
                }
            }
        }
        ::CoUninitialize();
    }
    if (name.empty()) {
        note("strip: " + found);
    }
    pressing = false;
}

/// Where a widget of the theme window is, in its client area.
std::atomic<LPARAM> clickAt = 0;
void clickWidget(HWND window, std::wstring name) {
    using Microsoft::WRL::ComPtr;
    clickAt = 0;
    if (SUCCEEDED(::CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
        {
            ComPtr<IUIAutomation> automation;
            ComPtr<IUIAutomationElement> root;
            ComPtr<IUIAutomationElement> widget;
            ComPtr<IUIAutomationCondition> condition;
            VARIANT wanted{};
            wanted.vt = VT_BSTR;
            wanted.bstrVal = ::SysAllocString(name.c_str());
            RECT area{};
            if (SUCCEEDED(::CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER,
                                             IID_PPV_ARGS(&automation))) &&
                SUCCEEDED(automation->ElementFromHandle(window, &root)) &&
                SUCCEEDED(automation->CreatePropertyCondition(UIA_NamePropertyId, wanted, &condition)) &&
                SUCCEEDED(root->FindFirst(TreeScope_Descendants, condition.Get(), &widget)) && widget &&
                SUCCEEDED(widget->get_CurrentBoundingRectangle(&area))) {
                POINT point{(area.left + area.right) / 2, (area.top + area.bottom) / 2};
                ::ScreenToClient(window, &point);
                clickAt = MAKELPARAM(point.x, point.y);
            }
            ::SysFreeString(wanted.bstrVal);
        }
        ::CoUninitialize();
    }
    if (clickAt == 0) {
        note("could not click " + toUtf8(name));
    } else {
        ::PostMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, clickAt);
        ::PostMessageW(window, WM_LBUTTONUP, 0, clickAt);
    }
    pressing = false;
}

/// On an invisible desktop, a thread starts with the keys and mouse buttons that someone at this PC is holding down.
/// The menu bar does not open while a button is held.
void releaseKeys() {
    std::array<BYTE, 256> keys{};
    ::SetKeyboardState(keys.data());
}

/// Key presses take the usual way through Notepad++'s message loop, where its shortcuts are looked up.
void pressKey(WPARAM key, bool control) {
    std::array<BYTE, 256> keys{};
    keys[VK_CONTROL] = keys[VK_LCONTROL] = control ? 0x80 : 0;
    ::SetKeyboardState(keys.data());
    MSG message{::GetFocus(), WM_KEYDOWN, key, 1, 0, {}};
    ::PostMessageW(message.hwnd, message.message, message.wParam, message.lParam);
    ::PostMessageW(message.hwnd, WM_KEYUP, key, static_cast<LPARAM>(0xC0000001));
}

/// Every option has to accept another value and its old one.
void tryOptions() {
    HostDialogs dialogs(host);
    NativeOptions options(dialogs);
    int missing = 0;
    int failed = 0;
    const auto before = options.snapshot();
    for (const auto& option : nativeOptions()) {
        const std::string id(option.id);
        if (option.kind == NativeOption::Kind::Text) {
            const auto old = options.text(option);
            if (!old) {
                note("option missing: " + id);
                ++missing;
                continue;
            }
            options.setText(option, L"72");
            if (options.text(option) != L"72") {
                note("option failed: " + id);
                ++failed;
            }
            options.setText(option, *old);
            continue;
        }
        const auto old = options.value(option);
        if (!old) {
            note("option missing: " + id);
            ++missing;
            continue;
        }
        const int other = option.kind == NativeOption::Kind::Toggle ? 1 - *old
                          : option.kind == NativeOption::Kind::Number
                              ? (*old == option.maximum ? option.minimum : option.maximum)
                          : *old == 0 ? 1
                                      : 0;
        options.setValue(option, other);
        const auto changed = options.value(option);
        options.setValue(option, *old);
        const auto back = options.value(option);
        if (changed != other || back != old) {
            note("option failed: " + id + " wanted " + std::to_string(other) + ", got " +
                 std::to_string(changed.value_or(-1)) + ", then " + std::to_string(back.value_or(-1)));
            ++failed;
        }
    }
    const auto after = options.snapshot();
    for (const auto& [id, value] : before) {
        const auto found = after.find(id);
        if (found == after.end() || found->second != value) {
            note("option not restored: " + id);
            ++failed;
        }
    }
    note("options total=" + std::to_string(nativeOptions().size()) + " missing=" + std::to_string(missing) +
         " failed=" + std::to_string(failed));
}

/// Everything there that the plugin can change, for the mode in use.
void writeLook() {
    HostDialogs dialogs(host);
    NativeOptions options(dialogs);
    std::string line = "look mode=" + std::string(host.darkMode() ? "dark" : "light");
    const auto add = [&line](std::string_view name, const std::string& value) {
        line += "|" + std::string(name) + "=" + value;
    };
    add("styles", toUtf8(dialogs.selectedTheme().value_or(L"?")));
    add("dialogFont", toUtf8(dialogs.comboText(controls::dialogFontName).value_or(L"?")));
    std::string chosen;
    for (const auto& [first, last] : {std::pair{controls::darkModeOff, controls::darkModeFollowWindows},
                                      std::pair{controls::darkModeFirstTone, controls::darkModeCustom},
                                      std::pair{controls::toolbarColorDefault, controls::toolbarColorCustom},
                                      std::pair{controls::toolbarColorWhole, controls::toolbarColorWhole}}) {
        for (int control = std::min(first, last); control <= std::max(first, last); ++control) {
            chosen += dialogs.checked(control).value_or(false) ? " " + std::to_string(control) : "";
        }
    }
    add("chosen", chosen);
    if (const auto color = dialogs.toolbarColor()) {
        add("toolbarColor", toHex(*color));
    }
    for (const auto& [id, value] : options.snapshot()) {
        add(id, value);
    }
    note(line);
}

void step(const std::string& line) {
    std::istringstream words(line);
    std::string action;
    words >> action;
    const auto rest = [&words] {
        std::string text;
        std::getline(words >> std::ws, text);
        return text;
    };
    const HWND window = host.window();
    if (action == "place") {
        int x = 0, y = 0, width = 0, height = 0;
        words >> x >> y >> width >> height;
        ::ShowWindow(window, SW_SHOWNOACTIVATE);
        ::SetWindowPos(window, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    } else if (action == "wait") {
        double time = 0;
        words >> time;
        pauseUntil = now() + time;
    } else if (action == "run") {
        const auto text = fromUtf8(rest());
        if (const HMENU menu = pluginMenu(host.mainMenu(), NPP_THEMES_NAME)) {
            (void)pluginMenu(menu, L"Presets");
        }
        const UINT id = findCommand(host.mainMenu(), text, false);
        const double started = now();
        if (id == 0) {
            note("no command " + toUtf8(text));
        } else {
            host.send(WM_COMMAND, id);
            note("ran " + toUtf8(text) + " in " + std::to_string(static_cast<int>(now() - started)) + " ms");
        }
    } else if (action == "commands") {
        writeCommands(fromUtf8(rest()));
    } else if (action == "command") {
        int id = 0;
        words >> id;
        ::PostMessageW(window, WM_COMMAND, static_cast<WPARAM>(id), 0);
    } else if (action == "open") {
        const auto file = fromUtf8(rest());
        host.send(NPPM_DOOPEN, 0, reinterpret_cast<LPARAM>(file.c_str()));
    } else if (action == "editor") {
        unsigned message = 0;
        long long first = 0;
        long long second = 0;
        words >> message >> first >> second;
        const auto answer =
            ::SendMessageW(host.currentEditor(), message, static_cast<WPARAM>(first), static_cast<LPARAM>(second));
        note(line + " -> " + std::to_string(answer));
    } else if (action == "insert") {
        const auto text = rest();
        ::SendMessageW(host.currentEditor(), SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>(text.c_str()));
    } else if ((action == "keymenu" || action == "textmenu") && testing::menusFade() && !testing::disposableWindows()) {
        note("menu left out");
        while (position < script.size() && script[position++] != "endmenu") {
        }
    } else if (action == "keymenu") {
        const auto letter = rest();
        ::PostMessageW(window, WM_SYSCOMMAND, SC_KEYMENU, letter.empty() ? 0 : letter[0]);
    } else if (action == "textmenu") {
        ::PostMessageW(window, WM_CONTEXTMENU, reinterpret_cast<WPARAM>(host.currentEditor()), 0);
    } else if (action == "endmenu") {
        ::EndMenu();
    } else if (action == "syscommand") {
        unsigned id = 0;
        words >> id;
        ::PostMessageW(window, WM_SYSCOMMAND, id, 0);
    } else if (action == "post") {
        std::string what;
        unsigned message = 0;
        long long first = 0;
        long long second = 0;
        words >> what >> message >> first >> second;
        ::PostMessageW(what == "themes" ? findWindow(L"NppThemesWindow") : window, message, static_cast<WPARAM>(first),
                       static_cast<LPARAM>(second));
    } else if (action == "windows") {
        note("windows main=" + std::to_string(::IsWindowVisible(window)) +
             " themes=" + std::to_string(findWindow(L"NppThemesWindow") != nullptr));
    } else if (action == "focus") {
        wchar_t name[64]{};
        ::GetClassNameW(::GetFocus(), name, 64);
        note("focus " + toUtf8(name));
    } else if (action == "press") {
        pressing = true;
        std::thread(pressWidget, findWindow(L"NppThemesWindow"), fromUtf8(rest())).detach();
    } else if (action == "chosen") {
        pressing = true;
        std::thread(readChosen, findWindow(L"NppThemesWindow")).detach();
    } else if (action == "strip" || action == "striprun") {
        HWND strip = nullptr;
        ::EnumChildWindows(
            window,
            [](HWND child, LPARAM result) -> BOOL {
                wchar_t name[64]{};
                ::GetClassNameW(child, name, 64);
                if (::wcscmp(name, L"NppThemesTitleStrip") == 0) {
                    *reinterpret_cast<HWND*>(result) = child;
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&strip));
        if (strip == nullptr) {
            note("no window of the merged title bar");
        } else {
            pressing = true;
            std::thread(readStrip, strip, action == "strip" ? std::wstring{} : fromUtf8(rest())).detach();
        }
    } else if (action == "click") {
        pressing = true;
        std::thread(clickWidget, findWindow(L"NppThemesWindow"), fromUtf8(rest())).detach();
    } else if (action == "menubar") {
        const HMENU menu = host.mainMenu();
        for (int i = 0; i < ::GetMenuItemCount(menu); ++i) {
            wchar_t label[128]{};
            ::GetMenuStringW(menu, static_cast<UINT>(i), label, 128, MF_BYPOSITION);
            std::ostringstream entry;
            entry << "menu " << i << " id=" << ::GetMenuItemID(menu, i) << " " << toUtf8(label) << " (" << std::hex;
            for (const wchar_t* c = label; *c != 0; ++c) {
                entry << " " << static_cast<int>(*c);
            }
            note(entry.str() + " )");
        }
    } else if (action == "texts") {
        countTexts();
    } else if (action == "picture" || action == "screen") {
        std::string what;
        words >> what;
        const HWND target = what == "main"     ? window
                            : what == "menu"   ? findWindow(L"#32768")
                            : what == "themes" ? findWindow(L"NppThemesWindow")
                                               : findWindow(L"#32770");
        takePicture(target, folder / fromUtf8(rest()), action == "screen");
    } else if (action == "close") {
        const auto what = rest();
        ::PostMessageW(findWindow(what == "themes" ? L"NppThemesWindow" : L"#32770"), WM_CLOSE, 0, 0);
    } else if (action == "state") {
        writeState();
    } else if (action == "look") {
        writeLook();
    } else if (action == "type") {
        // One key for each step, so that the loop can handle it before the next one.
        const auto text = line.substr(std::min<std::size_t>(line.size(), 5)); // with its spaces
        if (!text.empty()) {
            pressKey(static_cast<WPARAM>(::toupper(text[0])), false);
            if (text.size() > 1) {
                script.insert(script.begin() + static_cast<std::ptrdiff_t>(position), "type " + text.substr(1));
            }
        }
    } else if (action == "key") {
        WPARAM key = 0;
        words >> key;
        pressKey(key, false);
    } else if (action == "chord") {
        pressKey(static_cast<WPARAM>(::toupper(rest()[0])), true);
        script.insert(script.begin() + static_cast<std::ptrdiff_t>(position), "release");
    } else if (action == "release") {
        releaseKeys();
    } else if (action == "documents") {
        wchar_t field[256]{};
        ::GetWindowTextW(::GetFocus(), field, 256);
        note("documents " + std::to_string(host.send(NPPM_GETNBOPENFILES, 0, ALL_OPEN_FILES)) +
             " focus=" + toUtf8(field));
    } else if (action == "contrast") {
        if (::GetEnvironmentVariableW(L"GITHUB_ACTIONS", nullptr, 0) == 0) {
            note("contrast not touched on this computer");
            return;
        }
        HIGHCONTRASTW contrast{};
        contrast.cbSize = sizeof(contrast);
        ::SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0);
        contrast.dwFlags = rest() == "on" ? contrast.dwFlags | HCF_HIGHCONTRASTON
                                          : contrast.dwFlags & ~static_cast<DWORD>(HCF_HIGHCONTRASTON);
        ::SystemParametersInfoW(SPI_SETHIGHCONTRAST, sizeof(contrast), &contrast, SPIF_SENDCHANGE);
    } else if (action == "choose") {
        int control = 0;
        words >> control;
        HostDialogs dialogs(host);
        dialogs.choose(control);
    } else if (action == "resources") {
        PROCESS_MEMORY_COUNTERS_EX memory{};
        memory.cb = sizeof(memory);
        ::GetProcessMemoryInfo(::GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),
                               sizeof(memory));
        note("resources gdi=" + std::to_string(::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS)) +
             " user=" + std::to_string(::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS)) +
             " memory=" + std::to_string(memory.PrivateUsage / 1024 / 1024) + " MB");
    } else if (action == "options") {
        tryOptions();
    } else if (action == "exit") {
        note("done");
        ::PostMessageW(window, WM_CLOSE, 0, 0);
    } else if (action == "crash") {
        note("done");
        ::TerminateProcess(::GetCurrentProcess(), 0);
    } else if (!action.empty() && action[0] != '#') {
        note("unknown step: " + line);
    }
}

void CALLBACK onTimer(HWND, UINT, UINT_PTR timer, DWORD) {
    if (stepping || pressing || now() < pauseUntil) {
        return;
    }
    if (position >= script.size()) {
        ::KillTimer(nullptr, timer);
        return;
    }
    stepping = true;
    step(script[position++]);
    stepping = false;
}

void begin() {
    wchar_t path[1024]{};
    if (::GetEnvironmentVariableW(L"NPPTHEMES_TEST", path, 1024) == 0) {
        return;
    }
    folder = std::filesystem::path(path).parent_path();
    std::ifstream input{std::filesystem::path(path)};
    for (std::string line; std::getline(input, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
            line.pop_back();
        }
        script.push_back(line);
    }
    logFile.open(folder / L"log.txt", std::ios::trunc);
    FILETIME created{};
    FILETIME unused{};
    FILETIME present{};
    ::GetProcessTimes(::GetCurrentProcess(), &created, &unused, &unused, &unused);
    ::GetSystemTimePreciseAsFileTime(&present);
    const auto ticks = [](const FILETIME& time) {
        return static_cast<long long>(time.dwHighDateTime) << 32 | time.dwLowDateTime;
    };
    note("started after " + std::to_string((ticks(present) - ticks(created)) / 10000) + " ms");
    releaseKeys();
    (void)::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    exceptionHandler = ::AddVectoredExceptionHandler(1, onException);
    silence.emplace(noteSound);
    ::SetTimer(nullptr, 0, 40, onTimer);
}

} // namespace

BOOL APIENTRY DllMain(HMODULE, DWORD, LPVOID) {
    return TRUE;
}

extern "C" __declspec(dllexport) void setInfo(NppData data) {
    host.attach(data);
    ::wcscpy_s(commands[0]._itemName, L"Run the script");
    commands[0]._pFunc = [] {};
}
extern "C" __declspec(dllexport) const wchar_t* getName() {
    return L"HostDriver";
}
extern "C" __declspec(dllexport) FuncItem* getFuncsArray(int* count) {
    *count = static_cast<int>(commands.size());
    return commands.data();
}
extern "C" __declspec(dllexport) void beNotified(SCNotification* notification) {
    if (notification->nmhdr.code == NPPN_READY) {
        begin();
    } else if (notification->nmhdr.code == NPPN_SHUTDOWN && exceptionHandler != nullptr) {
        ::RemoveVectoredExceptionHandler(exceptionHandler); // Notepad++ unloads this file soon
        silence.reset();
    }
}
extern "C" __declspec(dllexport) LRESULT messageProc(UINT, WPARAM, LPARAM) {
    return TRUE;
}
extern "C" __declspec(dllexport) BOOL isUnicode() {
    return TRUE;
}
