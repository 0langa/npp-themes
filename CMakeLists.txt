cmake_minimum_required(VERSION 3.24)

project(NppThemes VERSION 1.0.0 LANGUAGES CXX RC)

include(CTest)
include(FetchContent)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Notepad++ does not install the Visual C++ runtime, so the plugin brings its own.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/bin)

FetchContent_Declare(
    npp_sdk
    GIT_REPOSITORY https://github.com/npp-plugins/plugintemplate.git
    GIT_TAG 987553015dc12caf2ca0e49617ba1f0e2d17faae
    SOURCE_SUBDIR none # only the headers are needed
)
set(JSON_BuildTests OFF CACHE INTERNAL "")
set(JSON_Install OFF CACHE INTERNAL "")
FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG 65ee68451d8eb2b5f3a30b410476ab83deb3289b
)
set(PUGIXML_BUILD_TESTS OFF CACHE INTERNAL "")
set(PUGIXML_BUILD_SAMPLES OFF CACHE INTERNAL "")
FetchContent_Declare(
    pugixml
    GIT_REPOSITORY https://github.com/zeux/pugixml.git
    GIT_TAG ee86beb30e4973f5feffe3ce63bfa4fbadf72f38
)
FetchContent_MakeAvailable(npp_sdk nlohmann_json pugixml)

function(nppthemes_target target)
    target_include_directories(${target} PRIVATE src)
    target_compile_definitions(${target} PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
        NPP_THEMES_VERSION=L"${PROJECT_VERSION}")
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /WX /permissive- /utf-8 /EHsc /guard:cf /MP)
        target_link_options(${target} PRIVATE /DYNAMICBASE /NXCOMPAT /guard:cf)
        # Symbol files for release builds too, so that a crash report can be read.
        target_compile_options(${target} PRIVATE $<$<CONFIG:Release>:/Zi>)
        target_link_options(${target} PRIVATE $<$<CONFIG:Release>:/DEBUG /OPT:REF /OPT:ICF>)
    endif()
endfunction()

include(cmake/BuiltInThemes.cmake)

# Themes, settings and files.
add_library(NppThemesCore STATIC
    ${CMAKE_CURRENT_BINARY_DIR}/generated/BuiltInThemes.cpp
    src/core/CodeThemeImport.cpp
    src/core/Color.cpp
    src/core/Files.cpp
    src/core/NativeOption.cpp
    src/core/Settings.cpp
    src/core/StyleFile.cpp
    src/core/StyleMap.cpp
    src/core/Theme.cpp
    src/core/ThemeLibrary.cpp
)
nppthemes_target(NppThemesCore)
target_link_libraries(NppThemesCore PUBLIC nlohmann_json::nlohmann_json pugixml::pugixml)

# Drawing and the settings window, no Notepad++ needed.
add_library(NppThemesUi STATIC
    src/app/Controller.cpp
    src/ui/Accessibility.cpp
    src/ui/Canvas.cpp
    src/ui/Logo.cpp
    src/ui/Pages.cpp
    src/ui/Preview.cpp
    src/ui/ThemeWindow.cpp
    src/ui/Ui.cpp
)
nppthemes_target(NppThemesUi)
target_link_libraries(NppThemesUi PUBLIC NppThemesCore comctl32 d2d1 dwmapi dwrite gdi32 ole32 oleaut32 shell32
    uiautomationcore user32 uuid)

# Everything that touches Notepad++'s own windows.
add_library(NppThemesHost STATIC
    src/host/Host.cpp
    src/host/HostDialogs.cpp
    src/host/IconTint.cpp
    src/host/ListHeaders.cpp
    src/host/MenuPainter.cpp
    src/host/NativeOptions.cpp
    src/host/ScrollBars.cpp
    src/host/TitleStrip.cpp
    src/host/WindowStyle.cpp
)
nppthemes_target(NppThemesHost)
target_include_directories(NppThemesHost SYSTEM PUBLIC ${npp_sdk_SOURCE_DIR}/src)
target_link_libraries(NppThemesHost PUBLIC NppThemesUi oleacc uxtheme)

configure_file(src/plugin/NppThemes.rc.in ${CMAKE_CURRENT_BINARY_DIR}/generated/NppThemes.rc @ONLY)
add_library(NppThemes SHARED
    ${CMAKE_CURRENT_BINARY_DIR}/generated/NppThemes.rc
    src/plugin/App.cpp
    src/plugin/NppBackend.cpp
    src/plugin/PluginMain.cpp
    src/plugin/PresetMenu.cpp
    src/plugin/StartGuard.cpp
)
nppthemes_target(NppThemes)
target_link_libraries(NppThemes PRIVATE NppThemesHost advapi32)

add_executable(theme-tool tools/theme-tool.cpp)
nppthemes_target(theme-tool)
target_link_libraries(theme-tool PRIVATE NppThemesCore)

if(BUILD_TESTING)
    add_executable(unit-tests
        src/plugin/StartGuard.cpp
        tests/ControllerTests.cpp
        tests/CoreTests.cpp
        tests/Logo.rc
        tests/MenuTests.cpp
        tests/UiTests.cpp
        tests/WindowTests.cpp
    )
    nppthemes_target(unit-tests)
    target_include_directories(unit-tests PRIVATE tests)
    target_compile_definitions(unit-tests PRIVATE NPPTHEMES_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
    target_link_libraries(unit-tests PRIVATE NppThemesHost)
    foreach(part RANGE 1 4) # for `ctest --parallel`
        add_test(NAME unit-${part} COMMAND unit-tests ${part}/4)
    endforeach()

    add_executable(ui-host tests/Logo.rc tests/ui-host.cpp)
    nppthemes_target(ui-host)
    target_include_directories(ui-host PRIVATE tests)
    target_link_libraries(ui-host PRIVATE NppThemesUi windowscodecs)

    # A second plugin that tests the first one inside a real Notepad++, see tests/HostDriver.cpp.
    add_library(HostDriver SHARED tests/HostDriver.cpp)
    nppthemes_target(HostDriver)
    target_include_directories(HostDriver PRIVATE tests)
    target_link_libraries(HostDriver PRIVATE NppThemesHost dbghelp windowscodecs)
endif()
