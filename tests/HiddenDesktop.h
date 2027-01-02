#pragma once

#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

#include <windows.h>

#include <objbase.h>

#include "Check.h"

namespace nppthemes::testing {

/// Runs a test on a desktop of its own, where its windows neither show up nor take the keyboard from anyone.
inline void onHiddenDesktop(const std::function<void()>& run) {
    std::thread([&run] {
        const auto name = L"nppthemes-tests-" + std::to_wstring(::GetCurrentProcessId());
        const HDESK desktop = ::CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
        const bool ready = desktop != nullptr && ::SetThreadDesktop(desktop) != FALSE;
        BYTE noKeys[256]{};
        ::SetKeyboardState(noKeys); // a new thread starts with the keys that someone at this PC is holding down
        CHECK(ready);
        if (ready && SUCCEEDED(::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
            try {
                run();
            } catch (const std::exception& error) {
                std::cout << error.what() << '\n';
                ++failures;
            }
            ::CoUninitialize();
        }
    }).join();
}

} // namespace nppthemes::testing
