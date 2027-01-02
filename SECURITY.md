# Security

Please report a vulnerability through [private vulnerability reporting](https://github.com/0langa/npp-themes/security/advisories/new) and not in a public issue. Name the versions of the plugin, Notepad++ and Windows, and the steps to reproduce it. The latest release gets fixes.

What is worth knowing about the plugin's security:

- It runs inside Notepad++ with the same rights as Notepad++.
- It never uses the network and collects nothing.
- It writes only to its own settings folder, to `themes\NppThemes.xml` in Notepad++'s settings, to files you choose when you save something, and copies an imported `.xml` theme into Notepad++'s `themes` folder.
- Theme files are data. They can set colors and nothing else.
- Releases are built by GitHub Actions from the tagged source, with checksums and a build attestation.
