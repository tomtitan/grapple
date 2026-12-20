// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#include "foldermodel.h"
#include "async.h"
#include "directoryreader.h"
#include "iconloader.h"
#include "pathutil.h"
#include "shellintegration.h"
#include "thumbnailprovider.h"

#include <QColor>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QLocale>
#include <QMimeData>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QUrl>

#include <algorithm>

namespace {

const QColor kGroupColor(0x1e, 0x39, 0x91);
const QColor kHiddenColor(0x80, 0x80, 0x80);

// Date and time like Explorer: short format of the Windows regional settings (independent of
// the user interface language). Locale and format are looked up once; changes to the regional
// settings take effect on the next start.
QString formatDate(const QDateTime &dt)
{
    if (!dt.isValid())
        return QString();
    static const QLocale locale = QLocale::system();
    static const QString format = locale.dateTimeFormat(QLocale::ShortFormat);
    return locale.toString(dt, format);
}

void dateGroup(const QDateTime &dt, int &key, QString &title)
{
    if (!dt.isValid()) {
        key = 9;
        title = FolderModel::tr("Unknown");
        return;
    }
    const QDate d = dt.date();
    const QDate today = QDate::currentDate();
    const QDate weekStart = today.addDays(-(today.dayOfWeek() - 1));
    const QDate monthStart(today.year(), today.month(), 1);
    const QDate yearStart(today.year(), 1, 1);
    if (d >= today) {
        key = 1; title = FolderModel::tr("Today");
    } else if (d == today.addDays(-1)) {
        key = 2; title = FolderModel::tr("Yesterday");
    } else if (d >= weekStart) {
        key = 3; title = FolderModel::tr("Earlier this week");
    } else if (d >= weekStart.addDays(-7)) {
        key = 4; title = FolderModel::tr("Last week");
    } else if (d >= monthStart) {
        key = 5; title = FolderModel::tr("Earlier this month");
    } else if (d >= monthStart.addMonths(-1)) {
        key = 6; title = FolderModel::tr("Last month");
    } else if (d >= yearStart) {
        key = 7; title = FolderModel::tr("Earlier this year");
    } else {
        key = 8; title = FolderModel::tr("A long time ago");
    }
}

QString driveRootOf(const QString &path)
{
#ifdef Q_OS_WIN
    if (path.size() >= 2 && path.at(1) == QLatin1Char(':'))
        return path.left(2).toUpper();
    if (path.startsWith(QLatin1String("//"))) {
        // UNC: //server/share
        const int s1 = path.indexOf(QLatin1Char('/'), 2);
        const int s2 = s1 < 0 ? -1 : path.indexOf(QLatin1Char('/'), s1 + 1);
        return (s2 < 0 ? path : path.left(s2)).toLower();
    }
    return path;
#else
    return QStorageInfo(path).rootPath();
#endif
}

} // namespace

FolderModel::FolderModel(ThumbnailProvider *thumbnails, QObject *parent)
    : QAbstractItemModel(parent)
    , m_thumbnails(thumbnails)
{
    m_collator.setNumericMode(true);
    m_collator.setCaseSensitivity(Qt::CaseInsensitive);
    connect(m_thumbnails, &ThumbnailProvider::thumbnailReady, this, &FolderModel::onThumbnailReady);

    m_icons = new IconCache(this);
    connect(m_icons, &IconCache::iconsChanged, this, &FolderModel::emitDecorationChanged);
    m_folderIcon = m_iconProvider.icon(QFileIconProvider::Folder);
    m_fileIcon = m_iconProvider.icon(QFileIconProvider::File);
    m_driveIcon = m_iconProvider.icon(QFileIconProvider::Drive);
}

QString FolderModel::lookupKey(const QString &path)
{
#ifdef Q_OS_WIN
    return path.toLower();
#else
    return path;
#endif
}

QString FolderModel::columnTitle(int column)
{
    switch (column) {
    case NameColumn: return tr("Name");
    case ModifiedColumn: return tr("Date modified");
    case TypeColumn: return tr("Type");
    case SizeColumn: return tr("Size");
    case CreatedColumn: return tr("Date created");
    case AttributesColumn: return tr("Attributes");
    default: return QString();
    }
}

QString FolderModel::formatSize(qint64 bytes)
{
    if (bytes < 0)
        return QString();
    // Explorer shows file sizes in whole KB, rounded up.
    const qint64 kb = (bytes + 1023) / 1024;
    return tr("%1 KB").arg(QLocale().toString(kb));
}

void FolderModel::setDirectory(const QString &path)
{
    m_thumbnails->cancelPending();
    m_icons->cancelPending();
    discardPendingReload();
    beginResetModel();
    // Keep what is shown now until the new folder has been read, see restorePrevious().
    m_hasStash = m_state == State::Ready;
    m_stashDirectory = m_directory;
    m_stash = std::move(m_all);
    m_directory = path;
    m_all.clear();
    rebuild();
    endResetModel();
    m_loadNotFound = false;
    m_loadIsFile = false;
    m_loadError.clear();
    m_state = State::Loading;
    Q_EMIT structureChanged();
    Q_EMIT stateChanged();
    startLoading(false);
}

void FolderModel::reload()
{
    switch (m_state) {
    case State::Idle:
    case State::Loading: // the read in progress delivers the current content anyway
        break;
    case State::Failed:
        setDirectory(m_directory); // try again
        break;
    case State::Ready:
        startLoading(true);
        break;
    }
}

void FolderModel::startLoading(bool isReload)
{
    const quint64 request = ++m_request;
    const QString path = m_directory;
    // A refresh in the background never asks for the credentials of a network drive.
    const bool restoreDrive = !isReload;
    const quintptr window = (restoreDrive && m_owner) ? quintptr(m_owner->window()->winId()) : 0;

    Async::run(this, [path, window, restoreDrive]() { return DirectoryReader::load(path, window, restoreDrive); },
               [this, request, path, isReload](DirectoryReader::Listing &r) {
        if (request != m_request)
            return; // another folder or a newer read has been requested meanwhile
        if (isReload) {
            if (!r.ok) {
                Q_EMIT reloadFailed();
                return;
            }
            m_pendingReload = std::move(r.entries);
            m_hasPendingReload = true;
            Q_EMIT reloadReady();
            return;
        }
        m_loadNotFound = r.notFound;
        m_loadIsFile = r.isFile;
        m_loadError = r.error;
        m_state = r.ok ? State::Ready : State::Failed;
        if (r.ok) {
            m_hasStash = false;
            m_stash.clear();
            beginResetModel();
            m_all = std::move(r.entries);
            rebuild();
            endResetModel();
            Q_EMIT structureChanged();
        }
        Q_EMIT stateChanged();
        Q_EMIT loadFinished(path, r.ok, r.driveRestored);
    });
}

bool FolderModel::restorePrevious()
{
    if (!m_hasStash)
        return false;
    ++m_request; // drop the result of a read in progress
    m_thumbnails->cancelPending();
    m_icons->cancelPending();
    discardPendingReload();
    beginResetModel();
    m_directory = m_stashDirectory;
    m_all = std::move(m_stash);
    m_stash.clear();
    m_hasStash = false;
    rebuild();
    endResetModel();
    m_loadNotFound = false;
    m_loadIsFile = false;
    m_loadError.clear();
    m_state = State::Ready;
    Q_EMIT structureChanged();
    Q_EMIT stateChanged();
    return true;
}

bool FolderModel::applyPendingReload()
{
    if (!m_hasPendingReload)
        return false;
    beginResetModel();
    m_all = std::move(m_pendingReload);
    m_pendingReload.clear();
    m_hasPendingReload = false;
    rebuild();
    endResetModel();
    Q_EMIT structureChanged();
    return true;
}

void FolderModel::discardPendingReload()
{
    m_pendingReload.clear();
    m_hasPendingReload = false;
}

void FolderModel::setShowHidden(bool on)
{
    if (m_showHidden == on)
        return;
    m_showHidden = on;
    resetStructure();
}

void FolderModel::setShowSystem(bool on)
{
    if (m_showSystem == on)
        return;
    m_showSystem = on;
    resetStructure();
}

void FolderModel::setFoldersFirst(bool on)
{
    if (m_foldersFirst == on)
        return;
    m_foldersFirst = on;
    sort(m_sortColumn, m_sortOrder);
}

void FolderModel::setGroupColumn(int column)
{
    if (column <= NameColumn || column >= ColumnCount)
        column = -1;
    if (m_groupColumn == column)
        return;
    m_groupColumn = column;
    resetStructure();
}

void FolderModel::setGroupingEnabled(bool on)
{
    if (m_groupingEnabled == on)
        return;
    m_groupingEnabled = on;
    resetStructure();
}

void FolderModel::setThumbnailSize(int size)
{
    if (m_thumbnailSize == size)
        return;
    m_thumbnailSize = size;
    emitDecorationChanged();
}

void FolderModel::setIconSize(int size)
{
    if (m_iconSize == size)
        return;
    m_iconSize = size;
    emitDecorationChanged();
}

void FolderModel::emitDecorationChanged()
{
    if (rowCount() > 0) {
        // Only decorations change.
        if (isGrouped()) {
            for (int g = 0; g < m_groups.size(); ++g) {
                const QModelIndex parent = index(g, 0);
                if (rowCount(parent) > 0)
                    Q_EMIT dataChanged(index(0, 0, parent), index(rowCount(parent) - 1, 0, parent), {Qt::DecorationRole});
            }
        } else {
            Q_EMIT dataChanged(index(0, 0), index(rowCount() - 1, 0), {Qt::DecorationRole});
        }
    }
}

void FolderModel::resetStructure()
{
    beginResetModel();
    rebuild();
    endResetModel();
    Q_EMIT structureChanged();
}

QString FolderModel::attributeString(const FileEntry &e) const
{
    QString s;
    if (e.attributes & FileEntry::ReadOnly) s += QLatin1Char('R');
    if (e.attributes & FileEntry::Hidden) s += QLatin1Char('H');
    if (e.attributes & FileEntry::System) s += QLatin1Char('S');
    if (e.attributes & FileEntry::Archive) s += QLatin1Char('A');
    if (e.attributes & FileEntry::Compressed) s += QLatin1Char('C');
    if (e.attributes & FileEntry::Encrypted) s += QLatin1Char('E');
    if (e.attributes & FileEntry::ReparsePoint) s += QLatin1Char('L');
    return s;
}

bool FolderModel::lessThan(const FileEntry &a, const FileEntry &b) const
{
    if (m_foldersFirst && a.isDir != b.isDir)
        return a.isDir; // folders first independent of the sort order

    int c = 0;
    switch (m_sortColumn) {
    case ModifiedColumn:
        c = a.modified < b.modified ? -1 : (b.modified < a.modified ? 1 : 0);
        break;
    case CreatedColumn:
        c = a.created < b.created ? -1 : (b.created < a.created ? 1 : 0);
        break;
    case TypeColumn:
        c = m_collator.compare(a.typeName, b.typeName);
        break;
    case SizeColumn:
        c = a.size < b.size ? -1 : (a.size > b.size ? 1 : 0);
        break;
    case AttributesColumn:
        c = QString::compare(attributeString(a), attributeString(b));
        break;
    default:
        break;
    }
    if (c == 0) {
        // Drives are ordered by their letter, like in Explorer and in the navigation tree
        // (their display names start with the volume label).
        c = (a.isDrive && b.isDrive) ? m_collator.compare(a.path, b.path)
                                     : m_collator.compare(a.displayName, b.displayName);
    }
    return m_sortOrder == Qt::AscendingOrder ? c < 0 : c > 0;
}

void FolderModel::groupOf(const FileEntry &e, int &key, QString &secondary, QString &title) const
{
    key = 0;
    secondary.clear();
    switch (m_groupColumn) {
    case ModifiedColumn:
        dateGroup(e.modified, key, title);
        break;
    case CreatedColumn:
        dateGroup(e.created, key, title);
        break;
    case TypeColumn:
        title = e.typeName.isEmpty() ? tr("Unknown") : e.typeName;
        secondary = title;
        break;
    case SizeColumn: {
        const qint64 s = e.size;
        if (e.isDir && !e.isDrive) {
            key = 0; title = tr("Folder");
        } else if (s < 0) {
            key = 9; title = tr("Unspecified");
        } else if (s == 0) {
            key = 1; title = tr("Empty (0 KB)");
        } else if (s <= 16 * 1024LL) {
            key = 2; title = tr("Tiny (0 - 16 KB)");
        } else if (s <= 1024LL * 1024) {
            key = 3; title = tr("Small (16 KB - 1 MB)");
        } else if (s <= 128LL * 1024 * 1024) {
            key = 4; title = tr("Medium (1 - 128 MB)");
        } else if (s <= 1024LL * 1024 * 1024) {
            key = 5; title = tr("Large (128 MB - 1 GB)");
        } else if (s <= 4LL * 1024 * 1024 * 1024) {
            key = 6; title = tr("Huge (1 - 4 GB)");
        } else {
            key = 7; title = tr("Gigantic (> 4 GB)");
        }
        break;
    }
    case AttributesColumn: {
        const QString a = attributeString(e);
        title = a.isEmpty() ? tr("(No attributes)") : a;
        key = a.isEmpty() ? 0 : 1;
        secondary = a;
        break;
    }
    default:
        title = QString();
        break;
    }
}

void FolderModel::rebuild()
{
    m_visible.clear();
    m_groups.clear();
    m_lookup.clear();

    m_visible.reserve(m_all.size());
    for (int i = 0; i < m_all.size(); ++i) {
        const FileEntry &e = m_all.at(i);
        if (e.isHidden() && !m_showHidden)
            continue;
        if (e.isSystem() && !m_showSystem)
            continue;
        m_visible.push_back(i);
    }
    std::stable_sort(m_visible.begin(), m_visible.end(), [this](int a, int b) {
        return lessThan(m_all.at(a), m_all.at(b));
    });

    if (!isGrouped()) {
        for (int row = 0; row < m_visible.size(); ++row)
            m_lookup.insert(lookupKey(m_all.at(m_visible.at(row)).path), qMakePair(-1, row));
        return;
    }

    QHash<QString, int> groupIndex;
    for (int idx : std::as_const(m_visible)) {
        int key = 0;
        QString secondary, title;
        groupOf(m_all.at(idx), key, secondary, title);
        const QString id = QString::number(key) + QLatin1Char('|') + title;
        auto it = groupIndex.find(id);
        if (it == groupIndex.end()) {
            Group g;
            g.title = title;
            g.key = key;
            g.secondaryKey = secondary;
            m_groups.push_back(g);
            it = groupIndex.insert(id, m_groups.size() - 1);
        }
        m_groups[*it].rows.push_back(idx);
    }
    const bool reverse = (m_sortColumn == m_groupColumn && m_sortOrder == Qt::DescendingOrder);
    std::stable_sort(m_groups.begin(), m_groups.end(), [this, reverse](const Group &a, const Group &b) {
        int c = a.key < b.key ? -1 : (a.key > b.key ? 1 : 0);
        if (c == 0)
            c = m_collator.compare(a.secondaryKey, b.secondaryKey);
        return reverse ? c > 0 : c < 0;
    });
    for (int g = 0; g < m_groups.size(); ++g) {
        const Group &grp = m_groups.at(g);
        for (int row = 0; row < grp.rows.size(); ++row)
            m_lookup.insert(lookupKey(m_all.at(grp.rows.at(row)).path), qMakePair(g, row));
    }
}

void FolderModel::sort(int column, Qt::SortOrder order)
{
    if (column < 0 || column >= ColumnCount)
        return;
    m_sortColumn = column;
    m_sortOrder = order;

    Q_EMIT layoutAboutToBeChanged();
    // Remember which entry/group every persistent index points to, so selection survives sorting.
    const QModelIndexList oldList = persistentIndexList();
    QVector<QPair<QString, int>> keys; // path or "\x01group title", column
    keys.reserve(oldList.size());
    for (const QModelIndex &idx : oldList) {
        if (const FileEntry *e = entry(idx))
            keys.push_back({e->path, idx.column()});
        else if (idx.isValid() && isGrouped() && idx.internalId() == 0 && idx.row() < m_groups.size())
            keys.push_back({QStringLiteral("\x01") + m_groups.at(idx.row()).title, idx.column()});
        else
            keys.push_back({QString(), 0});
    }
    rebuild();
    QModelIndexList newList;
    newList.reserve(oldList.size());
    for (const auto &k : std::as_const(keys)) {
        QModelIndex ni;
        if (k.first.startsWith(QLatin1Char('\x01'))) {
            const QString title = k.first.mid(1);
            for (int g = 0; g < m_groups.size(); ++g) {
                if (m_groups.at(g).title == title) {
                    ni = index(g, k.second);
                    break;
                }
            }
        } else if (!k.first.isEmpty()) {
            const QModelIndex base = indexForPath(k.first);
            if (base.isValid())
                ni = base.siblingAtColumn(k.second);
        }
        newList.push_back(ni);
    }
    changePersistentIndexList(oldList, newList);
    Q_EMIT layoutChanged();
    Q_EMIT structureChanged();
}

const FileEntry *FolderModel::entry(const QModelIndex &index) const
{
    if (!index.isValid() || index.model() != this)
        return nullptr;
    const quintptr id = index.internalId();
    if (id == 0) {
        if (isGrouped())
            return nullptr; // group row
        if (index.row() < 0 || index.row() >= m_visible.size())
            return nullptr;
        return &m_all.at(m_visible.at(index.row()));
    }
    const int g = int(id) - 1;
    if (g < 0 || g >= m_groups.size() || index.row() >= m_groups.at(g).rows.size())
        return nullptr;
    return &m_all.at(m_groups.at(g).rows.at(index.row()));
}

QModelIndex FolderModel::indexForPath(const QString &path) const
{
    const auto it = m_lookup.constFind(lookupKey(path));
    if (it == m_lookup.constEnd())
        return QModelIndex();
    if (it->first < 0)
        return index(it->second, 0);
    return index(it->second, 0, index(it->first, 0));
}

QIcon FolderModel::iconFor(const FileEntry &e) const
{
    static const QSet<QString> perFile = {
        QStringLiteral("exe"), QStringLiteral("lnk"), QStringLiteral("ico"), QStringLiteral("url"),
        QStringLiteral("cur"), QStringLiteral("ani"), QStringLiteral("msc"), QStringLiteral("scr"),
        QStringLiteral("cpl"), QStringLiteral("appref-ms"), QStringLiteral("website")};

    // Icons that depend on the item itself are fetched from the shell in a worker thread
    // (see IconCache); until they arrive a generic icon is shown.
    if (e.isDrive) {
        if (e.isOffline)
            return ShellIntegration::disconnectedDriveIcon(); // never probe it: that may block
        return m_icons->icon(QStringLiteral("drive:") + e.path, e.path, m_iconSize, m_driveIcon);
    }
    if (e.isDir) {
        // Folders customized via desktop.ini carry the read-only or system attribute.
        if (e.attributes & (FileEntry::ReadOnly | FileEntry::System))
            return m_icons->icon(QStringLiteral("dir:") + e.path, e.path, m_iconSize, m_folderIcon);
        return m_folderIcon;
    }
    const QString key = perFile.contains(e.suffix) ? QStringLiteral("file:") + e.path : QStringLiteral(".") + e.suffix;
    return m_icons->icon(key, e.path, m_iconSize, m_fileIcon);
}

void FolderModel::onThumbnailReady(const QString &path)
{
    const QModelIndex idx = indexForPath(path);
    if (idx.isValid())
        Q_EMIT dataChanged(idx, idx, {Qt::DecorationRole});
}

QModelIndex FolderModel::index(int row, int column, const QModelIndex &parent) const
{
    if (row < 0 || column < 0 || column >= ColumnCount)
        return QModelIndex();
    if (!parent.isValid()) {
        const int count = isGrouped() ? m_groups.size() : m_visible.size();
        if (row >= count)
            return QModelIndex();
        return createIndex(row, column, quintptr(0));
    }
    if (!isGrouped() || parent.internalId() != 0 || parent.row() >= m_groups.size())
        return QModelIndex();
    if (row >= m_groups.at(parent.row()).rows.size())
        return QModelIndex();
    return createIndex(row, column, quintptr(parent.row() + 1));
}

QModelIndex FolderModel::parent(const QModelIndex &child) const
{
    if (!child.isValid() || child.internalId() == 0)
        return QModelIndex();
    return createIndex(int(child.internalId()) - 1, 0, quintptr(0));
}

int FolderModel::rowCount(const QModelIndex &parent) const
{
    if (!parent.isValid())
        return isGrouped() ? m_groups.size() : m_visible.size();
    if (isGrouped() && parent.internalId() == 0 && parent.column() == 0 && parent.row() < m_groups.size())
        return m_groups.at(parent.row()).rows.size();
    return 0;
}

int FolderModel::columnCount(const QModelIndex &) const
{
    return ColumnCount;
}

QVariant FolderModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid())
        return QVariant();

    if (isGrouped() && index.internalId() == 0) {
        if (index.row() >= m_groups.size())
            return QVariant();
        const Group &g = m_groups.at(index.row());
        switch (role) {
        case Qt::DisplayRole:
            if (index.column() == NameColumn)
                return QStringLiteral("%1 (%2)").arg(g.title).arg(g.rows.size());
            return QVariant();
        case Qt::FontRole: {
            QFont f;
            f.setPointSizeF(f.pointSizeF() * 1.1);
            return f;
        }
        case Qt::ForegroundRole:
            return kGroupColor;
        case IsGroupRole:
            return true;
        default:
            return QVariant();
        }
    }

    const FileEntry *e = entry(index);
    if (!e)
        return QVariant();

    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case NameColumn: return e->displayName;
        case ModifiedColumn: return formatDate(e->modified);
        case TypeColumn: return e->typeName;
        case SizeColumn:
            if (e->isDrive) {
                if (e->size < 0)
                    return QString();
                return tr("%1 free of %2")
                    .arg(QLocale().formattedDataSize(e->freeBytes, 1, QLocale::DataSizeTraditionalFormat),
                         QLocale().formattedDataSize(e->size, 1, QLocale::DataSizeTraditionalFormat));
            }
            return e->isDir ? QString() : formatSize(e->size);
        case CreatedColumn: return formatDate(e->created);
        case AttributesColumn: return attributeString(*e);
        default: return QVariant();
        }
    case Qt::EditRole:
        if (index.column() == NameColumn)
            return e->name;
        return QVariant();
    case Qt::DecorationRole:
        if (index.column() != NameColumn)
            return QVariant();
        if (m_thumbnailSize > 0 && !e->isDir && ThumbnailProvider::isImageSuffix(e->suffix)) {
            const QPixmap pm = m_thumbnails->thumbnail(e->path, e->modified, m_thumbnailSize);
            if (!pm.isNull())
                return QIcon(pm);
        }
        return iconFor(*e);
    case Qt::TextAlignmentRole:
        if (index.column() == SizeColumn)
            return QVariant(Qt::AlignRight | Qt::AlignVCenter);
        return QVariant();
    case Qt::ForegroundRole:
        if (e->isHidden())
            return kHiddenColor;
        return QVariant();
    case Qt::ToolTipRole: {
        if (index.column() != NameColumn)
            return QVariant();
        QString tip = tr("Type: %1").arg(e->typeName);
        if (e->isDrive && e->size >= 0)
            tip += QLatin1Char('\n') + tr("Free space: %1\nTotal size: %2")
                       .arg(QLocale().formattedDataSize(e->freeBytes, 1, QLocale::DataSizeTraditionalFormat),
                            QLocale().formattedDataSize(e->size, 1, QLocale::DataSizeTraditionalFormat));
        else if (!e->isDir)
            tip += QLatin1Char('\n') + tr("Size: %1").arg(QLocale().formattedDataSize(e->size, 1, QLocale::DataSizeTraditionalFormat));
        if (e->modified.isValid())
            tip += QLatin1Char('\n') + tr("Date modified: %1").arg(formatDate(e->modified));
        return tip;
    }
    case PathRole:
        return e->path;
    case IsDirRole:
        return e->isDir;
    case IsGroupRole:
        return false;
    default:
        return QVariant();
    }
}

QVariant FolderModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal)
        return QVariant();
    if (role == Qt::DisplayRole)
        return columnTitle(section);
    if (role == Qt::TextAlignmentRole && section == SizeColumn)
        return QVariant(Qt::AlignRight | Qt::AlignVCenter);
    return QVariant();
}

Qt::ItemFlags FolderModel::flags(const QModelIndex &index) const
{
    if (!index.isValid())
        return (m_directory.isEmpty() || m_state == State::Failed) ? Qt::NoItemFlags : Qt::ItemIsDropEnabled;
    if (isGrouped() && index.internalId() == 0)
        return Qt::ItemIsEnabled;
    const FileEntry *e = entry(index);
    if (!e)
        return Qt::NoItemFlags;
    Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled;
    if (e->isDir)
        f |= Qt::ItemIsDropEnabled;
    if (index.column() == NameColumn && !e->isDrive)
        f |= Qt::ItemIsEditable;
    return f;
}

bool FolderModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (role != Qt::EditRole || index.column() != NameColumn)
        return false;
    const FileEntry *e = entry(index);
    if (!e || e->isDrive)
        return false;

    const QString newName = value.toString().trimmed();
    if (newName.isEmpty() || newName == e->name)
        return false;
    // Separators would move the item elsewhere (path traversal); control characters are
    // invalid in Windows file names.
    static const QRegularExpression invalid(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1f]"));
    if (newName == QLatin1String(".") || newName == QLatin1String("..") || newName.contains(invalid)) {
        Q_EMIT errorOccurred(tr("A file name can't contain any of the following characters:\n\\ / : * ? \" < > |"));
        return false;
    }
    const QString oldName = e->name;
    const QString oldPath = e->path;
    const QString newPath = PathUtil::join(m_directory, newName);

    // Renaming on a slow network drive may take long: show the new name at once and do the
    // work in a worker thread. If it fails, the old name comes back and the reason is reported.
    // The folder watcher triggers a full reload afterwards.
    setEntryName(oldPath, newPath, newName);
    enum RenameResult { Renamed, Exists, Failed };
    Async::run(this, [oldPath, newPath]() {
        if (!PathUtil::equals(oldPath, newPath) && QFileInfo::exists(newPath))
            return Exists;
        return QDir().rename(oldPath, newPath) ? Renamed : Failed;
    }, [this, oldPath, newPath, oldName, newName](RenameResult result) {
        if (result == Renamed) {
            Q_EMIT renamed(oldPath, newPath);
            return;
        }
        setEntryName(newPath, oldPath, oldName);
        if (result == Exists) {
            Q_EMIT errorOccurred(tr("There is already an item named \"%1\" in this folder.").arg(newName));
        } else {
            Q_EMIT errorOccurred(tr("\"%1\" could not be renamed.\nThe item may be in use, or you may not have "
                                    "permission.").arg(oldName));
        }
    });
    return true;
}

// Gives the entry 'path' another name in place (no re-sorting). Does nothing if the entry
// is not part of the model (any more).
void FolderModel::setEntryName(const QString &path, const QString &newPath, const QString &newName)
{
    const auto it = m_lookup.constFind(lookupKey(path));
    if (it == m_lookup.constEnd())
        return;
    const auto pos = *it;
    const int allIndex = pos.first < 0 ? m_visible.at(pos.second) : m_groups.at(pos.first).rows.at(pos.second);
    FileEntry &entry = m_all[allIndex];
    entry.name = newName;
    entry.displayName = newName;
    entry.path = newPath;
    if (!entry.isDir) {
        const int dot = newName.lastIndexOf(QLatin1Char('.'));
        entry.suffix = (dot > 0 && dot < newName.size() - 1) ? newName.mid(dot + 1).toLower() : QString();
        entry.typeName = DirectoryReader::typeName(newName, false);
    }
    m_lookup.remove(lookupKey(path));
    m_lookup.insert(lookupKey(newPath), pos);
    const QModelIndex index = indexForPath(newPath);
    Q_EMIT dataChanged(index, index.siblingAtColumn(ColumnCount - 1));
}

QStringList FolderModel::mimeTypes() const
{
    return {QStringLiteral("text/uri-list")};
}

QMimeData *FolderModel::mimeData(const QModelIndexList &indexes) const
{
    QList<QUrl> urls;
    QSet<QString> seen;
    for (const QModelIndex &idx : indexes) {
        const FileEntry *e = entry(idx);
        if (!e || seen.contains(e->path))
            continue;
        seen.insert(e->path);
        urls << QUrl::fromLocalFile(e->path);
    }
    if (urls.isEmpty())
        return nullptr;
    auto *mime = new QMimeData;
    mime->setUrls(urls);
    return mime;
}

QString FolderModel::dropTarget(const QModelIndex &parent) const
{
    if (parent.isValid()) {
        const FileEntry *e = entry(parent);
        if (e && e->isDir)
            return e->path;
    }
    return m_directory;
}

bool FolderModel::canDropMimeData(const QMimeData *data, Qt::DropAction, int, int, const QModelIndex &parent) const
{
    return data && data->hasUrls() && !dropTarget(parent).isEmpty();
}

bool FolderModel::dropMimeData(const QMimeData *data, Qt::DropAction, int, int, const QModelIndex &parent)
{
    const QString target = dropTarget(parent);
    if (target.isEmpty())
        return false;
    dropUrls(m_owner, data, target);
    // Always report "not handled" so that the view never removes the source rows itself;
    // the folder watcher reloads the contents.
    return false;
}

bool FolderModel::dropUrls(QWidget *owner, const QMimeData *data, const QString &targetFolder)
{
    if (!data || !data->hasUrls() || targetFolder.isEmpty())
        return false;
    QStringList paths;
    for (const QUrl &url : data->urls()) {
        if (!url.isLocalFile())
            continue;
        const QString p = PathUtil::normalize(url.toLocalFile());
        if (PathUtil::isInside(targetFolder, p))
            return false; // a folder cannot be dropped into itself
        paths << p;
    }
    if (paths.isEmpty())
        return false;

    const Qt::KeyboardModifiers mods = QGuiApplication::queryKeyboardModifiers();
    bool move;
    if (mods & Qt::ControlModifier)
        move = false;
    else if (mods & Qt::ShiftModifier)
        move = true;
    else
        move = driveRootOf(paths.first()) == driveRootOf(targetFolder);

    if (move) {
        bool allInTarget = true;
        for (const QString &p : std::as_const(paths))
            allInTarget &= PathUtil::equals(PathUtil::parentOf(p), targetFolder);
        if (allInTarget)
            return false;
    }
    return ShellIntegration::copyItems(owner, paths, targetFolder, move);
}

Qt::DropActions FolderModel::supportedDropActions() const
{
    return Qt::CopyAction | Qt::MoveAction | Qt::LinkAction;
}

Qt::DropActions FolderModel::supportedDragActions() const
{
    return Qt::CopyAction | Qt::MoveAction | Qt::LinkAction;
}
