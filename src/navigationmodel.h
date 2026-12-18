// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#pragma once

#include <QAbstractItemModel>
#include <QCollator>
#include <QFileIconProvider>
#include <QIcon>
#include <QPointer>

#include <memory>
#include <vector>

#include <QWidget>

// Tree for the navigation pane: "Schnellzugriff" (Explorer favorites, a flat list without
// sub folders) and "Dieser PC" (drives with their folder hierarchy). Sub folders are
// loaded lazily when expanded.
class NavigationModel : public QAbstractItemModel
{
    Q_OBJECT
public:
    enum Kind { FavoritesSection, ComputerSection, Favorite, Drive, Folder };
    enum Roles { PathRole = Qt::UserRole + 1, KindRole };

    explicit NavigationModel(QObject *parent = nullptr);
    ~NavigationModel() override;

    void setOwnerWidget(QWidget *w) { m_owner = w; }

    void setFavorites(const QStringList &paths);
    QStringList favorites() const { return m_favoritePaths; }

    void setFilters(bool showHidden, bool showSystem);

    // Rebuilds the whole tree (e.g. after drive changes).
    void refreshAll();

    // Re-reads the sub folders of every loaded node that shows 'path'.
    void refreshFolder(const QString &path);

    // Updates label, icon and sub folders of a drive node, e.g. after a network
    // drive has been reconnected.
    void refreshDrive(const QString &rootPath);

    // Finds (and loads on demand) the node for 'path' below "Dieser PC".
    // Returns the deepest existing ancestor if the folder itself is not part of the tree.
    QModelIndex locate(const QString &path);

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

private:
    struct Node
    {
        Kind kind = Folder;
        QString path;
        QString label;
        QIcon icon;
        Node *parent = nullptr;
        std::vector<std::unique_ptr<Node>> children;
        bool loaded = false;

        int row() const;
    };

    Node *nodeOf(const QModelIndex &index) const;
    QModelIndex indexOf(const Node *node) const;
    void buildRoots();
    void buildFavorites();
    void buildDrives();
    QStringList subfolders(const QString &path) const;
    void ensureLoaded(Node *node);
    void collectLoaded(Node *node, const QString &path, std::vector<Node *> &out);
    std::unique_ptr<Node> makeFolderNode(Node *parent, const QString &path, const QString &name) const;
    static QIcon starIcon();

    QPointer<QWidget> m_owner;
    std::unique_ptr<Node> m_root;
    Node *m_favorites = nullptr;
    Node *m_computer = nullptr;
    QStringList m_favoritePaths;
    bool m_showHidden = false;
    bool m_showSystem = false;
    QCollator m_collator;
    QFileIconProvider m_iconProvider;
    QIcon m_folderIcon;
};
