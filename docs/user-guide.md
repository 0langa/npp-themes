# User guide

Open the theme window with *Plugins > Dark Mode & Custom Themes > Themes and layout…* or the half-filled circle in the toolbar. Changes apply as you click. `Esc` closes the window, `Ctrl+F` searches all pages at once.

## Themes

Click a card to use the theme. Two buttons on each card do more:

- The **star**, which shows when you point at the card, makes it a favorite. *Next theme* and *Previous theme* in the Plugins menu then stay among your favorites.
- The **three dots** offer to use it during the day or at night, make your own copy, export it, or delete it if it is yours.

The buttons at the top work with the theme in use:

- *Save as…* keeps it as your own theme, under a name you choose. You find it under *My own*.
- *Export…* writes it to a file, for another computer or someone else. *Import…* reads that file again.

*Import…* knows three kinds of theme files, which you can also drop on the window:

| File | From |
| --- | --- |
| `.json` | A Visual Studio Code color theme. You find it in the extension's `themes` folder. |
| `.xml` | A Notepad++ theme. It keeps its own colors for every language. |
| `.json` | A theme exported by this plugin. |

*Notepad++'s own look*, the first card, makes Notepad++ look as freshly installed: colors, toolbar, tabs, margins and all other options of this window. The layout you had comes back with the next theme. How to return to the way it was before the plugin is under [Going back](#going-back).

## Presets

![The page Presets with the looks Work, Night and Presentation](images/presets.png)

A preset keeps a whole look under one name: theme, accent color, window, toolbar, tabs, margins and fonts. *Save the present look…* makes one, and a click on its card brings all of it back.

- What you change afterwards does not touch the preset. A line at the top offers to save the changes in it, a click on the card takes them back.
- If a preset replaces a look that is not saved in any, *Bring it back* returns to that one.
- A preset goes with its theme. If you change a color of the theme, the preset has the new color too.
- Options that are about what Notepad++ does stay as they are, such as closing a tab with a double-click or previews of documents.
- The **three dots** on a card give the preset the present look, rename it, move it to the front, export or delete it, or use it during the day or at night.
- *Import…* reads a preset that someone has exported. If its theme is their own, it comes along.

The Plugins menu lists the first nine presets, and each of these places can have a [key](#keyboard-shortcuts).

## Colors

![The page Colors with a sample, sliders and all colors of a theme](images/color-editor.png)

Change any color, and the plugin makes your own copy of the theme. The original stays as it is, and your copy is saved as you go. To keep a version before you go on, use *Save as…*. `Ctrl+Z` and `Ctrl+Y` undo and redo.

- In the color picker, press the pipette, drag it anywhere on the screen and let go to pick a color from there.
- A small arrow in a color's field makes the color automatic again. Automatic colors follow from the main ones.
- The four sliders adjust all colors at once. A double-click sets a slider back to zero.
- If colors are hard to read, a line at the top names them and offers to fix them.
- *Accent color* replaces the accent of every theme, by the one from Windows or your own.

## Text area

Font, size, line spacing, bold keywords and italic comments apply to every theme. *As set in Notepad++* leaves the choice to the Style Configurator.

*Less formatting* takes something away from every theme: bold, italic or underlined text, colored backgrounds, or the colors of the code altogether.

User-defined languages come with fixed colors that rarely suit a theme. *Fit the colors of your own languages* puts them on the theme's background and makes them readable. The language itself is not changed.

## Window

*Layouts* arrange the window in one click. Save your own by entering a name. A layout leaves colors and fonts alone, a [preset](#presets) has them too.

*Merged with the menu* puts title, menu and window buttons into one row:

- Drag the free space to move the window, double-click it to maximize.
- `Alt` or `F10` moves into the menu, `Alt` and a letter opens one.
- Menus that do not fit are behind the three dots. If you turn the menu bar off, a menu button stands for all of them.

Right-to-left languages keep the normal title bar.

## Automatic

Switches between a light and a dark theme with Windows or at times you set. A theme you pick in between stays until the next switch.

Your [presets](#presets) are in the same two lists. With one of them, fonts and layout change along with the colors.

## Keyboard shortcuts

The plugin sets none, so that it never collides with yours. Give its commands keys under *Settings > Shortcut Mapper > Plugin commands*. There, *Preset 1* to *Preset 9* stand for the first presets in the order of their page.

## Going back

*Backup and about* has three buttons for this. Your themes and settings stay with each of them.

- **Use it** switches to Notepad++'s own look, as freshly installed. It does the same as the first card under *Themes*.
- **Bring back** returns to the colors you had before the plugin. Toolbar, tabs and margins stay as they are.
- **Undo all** also resets toolbar, tabs, margins and everything else to how it was before the plugin changed it for the first time. Do this before you remove the plugin.

If Notepad++ should end unexpectedly right after two starts in a row, the plugin turns off its own title bar, menus and scroll bars by itself and tells you.

## Files

| What | Where |
| --- | --- |
| Settings | `NppThemes\settings.json` in the folder for plugin settings |
| Your themes | `NppThemes\themes` beside it |
| The style file Notepad++ uses | `themes\NppThemes.xml` in Notepad++'s settings folder |
| Notepad++'s own styles, for its own look if you have changed yours | `themes\Default (as installed).xml` beside it |

Your own styles in `stylers.xml` stay as they are. *Open the folder* on the page *Backup and about* takes you to the first two.

To take everything to another computer, use *Save…* on the same page. It puts all settings, your own themes, your presets and your layouts into one file. *Load…* reads it there. Themes, presets and layouts that are already on that computer stay, the other settings are replaced.

## Good to know

- Notepad++ runs in its dark mode while a theme is in use, for light themes too. Only there it lets its window be colored.
- Choosing other colors under *Preferences > Dark Mode* turns the theme off. Your choice wins.
- Changes in the Style Configurator go into `NppThemes.xml`. File extensions, your own keywords and the font survive a theme change, colors do not. Use the Colors page for those. Changes that you have not saved there are saved before another theme is used.
- With a high contrast theme in Windows, the plugin leaves the window alone.
- On Windows 10, the normal title bar can be dark or light but not colored. The merged one is colored everywhere.
- A few options need a newer Notepad++. They only appear where they exist.
