// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT
#pragma once

#include <QIcon>

// Application icons from the Fluent UI System Icons (Microsoft, MIT License),
// embedded as SVG resources under ":/icons/fluent" (see resources/icons/fluent/README.md).
// Monochrome icons follow the text color of the current palette (light/dark theme).
namespace Icons {

enum class Id {
    Back,
    Forward,
    Up,
    Refresh,
    NewFolder,
    Delete,
    ThisPC,
    QuickAccess,
    ViewList,
    ViewDetails,
    ViewIcons,
    // Menu entries
    NewWindow,
    Open,
    Properties,
    DeletePermanently,
    Rename,
    Close,
    Cut,
    Copy,
    Paste,
    SelectAll,
    SortBy,
    SortAscending,
    SortDescending,
    FoldersFirst,
    GroupBy,
    HiddenItems,
    SystemFiles,
    NavigationPane,
    Language,
    PinToTaskbar,
    UnpinFromTaskbar,
    AddToStartMenu,
    RemoveFromStartMenu,
    KeyboardShortcuts,
    About,
    AboutQt, // exception: Qt logo from the resources of Qt, not a Fluent icon
    Licenses,
};

QIcon icon(Id id);

} // namespace Icons
