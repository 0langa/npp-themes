// Shows the theme window without Notepad++, or draws its pages into pictures.
//
//   ui-host [at <x> <y>]                      opens the window
//   ui-host render <folder> [theme] [scale]   writes one PNG per page

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#include <windows.h>

#include <commctrl.h>

#include "Png.h"
#include "StandIn.h"
#include "core/BuiltInThemes.h"
#include "core/Files.h"
#include "ui/ThemeWindow.h"

namespace {

/// Gives the page Presets something to show.
void savePresets(nppthemes::Controller& controller) {
    using namespace nppthemes;
    const struct {
        const char* name;
        const char* theme;
        std::size_t layout;
        TextOptions text;
    } looks[]{{"Work", "github-light", 0, {"Consolas", 11}},
              {"Night", "tokyo-night", 1, {"Cascadia Mono", 12}},
              {"Presentation", "paper", 4, {"Cascadia Mono", 20}}};
    for (const auto& look : looks) {
        controller.use(look.theme);
        controller.useLayout(Controller::builtInLayouts()[look.layout]);
        controller.change([&look](Settings& settings) { settings.text = look.text; });
        controller.savePreset(look.name);
    }
}

} // namespace

int wmain(int count, wchar_t** values) {
    using namespace nppthemes;
    ::SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    (void)::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES};
    ::InitCommonControlsEx(&controls);

    const std::vector<std::wstring> arguments(values + 1, values + count);
    const bool render = arguments.size() >= 2 && arguments[0] == L"render";
    const auto folder = std::filesystem::temp_directory_path() / L"NppThemes ui-host";
    if (render) {
        std::error_code error;
        std::filesystem::remove_all(folder, error);
    }
    testing::StandIn editor;
    if (std::filesystem::exists(L"C:\\Program Files\\Notepad++\\themes")) {
        editor.themeFolders = {L"C:\\Program Files\\Notepad++\\themes"};
    }
    Controller controller(editor, folder, builtInThemes());
    ThemeWindow window(::GetModuleHandleW(nullptr), controller);

    if (render) {
        const std::filesystem::path target = arguments[1];
        std::filesystem::create_directories(target);
        savePresets(controller);
        controller.use(arguments.size() > 2 ? toUtf8(arguments[2]) : "modern-dark");
        const float scale = arguments.size() > 3 ? static_cast<float>(::_wtof(arguments[3].c_str())) : 1.0f;
        const auto width = static_cast<int>(1080 * scale);
        const auto height = static_cast<int>(760 * scale);
        double seconds = 1;
        for (int page = 0; page < static_cast<int>(Page::Count); ++page) {
            window.pages().show(static_cast<Page>(page));
            for (int i = 0; i < 40; ++i) { // until everything has come to rest
                (void)window.render(width, height, scale, {}, seconds += 0.5);
            }
            const auto name = L"page" + std::to_wstring(page) + L".png";
            const auto& image = window.render(width, height, scale, {}, seconds += 0.5);
            if (!testing::writePng(image.pixels(), image.width(), image.height(), target / name)) {
                std::wcerr << L"Could not write " << name << L'\n';
                return 1;
            }
        }
        return 0;
    }

    window.show(nullptr);
    if (arguments.size() == 3 && arguments[0] == L"at") {
        ::SetWindowPos(window.handle(), nullptr, ::_wtoi(arguments[1].c_str()), ::_wtoi(arguments[2].c_str()), 0, 0,
                       SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    MSG message{};
    while (window.visible() && ::GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (!::IsDialogMessageW(window.handle(), &message)) {
            ::TranslateMessage(&message);
            ::DispatchMessageW(&message);
        }
    }
    return 0;
}
