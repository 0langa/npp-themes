#include "ui/Canvas.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

#include <dwrite_1.h>

#include "ui/Logo.h"

namespace nppthemes {
namespace {

using Microsoft::WRL::ComPtr;

[[nodiscard]] ID2D1Factory* drawingFactory() {
    static const ComPtr<ID2D1Factory> factory = [] {
        ComPtr<ID2D1Factory> created;
        ::D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, created.GetAddressOf());
        return created;
    }();
    return factory.Get();
}

[[nodiscard]] IDWriteFactory* textFactory() {
    static const ComPtr<IDWriteFactory> factory = [] {
        ComPtr<IDWriteFactory> created;
        ::DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                              reinterpret_cast<IUnknown**>(created.GetAddressOf()));
        return created;
    }();
    return factory.Get();
}

[[nodiscard]] const std::wstring& iconFont() {
    static const std::wstring name =
        Canvas::fontExists(L"Segoe Fluent Icons") ? L"Segoe Fluent Icons" : L"Segoe MDL2 Assets";
    return name;
}

[[nodiscard]] D2D1_COLOR_F colorValue(Color c, float alpha) {
    return D2D1::ColorF(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, alpha);
}

[[nodiscard]] D2D1_RECT_F rectValue(const Rect& r) {
    return D2D1::RectF(r.x, r.y, r.right(), r.bottom());
}

[[nodiscard]] D2D1_ROUNDED_RECT roundedValue(const Rect& r, float radius) {
    const float limited = std::min({radius, r.w / 2, r.h / 2});
    return D2D1::RoundedRect(rectValue(r), limited, limited);
}

[[nodiscard]] DWRITE_FONT_WEIGHT weightValue(Weight weight) {
    switch (weight) {
    case Weight::Medium:
        return DWRITE_FONT_WEIGHT_MEDIUM;
    case Weight::Semibold:
        return DWRITE_FONT_WEIGHT_SEMI_BOLD;
    case Weight::Bold:
        return DWRITE_FONT_WEIGHT_BOLD;
    case Weight::Regular:
        break;
    }
    return DWRITE_FONT_WEIGHT_NORMAL;
}

/// The picture of an icon, row by row. Empty when it has none.
[[nodiscard]] std::vector<std::uint32_t> pixelsOf(HICON icon, int size) {
    ICONINFO parts{};
    if (icon == nullptr || !::GetIconInfo(icon, &parts)) {
        return {};
    }
    BITMAPINFO format{};
    format.bmiHeader = {sizeof(BITMAPINFOHEADER), size, -size, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    std::vector<std::uint32_t> pixels(static_cast<std::size_t>(size) * static_cast<std::size_t>(size));
    const HDC screen = ::GetDC(nullptr);
    const int rows = parts.hbmColor == nullptr ? 0
                                               : ::GetDIBits(screen, parts.hbmColor, 0, static_cast<UINT>(size),
                                                             pixels.data(), &format, DIB_RGB_COLORS);
    ::ReleaseDC(nullptr, screen);
    ::DeleteObject(parts.hbmColor);
    ::DeleteObject(parts.hbmMask);
    if (rows != size) {
        return {};
    }
    // Direct2D wants colors that already count only as much as they cover.
    for (auto& pixel : pixels) {
        const std::uint32_t cover = pixel >> 24;
        const auto part = [pixel, cover](int shift) { return ((pixel >> shift & 0xFF) * cover + 127) / 255 << shift; };
        pixel = cover << 24 | part(16) | part(8) | part(0);
    }
    return pixels;
}

} // namespace

Canvas::Canvas() = default;
Canvas::~Canvas() = default;

const std::wstring& Canvas::interfaceFont() {
    static const std::wstring name = fontExists(L"Segoe UI Variable Text") ? L"Segoe UI Variable Text" : L"Segoe UI";
    return name;
}

bool Canvas::fontExists(const std::wstring& family) {
    ComPtr<IDWriteFontCollection> fonts;
    if (textFactory() == nullptr || FAILED(textFactory()->GetSystemFontCollection(&fonts))) {
        return false;
    }
    UINT32 index = 0;
    BOOL exists = FALSE;
    return SUCCEEDED(fonts->FindFamilyName(family.c_str(), &index, &exists)) && exists != FALSE;
}

std::vector<std::wstring> Canvas::fontFamilies() {
    std::vector<std::pair<bool, std::wstring>> found;
    ComPtr<IDWriteFontCollection> fonts;
    if (textFactory() == nullptr || FAILED(textFactory()->GetSystemFontCollection(&fonts))) {
        return {};
    }
    for (UINT32 i = 0; i < fonts->GetFontFamilyCount(); ++i) {
        ComPtr<IDWriteFontFamily> family;
        ComPtr<IDWriteLocalizedStrings> names;
        ComPtr<IDWriteFont> font;
        ComPtr<IDWriteFont1> details;
        if (FAILED(fonts->GetFontFamily(i, &family)) || FAILED(family->GetFamilyNames(&names)) ||
            FAILED(family->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                                DWRITE_FONT_STYLE_NORMAL, &font)) ||
            font->IsSymbolFont()) {
            continue;
        }
        UINT32 index = 0;
        BOOL exists = FALSE;
        if (FAILED(names->FindLocaleName(L"en-us", &index, &exists)) || exists == FALSE) {
            index = 0;
        }
        wchar_t name[LF_FACESIZE * 2]{};
        if (FAILED(names->GetString(index, name, static_cast<UINT32>(std::size(name))))) {
            continue;
        }
        const bool fixed = SUCCEEDED(font.As(&details)) && details->IsMonospacedFont() != FALSE;
        // GDI, and with it Notepad++, cannot use longer names.
        if (std::wstring_view(name).size() < LF_FACESIZE) {
            found.emplace_back(!fixed, name);
        }
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) {
        return a.first != b.first ? a.first < b.first : ::lstrcmpiW(a.second.c_str(), b.second.c_str()) < 0;
    });
    std::vector<std::wstring> result;
    for (auto& entry : found) {
        result.push_back(std::move(entry.second));
    }
    return result;
}

bool Canvas::begin(HDC dc, const RECT& area, float scale) {
    if (drawingFactory() == nullptr || textFactory() == nullptr) {
        return false;
    }
    if (!target_) {
        const auto properties = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
        if (FAILED(drawingFactory()->CreateDCRenderTarget(&properties, &target_)) ||
            FAILED(target_->CreateSolidColorBrush(D2D1::ColorF(0), &brush_))) {
            target_.Reset();
            return false;
        }
    }
    if (FAILED(target_->BindDC(dc, &area))) {
        return false;
    }
    scale_ = scale;
    target_->SetDpi(96.0f * scale, 96.0f * scale);
    target_->BeginDraw();
    target_->SetTransform(D2D1::Matrix3x2F::Identity());
    return true;
}

void Canvas::end() {
    if (target_ && target_->EndDraw() == D2DERR_RECREATE_TARGET) {
        brush_.Reset();
        logo_.Reset();
        target_.Reset();
    }
}

float Canvas::snap(float value) const {
    return std::round(value * scale_) / scale_;
}

Rect Canvas::snap(const Rect& r) const {
    const float x = snap(r.x);
    const float y = snap(r.y);
    return {x, y, snap(r.right()) - x, snap(r.bottom()) - y};
}

ID2D1SolidColorBrush* Canvas::brush(Color color, float alpha) {
    brush_->SetColor(colorValue(color, alpha));
    return brush_.Get();
}

void Canvas::fill(const Rect& rect, Color color, float alpha) {
    target_->FillRectangle(rectValue(rect), brush(color, alpha));
}

void Canvas::fillRounded(const Rect& rect, float radius, Color color, float alpha) {
    target_->FillRoundedRectangle(roundedValue(rect, radius), brush(color, alpha));
}

void Canvas::outline(const Rect& rect, float radius, Color color, float width, float alpha) {
    // Lines are centered on the edge, so they move half their width inwards.
    target_->DrawRoundedRectangle(roundedValue(rect.inset(width / 2), radius), brush(color, alpha), width);
}

void Canvas::fillCircle(Point center, float radius, Color color, float alpha) {
    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(center.x, center.y), radius, radius), brush(color, alpha));
}

void Canvas::outlineCircle(Point center, float radius, Color color, float width, float alpha) {
    const float r = radius - width / 2;
    target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(center.x, center.y), r, r), brush(color, alpha), width);
}

void Canvas::line(Point from, Point to, Color color, float width, float alpha) {
    target_->DrawLine(D2D1::Point2F(from.x, from.y), D2D1::Point2F(to.x, to.y), brush(color, alpha), width);
}

void Canvas::gradient(const Rect& rect, float radius, const std::vector<Color>& stops, bool vertical) {
    std::vector<D2D1_GRADIENT_STOP> values;
    for (std::size_t i = 0; i < stops.size(); ++i) {
        values.push_back({static_cast<float>(i) / static_cast<float>(stops.size() - 1), colorValue(stops[i], 1.0f)});
    }
    ComPtr<ID2D1GradientStopCollection> collection;
    ComPtr<ID2D1LinearGradientBrush> fillBrush;
    if (FAILED(target_->CreateGradientStopCollection(values.data(), static_cast<UINT32>(values.size()), &collection)) ||
        FAILED(target_->CreateLinearGradientBrush(
            D2D1::LinearGradientBrushProperties(D2D1::Point2F(rect.x, rect.y),
                                                vertical ? D2D1::Point2F(rect.x, rect.bottom())
                                                         : D2D1::Point2F(rect.right(), rect.y)),
            collection.Get(), &fillBrush))) {
        return;
    }
    target_->FillRoundedRectangle(roundedValue(rect, radius), fillBrush.Get());
}

void Canvas::fade(const Rect& rect, float radius, Color color, bool vertical) {
    const D2D1_GRADIENT_STOP values[] = {{0.0f, colorValue(color, 0.0f)}, {1.0f, colorValue(color, 1.0f)}};
    ComPtr<ID2D1GradientStopCollection> collection;
    ComPtr<ID2D1LinearGradientBrush> fillBrush;
    if (FAILED(target_->CreateGradientStopCollection(values, 2, &collection)) ||
        FAILED(target_->CreateLinearGradientBrush(
            D2D1::LinearGradientBrushProperties(D2D1::Point2F(rect.x, rect.y),
                                                vertical ? D2D1::Point2F(rect.x, rect.bottom())
                                                         : D2D1::Point2F(rect.right(), rect.y)),
            collection.Get(), &fillBrush))) {
        return;
    }
    target_->FillRoundedRectangle(roundedValue(rect, radius), fillBrush.Get());
}

void Canvas::shadow(const Rect& rect, float radius) {
    constexpr int layers = 8;
    for (int i = layers; i > 0; --i) {
        const float spread = static_cast<float>(i) * 1.5f;
        fillRounded(rect.inset(-spread).moved(0, 2), radius + spread, {0, 0, 0}, 0.022f);
    }
}

IDWriteTextFormat* Canvas::format(const TextLook& look) {
    const std::wstring family(look.family.empty() ? std::wstring_view(interfaceFont()) : look.family);
    const std::wstring key = family + L'|' + std::to_wstring(static_cast<int>(look.size * 4)) + L'|' +
                             std::to_wstring(static_cast<int>(look.weight)) + (look.italic ? L"i" : L"") +
                             (look.wrap ? L"w" : L"") + std::to_wstring(static_cast<int>(look.align));
    auto& entry = formats_[key];
    if (!entry) {
        textFactory()->CreateTextFormat(family.c_str(), nullptr, weightValue(look.weight),
                                        look.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL,
                                        DWRITE_FONT_STRETCH_NORMAL, look.size, L"", &entry);
        if (!entry) {
            return nullptr;
        }
        entry->SetTextAlignment(look.align == Align::Left     ? DWRITE_TEXT_ALIGNMENT_LEADING
                                : look.align == Align::Center ? DWRITE_TEXT_ALIGNMENT_CENTER
                                                              : DWRITE_TEXT_ALIGNMENT_TRAILING);
        entry->SetParagraphAlignment(look.wrap ? DWRITE_PARAGRAPH_ALIGNMENT_NEAR : DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        entry->SetWordWrapping(look.wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
        if (!look.wrap) {
            ComPtr<IDWriteInlineObject> ellipsis;
            const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            if (SUCCEEDED(textFactory()->CreateEllipsisTrimmingSign(entry.Get(), &ellipsis))) {
                entry->SetTrimming(&trimming, ellipsis.Get());
            }
        }
    }
    return entry.Get();
}

ComPtr<IDWriteTextLayout> Canvas::layout(std::wstring_view text, const TextLook& look, float width, float height) {
    ComPtr<IDWriteTextLayout> result;
    if (auto* textFormat = format(look); textFormat != nullptr) {
        textFactory()->CreateTextLayout(text.data(), static_cast<UINT32>(text.size()), textFormat,
                                        std::max(0.0f, width), std::max(0.0f, height), &result);
        if (result && look.underline) {
            result->SetUnderline(TRUE, {0, static_cast<UINT32>(text.size())});
        }
    }
    return result;
}

void Canvas::text(std::wstring_view text, const Rect& rect, const TextLook& look, Color color, float alpha) {
    if (text.empty() || rect.w <= 0) {
        return;
    }
    if (const auto shaped = layout(text, look, rect.w, rect.h)) {
        target_->DrawTextLayout(D2D1::Point2F(rect.x, rect.y), shaped.Get(), brush(color, alpha),
                                D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
}

Size Canvas::measure(std::wstring_view text, const TextLook& look, float maximumWidth) {
    TextLook plain = look;
    plain.align = Align::Left;
    const auto shaped = layout(text, plain, maximumWidth, 10000.0f);
    DWRITE_TEXT_METRICS metrics{};
    if (!shaped || FAILED(shaped->GetMetrics(&metrics))) {
        return {};
    }
    return {std::ceil(metrics.widthIncludingTrailingWhitespace), std::ceil(metrics.height)};
}

float Canvas::advance(std::wstring_view text, const TextLook& look) {
    TextLook plain = look;
    plain.align = Align::Left;
    const auto shaped = layout(text, plain, 100000.0f, 1000.0f);
    DWRITE_TEXT_METRICS metrics{};
    return shaped && SUCCEEDED(shaped->GetMetrics(&metrics)) ? metrics.widthIncludingTrailingWhitespace : 0.0f;
}

void Canvas::icon(wchar_t symbol, const Rect& rect, float size, Color color, float alpha) {
    TextLook look;
    look.size = size;
    look.align = Align::Center;
    look.family = iconFont();
    if (const auto shaped = layout({&symbol, 1}, look, rect.w, rect.h)) {
        // ClearType gives thin upright lines colored edges.
        target_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        target_->DrawTextLayout(D2D1::Point2F(rect.x, rect.y), shaped.Get(), brush(color, alpha));
        target_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_DEFAULT);
    }
}

bool Canvas::logo(const Rect& rect) {
    const int size = static_cast<int>(std::lround(rect.w * scale_));
    if (!logo_ || logo_->GetPixelSize().width != static_cast<UINT32>(size)) {
        logo_.Reset();
        const HICON icon = loadLogo(size);
        const auto pixels = pixelsOf(icon, size);
        ::DestroyIcon(icon);
        if (pixels.empty() ||
            FAILED(target_->CreateBitmap(
                D2D1::SizeU(static_cast<UINT32>(size), static_cast<UINT32>(size)), pixels.data(),
                static_cast<UINT32>(size) * 4,
                D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
                &logo_))) {
            return false;
        }
    }
    target_->DrawBitmap(logo_.Get(), rectValue(snap(rect)));
    return true;
}

void Canvas::pushClip(const Rect& rect) {
    target_->PushAxisAlignedClip(rectValue(snap(rect)), D2D1_ANTIALIAS_MODE_ALIASED);
}

void Canvas::popClip() {
    target_->PopAxisAlignedClip();
}

void Canvas::pushRoundedClip(const Rect& rect, float radius) {
    ComPtr<ID2D1RoundedRectangleGeometry> shape;
    drawingFactory()->CreateRoundedRectangleGeometry(roundedValue(rect, radius), &shape);
    target_->PushLayer(D2D1::LayerParameters(rectValue(rect), shape.Get()), nullptr);
}

void Canvas::popRoundedClip() {
    target_->PopLayer();
}

BackBuffer::~BackBuffer() {
    release();
}

void BackBuffer::release() {
    if (dc_ != nullptr) {
        ::SelectObject(dc_, previous_);
        ::DeleteObject(bitmap_);
        ::DeleteDC(dc_);
        dc_ = nullptr;
    }
}

HDC BackBuffer::prepare(HDC reference, int width, int height) {
    if (dc_ != nullptr && width == width_ && height == height_) {
        return dc_;
    }
    release();
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = std::max(1, width);
    info.bmiHeader.biHeight = -std::max(1, height);
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    dc_ = ::CreateCompatibleDC(reference);
    bitmap_ = ::CreateDIBSection(dc_, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bitmap_ == nullptr) {
        ::DeleteDC(dc_);
        dc_ = nullptr;
        return nullptr;
    }
    previous_ = ::SelectObject(dc_, bitmap_);
    pixels_ = static_cast<std::uint32_t*>(bits);
    width_ = width;
    height_ = height;
    return dc_;
}

} // namespace nppthemes
