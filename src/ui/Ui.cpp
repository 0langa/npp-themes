#include "ui/Ui.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <utility>

#include "core/Files.h"

namespace nppthemes {
namespace {

constexpr float radius = 6.0f;
constexpr float rowPadding = 16.0f;
constexpr float listItemHeight = 32.0f;
constexpr int listItemsShown = 10;

const TextLook labelLook{.size = 13.5f};
const TextLook hintLook{.size = 12.0f};
const TextLook valueLook{.size = 13.0f, .align = Align::Right};
const TextLook buttonLook{.size = 13.0f, .align = Align::Center};

[[nodiscard]] std::wstring lower(std::wstring_view text) {
    std::wstring result(text);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return result;
}

[[nodiscard]] std::wstring widen(std::string_view text) {
    return {text.begin(), text.end()};
}

[[nodiscard]] Color readableOn(Color background) {
    // On medium colors such as a clear blue, white looks right although black has a little more contrast.
    const double white = contrast(rgb(0xffffff), background);
    return white >= 3.5 || white >= contrast(rgb(0x101010), background) ? rgb(0xffffff) : rgb(0x101010);
}

} // namespace

UiColors UiColors::from(const Palette& palette) {
    UiColors c;
    c.dark = palette.dark;
    c.background = palette[Slot::Background];
    c.sidebar = palette[Slot::Window];
    c.text = ensureContrast(palette[Slot::Foreground], c.background, 7.0);
    c.muted = ensureContrast(mix(c.text, c.background, 0.38), c.background, 4.5);
    c.disabled = mix(c.text, c.background, 0.6);
    c.surface = mix(c.background, c.text, palette.dark ? 0.045 : 0.035);
    c.surfaceHover = mix(c.background, c.text, palette.dark ? 0.085 : 0.07);
    c.border = mix(c.background, c.text, palette.dark ? 0.13 : 0.14);
    c.accent = ensureContrast(palette[Slot::Accent], c.background, 3.0);
    c.onAccent = readableOn(c.accent);
    c.danger = ensureContrast(palette[Role::Error].color, c.background, 4.0);
    return c;
}

// ---- Frame ---------------------------------------------------------------------------------------------------------

WidgetId Ui::id(std::string_view key) const {
    WidgetId hash = 2166136261u;
    for (const char c : key) {
        hash = (hash ^ static_cast<unsigned char>(c)) * 16777619u;
    }
    return hash == 0 ? 1 : hash;
}

void Ui::begin(Canvas& canvas, Size size, const UiColors& colors, const Input& input, double time) {
    canvas_ = &canvas;
    size_ = size;
    colors_ = colors;
    input_ = input;
    outer_ = input;
    lastTime_ = time_ == 0.0 ? time : time_;
    time_ = time;
    animating_ = false;
    handCursor_ = false;
    textCursor_ = false;

    if (input.pressed) {
        keyboardUsed_ = false;
    }
    if (popup_ != 0) {
        if (input.key == VK_ESCAPE) {
            popup_ = 0;
            outer_.key = 0;
        }
        // Whatever lies below an open popup does not react.
        input_ = {};
    } else if (input.key == VK_TAB) {
        keyboardUsed_ = true;
        moveFocus(input.shift ? -1 : 1);
        input_.key = 0;
    } else if (input.key != 0) {
        keyboardUsed_ = true;
    }
    widgets_.clear();
    popupContent_.reset();
    pendingSection_.clear();
    textEditDrawn_ = false;
    nameRowShown_ = false;
    clip_ = {0, 0, size.w, size.h};
    scroll_ = 0;
    setColumn(clip_);
}

bool Ui::end() {
    if (popup_ != 0 && !popupContent_) {
        popup_ = 0; // the widget it belonged to is gone
    }
    if (popup_ != 0) {
        input_ = outer_;
        if (popupFresh_) {
            input_.key = 0; // it has opened the popup
        }
        clip_ = {0, 0, size_.w, size_.h};
        const Popup content = *popupContent_;
        canvas_->shadow(content.area, radius);
        canvas_->fillRounded(content.area, radius, mix(colors_.background, colors_.text, colors_.dark ? 0.07 : 0.01));
        canvas_->outline(content.area, radius, mix(colors_.background, colors_.text, 0.2));
        content.draw(content.area);
        if (outer_.pressed && !popupFresh_ && !content.area.contains(outer_.mouse)) {
            popup_ = 0;
            textEdit_.reset();
        }
        popupFresh_ = false;
    }
    if (textEdit_ && !textEditDrawn_) {
        textEdit_.reset(); // its field is no longer on display
    }
    canceledText_ = 0;
    if (!nameRowShown_) {
        nameRow_ = 0;
    }
    if (outer_.released) {
        active_ = 0;
        pickerDrag_ = 0;
    }
    if (outer_.pressed && active_ == 0 && popup_ == 0) {
        focused_ = 0;
    }
    action_.reset();
    return animating_;
}

void Ui::moveFocus(int direction) {
    std::vector<const WidgetInfo*> order;
    for (const auto& widget : widgets_) {
        if (widget.enabled && widget.focusable) {
            order.push_back(&widget);
        }
    }
    if (order.empty()) {
        return;
    }
    const auto current =
        std::find_if(order.begin(), order.end(), [this](const WidgetInfo* widget) { return widget->id == focused_; });
    const auto count = static_cast<int>(order.size());
    const int index = current == order.end() ? (direction > 0 ? 0 : count - 1)
                                             : (static_cast<int>(current - order.begin()) + direction + count) % count;
    const WidgetInfo& next = *order[static_cast<std::size_t>(index)];
    focused_ = next.id;
    bringIntoView(next.area);
}

void Ui::bringIntoView(const Rect& area) {
    const auto scroll = scrolls_.find(scroll_);
    if (scroll == scrolls_.end() || area.x < scrollView_.x) {
        return;
    }
    float& target = scroll->second.target;
    const Rect there = area.moved(0, scrolled_ - target); // the page may still be on its way
    if (there.y < scrollView_.y + 12) {
        target += there.y - scrollView_.y - 60;
        drawAgain();
    } else if (there.bottom() > scrollView_.bottom() - 12) {
        target += there.bottom() - scrollView_.bottom() + 60;
        drawAgain();
    }
}

float Ui::animate(WidgetId key, float target, float seconds) {
    const auto [entry, added] = animations_.try_emplace(key, target);
    if (added || entry->second == target) {
        entry->second = target;
        return target;
    }
    BOOL wanted = TRUE;
    ::SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &wanted, 0);
    const auto step = static_cast<float>(std::min(0.05, time_ - lastTime_)) / seconds;
    if (wanted == FALSE || std::fabs(target - entry->second) <= step) {
        entry->second = target;
    } else {
        entry->second += target > entry->second ? step : -step;
        animating_ = true;
    }
    return entry->second;
}

Ui::Interaction Ui::interact(WidgetId key, const Rect& area, bool enabled) {
    Interaction result;
    const bool inside = area.contains(input_.mouse) && clip_.contains(input_.mouse);
    result.hot = enabled && inside && (active_ == 0 || active_ == key);
    if (result.hot && input_.pressed) {
        active_ = key;
        focused_ = key;
    }
    result.active = active_ == key;
    if (result.active && input_.released) {
        result.clicked = result.hot;
    }
    if (enabled && action_ && action_->id == key) {
        if (popup_ == 0) {
            bringIntoView(area);
        }
        if (action_->onlyFocus) {
            focused_ = key;
            keyboardUsed_ = true;
            action_.reset();
        } else if (!action_->number && !action_->text) {
            result.clicked = true;
            action_.reset();
        }
    }
    result.focused = focused_ == key;
    if (enabled && result.focused && (input_.key == VK_RETURN || input_.key == VK_SPACE)) {
        result.clicked = true;
        input_.key = 0;
    }
    if (result.clicked) {
        drawAgain();
    }
    handCursor_ = handCursor_ || result.hot;
    return result;
}

WidgetInfo& Ui::describe(WidgetId key, WidgetRole role, const Rect& area, std::wstring_view name) {
    WidgetInfo info;
    info.id = key;
    info.role = role;
    info.area = area;
    info.shown = area.clippedTo(clip_);
    info.name = name;
    widgets_.push_back(std::move(info));
    return widgets_.back();
}

void Ui::explain(std::size_t count, std::wstring_view label, std::wstring_view hint) {
    std::wstring help(label);
    if (!label.empty() && !hint.empty()) {
        help += L". ";
    }
    help += hint;
    for (auto widget = widgets_.end() - static_cast<std::ptrdiff_t>(count); widget != widgets_.end(); ++widget) {
        widget->help = help;
    }
}

void Ui::focusRing(const Rect& area, float cornerRadius, bool focused) {
    if (focused && keyboardUsed_) {
        canvas_->outline(area.inset(-3), cornerRadius + 3, colors_.accent, 2);
    }
}

Ui::Contact Ui::contact(std::string_view key, const Rect& area, WidgetRole role, std::wstring_view name, bool on) {
    const WidgetId widget = id(key);
    const Interaction state = interact(widget, area);
    describe(widget, role, area, name).on = on;
    focusRing(area, radius, state.focused);
    return {state.clicked, state.hot, state.focused, animate(widget, state.hot ? 1.0f : 0.0f)};
}

// ---- Layout --------------------------------------------------------------------------------------------------------

void Ui::setColumn(const Rect& area) {
    column_ = area;
}

Rect Ui::take(float height, float after) {
    const Rect area{column_.x, column_.y, column_.w, height};
    column_.y += height + after;
    return area;
}

void Ui::beginScroll(WidgetId key, const Rect& viewport, float padding) {
    scroll_ = key;
    scrollView_ = viewport;
    Scroll& scroll = scrolls_[key];
    const float limit = std::max(0.0f, scroll.content - viewport.h);
    if (viewport.contains(input_.mouse) && input_.wheel != 0) {
        scroll.target -= input_.wheel * 96.0f;
    }
    scroll.target = std::clamp(scroll.target, 0.0f, limit);
    const float distance = scroll.target - scroll.offset;
    if (std::fabs(distance) < 0.5f) {
        scroll.offset = scroll.target;
    } else {
        const auto part = static_cast<float>(1.0 - std::exp(-(time_ - lastTime_) * 22.0));
        scroll.offset += distance * std::clamp(part, 0.12f, 1.0f);
        animating_ = true;
    }
    canvas_->pushClip(viewport);
    clip_ = viewport;
    scrolled_ = canvas_->snap(scroll.offset);
    scrollStart_ = viewport.y + padding - scrolled_;
    setColumn({viewport.x + padding, scrollStart_, viewport.w - 2 * padding, 0});
}

void Ui::endScroll() {
    Scroll& scroll = scrolls_[scroll_];
    scroll.content = column_.y - scrollStart_ + 48.0f;
    const Rect& view = scrollView_;
    const float range = std::max(0.0f, scroll.content - view.h);

    // The page gets the keys that no widget on it has taken.
    float target = scroll.target;
    switch (textEdit_ ? 0 : input_.key) {
    case VK_UP:
        target -= rowHeight + gap;
        break;
    case VK_DOWN:
        target += rowHeight + gap;
        break;
    case VK_PRIOR:
        target -= view.h * 0.85f;
        break;
    case VK_NEXT:
        target += view.h * 0.85f;
        break;
    case VK_HOME:
        target = 0;
        break;
    case VK_END:
        target = range;
        break;
    default:
        break;
    }
    target = std::clamp(target, 0.0f, range);
    if (target != scroll.target) {
        scroll.target = target;
        drawAgain();
    }

    if (range > 1) {
        const float length = std::max(36.0f, view.h * view.h / scroll.content);
        const float travel = view.h - length - 8;
        const Rect lane = view.rightPart(14);
        const WidgetId bar = scroll_ + 1;
        const Rect thumb{view.right() - 10, view.y + 4 + travel * scroll.offset / range, 6, length};
        const Interaction state = interact(bar, lane);
        if (state.active && input_.down) {
            const float at = (input_.mouse.y - view.y - 4 - length / 2) / travel;
            scroll.target = scroll.offset = std::clamp(at, 0.0f, 1.0f) * range;
        }
        const float hover = animate(bar, state.hot || state.active ? 1.0f : 0.0f);
        const float width = 3.0f + 3.0f * hover;
        canvas_->fillRounded({thumb.right() - width, thumb.y, width, thumb.h}, width / 2, colors_.text,
                             0.22f + 0.2f * hover);
    }
    canvas_->popClip();
    clip_ = {0, 0, size_.w, size_.h};
}

// ---- Search --------------------------------------------------------------------------------------------------------

void Ui::setSearch(std::wstring words) {
    search_ = lower(words);
}

bool Ui::matches(std::wstring_view label, std::wstring_view hint) const {
    if (search_.empty()) {
        return true;
    }
    const std::wstring text = lower(label) + L' ' + lower(hint);
    std::size_t from = 0;
    while (from < search_.size()) {
        const auto space = search_.find(L' ', from);
        const auto word = search_.substr(from, space - from);
        if (!word.empty() && text.find(word) == std::wstring::npos) {
            return false;
        }
        if (space == std::wstring::npos) {
            break;
        }
        from = space + 1;
    }
    return true;
}

// ---- Text ----------------------------------------------------------------------------------------------------------

void Ui::heading(std::wstring_view text) {
    const Rect area = take(34, 10);
    canvas_->text(text, area, {.size = 24.0f, .weight = Weight::Semibold}, colors_.text);
    describe(id("heading"), WidgetRole::Heading, area, text).focusable = false;
}

void Ui::section(std::wstring_view text) {
    pendingSection_ = text; // drawn with the first row that follows
}

void Ui::title(std::wstring_view text) {
    pendingSection_.clear();
    space(10);
    const Rect area = take(26, 6);
    canvas_->text(text, area, {.size = 14.0f, .weight = Weight::Semibold}, colors_.text);
    describe(id("title") + static_cast<WidgetId>(widgets_.size()), WidgetRole::Heading, area, text).focusable = false;
}

void Ui::paragraph(std::wstring_view text, float size) {
    const TextLook look{.size = size, .wrap = true};
    const float height = canvas_->measure(text, look, column_.w).h;
    const Rect area = take(height, 12);
    canvas_->text(text, area, look, colors_.muted);
    describe(id("text") + static_cast<WidgetId>(widgets_.size()), WidgetRole::Text, area, text).focusable = false;
}

void Ui::logoRow(std::wstring_view name, std::wstring_view details) {
    constexpr float size = 48;
    const Rect area = take(size + 2 * rowPadding);
    canvas_->fillRounded(area, radius, colors_.surface);
    canvas_->outline(area, radius, colors_.border, 1.0f, 0.6f);
    const Rect picture{area.x + rowPadding, area.y + rowPadding, size, size};
    const float left = canvas_->logo(picture) ? picture.right() + rowPadding : picture.x;
    const Rect text{left, picture.y, area.right() - rowPadding - left, size};
    canvas_->text(name, {text.x, text.y + 1, text.w, 26}, {.size = 18.0f, .weight = Weight::Semibold}, colors_.text);
    canvas_->text(details, {text.x, text.y + 27, text.w, 18}, hintLook, colors_.muted);
    describe(id("logo"), WidgetRole::Text, area, std::wstring(name) + L", " + std::wstring(details)).focusable = false;
}

// ---- Buttons -------------------------------------------------------------------------------------------------------

bool Ui::button(std::string_view key, const Rect& area, std::wstring_view text, ButtonLook look, wchar_t symbol,
                bool enabled) {
    const WidgetId widget = id(key);
    const Interaction state = interact(widget, area, enabled);
    const float hover = animate(widget, state.hot ? 1.0f : 0.0f);
    Color fill = mix(colors_.surface, colors_.surfaceHover, hover);
    Color ink = enabled ? colors_.text : colors_.disabled;
    if (look == ButtonLook::Primary && enabled) {
        fill = mix(colors_.accent, colors_.text, hover * 0.14);
        ink = readableOn(fill);
    } else if (look == ButtonLook::Danger && enabled) {
        ink = colors_.danger;
    }
    if (look != ButtonLook::Quiet || hover > 0) {
        canvas_->fillRounded(area, radius, fill, look == ButtonLook::Quiet ? hover : 1.0f);
    }
    if (look == ButtonLook::Normal || look == ButtonLook::Danger) {
        canvas_->outline(area, radius, colors_.border);
    }
    const float push = state.active && state.hot ? 0.75f : 1.0f;
    if (symbol != 0) {
        const float textWidth = text.empty() ? 0 : canvas_->measure(text, buttonLook).w + 8;
        const float x = area.x + (area.w - 16 - textWidth) / 2;
        canvas_->icon(symbol, {x, area.y, 16, area.h}, 13, ink, push);
        TextLook left = buttonLook;
        left.align = Align::Left;
        canvas_->text(text, {x + 24, area.y, textWidth, area.h}, left, ink, push);
    } else {
        canvas_->text(text, area, buttonLook, ink, push);
    }
    describe(widget, WidgetRole::Button, area, text).enabled = enabled;
    focusRing(area, radius, state.focused);
    return state.clicked;
}

bool Ui::iconButton(std::string_view key, const Rect& area, wchar_t symbol, std::wstring_view name, bool on) {
    const Contact state = contact(key, area, WidgetRole::Button, name, on);
    if (state.hover > 0) {
        canvas_->fillRounded(area, radius, colors_.surfaceHover, state.hover);
    }
    canvas_->icon(symbol, area, 14, on ? colors_.accent : colors_.muted);
    return state.clicked;
}

bool Ui::navigation(std::string_view key, const Rect& area, std::wstring_view text, wchar_t symbol, bool selected) {
    const Contact state = contact(key, area, WidgetRole::Tab, text, selected);
    const float strength = std::max(selected ? 1.0f : 0.0f, state.hover * 0.6f);
    canvas_->fillRounded(area, radius, mix(colors_.sidebar, colors_.text, 0.1), strength);
    const float bar = animate(id(key) + 7, selected ? 1.0f : 0.0f, 0.16f);
    if (bar > 0) {
        const float height = 16 * bar;
        canvas_->fillRounded({area.x, area.center().y - height / 2, 3, height}, 1.5f, colors_.accent);
    }
    const Color ink = ensureContrast(selected ? colors_.text : colors_.muted, colors_.sidebar, 4.5);
    canvas_->icon(symbol, {area.x + 12, area.y, 18, area.h}, 15,
                  selected ? ensureContrast(colors_.accent, colors_.sidebar, 3.0) : ink);
    canvas_->text(text, {area.x + 42, area.y, area.w - 46, area.h},
                  {.size = 13.5f, .weight = selected ? Weight::Semibold : Weight::Regular}, ink);
    return state.clicked;
}

float Ui::segmentsWidth(std::span<const std::wstring_view> texts) {
    float width = 4;
    for (const auto text : texts) {
        width += canvas_->measure(text, buttonLook).w + 24;
    }
    return width;
}

bool Ui::segments(std::string_view key, const Rect& area, std::span<const std::wstring_view> texts, int& selected) {
    float total = 0;
    std::vector<float> widths;
    for (const auto text : texts) {
        widths.push_back(canvas_->measure(text, buttonLook).w + 24);
        total += widths.back();
    }
    const float stretch = total + 4 > area.w ? (area.w - 4) / total : 1.0f;
    const Rect frame = area.rightPart(total * stretch + 4).centered(total * stretch + 4, 32);
    canvas_->fillRounded(frame, radius, mix(colors_.background, colors_.text, colors_.dark ? 0.02 : 0.05));
    canvas_->outline(frame, radius, colors_.border);
    bool changed = false;
    float x = frame.x + 2;
    for (std::size_t i = 0; i < texts.size(); ++i) {
        const Rect part{x, frame.y + 2, widths[i] * stretch, frame.h - 4};
        x += part.w;
        const std::string partKey = std::string(key) + "#" + std::to_string(i);
        const bool on = selected == static_cast<int>(i);
        const Contact state = contact(partKey, part, WidgetRole::Choice, texts[i], on);
        if (on) {
            canvas_->fillRounded(part, radius - 2, colors_.accent);
        } else if (state.hover > 0) {
            canvas_->fillRounded(part, radius - 2, colors_.surfaceHover, state.hover);
        }
        canvas_->text(texts[i], part.inset(4, 0), {.size = 12.5f, .align = Align::Center},
                      on ? colors_.onAccent : colors_.text);
        if (state.focused && (input_.key == VK_LEFT || input_.key == VK_RIGHT)) {
            const int next = std::clamp(static_cast<int>(i) + (input_.key == VK_RIGHT ? 1 : -1), 0,
                                        static_cast<int>(texts.size()) - 1);
            input_.key = 0;
            focused_ = id(std::string(key) + "#" + std::to_string(next));
            changed = changed || next != selected;
            selected = next;
        }
        if (state.clicked && !on) {
            selected = static_cast<int>(i);
            changed = true;
        }
    }
    return changed;
}

// ---- Rows ----------------------------------------------------------------------------------------------------------

Rect Ui::rowBack(WidgetId key, std::wstring_view label, std::wstring_view hint, float controlWidth, bool enabled) {
    if (!pendingSection_.empty()) {
        space(14);
        const Rect title = take(26, 4);
        canvas_->text(pendingSection_, title, {.size = 14.0f, .weight = Weight::Semibold}, colors_.text);
        describe(key + 3, WidgetRole::Heading, title, pendingSection_).focusable = false;
        pendingSection_.clear();
    }
    const Rect area = take(rowHeight);
    if (!visible(area)) {
        return area;
    }
    const bool under = area.contains(input_.mouse) && clip_.contains(input_.mouse);
    const float hover = animate(key + 5, under ? 1.0f : 0.0f);
    canvas_->fillRounded(area, radius, mix(colors_.surface, colors_.surfaceHover, hover * 0.5));
    canvas_->outline(area, radius, colors_.border, 1.0f, 0.6f);
    const Rect text{area.x + rowPadding, area.y, area.w - controlWidth - 3 * rowPadding, area.h};
    const Color ink = enabled ? colors_.text : colors_.disabled;
    if (hint.empty()) {
        canvas_->text(label, text, labelLook, ink);
    } else {
        canvas_->text(label, {text.x, text.y + 9, text.w, 20}, labelLook, ink);
        canvas_->text(hint, {text.x, text.y + 28, text.w, 18}, hintLook, enabled ? colors_.muted : colors_.disabled);
    }
    return area;
}

void Ui::drawToggle(const Rect& area, WidgetId key, bool on, bool enabled) {
    const float position = animate(key + 1, on ? 1.0f : 0.0f, 0.14f);
    const Color off = mix(colors_.background, colors_.text, 0.1);
    const float alpha = enabled ? 1.0f : 0.4f;
    canvas_->fillRounded(area, area.h / 2, mix(off, colors_.accent, position), alpha);
    if (position < 1) {
        canvas_->outline(area, area.h / 2, colors_.muted, 1.2f, (1 - position) * alpha);
    }
    const float knob = area.h / 2 - 4;
    canvas_->fillCircle({area.x + area.h / 2 + position * (area.w - area.h), area.center().y}, knob,
                        mix(colors_.muted, colors_.onAccent, position), alpha);
}

bool Ui::toggleRow(std::string_view key, std::wstring_view label, std::wstring_view hint, bool& value, bool enabled) {
    if (!matches(label, hint)) {
        return false;
    }
    const WidgetId widget = id(key);
    const Rect area = rowBack(widget, label, hint, 44, enabled);
    const Interaction state = interact(widget, area, enabled);
    auto& description = describe(widget, WidgetRole::Toggle, area, label);
    description.help = hint;
    description.on = value;
    description.enabled = enabled;
    if (visible(area)) {
        drawToggle(area.inset(rowPadding, 0).rightPart(40).centered(40, 20), widget, value, enabled);
        focusRing(area.inset(3), radius, state.focused);
    }
    if (state.clicked) {
        value = !value;
    }
    return state.clicked;
}

bool Ui::segmentRow(std::string_view key, std::wstring_view label, std::wstring_view hint,
                    std::span<const std::wstring_view> texts, int& selected) {
    std::wstring all(hint);
    for (const auto text : texts) {
        all += L' ';
        all += text;
    }
    if (!matches(label, all)) {
        return false;
    }
    const float width = std::min(segmentsWidth(texts), column_.w * 0.62f);
    const Rect area = rowBack(id(key), label, hint, width, true);
    const bool changed = segments(key, area.inset(rowPadding, 0).rightPart(width), texts, selected);
    explain(texts.size(), label, hint);
    return changed;
}

bool Ui::slide(WidgetId widget, const Rect& track, const Rect& reach, int& value, int minimum, int maximum, int step,
               Interaction& state) {
    state = interact(widget, reach);
    const auto limited = [&](int wanted) {
        return std::clamp(minimum + (wanted - minimum + step / 2) / step * step, minimum, maximum);
    };
    const int before = value;
    if (state.active && input_.down) {
        const float part = std::clamp((input_.mouse.x - track.x) / track.w, 0.0f, 1.0f);
        value = limited(minimum + static_cast<int>(std::lround(part * static_cast<float>(maximum - minimum))));
    }
    if (state.focused) {
        const int key = std::exchange(input_.key, 0);
        switch (key) {
        case VK_LEFT:
        case VK_DOWN:
            value = limited(value - step);
            break;
        case VK_RIGHT:
        case VK_UP:
            value = limited(value + step);
            break;
        case VK_HOME:
            value = minimum;
            break;
        case VK_END:
            value = maximum;
            break;
        default:
            input_.key = key; // not one for a slider
            break;
        }
    }
    if (action_ && action_->id == widget && action_->number) {
        value = limited(static_cast<int>(*action_->number));
        action_.reset();
    }
    if (value == before) {
        return false;
    }
    drawAgain();
    return true;
}

void Ui::drawTrack(const Rect& track, WidgetId widget, float part, float origin, bool hot) {
    canvas_->fillRounded(track, 2, colors_.text, 0.18f);
    const float from = track.x + track.w * std::min(part, origin);
    const float to = track.x + track.w * std::max(part, origin);
    canvas_->fillRounded({from, track.y, to - from, track.h}, 2, colors_.accent);
    const Point knob{track.x + track.w * part, track.center().y};
    const float size = 7.0f + animate(widget, hot ? 1.0f : 0.0f);
    canvas_->fillCircle(knob, size + 1, colors_.background);
    canvas_->fillCircle(knob, size, colors_.accent);
}

bool Ui::sliderRow(std::string_view key, std::wstring_view label, std::wstring_view hint, int& value, int minimum,
                   int maximum, int step, std::wstring_view unit, std::wstring_view shown) {
    if (!matches(label, hint)) {
        return false;
    }
    const WidgetId widget = id(key);
    constexpr float trackWidth = 170;
    constexpr float valueWidth = 66;
    const Rect area = rowBack(widget, label, hint, trackWidth + valueWidth, true);
    const Rect control = area.inset(rowPadding, 0).rightPart(trackWidth + valueWidth);
    const Rect track{control.x, area.center().y - 2, trackWidth, 4};
    Interaction state;
    const bool changed = slide(widget, track, {track.x - 10, area.y + 8, track.w + 20, area.h - 16}, value, minimum,
                               maximum, step, state);
    std::wstring number(shown);
    if (shown.empty()) {
        number = std::to_wstring(value);
        if (!unit.empty()) {
            number += L' ';
            number += unit;
        }
    }
    auto& description = describe(widget, WidgetRole::Slider, area, label);
    description.help = hint;
    description.number = static_cast<float>(value);
    description.minimum = static_cast<float>(minimum);
    description.maximum = static_cast<float>(maximum);
    description.step = static_cast<float>(step);
    description.value = number;
    if (visible(area)) {
        const float part = static_cast<float>(value - minimum) / static_cast<float>(std::max(1, maximum - minimum));
        drawTrack(track, widget, part, 0, state.hot || state.active);
        canvas_->text(number, control.rightPart(valueWidth), valueLook, colors_.muted);
        focusRing(area.inset(3), radius, state.focused);
    }
    return changed;
}

bool Ui::miniSlider(std::string_view key, const Rect& area, std::wstring_view label, int& value, int minimum,
                    int maximum) {
    const WidgetId widget = id(key);
    const float labelWidth = std::min(92.0f, area.w * 0.36f);
    constexpr float valueWidth = 38;
    const Rect track{area.x + labelWidth + 6, area.center().y - 2, area.w - labelWidth - valueWidth - 14, 4};
    Interaction state;
    constexpr int step = 2;
    bool changed =
        slide(widget, track, {track.x - 8, area.y, track.w + 16, area.h}, value, minimum, maximum, step, state);
    if (state.hot && input_.doubleClicked && value != 0) {
        value = 0;
        changed = true;
        active_ = 0;
    }
    auto& description = describe(widget, WidgetRole::Slider, area, label);
    description.number = static_cast<float>(value);
    description.minimum = static_cast<float>(minimum);
    description.maximum = static_cast<float>(maximum);
    description.step = static_cast<float>(step);
    description.value = std::to_wstring(value);
    if (visible(area)) {
        const auto range = static_cast<float>(maximum - minimum);
        canvas_->text(label, area.leftPart(labelWidth), {.size = 12.5f}, colors_.text);
        drawTrack(track, widget, static_cast<float>(value - minimum) / range, static_cast<float>(-minimum) / range,
                  state.hot || state.active);
        canvas_->text(value > 0 ? L"+" + std::to_wstring(value) : std::to_wstring(value), area.rightPart(valueWidth),
                      {.size = 12.0f, .align = Align::Right}, colors_.muted);
        focusRing(area, 4, state.focused);
    }
    return changed;
}

bool Ui::buttonRow(std::string_view key, std::wstring_view label, std::wstring_view hint, std::wstring_view text,
                   ButtonLook look, bool enabled) {
    if (!matches(label, hint)) {
        return false;
    }
    const float width = canvas_->measure(text, buttonLook).w + 32;
    const Rect area = rowBack(id(key), label, hint, width, true);
    const bool clicked =
        button(key, area.inset(rowPadding, 0).rightPart(width).centered(width, 32), text, look, 0, enabled);
    explain(1, label, hint);
    return clicked;
}

// ---- Text fields ---------------------------------------------------------------------------------------------------

void Ui::textChanged(const std::wstring& text, bool finished, bool byEnter) {
    if (!textEdit_) {
        return;
    }
    if (finished || textEdit_->live) {
        typed_ = {textEdit_->id, text};
        typedFinished_ = finished;
        typedByEnter_ = byEnter;
    }
    if (finished) {
        textEdit_.reset();
    } else {
        revealText_ = true;
    }
}

void Ui::cancelText() {
    if (textEdit_) {
        canceledText_ = textEdit_->id;
        textEdit_.reset();
    }
}

bool Ui::textField(std::string_view key, const Rect& area, std::wstring_view name, std::wstring_view placeholder,
                   std::wstring& value, bool live, wchar_t symbol, float reserved) {
    const WidgetId widget = id(key);
    const Rect field{area.x, area.y, area.w - reserved, area.h};
    const Interaction state = interact(widget, field);
    textCursor_ = textCursor_ || state.hot;
    if (action_ && action_->id == widget && action_->text) {
        typed_ = {widget, *action_->text};
        typedFinished_ = true;
        typedByEnter_ = false;
        action_.reset();
        if (textEdit_ && textEdit_->id == widget) {
            textEdit_.reset(); // or it would bring the old text back
        }
    }
    const bool editing = textEdit_ && textEdit_->id == widget;
    canvas_->fillRounded(area, radius, colors_.field());
    canvas_->outline(area, radius,
                     editing     ? colors_.accent
                     : state.hot ? colors_.muted
                                 : colors_.border,
                     editing ? 1.5f : 1.0f);
    float left = area.x + 10;
    if (symbol != 0) {
        canvas_->icon(symbol, {area.x + 8, area.y, 18, area.h}, 13, colors_.muted);
        left += 22;
    }
    const Rect inside{left, area.y, field.right() - left - 8, area.h};
    if (!editing) {
        const TextLook look{.size = 13.0f};
        canvas_->text(value.empty() ? placeholder : std::wstring_view(value), inside, look,
                      value.empty() ? colors_.muted : colors_.text);
    }
    describe(widget, WidgetRole::TextField, area, name).value = value;
    focusRing(area, radius, state.focused && !editing);

    const bool typing = state.focused && input_.letter >= L' ';
    const bool opens = !editing && (state.clicked || typing || (state.hot && input_.pressed));
    if (opens) {
        textEdit_ = TextEdit{.id = widget, .name = std::wstring(name), .text = value, .live = live};
        revealText_ = true;
    }
    if (editing || opens) {
        textEdit_->field = field.clippedTo(clip_);
        textEdit_->area = inside;
        textEdit_->shown = inside.clippedTo(clip_);
        textEditDrawn_ = true;
        if (std::exchange(revealText_, false) && popup_ == 0) {
            bringIntoView(area);
        }
    }
    if (typed_ && typed_->first == widget) {
        const bool changed = value != typed_->second;
        value = typed_->second;
        typed_.reset();
        drawAgain();
        return changed || typedFinished_;
    }
    return false;
}

bool Ui::textRow(std::string_view key, std::wstring_view label, std::wstring_view hint, std::wstring& value,
                 float width) {
    if (!matches(label, hint)) {
        return false;
    }
    const Rect area = rowBack(id(key) + 11, label, hint, width, true);
    const bool changed =
        textField(key, area.inset(rowPadding, 0).rightPart(width).centered(width, 32), label, L"", value, false);
    explain(1, {}, hint);
    return changed;
}

Ui::NameAnswer Ui::nameRow(std::string_view key, std::wstring_view label, std::wstring_view hint, std::wstring& name,
                           std::wstring_view accept) {
    constexpr std::wstring_view cancel = L"Cancel";
    const float acceptWidth = canvas_->measure(accept, buttonLook).w + 32;
    const float cancelWidth = canvas_->measure(cancel, buttonLook).w + 24;
    const float fieldWidth = std::clamp(column_.w * 0.36f, 180.0f, 320.0f);
    const float width = fieldWidth + 8 + acceptWidth + 4 + cancelWidth;
    const WidgetId row = id(key);
    const Rect area = rowBack(row, label, hint, width, true);
    const Rect controls = area.inset(rowPadding, 0).rightPart(width).centered(width, 32);

    const std::string fieldKey = std::string(key) + ".field";
    const WidgetId field = id(fieldKey);
    nameRowShown_ = true;
    if (std::exchange(nameRow_, row) != row) {
        focused_ = field;
        nameRowOpens_ = true;
        bringIntoView(area);
    }
    if (nameRowOpens_ && visible(area)) {
        nameRowOpens_ = false;
        textEdit_ = TextEdit{.id = field, .name = std::wstring(label), .text = name, .live = true};
    }
    const bool typed = textField(fieldKey, controls.leftPart(fieldWidth), label, L"Name", name, true);
    explain(1, {}, hint);
    const auto first = name.find_first_not_of(L' ');
    const bool blank = first == std::wstring::npos;
    const Rect acceptArea{controls.x + fieldWidth + 8, controls.y, acceptWidth, controls.h};
    const bool pressed = button(std::string(key) + ".accept", acceptArea, accept, ButtonLook::Primary, 0, !blank);
    const bool left = button(std::string(key) + ".cancel", controls.rightPart(cancelWidth), cancel, ButtonLook::Quiet);
    if (left || canceledText_ == field || input_.key == VK_ESCAPE) {
        drawAgain();
        return NameAnswer::Canceled;
    }
    const bool entered = typed && typedFinished_ && typedByEnter_;
    if (entered && blank) {
        complaint_ = L"A name is missing.";
    }
    if (blank || !(pressed || entered)) {
        return NameAnswer::None;
    }
    name = name.substr(first, name.find_last_not_of(L' ') - first + 1);
    drawAgain();
    return NameAnswer::Accepted;
}

// ---- Popups --------------------------------------------------------------------------------------------------------

Rect Ui::popupBelow(const Rect& anchor, Size size) const {
    const float x = std::clamp(anchor.right() - size.w, 8.0f, std::max(8.0f, size_.w - size.w - 8));
    float y = anchor.bottom() + 4;
    if (y + size.h > size_.h - 8) {
        y = std::max(8.0f, anchor.y - size.h - 4);
    }
    return {x, y, size.w, size.h};
}

bool Ui::popupKey(int key) {
    if (input_.key == key) {
        input_.key = 0;
        keyboardUsed_ = true;
        return true;
    }
    return false;
}

bool Ui::listRow(std::string_view key, std::wstring_view label, std::wstring_view hint,
                 std::span<const std::wstring> texts, int& selected, bool previewFonts) {
    if (!matches(label, hint)) {
        return false;
    }
    const WidgetId widget = id(key);
    const float width = std::min(240.0f, column_.w * 0.5f);
    const Rect area = rowBack(widget, label, hint, width, true);
    const Rect box = area.inset(rowPadding, 0).rightPart(width).centered(width, 32);
    const Interaction state = interact(widget, box);
    const bool valid = selected >= 0 && selected < static_cast<int>(texts.size());
    const std::wstring_view shown = valid ? std::wstring_view(texts[static_cast<std::size_t>(selected)]) : L"";
    describe(widget, WidgetRole::List, box, label).value = shown;
    explain(1, {}, hint);
    if (visible(area)) {
        canvas_->fillRounded(box, radius, mix(colors_.surface, colors_.surfaceHover, state.hot ? 1.0 : 0.4));
        canvas_->outline(box, radius, popup_ == widget ? colors_.accent : colors_.border);
        TextLook look{.size = 13.0f};
        if (previewFonts) {
            look.family = shown;
        }
        canvas_->text(shown, {box.x + 12, box.y, box.w - 40, box.h}, look, colors_.text);
        canvas_->icon(symbol::chevronDown, box.rightPart(32), 10, colors_.muted);
        focusRing(box, radius, state.focused);
    }
    const bool byKey = state.focused && (input_.key == VK_DOWN || input_.key == VK_UP);
    if ((state.clicked || byKey) && !texts.empty()) {
        input_.key = 0;
        popup_ = widget;
        popupFresh_ = true;
        popupIndex_ = std::max(0, selected);
        popupTyped_.clear();
        const auto shownItems = static_cast<float>(std::min<std::size_t>(texts.size(), listItemsShown));
        popupScroll_ = std::clamp((static_cast<float>(popupIndex_) - shownItems / 2) * listItemHeight, 0.0f,
                                  (static_cast<float>(texts.size()) - shownItems) * listItemHeight);
    }
    if (popup_ == widget) {
        const auto items = static_cast<float>(std::min<std::size_t>(texts.size(), listItemsShown));
        const Rect list = popupBelow(box, {std::max(box.w, 200.0f), items * listItemHeight + 8});
        // Drawn at the end of the frame, when the caller's list may be gone.
        popupContent_ = Popup{list, [this, widget, selected, previewFonts,
                                     kept = std::vector<std::wstring>(texts.begin(), texts.end())](const Rect& at) {
                                  drawList(at, widget, kept, selected, previewFonts);
                              }};
    }
    if (chosen_ && chosen_->first == widget) {
        const int choice = chosen_->second;
        chosen_.reset();
        drawAgain();
        if (choice != selected) {
            selected = choice;
            return true;
        }
    }
    return false;
}

void Ui::drawList(const Rect& area, WidgetId widget, std::span<const std::wstring> texts, int selected,
                  bool previewFonts) {
    const auto count = static_cast<int>(texts.size());
    const Rect view = area.inset(4);
    const float content = static_cast<float>(count) * listItemHeight;
    const float limit = std::max(0.0f, content - view.h);

    const auto reveal = [&] {
        const float top = static_cast<float>(popupIndex_) * listItemHeight;
        popupScroll_ = std::clamp(popupScroll_, top + listItemHeight - view.h, top);
    };
    if (std::exchange(popupLetterDrawn_, false)) {
        popupTypedAt_ = time_; // drawing the fonts of the entries for the first time can take longer than the pause
    }
    if (popupKey(VK_DOWN)) {
        popupIndex_ = std::min(count - 1, popupIndex_ + 1);
        reveal();
    } else if (popupKey(VK_UP)) {
        popupIndex_ = std::max(0, popupIndex_ - 1);
        reveal();
    } else if (popupKey(VK_RETURN)) {
        chosen_ = {widget, popupIndex_};
        popup_ = 0;
        animating_ = true;
    } else if (input_.letter >= L' ') {
        if (time_ - popupTypedAt_ > 1.0) {
            popupTyped_.clear();
        }
        if (input_.letter != L' ' || !popupTyped_.empty()) { // the first space only opened the list
            popupTypedAt_ = time_;
            popupLetterDrawn_ = true;
            popupTyped_ += static_cast<wchar_t>(std::towlower(input_.letter));
        }
        for (int i = 0; i < count && !popupTyped_.empty(); ++i) {
            if (lower(texts[static_cast<std::size_t>(i)]).starts_with(popupTyped_)) {
                popupIndex_ = i;
                reveal();
                break;
            }
        }
    }
    if (area.contains(input_.mouse)) {
        popupScroll_ -= input_.wheel * listItemHeight * 3;
    }
    popupScroll_ = std::clamp(popupScroll_, 0.0f, limit);

    canvas_->pushClip(view);
    for (int i = 0; i < count; ++i) {
        const Rect item{view.x, view.y + static_cast<float>(i) * listItemHeight - popupScroll_, view.w, listItemHeight};
        if (!item.overlaps(view)) {
            continue;
        }
        const auto index = static_cast<std::size_t>(i);
        const bool under = item.contains(input_.mouse) && view.contains(input_.mouse);
        if (under && !popupFresh_ && (input_.pressed || input_.released || popupIndex_ != i) && !keyboardUsed_) {
            popupIndex_ = i;
        }
        if (popupIndex_ == i) {
            canvas_->fillRounded(item.inset(0, 1), 4, colors_.text, 0.09f);
        }
        if (i == selected) {
            canvas_->fillRounded({item.x, item.center().y - 8, 3, 16}, 1.5f, colors_.accent);
        }
        TextLook look{.size = 13.0f, .weight = i == selected ? Weight::Semibold : Weight::Regular};
        if (previewFonts) {
            look.family = texts[index];
        }
        canvas_->text(texts[index], item.inset(12, 0), look, colors_.text);
        auto& description = describe(widget + 1000 + static_cast<WidgetId>(i), WidgetRole::Choice, item, texts[index]);
        description.shown = item.clippedTo(view);
        description.on = i == selected;
        description.focusable = false;
        const bool asked = action_ && action_->id == description.id;
        if ((under && input_.released && !popupFresh_) || asked) {
            chosen_ = {widget, i};
            popup_ = 0;
            animating_ = true;
        }
    }
    canvas_->popClip();
    if (limit > 0) {
        const float length = std::max(24.0f, view.h * view.h / content);
        const float y = view.y + (view.h - length) * popupScroll_ / limit;
        canvas_->fillRounded({view.right() - 4, y, 3, length}, 1.5f, colors_.text, 0.3f);
    }
}

void Ui::openMenu(std::string_view key, Point at, std::vector<std::wstring> entries) {
    popup_ = id(key);
    popupFresh_ = true;
    popupIndex_ = -1;
    popupScroll_ = 0;
    menuAt_ = at;
    menuEntries_ = std::move(entries);
}

std::optional<int> Ui::menuResult(std::string_view key) {
    const WidgetId widget = id(key);
    if (popup_ == widget) {
        float width = 140;
        for (const auto& entry : menuEntries_) {
            width = std::max(width, canvas_->measure(entry, labelLook).w + 40);
        }
        const Size size{width, static_cast<float>(menuEntries_.size()) * listItemHeight + 8};
        const Rect area = popupBelow({menuAt_.x, menuAt_.y, width, 0}, size);
        popupContent_ = Popup{area, [this, widget](const Rect& at) { drawList(at, widget, menuEntries_, -1, false); }};
    }
    if (chosen_ && chosen_->first == widget) {
        const int choice = chosen_->second;
        chosen_.reset();
        drawAgain();
        return choice;
    }
    return std::nullopt;
}

// ---- Colors --------------------------------------------------------------------------------------------------------

bool Ui::colorCell(std::string_view key, const Rect& area, std::wstring_view label, std::wstring_view hint,
                   Color& value, std::span<const Color> suggestions) {
    const WidgetId widget = id(key);
    const Contact state = contact(key, area, WidgetRole::Color, label);
    widgets_.back().value = widen(toHex(value));
    explain(1, {}, hint);
    if (visible(area)) {
        canvas_->fillRounded(area, radius, mix(colors_.surface, colors_.surfaceHover, state.hover));
        canvas_->outline(area, radius, popup_ == widget ? colors_.accent : colors_.border, 1.0f,
                         popup_ == widget ? 1.0f : 0.6f);
        const Rect swatch{area.x + 10, area.center().y - 13, 26, 26};
        canvas_->fillRounded(swatch, 5, value);
        canvas_->outline(swatch, 5, colors_.text, 1.0f, 0.25f);
        const float left = swatch.right() + 12;
        constexpr float hexWidth = 62;
        const Rect text{left, area.y, area.right() - left - hexWidth - 14, area.h};
        if (hint.empty()) {
            canvas_->text(label, text, labelLook, colors_.text);
        } else {
            canvas_->text(label, {text.x, area.center().y - 18, text.w, 18}, labelLook, colors_.text);
            canvas_->text(hint, {text.x, area.center().y, text.w, 17}, {.size = 11.5f}, colors_.muted);
        }
        canvas_->text(widen(toHex(value)), area.inset(12, 0).rightPart(hexWidth),
                      {.size = 12.0f, .align = Align::Right, .family = L"Consolas"}, colors_.muted);
    }
    if (state.clicked) {
        popup_ = widget;
        popupFresh_ = true;
        pickerColor_ = toHsv(value);
        pickerDrag_ = 0;
    }
    if (popup_ == widget) {
        const std::vector<Color> offered(suggestions.begin(), suggestions.end());
        const auto rows = static_cast<float>((offered.size() + 9) / 10);
        const Rect box = popupBelow(area.leftPart(280), {280, 260 + rows * 25});
        const Color current = value;
        popupContent_ = Popup{
            box, [this, widget, current, offered](const Rect& at) { drawColorPicker(at, widget, current, offered); }};
    }
    if (picked_ && picked_->first == widget) {
        const Color choice = picked_->second;
        picked_.reset();
        drawAgain();
        if (choice != value) {
            value = choice;
            return true;
        }
    }
    return false;
}

Ui::Contact Ui::cellReset(std::string_view key, const Rect& cell, std::wstring_view name) {
    return contact(key, {cell.right() - 98, cell.center().y - 12, 24, 24}, WidgetRole::Button, name);
}

void Ui::drawCellReset(const Rect& cell, const Contact& state) {
    const bool pointed = cell.contains(input_.mouse) && clip_.contains(input_.mouse);
    if ((pointed || state.focused) && visible(cell)) {
        const Rect area{cell.right() - 98, cell.center().y - 12, 24, 24};
        canvas_->fillRounded(area, 4, mix(colors_.surfaceHover, colors_.text, 0.14), std::max(state.hover, 0.5f));
        canvas_->icon(symbol::undo, area, 11, colors_.muted);
    }
}

bool Ui::letterToggle(std::string_view key, const Rect& area, std::wstring_view letter, const TextLook& look,
                      std::wstring_view name, bool on) {
    const Contact state = contact(key, area, WidgetRole::Toggle, name, on);
    if (visible(area)) {
        if (on) {
            canvas_->fillRounded(area, 5, colors_.accent);
        } else {
            canvas_->fillRounded(area, 5, mix(colors_.surface, colors_.surfaceHover, state.hover));
            canvas_->outline(area, 5, colors_.border);
        }
        canvas_->text(letter, area, look, on ? colors_.onAccent : colors_.muted);
    }
    return state.clicked;
}

void Ui::drawColorPicker(const Rect& area, WidgetId widget, Color value, std::span<const Color> suggestions) {
    if (fromHsv(pickerColor_) != value) {
        const Hsv fresh = toHsv(value);
        // Gray has no hue and black no saturation of their own. Keep the ones on display.
        pickerColor_ = {fresh.s > 0 && fresh.v > 0 ? fresh.h : pickerColor_.h, fresh.v > 0 ? fresh.s : pickerColor_.s,
                        fresh.v};
    }
    const Rect inside = area.inset(12);
    const Rect field = inside.topPart(150);
    const Rect hues{inside.x, field.bottom() + 12, inside.w, 14};

    canvas_->gradient(field, 4, {rgb(0xffffff), fromHsv({pickerColor_.h, 1, 1})}, false);
    canvas_->fade(field, 4, {0, 0, 0}, true);
    std::vector<Color> rainbow;
    for (int i = 0; i <= 12; ++i) {
        rainbow.push_back(fromHsv({i * 30.0, 1, 1}));
    }
    canvas_->gradient(hues, 7, rainbow, false);

    if (input_.pressed && !popupFresh_) {
        pickerDrag_ = field.contains(input_.mouse) ? 1 : hues.inset(-2, -4).contains(input_.mouse) ? 2 : 0;
    }
    if (input_.down && pickerDrag_ == 3) {
        if (!Rect{area.x, area.y, area.w, area.h}.contains(input_.mouse)) {
            picked_ = {widget, screenColor()};
            animating_ = true;
        }
    } else if (input_.down && pickerDrag_ != 0) {
        const float x = std::clamp((input_.mouse.x - field.x) / field.w, 0.0f, 1.0f);
        const float y = std::clamp((input_.mouse.y - field.y) / field.h, 0.0f, 1.0f);
        if (pickerDrag_ == 1) {
            pickerColor_.s = x;
            pickerColor_.v = 1.0 - y;
        } else {
            pickerColor_.h = std::min(359.9f, x * 360.0f);
        }
        picked_ = {widget, fromHsv(pickerColor_)};
        animating_ = true;
    }
    const Point spot{field.x + static_cast<float>(pickerColor_.s) * field.w,
                     field.y + static_cast<float>(1 - pickerColor_.v) * field.h};
    canvas_->fillCircle(spot, 7, fromHsv(pickerColor_));
    canvas_->outlineCircle(spot, 8, rgb(0xffffff), 2);
    canvas_->outlineCircle(spot, 9, rgb(0x000000), 1, 0.4f);
    const Point knob{hues.x + static_cast<float>(pickerColor_.h / 360.0) * hues.w, hues.center().y};
    canvas_->fillCircle(knob, 8, rgb(0xffffff));
    canvas_->fillCircle(knob, 6, fromHsv({pickerColor_.h, 1, 1}));

    const Rect entry{inside.x, hues.bottom() + 14, inside.w, 32};
    canvas_->fillRounded(entry.leftPart(32), 5, value);
    canvas_->outline(entry.leftPart(32), 5, colors_.text, 1, 0.25f);
    std::wstring text = widen(toHex(value));
    const Rect dropper{entry.right() - 32, entry.y, 32, 32};
    if (screenColor) {
        const Contact pick = contact("colorPickerScreen", dropper, WidgetRole::Button,
                                     L"Pick a color from the screen: press here, drag to it and let go");
        canvas_->fillRounded(dropper, radius, colors_.surfaceHover, std::max(pick.hover, 0.4f));
        canvas_->icon(symbol::eyedropper, dropper, 14, colors_.text);
        if (input_.pressed && pick.hovered && !popupFresh_) {
            pickerDrag_ = 3;
        }
    }
    if (textField("colorPickerValue", {entry.x + 40, entry.y, entry.w - 40 - (screenColor ? 40 : 0), entry.h},
                  L"Color value", L"#rrggbb", text, false)) {
        std::string typed = toUtf8(text);
        std::erase(typed, ' ');
        if (const auto color = parseColor(typed)) {
            picked_ = {widget, *color};
            animating_ = true;
        } else if (!typed.empty()) {
            complaint_ = L"That is not a color. Enter one like #7bd88f.";
        }
    }

    float x = inside.x;
    float y = entry.bottom() + 12;
    for (std::size_t i = 0; i < suggestions.size(); ++i) {
        const Rect cell{x, y, 21, 21};
        canvas_->fillRounded(cell, 4, suggestions[i]);
        canvas_->outline(cell, 4, suggestions[i] == value ? colors_.accent : colors_.text,
                         suggestions[i] == value ? 2.0f : 1.0f, suggestions[i] == value ? 1.0f : 0.2f);
        if (cell.contains(input_.mouse) && input_.pressed && !popupFresh_) {
            picked_ = {widget, suggestions[i]};
            animating_ = true;
        }
        x += 26;
        if (x + 21 > inside.right() + 1) {
            x = inside.x;
            y += 25;
        }
    }
}

} // namespace nppthemes
