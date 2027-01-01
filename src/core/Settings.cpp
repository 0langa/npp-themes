#include "core/Settings.h"

#include <algorithm>
#include <array>
#include <optional>
#include <stdexcept>
#include <utility>

#include <nlohmann/json.hpp>

namespace nppthemes {
namespace {

using Json = nlohmann::ordered_json;

template <typename Enum> using Names = std::initializer_list<std::pair<Enum, std::string_view>>;

const Names<Automation::Mode> modeNames{
    {Automation::Mode::Off, "off"}, {Automation::Mode::FollowWindows, "windows"}, {Automation::Mode::ByTime, "time"}};
const Names<AccentChoice::Source> accentNames{{AccentChoice::Source::Theme, "theme"},
                                              {AccentChoice::Source::Windows, "windows"},
                                              {AccentChoice::Source::Own, "own"}};
const Names<ToolbarIcons> iconNames{
    {ToolbarIcons::NotepadPlusPlus, "notepad++"}, {ToolbarIcons::Accents, "accents"}, {ToolbarIcons::Whole, "whole"}};
const Names<FrameOptions::TitleBar> titleBarNames{{FrameOptions::TitleBar::Windows, "windows"},
                                                  {FrameOptions::TitleBar::Colored, "colored"},
                                                  {FrameOptions::TitleBar::Merged, "merged"}};
const Names<FrameOptions::Border> borderNames{{FrameOptions::Border::Theme, "theme"},
                                              {FrameOptions::Border::Accent, "accent"},
                                              {FrameOptions::Border::Windows, "windows"}};
const Names<FrameOptions::Corners> cornerNames{{FrameOptions::Corners::Windows, "windows"},
                                               {FrameOptions::Corners::Square, "square"},
                                               {FrameOptions::Corners::Round, "round"},
                                               {FrameOptions::Corners::SlightlyRound, "slightlyRound"}};
const Names<FrameOptions::TitleText> titleTextNames{{FrameOptions::TitleText::FileAndFolder, "fileAndFolder"},
                                                    {FrameOptions::TitleText::File, "file"},
                                                    {FrameOptions::TitleText::FullPath, "path"},
                                                    {FrameOptions::TitleText::Nothing, "nothing"}};
const Names<TextOptions::Choice> choiceNames{
    {TextOptions::Choice::FromTheme, "theme"}, {TextOptions::Choice::On, "on"}, {TextOptions::Choice::Off, "off"}};

template <typename Enum> [[nodiscard]] std::string nameOf(const Names<Enum>& names, Enum value) {
    for (const auto& [candidate, name] : names) {
        if (candidate == value) {
            return std::string(name);
        }
    }
    return {};
}

/// Reads members of an object without ever failing.
class Reader {
  public:
    explicit Reader(const Json& object) : object_(object) {}

    void read(const char* key, bool& target) const {
        if (const auto* value = find(key); value != nullptr && value->is_boolean()) {
            target = value->get<bool>();
        }
    }
    void read(const char* key, int& target, int minimum, int maximum) const {
        if (const auto* value = find(key); value != nullptr && value->is_number_integer()) {
            target = static_cast<int>(std::clamp<std::int64_t>(value->get<std::int64_t>(), minimum, maximum));
        }
    }
    void read(const char* key, std::string& target) const {
        if (const auto* value = find(key); value != nullptr && value->is_string()) {
            target = value->get<std::string>();
        }
    }
    void read(const char* key, Color& target) const {
        std::string text;
        read(key, text);
        target = parseColor(text).value_or(target);
    }
    template <typename Enum> void read(const char* key, const Names<Enum>& names, Enum& target) const {
        std::string text;
        read(key, text);
        for (const auto& [candidate, name] : names) {
            if (name == text) {
                target = candidate;
            }
        }
    }
    /// "07:30"
    void readTime(const char* key, int& target) const {
        std::string text;
        read(key, text);
        if (text.size() == 5 && text[2] == ':' &&
            std::all_of(text.begin(), text.end(), [](char c) { return c == ':' || (c >= '0' && c <= '9'); })) {
            const int minutes = (text[0] - '0') * 600 + (text[1] - '0') * 60 + (text[3] - '0') * 10 + (text[4] - '0');
            target = std::clamp(minutes, 0, 24 * 60 - 1);
        }
    }
    void read(const char* key, std::vector<std::string>& target) const {
        const auto* value = find(key);
        if (value == nullptr || !value->is_array()) {
            return;
        }
        target.clear();
        for (const auto& entry : *value) {
            if (entry.is_string()) {
                target.push_back(entry.get<std::string>());
            }
        }
    }
    void read(const char* key, std::map<std::string, std::string>& target) const {
        const auto* value = find(key);
        if (value == nullptr || !value->is_object()) {
            return;
        }
        target.clear();
        for (const auto& [name, entry] : value->items()) {
            if (entry.is_string()) {
                target.emplace(name, entry.get<std::string>());
            }
        }
    }
    [[nodiscard]] const Json& child(const char* key) const {
        static const Json empty = Json::object();
        const auto* value = find(key);
        return value != nullptr && value->is_object() ? *value : empty;
    }
    [[nodiscard]] const Json* find(const char* key) const {
        const auto found = object_.find(key);
        return found == object_.end() ? nullptr : &*found;
    }

  private:
    const Json& object_;
};

void readFrame(const Json& object, FrameOptions& frame) {
    const Reader reader(object);
    reader.read("titleBar", titleBarNames, frame.titleBar);
    reader.read("border", borderNames, frame.border);
    reader.read("corners", cornerNames, frame.corners);
    reader.read("opacity", frame.opacity, 40, 100);
    reader.read("menus", frame.menus);
    reader.read("scrollBars", frame.scrollBars);
    reader.read("scrollMarks", frame.scrollMarks);
    reader.read("rowHeight", frame.rowHeight, 28, 56);
    reader.read("icon", frame.icon);
    reader.read("titleText", titleTextNames, frame.titleText);
}

[[nodiscard]] Json writeFrame(const FrameOptions& frame) {
    return {{"titleBar", nameOf(titleBarNames, frame.titleBar)},
            {"border", nameOf(borderNames, frame.border)},
            {"corners", nameOf(cornerNames, frame.corners)},
            {"opacity", frame.opacity},
            {"menus", frame.menus},
            {"scrollBars", frame.scrollBars},
            {"scrollMarks", frame.scrollMarks},
            {"rowHeight", frame.rowHeight},
            {"icon", frame.icon},
            {"titleText", nameOf(titleTextNames, frame.titleText)}};
}

void readAppearance(const Reader& reader, Appearance& look) {
    reader.read("theme", look.theme);
    reader.read("freshLook", look.freshLook);
    const Reader accent(reader.child("accent"));
    accent.read("source", accentNames, look.accent.source);
    accent.read("color", look.accent.own);
    reader.read("toolbarIcons", iconNames, look.toolbarIcons);
    readFrame(reader.child("window"), look.frame);
    const Reader words(reader.child("text"));
    words.read("font", look.text.fontFamily);
    words.read("size", look.text.fontSize, 0, 72);
    words.read("boldKeywords", choiceNames, look.text.boldKeywords);
    words.read("italicComments", choiceNames, look.text.italicComments);
    reader.read("lineSpacing", look.lineSpacing, 0, 30);
    reader.read("adaptOwnLanguages", look.adaptOwnLanguages);
}

void writeAppearance(Json& document, const Appearance& look) {
    document["theme"] = look.theme;
    document["freshLook"] = look.freshLook;
    document["accent"] = {{"source", nameOf(accentNames, look.accent.source)}, {"color", toHex(look.accent.own)}};
    document["toolbarIcons"] = nameOf(iconNames, look.toolbarIcons);
    document["window"] = writeFrame(look.frame);
    document["text"] = {{"font", look.text.fontFamily},
                        {"size", look.text.fontSize},
                        {"boldKeywords", nameOf(choiceNames, look.text.boldKeywords)},
                        {"italicComments", nameOf(choiceNames, look.text.italicComments)}};
    document["lineSpacing"] = look.lineSpacing;
    document["adaptOwnLanguages"] = look.adaptOwnLanguages;
}

[[nodiscard]] Preset readPreset(const Json& object) {
    Preset preset;
    const Reader reader(object);
    reader.read("name", preset.name);
    readAppearance(reader, preset);
    reader.read("options", preset.options);
    reader.read("dialogFont", preset.dialogFont);
    return preset;
}

[[nodiscard]] Json writePreset(const Preset& preset) {
    Json object{{"name", preset.name}};
    writeAppearance(object, preset);
    object["options"] = preset.options;
    object["dialogFont"] = preset.dialogFont;
    return object;
}

[[nodiscard]] std::vector<Theme> readThemes(const Json& object) {
    std::vector<Theme> themes;
    for (const auto& [id, entry] : object.items()) {
        try {
            Theme theme = parseTheme(entry.dump());
            theme.id = id;
            themes.push_back(std::move(theme));
        } catch (const std::exception&) {
            continue; // the others may be fine
        }
    }
    return themes;
}

[[nodiscard]] Json writeThemes(const std::vector<Theme>& themes) {
    Json object = Json::object();
    for (const auto& theme : themes) {
        object[theme.id] = Json::parse(serializeTheme(theme));
    }
    return object;
}

[[nodiscard]] std::string written(const Json& document) {
    return document.dump(2, ' ', false, Json::error_handler_t::replace) + "\n";
}

[[nodiscard]] std::string timeText(int minutes) {
    std::string text = "00:00";
    text[0] = static_cast<char>('0' + minutes / 600);
    text[1] = static_cast<char>('0' + minutes / 60 % 10);
    text[3] = static_cast<char>('0' + minutes % 60 / 10);
    text[4] = static_cast<char>('0' + minutes % 10);
    return text;
}

} // namespace

bool Automation::wantsDark(bool windowsIsDark, int minutes) const {
    if (mode == Mode::FollowWindows) {
        return windowsIsDark;
    }
    if (dayStart <= nightStart) {
        return minutes < dayStart || minutes >= nightStart;
    }
    return minutes >= nightStart && minutes < dayStart;
}

bool sameLook(const Preset& one, const Preset& other) {
    return static_cast<const Appearance&>(one) == other &&
           (one.dialogFont == other.dialogFont || one.dialogFont.empty() || other.dialogFont.empty()) &&
           std::all_of(one.options.begin(), one.options.end(), [&other](const auto& option) {
               const auto found = other.options.find(option.first);
               return found == other.options.end() || found->second == option.second;
           });
}

Settings parseSettings(std::string_view text) {
    const Json document = Json::parse(text, nullptr, false, true);
    if (document.is_discarded() || !document.is_object()) {
        throw std::invalid_argument("The settings are not valid JSON.");
    }
    Settings settings;
    const Reader reader(document);
    readAppearance(reader, settings);
    reader.read("favorites", settings.favorites);
    reader.read("preset", settings.preset);
    reader.read("original", settings.original);
    reader.read("setAside", settings.setAside);
    reader.read("broughtBack", settings.broughtBack);
    reader.read("welcomed", settings.welcomed);

    const Reader automation(reader.child("automation"));
    automation.read("mode", modeNames, settings.automation.mode);
    automation.read("light", settings.automation.lightTheme);
    automation.read("dark", settings.automation.darkTheme);
    automation.read("lightPreset", settings.automation.lightPreset);
    automation.read("darkPreset", settings.automation.darkPreset);
    automation.readTime("dayStart", settings.automation.dayStart);
    automation.readTime("nightStart", settings.automation.nightStart);

    if (const auto* layouts = reader.find("layouts"); layouts != nullptr && layouts->is_array()) {
        for (const auto& entry : *layouts) {
            if (!entry.is_object()) {
                continue;
            }
            Layout layout;
            const Reader item(entry);
            item.read("name", layout.name);
            item.read("options", layout.options);
            readFrame(item.child("window"), layout.frame);
            if (!layout.name.empty()) {
                settings.layouts.push_back(std::move(layout));
            }
        }
    }
    if (const auto* presets = reader.find("presets"); presets != nullptr && presets->is_array()) {
        for (const auto& entry : *presets) {
            if (!entry.is_object()) {
                continue;
            }
            Preset preset = readPreset(entry);
            const auto taken = [&preset](const Preset& other) { return other.name == preset.name; };
            if (!preset.name.empty() && std::none_of(settings.presets.begin(), settings.presets.end(), taken)) {
                settings.presets.push_back(std::move(preset));
            }
        }
    }
    if (const auto* before = reader.find("before"); before != nullptr && before->is_object()) {
        settings.before = readPreset(*before);
    }
    return settings;
}

std::string serializeSettings(const Settings& settings) {
    Json document;
    document["version"] = 1;
    writeAppearance(document, settings);
    document["automation"] = {{"mode", nameOf(modeNames, settings.automation.mode)},
                              {"light", settings.automation.lightTheme},
                              {"dark", settings.automation.darkTheme},
                              {"lightPreset", settings.automation.lightPreset},
                              {"darkPreset", settings.automation.darkPreset},
                              {"dayStart", timeText(settings.automation.dayStart)},
                              {"nightStart", timeText(settings.automation.nightStart)}};
    document["favorites"] = settings.favorites;
    Json layouts = Json::array();
    for (const auto& layout : settings.layouts) {
        layouts.push_back({{"name", layout.name}, {"window", writeFrame(layout.frame)}, {"options", layout.options}});
    }
    document["layouts"] = std::move(layouts);
    Json presets = Json::array();
    for (const auto& preset : settings.presets) {
        presets.push_back(writePreset(preset));
    }
    document["presets"] = std::move(presets);
    document["preset"] = settings.preset;
    if (settings.before) {
        document["before"] = writePreset(*settings.before);
    }
    document["original"] = settings.original;
    document["setAside"] = settings.setAside;
    document["broughtBack"] = settings.broughtBack;
    document["welcomed"] = settings.welcomed;
    return written(document);
}

std::optional<Backup> parseBackup(std::string_view text) {
    const Json document = Json::parse(text, nullptr, false, true);
    if (!document.is_object() || !document.contains("automation") || !document.contains("layouts")) {
        return std::nullopt;
    }
    Backup backup;
    backup.settings = parseSettings(text);
    const Reader reader(document);
    reader.read("options", backup.options);
    reader.read("dialogFont", backup.dialogFont);
    backup.themes = readThemes(reader.child("themes"));
    return backup;
}

std::string serializeBackup(const Backup& backup) {
    Json document = Json::parse(serializeSettings(backup.settings));
    for (const char* name : {"original", "freshLook", "setAside", "broughtBack", "welcomed", "preset", "before"}) {
        document.erase(name); // these belong to this computer
    }
    document["options"] = backup.options;
    document["dialogFont"] = backup.dialogFont;
    document["themes"] = writeThemes(backup.themes);
    return written(document);
}

std::optional<SharedPreset> parsePreset(std::string_view text) {
    const Json document = Json::parse(text, nullptr, false, true);
    if (!document.is_object()) {
        return std::nullopt;
    }
    const Reader reader(document);
    SharedPreset shared{readPreset(reader.child("preset")), readThemes(reader.child("themes"))};
    return shared.preset.name.empty() ? std::nullopt : std::optional(std::move(shared));
}

std::string serializePreset(const SharedPreset& shared) {
    return written({{"version", 1}, {"preset", writePreset(shared.preset)}, {"themes", writeThemes(shared.themes)}});
}

} // namespace nppthemes
