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

#include <QWidget>

class IconCache;
class QMimeData;
class ThumbnailProvider;

// Contents of one folder. Supports sorting by every column (optionally folders first),
// filtering of hidden/system items and grouping by one column. When grouped, the model is a
// two-level tree (group rows with the entries as children), otherwise a flat list.
// The folder is read in a worker thread: setDirectory() and reload() return at once, the
// result is announced by signals.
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

    enum class State {
        Idle,    // no folder set yet
        Loading, // the folder is being read, the model is empty
        Ready,   // the folder has been read
        Failed   // the folder could not be read, the model is empty (see loadError())
    };

    explicit FolderModel(ThumbnailProvider *thumbnails, QObject *parent = nullptr);

    void setOwnerWidget(QWidget *w) { m_owner = w; }

    // Switches to 'path' ("" = This PC): the model becomes empty at once (Loading) and is
    // filled when the folder has been read; then loadFinished() is emitted.
    void setDirectory(const QString &path);

    // Reads the current folder again. The model keeps its content meanwhile. The new content
    // is not applied automatically: reloadReady() is emitted and the receiver calls
    // applyPendingReload() (or discardPendingReload(), e.g. while an item is being renamed).
    // If the folder cannot be read any more, reloadFailed() is emitted instead.
    // In the states Loading and Failed this is the same as setDirectory(directory()).
    void reload();
    bool applyPendingReload();
    void discardPendingReload();

    // Undoes the last setDirectory() without reading anything: shows the folder (and content)
    // that was shown before, e.g. after a mistyped path. False if that content is not
    // available (the folder before had not been read completely).
    bool restorePrevious();

    State state() const { return m_state; }
    bool loadNotFound() const { return m_loadNotFound; } // Failed: folder or drive missing
    bool loadIsFile() const { return m_loadIsFile; }     // Failed: the path is a file, not a folder
    QString loadError() const { return m_loadError; }    // Failed: system message, if any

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

    // Icon size of the view showing the model; decides which sizes are requested from the shell.
    void setIconSize(int size);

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
    void renamed(const QString &oldPath, const QString &newPath); // after the item has been renamed on disk
    void errorOccurred(const QString &message);
    void structureChanged(); // after reset or re-sorting
    void stateChanged();
    void loadFinished(const QString &path, bool ok, bool driveRestored); // after setDirectory()
    void reloadReady();
    void reloadFailed();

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
    void startLoading(bool isReload);
    void setState(State state);
    void emitDecorationChanged();
    void setEntryName(const QString &path, const QString &newPath, const QString &newName);
    static QString lookupKey(const QString &path);

    QPointer<QWidget> m_owner;
    ThumbnailProvider *m_thumbnails;
    IconCache *m_icons;
    QString m_directory;
    State m_state = State::Idle;
    bool m_loadNotFound = false;
    bool m_loadIsFile = false;
    bool m_hasStash = false;      // content shown before the last setDirectory(), see restorePrevious()
    QString m_stashDirectory;
    FileEntryList m_stash;
    QString m_loadError;
    quint64 m_request = 0;        // id of the newest read request; older results are dropped
    bool m_hasPendingReload = false;
    FileEntryList m_pendingReload;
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
    int m_iconSize = 16;

    QCollator m_collator;
    QFileIconProvider m_iconProvider;
    QIcon m_folderIcon; // generic icons: no access to the file system needed
    QIcon m_fileIcon;
    QIcon m_driveIcon;
};
