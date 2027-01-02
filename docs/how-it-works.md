# How it works

For people who want to change the code, or to know what the plugin does to their editor.

## Colors of the window

In dark mode, Notepad++ draws its window with twelve colors that the user can customize under *Preferences > Dark Mode*. There is no plugin message to set them, but the Preferences dialog applies and saves a change at once. `HostDialogs` creates that dialog without letting it appear and operates its controls with the same messages a user's clicks cause. Notepad++ does the rest, exactly as if the user had done it.

The controls are found by number. Notepad++'s translation files use the same numbers, so they cannot change without breaking every translation. They were the same in all 13 versions compared, from 8.5.8 to 8.9.9.1. What they do has changed once: before 8.8, the buttons for the colors of content and dialogs stood beside each other's label. Every access checks that the control exists and is of the right kind. An option that is missing in a version does not show up in the theme window.

Style files work the same way: the plugin writes `themes\NppThemes.xml` and selects it in the hidden Style Configurator. It never writes to the user's `stylers.xml`.

Light themes use the same twelve colors, so dark mode stays on for them as well. `WindowStyle` then switches buttons, check boxes and scroll bars back to their light kind, and `IconTint` turns the light lines of the dark-mode icons dark.

## Notepad++'s own look

Before the first change, the plugin notes down what is chosen in Notepad++, for light and dark mode, and *Undo all* sets it again. The own look is something else: the choices of a fresh installation. `NativeOption` has them as a table, and `tools/host-test.ps1` compares the result with an untouched Notepad++, on CI in several versions.

If the user has changed `stylers.xml`, it no longer has the styles of a fresh installation. Then the plugin selects a second style file, which it makes from `stylers.model.xml`.

## What Windows would draw

| Part | How | Code |
| --- | --- | --- |
| Title bar, border, corners | Documented window attributes of Windows 11 | `WindowStyle` |
| Popup menus | Taken over while open, given back and measured anew by Windows when they close | `MenuPainter` |
| Merged title bar | One more band in Notepad++'s own toolbar area. The window keeps its normal frame style, so snapping and animations work | `TitleStrip` |
| Scroll bars of the text | A window of the same size over each original, which keeps doing the counting | `ScrollBars` |

All of it is taken away again before Notepad++ closes and when a theme is turned off.

Menus have one more problem. Before Windows fades a menu in, it has the entries drawn into a device context that all programs share. If several programs open menus at the same moment and one of them ends soon after, Windows may delete that context along with it. From then on, menus open white in every program until the user signs out, and an entry only appears when the mouse is over it. `MenuPainter` notices a menu that opened without having been drawn, and has it drawn once more without the fade. A few Notepad++ that are tested side by side are enough to cause it, on hidden desktops too, so the tests open fading menus only on GitHub's machines and in Windows Sandbox.

## Styles of 90 languages

A theme names 26 roles such as keyword, string or tag. `StyleMap` assigns each of the 1,774 styles in Notepad++'s `stylers.model.xml` to a role by its name, including styles that later versions may add. The model of the installed version is read each time, so a new language gets its colors without an update of the plugin.

## The parts of the code

| Folder | Content |
| --- | --- |
| `src/core` | Themes, colors, style files, settings. No windows. |
| `src/app` | What the plugin does, without Notepad++ and without a window. Tested with a stand-in for the editor. |
| `src/ui` | The theme window: drawing, widgets, pages, screen reader support |
| `src/host` | Everything that touches Notepad++'s windows |
| `src/plugin` | The plugin interface and the connection of the rest |
| `themes` | The built-in themes |

`tools/theme-tool` imports and checks themes on the command line. `tests/ui-host` shows the theme window without Notepad++ or draws its pages into pictures. `tools/host-test.ps1` runs the plugin in a real Notepad++, CI does so with several versions.

Tests run silently next to someone's work. If anything in them makes Windows beep, `tests/Silence.h` keeps that quiet and counts it. A sound that a test does not expect is a fault, and so is one that is missing where input was not accepted.
