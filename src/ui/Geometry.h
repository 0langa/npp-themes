#pragma once

#include <algorithm>

namespace nppthemes {

struct Size {
    float w{};
    float h{};
};

struct Point {
    float x{};
    float y{};
};

/// A rectangle in device-independent pixels.
struct Rect {
    float x{};
    float y{};
    float w{};
    float h{};

    [[nodiscard]] constexpr float right() const {
        return x + w;
    }
    [[nodiscard]] constexpr float bottom() const {
        return y + h;
    }
    [[nodiscard]] constexpr Point center() const {
        return {x + w / 2, y + h / 2};
    }
    [[nodiscard]] constexpr bool contains(Point p) const {
        return p.x >= x && p.x < right() && p.y >= y && p.y < bottom();
    }
    [[nodiscard]] constexpr bool overlaps(const Rect& other) const {
        return x < other.right() && other.x < right() && y < other.bottom() && other.y < bottom();
    }
    /// The part inside another rectangle, without width or height when there is none.
    [[nodiscard]] constexpr Rect clippedTo(const Rect& other) const {
        const float left = std::max(x, other.x);
        const float top = std::max(y, other.y);
        return {left, top, std::max(0.0f, std::min(right(), other.right()) - left),
                std::max(0.0f, std::min(bottom(), other.bottom()) - top)};
    }
    [[nodiscard]] constexpr bool empty() const {
        return w <= 0 || h <= 0;
    }
    [[nodiscard]] constexpr Rect inset(float dx, float dy) const {
        return {x + dx, y + dy, w - 2 * dx, h - 2 * dy};
    }
    [[nodiscard]] constexpr Rect inset(float d) const {
        return inset(d, d);
    }
    [[nodiscard]] constexpr Rect moved(float dx, float dy) const {
        return {x + dx, y + dy, w, h};
    }
    [[nodiscard]] constexpr Rect leftPart(float width) const {
        return {x, y, std::min(width, w), h};
    }
    [[nodiscard]] constexpr Rect rightPart(float width) const {
        return {right() - std::min(width, w), y, std::min(width, w), h};
    }
    [[nodiscard]] constexpr Rect topPart(float height) const {
        return {x, y, w, std::min(height, h)};
    }
    /// A rectangle of the given size in the middle.
    [[nodiscard]] constexpr Rect centered(float width, float height) const {
        return {x + (w - width) / 2, y + (h - height) / 2, width, height};
    }
};

} // namespace nppthemes
