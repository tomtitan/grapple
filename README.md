# Grapple

<p align="center"><img src="resources/grapple.png" alt="Grapple logo" width="96"></p>

Grapple is a lightweight file manager for Windows, built as a replacement for Windows Explorer.
It is written in C++17 with Qt<sup>®</sup> 6 Widgets and integrates directly with the Windows Shell
(context menus, Recycle Bin, Quick Access, clipboard, file properties).

> **AI-assisted development:** This project was created with the help of AI (Anthropic Claude).
> Code, build scripts and documentation were generated and refined in collaboration with an AI assistant
> and reviewed by a human developer.

---

## Features

### Navigation
- **Navigation pane (left):** on top a collapsible "Quick Access" list (the folders pinned in Windows Explorer). Its height fits its content, so it is always reachable without scrolling; a single click opens the folder. The last height is restored on start, so the layout does not jump while the pinned folders are still loading, and the list always starts expanded. Below it "This PC" with all drives as an expandable tree. Subfolders load lazily on expand. Right-click the "Quick Access" header to reload it after pinning folders in Windows Explorer.
- **Tree sync:** the tree follows the content pane. Changing folders expands the path and selects the current folder.
- **Address bar:** breadcrumb with subfolder drop-down menus (›). Clicking the empty area, `Alt+D`, `Ctrl+L` or `F4` switches to text input with auto-completion and environment variable expansion (e.g. `%USERPROFILE%`).
- **History:** Back/Forward via `Alt+Left` / `Alt+Right`, `Backspace` and mouse buttons 4/5. `Alt+Up` goes to the parent folder.

### Views
- **List** (names only, arranged in columns), **Details** (name, date modified, type, size; optional date created and attributes), **Icons** (with image thumbnails).
- Icon size 32–256 px via slider or `Ctrl+Mouse wheel`.
- List view: the column width adapts to the longest name (up to 75 % of the view width). Truncated names are shown in full as a tooltip.
- File extensions are always shown.
- Thumbnails load asynchronously in a thread pool and are cached.
- **Responsive on slow drives:** folders, drives, the navigation tree, Quick Access and file icons are read in worker threads, so the window stays usable while a network drive, a VPN connection or a cloud folder answers slowly. Meanwhile the view shows "Loading…" with a spinning circle; an empty folder says "This folder is empty.", and a folder that cannot be read shows the reason instead of a message box. Drives that are plugged in, mapped or removed appear and disappear on their own.

### Sorting, grouping, filtering
- Sort by any column, ascending or descending (column header or menu).
- "Folders first" or mixed with files.
- Natural sort order ("File 2" before "File 10").
- Grouping (Details view) by date modified, type, size, date created or attributes. Clicking a group header selects the whole group.
- Show/hide hidden items (`Ctrl+H`) and protected operating system files.

### File operations
- Double-click / `Enter` opens files with the associated application; folders and shortcuts to folders open inside Grapple.
- Native **Windows Shell context menu** including shell extensions ("Send to", "Open with", "New", dynamically filled submenus such as "PowerShell 7", …). The background menu adds View / Sort / Group entries. Context menus follow the Windows light/dark theme.
- **Pin state everywhere:** a pinned folder offers "Unpin from Quick Access" in every view (Quick Access list, folder tree and file list), not just in Quick Access as in Windows Explorer. All other entries stay those of the normal folder menu. Pinning or unpinning updates the Quick Access list immediately.
- `Del` moves to the Recycle Bin, `Shift+Del` deletes permanently (with confirmation).
- Cut / Copy / Paste compatible with Windows Explorer.
- Drag & drop, including onto tree nodes.
- Rename (`F2`), New folder (`Ctrl+Shift+N`), Properties (`Alt+Enter`), Copy as path (`Ctrl+Shift+C`).
- Automatic refresh when the folder content changes.

### Windows integration
The *Tools* menu collects the commands that integrate Grapple into Windows.
- **Add to Start menu / Remove from Start menu:** creates or removes the shortcut `Grapple.lnk` to the running `Grapple.exe` in your Start menu (*All apps*), like the setup program does. Useful if you left out the entry during the installation or built Grapple yourself; it is required for offering to pin Grapple to the taskbar (see below). An entry that was installed for all users can only be removed with administrator rights.
- **Pin to taskbar / Unpin from taskbar:** pins Grapple to the Windows taskbar or removes the pin. Both entries show the current state each time the menu opens, so they also reflect changes made directly on the taskbar or in the Start menu.
  - *Pin to taskbar* uses the Windows pinning API (`TaskbarManager`): Windows shows its own prompt, and you confirm the pin there. Windows only allows this for programs with a Start menu entry: if pinning fails, choose *Add to Start menu* first and try again. Windows needs a few seconds to recognize a new Start menu entry; pinning right after adding it fails, so wait a moment before you pin. The two commands are independent; pinning never adds the Start menu entry by itself. The API is available for desktop programs since Windows 11 builds 26100.7705 / 26200.7705 (KB5074105); earlier versions require an access token from Microsoft. If Windows does not allow the prompt (no Start menu entry, older Windows, group policy, notifications turned off), Grapple explains the remedies: add Grapple to the Start menu (if it has no entry yet), or pin it manually: right-click the Grapple button on the taskbar and choose *Pin to taskbar*.
  - Windows adds a new pin at the end of the taskbar; drag the button to the first position if you want it there.
  - Grapple identifies itself to Windows with the AppUserModelID `TomTitan.Grapple`, so the running window, the Start menu entry and the pin belong together. A pin created before this ID existed may show up as a separate button next to the running Grapple; unpin it and pin Grapple again.
  - Start menu entry and pin refer to the current location of `Grapple.exe`; add and pin again after moving the program.

### Languages
- User interface in **English**, **German** and **French**, including the standard texts of Qt (dialog buttons, key names).
- On start Grapple uses the Windows display language; if it is not available, English.
- *View → Language* switches the language immediately (the window is rebuilt in the same folder) or returns to *Automatic*. An explicitly chosen language is kept for the next start.
- Additional languages can be added without rebuilding (see [External translations](#external-translations)).

### Keyboard shortcuts

| Shortcut | Action |
|---|---|
| `Alt+Left`, `Backspace` | Back |
| `Alt+Right` | Forward |
| `Alt+Up` | Up one level |
| `F5`, `Ctrl+R` | Refresh |
| `Alt+D`, `Ctrl+L`, `F4` | Edit address bar |
| `Ctrl+N` | New window |
| `Ctrl+W` | Close window |
| `Ctrl+Shift+N` | New folder |
| `F2` | Rename |
| `Del` | Delete (Recycle Bin) |
| `Shift+Del` | Delete permanently |
| `Alt+Enter` | Properties |
| `Ctrl+X` / `Ctrl+C` / `Ctrl+V` | Cut / Copy / Paste |
| `Ctrl+A` | Select all |
| `Ctrl+Shift+C` | Copy as path |
| `Ctrl+Shift+1` / `2` / `3` | List / Details / Icons view |
| `Ctrl+H` | Show/hide hidden items |
| `Ctrl+Mouse wheel` | Change icon size |
| Mouse buttons 4/5 | Back / Forward |

All shortcuts are also listed in the app under *Help → Keyboard shortcuts*.

---

## Installation

1. Download `Grapple-<version>-Setup.exe` from the
   [Releases page](https://github.com/tomtitan/grapple/releases).
2. Start it and follow the pages: installation folder, components, license, installation.
3. Grapple is then in the Start menu under *All apps*, unless you deselected *Start menu entry* on the component page.

The setup program decides by the way you start it for whom it installs. You can change the folder in both cases:

| Start | Installed for | Default folder |
|---|---|---|
| Double-click | you only, no administrator rights needed | `%LOCALAPPDATA%\Programs\Grapple` |
| Right-click → *Run as administrator* | all users | `C:\Program Files\Grapple` |

The setup program is not digitally signed, so Windows may show a warning from SmartScreen
(*More info → Run anyway*).

**Update:** start the new setup program the same way as before. It offers to remove the installed version first; your
settings are kept. Removing the installed version closes it if it is running.

**Uninstall:** in Windows under *Settings → Apps → Installed apps*, or with `Uninstall.exe` in the installation folder.
This removes the program and its Start menu entry. The settings in the registry stay (see [Usage](#usage)).
Remove a taskbar pin before with *Tools → Unpin from taskbar*.

**Unattended installation:**

```
Grapple-<version>-Setup.exe install --accept-licenses --confirm-command
"<folder>\Uninstall.exe" purge --confirm-command
```

Add `--root <folder>` to the first command to choose another folder. To leave out the Start menu entry, use
`install org.pinske.grapple.app --no-default-installations`.

To build Grapple yourself, see [Building](#building).

---

## Requirements

To run Grapple you only need Windows 10 or 11 (64-bit). The other components are needed for building.

| Component | Version |
|---|---|
| OS | Windows 10 or 11 (64-bit) |
| Qt | 6.x with the Widgets and Svg modules (developed with Qt 6.12.1) |
| Compiler | C++17 compiler for Windows; developed with **llvm-mingw** (Clang) |
| CMake | 3.21 or newer |
| Generator | Ninja (recommended) |

Windows libraries linked: `shell32`, `ole32`, `oleaut32`, `uuid`, `shlwapi`, `comctl32`, `mpr`, `runtimeobject`.

---

## Building

### Option 1: `build.cmd` (recommended)

```
build.cmd            (Release)
build.cmd Debug
build.cmd installer  (Release and the setup program)
```

The script configures, builds and deploys the application. It expects this tool layout:

| Component | Path |
|---|---|
| Kit for Qt | `C:\workspaces\tools\qt\6.12.1\llvm-mingw_64` |
| Compiler | `C:\workspaces\tools\qt\Tools\llvm-mingw2217_64` (fallback `llvm-mingw1706_64`) |
| CMake | `C:\workspaces\tools\qt\Tools\CMake_64` |
| Ninja | `C:\workspaces\tools\qt\Tools\Ninja` |

Adjust `TOOLS_ROOT`, `KIT_DIR` and `COMPILER_DIR` at the top of `build.cmd` if your Qt installation lives elsewhere.

Output: `build\Release\Grapple.exe` (or `build\Debug\Grapple.exe`) together with the Qt DLLs (via `windeployqt`) and the llvm-mingw runtime (`libc++.dll`, `libunwind.dll`, `libwinpthread-1.dll`) and the license texts.
The translations (of Grapple and of Qt) are compiled into `Grapple.exe`; no `translations` folder is needed.

### Installer

`build.cmd installer` also creates the setup program `build\Grapple-<version>-Setup.exe` with the Qt Installer Framework,
expected in `C:\workspaces\tools\qt\Tools\QtInstallerFramework\4.11` (`IFW_DIR` in `build.cmd`).

The sources are in `installer/`: `config/` describes the setup program and its pages, `packages/` the two components
(program and Start menu entry). CMake inserts version and date and writes the result to `build\Release\installer`.
The setup program itself is not part of the repository; publish it as an asset of a GitHub release.

### Option 2: Qt Creator

1. Open `CMakeLists.txt` in Qt Creator.
2. Select the kit **"Desktop Qt 6.12.1 llvm-mingw 64-bit"** (or another kit for Qt 6).
3. Build and run.

### Option 3: Manual CMake

```
cmake -S . -B build\Release -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=<kit-path>
cmake --build build\Release --parallel
windeployqt --no-translations --no-system-d3d-compiler --no-opengl-sw build\Release\Grapple.exe
```

When building with llvm-mingw, also copy `libc++.dll`, `libunwind.dll` and `libwinpthread-1.dll` from the compiler's `bin` directory next to `Grapple.exe`.
If you distribute the result, add `LICENSE`, `THIRD_PARTY_NOTICES.md` and the folder `licenses` as well.

### Translations

English is the source language. The translations live in `translations/` as Qt Linguist files:

| File | Content |
|---|---|
| `grapple_de.ts` | German |
| `grapple_fr.ts` | French |
| `grapple_en.ts` | English plural forms only ("1 item" / "2 items") |

The build compiles them with `lrelease`, merges the translations of Qt in the same language (`MERGE_QT_TRANSLATIONS`)
and embeds the result as resource `:/i18n/grapple_<lang>.qm`.

- After changing or adding texts in the code (`tr()`), update the `.ts` files and translate the new entries,
  e.g. with Qt Linguist:
  ```
  cmake --build build\Release --target update_translations
  ```
- To add a language, add `translations/grapple_<lang>.ts` to `qt_add_translations()` in `CMakeLists.txt`,
  run `update_translations` and translate the file. The language menu picks it up automatically.

### External translations

Besides the embedded catalogs, Grapple loads translations from a `translations` folder next to `Grapple.exe`.
This allows adding a language or correcting texts without rebuilding Grapple:

```
Grapple.exe
translations\
    grapple_es.qm       adds Spanish
    grapple_de.qm       overrides texts of the embedded German translation
```

- **New language:** a `grapple_<lang>.qm` file appears in *View → Language* after restarting Grapple.
  Language codes as in Qt: `es`, `it`, `pt_BR`, …
- **Existing language:** the external file takes precedence for every text it contains; all other texts
  (including those of Qt) still come from the embedded catalog. A partial translation is therefore sufficient.
- **Detection:** in *Automatic* mode external languages count like embedded ones.

To create a catalog, copy `translations/grapple_de.ts` (or run `lupdate` on the sources), set the `language`
attribute in the `<TS>` tag, translate it with Qt Linguist and compile it with `lrelease`. For a new language,
merge the translation of Qt in the same language so that dialog buttons and key names are translated as well
(Qt ships `qtbase_<lang>.qm` in `<kit-path>\translations`, where `<kit-path>` is the folder of the kit for Qt):

```
lrelease grapple_es.ts <kit-path>\translations\qtbase_es.qm -qm grapple_es.qm
```

Without the `qtbase` file, the texts of Qt itself stay English. To ship a language permanently, add the `.ts` file to
`qt_add_translations()` instead (see above).

---

## Usage

```
Grapple.exe                  Opens the last visited folder
Grapple.exe "C:\Path"        Opens the given folder
Grapple.exe "This PC"        Opens "This PC" (the translated name, e.g. "Dieser PC", works as well)
```

The setup program uses two more commands, which work without a window (exit code 0 on success):

```
Grapple.exe --add-to-start-menu [--all-users]
Grapple.exe --remove-from-start-menu
```

Settings (view mode, icon size, sorting, grouping, filters, columns, window geometry, last folder, language, and the
pinned folders shown last) are stored in the registry under
`HKCU\Software\TomTitan\Grapple`.

---

## Project structure

```
grapple/
├── .github/ISSUE_TEMPLATE/ Issue forms: bug report, feature request, translation
├── CMakeLists.txt
├── build.cmd               Build script (Qt + llvm-mingw + Ninja)
├── CODE_OF_CONDUCT.md      Rules for GitHub Issues
├── CONTRIBUTING.md         How to report bugs and request features
├── LICENSE                 MIT License
├── README.md               This file
├── SECURITY.md             How to report security vulnerabilities
├── THIRD_PARTY_NOTICES.md  Third-party components and their licenses
├── installer/              Sources of the setup program (Qt Installer Framework)
├── licenses/               Full license texts of Qt and the compiler runtime, shipped with the binaries
├── resources/              Icon, application manifest, Windows resource file, Qt resources
│   └── icons/fluent/       Fluent UI System Icons (Microsoft, MIT License), unchanged SVG files
├── src/                    Source code
└── translations/           Qt Linguist translations (German, French, English plural forms)
```

| File | Responsibility |
|---|---|
| `main.cpp` | Entry point, application metadata, optional start folder argument |
| `mainwindow.*` | Main window, actions, menus, navigation/history, tree ↔ content synchronisation |
| `foldermodel.*` | Folder content model: asynchronous loading, filtering, sorting, two-level grouping, rename, drag & drop |
| `navigationmodel.*` | "Quick Access" / "This PC" tree, lazy loading of subfolders in worker threads ("Loading…" placeholder) |
| `navigationpane.*` | Left pane: collapsible "Quick Access" list (height fits content, restored on start) above the "This PC" tree |
| `directoryreader.*` | Folder enumeration incl. Windows attributes (`FindFirstFileExW`), type names, drives |
| `shellintegration.*` | Windows Shell: context menus (`IContextMenu2/3`, "Unpin from Quick Access" for pinned folders in every view), Recycle Bin / copy (`SHFileOperationW`), open, properties, Quick Access, clipboard |
| `windowsintegration.*` | Windows integration (menu *Tools*): AppUserModelID, Start menu entry, taskbar pin (`TaskbarManager`, unpin via the internal pin list) |
| `thumbnailprovider.*` | Asynchronous image thumbnails (worker threads) with cache |
| `async.*` | Runs blocking work (file system, network drives, Windows Shell) in worker threads and returns the result to the GUI thread |
| `iconloader.*` | Shell icons of files, folders and drives, fetched in worker threads and cached |
| `folderwatcher.*` | Watches the current folder for changes (`QFileSystemWatcher` in its own thread) |
| `statusoverlay.*` | Hint on top of an empty view: "Loading…" with spinner, "This folder is empty." or an error |
| `addressbar.*` | Breadcrumb address bar |
| `fileviews.*` | Details / List / Icons views, rename editor |
| `localization.*` | User interface language: embedded and external translations, system language detection, setting, translators |
| `icons.*` | Toolbar and navigation icons (Fluent UI System Icons) rendered from SVG; monochrome icons follow the light/dark theme |
| `fileentry.h` | Data structure for a single file entry |
| `pathutil.h` | Path helper functions |

---

## Reporting bugs and feature requests

Found a bug or have an idea for an improvement? Please open an issue on GitHub:
<https://github.com/tomtitan/grapple/issues>

Issue forms for bug reports, feature requests and translations guide you through the details. Before opening a new issue, please check whether it has already been reported. A helpful bug report includes:

- Grapple version (*Help → About Grapple*)
- Windows version (e.g. Windows 11 24H2)
- Steps to reproduce the problem
- Expected and actual behavior
- Screenshots, if applicable

Please report security vulnerabilities privately, see [SECURITY.md](SECURITY.md).

---

## Project status

Grapple is a hobby project developed in my spare time. It is provided "as is", without warranty of any kind.
I am happy to receive bug reports and suggestions, but I cannot guarantee that feature requests will be
implemented or that bugs will be fixed in a timely manner.

---

## Contributing

Thank you for your interest in Grapple! As this is a spare-time project, I do not have the capacity to review
external code contributions. **Pull requests are therefore not accepted** and are disabled for this repository.

You are very welcome to contribute in other ways:

- Report bugs and suggest features via [GitHub Issues](https://github.com/tomtitan/grapple/issues).
- Fork the project and adapt it to your needs — the [MIT License](LICENSE) allows this.

---

## License

Grapple is released under the [MIT License](LICENSE).

Grapple uses [Qt 6](https://www.qt.io/), which is available under the LGPL v3. Qt is linked dynamically,
so the Qt libraries can be replaced by the user. When distributing binaries, include the license texts of Qt
(folder [`licenses`](licenses/)) and state where the Qt source code can be obtained. Qt and the Qt logo are trademarks of The Qt Company Ltd.

The toolbar and navigation icons are taken from the
[Fluent UI System Icons](https://github.com/microsoft/fluentui-system-icons),
Copyright (c) 2020 Microsoft Corporation, released under the MIT License. The unchanged SVG files and the
license text are in [`resources/icons/fluent/`](resources/icons/fluent/).

All third-party notices are collected in [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md). The file is
embedded in `Grapple.exe` and shown under *Help → Third-party licenses*, so every copy of the program
carries the required copyright and license notices.
