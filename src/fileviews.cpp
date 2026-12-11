// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#include "fileviews.h"
#include "foldermodel.h"

#include <QContextMenuEvent>
#include <QHeaderView>
#include <QItemSelection>
#include <QKeyEvent>
#include <QLineEdit>
#include <QTimer>

namespace {

bool isGroupRow(const QModelIndex &idx)
{
    return idx.isValid() && idx.data(FolderModel::IsGroupRole).toBool();
}

// Shared context menu logic: right click on an unselected item selects it,
// right click on empty space clears the selection.
void prepareContextMenu(QAbstractItemView *view, QContextMenuEvent *event, QPoint &globalPos, bool &onItem)
{
    globalPos = event->globalPos();
    if (event->reason() == QContextMenuEvent::Mouse) {
        const QModelIndex idx = view->indexAt(event->pos());
        if (idx.isValid() && !isGroupRow(idx)) {
            if (!view->selectionModel()->isSelected(idx)) {
                view->selectionModel()->setCurrentIndex(idx, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
            }
            onItem = true;
        } else {
            view->clearSelection();
            onItem = false;
        }
        return;
    }
    // Keyboard (menu key / Shift+F10): use the current item if anything is selected.
    onItem = view->selectionModel()->hasSelection();
    const QModelIndex cur = view->currentIndex();
    if (onItem && cur.isValid()) {
        const QRect r = view->visualRect(cur);
        globalPos = view->viewport()->mapToGlobal(QPoint(r.left() + 16, r.center().y()));
    } else {
        globalPos = view->viewport()->mapToGlobal(QPoint(10, 10));
    }
}

bool isOpenKey(QKeyEvent *event)
{
    const Qt::KeyboardModifiers mods = event->modifiers() & ~Qt::KeypadModifier;
    return (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && mods == Qt::NoModifier;
}

} // namespace

void RenameDelegate::setEditorData(QWidget *editor, const QModelIndex &index) const
{
    QStyledItemDelegate::setEditorData(editor, index);
    auto *le = qobject_cast<QLineEdit *>(editor);
    if (!le)
        return;
    const bool isDir = index.data(FolderModel::IsDirRole).toBool();
    const QString text = le->text();
    const int dot = isDir ? -1 : text.lastIndexOf(QLatin1Char('.'));
    // The view selects all text after setEditorData(); adjust the selection afterwards.
    QTimer::singleShot(0, le, [le, dot]() {
        if (dot > 0)
            le->setSelection(0, dot);
        else
            le->selectAll();
    });
}

// ---------------------------------------------------------------------------

DetailsView::DetailsView(QWidget *parent)
    : QTreeView(parent)
{
    setRootIsDecorated(false);
    setItemsExpandable(true);
    setAllColumnsShowFocus(true);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setEditTriggers(QAbstractItemView::EditKeyPressed | QAbstractItemView::SelectedClicked);
    setExpandsOnDoubleClick(false);
    setSortingEnabled(false);
    setAlternatingRowColors(false);
    setUniformRowHeights(true);
    setDragEnabled(true);
    setAcceptDrops(true);
    setDropIndicatorShown(true);
    setDragDropMode(QAbstractItemView::DragDrop);
    setDefaultDropAction(Qt::CopyAction);
    setItemDelegate(new RenameDelegate(this));
    header()->setStretchLastSection(false);
    header()->setSectionsMovable(true);
    header()->setContextMenuPolicy(Qt::CustomContextMenu);
}

void DetailsView::contextMenuEvent(QContextMenuEvent *event)
{
    QPoint pos;
    bool onItem = false;
    prepareContextMenu(this, event, pos, onItem);
    event->accept();
    Q_EMIT contextMenuRequested(pos, onItem, event->reason() == QContextMenuEvent::Mouse);
}

void DetailsView::keyPressEvent(QKeyEvent *event)
{
    if (state() != EditingState && isOpenKey(event)) {
        Q_EMIT openRequested();
        event->accept();
        return;
    }
    QTreeView::keyPressEvent(event);
}

void DetailsView::mousePressEvent(QMouseEvent *event)
{
    QTreeView::mousePressEvent(event);
    // Clicking a group header selects all items of that group (as in Explorer).
    const QModelIndex idx = indexAt(event->position().toPoint());
    if (event->button() == Qt::LeftButton && isGroupRow(idx)) {
        const QModelIndex group = idx.siblingAtColumn(0);
        const int rows = model()->rowCount(group);
        if (rows > 0) {
            const QModelIndex first = model()->index(0, 0, group);
            const QModelIndex last = model()->index(rows - 1, model()->columnCount(group) - 1, group);
            const QItemSelectionModel::SelectionFlags mode =
                (event->modifiers() & Qt::ControlModifier) ? QItemSelectionModel::Select
                                                           : QItemSelectionModel::ClearAndSelect;
            selectionModel()->select(QItemSelection(first, last), mode | QItemSelectionModel::Rows);
            selectionModel()->setCurrentIndex(first, QItemSelectionModel::NoUpdate);
        }
    }
}

// ---------------------------------------------------------------------------

ItemsView::ItemsView(QWidget *parent)
    : QListView(parent)
{
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setEditTriggers(QAbstractItemView::EditKeyPressed | QAbstractItemView::SelectedClicked);
    setSelectionRectVisible(true);
    setResizeMode(QListView::Adjust);
    setUniformItemSizes(true);
    setMovement(QListView::Static);
    setDragEnabled(true);
    setAcceptDrops(true);
    setDropIndicatorShown(true);
    setDragDropMode(QAbstractItemView::DragDrop);
    setDefaultDropAction(Qt::CopyAction);
    setItemDelegate(new RenameDelegate(this));
}

void ItemsView::contextMenuEvent(QContextMenuEvent *event)
{
    QPoint pos;
    bool onItem = false;
    prepareContextMenu(this, event, pos, onItem);
    event->accept();
    Q_EMIT contextMenuRequested(pos, onItem, event->reason() == QContextMenuEvent::Mouse);
}

void ItemsView::keyPressEvent(QKeyEvent *event)
{
    if (state() != EditingState && isOpenKey(event)) {
        Q_EMIT openRequested();
        event->accept();
        return;
    }
    QListView::keyPressEvent(event);
}

void ItemsView::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers() & Qt::ControlModifier) {
        const int delta = event->angleDelta().y();
        if (delta != 0)
            Q_EMIT zoomRequested(delta > 0 ? 1 : -1);
        event->accept();
        return;
    }
    QListView::wheelEvent(event);
}
