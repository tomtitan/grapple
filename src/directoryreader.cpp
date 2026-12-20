// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#include "directoryreader.h"
#include "pathutil.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QCollator>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QStorageInfo>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#include <winnetwk.h>
#endif

#include <algorithm>

namespace DirectoryReader {

namespace {

// Shell display names by path, see driveDisplayName() and cachedDisplayName().
QMutex g_displayNameMutex;
QHash<QString, QString> g_displayNames;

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

struct RememberedDrive
{
    QString root;   // "Z:/"
    QString remote; // "\\server\share"
};

// Persistent network connections ("net use /persistent:yes", "Netzlaufwerk verbinden").
// They are stored in HKCU\Network and exist even when the share is not reachable;
// GetLogicalDrives()/QDir::drives() only report them once they are connected.
QVector<RememberedDrive> rememberedNetworkDrives()
{
    QVector<RememberedDrive> result;
    HANDLE hEnum = nullptr;
    if (WNetOpenEnumW(RESOURCE_REMEMBERED, RESOURCETYPE_DISK, 0, nullptr, &hEnum) != NO_ERROR)
        return result;
    QByteArray buffer(16 * 1024, Qt::Uninitialized);
    for (;;) {
        DWORD count = DWORD(-1);
        DWORD size = DWORD(buffer.size());
        const DWORD rc = WNetEnumResourceW(hEnum, &count, buffer.data(), &size);
        if (rc == ERROR_MORE_DATA && size > DWORD(buffer.size())) {
            buffer.resize(int(size));
            continue;
        }
        if (rc != NO_ERROR)
            break;
        const auto *res = reinterpret_cast<const NETRESOURCEW *>(buffer.constData());
        for (DWORD i = 0; i < count; ++i) {
            if (!res[i].lpLocalName || !res[i].lpLocalName[0])
                continue;
            const QString local = QString::fromWCharArray(res[i].lpLocalName); // "Z:"
            if (local.size() != 2 || local.at(1) != QLatin1Char(':'))
                continue;
            RememberedDrive d;
            d.root = local.toUpper() + QLatin1Char('/');
            d.remote = res[i].lpRemoteName ? QString::fromWCharArray(res[i].lpRemoteName) : QString();
            result.push_back(d);
        }
    }
    WNetCloseEnum(hEnum);
    return result;
}

// Explorer-style name of a disconnected network drive: "share (\\server) (Z:)".
QString offlineDriveDisplayName(const RememberedDrive &d)
{
    const QString letter = d.root.left(2);
    QString remote = d.remote;
    while (remote.endsWith(QLatin1Char('\\')))
        remote.chop(1);
    const int sep = remote.lastIndexOf(QLatin1Char('\\'));
    if (sep <= 1)
        return remote.isEmpty() ? letter : QStringLiteral("%1 (%2)").arg(remote, letter);
    return QStringLiteral("%1 (%2) (%3)").arg(remote.mid(sep + 1), remote.left(sep), letter);
}
#endif

} // namespace

QString typeName(const QString &fileName, bool isDir)
{
    // Called from worker threads (folder listings) and from the GUI thread (renaming).
    static QMutex mutex;
    static QHash<QString, QString> cache;
    const QString suffix = isDir ? QStringLiteral("<dir>") : suffixOf(fileName);
    {
        const QMutexLocker lock(&mutex);
        const auto it = cache.constFind(suffix);
        if (it != cache.constEnd())
            return *it;
    }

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
            result = QCoreApplication::translate("DirectoryReader", "File folder");
        else if (suffix.isEmpty())
            result = QCoreApplication::translate("DirectoryReader", "File");
        else
            result = QCoreApplication::translate("DirectoryReader", "%1 File").arg(suffix.toUpper());
    }
    const QMutexLocker lock(&mutex);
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
            *error = buf ? QString::fromWCharArray(buf).trimmed() : QCoreApplication::translate("DirectoryReader", "Error %1").arg(err);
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
            *error = QCoreApplication::translate("DirectoryReader", "\"%1\" is not accessible.").arg(path);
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
    {
        const QMutexLocker lock(&g_displayNameMutex);
        const auto it = g_displayNames.constFind(rootPath);
        if (it != g_displayNames.constEnd())
            return *it;
    }
    SHFILEINFOW sfi{};
    const QString native = PathUtil::toNative(rootPath);
    QString name;
    if (SHGetFileInfoW(reinterpret_cast<LPCWSTR>(native.utf16()), 0, &sfi, sizeof(sfi), SHGFI_DISPLAYNAME))
        name = QString::fromWCharArray(sfi.szDisplayName);
    if (name.isEmpty())
        name = native;
    const QMutexLocker lock(&g_displayNameMutex);
    g_displayNames.insert(rootPath, name);
    return name;
#else
    if (rootPath == QLatin1String("/"))
        return QCoreApplication::translate("DirectoryReader", "File system (/)");
    return rootPath;
#endif
}

QString cachedDisplayName(const QString &path)
{
    {
        const QMutexLocker lock(&g_displayNameMutex);
        const auto it = g_displayNames.constFind(path);
        if (it != g_displayNames.constEnd())
            return *it;
    }
    if (PathUtil::isRoot(path))
        return PathUtil::toNative(path);
    const QString name = PathUtil::fileName(path);
    return name.isEmpty() ? PathUtil::toNative(path) : name;
}

Listing load(const QString &path, quintptr parentWindow, bool restoreDrive)
{
    Listing result;
    if (!path.isEmpty() && !QFileInfo(path).isDir()) {
        // Remembered network drive that is not connected (yet): connect like Explorer does.
        const QString root = path.left(3); // "Z:/"
        if (restoreDrive && root.size() == 3 && root.at(1) == QLatin1Char(':') && PathUtil::isRoot(root))
            result.driveRestored = restoreNetworkDrive(root, parentWindow);
        if (!result.driveRestored || !QFileInfo(path).isDir()) {
            result.notFound = true;
            result.isFile = QFileInfo(path).isFile();
            return result;
        }
    }
    result.ok = read(path, result.entries, &result.error);
    return result;
}

QStringList subfolderNames(const QString &path, bool showHidden, bool showSystem, bool *ok)
{
    FileEntryList list;
    const bool readOk = read(path, list, nullptr, true);
    if (ok)
        *ok = readOk;
    QStringList names;
    names.reserve(list.size());
    for (const FileEntry &e : std::as_const(list)) {
        if (!e.isDir)
            continue;
        if (e.isHidden() && !showHidden)
            continue;
        if (e.isSystem() && !showSystem)
            continue;
        names << e.name;
    }
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(names.begin(), names.end(), [&](const QString &a, const QString &b) {
        return collator.compare(a, b) < 0;
    });
    return names;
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
            e.typeName = QCoreApplication::translate("DirectoryReader", "Drive");
        list.push_back(std::move(e));
    }

#ifdef Q_OS_WIN
    // Add remembered network drives that are not connected (e.g. before the VPN is up).
    bool added = false;
    for (const RememberedDrive &d : rememberedNetworkDrives()) {
        const bool known = std::any_of(list.cbegin(), list.cend(),
                                       [&](const FileEntry &x) { return PathUtil::equals(x.path, d.root); });
        if (known)
            continue;
        FileEntry e;
        e.path = d.root;
        e.name = PathUtil::toNative(e.path);
        e.displayName = offlineDriveDisplayName(d);
        e.typeName = QCoreApplication::translate("DirectoryReader", "Disconnected network drive");
        e.isDir = true;
        e.isDrive = true;
        e.isOffline = true;
        list.push_back(std::move(e));
        added = true;
    }
    if (added) {
        std::sort(list.begin(), list.end(), [](const FileEntry &a, const FileEntry &b) {
            return a.path.compare(b.path, Qt::CaseInsensitive) < 0;
        });
    }
#endif
    return list;
}

bool restoreNetworkDrive(const QString &rootPath, quintptr parentWindow)
{
#ifdef Q_OS_WIN
    if (!PathUtil::isRoot(rootPath))
        return false;
    const auto remembered = rememberedNetworkDrives();
    const bool isRemembered = std::any_of(remembered.cbegin(), remembered.cend(), [&](const RememberedDrive &d) {
        return PathUtil::equals(d.root, rootPath);
    });
    if (!isRemembered)
        return false;
    const QString device = PathUtil::toNative(rootPath).left(2); // "Z:"
    const DWORD rc = WNetRestoreSingleConnectionW(reinterpret_cast<HWND>(parentWindow),
                                                  reinterpret_cast<LPCWSTR>(device.utf16()), TRUE);
    return rc == NO_ERROR;
#else
    Q_UNUSED(rootPath)
    Q_UNUSED(parentWindow)
    return false;
#endif
}

} // namespace DirectoryReader
