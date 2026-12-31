# Puts the theme files into the program. The order here is the order in the theme window.
set(NPPTHEMES_BUILT_IN
    modern-dark modern-light midnight paper
    dracula one-dark-pro catppuccin-mocha github-dark tokyo-night monokai nord gruvbox-dark
    github-light catppuccin-latte one-light solarized-light
    solarized-dark night-owl rose-pine ayu-dark dark-modern kanagawa-wave everforest-dark synthwave-84
    light-modern rose-pine-dawn ayu-light gruvbox-light everforest-light tokyo-night-light light-owl kanagawa-lotus
    catppuccin-macchiato catppuccin-frappe tokyo-night-storm palenight cobalt2 ayu-mirage rose-pine-moon vesper
    horizon oxocarbon poimandres kanagawa-dragon
    high-contrast-dark high-contrast-light
)

file(GLOB found RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}/themes CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/themes/*.json)
foreach(file IN LISTS found)
    string(REGEX REPLACE "\\.json$" "" id ${file})
    if(NOT id IN_LIST NPPTHEMES_BUILT_IN)
        message(FATAL_ERROR "themes/${file} is missing from cmake/BuiltInThemes.cmake")
    endif()
endforeach()

set(code "// Written by CMake from the files in themes/.\n#include \"core/BuiltInThemes.h\"\n\n#include <array>\n\nnamespace nppthemes {\nnamespace {\n\nusing namespace std::string_view_literals;\n\n")
list(LENGTH NPPTHEMES_BUILT_IN count)
string(APPEND code "constexpr std::array<std::string_view, ${count}> themes{{\n")
foreach(id IN LISTS NPPTHEMES_BUILT_IN)
    set(path ${CMAKE_CURRENT_SOURCE_DIR}/themes/${id}.json)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${path})
    file(READ ${path} text)
    string(APPEND code "    R\"theme(${text})theme\"sv,\n")
endforeach()
string(APPEND code "}};\n\n} // namespace\n\nstd::span<const std::string_view> builtInThemes() {\n    return themes;\n}\n\n} // namespace nppthemes\n")
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/BuiltInThemes.cpp CONTENT "${code}" @ONLY)
