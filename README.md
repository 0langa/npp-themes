<img src="docs/images/logo.png" alt="Logo: a window with lines of code, half dark and half light" width="96" align="right">

# Dark Mode & Custom Themes

[![CI](https://github.com/0langa/npp-themes/actions/workflows/ci.yml/badge.svg)](https://github.com/0langa/npp-themes/actions/workflows/ci.yml)

A [Notepad++](https://notepad-plus-plus.org) plugin that brings dark mode and custom themes to the whole window: text, menus, tabs, toolbar, title bar, scroll bars and dialogs. Dark and light, live, without a restart.

![Notepad++ with the theme Modern Dark, title and menu in one row](docs/images/modern-dark.png)

## What it does

- **46 themes**, 15 of them light, from Dracula, Nord, Catppuccin and Solarized to six made for Notepad++. The themes that come with Notepad++ work for the whole window too.
- **Imports** themes for Visual Studio Code (`.json`) and Notepad++ (`.xml`). Drop the file on the theme window.
- **Theme editor** for every color, with undo, a check for colors that are hard to read, and sliders for contrast, colorfulness, brightness and warmth. Save your themes under a name and export them to a file.
- **Title bar and menu in one row**, if you like. Snapping, dragging and the Alt key keep working.
- **Scroll bars** in theme colors that show where bookmarks, changes and found words are.
- **All look options in one window**: 62 settings from all over Notepad++, plus font, line spacing, window corners, opacity and more. Searchable, and applied as you click.
- **Layouts** from Classic to Focus, and your own.
- **Presets** keep a whole look under one name: theme, layout and fonts. Change from Work to Night with one click or a key.
- **Light and dark by themselves**, following Windows or the clock, with a theme or a preset for each.
- **Everything in one file**, to take your settings, themes, presets and layouts to another computer.
- **Ways back.** One click makes Notepad++ look freshly installed, another one brings back everything as it was before the plugin.

![Four more themes: Paper, Catppuccin Mocha, SynthWave '84 and Solarized Light](docs/images/more-themes.png)

No telemetry, no network access, no changes to Notepad++'s program files.

## Install

You need Windows 10 or 11 and Notepad++ 8.6 or newer, 64-bit, 32-bit or ARM64.

1. Download the archive for your Notepad++ from [Releases](https://github.com/0langa/npp-themes/releases). *? > About Notepad++* says whether it is 64-bit, 32-bit or ARM64.
2. In Notepad++, choose *Settings > Import > Import plugin(s)…* and pick `NppThemes.dll` from the archive, or put it into a folder `NppThemes` inside Notepad++'s `plugins` folder.
3. Start Notepad++ again. The theme window opens by itself the first time. Later you find it under *Plugins > Dark Mode & Custom Themes* and in the toolbar.

Before you remove the plugin, open *Backup and about* in its window and choose *Undo all*.

The [user guide](docs/user-guide.md) explains the rest.

![The theme window](docs/images/theme-window.png)

## How it works

Notepad++ can color its own window in dark mode and applies the colors at once when its Preferences dialog says so. The plugin operates that dialog without showing it, so Notepad++ makes and saves every change itself. The rest, which Notepad++ leaves to Windows, the plugin colors on its own. [How it works](docs/how-it-works.md) has the details.

## Build

Visual Studio 2022 with the C++ desktop workload:

```powershell
cmake --preset x64
cmake --build --preset x64-release
ctest --preset x64-release
```

To try it in a portable copy of your Notepad++, with all checks:

```powershell
.\tools\host-test.ps1 -Binaries out\build\x64\bin\Release
```

## License

[GPL-3.0](LICENSE). Many themes are the work of others, see the [third-party notices](THIRD_PARTY_NOTICES.md).
