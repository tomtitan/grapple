// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#pragma once

#include "fileentry.h"

#include <QString>
#include <QStringList>

// Reads folder contents including the Windows attributes (hidden, system, ...),
// which QDir does not expose completely.
namespace DirectoryReader {

// All functions that touch the file system or the shell are blocking and may take seconds on
// slow network drives. They are thread-safe; call them from a worker thread (see async.h).

// Reads all entries of 'path'. Returns false and fills 'error' if the folder cannot be read.
bool read(const QString &path, FileEntryList &out, QString *error = nullptr, bool dirsOnly = false);

// Result of load().
struct Listing
{
    FileEntryList entries;
    QString error;             // system message if the folder exists but cannot be read
    bool ok = false;
    bool notFound = false;     // the folder does not exist or its drive is not ready
    bool isFile = false;       // notFound: the path is a file
    bool driveRestored = false; // a disconnected network drive has been reconnected on the way
};

// Everything needed to show 'path' ("" = This PC): checks that the folder exists, reconnects
// a remembered network drive if necessary and allowed (see restoreNetworkDrive()) and reads
// the entries.
Listing load(const QString &path, quintptr parentWindow, bool restoreDrive = true);

// Names of the sub folders of 'path' in natural sort order. 'ok' tells whether the folder
// could be read.
QStringList subfolderNames(const QString &path, bool showHidden, bool showSystem, bool *ok = nullptr);

// Drives for the virtual location "This PC", including remembered network drives
// that are currently disconnected (isOffline).
FileEntryList drives();

// Reconnects a remembered but disconnected network drive (e.g. "Z:/"), asking for
// credentials if needed. 'parentWindow' is the native handle of the owner window.
// Returns false if 'rootPath' is no such drive or the connection failed.
bool restoreNetworkDrive(const QString &rootPath, quintptr parentWindow);

// Explorer-style type description ("Textdokument", "Dateiordner", ...). Cached per extension.
QString typeName(const QString &fileName, bool isDir);

// Display name of a drive root, e.g. "Lokaler Datenträger (C:)", or the localized name of a
// folder. Asks the shell (blocking); cached per path.
QString driveDisplayName(const QString &rootPath);

// Like driveDisplayName(), but never blocks: the cached name if the shell has been asked
// before (the drives are, once they have been listed), otherwise a name derived from the path.
QString cachedDisplayName(const QString &path);

} // namespace DirectoryReader
