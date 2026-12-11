// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#pragma once

#include "fileentry.h"

#include <QAbstractItemModel>
#include <QCollator>
#include <QFileIconProvider>
#include <QHash>
#include <QIcon>
#include <QPointer>

class QMimeData;
#include <QWidget>
class ThumbnailProvider;

// Contents of one folder. Supports sorting by every column (optionally folders first),
// filtering of hidden/system items and grouping by one column. When grouped, the model is a
// two-level tree (group rows with the entries as children), otherwise a flat list.
class FolderModel : public QAbstractItemModel
{
    Q_OBJECT
public:
    enum Column {
        NameColumn,
        ModifiedColumn,
        TypeColumn,
        SizeColumn,
        CreatedColumn,
        AttributesColumn,
        ColumnCount
    };

    enum Roles {
        PathRole = Qt::UserRole + 1,
        IsDirRole,
        IsGroupRole,
    };

    explicit FolderModel(ThumbnailProvider *thumbnails, QObject *parent = nullptr);

    void setOwnerWidget(QWidget *w) { m_owner = w; }

    // Loads 'path' ("" = Dieser PC). On error the model stays unchanged.
    bool setDirectory(const QString &path, QString *error = nullptr);
    bool reload(QString *error = nullptr);
    QString directory() const { return m_directory; }
    bool isComputer() const { return m_directory.isEmpty(); }

    void setShowHidden(bool on);
    void setShowSystem(bool on);
    void setFoldersFirst(bool on);
    bool showHidden() const { return m_showHidden; }
    bool showSystem() const { return m_showSystem; }
    bool foldersFirst() const { return m_foldersFirst; }

    // Grouping column (-1 = none). Only effective while grouping is enabled (details view).
    void setGroupColumn(int column);
    int groupColumn() const { return m_groupColumn; }
    void setGroupingEnabled(bool on);
    bool isGrouped() const { return m_groupingEnabled && m_groupColumn > NameColumn && m_groupColumn < ColumnCount; }

    // Size of image previews; 0 disables previews (file type icons only).
    void setThumbnailSize(int size);

    int sortColumn() const { return m_sortColumn; }
    Qt::SortOrder sortOrder() const { return m_sortOrder; }

    const FileEntry *entry(const QModelIndex &index) const;
    QModelIndex indexForPath(const QString &path) const;
    int visibleCount() const { return m_visible.size(); }
    QIcon iconFor(const FileEntry &e) const;

    static QString columnTitle(int column);
    static QString formatSize(qint64 bytes);

    // Copies/moves the URLs of 'data' into 'targetFolder' following Explorer rules
    // (Ctrl = copy, Shift = move, otherwise move on the same drive and copy across drives).
    static bool dropUrls(QWidget *owner, const QMimeData *data, const QString &targetFolder);

    // QAbstractItemModel
    QModelIndex index(int row, int column, const QModelIndex &parent = QModelIndex()) const override;
    QModelIndex parent(const QModelIndex &child) const override;
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::EditRole) override;
    void sort(int column, Qt::SortOrder order = Qt::AscendingOrder) override;

    QStringList mimeTypes() const override;
    QMimeData *mimeData(const QModelIndexList &indexes) const override;
    bool canDropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column,
                         const QModelIndex &parent) const override;
    bool dropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column,
                      const QModelIndex &parent) override;
    Qt::DropActions supportedDropActions() const override;
    Qt::DropActions supportedDragActions() const override;

Q_SIGNALS:
    void renamed(const QString &oldPath, const QString &newPath);
    void errorOccurred(const QString &message);
    void structureChanged(); // after reset or re-sorting

private:
    struct Group
    {
        QString title;
        int key = 0;
        QString secondaryKey;
        QVector<int> rows; // indices into m_all
    };

    void rebuild();           // filter + sort + group (no signals)
    void resetStructure();    // rebuild with model reset
    bool lessThan(const FileEntry &a, const FileEntry &b) const;
    void groupOf(const FileEntry &e, int &key, QString &secondary, QString &title) const;
    QString attributeString(const FileEntry &e) const;
    QString dropTarget(const QModelIndex &parent) const;
    void onThumbnailReady(const QString &path);
    static QString lookupKey(const QString &path);

    QPointer<QWidget> m_owner;
    ThumbnailProvider *m_thumbnails;
    QString m_directory;
    FileEntryList m_all;
    QVector<int> m_visible;
    QVector<Group> m_groups;
    QHash<QString, QPair<int, int>> m_lookup; // path -> (group or -1, row)

    bool m_showHidden = false;
    bool m_showSystem = false;
    bool m_foldersFirst = true;
    bool m_groupingEnabled = false;
    int m_groupColumn = -1;
    int m_sortColumn = NameColumn;
    Qt::SortOrder m_sortOrder = Qt::AscendingOrder;
    int m_thumbnailSize = 0;

    QCollator m_collator;
    QFileIconProvider m_iconProvider;
    mutable QHash<QString, QIcon> m_iconCache;
};
