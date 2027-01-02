#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace nppthemes {

struct Color {
    std::uint8_t r{};
    std::uint8_t g{};
    std::uint8_t b{};

    friend constexpr bool operator==(const Color&, const Color&) = default;
};

[[nodiscard]] constexpr Color rgb(std::uint32_t value) {
    return {static_cast<std::uint8_t>(value >> 16), static_cast<std::uint8_t>(value >> 8),
            static_cast<std::uint8_t>(value)};
}

/// Windows stores colors as 0x00BBGGRR.
[[nodiscard]] constexpr std::uint32_t toColorRef(Color c) {
    return static_cast<std::uint32_t>(c.r) | (static_cast<std::uint32_t>(c.g) << 8) |
           (static_cast<std::uint32_t>(c.b) << 16);
}

[[nodiscard]] constexpr Color fromColorRef(std::uint32_t value) {
    return {static_cast<std::uint8_t>(value), static_cast<std::uint8_t>(value >> 8),
            static_cast<std::uint8_t>(value >> 16)};
}

/// Accepts "#rgb", "#rgba", "#rrggbb" and "#rrggbbaa", with or without "#". Alpha is blended over `backdrop`.
[[nodiscard]] std::optional<Color> parseColor(std::string_view text, Color backdrop = {});
/// "#rrggbb"
[[nodiscard]] std::string toHex(Color color);
/// "RRGGBB", the form Notepad++ uses in its style files.
[[nodiscard]] std::string toStyleHex(Color color);

/// `amount` 0 gives `from`, 1 gives `to`.
[[nodiscard]] Color mix(Color from, Color to, double amount);

/// WCAG 2 contrast ratio, 1 to 21.
[[nodiscard]] double contrast(Color a, Color b);

struct Hsv {
    double h{}; // 0-360
    double s{}; // 0-1
    double v{}; // 0-1
};
[[nodiscard]] Hsv toHsv(Color color);
[[nodiscard]] Color fromHsv(Hsv value);

/// Perceptual color space, used to lighten, darken and tint without shifting the hue.
struct Oklch {
    double l{}; // 0-1
    double c{};
    double h{}; // degrees
};
[[nodiscard]] Oklch toOklch(Color color);
/// Colors outside sRGB lose chroma until they fit.
[[nodiscard]] Color fromOklch(Oklch value);

[[nodiscard]] bool isDark(Color color);
/// Moves the lightness by `delta` (-1 to 1) and keeps the hue.
[[nodiscard]] Color shiftLightness(Color color, double delta);
/// Moves `foreground` away from `background` until the contrast ratio reaches `minimum`, or as close as it gets.
[[nodiscard]] Color ensureContrast(Color foreground, Color background, double minimum);

} // namespace nppthemes
