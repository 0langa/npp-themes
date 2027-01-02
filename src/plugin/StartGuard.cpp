#include "plugin/StartGuard.h"

#include <string>
#include <system_error>

#include <windows.h>

#include "core/Files.h"

namespace nppthemes {
namespace {

[[nodiscard]] bool stillRunning(unsigned long process) {
    const HANDLE handle = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process);
    if (handle == nullptr) {
        return false;
    }
    DWORD code = 0;
    const bool running = ::GetExitCodeProcess(handle, &code) != FALSE && code == STILL_ACTIVE;
    ::CloseHandle(handle);
    return running;
}

} // namespace

bool StartGuard::begin() {
    // "<process> <number of starts that did not survive>"
    int failures = 0;
    if (const auto text = readFile(file_)) {
        const unsigned long process = std::strtoul(text->c_str(), nullptr, 10);
        if (stillRunning(process)) {
            return true; // another Notepad++ is just starting too
        }
        const auto space = text->find(' ');
        failures = space == std::string::npos ? 1 : std::atoi(text->c_str() + space) + 1;
    }
    waiting_ = true;
    const bool fine = failures < 2;
    (void)writeFile(file_, std::to_string(::GetCurrentProcessId()) + " " + std::to_string(fine ? failures : 0));
    return fine;
}

void StartGuard::passed() {
    if (std::exchange(waiting_, false)) {
        std::error_code error;
        std::filesystem::remove(file_, error);
    }
}

} // namespace nppthemes
