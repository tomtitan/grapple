// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#pragma once

#include <QString>

#include <functional>

class QObject;

// Integration of Grapple into Windows (menu "Tools"): app identity, Start menu entry and
// taskbar pin. On other platforms nothing is supported.
namespace WindowsIntegration {

// Whether the functions below do anything (Windows only).
bool isSupported();

// Explicit AppUserModelID of Grapple. Windows matches taskbar buttons, the Start menu entry
// and taskbar pins by it, and TaskbarManager identifies the "current app" of an unpackaged
// program through it.
QString appUserModelId();

// Sets the AppUserModelID of the process. Must be called before the first window is created.
void applyAppUserModelId();

// Start menu entry: shortcut "Grapple.lnk" to this Grapple.exe in the Start menu programs
// folder of the user or of all users, carrying the AppUserModelID. Windows only lets an
// unpackaged program request a taskbar pin if it has such an entry.
bool isInStartMenu();
// Adds the entry for the user or for all users (needs administrator rights), or removes it
// wherever it is ('allUsers' is ignored then).
bool setInStartMenu(bool add, bool allUsers = false);

// Whether Grapple is pinned to the taskbar, i.e. "User Pinned\TaskBar" contains a shortcut
// to this Grapple.exe or with Grapple's AppUserModelID. Fast (reads a few small .lnk files).
bool isPinnedToTaskbar();

// Whether Windows lets Grapple ask the user to pin it now (TaskbarManager supports desktop
// apps and IsPinningAllowed is true: Start menu entry present, Grapple in the foreground, ...).
bool canRequestPinToTaskbar();

// Shows the Windows prompt that asks the user to pin Grapple (TaskbarManager::
// RequestPinCurrentAppAsync). Call from the GUI thread while Grapple is in the foreground,
// in response to a user action. 'done' is called later in the GUI thread with the result,
// unless 'receiver' was destroyed. Returns false if the prompt could not be requested.
bool requestPinToTaskbar(QObject *receiver, const std::function<void(bool pinned)> &done);

// Pins without asking, through the undocumented interface behind Explorer's "Pin to
// taskbar" verb. Current Windows versions ignore this outside of Explorer; kept as fallback
// for systems without TaskbarManager support. Returns true if Grapple is pinned afterwards.
bool pinToTaskbarDirectly();

// Removes the taskbar pin (undocumented interface; allowed for any process).
bool unpinFromTaskbar();

} // namespace WindowsIntegration
