// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#pragma once

#include <QListView>
#include <QStyledItemDelegate>
#include <QTreeView>

// Line edit for renaming: selects the base name without extension, like Explorer.
class RenameDelegate : public QStyledItemDelegate
{
    Q_OBJECT
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void setEditorData(QWidget *editor, const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    bool helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option,
                   const QModelIndex &index) override;

    // Size of the item itself, without the column width of the list mode.
    QSize contentSizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const;
};

// "Details" view (table with columns, optionally grouped).
class DetailsView : public QTreeView
{
    Q_OBJECT
public:
    explicit DetailsView(QWidget *parent = nullptr);
    bool isEditing() const { return state() == QAbstractItemView::EditingState; }

Q_SIGNALS:
    void contextMenuRequested(const QPoint &globalPos, bool onItem, bool byMouse);
    void openRequested();

protected:
    void contextMenuEvent(QContextMenuEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
};

// "Liste" and "Symbole" views.
class ItemsView : public QListView
{
    Q_OBJECT
public:
    explicit ItemsView(QWidget *parent = nullptr);
    bool isEditing() const { return state() == QAbstractItemView::EditingState; }
    void setModel(QAbstractItemModel *model) override;

    // Common column width in list mode: the widest name, limited to 3/4 of the viewport width.
    int listColumnWidth() const;

Q_SIGNALS:
    void contextMenuRequested(const QPoint &globalPos, bool onItem, bool byMouse);
    void openRequested();
    void zoomRequested(int steps);

protected:
    void changeEvent(QEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    void invalidateNameWidth();
    int maxListColumnWidth() const;
    int naturalNameWidth() const;

    mutable int m_naturalNameWidth = -1; // -1: needs recalculation
    mutable int m_appliedColumnWidth = -1;
    QList<QMetaObject::Connection> m_modelConnections;
};
