#include "core/CodeThemeImport.h"

#include <initializer_list>
#include <map>
#include <stdexcept>
#include <vector>

#include <nlohmann/json.hpp>

namespace nppthemes {
namespace {

using nlohmann::json;

struct TokenRule {
    std::string scope; // "" is the theme's default
    std::optional<std::string> color;
    std::optional<std::string> fontStyle;
};

/// Everything of a theme and the themes it includes, later entries win.
struct Source {
    std::map<std::string, std::string> colors;
    std::vector<TokenRule> tokens;
    std::string name;
    std::string type;
};

[[nodiscard]] std::string trimmed(std::string_view text) {
    const auto from = text.find_first_not_of(" \t\r\n");
    if (from == std::string_view::npos) {
        return {};
    }
    return std::string(text.substr(from, text.find_last_not_of(" \t\r\n") - from + 1));
}

/// Many themes leave a comma behind the last entry, which JSON does not allow.
[[nodiscard]] std::string withoutTrailingCommas(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    bool inString = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (inString) {
            result += c;
            if (c == '\\' && i + 1 < text.size()) {
                result += text[++i];
            } else if (c == '"') {
                inString = false;
            }
            continue;
        }
        if (c == '"') {
            inString = true;
        } else if (c == '/' && i + 1 < text.size() && text[i + 1] == '/') {
            while (i < text.size() && text[i] != '\n') {
                ++i;
            }
            result += '\n';
            continue;
        } else if (c == '/' && i + 1 < text.size() && text[i + 1] == '*') {
            const auto end = text.find("*/", i + 2);
            i = end == std::string_view::npos ? text.size() : end + 1;
            continue;
        } else if (c == '}' || c == ']') {
            const auto last = result.find_last_not_of(" \t\r\n");
            if (last != std::string::npos && result[last] == ',') {
                result.erase(last, 1);
            }
        }
        result += c;
    }
    return result;
}

void addScopes(Source& source, const json& entry) {
    const auto settings = entry.find("settings");
    if (settings == entry.end() || !settings->is_object()) {
        return;
    }
    TokenRule rule;
    if (const auto color = settings->find("foreground"); color != settings->end() && color->is_string()) {
        rule.color = color->get<std::string>();
    }
    if (const auto style = settings->find("fontStyle"); style != settings->end() && style->is_string()) {
        rule.fontStyle = style->get<std::string>();
    }
    const auto add = [&](std::string_view scopes) {
        while (true) {
            const auto comma = scopes.find(',');
            rule.scope = trimmed(scopes.substr(0, comma));
            source.tokens.push_back(rule);
            if (comma == std::string_view::npos) {
                break;
            }
            scopes.remove_prefix(comma + 1);
        }
    };
    const auto scope = entry.find("scope");
    if (scope == entry.end()) {
        add("");
    } else if (scope->is_string()) {
        add(scope->get<std::string>());
    } else if (scope->is_array()) {
        for (const auto& item : *scope) {
            if (item.is_string()) {
                add(item.get<std::string>());
            }
        }
    }
}

void collect(std::string_view text, Source& source,
             const std::function<std::optional<std::string>(const std::string&)>& loadInclude, int depth) {
    json document;
    try {
        document = json::parse(withoutTrailingCommas(text));
    } catch (const json::exception&) {
        throw std::invalid_argument("The file is not valid JSON.");
    }
    if (!document.is_object()) {
        throw std::invalid_argument("The file is not a Visual Studio Code theme.");
    }
    if (const auto include = document.find("include");
        include != document.end() && include->is_string() && depth < 5 && loadInclude) {
        if (const auto included = loadInclude(include->get<std::string>())) {
            collect(*included, source, loadInclude, depth + 1);
        }
    }
    if (const auto colors = document.find("colors"); colors != document.end() && colors->is_object()) {
        for (const auto& [key, value] : colors->items()) {
            if (value.is_string()) {
                source.colors[key] = value.get<std::string>();
            }
        }
    }
    for (const char* key : {"tokenColors", "settings"}) {
        if (const auto tokens = document.find(key); tokens != document.end() && tokens->is_array()) {
            for (const auto& entry : *tokens) {
                addScopes(source, entry);
            }
            break;
        }
    }
    if (const auto name = document.find("name"); name != document.end() && name->is_string()) {
        source.name = name->get<std::string>();
    }
    if (const auto type = document.find("type"); type != document.end() && type->is_string()) {
        source.type = type->get<std::string>();
    }
}

/// The rule that applies to `scope`: the most specific one, and of equal ones the last.
[[nodiscard]] TextStyle styleFor(const Source& source, std::string_view scope, Color background) {
    TextStyle style;
    std::size_t colorLength = 0;
    std::size_t fontLength = 0;
    for (const auto& rule : source.tokens) {
        if (rule.scope.empty() || rule.scope.find(' ') != std::string::npos) {
            continue; // the default and rules for special surroundings
        }
        const bool matches = scope == rule.scope || (scope.starts_with(rule.scope) && scope[rule.scope.size()] == '.');
        if (!matches) {
            continue;
        }
        if (rule.color && rule.scope.size() >= colorLength) {
            if (const auto color = parseColor(*rule.color, background)) {
                style.color = color;
                colorLength = rule.scope.size();
            }
        }
        if (rule.fontStyle && rule.scope.size() >= fontLength) {
            style.bold = rule.fontStyle->find("bold") != std::string::npos;
            style.italic = rule.fontStyle->find("italic") != std::string::npos;
            style.underline = rule.fontStyle->find("underline") != std::string::npos;
            fontLength = rule.scope.size();
        }
    }
    return style;
}

struct RoleScopes {
    Role role;
    std::initializer_list<std::string_view> scopes;
};

} // namespace

Theme importCodeTheme(std::string_view text, std::string_view fallbackName,
                      const std::function<std::optional<std::string>(const std::string&)>& loadInclude) {
    Source source;
    collect(text, source, loadInclude, 0);
    if (source.colors.empty() && source.tokens.empty()) {
        throw std::invalid_argument("The file is not a Visual Studio Code theme.");
    }

    Theme theme;
    theme.name = source.name.empty() ? std::string(fallbackName) : source.name;
    theme.id = makeThemeId(theme.name);

    const auto find = [&](std::initializer_list<const char*> keys, Color backdrop) -> std::optional<Color> {
        for (const char* key : keys) {
            if (const auto entry = source.colors.find(key); entry != source.colors.end()) {
                if (const auto color = parseColor(entry->second, backdrop)) {
                    return color;
                }
            }
        }
        return std::nullopt;
    };

    const auto declaredBackground = find({"editor.background"}, {});
    theme.dark = declaredBackground ? isDark(*declaredBackground) : source.type != "light" && source.type != "hcLight";
    const Color bg = declaredBackground.value_or(theme.dark ? rgb(0x1e1e1e) : rgb(0xffffff));
    std::optional<Color> defaultText;
    for (const auto& rule : source.tokens) {
        if (rule.scope.empty() && rule.color) {
            defaultText = parseColor(*rule.color, bg);
        }
    }
    const auto foreground = find({"editor.foreground"}, bg);
    const Color fg = foreground    ? *foreground
                     : defaultText ? *defaultText
                                   : find({"foreground"}, bg).value_or(theme.dark ? rgb(0xd4d4d4) : rgb(0x1f1f1f));
    theme[Slot::Background] = bg;
    theme[Slot::Foreground] = fg;

    // Window
    const auto window = find({"sideBar.background", "menu.background", "titleBar.activeBackground",
                              "editorWidget.background", "activityBar.background"},
                             bg);
    theme[Slot::Window] = window;
    const Color frame = window.value_or(bg);
    theme[Slot::Bar] =
        find({"tab.inactiveBackground", "editorGroupHeader.tabsBackground", "statusBar.background"}, frame);
    theme[Slot::Input] = find({"tab.activeBackground"}, bg).value_or(bg);
    theme[Slot::Hover] = find({"list.hoverBackground", "menu.selectionBackground", "toolbar.hoverBackground"}, frame);
    theme[Slot::Border] = find({"menu.border", "input.border", "dropdown.border", "sideBar.border", "panel.border",
                                "editorGroup.border", "editorWidget.border"},
                               frame);
    const auto readable = [&](std::optional<Color> color, double minimum) -> std::optional<Color> {
        return color && contrast(*color, frame) >= minimum ? color : std::nullopt;
    };
    theme[Slot::WindowText] = readable(
        find({"menu.foreground", "sideBar.foreground", "foreground", "titleBar.activeForeground"}, frame), 6.0);
    theme[Slot::MutedText] =
        readable(find({"descriptionForeground", "tab.inactiveForeground", "titleBar.inactiveForeground"}, frame), 3.5);
    theme[Slot::DisabledText] = readable(find({"disabledForeground", "input.placeholderForeground"}, frame), 1.8);
    theme[Slot::Link] = readable(find({"textLink.foreground", "editorLink.activeForeground"}, frame), 4.0);
    theme[Slot::ErrorBackground] = find({"inputValidation.errorBackground"}, frame);
    theme[Slot::TitleBar] = find({"titleBar.activeBackground"}, frame);
    if (const auto title = find({"titleBar.activeForeground"}, frame);
        title && contrast(*title, theme[Slot::TitleBar].value_or(frame)) >= 4.5) {
        theme[Slot::TitleText] = title;
    }
    // The accent is the most colorful of the places themes use for it.
    double strongest = 0.045;
    for (const char* key : {"tab.activeBorderTop", "focusBorder", "button.background", "activityBarBadge.background",
                            "progressBar.background", "tab.activeBorder", "panelTitle.activeBorder", "badge.background",
                            "editorCursor.foreground", "textLink.foreground"}) {
        const auto candidate = find({key}, frame);
        if (candidate && toOklch(*candidate).c > strongest && contrast(*candidate, frame) >= 2.5) {
            strongest = toOklch(*candidate).c + 0.03; // an earlier place wins unless a later one is clearly stronger
            theme[Slot::Accent] = candidate;
        }
    }

    // Text area
    const auto visible = [&](std::optional<Color> color, double minimum) -> std::optional<Color> {
        return color && contrast(*color, bg) >= minimum ? color : std::nullopt;
    };
    theme[Slot::Selection] = visible(find({"editor.selectionBackground"}, bg), 1.12);
    theme[Slot::CurrentLine] = visible(find({"editor.lineHighlightBackground"}, bg), 1.02);
    theme[Slot::Caret] = visible(find({"editorCursor.foreground"}, bg), 2.0);
    theme[Slot::Gutter] = find({"editorGutter.background"}, bg);
    theme[Slot::LineNumber] = visible(find({"editorLineNumber.foreground"}, bg), 1.6);
    theme[Slot::IndentGuide] =
        visible(find({"editorIndentGuide.background1", "editorIndentGuide.background"}, bg), 1.1);
    theme[Slot::Whitespace] = visible(find({"editorWhitespace.foreground"}, bg), 1.2);
    theme[Slot::EdgeLine] = visible(find({"editorRuler.foreground"}, bg), 1.08);
    theme[Slot::HistoryModified] = visible(find({"editorGutter.modifiedBackground"}, bg), 1.8);
    theme[Slot::HistorySaved] = visible(find({"editorGutter.addedBackground"}, bg), 1.8);

    // Code
    static const RoleScopes roles[] = {
        {Role::Comment, {"comment.line", "comment"}},
        {Role::DocComment, {"comment.block.documentation", "comment.block"}},
        {Role::DocTag, {"storage.type.class.jsdoc", "keyword.other.documentation", "comment.block.documentation.tag"}},
        {Role::String, {"string.quoted.double", "string.quoted", "string"}},
        {Role::Escape, {"constant.character.escape", "constant.character"}},
        {Role::Regex, {"string.regexp", "string.regex"}},
        {Role::Number, {"constant.numeric", "constant"}},
        {Role::Constant, {"constant.language", "constant"}},
        {Role::Keyword, {"keyword.control", "keyword", "storage"}},
        {Role::Type,
         {"entity.name.type.class", "entity.name.type", "entity.name.class", "support.type", "support.class",
          "storage.type"}},
        {Role::Function, {"entity.name.function", "support.function", "meta.function-call"}},
        {Role::Builtin, {"support.function.builtin", "support.function", "support"}},
        {Role::Variable, {"variable.other.readwrite", "variable.other", "variable"}},
        {Role::Property,
         {"support.type.property-name.json", "support.type.property-name", "variable.other.property",
          "meta.property-name"}},
        {Role::Operator, {"keyword.operator"}},
        {Role::Preprocessor,
         {"meta.preprocessor", "keyword.control.directive", "keyword.other.preprocessor", "storage.type.annotation",
          "meta.decorator"}},
        {Role::Tag, {"entity.name.tag"}},
        {Role::Attribute, {"entity.other.attribute-name"}},
        {Role::Heading, {"markup.heading", "entity.name.section"}},
        {Role::Link, {"markup.underline.link", "string.other.link"}},
        {Role::Label, {"entity.name.label", "constant.other.label"}},
        {Role::Error, {"invalid.illegal", "invalid"}},
        {Role::Added, {"markup.inserted"}},
        {Role::Removed, {"markup.deleted"}},
        {Role::Changed, {"markup.changed"}},
    };
    for (const auto& entry : roles) {
        for (const auto scope : entry.scopes) {
            const auto style = styleFor(source, scope, bg);
            if (style.color && contrast(*style.color, bg) >= 1.5) {
                theme[entry.role] = style;
                break;
            }
        }
    }
    for (const auto& [role, key] : {std::pair{Role::Error, "editorError.foreground"},
                                    std::pair{Role::Added, "gitDecoration.addedResourceForeground"},
                                    std::pair{Role::Removed, "gitDecoration.deletedResourceForeground"},
                                    std::pair{Role::Changed, "gitDecoration.modifiedResourceForeground"}}) {
        if (!theme[role].color) {
            theme[role].color = visible(find({key}, bg), 2.5);
        }
    }
    return theme;
}

} // namespace nppthemes
