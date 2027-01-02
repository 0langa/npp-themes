#include "core/Theme.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include <nlohmann/json.hpp>

namespace nppthemes {
namespace {

using enum ColorGroup;

constexpr std::array<ColorInfo, slotCount> slotInfo{{
    {"background", L"Background", L"Behind the text", Main},
    {"foreground", L"Text", L"Plain text and everything without its own color", Main},
    {"accent", L"Accent", L"Active tab line, focus and highlights", Main},
    {"window", L"Menus, toolbar and dialogs", L"The frame around the text", Window},
    {"bar", L"Inactive tabs and status bar", L"", Window},
    {"input", L"Active tab and text fields", L"", Window},
    {"hover", L"Hovered items", L"Menu entries, buttons and tabs under the mouse", Window},
    {"border", L"Borders", L"", Window},
    {"borderHover", L"Borders under the mouse", L"", Window},
    {"borderDisabled", L"Borders of disabled items", L"", Window},
    {"windowText", L"Text in the window", L"Menus, tabs and dialogs", Window},
    {"mutedText", L"Secondary text", L"Inactive tabs and hints", Window},
    {"disabledText", L"Disabled text", L"", Window},
    {"link", L"Links", L"", Window},
    {"errorBackground", L"Error background", L"Text fields with a problem", Window},
    {"titleBar", L"Title bar", L"", Window},
    {"titleText", L"Title bar text", L"", Window},
    {"windowBorder", L"Window border", L"The thin line around the window on Windows 11", Window},
    {"icons", L"Toolbar icons", L"", Window},
    {"selection", L"Selection", L"", Editor},
    {"selectionText", L"Selected text", L"Used when its own color is turned on for selected text", Editor},
    {"currentLine", L"Current line", L"", Editor},
    {"caret", L"Caret", L"", Editor},
    {"gutter", L"Margins", L"Behind line numbers and fold markers", Editor},
    {"lineNumber", L"Line numbers", L"", Editor},
    {"foldLines", L"Fold markers", L"", Editor},
    {"foldActive", L"Fold markers at the caret", L"", Editor},
    {"indentGuide", L"Indent guides", L"", Editor},
    {"whitespace", L"Spaces, tabs and line ends", L"When they are shown", Editor},
    {"brace", L"Matching brackets", L"", Editor},
    {"braceBad", L"Unmatched brackets", L"", Editor},
    {"edgeLine", L"Edge line", L"The vertical line at a set column", Editor},
    {"wordHighlight", L"Other uses of a word", L"Smart highlighting", Marks},
    {"searchMatch", L"Search matches", L"", Marks},
    {"markedText", L"Marked text", L"The Mark tab of the Find dialog", Marks},
    {"tagMatch", L"Matching tags", L"", Marks},
    {"tagAttribute", L"Attributes of matching tags", L"", Marks},
    {"extraSelection", L"Extra selections", L"Multi-editing", Marks},
    {"extraCaret", L"Extra carets", L"Multi-editing", Marks},
    {"historyModified", L"Changed lines", L"Change history", Marks},
    {"historySaved", L"Saved lines", L"Change history", Marks},
    {"historyReverted", L"Reverted lines", L"Change history", Marks},
    {"historyRevertedModified", L"Reverted and changed lines", L"Change history", Marks},
    {"mark1", L"Mark style 1", L"", Marks},
    {"mark2", L"Mark style 2", L"", Marks},
    {"mark3", L"Mark style 3", L"", Marks},
    {"mark4", L"Mark style 4", L"", Marks},
    {"mark5", L"Mark style 5", L"", Marks},
    {"tab1", L"Tab color 1", L"", Marks},
    {"tab2", L"Tab color 2", L"", Marks},
    {"tab3", L"Tab color 3", L"", Marks},
    {"tab4", L"Tab color 4", L"", Marks},
    {"tab5", L"Tab color 5", L"", Marks},
}};

constexpr std::array<ColorInfo, roleCount> roleInfo{{
    {"text", L"Names and plain code", L"", Syntax},
    {"comment", L"Comments", L"", Syntax},
    {"docComment", L"Documentation comments", L"", Syntax},
    {"docTag", L"Documentation tags", L"@param and the like", Syntax},
    {"string", L"Text in quotes", L"", Syntax},
    {"escape", L"Escape sequences", L"\\n, &amp; and the like", Syntax},
    {"regex", L"Regular expressions", L"", Syntax},
    {"number", L"Numbers", L"", Syntax},
    {"constant", L"Constants", L"true, null, symbols", Syntax},
    {"keyword", L"Keywords", L"if, return, class", Syntax},
    {"type", L"Types and classes", L"", Syntax},
    {"function", L"Functions", L"", Syntax},
    {"builtin", L"Built-in commands", L"", Syntax},
    {"variable", L"Variables", L"", Syntax},
    {"property", L"Properties and keys", L"JSON keys, CSS properties", Syntax},
    {"operator", L"Operators", L"", Syntax},
    {"preprocessor", L"Preprocessor and decorators", L"#include, @decorator", Syntax},
    {"tag", L"Tags", L"HTML and XML", Syntax},
    {"attribute", L"Attributes", L"HTML and XML", Syntax},
    {"heading", L"Headings and sections", L"", Syntax},
    {"link", L"Web addresses", L"", Syntax},
    {"label", L"Labels", L"", Syntax},
    {"error", L"Errors", L"", Syntax},
    {"added", L"Added lines", L"Diff files", Syntax},
    {"removed", L"Removed lines", L"Diff files", Syntax},
    {"changed", L"Changed lines", L"Diff files", Syntax},
}};

[[nodiscard]] double hueDistance(double a, double b) {
    const double d = std::fabs(std::fmod(a - b + 540.0, 360.0) - 180.0);
    return d;
}

/// The syntax color nearest to a hue, or a fallback that fits the theme when none is close.
[[nodiscard]] Color nearestHue(const Palette& palette, double hue, Color fallback) {
    const Color background = palette[Slot::Background];
    double best = 32.0;
    std::optional<Color> found;
    for (const auto& style : palette.syntax) {
        const auto lch = toOklch(style.color);
        if (lch.c < 0.05) {
            continue;
        }
        const double distance = hueDistance(lch.h, hue);
        if (distance < best) {
            best = distance;
            found = style.color;
        }
    }
    return ensureContrast(found.value_or(fallback), background, 3.0);
}

constexpr double redHue = 25.0;
constexpr double yellowHue = 90.0;
constexpr double greenHue = 145.0;
constexpr double cyanHue = 200.0;
constexpr double blueHue = 255.0;
constexpr double magentaHue = 325.0;

[[nodiscard]] Color hueFallback(bool dark, double hue) {
    return fromOklch({dark ? 0.75 : 0.52, 0.14, hue});
}

} // namespace

const ColorInfo& info(Slot slot) {
    return slotInfo[static_cast<std::size_t>(slot)];
}

const ColorInfo& info(Role role) {
    return roleInfo[static_cast<std::size_t>(role)];
}

Palette resolve(const Theme& theme) {
    Palette p;
    p.dark = theme.dark;
    const auto set = [&](Slot slot, Color derived) {
        p.colors[static_cast<std::size_t>(slot)] = theme[slot].value_or(derived);
    };
    const bool dark = theme.dark;

    set(Slot::Background, dark ? rgb(0x1e1f24) : rgb(0xffffff));
    set(Slot::Foreground, dark ? rgb(0xd8dbe2) : rgb(0x24272e));
    const Color bg = p[Slot::Background];
    const Color fg = p[Slot::Foreground];
    const auto keyword = theme[Role::Keyword].color;
    set(Slot::Accent, keyword.value_or(hueFallback(dark, blueHue)));
    const Color accent = p[Slot::Accent];

    // Syntax. Roles a theme leaves out borrow from the closest role it does define.
    const auto role = [&](Role target, Color fallback) {
        const auto& own = theme[target];
        p.syntax[static_cast<std::size_t>(target)] = {own.color.value_or(fallback), own.bold, own.italic,
                                                      own.underline};
    };
    const auto pick = [&](std::initializer_list<Role> candidates, Color fallback) {
        for (const Role candidate : candidates) {
            if (theme[candidate].color) {
                return *theme[candidate].color;
            }
        }
        return fallback;
    };
    role(Role::Text, fg);
    role(Role::Comment, mix(bg, fg, 0.5));
    const Color comment = p[Role::Comment].color;
    role(Role::DocComment, comment);
    role(Role::Keyword, accent);
    role(Role::DocTag, mix(p[Role::DocComment].color, p[Role::Keyword].color, 0.45));
    role(Role::String, hueFallback(dark, greenHue));
    role(Role::Number, pick({Role::Constant}, hueFallback(dark, 60.0)));
    role(Role::Constant, p[Role::Number].color);
    role(Role::Escape, pick({Role::Regex, Role::Constant}, p[Role::Number].color));
    role(Role::Regex, p[Role::Escape].color);
    role(Role::Type, pick({Role::Function}, hueFallback(dark, yellowHue)));
    role(Role::Function, pick({Role::Builtin}, hueFallback(dark, blueHue)));
    role(Role::Builtin, p[Role::Function].color);
    role(Role::Variable, fg);
    role(Role::Property, pick({Role::Attribute, Role::Variable}, fg));
    role(Role::Operator, fg);
    role(Role::Preprocessor, p[Role::Keyword].color);
    role(Role::Tag, p[Role::Keyword].color);
    role(Role::Attribute, pick({Role::Property}, p[Role::Type].color));
    role(Role::Heading, p[Role::Keyword].color);
    role(Role::Label, p[Role::Type].color);
    role(Role::Error, hueFallback(dark, redHue));
    role(Role::Link, accent);
    role(Role::Added, p[Role::String].color);
    role(Role::Removed, p[Role::Error].color);
    role(Role::Changed, p[Role::Number].color);

    // Window. The frame sits a step behind the text area: darker around dark text areas, grayer around light ones.
    const double backgroundLightness = toOklch(bg).l;
    const double frameStep = dark ? (backgroundLightness < 0.12 ? 0.045 : -0.028) : -0.028;
    set(Slot::Window, shiftLightness(bg, frameStep));
    const Color window = p[Slot::Window];
    set(Slot::Bar, shiftLightness(window, dark ? (backgroundLightness < 0.12 ? -0.02 : -0.02) : -0.025));
    set(Slot::Input, bg);
    set(Slot::WindowText, ensureContrast(fg, window, 7.0));
    const Color windowText = p[Slot::WindowText];
    set(Slot::Hover, mix(window, windowText, dark ? 0.13 : 0.1));
    set(Slot::Border, mix(window, windowText, dark ? 0.18 : 0.2));
    set(Slot::BorderHover, accent);
    set(Slot::BorderDisabled, mix(window, windowText, 0.1));
    set(Slot::MutedText, ensureContrast(mix(windowText, window, 0.3), window, 4.5));
    set(Slot::DisabledText, mix(windowText, window, 0.55));
    set(Slot::Link, ensureContrast(p[Role::Link].color, window, 4.5));
    set(Slot::ErrorBackground, mix(window, p[Role::Error].color, dark ? 0.45 : 0.3));
    set(Slot::TitleBar, window);
    set(Slot::TitleText, ensureContrast(windowText, p[Slot::TitleBar], 4.5));
    set(Slot::WindowBorder, p[Slot::Border]);
    set(Slot::Icons, ensureContrast(accent, window, 3.0));

    // Text area.
    set(Slot::Selection, mix(bg, accent, dark ? 0.3 : 0.22));
    set(Slot::SelectionText, ensureContrast(fg, p[Slot::Selection], 4.5));
    set(Slot::CurrentLine, mix(bg, fg, dark ? 0.07 : 0.05));
    set(Slot::Caret, accent);
    set(Slot::Gutter, bg);
    const Color gutter = p[Slot::Gutter];
    set(Slot::LineNumber, mix(gutter, fg, 0.42));
    set(Slot::FoldLines, mix(gutter, fg, 0.34));
    set(Slot::FoldActive, accent);
    set(Slot::IndentGuide, mix(bg, fg, 0.16));
    set(Slot::Whitespace, mix(bg, fg, 0.24));
    set(Slot::Brace, accent);
    set(Slot::BraceBad, p[Role::Error].color);
    set(Slot::EdgeLine, mix(bg, fg, 0.14));

    // Marks are drawn as see-through boxes behind text, so they use full colors.
    const Color red = nearestHue(p, redHue, hueFallback(dark, redHue));
    const Color yellow = nearestHue(p, yellowHue, hueFallback(dark, yellowHue));
    const Color green = nearestHue(p, greenHue, hueFallback(dark, greenHue));
    const Color cyan = nearestHue(p, cyanHue, hueFallback(dark, cyanHue));
    const Color blue = nearestHue(p, blueHue, hueFallback(dark, blueHue));
    const Color magenta = nearestHue(p, magentaHue, hueFallback(dark, magentaHue));
    set(Slot::WordHighlight, green);
    set(Slot::SearchMatch, yellow);
    set(Slot::MarkedText, red);
    set(Slot::TagMatch, accent);
    set(Slot::TagAttribute, yellow);
    set(Slot::ExtraSelection, p[Slot::Selection]);
    set(Slot::ExtraCaret, mix(p[Slot::Caret], bg, 0.35));
    set(Slot::HistoryModified, yellow);
    set(Slot::HistorySaved, green);
    set(Slot::HistoryReverted, blue);
    set(Slot::HistoryRevertedModified, cyan);
    set(Slot::Mark1, cyan);
    set(Slot::Mark2, yellow);
    set(Slot::Mark3, red);
    set(Slot::Mark4, magenta);
    set(Slot::Mark5, green);
    const double tabTint = dark ? 0.42 : 0.34;
    set(Slot::Tab1, mix(window, yellow, tabTint));
    set(Slot::Tab2, mix(window, green, tabTint));
    set(Slot::Tab3, mix(window, blue, tabTint));
    set(Slot::Tab4, mix(window, red, tabTint));
    set(Slot::Tab5, mix(window, magenta, tabTint));
    return p;
}

Color ansiColor(const Palette& palette, int index) {
    const bool dark = palette.dark;
    switch (index) {
    case 0:
        return dark ? mix(palette[Slot::Background], palette[Slot::Foreground], 0.35) : palette[Slot::Foreground];
    case 1:
        return nearestHue(palette, redHue, hueFallback(dark, redHue));
    case 2:
        return nearestHue(palette, greenHue, hueFallback(dark, greenHue));
    case 3:
        return nearestHue(palette, yellowHue, hueFallback(dark, yellowHue));
    case 4:
        return nearestHue(palette, blueHue, hueFallback(dark, blueHue));
    case 5:
        return nearestHue(palette, magentaHue, hueFallback(dark, magentaHue));
    case 6:
        return nearestHue(palette, cyanHue, hueFallback(dark, cyanHue));
    default:
        return dark ? palette[Slot::Foreground] : mix(palette[Slot::Background], palette[Slot::Foreground], 0.45);
    }
}

Theme parseTheme(std::string_view text) {
    using nlohmann::json;
    json document;
    try {
        document = json::parse(text, nullptr, true, true);
    } catch (const json::exception&) {
        throw std::invalid_argument("The file is not valid JSON.");
    }
    if (!document.is_object() || !document.contains("name") || !document["name"].is_string() ||
        !document.contains("type") || (!document.contains("colors") && !document.contains("syntax"))) {
        throw std::invalid_argument("The file is not a theme: it needs a name, a type and colors.");
    }
    const auto stringValue = [&](const char* key) {
        const auto it = document.find(key);
        return it != document.end() && it->is_string() ? it->get<std::string>() : std::string{};
    };
    Theme theme;
    theme.name = stringValue("name");
    theme.author = stringValue("author");
    theme.license = stringValue("license");
    theme.source = stringValue("source");
    theme.base = stringValue("base");
    const auto type = stringValue("type");
    if (theme.name.empty() || theme.name.size() > longestThemeName) {
        throw std::invalid_argument("The theme needs a name of 1 to 80 characters.");
    }
    if (type != "dark" && type != "light") {
        throw std::invalid_argument("The theme's type has to be \"dark\" or \"light\".");
    }
    theme.dark = type == "dark";
    theme.id = makeThemeId(theme.name);

    const auto readColor = [&](const std::string& key, const json& value) {
        const auto color = value.is_string() ? parseColor(value.get<std::string>()) : std::nullopt;
        if (!color) {
            throw std::invalid_argument("\"" + key + "\" is not a color such as \"#1e1e2e\".");
        }
        return *color;
    };
    if (const auto colors = document.find("colors"); colors != document.end() && colors->is_object()) {
        for (const auto& [key, value] : colors->items()) {
            const auto found = std::find_if(slotInfo.begin(), slotInfo.end(),
                                            [&key](const ColorInfo& entry) { return entry.id == key; });
            if (found != slotInfo.end()) {
                theme.colors[static_cast<std::size_t>(found - slotInfo.begin())] = readColor(key, value);
            }
        }
    }
    if (const auto syntax = document.find("syntax"); syntax != document.end() && syntax->is_object()) {
        for (const auto& [key, value] : syntax->items()) {
            const auto found = std::find_if(roleInfo.begin(), roleInfo.end(),
                                            [&key](const ColorInfo& entry) { return entry.id == key; });
            if (found == roleInfo.end()) {
                continue;
            }
            auto& style = theme.syntax[static_cast<std::size_t>(found - roleInfo.begin())];
            if (!value.is_object()) {
                style.color = readColor(key, value);
                continue;
            }
            if (value.contains("color")) {
                style.color = readColor(key, value["color"]);
            }
            const auto flags = value.value("style", std::string{});
            style.bold = flags.find("bold") != std::string::npos;
            style.italic = flags.find("italic") != std::string::npos;
            style.underline = flags.find("underline") != std::string::npos;
        }
    }
    return theme;
}

std::string serializeTheme(const Theme& theme) {
    using json = nlohmann::ordered_json;
    json document;
    document["name"] = theme.name;
    const auto optional = [&](const char* key, const std::string& value) {
        if (!value.empty()) {
            document[key] = value;
        }
    };
    optional("author", theme.author);
    optional("license", theme.license);
    optional("source", theme.source);
    document["type"] = theme.dark ? "dark" : "light";
    optional("base", theme.base);
    json colors = json::object();
    for (std::size_t i = 0; i < slotCount; ++i) {
        if (theme.colors[i]) {
            colors[std::string(slotInfo[i].id)] = toHex(*theme.colors[i]);
        }
    }
    document["colors"] = std::move(colors);
    json syntax = json::object();
    for (std::size_t i = 0; i < roleCount; ++i) {
        const auto& style = theme.syntax[i];
        std::string flags;
        const auto add = [&flags](bool on, const char* word) {
            if (on) {
                flags += flags.empty() ? word : std::string(" ") + word;
            }
        };
        add(style.bold, "bold");
        add(style.italic, "italic");
        add(style.underline, "underline");
        const std::string key(roleInfo[i].id);
        if (flags.empty() && style.color) {
            syntax[key] = toHex(*style.color);
        } else if (!flags.empty()) {
            json value = json::object();
            if (style.color) {
                value["color"] = toHex(*style.color);
            }
            value["style"] = flags;
            syntax[key] = std::move(value);
        }
    }
    document["syntax"] = std::move(syntax);
    return document.dump(2, ' ', false, json::error_handler_t::replace) + "\n";
}

std::string makeThemeId(std::string_view name) {
    std::string id;
    for (std::size_t i = 0; i < name.size(); ++i) {
        const auto c = static_cast<unsigned char>(name[i]);
        if (c >= 'A' && c <= 'Z') {
            id += static_cast<char>(c + 32);
        } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            id += static_cast<char>(c);
        } else if (c == 0xC3 && i + 1 < name.size()) {
            // Letters with accents, so that "Rosé Pine" becomes "rose-pine".
            const auto second = static_cast<unsigned char>(name[++i]) & 0xDF;
            const char* plain = second >= 0x80 && second <= 0x85   ? "a"
                                : second >= 0x88 && second <= 0x8B ? "e"
                                : second >= 0x8C && second <= 0x8F ? "i"
                                : second >= 0x92 && second <= 0x96 ? "o"
                                : second >= 0x99 && second <= 0x9C ? "u"
                                                                   : "";
            id += plain;
        } else if (!id.empty() && id.back() != '-') {
            id += '-';
        }
    }
    while (!id.empty() && id.back() == '-') {
        id.pop_back();
    }
    return id.empty() ? "theme" : id;
}

Theme tune(const Theme& theme, const Tuning& tuning) {
    const Palette palette = resolve(theme);
    Theme result = theme;
    const Color background = palette[Slot::Background];
    const double anchor = toOklch(background).l;
    const auto adjust = [&](Color color) {
        auto lch = toOklch(color);
        // Contrast stretches the distance to the background, brightness moves everything.
        lch.l = anchor + (lch.l - anchor) * (1.0 + tuning.contrast / 100.0 * 0.45);
        lch.l += tuning.brightness / 100.0 * 0.12;
        lch.c *= 1.0 + tuning.saturation / 100.0 * (tuning.saturation < 0 ? 1.0 : 0.6);
        Color out = fromOklch(lch);
        if (tuning.warmth != 0) {
            const Color tint = tuning.warmth > 0 ? rgb(0xffb060) : rgb(0x5aa0ff);
            const double amount = std::abs(tuning.warmth) / 100.0 * 0.14;
            auto tinted = toOklch(mix(out, tint, amount));
            tinted.l = toOklch(out).l;
            out = fromOklch(tinted);
        }
        return out;
    };
    for (std::size_t i = 0; i < slotCount; ++i) {
        result.colors[i] = adjust(palette.colors[i]);
    }
    for (std::size_t i = 0; i < roleCount; ++i) {
        result.syntax[i].color = adjust(palette.syntax[i].color);
    }
    return result;
}

namespace {

struct ReadablePair {
    Slot text;
    Slot background;
    double wanted;
};
constexpr ReadablePair readablePairs[] = {
    {Slot::Foreground, Slot::Background, 4.5}, {Slot::WindowText, Slot::Window, 4.5},
    {Slot::MutedText, Slot::Bar, 3.0},         {Slot::TitleText, Slot::TitleBar, 4.5},
    {Slot::Link, Slot::Window, 3.0},           {Slot::LineNumber, Slot::Gutter, 1.9},
};

/// Comments may be quieter than code.
[[nodiscard]] constexpr double wantedContrast(Role role) {
    return role == Role::Comment || role == Role::DocComment || role == Role::DocTag ? 2.2 : 3.0;
}

} // namespace

std::vector<ContrastIssue> checkContrast(const Palette& palette) {
    std::vector<ContrastIssue> issues;
    for (const auto& pair : readablePairs) {
        const double ratio = contrast(palette[pair.text], palette[pair.background]);
        if (ratio < pair.wanted) {
            issues.push_back({info(pair.text).label, ratio, pair.wanted});
        }
    }
    for (std::size_t i = 0; i < roleCount; ++i) {
        const auto role = static_cast<Role>(i);
        const double ratio = contrast(palette[role].color, palette[Slot::Background]);
        if (ratio < wantedContrast(role)) {
            issues.push_back({info(role).label, ratio, wantedContrast(role)});
        }
    }
    return issues;
}

Theme makeReadable(const Theme& theme) {
    Theme result = theme;
    const Palette palette = resolve(theme);
    constexpr double margin = 0.02; // for rounding to whole color steps
    for (const auto& pair : readablePairs) {
        if (contrast(palette[pair.text], palette[pair.background]) < pair.wanted) {
            result[pair.text] = ensureContrast(palette[pair.text], palette[pair.background], pair.wanted + margin);
        }
    }
    for (std::size_t i = 0; i < roleCount; ++i) {
        const auto role = static_cast<Role>(i);
        if (contrast(palette[role].color, palette[Slot::Background]) < wantedContrast(role)) {
            result[role].color =
                ensureContrast(palette[role].color, palette[Slot::Background], wantedContrast(role) + margin);
        }
    }
    return result;
}

} // namespace nppthemes
