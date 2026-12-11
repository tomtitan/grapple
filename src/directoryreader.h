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

// Drives for the virtual location "Dieser PC".
FileEntryList drives();

// Explorer-style type description ("Textdokument", "Dateiordner", ...). Cached per extension.
QString typeName(const QString &fileName, bool isDir);

// Display name of a drive root, e.g. "Lokaler Datenträger (C:)".
QString driveDisplayName(const QString &rootPath);

} // namespace DirectoryReader
