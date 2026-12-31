#include "plugin/NppBackend.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <exception>
#include <iterator>
#include <system_error>
#include <utility>

#include "Scintilla.h"
#include "core/Controls.h"
#include "core/Files.h"

namespace nppthemes {
namespace {

constexpr wchar_t styleName[] = L"NppThemes";
constexpr std::string_view optionPrefix = "option.";
constexpr int toneCount = 8;
constexpr int ownLanguageStyles = 25; // SCE_USER_STYLE_DEFAULT (0) to SCE_USER_STYLE_IDENTIFIER (24)

[[nodiscard]] HostColors hostColors(const Palette& palette) {
    HostColors colors;
    const auto set = [&](HostColor target, Slot source) { colors[static_cast<std::size_t>(target)] = palette[source]; };
    set(HostColor::Content, Slot::Bar);
    set(HostColor::Control, Slot::Input);
    set(HostColor::Hover, Slot::Hover);
    set(HostColor::Dialog, Slot::Window);
    set(HostColor::Error, Slot::ErrorBackground);
    set(HostColor::Text, Slot::WindowText);
    set(HostColor::DarkerText, Slot::MutedText);
    set(HostColor::DisabledText, Slot::DisabledText);
    set(HostColor::Link, Slot::Link);
    set(HostColor::Edge, Slot::Border);
    set(HostColor::HoverEdge, Slot::BorderHover);
    set(HostColor::DisabledEdge, Slot::BorderDisabled);
    return colors;
}

[[nodiscard]] std::string writeColors(const HostColors& colors) {
    std::string text;
    for (const Color color : colors) {
        text += toHex(color) + " ";
    }
    return text;
}

[[nodiscard]] std::optional<HostColors> readColors(std::string_view text) {
    HostColors colors;
    for (Color& color : colors) {
        const auto parsed = parseColor(text.substr(0, 7));
        if (!parsed || text.size() < 8) {
            return std::nullopt;
        }
        color = *parsed;
        text.remove_prefix(8);
    }
    return colors;
}

[[nodiscard]] std::optional<int> readNumber(const Backend::Values& values, const std::string& key) {
    const auto found = values.find(key);
    if (found == values.end()) {
        return std::nullopt;
    }
    int number = 0;
    const auto& text = found->second;
    return std::from_chars(text.data(), text.data() + text.size(), number).ec == std::errc{} ? std::optional(number)
                                                                                             : std::nullopt;
}

[[nodiscard]] std::optional<DWORD> registryNumber(const wchar_t* key, const wchar_t* value) {
    DWORD number = 0;
    DWORD size = sizeof(number);
    return ::RegGetValueW(HKEY_CURRENT_USER, key, value, RRF_RT_REG_DWORD, nullptr, &number, &size) == ERROR_SUCCESS
               ? std::optional(number)
               : std::nullopt;
}

} // namespace

NppBackend::NppBackend(const Host& host)
    : host_(host), dialogs_(host), natives_(dialogs_), windowStyle_(host, dialogs_) {}

void NppBackend::start(HINSTANCE module) {
    windowStyle_.start(module);
}

void NppBackend::stop() {
    windowStyle_.stop();
}

std::filesystem::path NppBackend::styleFile() const {
    return host_.settingsFolder() / L"themes" / (std::wstring(styleName) + L".xml");
}

std::filesystem::path NppBackend::styleModel() const {
    return host_.programFolder() / L"stylers.model.xml";
}

/// Notepad++ reads its list of style files only once, right after loading the plugins.
void NppBackend::prepareStyleFile() const {
    std::error_code error;
    const auto file = styleFile();
    if (!std::filesystem::exists(file, error)) {
        if (const auto model = readFile(styleModel())) {
            (void)writeFile(file, *model);
        }
    }
}

void NppBackend::warmUp() {
    (void)dialogs_.has(controls::darkModeCustom);
    for (const auto& option : nativeOptions()) {
        if (option.needsRestart) {
            if (const auto value = natives_.value(option)) {
                valuesAtStart_.try_emplace(std::string(option.id), *value);
            }
        }
    }
    if (!dialogFontAtStart_) {
        dialogFontAtStart_ = dialogs_.comboText(controls::dialogFontName);
    }
}

// ---- Applying ------------------------------------------------------------------------------------------------------

/// At a normal start, Notepad++ has kept everything and only the window frame is left to do.
bool NppBackend::alreadyApplied(const HostColors& colors, const Palette& palette) const {
    const auto editorColor = [this](UINT message) {
        return fromColorRef(static_cast<std::uint32_t>(host_.send(message)));
    };
    if (!host_.darkMode() || host_.colors() != colors ||
        editorColor(NPPM_GETEDITORDEFAULTFOREGROUNDCOLOR) != palette[Slot::Foreground] ||
        editorColor(NPPM_GETEDITORDEFAULTBACKGROUNDCOLOR) != palette[Slot::Background]) {
        return false;
    }
    // After an update, Notepad++ may know more styles than the file has.
    return styleModelDate(readFile(styleFile()).value_or("")) == styleModelDate(readFile(styleModel()).value_or(""));
}

std::string NppBackend::writeStyleFile(const Look& look, bool& changed) {
    const auto model = readFile(styleModel());
    if (!model) {
        return "Notepad++'s stylers.model.xml could not be read.";
    }
    const std::string previous =
        readFile(stylesToCarryOver_.empty() ? styleFile() : styleFileNamed(stylesToCarryOver_)).value_or("");
    StyleFileRequest request;
    request.theme = look.theme;
    request.palette = look.palette;
    request.text = look.text;
    request.modelXml = *model;
    request.baseXml = look.baseStyleFile;
    request.previousXml = previous;
    std::string styles;
    try {
        styles = buildStyleFile(request);
    } catch (const std::exception& error) {
        return error.what();
    }
    changed = styles != writtenStyles_;
    if (changed && !writeFile(styleFile(), styles)) {
        return "The style file could not be written to " + toUtf8(styleFile().wstring()) + ".";
    }
    writtenStyles_ = std::move(styles);
    stylesToCarryOver_.clear();
    return {};
}

#include <chrono>
#include <cstdio>
static double T0;
static void TT(const char* w) {
    double n = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
    FILE* f = nullptr;
    if (w == nullptr) {
        T0 = n;
        return;
    }
    fopen_s(&f, "C:/Users/Julius/AppData/Local/Temp/claude/s/342240101670/scratchpad/host/timing.txt", "a");
    fprintf(f, "%s %.0f\n", w, n - T0);
    fclose(f);
    T0 = n;
}
std::string NppBackend::apply(const Look& look) {
    TT("--");
    TT(nullptr);
    palette_ = *look.palette;
    lineSpacing_ = look.lineSpacing;
    adaptOwnLanguages_ = look.adaptOwnLanguages;
    const HostColors colors = hostColors(palette_);
    const bool first = !std::exchange(active_, true);
    std::string problem;

    // The frame goes first: Notepad++'s own redraw then already finds the new title bar and menus.
    windowStyle_.apply(palette_, look.frame);
    TT("frame");
    if (!first || !alreadyApplied(colors, palette_)) {
        TT("check");
        if (host_.colors() != colors || !host_.darkMode()) {
            if (!dialogs_.setColors(colors)) {
                problem = "Notepad++ did not take over all window colors.";
            }
        }
        TT("colors");
        bool changed = false;
        if (auto failure = writeStyleFile(look, changed); !failure.empty()) {
            return failure;
        }
        TT("write");
        if (changed && !dialogs_.selectTheme(styleName)) {
            problem = "Notepad++ does not list the theme yet. Start it again once.";
        }
        TT("select");
        applyToolbar(look.toolbarIcons, palette_[Slot::Icons]);
        TT("toolbar");
        windowStyle_.refresh();
        TT("refresh");
    } else {
        toolbar_ = {look.toolbarIcons, palette_[Slot::Icons]};
    }
    spaceLines();
    documentChanged();
    return problem;
}

void NppBackend::applyToolbar(ToolbarIcons icons, Color color) {
    const std::pair wanted{icons, color};
    if (toolbar_ == wanted || !canColorToolbar()) {
        return;
    }
    if (icons == ToolbarIcons::NotepadPlusPlus) {
        if (toolbar_) { // leave it alone unless the plugin has colored it before
            dialogs_.choose(controls::toolbarColorDefault);
        }
    } else {
        dialogs_.setToolbarColor(color, icons == ToolbarIcons::Whole);
    }
    toolbar_ = wanted;
}

void NppBackend::spaceLines() const {
    for (const int view : {0, 1}) {
        const HWND editor = host_.editor(view);
        ::SendMessageW(editor, SCI_SETEXTRAASCENT, static_cast<WPARAM>(lineSpacing_ / 2), 0);
        ::SendMessageW(editor, SCI_SETEXTRADESCENT, static_cast<WPARAM>(lineSpacing_ - lineSpacing_ / 2), 0);
    }
}

void NppBackend::documentChanged() {
    if (!active_) {
        return;
    }
    for (const int view : {0, 1}) {
        if (const HWND editor = host_.editor(view); ::IsWindowVisible(editor)) {
            adaptOwnLanguage(editor);
        }
    }
}

/// User-defined languages come with fixed colors. Their hues are kept, but the background becomes the theme's and the
/// text readable on it.
void NppBackend::adaptOwnLanguage(HWND editor) const {
    if (!adaptOwnLanguages_) {
        return;
    }
    const int view = editor == host_.editor(0) ? MAIN_VIEW : SUB_VIEW;
    const auto index = host_.send(NPPM_GETCURRENTDOCINDEX, 0, view);
    const auto buffer = index < 0 ? 0 : host_.send(NPPM_GETBUFFERIDFROMPOS, static_cast<WPARAM>(index), view);
    if (buffer == 0 || host_.send(NPPM_GETBUFFERLANGTYPE, static_cast<WPARAM>(buffer)) != L_USER) {
        return;
    }
    const auto color = [editor](UINT message, int style) {
        return fromColorRef(static_cast<std::uint32_t>(::SendMessageW(editor, message, static_cast<WPARAM>(style), 0)));
    };
    const auto set = [editor](UINT message, int style, Color value) {
        ::SendMessageW(editor, message, static_cast<WPARAM>(style), static_cast<LPARAM>(toColorRef(value)));
    };
    const Color background = palette_[Slot::Background];
    const Color ownBackground = color(SCI_STYLEGETBACK, 0);
    const Color ownText = color(SCI_STYLEGETFORE, 0);
    for (int style = 0; style < ownLanguageStyles; ++style) {
        const Color styleBackground = color(SCI_STYLEGETBACK, style);
        const Color styleText = color(SCI_STYLEGETFORE, style);
        // A background of its own marks something on purpose. It stays, as a tint.
        const Color newBackground = styleBackground == ownBackground || styleBackground == background
                                        ? background
                                        : mix(background, styleBackground, 0.25);
        const Color newText =
            styleText == ownText ? palette_[Slot::Foreground] : ensureContrast(styleText, newBackground, 4.0);
        set(SCI_STYLESETBACK, style, newBackground);
        set(SCI_STYLESETFORE, style, newText);
    }
}

void NppBackend::darkModeChanged() {
    windowStyle_.refresh();
    if (active_) {
        spaceLines();
        documentChanged();
    }
}

// ---- Going back ----------------------------------------------------------------------------------------------------

std::filesystem::path NppBackend::styleFileNamed(const std::wstring& name) const {
    std::error_code error;
    for (const auto& folder : {host_.settingsFolder(), host_.programFolder()}) {
        const auto file = folder / L"themes" / (name + L".xml");
        if (std::filesystem::exists(file, error)) {
            return file;
        }
    }
    return host_.settingsFolder() / L"stylers.xml";
}

Backend::Values NppBackend::captureColors() {
    Values values;
    const auto note = [&values](const std::string& key, std::optional<std::wstring> text) {
        if (text) {
            values[key] = toUtf8(*text);
        }
    };
    const int mode = dialogs_.checked(controls::darkModeFollowWindows).value_or(false) ? 2
                     : dialogs_.checked(controls::darkModeOn).value_or(false)          ? 1
                                                                                       : 0;
    values["mode"] = std::to_string(mode);
    const auto styles = dialogs_.selectedTheme();
    stylesToCarryOver_ = styles.value_or(L"");
    if (!host_.darkMode()) {
        note("light.styles", styles);
        dialogs_.choose(controls::darkModeOn); // the light settings stay as they are from here on
    }
    note("dark.styles", dialogs_.selectedTheme());
    for (int tone = 0; tone < toneCount; ++tone) {
        if (dialogs_.checked(controls::darkModeFirstTone + tone).value_or(false)) {
            values["dark.tone"] = std::to_string(controls::darkModeFirstTone + tone);
        }
    }
    if (dialogs_.checked(controls::darkModeCustom).value_or(false)) {
        values["dark.tone"] = std::to_string(controls::darkModeCustom);
    }
    dialogs_.choose(controls::darkModeCustom);
    if (const auto colors = host_.colors()) {
        values["dark.colors"] = writeColors(*colors);
    }
    for (int color = controls::toolbarColorDefault; color <= controls::toolbarColorCustom; ++color) {
        if (dialogs_.checked(color).value_or(false)) {
            values["dark.toolbarColor"] = std::to_string(color);
        }
    }
    values["dark.toolbarWhole"] = dialogs_.checked(controls::toolbarColorWhole).value_or(false) ? "1" : "0";
    return values;
}

Backend::Values NppBackend::captureOptions() {
    warmUp();
    Values values;
    for (const auto& [id, value] : natives_.snapshot()) {
        values.emplace(std::string(optionPrefix) + id, value);
    }
    if (const auto font = dialogFont()) {
        values.emplace("dialogFont", toUtf8(*font));
    }
    return values;
}

std::string NppBackend::restore(const Values& original, bool everything) {
    const auto text = [&original](const std::string& key) {
        const auto found = original.find(key);
        return found == original.end() ? std::wstring{} : fromUtf8(found->second);
    };
    if (std::exchange(active_, false)) {
        lineSpacing_ = 0;
        spaceLines();
        windowStyle_.reset();
        if (const auto found = original.find("dark.colors"); found != original.end()) {
            if (const auto colors = readColors(found->second)) {
                (void)dialogs_.setColors(*colors);
            }
        }
        if (const auto tone = readNumber(original, "dark.tone")) {
            dialogs_.choose(*tone);
        }
        if (toolbar_) {
            dialogs_.choose(readNumber(original, "dark.toolbarWhole").value_or(0) != 0 ? controls::toolbarColorWhole
                                                                                       : controls::toolbarColorPartial);
            dialogs_.choose(readNumber(original, "dark.toolbarColor").value_or(controls::toolbarColorDefault));
            toolbar_.reset();
        }
        if (const auto styles = text("dark.styles"); !styles.empty() && styles != styleName) {
            dialogs_.selectTheme(styles);
        }
        const int mode = readNumber(original, "mode").value_or(1);
        if (mode != 1) {
            dialogs_.choose(mode == 0 ? controls::darkModeOff : controls::darkModeFollowWindows);
        }
        if (const auto styles = text("light.styles");
            !host_.darkMode() && !styles.empty() && dialogs_.selectedTheme() != styles) {
            dialogs_.selectTheme(styles);
        }
        writtenStyles_.clear();
    }
    if (everything) {
        Values options;
        for (const auto& [key, value] : original) {
            if (key.starts_with(optionPrefix)) {
                options.emplace(key.substr(optionPrefix.size()), value);
            }
        }
        natives_.restore(options);
        if (const auto font = text("dialogFont"); !font.empty()) {
            setDialogFont(font);
        }
    }
    return {};
}

// ---- Options -------------------------------------------------------------------------------------------------------

std::optional<int> NppBackend::option(const NativeOption& option) {
    return natives_.value(option);
}

bool NppBackend::setOption(const NativeOption& option, int value) {
    warmUp();
    const bool done = natives_.setValue(option, value);
    if (option.group == NativeOption::Group::Window || option.group == NativeOption::Group::Margins) {
        spaceLines();
    }
    return done;
}

std::optional<std::wstring> NppBackend::optionText(const NativeOption& option) {
    return natives_.text(option);
}

bool NppBackend::setOptionText(const NativeOption& option, const std::wstring& value) {
    return natives_.setText(option, value);
}

Backend::Values NppBackend::options() {
    return natives_.snapshot();
}

void NppBackend::setOptions(const Values& values) {
    warmUp();
    natives_.restore(values);
}

std::optional<std::wstring> NppBackend::dialogFont() {
    return dialogs_.comboText(controls::dialogFontName);
}

bool NppBackend::setDialogFont(const std::wstring& family) {
    warmUp();
    return dialogs_.setComboText(controls::dialogFontName, family);
}

bool NppBackend::restartNeeded() {
    for (const auto& [id, value] : valuesAtStart_) {
        if (const auto* option = findNativeOption(id); option != nullptr && natives_.value(*option) != value) {
            return true;
        }
    }
    return dialogFontAtStart_ && dialogFont() != dialogFontAtStart_;
}

bool NppBackend::canColorToolbar() {
    return dialogs_.has(controls::toolbarColorCustom);
}

// ---- Surroundings --------------------------------------------------------------------------------------------------

bool NppBackend::editorIsDark() {
    return host_.darkMode();
}

bool NppBackend::windowsIsDark() {
    return registryNumber(L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme")
               .value_or(1) == 0;
}

Color NppBackend::windowsAccent() {
    return fromColorRef(registryNumber(L"Software\\Microsoft\\Windows\\DWM", L"AccentColor").value_or(0xD47800));
}

int NppBackend::minutesOfDay() {
    SYSTEMTIME now{};
    ::GetLocalTime(&now);
    return now.wHour * 60 + now.wMinute;
}

std::vector<std::filesystem::path> NppBackend::installedThemeFolders() {
    return {host_.programFolder() / L"themes", host_.settingsFolder() / L"themes"};
}

std::wstring NppBackend::versionText() {
    const int version = host_.version();
    std::wstring text = L"Notepad++ " + std::to_wstring(version / 1000) + L"." + std::to_wstring(version / 100 % 10);
    if (version % 100 != 0) {
        text += L"." + std::to_wstring(version / 10 % 10);
    }
    if (version % 10 != 0) {
        text += L"." + std::to_wstring(version % 10);
    }
#if defined(_M_ARM64)
    return text + L", ARM64";
#elif defined(_WIN64)
    return text + L", 64-bit";
#else
    return text + L", 32-bit";
#endif
}

} // namespace nppthemes
