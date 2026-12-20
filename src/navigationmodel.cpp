// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#include "navigationmodel.h"
#include "async.h"
#include "directoryreader.h"
#include "foldermodel.h"
#include "iconloader.h"
#include "icons.h"
#include "pathutil.h"
#include "shellintegration.h"

#include <QFileInfo>
#include <QMimeData>

#include <algorithm>
#include <utility>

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
    // Generic icons: they do not need any access to the file system.
    m_folderIcon = m_iconProvider.icon(QFileIconProvider::Folder);
    m_driveIcon = m_iconProvider.icon(QFileIconProvider::Drive);
    buildRoots();
}

NavigationModel::~NavigationModel() = default;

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

// Only creates the two sections. The drives are read when "This PC" is expanded (fetchMore()).
void NavigationModel::buildRoots()
{
    m_root = std::make_unique<Node>();
    m_root->state = LoadState::Loaded;

    auto fav = std::make_unique<Node>();
    fav->kind = FavoritesSection;
    fav->label = tr("Quick access");
    fav->icon = Icons::icon(Icons::Id::QuickAccess);
    fav->parent = m_root.get();
    fav->state = LoadState::Loaded;
    m_favorites = fav.get();
    m_root->children.push_back(std::move(fav));

    auto pc = std::make_unique<Node>();
    pc->kind = ComputerSection;
    pc->label = tr("This PC");
    pc->icon = Icons::icon(Icons::Id::ThisPC);
    pc->parent = m_root.get();
    m_computer = pc.get();
    m_root->children.push_back(std::move(pc));
}

void NavigationModel::setFavorites(const QStringList &paths)
{
    if (paths == m_favoritePaths)
        return;
    const QModelIndex favIdx = favoritesIndex();
    auto &children = m_favorites->children;
    const auto makeNode = [this](const QString &p) {
        auto n = std::make_unique<Node>();
        n->kind = Favorite;
        n->path = p;
        n->label = DirectoryReader::cachedDisplayName(p);
        n->icon = m_favoriteIcons.value(p, m_folderIcon);
        n->parent = m_favorites;
        n->state = LoadState::Loaded;
        return n;
    };

    // The list is updated step by step while Quick Access is being read: change only the
    // rows that differ, so that the others (and the selection) stay where they are.
    for (int i = int(children.size()) - 1; i >= 0; --i) {
        if (paths.contains(children[size_t(i)]->path))
            continue;
        beginRemoveRows(favIdx, i, i);
        children.erase(children.begin() + i);
        endRemoveRows();
    }
    bool sameOrder = true;
    for (int i = 0; i < paths.size() && sameOrder; ++i) {
        if (i < int(children.size()) && children[size_t(i)]->path == paths.at(i))
            continue;
        const bool existsLater = std::any_of(children.cbegin(), children.cend(),
                                             [&](const std::unique_ptr<Node> &c) { return c->path == paths.at(i); });
        if (existsLater) {
            sameOrder = false; // reordered: rebuild below
            break;
        }
        beginInsertRows(favIdx, i, i);
        children.insert(children.begin() + i, makeNode(paths.at(i)));
        endInsertRows();
    }
    if (!sameOrder) {
        if (!children.empty()) {
            beginRemoveRows(favIdx, 0, int(children.size()) - 1);
            children.clear();
            endRemoveRows();
        }
        beginInsertRows(favIdx, 0, paths.size() - 1);
        for (const QString &p : paths)
            children.push_back(makeNode(p));
        endInsertRows();
    }
    m_favoritePaths = paths;

    for (const QString &p : paths)
        resolveFavorite(p);
}

// Localized name (e.g. "Dokumente") and icon of a favorite. Both come from the shell, which
// has to reach the folder for them: slow for network and cloud folders.
void NavigationModel::resolveFavorite(const QString &path)
{
    // Once per favorite; again only if the folder could not be reached the last time.
    if (m_favoritesResolved.contains(path))
        return;
    m_favoritesResolved.insert(path);
    Async::run(this, [path]() {
        ItemInfo info;
        info.path = path;
#ifdef Q_OS_WIN
        info.label = DirectoryReader::driveDisplayName(path);
#endif
        info.icon = IconLoader::loadImages(path, {16});
        return info;
    }, [this](const ItemInfo &info) {
        const QIcon icon = IconLoader::toIcon(info.icon);
        if (icon.isNull())
            m_favoritesResolved.remove(info.path);
        else
            m_favoriteIcons.insert(info.path, icon);
        for (const auto &n : m_favorites->children) {
            if (n->path != info.path)
                continue;
            if (!info.label.isEmpty())
                n->label = info.label;
            if (!icon.isNull())
                n->icon = icon;
            const QModelIndex idx = indexOf(n.get());
            Q_EMIT dataChanged(idx, idx);
        }
    });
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
    ++m_epoch;
    beginResetModel();
    for (const auto &d : m_computer->children) {
        if (d->kind != Drive)
            continue;
        d->children.clear();
        d->state = LoadState::NotLoaded;
    }
    endResetModel();
}

// Worker thread: the drives with their names and icons.
QList<NavigationModel::ItemInfo> NavigationModel::readDrives()
{
    QList<ItemInfo> drives;
    const FileEntryList entries = DirectoryReader::drives();
    for (const FileEntry &e : entries) {
        ItemInfo info;
        info.path = e.path;
        info.label = e.displayName;
        info.offline = e.isOffline;
        // Do not probe a disconnected network drive: it may block until a timeout.
        if (!e.isOffline)
            info.icon = IconLoader::loadImages(e.path, {16});
        drives << info;
    }
    return drives;
}

void NavigationModel::setDriveInfo(Node *node, const ItemInfo &info)
{
    node->kind = Drive;
    node->path = info.path;
    node->label = info.label;
    node->offline = info.offline;
    node->icon = info.offline ? ShellIntegration::disconnectedDriveIcon() : IconLoader::toIcon(info.icon);
    if (node->icon.isNull())
        node->icon = m_driveIcon;
}

void NavigationModel::refreshDrives()
{
    if (m_computer->state != LoadState::Loaded) {
        startLoading(m_computer); // no-op if the drives are being read already
        return;
    }
    Async::run(this, []() { return readDrives(); }, [this](const QList<ItemInfo> &drives) { updateDrives(drives); });
}

// Brings the drive nodes in line with 'drives' without touching the nodes that stay, so
// that expanded folders and the selection survive a drive being plugged in or removed.
void NavigationModel::updateDrives(const QList<ItemInfo> &drives)
{
    if (m_computer->state != LoadState::Loaded)
        return;
    const QModelIndex parentIdx = computerIndex();
    auto &children = m_computer->children;
    for (int i = int(children.size()) - 1; i >= 0; --i) {
        const QString &path = children[size_t(i)]->path;
        const bool keep = std::any_of(drives.cbegin(), drives.cend(),
                                      [&](const ItemInfo &d) { return PathUtil::equals(d.path, path); });
        if (keep)
            continue;
        beginRemoveRows(parentIdx, i, i);
        children.erase(children.begin() + i);
        endRemoveRows();
    }
    QStringList reconnected;
    for (int i = 0; i < drives.size(); ++i) {
        const ItemInfo &d = drives.at(i);
        const auto it = std::find_if(children.begin(), children.end(),
                                     [&](const std::unique_ptr<Node> &c) { return PathUtil::equals(c->path, d.path); });
        if (it == children.end()) {
            const int pos = qMin(i, int(children.size()));
            auto n = std::make_unique<Node>();
            n->parent = m_computer;
            setDriveInfo(n.get(), d);
            beginInsertRows(parentIdx, pos, pos);
            children.insert(children.begin() + pos, std::move(n));
            endInsertRows();
            continue;
        }
        Node *node = it->get();
        if (node->offline && !d.offline && node->state == LoadState::Loaded)
            reconnected << node->path; // its folders can be read now
        setDriveInfo(node, d);
        const QModelIndex idx = indexOf(node);
        Q_EMIT dataChanged(idx, idx);
    }
    for (const QString &path : std::as_const(reconnected))
        refreshFolder(path);
    Q_EMIT loaded(QString());
}

// Marks 'node' as loading, shows the placeholder below it and starts reading its children.
void NavigationModel::startLoading(Node *node)
{
    if (!node || node->state != LoadState::NotLoaded)
        return;
    if (node->kind != ComputerSection && node->kind != Drive && node->kind != Folder)
        return;

    auto placeholder = std::make_unique<Node>();
    placeholder->kind = Placeholder;
    placeholder->label = tr("Loading…");
    placeholder->parent = node;
    placeholder->state = LoadState::Loaded;
    beginInsertRows(indexOf(node), 0, 0);
    node->state = LoadState::Loading;
    node->children.push_back(std::move(placeholder));
    endInsertRows();

    if (node->kind == ComputerSection) {
        Async::run(this, []() { return readDrives(); }, [this](const QList<ItemInfo> &drives) { applyDrives(drives); });
        return;
    }

    const QString path = node->path;
    const bool showHidden = m_showHidden;
    const bool showSystem = m_showSystem;
    const quint64 epoch = m_epoch;
    Async::run(this, [path, showHidden, showSystem]() {
        return DirectoryReader::subfolderNames(path, showHidden, showSystem);
    }, [this, path, epoch](const QStringList &names) {
        if (epoch == m_epoch)
            applySubfolders(path, names);
    });
}

// Replaces the placeholder of a loading node by its children.
void NavigationModel::finishLoading(Node *node, std::vector<std::unique_ptr<Node>> children)
{
    const QModelIndex idx = indexOf(node);
    // Insert first and remove the placeholder afterwards: the node never is without
    // children in between, so the views keep it expanded.
    if (!children.empty()) {
        beginInsertRows(idx, 1, int(children.size()));
        for (auto &c : children)
            node->children.push_back(std::move(c));
        endInsertRows();
    }
    beginRemoveRows(idx, 0, 0);
    node->children.erase(node->children.begin());
    node->state = LoadState::Loaded;
    endRemoveRows();
    Q_EMIT dataChanged(idx, idx); // updates the expand indicator
}

void NavigationModel::applyDrives(const QList<ItemInfo> &drives)
{
    if (m_computer->state != LoadState::Loading)
        return;
    std::vector<std::unique_ptr<Node>> nodes;
    for (const ItemInfo &d : drives) {
        auto n = std::make_unique<Node>();
        n->parent = m_computer;
        setDriveInfo(n.get(), d);
        nodes.push_back(std::move(n));
    }
    finishLoading(m_computer, std::move(nodes));
    Q_EMIT loaded(QString());
}

void NavigationModel::applySubfolders(const QString &path, const QStringList &names)
{
    std::vector<Node *> nodes;
    collect(m_root.get(), path, LoadState::Loading, nodes);
    for (Node *node : nodes) {
        std::vector<std::unique_ptr<Node>> children;
        children.reserve(size_t(names.size()));
        for (const QString &name : names)
            children.push_back(makeFolderNode(node, PathUtil::join(node->path, name), name));
        finishLoading(node, std::move(children));
    }
    if (!nodes.empty())
        Q_EMIT loaded(path);
}

void NavigationModel::refreshDrive(const QString &rootPath)
{
    Async::run(this, [rootPath]() {
        ItemInfo info;
        info.path = rootPath;
        info.label = DirectoryReader::driveDisplayName(rootPath);
        info.icon = IconLoader::loadImages(rootPath, {16});
        return info;
    }, [this](const ItemInfo &info) {
        for (const auto &d : m_computer->children) {
            if (d->kind != Drive || !PathUtil::equals(d->path, info.path))
                continue;
            setDriveInfo(d.get(), info);
            const QModelIndex idx = indexOf(d.get());
            Q_EMIT dataChanged(idx, idx);
            break;
        }
        Q_EMIT loaded(QString()); // the display name of the drive is known now
    });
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

QModelIndex NavigationModel::locate(const QString &path, bool *complete)
{
    bool dummy = true;
    bool &done = complete ? *complete : dummy;
    done = true;
    if (path.isEmpty())
        return computerIndex();
    if (m_computer->state != LoadState::Loaded) {
        startLoading(m_computer);
        done = false;
        return computerIndex();
    }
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
        if (current->state != LoadState::Loaded) {
            startLoading(current);
            done = false;
            break;
        }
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

void NavigationModel::collect(Node *node, const QString &path, LoadState state, std::vector<Node *> &out)
{
    if ((node->kind == Drive || node->kind == Folder) && node->state == state && PathUtil::equals(node->path, path))
        out.push_back(node);
    for (const auto &c : node->children)
        collect(c.get(), path, state, out);
}

void NavigationModel::refreshFolder(const QString &path)
{
    if (path.isEmpty())
        return;
    std::vector<Node *> nodes;
    collect(m_root.get(), path, LoadState::Loaded, nodes);
    if (nodes.empty())
        return;

    const bool showHidden = m_showHidden;
    const bool showSystem = m_showSystem;
    const quint64 epoch = m_epoch;
    Async::run(this, [path, showHidden, showSystem]() {
        bool ok = false;
        const QStringList names = DirectoryReader::subfolderNames(path, showHidden, showSystem, &ok);
        return std::make_pair(ok, names);
    }, [this, path, epoch](const std::pair<bool, QStringList> &result) {
        // A folder that cannot be read at the moment keeps its nodes (e.g. a network hiccup).
        if (result.first && epoch == m_epoch)
            applyRefresh(path, result.second);
    });
}

void NavigationModel::applyRefresh(const QString &path, const QStringList &names)
{
    std::vector<Node *> nodes;
    collect(m_root.get(), path, LoadState::Loaded, nodes);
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
    if (!n || n->kind == Favorite || n->kind == Placeholder) // favorites are plain links without sub folders
        return false;
    if (n->state == LoadState::NotLoaded)
        return true; // unknown until expanded
    return !n->children.empty();
}

bool NavigationModel::canFetchMore(const QModelIndex &parent) const
{
    const Node *n = nodeOf(parent);
    return n && (n->kind == ComputerSection || n->kind == Drive || n->kind == Folder)
        && n->state == LoadState::NotLoaded;
}

void NavigationModel::fetchMore(const QModelIndex &parent)
{
    if (parent.isValid())
        startLoading(nodeOf(parent));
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
    if (!index.isValid() || !n || n->kind == Placeholder)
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
