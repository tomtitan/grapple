// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#pragma once

#include "fileentry.h"

#include <QString>

// Reads folder contents including the Windows attributes (hidden, system, ...),
// which QDir does not expose completely.
namespace DirectoryReader {

// Reads all entries of 'path'. Returns false and fills 'error' if the folder cannot be read.
bool read(const QString &path, FileEntryList &out, QString *error = nullptr, bool dirsOnly = false);

// Drives for the virtual location "Dieser PC", including remembered network drives
// that are currently disconnected (isOffline).
FileEntryList drives();

// Reconnects a remembered but disconnected network drive (e.g. "Z:/"), asking for
// credentials if needed. 'parentWindow' is the native handle of the owner window.
// Returns false if 'rootPath' is no such drive or the connection failed.
bool restoreNetworkDrive(const QString &rootPath, quintptr parentWindow);

// Explorer-style type description ("Textdokument", "Dateiordner", ...). Cached per extension.
QString typeName(const QString &fileName, bool isDir);

// Display name of a drive root, e.g. "Lokaler Datenträger (C:)".
QString driveDisplayName(const QString &rootPath);

} // namespace DirectoryReader
