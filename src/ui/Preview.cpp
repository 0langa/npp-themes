#include "ui/Preview.h"

#include <array>
#include <span>
#include <string>
#include <vector>

namespace nppthemes {
namespace {

struct Bar {
    float x; // in letters
    float length;
    Role role;
};

/// Lines of code, seen from far away.
constexpr std::array<std::array<Bar, 5>, 9> codeLines{{
    {{{0, 7, Role::Keyword}, {8, 5, Role::Type}, {14, 9, Role::Function}, {24, 4, Role::Operator}, {}}},
    {{{2, 18, Role::Comment}, {}, {}, {}, {}}},
    {{{2, 4, Role::Type}, {7, 6, Role::Variable}, {14, 2, Role::Operator}, {17, 10, Role::String}, {}}},
    {{{2, 3, Role::Keyword}, {6, 7, Role::Variable}, {14, 2, Role::Operator}, {17, 3, Role::Number}, {}}},
    {{{4, 8, Role::Function}, {13, 6, Role::Property}, {20, 7, Role::String}, {}, {}}},
    {{{4, 6, Role::Keyword}, {11, 5, Role::Constant}, {}, {}, {}}},
    {{{2, 2, Role::Operator}, {}, {}, {}, {}}},
    {{{2, 6, Role::Keyword}, {9, 9, Role::Function}, {19, 4, Role::Variable}, {}, {}}},
    {{{0, 2, Role::Operator}, {}, {}, {}, {}}},
}};

struct Token {
    std::wstring_view text;
    Role role{Role::Text};
};
using Line = std::vector<Token>;

[[nodiscard]] const std::vector<Line>& sampleLines(Sample sample) {
    using enum Role;
    static const std::vector<Line> cpp{
        {{L"// Reads a theme and shows it right away", Comment}},
        {{L"#include", Preprocessor}, {L" "}, {L"\"theme.h\"", String}},
        {},
        {{L"bool", Type},
         {L" "},
         {L"applyTheme", Function},
         {L"(", Operator},
         {L"const", Keyword},
         {L" "},
         {L"std::string", Type},
         {L"& ", Operator},
         {L"name"},
         {L") {", Operator}},
        {{L"    "},
         {L"auto", Keyword},
         {L" theme "},
         {L"=", Operator},
         {L" library"},
         {L".", Operator},
         {L"find", Function},
         {L"(", Operator},
         {L"name"},
         {L");", Operator}},
        {{L"    "},
         {L"if", Keyword},
         {L" (", Operator},
         {L"theme"},
         {L" == ", Operator},
         {L"nullptr", Constant},
         {L") {", Operator}},
        {{L"        "}, {L"return", Keyword}, {L" "}, {L"false", Constant}, {L";", Operator}},
        {{L"    "}, {L"}", Operator}},
        {{L"    theme"},
         {L"->", Operator},
         {L"size", Property},
         {L" = ", Operator},
         {L"12", Number},
         {L" * ", Operator},
         {L"1.5", Number},
         {L";", Operator}},
        {{L"    "},
         {L"log", Function},
         {L"(", Operator},
         {L"\"Ready: %s", String},
         {L"\\n", Escape},
         {L"\"", String},
         {L", theme"},
         {L"->", Operator},
         {L"name", Property},
         {L");", Operator}},
        {{L"    "}, {L"return", Keyword}, {L" "}, {L"true", Constant}, {L";", Operator}},
        {{L"}", Operator}},
    };
    static const std::vector<Line> python{
        {{L"# Finds the busiest hour of the day", Comment}},
        {{L"import", Keyword}, {L" re"}},
        {},
        {{L"@cached", Preprocessor}},
        {{L"def", Keyword},
         {L" "},
         {L"busiest", Function},
         {L"(", Operator},
         {L"lines"},
         {L", ", Operator},
         {L"limit"},
         {L"=", Operator},
         {L"24", Number},
         {L"):", Operator}},
        {{L"    "}, {L"\"\"\"Returns the hour with the most entries.\"\"\"", DocComment}},
        {{L"    hours "}, {L"=", Operator}, {L" "}, {L"dict", Builtin}, {L"()", Operator}},
        {{L"    "}, {L"for", Keyword}, {L" line "}, {L"in", Keyword}, {L" lines"}, {L":", Operator}},
        {{L"        hour "},
         {L"=", Operator},
         {L" re"},
         {L".", Operator},
         {L"search", Function},
         {L"(", Operator},
         {L"r\"\\d{2}:\"", Regex},
         {L", line)"}},
        {{L"        "}, {L"if", Keyword}, {L" hour "}, {L"is", Keyword}, {L" "}, {L"None", Constant}, {L":", Operator}},
        {{L"            "}, {L"continue", Keyword}},
        {{L"    "}, {L"return", Keyword}, {L" "}, {L"max", Builtin}, {L"(", Operator}, {L"hours"}, {L")", Operator}},
    };
    static const std::vector<Line> html{
        {{L"<!-- The front page -->", Comment}},
        {{L"<html", Tag}, {L" "}, {L"lang", Attribute}, {L"=", Operator}, {L"\"en\"", String}, {L">", Tag}},
        {{L"  "}, {L"<body", Tag}, {L" "}, {L"class", Attribute}, {L"=", Operator}, {L"\"home\"", String}, {L">", Tag}},
        {{L"    "}, {L"<h1>", Tag}, {L"Coffee "}, {L"&amp;", Escape}, {L" cake"}, {L"</h1>", Tag}},
        {{L"    "}, {L"<p>", Tag}, {L"Open every day from 8 to 18."}, {L"</p>", Tag}},
        {{L"    "},
         {L"<a", Tag},
         {L" "},
         {L"href", Attribute},
         {L"=", Operator},
         {L"\"/menu\"", String},
         {L">", Tag},
         {L"Menu"},
         {L"</a>", Tag}},
        {{L"    "},
         {L"<img", Tag},
         {L" "},
         {L"src", Attribute},
         {L"=", Operator},
         {L"\"cup.png\"", String},
         {L" "},
         {L"width", Attribute},
         {L"=", Operator},
         {L"\"320\"", String},
         {L">", Tag}},
        {{L"    "}, {L"<script>", Tag}},
        {{L"      "}, {L"const", Keyword}, {L" cups "}, {L"=", Operator}, {L" "}, {L"3", Number}, {L";", Operator}},
        {{L"    "}, {L"</script>", Tag}},
        {{L"  "}, {L"</body>", Tag}},
        {{L"</html>", Tag}},
    };
    static const std::vector<Line> json{
        {{L"{", Operator}},
        {{L"  "}, {L"\"name\"", Property}, {L": ", Operator}, {L"\"notebook\"", String}, {L",", Operator}},
        {{L"  "}, {L"\"version\"", Property}, {L": ", Operator}, {L"\"2.4.0\"", String}, {L",", Operator}},
        {{L"  "}, {L"\"private\"", Property}, {L": ", Operator}, {L"true", Constant}, {L",", Operator}},
        {{L"  "}, {L"\"port\"", Property}, {L": ", Operator}, {L"8080", Number}, {L",", Operator}},
        {{L"  "}, {L"\"homepage\"", Property}, {L": ", Operator}, {L"\"https://example.org\"", Link}, {L",", Operator}},
        {{L"  "}, {L"\"scripts\"", Property}, {L": {", Operator}},
        {{L"    "}, {L"\"start\"", Property}, {L": ", Operator}, {L"\"node server.js\"", String}, {L",", Operator}},
        {{L"    "}, {L"\"test\"", Property}, {L": ", Operator}, {L"\"node --test\"", String}},
        {{L"  "}, {L"},", Operator}},
        {{L"  "}, {L"\"license\"", Property}, {L": ", Operator}, {L"null", Constant}},
        {{L"}", Operator}},
    };
    switch (sample) {
    case Sample::Python:
        return python;
    case Sample::Html:
        return html;
    case Sample::Json:
        return json;
    case Sample::Cpp:
        break;
    }
    return cpp;
}

} // namespace

void drawWindowPreview(Canvas& canvas, const Rect& area, const Palette& palette, const PreviewParts& parts) {
    canvas.pushRoundedClip(area, 6);
    canvas.fill(area, palette[Slot::Background]);
    const float unit = area.w / 210.0f; // everything scales with the picture

    float y = area.y;
    const auto band = [&](float height, Color color) {
        const Rect result{area.x, y, area.w, height * unit};
        canvas.fill(result, color);
        y += height * unit;
        return result;
    };
    const auto bar = [&](float x, const Rect& row, float width, Color color, float height = 3.0f, float alpha = 1.0f) {
        canvas.fillRounded({row.x + x * unit, row.center().y - height * unit / 2, width * unit, height * unit},
                           height * unit / 2, color, alpha);
    };

    const Color quiet = palette[Slot::MutedText];
    const bool ownTitleBar = parts.titleBar != FrameOptions::TitleBar::Windows;
    const Rect title = band(13, ownTitleBar ? palette[Slot::TitleBar] : palette.dark ? rgb(0x202020) : rgb(0xf3f3f3));
    for (int i = 0; i < 3; ++i) {
        const Point dot{title.right() - (8 + static_cast<float>(i) * 8) * unit, title.center().y};
        canvas.fillCircle(dot, 1.6f * unit, i == 0 ? palette[Slot::Accent] : quiet, i == 0 ? 1.0f : 0.6f);
    }
    if (parts.titleBar == FrameOptions::TitleBar::Merged) {
        float x = 7;
        for (const float width : {9.0f, 9.0f, 13.0f, 9.0f}) {
            bar(x, title, width, quiet, 2.6f, 0.75f);
            x += width + 5;
        }
        bar(92, title, 32, palette[Slot::TitleText], 2.6f, 0.9f);
    } else {
        bar(7, title, 40, palette[Slot::TitleText], 2.6f, 0.9f);
        const Rect menu = band(9, palette[Slot::Window]);
        float x = 7;
        for (const float width : {9.0f, 9.0f, 13.0f, 9.0f, 11.0f}) {
            bar(x, menu, width, quiet, 2.4f, 0.75f);
            x += width + 5;
        }
    }
    if (parts.toolbar) {
        const Rect toolbar = band(12, palette[Slot::Window]);
        for (int i = 0; i < 14; ++i) {
            if (i % 5 == 4) {
                continue;
            }
            const float x = 7 + static_cast<float>(i) * 8.5f;
            canvas.outline({toolbar.x + x * unit, toolbar.center().y - 2.6f * unit, 5.2f * unit, 5.2f * unit},
                           1.2f * unit, palette[Slot::Icons], 0.9f * unit, 0.9f);
        }
    }
    if (parts.tabs) {
        const float height = parts.compactTabs ? 10.0f : 13.0f;
        const Rect row = band(height, palette[Slot::Bar]);
        const Rect current{row.x + 5 * unit, row.y, 46 * unit, row.h};
        canvas.fill(current, palette[Slot::Input]);
        canvas.fill(current.topPart(1.6f * unit), palette[Slot::Accent]);
        bar(11, row, 26, palette[Slot::WindowText], 2.8f);
        bar(59, row, 24, quiet, 2.8f, 0.7f);
        bar(97, row, 20, quiet, 2.8f, 0.7f);
    }

    const float statusHeight = parts.statusBar ? 9 * unit : 0;
    const Rect text{area.x, y, area.w, area.bottom() - y - statusHeight};
    const Rect gutter = text.leftPart(16 * unit);
    canvas.fill(gutter, palette[Slot::Gutter]);
    const float step = 9.2f * unit;
    const float letter = 3.6f * unit;
    float line = text.y + 8 * unit;
    for (std::size_t i = 0; i < codeLines.size() && line < text.bottom() - 3 * unit; ++i, line += step) {
        if (i == 3) {
            canvas.fill({text.x, line - step / 2, text.w, step}, palette[Slot::CurrentLine]);
        }
        canvas.fillRounded({gutter.right() - 8 * unit, line - 1.2f * unit, 4 * unit, 2.4f * unit}, 1.2f * unit,
                           palette[Slot::LineNumber]);
        for (const auto& piece : codeLines[i]) {
            if (piece.length > 0) {
                canvas.fillRounded({gutter.right() + 5 * unit + piece.x * letter, line - 1.7f * unit,
                                    piece.length * letter - unit, 3.4f * unit},
                                   1.7f * unit, palette[piece.role].color);
            }
        }
        if (i == 3) {
            canvas.fill({gutter.right() + 5 * unit + 20.6f * letter, line - 3.4f * unit, 1.2f * unit, 6.8f * unit},
                        palette[Slot::Caret]);
        }
    }
    if (parts.statusBar) {
        const Rect status{area.x, area.bottom() - statusHeight, area.w, statusHeight};
        canvas.fill(status, palette[Slot::Bar]);
        bar(7, status, 30, quiet, 2.2f, 0.7f);
        bar(150, status, 18, quiet, 2.2f, 0.7f);
        bar(174, status, 14, quiet, 2.2f, 0.7f);
    }
    canvas.popRoundedClip();
}

void drawCodePreview(Canvas& canvas, const Rect& area, const Palette& palette, Sample sample,
                     std::wstring_view fontFamily) {
    canvas.pushRoundedClip(area, 8);
    canvas.fill(area, palette[Slot::Background]);
    const Rect tabs = area.topPart(30);
    canvas.fill(tabs, palette[Slot::Bar]);
    const Rect current{tabs.x + 8, tabs.y, 104, tabs.h};
    canvas.fill(current, palette[Slot::Input]);
    canvas.fill(current.topPart(2.5f), palette[Slot::Accent]);
    constexpr std::array<std::wstring_view, 4> names{L"theme.cpp", L"hours.py", L"index.html", L"package.json"};
    canvas.text(names[static_cast<std::size_t>(sample)], current, {.size = 12, .align = Align::Center},
                palette[Slot::WindowText]);
    canvas.text(L"notes.md", {current.right(), tabs.y, 90, tabs.h}, {.size = 12, .align = Align::Center},
                palette[Slot::MutedText]);

    const std::wstring_view family = fontFamily.empty() ? L"Consolas" : fontFamily;
    TextLook code{.size = 13.0f, .family = family};
    constexpr float lineHeight = 19;
    const float letter = canvas.advance(L"M", code);
    const Rect text{area.x, tabs.bottom(), area.w, area.h - tabs.h};
    const Rect gutter = text.leftPart(38);
    canvas.fill(gutter, palette[Slot::Gutter]);

    const auto& lines = sampleLines(sample);
    float y = text.y + 6;
    for (std::size_t i = 0; i < lines.size() && y < text.bottom(); ++i, y += lineHeight) {
        if (i == 8) {
            canvas.fill({gutter.right(), y, text.w, lineHeight}, palette[Slot::CurrentLine]);
        }
        canvas.text(std::to_wstring(i + 1), {gutter.x, y, gutter.w - 10, lineHeight},
                    {.size = 11.5f, .align = Align::Right, .family = family}, palette[Slot::LineNumber]);
        float x = gutter.right() + 8;
        const float start = x;
        // A word is selected so that the selection color can be judged too.
        if (i == 4) {
            canvas.fill({x + 9 * letter, y, 6 * letter, lineHeight}, palette[Slot::Selection]);
        }
        for (const auto& token : lines[i]) {
            const auto& style = palette[token.role];
            code.weight = style.bold ? Weight::Bold : Weight::Regular;
            code.italic = style.italic;
            code.underline = style.underline;
            const float width = canvas.advance(token.text, code);
            canvas.text(token.text, {x, y, width + 4, lineHeight}, code, style.color);
            x += width;
        }
        if (i == 8) {
            canvas.fill({x + 1, y + 2, 1.6f, lineHeight - 4}, palette[Slot::Caret]);
        }
        if (i == 6 || i == 5) {
            canvas.fill({start + 0.5f, y, 1, lineHeight}, palette[Slot::IndentGuide]);
        }
    }
    canvas.popRoundedClip();
}

} // namespace nppthemes
