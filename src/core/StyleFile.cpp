#include "core/StyleFile.h"

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>

#include <pugixml.hpp>

#include "core/StyleMap.h"

namespace nppthemes {
namespace {

constexpr int boldFlag = 1;
constexpr int italicFlag = 2;
constexpr int underlineFlag = 4;

[[nodiscard]] std::string styleKey(std::string_view lexer, const pugi::xml_node& style) {
    std::string key(lexer);
    key += '\n';
    key += style.attribute("styleID").as_string();
    key += '\n';
    key += style.attribute("name").as_string();
    return key;
}

struct StyleDocument {
    pugi::xml_document xml;
    pugi::xml_node lexers;
    pugi::xml_node globals;

    explicit StyleDocument(std::string_view text) {
        if (!xml.load_buffer(text.data(), text.size(), pugi::parse_default, pugi::encoding_utf8)) {
            throw std::runtime_error("The style file cannot be read.");
        }
        const auto root = xml.child("NotepadPlus");
        lexers = root.child("LexerStyles");
        globals = root.child("GlobalStyles");
        if (!lexers || !globals) {
            throw std::runtime_error("The file is not a Notepad++ style file.");
        }
    }

    [[nodiscard]] pugi::xml_node global(const char* name) const {
        return globals.find_child_by_attribute("WidgetStyle", "name", name);
    }
};

void setAttribute(pugi::xml_node node, const char* name, const std::string& value) {
    auto attribute = node.attribute(name);
    if (!attribute) {
        attribute = node.append_attribute(name);
    }
    attribute.set_value(value.c_str());
}

void setColor(pugi::xml_node node, const char* name, Color color) {
    setAttribute(node, name, toStyleHex(color));
}

/// What one style looks like. Unset values stay as they are in the model.
struct Look {
    std::optional<Color> text;
    std::optional<Color> background;
    int flags{};
};

[[nodiscard]] int flagsOf(const ResolvedStyle& style) {
    return (style.bold ? boldFlag : 0) | (style.italic ? italicFlag : 0) | (style.underline ? underlineFlag : 0);
}

[[nodiscard]] bool applies(TextOptions::Choice choice, bool themeValue) {
    return choice == TextOptions::Choice::FromTheme ? themeValue : choice == TextOptions::Choice::On;
}

[[nodiscard]] int roleFlags(Role role, const Palette& palette, const TextOptions& options) {
    int flags = flagsOf(palette[role]);
    if (role == Role::Keyword) {
        flags = (flags & ~boldFlag) | (applies(options.boldKeywords, palette[role].bold) ? boldFlag : 0);
    }
    if (role == Role::Comment || role == Role::DocComment || role == Role::DocTag) {
        flags = (flags & ~italicFlag) | (applies(options.italicComments, palette[role].italic) ? italicFlag : 0);
    }
    return flags;
}

/// "BOLD RED on BLUE", the names of the ANSI escape sequence language.
[[nodiscard]] Look ansiLook(std::string_view name, const Palette& palette) {
    constexpr std::array<std::string_view, 8> names{"BLACK", "RED",     "GREEN", "YELLOW",
                                                    "BLUE",  "MAGENTA", "CYAN",  "WHITE"};
    Look look{palette[Slot::Foreground], palette[Slot::Background], 0};
    if (name.starts_with("BOLD ")) {
        look.flags = boldFlag;
        name.remove_prefix(5);
    }
    const auto split = name.find(" on ");
    if (split == std::string_view::npos) {
        return look;
    }
    const auto colorNamed = [&](std::string_view wanted) -> std::optional<Color> {
        const auto found = std::find(names.begin(), names.end(), wanted);
        if (found == names.end()) {
            return std::nullopt;
        }
        return ansiColor(palette, static_cast<int>(found - names.begin()));
    };
    if (const auto text = colorNamed(name.substr(0, split))) {
        look.text = text;
    }
    if (const auto background = colorNamed(name.substr(split + 4))) {
        look.background = background;
        if (look.text) {
            look.text = ensureContrast(*look.text, *background, 2.5);
        }
    }
    return look;
}

/// "ANSI COLOR BRIGHT RED", the names of the build output language.
[[nodiscard]] Color buildOutputColor(std::string_view name, const Palette& palette) {
    constexpr std::array<std::pair<std::string_view, int>, 9> colors{{{"BLACK", 0},
                                                                      {"RED", 1},
                                                                      {"GREEN", 2},
                                                                      {"BROWN", 3},
                                                                      {"YELLOW", 3},
                                                                      {"BLUE", 4},
                                                                      {"MAGENTA", 5},
                                                                      {"CYAN", 6},
                                                                      {"WHITE", 7}}};
    if (name.find("GRAY") != std::string_view::npos) {
        return mix(palette[Slot::Background], palette[Slot::Foreground], 0.6);
    }
    for (const auto& [word, index] : colors) {
        if (name.ends_with(word)) {
            return ansiColor(palette, index);
        }
    }
    return palette[Slot::Foreground];
}

[[nodiscard]] Look searchResultLook(std::string_view name, const Palette& palette) {
    const Color background = palette[Slot::Background];
    const Color text = palette[Slot::Foreground];
    if (name == "Search Header") {
        const Color band = mix(background, palette[Slot::Accent], 0.25);
        return {ensureContrast(text, band, 4.5), band, boldFlag};
    }
    if (name == "File Header") {
        const Color band = mix(background, text, 0.08);
        return {ensureContrast(palette[Role::Heading].color, band, 4.0), band, boldFlag};
    }
    if (name == "Line Number") {
        return {palette[Slot::LineNumber], background, 0};
    }
    if (name == "Hit Word") {
        const Color band = mix(background, palette[Slot::SearchMatch], 0.28);
        return {ensureContrast(palette[Slot::SearchMatch], band, 4.5), band, boldFlag};
    }
    return {text, background, 0};
}

[[nodiscard]] Look lexerLook(std::string_view lexer, std::string_view name, const Palette& palette,
                             const TextOptions& options) {
    if (lexer == "searchResult") {
        return searchResultLook(name, palette);
    }
    if (lexer == "escseq" && name.find(" on ") != std::string_view::npos) {
        return ansiLook(name, palette);
    }
    if (lexer == "errorlist" && name.starts_with("ANSI COLOR")) {
        return {buildOutputColor(name, palette), palette[Slot::Background], 0};
    }
    const Role role = roleForStyle(lexer, name);
    return {palette[role].color, palette[Slot::Background], roleFlags(role, palette, options)};
}

struct GlobalRule {
    const char* name;
    std::optional<Slot> text;
    std::optional<Slot> background;
};

constexpr GlobalRule globalRules[] = {
    {"Default Style", Slot::Foreground, Slot::Background},
    {"Indent guideline style", Slot::IndentGuide, Slot::Background},
    {"Brace highlight style", Slot::Brace, Slot::Background},
    {"Bad brace colour", Slot::BraceBad, Slot::Background},
    {"Current line background colour", {}, Slot::CurrentLine},
    {"Selected text colour", Slot::SelectionText, Slot::Selection},
    {"Multi-selected text color", {}, Slot::ExtraSelection},
    {"Caret colour", Slot::Caret, {}},
    {"Multi-edit carets color", Slot::ExtraCaret, {}},
    {"Edge colour", Slot::EdgeLine, {}},
    {"Line number margin", Slot::LineNumber, Slot::Gutter},
    {"Bookmark margin", {}, Slot::Gutter},
    {"Change History margin", {}, Slot::Gutter},
    {"Change History modified", Slot::HistoryModified, Slot::HistoryModified},
    {"Change History revert modified", Slot::HistoryRevertedModified, Slot::HistoryRevertedModified},
    {"Change History revert origin", Slot::HistoryReverted, Slot::HistoryReverted},
    {"Change History saved", Slot::HistorySaved, Slot::HistorySaved},
    {"Fold", Slot::FoldLines, Slot::Gutter},
    {"Fold active", Slot::FoldActive, {}},
    {"Fold margin", Slot::Gutter, Slot::Gutter},
    {"White space symbol", Slot::Whitespace, {}},
    {"Smart Highlighting", {}, Slot::WordHighlight},
    {"Find Mark Style", {}, Slot::MarkedText},
    {"Mark Style 1", {}, Slot::Mark1},
    {"Mark Style 2", {}, Slot::Mark2},
    {"Mark Style 3", {}, Slot::Mark3},
    {"Mark Style 4", {}, Slot::Mark4},
    {"Mark Style 5", {}, Slot::Mark5},
    {"Find matches highlight all", {}, Slot::SearchMatch},
    {"Incremental highlight all", {}, Slot::SearchMatch}, // the same style before Notepad++ 8.8
    {"Tags match highlighting", {}, Slot::TagMatch},
    {"Tags attribute", {}, Slot::TagAttribute},
    {"Active tab focused indicator", Slot::Accent, {}},
    {"Active tab text", Slot::WindowText, {}},
    {"Inactive tabs", Slot::MutedText, Slot::Bar},
    {"Tab color 1", {}, Slot::Tab1},
    {"Tab color 2", {}, Slot::Tab2},
    {"Tab color 3", {}, Slot::Tab3},
    {"Tab color 4", {}, Slot::Tab4},
    {"Tab color 5", {}, Slot::Tab5},
    {"Tab color dark mode 1", {}, Slot::Tab1},
    {"Tab color dark mode 2", {}, Slot::Tab2},
    {"Tab color dark mode 3", {}, Slot::Tab3},
    {"Tab color dark mode 4", {}, Slot::Tab4},
    {"Tab color dark mode 5", {}, Slot::Tab5},
    {"URL hovered", Slot::Link, {}},
    {"EOL custom color", Slot::Whitespace, {}},
    {"Non-printing characters custom color", Slot::Whitespace, {}},
    {"Global override", Slot::Foreground, Slot::Background},
};

void applyGlobals(const StyleDocument& document, const Palette& palette) {
    for (const auto& rule : globalRules) {
        const auto node = document.global(rule.name);
        if (!node) {
            continue;
        }
        if (rule.text) {
            setColor(node, "fgColor", palette[*rule.text]);
        }
        if (rule.background) {
            setColor(node, "bgColor", palette[*rule.background]);
        }
    }
    const auto text = [&](const char* name, Color color) {
        if (const auto node = document.global(name)) {
            setColor(node, "fgColor", color);
        }
    };
    const Color window = palette[Slot::Window];
    text("Active tab unfocused indicator", mix(palette[Slot::Accent], window, 0.55));
    text("Find status: Not found", ensureContrast(palette[Role::Error].color, window, 4.0));
    text("Find status: Message", palette[Slot::Link]);
    text("Find status: Search end reached", ensureContrast(ansiColor(palette, 2), window, 4.0));
    if (const auto map = document.global("Document map")) {
        setColor(map, "fgColor", palette[Slot::Accent]);
        setColor(map, "bgColor", palette[Slot::Foreground]);
    }
}

/// Copies what belongs to the user rather than to a theme: file extensions and own keywords.
void carryOver(const StyleDocument& from, const StyleDocument& to) {
    for (auto lexer = from.lexers.child("LexerType"); lexer; lexer = lexer.next_sibling("LexerType")) {
        const char* name = lexer.attribute("name").as_string();
        const std::string extensions = lexer.attribute("ext").as_string();
        std::map<std::string, std::string> keywords;
        for (auto style = lexer.child("WordsStyle"); style; style = style.next_sibling("WordsStyle")) {
            const std::string words = style.child_value();
            if (!words.empty()) {
                keywords[styleKey(name, style)] = words;
            }
        }
        if (extensions.empty() && keywords.empty()) {
            continue;
        }
        const auto target = to.lexers.find_child_by_attribute("LexerType", "name", name);
        if (!target) {
            continue;
        }
        if (!extensions.empty()) {
            setAttribute(target, "ext", extensions);
        }
        for (auto style = target.child("WordsStyle"); style; style = style.next_sibling("WordsStyle")) {
            if (const auto found = keywords.find(styleKey(name, style)); found != keywords.end()) {
                style.text().set(found->second.c_str());
            }
        }
    }
}

[[nodiscard]] std::optional<Color> readColor(const pugi::xml_node& node, const char* attribute) {
    return node ? parseColor(node.attribute(attribute).as_string()) : std::nullopt;
}

/// Nothing for a file that is empty or damaged.
[[nodiscard]] std::optional<StyleDocument> readIfPossible(std::string_view xml) {
    std::optional<StyleDocument> document;
    try {
        if (!xml.empty()) {
            document.emplace(xml);
        }
    } catch (const std::runtime_error&) {
        document.reset();
    }
    return document;
}

[[nodiscard]] std::string textOf(const StyleDocument& document) {
    std::ostringstream output;
    document.xml.save(output, "    ", pugi::format_default, pugi::encoding_utf8);
    return output.str();
}

/// Everything about a style that can be seen.
struct Appearance {
    std::optional<Color> text;
    std::optional<Color> background;
    std::string font;
    int size{};
    int flags{};

    friend bool operator==(const Appearance&, const Appearance&) = default;
};

[[nodiscard]] std::unordered_map<std::string, Appearance> appearances(const StyleDocument& document) {
    std::unordered_map<std::string, Appearance> all;
    const auto add = [&all](std::string_view language, const pugi::xml_node& style) {
        all.emplace(styleKey(language, style),
                    Appearance{readColor(style, "fgColor"), readColor(style, "bgColor"),
                               style.attribute("fontName").as_string(), style.attribute("fontSize").as_int(),
                               style.attribute("fontStyle").as_int()});
    };
    for (const auto& lexer : document.lexers.children("LexerType")) {
        for (const auto& style : lexer.children("WordsStyle")) {
            add(lexer.attribute("name").as_string(), style);
        }
    }
    for (const auto& style : document.globals.children("WidgetStyle")) {
        add("", style);
    }
    return all;
}

} // namespace

std::string buildStyleFile(const StyleFileRequest& request) {
    const Theme& theme = *request.theme;
    const Palette& palette = *request.palette;
    const StyleDocument document(request.modelXml);
    const auto base = readIfPossible(request.baseXml);

    // A role whose color was edited replaces the base theme's own color in every language.
    std::array<bool, roleCount> edited{};
    std::unordered_map<std::string, pugi::xml_node> baseStyles;
    if (base) {
        const Theme original = importStyleFile(request.baseXml, theme.base);
        for (std::size_t i = 0; i < roleCount; ++i) {
            edited[i] = theme.syntax[i] != original.syntax[i];
        }
        for (auto lexer = base->lexers.child("LexerType"); lexer; lexer = lexer.next_sibling("LexerType")) {
            for (auto style = lexer.child("WordsStyle"); style; style = style.next_sibling("WordsStyle")) {
                baseStyles.emplace(styleKey(lexer.attribute("name").as_string(), style), style);
            }
        }
    }

    for (auto lexer = document.lexers.child("LexerType"); lexer; lexer = lexer.next_sibling("LexerType")) {
        const std::string language = lexer.attribute("name").as_string();
        for (auto style = lexer.child("WordsStyle"); style; style = style.next_sibling("WordsStyle")) {
            const std::string name = style.attribute("name").as_string();
            if (name == "Current line background colour") {
                setColor(style, "bgColor", palette[Slot::CurrentLine]);
                continue;
            }
            const Look look = lexerLook(language, name, palette, request.text);
            Color text = look.text.value_or(palette[Slot::Foreground]);
            Color background = look.background.value_or(palette[Slot::Background]);
            int flags = look.flags;
            const auto own = baseStyles.find(styleKey(language, style));
            if (own != baseStyles.end() && !edited[static_cast<std::size_t>(roleForStyle(language, name))]) {
                text = readColor(own->second, "fgColor").value_or(text);
                background = readColor(own->second, "bgColor").value_or(background);
                flags = own->second.attribute("fontStyle").as_int(flags);
            }
            setColor(style, "fgColor", text);
            setColor(style, "bgColor", background);
            setAttribute(style, "fontStyle", std::to_string(flags));
        }
    }

    applyGlobals(document, palette);
    std::optional<StyleDocument> previous;
    for (const auto& xml : request.previousXml) {
        if (previous = readIfPossible(xml); previous) {
            carryOver(*previous, document);
        }
    }

    const auto defaults = document.global("Default Style");
    const auto fontFrom = [&](const char* attribute, const std::string& wanted, const char* fallback) {
        if (!wanted.empty()) {
            return wanted;
        }
        const std::string kept = previous ? previous->global("Default Style").attribute(attribute).as_string() : "";
        return kept.empty() ? std::string(fallback) : kept;
    };
    const std::string family = fontFrom("fontName", request.text.fontFamily, "Consolas");
    const std::string size =
        fontFrom("fontSize", request.text.fontSize > 0 ? std::to_string(request.text.fontSize) : "", "10");
    for (const auto& style : {defaults, document.global("Global override")}) {
        if (style) {
            setAttribute(style, "fontName", family);
            setAttribute(style, "fontSize", size);
        }
    }

    return textOf(document);
}

std::string buildFreshStyleFile(std::string_view modelXml, std::span<const std::string> previousXml) {
    const StyleDocument document(modelXml);
    for (const auto& xml : previousXml) {
        if (const auto previous = readIfPossible(xml)) {
            carryOver(*previous, document);
        }
    }
    return textOf(document);
}

bool looksTheSame(std::string_view xml, std::string_view otherXml) {
    const auto styles = appearances(StyleDocument(xml));
    const auto others = appearances(StyleDocument(otherXml));
    return std::all_of(styles.begin(), styles.end(), [&others](const auto& entry) {
        const auto other = others.find(entry.first);
        return other == others.end() || other->second == entry.second;
    });
}

Theme importStyleFile(std::string_view xml, std::string_view name) {
    const StyleDocument document(xml);
    Theme theme;
    theme.name = name;
    theme.id = "npp-" + makeThemeId(name);
    theme.base = name;
    theme.origin = Theme::Origin::NotepadPlusPlus;

    const auto defaults = document.global("Default Style");
    theme[Slot::Background] = readColor(defaults, "bgColor");
    theme[Slot::Foreground] = readColor(defaults, "fgColor");
    if (!theme[Slot::Background] || !theme[Slot::Foreground]) {
        throw std::runtime_error("The style file has no default colors.");
    }
    theme.dark = isDark(*theme[Slot::Background]);

    struct Source {
        Slot slot;
        const char* style;
        const char* attribute;
    };
    constexpr Source sources[] = {
        {Slot::Selection, "Selected text colour", "bgColor"},
        {Slot::CurrentLine, "Current line background colour", "bgColor"},
        {Slot::Caret, "Caret colour", "fgColor"},
        {Slot::Gutter, "Line number margin", "bgColor"},
        {Slot::LineNumber, "Line number margin", "fgColor"},
        {Slot::FoldLines, "Fold", "fgColor"},
        {Slot::FoldActive, "Fold active", "fgColor"},
        {Slot::IndentGuide, "Indent guideline style", "fgColor"},
        {Slot::Whitespace, "White space symbol", "fgColor"},
        {Slot::Brace, "Brace highlight style", "fgColor"},
        {Slot::BraceBad, "Bad brace colour", "fgColor"},
        {Slot::EdgeLine, "Edge colour", "fgColor"},
        {Slot::WordHighlight, "Smart Highlighting", "bgColor"},
        {Slot::MarkedText, "Find Mark Style", "bgColor"},
        {Slot::TagMatch, "Tags match highlighting", "bgColor"},
        {Slot::TagAttribute, "Tags attribute", "bgColor"},
        {Slot::Mark1, "Mark Style 1", "bgColor"},
        {Slot::Mark2, "Mark Style 2", "bgColor"},
        {Slot::Mark3, "Mark Style 3", "bgColor"},
        {Slot::Mark4, "Mark Style 4", "bgColor"},
        {Slot::Mark5, "Mark Style 5", "bgColor"},
        {Slot::Accent, "Active tab focused indicator", "fgColor"},
    };
    for (const auto& source : sources) {
        theme[source.slot] = readColor(document.global(source.style), source.attribute);
    }

    // The color most languages use for a role stands for it. Languages people see most weigh more.
    std::array<std::map<std::uint32_t, int>, roleCount> votes;
    std::array<int, roleCount> bold{};
    std::array<int, roleCount> italic{};
    std::array<int, roleCount> total{};
    constexpr std::string_view common = " cpp cs java javascript.js python html css json php sql bash powershell ";
    for (auto lexer = document.lexers.child("LexerType"); lexer; lexer = lexer.next_sibling("LexerType")) {
        const std::string language = lexer.attribute("name").as_string();
        const int weight = common.find(" " + language + " ") != std::string_view::npos ? 8 : 1;
        if (language == "searchResult" || language == "escseq" || language == "errorlist") {
            continue;
        }
        for (auto style = lexer.child("WordsStyle"); style; style = style.next_sibling("WordsStyle")) {
            const auto color = readColor(style, "fgColor");
            const auto role = static_cast<std::size_t>(roleForStyle(language, style.attribute("name").as_string()));
            if (!color) {
                continue;
            }
            const int flags = style.attribute("fontStyle").as_int();
            votes[role][toColorRef(*color)] += weight;
            total[role] += weight;
            bold[role] += (flags & boldFlag) != 0 ? weight : 0;
            italic[role] += (flags & italicFlag) != 0 ? weight : 0;
        }
    }
    Theme preview = theme;
    for (std::size_t i = 0; i < roleCount; ++i) {
        const auto most = std::max_element(votes[i].begin(), votes[i].end(),
                                           [](const auto& a, const auto& b) { return a.second < b.second; });
        if (most != votes[i].end() && static_cast<Role>(i) != Role::Text) {
            preview.syntax[i] = {fromColorRef(most->first), bold[i] * 2 > total[i], italic[i] * 2 > total[i], false};
        }
    }
    // Notepad++'s stock orange says nothing about the theme, so the keyword color takes its place.
    if (theme[Slot::Accent] == rgb(0xFAAA3C) || !theme[Slot::Accent]) {
        preview[Slot::Accent] = ensureContrast(preview[Role::Keyword].color.value_or(*theme[Slot::Foreground]),
                                               *theme[Slot::Background], 3.0);
    }
    return preview;
}

std::string styleModelDate(std::string_view xml) {
    const auto at = xml.substr(0, 4096).find("modelDate=\"");
    if (at == std::string_view::npos) {
        return {};
    }
    const auto from = at + 11;
    const auto to = xml.find('"', from);
    return to == std::string_view::npos ? std::string{} : std::string(xml.substr(from, to - from));
}

} // namespace nppthemes
