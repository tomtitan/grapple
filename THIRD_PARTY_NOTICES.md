# Third-party notices

Grapple itself is released under the MIT License (see `LICENSE`). It includes or uses the
following third-party components, which are subject to their own licenses.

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
- License: GNU Lesser General Public License v3 (LGPL-3.0)
- Source code: <https://download.qt.io/official_releases/qt/>
- Used as: application framework (modules Qt Core, Gui, Widgets, Svg), linked dynamically. The Qt
  DLLs next to `Grapple.exe` can be replaced by the user. The full license texts are shown in
  Grapple under *Help → About Qt* and are available at <https://www.gnu.org/licenses/lgpl-3.0.html>.
- Qt and the Qt logo are trademarks of The Qt Company Ltd. The Qt logo shown next to
  *Help → About Qt* is not part of Grapple: it is loaded at runtime from the resources of Qt in
  `Qt6Widgets.dll` (the same image that the "About Qt" dialog of Qt displays) and is used only to
  refer to Qt.
