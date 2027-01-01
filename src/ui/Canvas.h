#pragma once

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <windows.h>

#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include "core/Color.h"
#include "ui/Geometry.h"

namespace nppthemes {

enum class Align : std::uint8_t { Left, Center, Right };
enum class Weight : std::uint8_t { Regular, Medium, Semibold, Bold };

struct TextLook {
    float size{13.0f};
    Weight weight{Weight::Regular};
    Align align{Align::Left};
    bool wrap{};
    bool italic{};
    bool underline{};
    /// Empty for the interface font.
    std::wstring_view family{};
};

/// Draws shapes and text smoothly into a device context. All measures are device-independent pixels.
class Canvas {
  public:
    Canvas();
    ~Canvas();
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;

    /// Starts drawing into `area` (device pixels) of `dc`. `scale` is 1 at 96 dpi.
    bool begin(HDC dc, const RECT& area, float scale);
    void end();

    [[nodiscard]] float scale() const {
        return scale_;
    }
    /// Rounds a position to whole device pixels, so that thin lines stay sharp.
    [[nodiscard]] float snap(float value) const;
    [[nodiscard]] Rect snap(const Rect& rect) const;

    void fill(const Rect& rect, Color color, float alpha = 1.0f);
    void fillRounded(const Rect& rect, float radius, Color color, float alpha = 1.0f);
    void outline(const Rect& rect, float radius, Color color, float width = 1.0f, float alpha = 1.0f);
    void fillCircle(Point center, float radius, Color color, float alpha = 1.0f);
    void outlineCircle(Point center, float radius, Color color, float width = 1.0f, float alpha = 1.0f);
    void line(Point from, Point to, Color color, float width = 1.0f, float alpha = 1.0f);
    void gradient(const Rect& rect, float radius, const std::vector<Color>& stops, bool vertical);
    /// A gradient from transparent to `color`.
    void fade(const Rect& rect, float radius, Color color, bool vertical);
    void shadow(const Rect& rect, float radius);

    void text(std::wstring_view text, const Rect& rect, const TextLook& look, Color color, float alpha = 1.0f);
    [[nodiscard]] Size measure(std::wstring_view text, const TextLook& look, float maximumWidth = 10000.0f);
    /// The exact distance the text moves the pen, for putting pieces of text next to each other.
    [[nodiscard]] float advance(std::wstring_view text, const TextLook& look);
    /// A symbol of the Windows icon font.
    void icon(wchar_t symbol, const Rect& rect, float size, Color color, float alpha = 1.0f);
    /// The logo of the plugin, in the size that needs no scaling. False when there is none.
    bool logo(const Rect& rect);

    void pushClip(const Rect& rect);
    void popClip();
    void pushRoundedClip(const Rect& rect, float radius);
    void popRoundedClip();

    [[nodiscard]] static const std::wstring& interfaceFont();
    [[nodiscard]] static bool fontExists(const std::wstring& family);
    /// The installed fonts. Those with letters of equal width come first.
    [[nodiscard]] static std::vector<std::wstring> fontFamilies();

  private:
    [[nodiscard]] ID2D1SolidColorBrush* brush(Color color, float alpha);
    [[nodiscard]] IDWriteTextFormat* format(const TextLook& look);
    [[nodiscard]] Microsoft::WRL::ComPtr<IDWriteTextLayout> layout(std::wstring_view text, const TextLook& look,
                                                                   float width, float height);

    Microsoft::WRL::ComPtr<ID2D1DCRenderTarget> target_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush_;
    std::map<std::wstring, Microsoft::WRL::ComPtr<IDWriteTextFormat>> formats_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> logo_;
    float scale_{1.0f};
};

/// An off-screen bitmap to draw into without flicker.
class BackBuffer {
  public:
    BackBuffer() = default;
    ~BackBuffer();
    BackBuffer(const BackBuffer&) = delete;
    BackBuffer& operator=(const BackBuffer&) = delete;

    [[nodiscard]] HDC prepare(HDC reference, int width, int height);
    [[nodiscard]] const std::uint32_t* pixels() const {
        return pixels_;
    }
    [[nodiscard]] int width() const {
        return width_;
    }
    [[nodiscard]] int height() const {
        return height_;
    }

  private:
    void release();

    HDC dc_{};
    HBITMAP bitmap_{};
    HGDIOBJ previous_{};
    std::uint32_t* pixels_{};
    int width_{};
    int height_{};
};

/// Symbols of "Segoe Fluent Icons" and "Segoe MDL2 Assets".
namespace symbol {
inline constexpr wchar_t check = L'\uE73E';
inline constexpr wchar_t chevronDown = L'\uE70D';
inline constexpr wchar_t chevronRight = L'\uE76C';
inline constexpr wchar_t search = L'\uE721';
inline constexpr wchar_t close = L'\uE8BB';
inline constexpr wchar_t minimize = L'\uE921';
inline constexpr wchar_t maximize = L'\uE922';
inline constexpr wchar_t restore = L'\uE923';
inline constexpr wchar_t add = L'\uE710';
inline constexpr wchar_t cancel = L'\uE711';
inline constexpr wchar_t more = L'\uE712';
inline constexpr wchar_t star = L'\uE734';
inline constexpr wchar_t starFilled = L'\uE735';
inline constexpr wchar_t palette = L'\uE790';
inline constexpr wchar_t font = L'\uE8D2';
inline constexpr wchar_t window = L'\uE737';
inline constexpr wchar_t tabs = L'\uE7C4';
inline constexpr wchar_t clock = L'\uE823';
inline constexpr wchar_t info = L'\uE946';
inline constexpr wchar_t gallery = L'\uE8B9';
inline constexpr wchar_t layers = L'\uE81E';
inline constexpr wchar_t import = L'\uE8B5';
inline constexpr wchar_t exportFile = L'\uEDE1';
inline constexpr wchar_t saveAs = L'\uE792';
inline constexpr wchar_t undo = L'\uE7A7';
inline constexpr wchar_t trash = L'\uE74D';
inline constexpr wchar_t edit = L'\uE70F';
inline constexpr wchar_t copy = L'\uE8C8';
inline constexpr wchar_t eyedropper = L'\uEF3C';
inline constexpr wchar_t sun = L'\uE706';
inline constexpr wchar_t moon = L'\uE708';
inline constexpr wchar_t warning = L'\uE7BA';
inline constexpr wchar_t folder = L'\uE8B7';
inline constexpr wchar_t refresh = L'\uE72C';
inline constexpr wchar_t bullet = L'\uE915';
inline constexpr wchar_t link = L'\uE8A7';
inline constexpr wchar_t settings = L'\uE713';
inline constexpr wchar_t menu = L'\uE700';
} // namespace symbol

} // namespace nppthemes
