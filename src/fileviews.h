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

Q_SIGNALS:
    void contextMenuRequested(const QPoint &globalPos, bool onItem, bool byMouse);
    void openRequested();
    void zoomRequested(int steps);

protected:
    void contextMenuEvent(QContextMenuEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
};
