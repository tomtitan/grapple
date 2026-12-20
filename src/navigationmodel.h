// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#pragma once

#include <QAbstractItemModel>
#include <QCollator>
#include <QFileIconProvider>
#include <QHash>
#include <QIcon>
#include <QImage>
#include <QPointer>
#include <QSet>

#include <memory>
#include <vector>

#include <QWidget>

// Tree for the navigation pane: "Quick access" (Explorer favorites, a flat list without
// sub folders) and "This PC" (drives with their folder hierarchy). Drives and sub folders
// are read in worker threads when a node is expanded; meanwhile the node shows a
// "Loading…" placeholder. Names and icons of the favorites are resolved the same way.
class NavigationModel : public QAbstractItemModel
{
    Q_OBJECT
public:
    enum Kind { FavoritesSection, ComputerSection, Favorite, Drive, Folder, Placeholder };
    enum Roles { PathRole = Qt::UserRole + 1, KindRole };

    explicit NavigationModel(QObject *parent = nullptr);
    ~NavigationModel() override;

    void setOwnerWidget(QWidget *w) { m_owner = w; }

    // Shows the favorites at once (name taken from the path, folder icon); localized names
    // and icons follow when the shell has delivered them.
    void setFavorites(const QStringList &paths);
    QStringList favorites() const { return m_favoritePaths; }

    void setFilters(bool showHidden, bool showSystem);

    // Forgets all loaded sub folders (e.g. after the filters changed). The drives are kept.
    void refreshAll();

    // Reads the drives again (F5 in "This PC", a drive was plugged in or removed) and adds,
    // removes and updates the drive nodes. Expanded folders stay as they are.
    void refreshDrives();

    // Re-reads the sub folders of every loaded node that shows 'path'.
    void refreshFolder(const QString &path);

    // Updates label, icon and sub folders of a drive node, e.g. after a network
    // drive has been reconnected.
    void refreshDrive(const QString &rootPath);

    // Finds the node for 'path' below "This PC". Returns the deepest existing ancestor if the
    // folder itself is not part of the tree. Never blocks: if a node on the way has not been
    // read yet, reading it is started, the deepest node known so far is returned and
    // 'complete' is set to false. Call again after loaded() has been emitted.
    QModelIndex locate(const QString &path, bool *complete = nullptr);

    QModelIndex favoritesIndex() const;
    QModelIndex computerIndex() const;

    QString pathOf(const QModelIndex &index) const;
    Kind kindOf(const QModelIndex &index) const;

    // QAbstractItemModel
    QModelIndex index(int row, int column, const QModelIndex &parent = QModelIndex()) const override;
    QModelIndex parent(const QModelIndex &child) const override;
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    bool hasChildren(const QModelIndex &parent = QModelIndex()) const override;
    bool canFetchMore(const QModelIndex &parent) const override;
    void fetchMore(const QModelIndex &parent) override;

    QStringList mimeTypes() const override;
    bool canDropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column,
                         const QModelIndex &parent) const override;
    bool dropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column,
                      const QModelIndex &parent) override;
    Qt::DropActions supportedDropActions() const override;

Q_SIGNALS:
    // The drives ("" = This PC) or the sub folders of 'path' have been read.
    void loaded(const QString &path);

private:
    enum class LoadState { NotLoaded, Loading, Loaded };

    struct Node
    {
        Kind kind = Folder;
        QString path;
        QString label;
        QIcon icon;
        Node *parent = nullptr;
        std::vector<std::unique_ptr<Node>> children;
        LoadState state = LoadState::NotLoaded; // Loading: the only child is a placeholder
        bool offline = false; // drives only: disconnected network drive

        int row() const;
    };

    // What a worker thread found out about a drive or a favorite.
    struct ItemInfo
    {
        QString path;
        QString label;
        QList<QImage> icon;
        bool offline = false;
    };

    Node *nodeOf(const QModelIndex &index) const;
    QModelIndex indexOf(const Node *node) const;
    void buildRoots();
    void startLoading(Node *node);
    void finishLoading(Node *node, std::vector<std::unique_ptr<Node>> children);
    static QList<ItemInfo> readDrives();
    void setDriveInfo(Node *node, const ItemInfo &info);
    void applyDrives(const QList<ItemInfo> &drives);
    void updateDrives(const QList<ItemInfo> &drives);
    void applySubfolders(const QString &path, const QStringList &names);
    void applyRefresh(const QString &path, const QStringList &names);
    void resolveFavorite(const QString &path);
    void collect(Node *node, const QString &path, LoadState state, std::vector<Node *> &out);
    std::unique_ptr<Node> makeFolderNode(Node *parent, const QString &path, const QString &name) const;

    QPointer<QWidget> m_owner;
    std::unique_ptr<Node> m_root;
    Node *m_favorites = nullptr;
    Node *m_computer = nullptr;
    QStringList m_favoritePaths;
    QHash<QString, QIcon> m_favoriteIcons; // resolved icons by path, kept across reloads
    QSet<QString> m_favoritesResolved;     // name and icon requested (see resolveFavorite())
    bool m_showHidden = false;
    bool m_showSystem = false;
    quint64 m_epoch = 0; // incremented by refreshAll(); results requested before are dropped
    QCollator m_collator;
    QFileIconProvider m_iconProvider;
    QIcon m_folderIcon;
    QIcon m_driveIcon;
};
