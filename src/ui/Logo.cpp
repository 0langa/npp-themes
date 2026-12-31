#include "ui/Logo.h"

/// The start of the file this code was linked into, be it the plugin or a test.
extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace nppthemes {

HICON loadLogo(int size) {
    return static_cast<HICON>(::LoadImageW(reinterpret_cast<HINSTANCE>(&__ImageBase), MAKEINTRESOURCEW(IDI_LOGO),
                                           IMAGE_ICON, size, size, LR_DEFAULTCOLOR));
}

} // namespace nppthemes
