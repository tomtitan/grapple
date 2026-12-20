# Fluent UI System Icons

The SVG files in this folder are taken unchanged from the
[Fluent UI System Icons](https://github.com/microsoft/fluentui-system-icons) by Microsoft.

- Copyright (c) 2020 Microsoft Corporation
- License: MIT, see [`LICENSE`](LICENSE) (copied unchanged from the upstream repository)
- Source: <https://github.com/microsoft/fluentui-system-icons>, folder `assets/`,
  commit `acc9fdaa5aa29883ff9acf9b5c944c18d2eb7331` (2026-12-14)

Grapple embeds the files as Qt resources (`resources/grapple.qrc`, prefix `:/icons/fluent`).
`src/icons.cpp` renders them at runtime; for the monochrome "regular" and "filled" icons it replaces the
fill color `#212121` with the text color of the current palette (light/dark theme). The files
themselves are not modified.

| Use in Grapple | Icon | Style | Sizes |
|---|---|---|---|
| Back | `arrow_left` | regular | 16, 20, 24 |
| Forward | `arrow_right` | regular | 16, 20, 24 |
| Up | `arrow_up` | regular | 16, 20, 24 |
| Refresh | `arrow_clockwise` | regular | 16, 20, 24 |
| New folder | `folder_add` | regular | 16, 20, 24 |
| Delete | `delete` | regular | 16, 20, 24 |
| This PC | `laptop` | color | 16, 20, 24 |
| Quick access | `star` | color | 16, 20, 24 |
| Icons view | `grid` | filled | 16, 20, 24 |
| List view | `apps_list` | filled | 20, 24 |
| Details view | `apps_list_detail` | filled | 20, 24 |
| Menu: New window | `window_new` | regular | 16, 20, 24 |
| Menu: Open | `open` | regular | 16, 20, 24 |
| Menu: Properties | `wrench` | regular | 16, 20, 24 |
| Menu: Delete permanently | `delete_dismiss` | regular | 20, 24 |
| Menu: Rename | `rename` | regular | 16, 20, 24 |
| Menu: Close | `dismiss` | regular | 16, 20, 24 |
| Menu: Cut | `cut` | regular | 16, 20, 24 |
| Menu: Copy | `copy` | regular | 16, 20, 24 |
| Menu: Paste | `clipboard_paste` | regular | 16, 20, 24 |
| Menu: Select all | `select_all_on` | regular | 16, 20, 24 |
| Menu: Sort by | `arrow_sort` | regular | 16, 20, 24 |
| Menu: Ascending | `text_sort_ascending` | regular | 16, 20, 24 |
| Menu: Descending | `text_sort_descending` | regular | 16, 20, 24 |
| Menu: Folders first | `folder_arrow_up` | regular | 16, 20, 24 |
| Menu: Group by | `group_list` | regular | 20, 24 |
| Menu: Hidden items | `eye` | regular | 16, 20, 24 |
| Menu: Protected system files | `shield_lock` | regular | 16, 20, 24 |
| Menu: Navigation pane | `panel_left` | regular | 16, 20, 24 |
| Menu: Language | `local_language` | regular | 16, 20, 24 |
| Menu: Pin to taskbar | `pin` | regular | 16, 20, 24 |
| Menu: Unpin from taskbar | `pin_off` | regular | 16, 20, 24 |
| Menu: Add to Start menu | `apps_add_in` | regular | 16, 20, 24 |
| Menu: Remove from Start menu | `apps_add_in_off` | regular | 16, 20, 24 |
| Menu: Keyboard shortcuts | `keyboard` | regular | 16, 20, 24 |
| Menu: About Grapple | `info` | regular | 16, 20, 24 |
| Menu: Third-party licenses | `certificate` | regular | 16, 20, 24 |

Upstream does not provide color variants of the arrow, folder and delete icons, so those use the
monochrome "regular" style (like the command bar of Windows 11 Explorer).

When adding an icon: copy the SVG files from the upstream `assets/<Icon Name>/SVG/` folder without
changes, list them in `resources/grapple.qrc` and in the table above, and add them to `src/icons.cpp`.
