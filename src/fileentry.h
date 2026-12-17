// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#pragma once

#include <QDateTime>
#include <QString>
#include <QVector>

// One entry of a folder listing (file, folder or – in "Dieser PC" – a drive).
struct FileEntry
{
    enum Attribute : quint32 {
        ReadOnly = 0x1,
        Hidden   = 0x2,
        System   = 0x4,
        Archive  = 0x20,
        Compressed = 0x800,
        Encrypted  = 0x4000,
        ReparsePoint = 0x400,
    };

    QString name;          // real file name incl. extension (used for renaming)
    QString displayName;   // what is shown; equals name except for drives
    QString path;          // internal normalized path
    QString suffix;        // lower case extension without dot
    QString typeName;      // e.g. "Textdokument", "Dateiordner"
    QDateTime modified;
    QDateTime created;
    qint64 size = -1;      // -1 for folders
    qint64 freeBytes = -1; // drives only
    quint32 attributes = 0;
    bool isDir = false;
    bool isDrive = false;
    bool isOffline = false; // drives only: remembered network drive that is not connected

    bool isHidden() const { return attributes & Hidden; }
    bool isSystem() const { return attributes & System; }
};

using FileEntryList = QVector<FileEntry>;
