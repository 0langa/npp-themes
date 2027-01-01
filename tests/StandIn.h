#pragma once

#include <map>
#include <string>

#include "app/Backend.h"

namespace nppthemes::testing {

/// Takes the place of Notepad++. Remembers what it is told.
class StandIn : public Backend {
  public:
    std::string apply(const Look& look) override {
        ++applied;
        lastTheme = look.theme->name;
        lastPalette = *look.palette;
        lastFrame = look.frame;
        return problem;
    }
    Values captureColors(bool afterFreshLook) override {
        ++captured;
        Values values = everything();
        std::erase_if(values, [this](const auto& entry) {
            return dark && entry.first.starts_with("light."); // Notepad++ does not show them now
        });
        std::erase_if(values, [](const auto& entry) {
            return entry.first.starts_with("option.") || entry.first == "dialogFont";
        });
        if (afterFreshLook) {
            const Values fresh = freshLook();
            std::erase_if(values, [&fresh](const auto& entry) { return fresh.at(entry.first) == entry.second; });
        }
        dark = true;
        return values;
    }
    Values captureOptions() override {
        Values values;
        for (const auto& [id, value] : options()) {
            values.emplace(capturedName(*findNativeOption(id), dark), value);
        }
        values.emplace("dialogFont", narrow(font));
        return values;
    }
    void restore(const Values& look) override {
        ++restored;
        for (const auto& [name, value] : look) {
            if (name == "mode") {
                dark = value == "1";
            } else if (name == "dialogFont") {
                font = std::wstring(value.begin(), value.end());
            } else {
                values_[name] = value;
            }
        }
    }
    bool startedWithTheme() override {
        return themed;
    }
    FreshStart useFreshLook() override {
        FreshStart start{everything(), problem};
        std::erase_if(start.light, [](const auto& entry) { return !entry.first.starts_with("light."); });
        restore(freshLook());
        --restored;
        return start;
    }

    /// Everything about the look, in both modes.
    [[nodiscard]] Values everything() {
        Values all{{"mode", dark ? "1" : "0"},
                   {"light.styles", values_["light.styles"]},
                   {"dark.styles", values_["dark.styles"]}};
        const bool now = dark;
        for (const bool side : {!now, now}) {
            dark = side;
            all.merge(captureOptions());
        }
        return all;
    }
    [[nodiscard]] static Values freshLook() {
        Values look{{"mode", "0"}, {"light.styles", "fresh"}, {"dark.styles", "fresh too"}};
        look.insert(freshOptions().begin(), freshOptions().end());
        return look;
    }

    std::optional<int> option(const NativeOption& option) override {
        if (option.kind == NativeOption::Kind::Text) {
            return std::nullopt;
        }
        const auto found = values_.find(capturedName(option, dark));
        return found == values_.end() ? standard(option) : std::stoi(found->second);
    }
    bool setOption(const NativeOption& option, int value) override {
        values_[capturedName(option, dark)] = std::to_string(value);
        needsRestart = needsRestart || option.needsRestart;
        return true;
    }
    std::optional<std::wstring> optionText(const NativeOption& option) override {
        const auto found = values_.find(capturedName(option, dark));
        const std::string text = found == values_.end() ? "0" : found->second;
        return std::wstring(text.begin(), text.end());
    }
    bool setOptionText(const NativeOption& option, const std::wstring& value) override {
        values_[capturedName(option, dark)] = narrow(value);
        return true;
    }
    Values options() override {
        Values all;
        for (const auto& entry : nativeOptions()) {
            const auto value = option(entry);
            all.emplace(entry.id, value ? std::to_string(*value) : narrow(*optionText(entry)));
        }
        return all;
    }
    void setOptions(const Values& values) override {
        for (const auto& [id, value] : values) {
            values_[capturedName(*findNativeOption(id), dark)] = value;
        }
    }
    void setStyles(const std::string& light, const std::string& darkOnes) {
        values_["light.styles"] = light;
        values_["dark.styles"] = darkOnes;
    }

    std::optional<std::wstring> dialogFont() override {
        return font;
    }
    bool setDialogFont(const std::wstring& family) override {
        font = family;
        return true;
    }
    bool restartNeeded() override {
        return needsRestart;
    }
    bool canColorToolbar() override {
        return true;
    }
    bool editorIsDark() override {
        return dark;
    }
    bool windowsIsDark() override {
        return windowsDark;
    }
    Color windowsAccent() override {
        return rgb(0x0078D4);
    }
    int minutesOfDay() override {
        return minutes;
    }
    std::vector<std::filesystem::path> installedThemeFolders() override {
        return themeFolders;
    }
    std::wstring versionText() override {
        return L"Notepad++ 8.9.9.1, 64-bit";
    }

    int applied{};
    int captured{};
    int restored{};
    std::string lastTheme;
    Palette lastPalette{};
    FrameOptions lastFrame{};
    std::string problem;
    bool dark{};
    bool windowsDark{};
    int minutes{12 * 60};
    bool needsRestart{};
    bool themed{};
    std::wstring font{L"Segoe UI"};
    std::vector<std::filesystem::path> themeFolders;

  private:
    [[nodiscard]] static std::string narrow(const std::wstring& text) {
        std::string result;
        for (const wchar_t c : text) {
            result += static_cast<char>(c);
        }
        return result;
    }
    [[nodiscard]] static int standard(const NativeOption& option) {
        const std::string_view id = option.id;
        if (option.kind == NativeOption::Kind::Number) {
            return option.minimum + (option.maximum - option.minimum) / 4 / option.step * option.step;
        }
        if (option.kind != NativeOption::Kind::Toggle) {
            return 1;
        }
        return id.ends_with(".visible") || id.ends_with("menuBar") || id.ends_with("statusBar") ||
                       id.ends_with("lineNumbers") || id.ends_with("closeButton") || id.ends_with("colorBar")
                   ? 1
                   : 0;
    }

    Values values_;
};

} // namespace nppthemes::testing
