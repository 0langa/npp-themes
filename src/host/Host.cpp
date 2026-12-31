#include "host/Host.h"

#include <vector>

namespace nppthemes {
namespace {

struct RawColors {
    std::array<COLORREF, static_cast<std::size_t>(HostColor::Count)> values{};
};

} // namespace

HWND Host::currentEditor() const {
    int view = 0;
    send(NPPM_GETCURRENTSCINTILLA, 0, reinterpret_cast<LPARAM>(&view));
    return editor(view);
}

int Host::version() const {
    const auto raw = static_cast<DWORD>(send(NPPM_GETNPPVERSION, TRUE));
    return HIWORD(raw) * 1000 + LOWORD(raw);
}

std::filesystem::path Host::folder(UINT message) const {
    std::vector<wchar_t> buffer(2048);
    send(message, buffer.size(), reinterpret_cast<LPARAM>(buffer.data()));
    return buffer.data();
}

std::filesystem::path Host::programFolder() const {
    return folder(NPPM_GETNPPDIRECTORY);
}

std::filesystem::path Host::pluginSettingsFolder() const {
    return folder(NPPM_GETPLUGINSCONFIGDIR) / L"NppThemes";
}

std::filesystem::path Host::settingsFolder() const {
    // "<settings>\plugins\config"
    return folder(NPPM_GETPLUGINSCONFIGDIR).parent_path().parent_path();
}

bool Host::darkMode() const {
    return send(NPPM_ISDARKMODEENABLED) != 0;
}

std::optional<HostColors> Host::colors() const {
    RawColors raw;
    if (send(NPPM_GETDARKMODECOLORS, sizeof(raw), reinterpret_cast<LPARAM>(&raw)) == 0) {
        return std::nullopt;
    }
    HostColors colors;
    for (std::size_t i = 0; i < colors.size(); ++i) {
        colors[i] = fromColorRef(raw.values[i]);
    }
    return colors;
}

HMENU Host::mainMenu() const {
    return reinterpret_cast<HMENU>(send(NPPM_GETMENUHANDLE, NPPMAINMENU));
}

} // namespace nppthemes
