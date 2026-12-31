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
    Values captureColors() override {
        ++captured;
        return {{"mode", dark ? "1" : "0"}};
    }
    Values captureOptions() override {
        Values values;
        for (const auto& [id, value] : options()) {
            values.emplace("option." + id, value);
        }
        return values;
    }
    std::string restore(const Values& original, bool everything) override {
        ++restored;
        if (everything) {
            for (const auto& [key, value] : original) {
                if (key.starts_with("option.")) {
                    values_[key.substr(7)] = value;
                }
            }
        }
        return {};
    }

    std::optional<int> option(const NativeOption& option) override {
        if (option.kind == NativeOption::Kind::Text) {
            return std::nullopt;
        }
        const auto found = values_.find(std::string(option.id));
        return found == values_.end() ? standard(option) : std::stoi(found->second);
    }
    bool setOption(const NativeOption& option, int value) override {
        values_[std::string(option.id)] = std::to_string(value);
        needsRestart = needsRestart || option.needsRestart;
        return true;
    }
    std::optional<std::wstring> optionText(const NativeOption& option) override {
        const auto found = values_.find(std::string(option.id));
        const std::string text = found == values_.end() ? "0" : found->second;
        return std::wstring(text.begin(), text.end());
    }
    bool setOptionText(const NativeOption& option, const std::wstring& value) override {
        std::string text;
        for (const wchar_t c : value) {
            text += static_cast<char>(c);
        }
        values_[std::string(option.id)] = text;
        return true;
    }
    Values options() override {
        Values all;
        for (const auto& entry : nativeOptions()) {
            if (const auto value = option(entry)) {
                all.emplace(entry.id, std::to_string(*value));
            }
        }
        return all;
    }
    void setOptions(const Values& values) override {
        for (const auto& [id, value] : values) {
            values_[id] = value;
        }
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
    std::wstring font{L"Segoe UI"};
    std::vector<std::filesystem::path> themeFolders;

  private:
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
