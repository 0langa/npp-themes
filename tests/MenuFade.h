#pragma once

#include <string_view>

#include <windows.h>

// Before a menu fades in, Windows lends a device context to the program that opens it, one and the same for all
// programs of a session, on hidden desktops too. If several programs open menus at the same moment and one of them ends
// soon after, Windows may delete the context along with it. From then on, the menus of every program open white until
// the user signs out. Tests open many menus and run side by side, so they let them fade in only where nobody works.

namespace nppthemes::testing {

/// Whether this is one of GitHub's machines or Windows Sandbox, which nobody uses after the tests.
[[nodiscard]] inline bool disposableWindows() {
    wchar_t user[32]{};
    DWORD size = 32;
    return ::GetEnvironmentVariableW(L"GITHUB_ACTIONS", nullptr, 0) != 0 ||
           (::GetUserNameW(user, &size) != FALSE && std::wstring_view(user) == L"WDAGUtilityAccount");
}

/// Whether Windows is set to fade menus in.
[[nodiscard]] inline bool menusFade() {
    for (const UINT setting : {SPI_GETUIEFFECTS, SPI_GETMENUANIMATION, SPI_GETMENUFADE}) {
        BOOL on = FALSE;
        if (::SystemParametersInfoW(setting, 0, &on, 0) == FALSE || on == FALSE) {
            return false;
        }
    }
    return true;
}

} // namespace nppthemes::testing
