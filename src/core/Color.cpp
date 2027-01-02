#include "core/Color.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace nppthemes {
namespace {

[[nodiscard]] int hexDigit(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

[[nodiscard]] std::uint8_t toByte(double value) {
    return static_cast<std::uint8_t>(std::clamp(std::lround(value * 255.0), 0L, 255L));
}

[[nodiscard]] double toLinear(double channel) {
    return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
}

[[nodiscard]] double toGamma(double channel) {
    return channel <= 0.0031308 ? channel * 12.92 : 1.055 * std::pow(channel, 1.0 / 2.4) - 0.055;
}

[[nodiscard]] double luminance(Color c) {
    return 0.2126 * toLinear(c.r / 255.0) + 0.7152 * toLinear(c.g / 255.0) + 0.0722 * toLinear(c.b / 255.0);
}

struct LinearRgb {
    double r{};
    double g{};
    double b{};

    [[nodiscard]] bool inGamut() const {
        constexpr double slack = 0.0005;
        const auto fits = [](double v) { return v >= -slack && v <= 1.0 + slack; };
        return fits(r) && fits(g) && fits(b);
    }
};

[[nodiscard]] LinearRgb oklabToLinear(double l, double a, double b) {
    const double l_ = l + 0.3963377774 * a + 0.2158037573 * b;
    const double m_ = l - 0.1055613458 * a - 0.0638541728 * b;
    const double s_ = l - 0.0894841775 * a - 1.2914855480 * b;
    const double lc = l_ * l_ * l_;
    const double mc = m_ * m_ * m_;
    const double sc = s_ * s_ * s_;
    return {4.0767416621 * lc - 3.3077115913 * mc + 0.2309699292 * sc,
            -1.2684380046 * lc + 2.6097574011 * mc - 0.3413193965 * sc,
            -0.0041960863 * lc - 0.7034186147 * mc + 1.7076147010 * sc};
}

} // namespace

std::optional<Color> parseColor(std::string_view text, Color backdrop) {
    if (!text.empty() && text.front() == '#') {
        text.remove_prefix(1);
    }
    std::array<int, 8> digits{};
    if (text.size() != 3 && text.size() != 4 && text.size() != 6 && text.size() != 8) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < text.size(); ++i) {
        digits[i] = hexDigit(text[i]);
        if (digits[i] < 0) {
            return std::nullopt;
        }
    }
    const bool shortForm = text.size() <= 4;
    const auto channel = [&](std::size_t index) {
        return static_cast<std::uint8_t>(shortForm ? digits[index] * 17
                                                   : digits[index * 2] * 16 + digits[index * 2 + 1]);
    };
    const Color color{channel(0), channel(1), channel(2)};
    if (text.size() == 4 || text.size() == 8) {
        return mix(backdrop, color, channel(3) / 255.0);
    }
    return color;
}

std::string toStyleHex(Color color) {
    constexpr char digits[] = "0123456789ABCDEF";
    std::string text(6, '0');
    const std::array<std::uint8_t, 3> channels{color.r, color.g, color.b};
    for (std::size_t i = 0; i < channels.size(); ++i) {
        text[i * 2] = digits[channels[i] >> 4];
        text[i * 2 + 1] = digits[channels[i] & 15];
    }
    return text;
}

std::string toHex(Color color) {
    auto text = toStyleHex(color);
    std::transform(text.begin(), text.end(), text.begin(),
                   [](char c) { return c >= 'A' ? static_cast<char>(c + 32) : c; });
    return "#" + text;
}

Color mix(Color from, Color to, double amount) {
    amount = std::clamp(amount, 0.0, 1.0);
    const auto blend = [amount](std::uint8_t a, std::uint8_t b) {
        return static_cast<std::uint8_t>(std::lround(a + (b - a) * amount));
    };
    return {blend(from.r, to.r), blend(from.g, to.g), blend(from.b, to.b)};
}

double contrast(Color a, Color b) {
    const double la = luminance(a);
    const double lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

Hsv toHsv(Color color) {
    const double r = color.r / 255.0;
    const double g = color.g / 255.0;
    const double b = color.b / 255.0;
    const double high = std::max({r, g, b});
    const double range = high - std::min({r, g, b});
    double hue = 0.0;
    if (range > 0.0) {
        if (high == r) {
            hue = 60.0 * std::fmod((g - b) / range, 6.0);
        } else if (high == g) {
            hue = 60.0 * ((b - r) / range + 2.0);
        } else {
            hue = 60.0 * ((r - g) / range + 4.0);
        }
    }
    return {hue < 0.0 ? hue + 360.0 : hue, high > 0.0 ? range / high : 0.0, high};
}

Color fromHsv(Hsv value) {
    const double hue = std::fmod(std::fmod(value.h, 360.0) + 360.0, 360.0) / 60.0;
    const double s = std::clamp(value.s, 0.0, 1.0);
    const double v = std::clamp(value.v, 0.0, 1.0);
    const auto channel = [&](double offset) {
        const double k = std::fmod(offset + hue, 6.0);
        return toByte(v - v * s * std::max(0.0, std::min({k, 4.0 - k, 1.0})));
    };
    return {channel(5.0), channel(3.0), channel(1.0)};
}

Oklch toOklch(Color color) {
    const double r = toLinear(color.r / 255.0);
    const double g = toLinear(color.g / 255.0);
    const double b = toLinear(color.b / 255.0);
    const double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    const double m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    const double s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    const double lab_a = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s;
    const double lab_b = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s;
    const double hue = std::atan2(lab_b, lab_a) * 180.0 / std::numbers::pi;
    return {0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s, std::hypot(lab_a, lab_b),
            hue < 0.0 ? hue + 360.0 : hue};
}

Color fromOklch(Oklch value) {
    const double l = std::clamp(value.l, 0.0, 1.0);
    const double angle = value.h * std::numbers::pi / 180.0;
    const auto convert = [&](double chroma) {
        return oklabToLinear(l, chroma * std::cos(angle), chroma * std::sin(angle));
    };
    double chroma = std::max(0.0, value.c);
    auto linear = convert(chroma);
    if (!linear.inGamut()) {
        double low = 0.0;
        double high = chroma;
        for (int i = 0; i < 18; ++i) {
            chroma = (low + high) / 2.0;
            (convert(chroma).inGamut() ? low : high) = chroma;
        }
        linear = convert(low);
    }
    const auto encode = [](double v) { return toByte(toGamma(std::clamp(v, 0.0, 1.0))); };
    return {encode(linear.r), encode(linear.g), encode(linear.b)};
}

bool isDark(Color color) {
    return toOklch(color).l < 0.6;
}

Color shiftLightness(Color color, double delta) {
    auto value = toOklch(color);
    value.l = std::clamp(value.l + delta, 0.0, 1.0);
    return fromOklch(value);
}

Color ensureContrast(Color foreground, Color background, double minimum) {
    if (contrast(foreground, background) >= minimum) {
        return foreground;
    }
    const double step = isDark(background) ? 0.01 : -0.01;
    auto value = toOklch(foreground);
    Color best = foreground;
    while ((step > 0 && value.l < 1.0) || (step < 0 && value.l > 0.0)) {
        value.l = std::clamp(value.l + step, 0.0, 1.0);
        best = fromOklch(value);
        if (contrast(best, background) >= minimum) {
            break;
        }
    }
    return best;
}

} // namespace nppthemes
