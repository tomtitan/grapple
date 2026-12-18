// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#include "navigationmodel.h"
#include "directoryreader.h"
#include "foldermodel.h"
#include "pathutil.h"

#include <QFileInfo>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QtMath>

#include <algorithm>

int NavigationModel::Node::row() const
{
    if (!parent)
        return 0;
    for (size_t i = 0; i < parent->children.size(); ++i) {
        if (parent->children[i].get() == this)
            return int(i);
    }
    return 0;
}

NavigationModel::NavigationModel(QObject *parent)
    : QAbstractItemModel(parent)
{
    m_collator.setNumericMode(true);
    m_collator.setCaseSensitivity(Qt::CaseInsensitive);
    m_folderIcon = m_iconProvider.icon(QFileIconProvider::Folder);
    buildRoots();
}

NavigationModel::~NavigationModel() = default;

QIcon NavigationModel::starIcon()
{
    QIcon icon;
    for (int size : {16, 20, 24, 32, 48}) {
        QPixmap pm(size, size);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath path;
        const QPointF c(size / 2.0, size / 2.0 + size * 0.04);
        const double rOuter = size * 0.47;
        const double rInner = rOuter * 0.45;
        for (int i = 0; i < 10; ++i) {
            const double r = (i % 2 == 0) ? rOuter : rInner;
            const double a = qDegreesToRadians(-90.0 + i * 36.0);
            const QPointF pt(c.x() + r * qCos(a), c.y() + r * qSin(a));
            if (i == 0)
                path.moveTo(pt);
            else
                path.lineTo(pt);
        }
        path.closeSubpath();
        p.setPen(QPen(QColor(0x2a, 0x6f, 0xd6), qMax(1.0, size / 16.0)));
        p.setBrush(QColor(0x4a, 0x90, 0xe8));
        p.drawPath(path);
        p.end();
        icon.addPixmap(pm);
    }
    return icon;
}

std::unique_ptr<NavigationModel::Node> NavigationModel::makeFolderNode(Node *parent, const QString &path,
                                                                       const QString &name) const
{
    auto n = std::make_unique<Node>();
    n->kind = Folder;
    n->path = path;
    n->label = name;
    n->parent = parent;
    n->icon = m_folderIcon;
    return n;
}

void NavigationModel::buildFavorites()
{
    m_favorites->children.clear();
    for (const QString &p : std::as_const(m_favoritePaths)) {
        auto n = std::make_unique<Node>();
        n->kind = Favorite;
        n->path = p;
#ifdef Q_OS_WIN
        n->label = DirectoryReader::driveDisplayName(p); // localized name, e.g. "Dokumente"
#else
        n->label = PathUtil::fileName(p);
#endif
        if (n->label.isEmpty())
            n->label = PathUtil::toNative(p);
        n->icon = m_iconProvider.icon(QFileInfo(p));
        if (n->icon.isNull())
            n->icon = m_folderIcon;
        n->parent = m_favorites;
        m_favorites->children.push_back(std::move(n));
    }
    m_favorites->loaded = true;
}

void NavigationModel::buildDrives()
{
    m_computer->children.clear();
    const FileEntryList drives = DirectoryReader::drives();
    for (const FileEntry &d : drives) {
        auto n = std::make_unique<Node>();
        n->kind = Drive;
        n->path = d.path;
        n->label = d.displayName;
        // Do not probe a disconnected network drive: it may block until a timeout.
        n->icon = d.isOffline ? m_iconProvider.icon(QFileIconProvider::Network)
                              : m_iconProvider.icon(QFileInfo(d.path));
        if (n->icon.isNull())
            n->icon = m_iconProvider.icon(QFileIconProvider::Drive);
        n->parent = m_computer;
        m_computer->children.push_back(std::move(n));
    }
    m_computer->loaded = true;
}

void NavigationModel::buildRoots()
{
    m_root = std::make_unique<Node>();
    m_root->loaded = true;

    auto fav = std::make_unique<Node>();
    fav->kind = FavoritesSection;
    fav->label = QStringLiteral("Schnellzugriff");
    fav->icon = starIcon();
    fav->parent = m_root.get();
    m_favorites = fav.get();
    m_root->children.push_back(std::move(fav));

    auto pc = std::make_unique<Node>();
    pc->kind = ComputerSection;
    pc->label = QStringLiteral("Dieser PC");
    pc->icon = m_iconProvider.icon(QFileIconProvider::Computer);
    pc->parent = m_root.get();
    m_computer = pc.get();
    m_root->children.push_back(std::move(pc));

    buildFavorites();
    buildDrives();
}

void NavigationModel::setFavorites(const QStringList &paths)
{
    if (paths == m_favoritePaths)
        return;
    const QModelIndex favIdx = favoritesIndex();
    if (!m_favorites->children.empty()) {
        beginRemoveRows(favIdx, 0, int(m_favorites->children.size()) - 1);
        m_favorites->children.clear();
        endRemoveRows();
    }
    if (paths.isEmpty()) {
        m_favoritePaths.clear();
        return;
    }
    beginInsertRows(favIdx, 0, paths.size() - 1);
    m_favoritePaths = paths;
    buildFavorites();
    endInsertRows();
}

void NavigationModel::setFilters(bool showHidden, bool showSystem)
{
    if (m_showHidden == showHidden && m_showSystem == showSystem)
        return;
    m_showHidden = showHidden;
    m_showSystem = showSystem;
    refreshAll();
}

void NavigationModel::refreshAll()
{
    beginResetModel();
    buildRoots();
    endResetModel();
}

QStringList NavigationModel::subfolders(const QString &path) const
{
    FileEntryList list;
    DirectoryReader::read(path, list, nullptr, true);
    QStringList names;
    names.reserve(list.size());
    for (const FileEntry &e : std::as_const(list)) {
        if (!e.isDir)
            continue;
        if (e.isHidden() && !m_showHidden)
            continue;
        if (e.isSystem() && !m_showSystem)
            continue;
        names << e.name;
    }
    std::sort(names.begin(), names.end(), [this](const QString &a, const QString &b) {
        return m_collator.compare(a, b) < 0;
    });
    return names;
}

void NavigationModel::refreshDrive(const QString &rootPath)
{
    for (const auto &d : m_computer->children) {
        if (!PathUtil::equals(d->path, rootPath))
            continue;
        d->label = DirectoryReader::driveDisplayName(rootPath);
        d->icon = m_iconProvider.icon(QFileInfo(rootPath));
        if (d->icon.isNull())
            d->icon = m_iconProvider.icon(QFileIconProvider::Drive);
        const QModelIndex idx = indexOf(d.get());
        Q_EMIT dataChanged(idx, idx);
        break;
    }
    refreshFolder(rootPath);
}

NavigationModel::Node *NavigationModel::nodeOf(const QModelIndex &index) const
{
    if (!index.isValid())
        return m_root.get();
    return static_cast<Node *>(index.internalPointer());
}

QModelIndex NavigationModel::indexOf(const Node *node) const
{
    if (!node || node == m_root.get())
        return QModelIndex();
    return createIndex(node->row(), 0, const_cast<Node *>(node));
}

QModelIndex NavigationModel::favoritesIndex() const
{
    return indexOf(m_favorites);
}

QModelIndex NavigationModel::computerIndex() const
{
    return indexOf(m_computer);
}

QString NavigationModel::pathOf(const QModelIndex &index) const
{
    const Node *n = nodeOf(index);
    return n ? n->path : QString();
}

NavigationModel::Kind NavigationModel::kindOf(const QModelIndex &index) const
{
    const Node *n = nodeOf(index);
    return n ? n->kind : Folder;
}

void NavigationModel::ensureLoaded(Node *node)
{
    if (node && !node->loaded)
        fetchMore(indexOf(node));
}

QModelIndex NavigationModel::locate(const QString &path)
{
    if (path.isEmpty())
        return computerIndex();
    Node *best = nullptr;
    for (const auto &d : m_computer->children) {
        if (PathUtil::isInside(path, d->path) && (!best || d->path.size() > best->path.size()))
            best = d.get();
    }
    if (!best)
        return QModelIndex();

    Node *current = best;
    const QStringList segments = path.mid(best->path.size()).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString &segment : segments) {
        ensureLoaded(current);
        Node *next = nullptr;
        for (const auto &child : current->children) {
            if (PathUtil::equals(child->label, segment)) {
                next = child.get();
                break;
            }
        }
        if (!next)
            break;
        current = next;
    }
    return indexOf(current);
}

void NavigationModel::collectLoaded(Node *node, const QString &path, std::vector<Node *> &out)
{
    if (!node->loaded)
        return;
    if ((node->kind == Favorite || node->kind == Drive || node->kind == Folder) && PathUtil::equals(node->path, path))
        out.push_back(node);
    for (const auto &c : node->children)
        collectLoaded(c.get(), path, out);
}

void NavigationModel::refreshFolder(const QString &path)
{
    if (path.isEmpty())
        return;
    std::vector<Node *> nodes;
    collectLoaded(m_root.get(), path, nodes);
    if (nodes.empty())
        return;
    const QStringList names = subfolders(path);

    for (Node *node : nodes) {
        const QModelIndex parentIdx = indexOf(node);
        // Remove vanished folders.
        for (int i = int(node->children.size()) - 1; i >= 0; --i) {
            const QString &label = node->children[size_t(i)]->label;
            const bool keep = std::any_of(names.cbegin(), names.cend(),
                                          [&](const QString &n) { return n.compare(label, Qt::CaseSensitive) == 0; });
            if (!keep) {
                beginRemoveRows(parentIdx, i, i);
                node->children.erase(node->children.begin() + i);
                endRemoveRows();
            }
        }
        // Insert new folders at their sorted position.
        for (const QString &name : names) {
            const bool exists = std::any_of(node->children.cbegin(), node->children.cend(),
                                            [&](const std::unique_ptr<Node> &c) { return c->label == name; });
            if (exists)
                continue;
            int pos = 0;
            while (pos < int(node->children.size()) && m_collator.compare(node->children[size_t(pos)]->label, name) < 0)
                ++pos;
            beginInsertRows(parentIdx, pos, pos);
            node->children.insert(node->children.begin() + pos,
                                  makeFolderNode(node, PathUtil::join(node->path, name), name));
            endInsertRows();
        }
        Q_EMIT dataChanged(parentIdx, parentIdx);
    }
}

QModelIndex NavigationModel::index(int row, int column, const QModelIndex &parent) const
{
    if (column != 0 || row < 0)
        return QModelIndex();
    const Node *p = nodeOf(parent);
    if (!p || row >= int(p->children.size()))
        return QModelIndex();
    return createIndex(row, 0, p->children[size_t(row)].get());
}

QModelIndex NavigationModel::parent(const QModelIndex &child) const
{
    if (!child.isValid())
        return QModelIndex();
    const Node *n = nodeOf(child);
    return indexOf(n ? n->parent : nullptr);
}

int NavigationModel::rowCount(const QModelIndex &parent) const
{
    if (parent.column() > 0)
        return 0;
    const Node *n = nodeOf(parent);
    return n ? int(n->children.size()) : 0;
}

int NavigationModel::columnCount(const QModelIndex &) const
{
    return 1;
}

bool NavigationModel::hasChildren(const QModelIndex &parent) const
{
    const Node *n = nodeOf(parent);
    if (!n || n->kind == Favorite) // favorites are plain links without sub folders
        return false;
    if (!n->loaded)
        return true; // unknown until expanded
    return !n->children.empty();
}

bool NavigationModel::canFetchMore(const QModelIndex &parent) const
{
    const Node *n = nodeOf(parent);
    return n && n->kind != Favorite && !n->loaded;
}

void NavigationModel::fetchMore(const QModelIndex &parent)
{
    Node *n = nodeOf(parent);
    if (!n || n->loaded || n->kind == Favorite)
        return;
    const QStringList names = subfolders(n->path);
    n->loaded = true;
    if (names.isEmpty()) {
        Q_EMIT dataChanged(parent, parent); // removes the expand indicator
        return;
    }
    beginInsertRows(parent, 0, names.size() - 1);
    for (const QString &name : names)
        n->children.push_back(makeFolderNode(n, PathUtil::join(n->path, name), name));
    endInsertRows();
}

QVariant NavigationModel::data(const QModelIndex &index, int role) const
{
    const Node *n = nodeOf(index);
    if (!index.isValid() || !n)
        return QVariant();
    switch (role) {
    case Qt::DisplayRole:
        return n->label;
    case Qt::DecorationRole:
        return n->icon;
    case Qt::ToolTipRole:
        return n->path.isEmpty() ? QVariant() : QVariant(PathUtil::toNative(n->path));
    case PathRole:
        return n->path;
    case KindRole:
        return int(n->kind);
    default:
        return QVariant();
    }
}

Qt::ItemFlags NavigationModel::flags(const QModelIndex &index) const
{
    const Node *n = nodeOf(index);
    if (!index.isValid() || !n)
        return Qt::NoItemFlags;
    if (n->kind == FavoritesSection)
        return Qt::ItemIsEnabled;
    if (n->kind == ComputerSection)
        return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDropEnabled;
}

QStringList NavigationModel::mimeTypes() const
{
    return {QStringLiteral("text/uri-list")};
}

bool NavigationModel::canDropMimeData(const QMimeData *data, Qt::DropAction, int, int, const QModelIndex &parent) const
{
    const Node *n = nodeOf(parent);
    return data && data->hasUrls() && parent.isValid() && n && !n->path.isEmpty();
}

bool NavigationModel::dropMimeData(const QMimeData *data, Qt::DropAction, int row, int, const QModelIndex &parent)
{
    // Only drops directly onto a folder are accepted (not between two items).
    if (row >= 0 || !parent.isValid())
        return false;
    const Node *n = nodeOf(parent);
    if (!n || n->path.isEmpty())
        return false;
    FolderModel::dropUrls(m_owner, data, n->path);
    return false;
}

Qt::DropActions NavigationModel::supportedDropActions() const
{
    return Qt::CopyAction | Qt::MoveAction | Qt::LinkAction;
}
