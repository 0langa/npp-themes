// Works on theme files from the command line: converts, checks and previews them as a Notepad++ style file.

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#include "core/CodeThemeImport.h"
#include "core/StyleFile.h"
#include "core/Theme.h"

namespace {

std::string readFile(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        throw std::runtime_error("Cannot open " + path.string());
    }
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

std::optional<std::string> option(const std::vector<std::string>& arguments, const std::string& name) {
    for (std::size_t i = 0; i + 1 < arguments.size(); ++i) {
        if (arguments[i] == name) {
            return arguments[i + 1];
        }
    }
    return std::nullopt;
}

std::string narrow(std::wstring_view text) {
    std::string result;
    for (const wchar_t c : text) {
        result += c < 128 ? static_cast<char>(c) : '?';
    }
    return result;
}

int importTheme(const std::vector<std::string>& arguments) {
    const std::filesystem::path path = arguments.at(1);
    const auto loadInclude = [&](const std::string& name) -> std::optional<std::string> {
        const auto included = path.parent_path() / std::filesystem::path(name).filename();
        return std::filesystem::exists(included) ? std::optional(readFile(included)) : std::nullopt;
    };
    auto theme = path.extension() == ".xml"
                     ? nppthemes::importStyleFile(readFile(path), path.stem().string())
                     : nppthemes::importCodeTheme(readFile(path), path.stem().string(), loadInclude);
    theme.name = option(arguments, "--name").value_or(theme.name);
    theme.author = option(arguments, "--author").value_or("");
    theme.license = option(arguments, "--license").value_or("");
    theme.source = option(arguments, "--source").value_or("");
    std::cout << nppthemes::serializeTheme(theme);
    return 0;
}

int checkThemes(const std::vector<std::string>& arguments) {
    int failures = 0;
    for (const auto& entry : std::filesystem::directory_iterator(arguments.at(1))) {
        if (entry.path().extension() != ".json") {
            continue;
        }
        const auto theme = nppthemes::parseTheme(readFile(entry.path()));
        if (theme.id != entry.path().stem().string()) {
            std::cout << entry.path().filename().string() << ": should be called " << theme.id << ".json\n";
            ++failures;
        }
        for (const auto& issue : nppthemes::checkContrast(nppthemes::resolve(theme))) {
            std::cout << theme.name << ": " << narrow(issue.label) << " " << issue.ratio << " (wanted " << issue.wanted
                      << ")\n";
            ++failures;
        }
    }
    std::cout << failures << " findings\n";
    return failures == 0 ? 0 : 1;
}

int makeReadable(const std::vector<std::string>& arguments) {
    std::cout << nppthemes::serializeTheme(nppthemes::makeReadable(nppthemes::parseTheme(readFile(arguments.at(1)))));
    return 0;
}

int writeStyleFile(const std::vector<std::string>& arguments) {
    const auto theme = nppthemes::parseTheme(readFile(arguments.at(1)));
    const auto palette = nppthemes::resolve(theme);
    const auto model = readFile(arguments.at(2));
    nppthemes::StyleFileRequest request;
    request.theme = &theme;
    request.palette = &palette;
    request.modelXml = model;
    std::cout << nppthemes::buildStyleFile(request);
    return 0;
}

} // namespace

int main(int count, char** values) {
    const std::vector<std::string> arguments(values + 1, values + count);
    try {
        if (arguments.size() >= 2 && arguments[0] == "import") {
            return importTheme(arguments);
        }
        if (arguments.size() == 2 && arguments[0] == "check") {
            return checkThemes(arguments);
        }
        if (arguments.size() == 2 && arguments[0] == "readable") {
            return makeReadable(arguments);
        }
        if (arguments.size() == 3 && arguments[0] == "style") {
            return writeStyleFile(arguments);
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cerr << "theme-tool import <theme.json|style.xml> [--name N] [--author A] [--license L] [--source URL]\n"
                 "theme-tool check <folder>\n"
                 "theme-tool readable <theme.json>\n"
                 "theme-tool style <theme.json> <stylers.model.xml>\n";
    return 2;
}
