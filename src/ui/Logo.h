#pragma once

#define IDI_LOGO 110

#ifndef RC_INVOKED

#include <windows.h>

namespace nppthemes {

/// The plugin's logo as an icon of `size` pixels, which the caller destroys. Null in a program without the picture.
[[nodiscard]] HICON loadLogo(int size);

} // namespace nppthemes

#endif
