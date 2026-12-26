# Third-party notices

Grapple itself is released under the MIT License (see `LICENSE`). It includes or uses the
following third-party components, which are subject to their own licenses. The full license texts
that are not reproduced here are in the folder `licenses` of the source code and next to
`Grapple.exe`.

## Fluent UI System Icons

- Copyright (c) 2020 Microsoft Corporation
- License: MIT
- Source: <https://github.com/microsoft/fluentui-system-icons>
- Used for: toolbar, view buttons and navigation pane icons. The SVG files are embedded unchanged
  in `Grapple.exe` (see `resources/icons/fluent/`).

```
MIT License

Copyright (c) 2020 Microsoft Corporation

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## Qt<sup>®</sup>

- Version: Qt 6
- Copyright (C) The Qt Company Ltd. and other contributors
- License: GNU Lesser General Public License v3 (LGPL-3.0), see `licenses/LGPL-3.0-only.txt` and
  `licenses/GPL-3.0-only.txt` (the LGPL supplements the GPL)
- Source code: <https://download.qt.io/official_releases/qt/>
- Used as: application framework (modules Qt Core, Gui, Widgets, Svg), linked dynamically. Plugins of
  Qt also use Qt Network and come from Qt Image Formats (TIFF, WebP and others). The DLLs of Qt next to `Grapple.exe` can be replaced by the user. The
  standard texts of Qt in German and French (translations of Qt) are embedded in `Grapple.exe`.
- Qt itself contains third-party code under its own licenses, listed at
  <https://doc.qt.io/qt-6/licenses-used-in-qt.html>.
- Qt and the Qt logo are trademarks of The Qt Company Ltd. The Qt logo shown next to
  *Help → About Qt* is not part of Grapple: it is loaded at runtime from the resources of Qt in
  `Qt6Widgets.dll` (the same image that the "About Qt" dialog of Qt displays) and is used only to
  refer to Qt.

## LLVM runtime libraries (libc++, libunwind)

- Copyright (c) the LLVM Project contributors
- License: Apache License v2.0 with LLVM Exceptions, see `licenses/LLVM.txt`
- Source: <https://github.com/llvm/llvm-project>
- Used as: C++ runtime of the compiler llvm-mingw (`libc++.dll`, `libunwind.dll` next to `Grapple.exe`)

## MinGW-w64 runtime and winpthreads

- Copyright (c) the mingw-w64 project and other contributors
- License: several permissive licenses, see `licenses/mingw-w64-runtime.txt` and
  `licenses/winpthreads.txt` (MIT and BSD)
- Source: <https://www.mingw-w64.org/>
- Used as: C runtime support code linked into `Grapple.exe`, and `libwinpthread-1.dll` next to it

## Qt Installer Framework

- Copyright (C) The Qt Company Ltd. and other contributors
- License: GNU General Public License v3 with exceptions of The Qt Company, see
  `licenses/GPL-3.0-only.txt`
- Source code: <https://download.qt.io/official_releases/qt-installer-framework/> and
  <https://github.com/qtproject/installer-framework>
- Used as: setup program of Grapple and `Uninstall.exe` in the installation folder. These are separate
  programs; `Grapple.exe` contains no code of the framework.
- Contains libarchive, Copyright (c) 2003-2018 Tim Kientzle (BSD 2-Clause), and further third-party
  code, listed in the documentation: <https://doc.qt.io/qtinstallerframework/>
