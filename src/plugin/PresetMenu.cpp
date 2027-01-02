#include "plugin/PresetMenu.h"

#include <algorithm>

#include "core/Files.h"

namespace nppthemes {
namespace {

constexpr std::size_t longestName = 60;

/// The menu that has a command directly in it.
[[nodiscard]] HMENU menuWith(HMENU menu, int command) {
    for (int i = 0; i < ::GetMenuItemCount(menu); ++i) {
        if (::GetMenuItemID(menu, i) == static_cast<UINT>(command)) {
            return menu;
        }
        const HMENU below = ::GetSubMenu(menu, i);
        if (const HMENU found = below != nullptr ? menuWith(below, command) : nullptr; found != nullptr) {
            return found;
        }
    }
    return nullptr;
}

[[nodiscard]] int positionOf(HMENU menu, int command) {
    for (int i = 0; i < ::GetMenuItemCount(menu); ++i) {
        if (::GetMenuItemID(menu, i) == static_cast<UINT>(command)) {
            return i;
        }
    }
    return -1;
}

/// A name as the text of a menu entry, where a single & marks the access key.
[[nodiscard]] std::wstring menuText(std::wstring name) {
    if (name.size() > longestName) {
        name.resize(longestName);
        name += L'\u2026';
    }
    for (std::size_t at = name.find(L'&'); at != std::wstring::npos; at = name.find(L'&', at + 2)) {
        name.insert(at, 1, L'&');
    }
    std::replace(name.begin(), name.end(), L'\t', L' ');
    return name;
}

/// The keys that the user has given a command, as Notepad++ writes them behind its own entries.
[[nodiscard]] std::wstring keysOf(const Host& host, int command) {
    ShortcutKey keys;
    if (host.send(NPPM_GETSHORTCUTBYCMDID, static_cast<WPARAM>(command), reinterpret_cast<LPARAM>(&keys)) == FALSE ||
        keys._key == 0) {
        return {};
    }
    // Without this bit, Windows would take the keys between letters and numbers for those of the number pad.
    const bool extended = (keys._key >= VK_PRIOR && keys._key <= VK_DOWN) || keys._key == VK_INSERT ||
                          keys._key == VK_DELETE || keys._key == VK_DIVIDE || keys._key == VK_NUMLOCK;
    const UINT code = ::MapVirtualKeyW(keys._key, MAPVK_VK_TO_VSC);
    wchar_t key[64]{};
    ::GetKeyNameTextW(static_cast<LONG>(code << 16 | (extended ? 1u << 24 : 0u)), key, 64);
    return std::wstring(L"\t") + (keys._isCtrl ? L"Ctrl+" : L"") + (keys._isAlt ? L"Alt+" : L"") +
           (keys._isShift ? L"Shift+" : L"") + key;
}

} // namespace

void PresetMenu::create(const Host& host, const Commands& commands, int after) {
    const HMENU menu = menuWith(host.mainMenu(), after);
    if (menu == nullptr) {
        return;
    }
    for (const int command : commands.presets) {
        ::DeleteMenu(menu, static_cast<UINT>(command), MF_BYCOMMAND);
    }
    ::DeleteMenu(menu, static_cast<UINT>(commands.next), MF_BYCOMMAND);
    ::DeleteMenu(menu, static_cast<UINT>(commands.manage), MF_BYCOMMAND);
    menu_ = ::CreatePopupMenu();
    ::InsertMenuW(menu, static_cast<UINT>(positionOf(menu, after) + 1), MF_BYPOSITION | MF_POPUP,
                  reinterpret_cast<UINT_PTR>(menu_), L"Presets");
}

void PresetMenu::fill(const Host& host, const Commands& commands, const Settings& settings) const {
    if (menu_ == nullptr) {
        return;
    }
    while (::DeleteMenu(menu_, 0, MF_BYPOSITION) != FALSE) {
    }
    const auto add = [&](int command, const std::wstring& text, UINT state = MF_ENABLED) {
        ::AppendMenuW(menu_, MF_STRING | state, static_cast<UINT_PTR>(command), (text + keysOf(host, command)).c_str());
    };
    const std::size_t count = std::min(settings.presets.size(), commands.presets.size());
    for (std::size_t i = 0; i < count; ++i) {
        const std::string& name = settings.presets[i].name;
        add(commands.presets[i], L"&" + std::to_wstring(i + 1) + L"  " + menuText(fromUtf8(name)),
            name == settings.preset ? MF_CHECKED : MF_UNCHECKED);
    }
    if (count > 0) {
        ::AppendMenuW(menu_, MF_SEPARATOR, 0, nullptr);
        add(commands.next, L"&Next preset");
    }
    add(commands.manage, L"&Save or manage presets\u2026");
}

} // namespace nppthemes
