// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#include "directoryreader.h"
#include "pathutil.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QStorageInfo>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#endif

namespace DirectoryReader {

namespace {

QString suffixOf(const QString &name)
{
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0 || dot == name.size() - 1)
        return QString();
    return name.mid(dot + 1).toLower();
}

#ifdef Q_OS_WIN
QDateTime fromFileTime(const FILETIME &ft)
{
    const qint64 ticks = (qint64(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    if (ticks == 0)
        return QDateTime();
    // FILETIME counts 100ns intervals since 1601-01-01.
    const qint64 msecs = (ticks - 116444736000000000LL) / 10000;
    return QDateTime::fromMSecsSinceEpoch(msecs);
}
#endif

} // namespace

QString typeName(const QString &fileName, bool isDir)
{
    static QHash<QString, QString> cache;
    const QString suffix = isDir ? QStringLiteral("<dir>") : suffixOf(fileName);
    const auto it = cache.constFind(suffix);
    if (it != cache.constEnd())
        return *it;

    QString result;
#ifdef Q_OS_WIN
    SHFILEINFOW sfi{};
    const QString probe = isDir ? QStringLiteral("folder")
                                : (suffix.isEmpty() ? QStringLiteral("file") : QStringLiteral("file.") + suffix);
    const DWORD attr = isDir ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
    if (SHGetFileInfoW(reinterpret_cast<LPCWSTR>(probe.utf16()), attr, &sfi, sizeof(sfi),
                       SHGFI_TYPENAME | SHGFI_USEFILEATTRIBUTES)) {
        result = QString::fromWCharArray(sfi.szTypeName);
    }
#endif
    if (result.isEmpty()) {
        if (isDir)
            result = QStringLiteral("Dateiordner");
        else if (suffix.isEmpty())
            result = QStringLiteral("Datei");
        else
            result = suffix.toUpper() + QStringLiteral("-Datei");
    }
    cache.insert(suffix, result);
    return result;
}

bool read(const QString &path, FileEntryList &out, QString *error, bool dirsOnly)
{
    out.clear();
    if (path.isEmpty()) {
        out = drives();
        return true;
    }

#ifdef Q_OS_WIN
    QString pattern = PathUtil::toNative(path);
    if (!pattern.endsWith(QLatin1Char('\\')))
        pattern += QLatin1Char('\\');
    pattern += QLatin1Char('*');

    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileExW(reinterpret_cast<LPCWSTR>(pattern.utf16()), FindExInfoBasic, &fd,
                                dirsOnly ? FindExSearchLimitToDirectories : FindExSearchNameMatch,
                                nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND)
            return true; // empty folder (e.g. empty drive root)
        if (error) {
            wchar_t *buf = nullptr;
            FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                           nullptr, err, 0, reinterpret_cast<LPWSTR>(&buf), 0, nullptr);
            *error = buf ? QString::fromWCharArray(buf).trimmed() : QStringLiteral("Fehler %1").arg(err);
            if (buf)
                LocalFree(buf);
        }
        return false;
    }
    do {
        const QString name = QString::fromWCharArray(fd.cFileName);
        if (name == QLatin1String(".") || name == QLatin1String(".."))
            continue;
        const bool isDir = fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
        if (dirsOnly && !isDir)
            continue;
        FileEntry e;
        e.name = name;
        e.displayName = name;
        e.path = PathUtil::join(path, name);
        e.isDir = isDir;
        e.suffix = isDir ? QString() : suffixOf(name);
        e.attributes = fd.dwFileAttributes;
        e.size = isDir ? -1 : ((qint64(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow);
        e.modified = fromFileTime(fd.ftLastWriteTime);
        e.created = fromFileTime(fd.ftCreationTime);
        if (!dirsOnly)
            e.typeName = typeName(name, isDir);
        out.push_back(std::move(e));
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return true;
#else
    QDir dir(path);
    if (!dir.exists() || !dir.isReadable()) {
        if (error)
            *error = QStringLiteral("Auf \"%1\" kann nicht zugegriffen werden.").arg(path);
        return false;
    }
    QDir::Filters filters = QDir::NoDotAndDotDot | QDir::Hidden | QDir::System | QDir::Dirs;
    if (!dirsOnly)
        filters |= QDir::Files;
    const QFileInfoList infos = dir.entryInfoList(filters, QDir::NoSort);
    out.reserve(infos.size());
    for (const QFileInfo &fi : infos) {
        FileEntry e;
        e.name = fi.fileName();
        e.displayName = e.name;
        e.path = PathUtil::join(path, e.name);
        e.isDir = fi.isDir();
        e.suffix = e.isDir ? QString() : suffixOf(e.name);
        if (fi.isHidden())
            e.attributes |= FileEntry::Hidden;
        if (!fi.isWritable())
            e.attributes |= FileEntry::ReadOnly;
        e.size = e.isDir ? -1 : fi.size();
        e.modified = fi.lastModified();
        e.created = fi.birthTime().isValid() ? fi.birthTime() : fi.metadataChangeTime();
        if (!dirsOnly)
            e.typeName = typeName(e.name, e.isDir);
        out.push_back(std::move(e));
    }
    return true;
#endif
}

QString driveDisplayName(const QString &rootPath)
{
#ifdef Q_OS_WIN
    static QHash<QString, QString> cache;
    const auto it = cache.constFind(rootPath);
    if (it != cache.constEnd())
        return *it;
    SHFILEINFOW sfi{};
    const QString native = PathUtil::toNative(rootPath);
    QString name;
    if (SHGetFileInfoW(reinterpret_cast<LPCWSTR>(native.utf16()), 0, &sfi, sizeof(sfi), SHGFI_DISPLAYNAME))
        name = QString::fromWCharArray(sfi.szDisplayName);
    if (name.isEmpty())
        name = native;
    cache.insert(rootPath, name);
    return name;
#else
    if (rootPath == QLatin1String("/"))
        return QStringLiteral("Dateisystem (/)");
    return rootPath;
#endif
}

FileEntryList drives()
{
    FileEntryList list;
    const QFileInfoList roots = QDir::drives();
    for (const QFileInfo &fi : roots) {
        FileEntry e;
        e.path = PathUtil::normalize(fi.absoluteFilePath());
        e.name = PathUtil::toNative(e.path);
        e.displayName = driveDisplayName(e.path);
        e.isDir = true;
        e.isDrive = true;
#ifdef Q_OS_WIN
        SHFILEINFOW sfi{};
        const QString native = PathUtil::toNative(e.path);
        if (SHGetFileInfoW(reinterpret_cast<LPCWSTR>(native.utf16()), 0, &sfi, sizeof(sfi), SHGFI_TYPENAME))
            e.typeName = QString::fromWCharArray(sfi.szTypeName);
        ULARGE_INTEGER freeBytes{}, totalBytes{};
        const UINT oldMode = SetErrorMode(SEM_FAILCRITICALERRORS);
        if (GetDiskFreeSpaceExW(reinterpret_cast<LPCWSTR>(native.utf16()), &freeBytes, &totalBytes, nullptr)) {
            e.size = qint64(totalBytes.QuadPart);
            e.freeBytes = qint64(freeBytes.QuadPart);
        }
        SetErrorMode(oldMode);
#else
        QStorageInfo si(e.path);
        if (si.isValid()) {
            e.size = si.bytesTotal();
            e.freeBytes = si.bytesAvailable();
        }
#endif
        if (e.typeName.isEmpty())
            e.typeName = QStringLiteral("Laufwerk");
        list.push_back(std::move(e));
    }
    return list;
}

} // namespace DirectoryReader
