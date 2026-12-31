#include "host/NativeOptions.h"

#include <algorithm>
#include <charconv>

#include "core/Controls.h"

namespace nppthemes {
namespace {

using Kind = NativeOption::Kind;

[[nodiscard]] std::string narrow(const std::wstring& text) {
    std::string result;
    for (const wchar_t c : text) {
        if (c < 128) {
            result += static_cast<char>(c);
        }
    }
    return result;
}

} // namespace

std::optional<int> NativeOptions::value(const NativeOption& option) {
    switch (option.kind) {
    case Kind::Toggle: {
        const auto on = dialogs_.checked(option.control);
        return on ? std::optional(*on != option.inverted ? 1 : 0) : std::nullopt;
    }
    case Kind::Choice:
        for (std::size_t i = 0; i < option.choices.size(); ++i) {
            if (dialogs_.checked(option.choices[i].control).value_or(false)) {
                return static_cast<int>(i);
            }
        }
        return std::nullopt;
    case Kind::List:
        return dialogs_.comboIndex(option.control);
    case Kind::Number:
        return dialogs_.sliderValue(option.control);
    case Kind::Text:
        return std::nullopt;
    }
    return std::nullopt;
}

bool NativeOptions::setValue(const NativeOption& option, int value) {
    switch (option.kind) {
    case Kind::Toggle:
        return dialogs_.setChecked(option.control, (value != 0) != option.inverted);
    case Kind::Choice:
        return value >= 0 && value < static_cast<int>(option.choices.size()) &&
               dialogs_.choose(option.choices[static_cast<std::size_t>(value)].control);
    case Kind::List:
        return dialogs_.setComboIndex(option.control, value);
    case Kind::Number:
        return dialogs_.setSliderValue(option.control, std::clamp(value, option.minimum, option.maximum));
    case Kind::Text:
        return false;
    }
    return false;
}

std::optional<std::wstring> NativeOptions::text(const NativeOption& option) {
    return option.kind == Kind::Text ? dialogs_.text(option.control) : std::nullopt;
}

bool NativeOptions::setText(const NativeOption& option, const std::wstring& value) {
    if (option.kind != Kind::Text) {
        return false;
    }
    const bool onLeave = option.control == controls::tabsLabelLength;
    return dialogs_.setText(option.control, value, static_cast<WORD>(onLeave ? EN_KILLFOCUS : EN_CHANGE));
}

std::map<std::string, std::string> NativeOptions::snapshot() {
    std::map<std::string, std::string> values;
    for (const auto& option : nativeOptions()) {
        if (const auto number = value(option)) {
            values.emplace(option.id, std::to_string(*number));
        } else if (const auto words = text(option)) {
            values.emplace(option.id, narrow(*words));
        }
    }
    return values;
}

void NativeOptions::restore(const std::map<std::string, std::string>& values) {
    for (const auto& [id, stored] : values) {
        const auto* option = findNativeOption(id);
        if (option == nullptr) {
            continue;
        }
        if (option->kind == Kind::Text) {
            setText(*option, std::wstring(stored.begin(), stored.end()));
            continue;
        }
        int number = 0;
        if (std::from_chars(stored.data(), stored.data() + stored.size(), number).ec == std::errc{} &&
            value(*option) != number) {
            setValue(*option, number);
        }
    }
}

} // namespace nppthemes
