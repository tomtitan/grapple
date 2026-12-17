// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#include "fileviews.h"
#include "foldermodel.h"

#include <QContextMenuEvent>
#include <QDropEvent>
#include <QGuiApplication>
#include <QHeaderView>
#include <QHelpEvent>
#include <QItemSelection>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPainter>
#include <QResizeEvent>
#include <QStyleHints>
#include <QTimer>
#include <QToolTip>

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

void RenameDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    // The Windows 11 style paints selected items in icon mode with the same faint fill as
    // hovered items and without any marker. Add a neutral gray frame and a slightly
    // stronger gray fill, like the selection in the details view.
    const auto *lv = qobject_cast<const QListView *>(option.widget);
    if (!lv || lv->viewMode() != QListView::IconMode || !(option.state & QStyle::State_Selected)) {
        QStyledItemDelegate::paint(painter, option, index);
        return;
    }

    // Light gray on the dark theme, dark gray on the light theme; weaker if the window is inactive.
    const bool dark = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
    const bool active = option.state & QStyle::State_Active;
    const QColor base = dark ? QColor(0xFF, 0xFF, 0xFF) : QColor(0x00, 0x00, 0x00);
    QColor frame = base;
    frame.setAlpha(dark ? (active ? 0x80 : 0x50) : (active ? 0x60 : 0x38));
    QColor fill = base;
    fill.setAlpha(dark ? 0x18 : 0x0C);

    const QRectF r = QRectF(option.rect).adjusted(2.5, 2.5, -2.5, -2.5);
    constexpr qreal radius = 4.0; // same as the item highlight of the Windows 11 style

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(Qt::NoPen);
    painter->setBrush(fill);
    painter->drawRoundedRect(r, radius, radius);
    painter->restore();

    QStyledItemDelegate::paint(painter, option, index);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(QPen(frame, 1.0));
    painter->setBrush(Qt::NoBrush);
    painter->drawRoundedRect(r, radius, radius);
    painter->restore();
}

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

void RenameDelegate::initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const
{
    QStyledItemDelegate::initStyleOption(option, index);
    // Icon mode: items fill the whole grid cell (see sizeHint()); keep the name directly
    // below the icon instead of centering it vertically in the remaining space.
    const auto *lv = qobject_cast<const QListView *>(option->widget);
    if (lv && lv->viewMode() == QListView::IconMode)
        option->displayAlignment = Qt::AlignHCenter | Qt::AlignTop;
}

QSize RenameDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    // In icon mode every item fills its grid cell, so the selection frame has the same
    // size for all items (QListView uses the item size, not the grid size, as item rect).
    const auto *lv = qobject_cast<const QListView *>(option.widget);
    if (lv && lv->viewMode() == QListView::IconMode && lv->gridSize().isValid())
        return lv->gridSize();

    QSize size = contentSizeHint(option, index);
    // In list mode all columns share one width (like Explorer), see ItemsView::listColumnWidth().
    const auto *iv = qobject_cast<const ItemsView *>(option.widget);
    if (iv && iv->viewMode() == QListView::ListMode)
        size.setWidth(iv->listColumnWidth());
    return size;
}

QSize RenameDelegate::contentSizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    QSize size = QStyledItemDelegate::sizeHint(option, index);
    // The Windows 11 style adds a large vertical padding to items of a QListView
    // in list mode. Use the row height a QTreeView would get (computed without
    // the widget) so the list view is as compact as the details view.
    const auto *lv = qobject_cast<const QListView *>(option.widget);
    if (lv && lv->viewMode() == QListView::ListMode) {
        QStyleOptionViewItem opt(option);
        opt.widget = nullptr;
        size.setHeight(QStyledItemDelegate::sizeHint(opt, index).height());
    }
    return size;
}

bool RenameDelegate::helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option,
                               const QModelIndex &index)
{
    if (!event || !view || event->type() != QEvent::ToolTip || !index.isValid())
        return QStyledItemDelegate::helpEvent(event, view, option, index);

    // Prepend the full name to the tooltip if the name is elided.
    QStyleOptionViewItem opt(option);
    initStyleOption(&opt, index);
    QString tip = index.data(Qt::ToolTipRole).toString();
    if (!opt.text.isEmpty()) {
        const QWidget *widget = opt.widget ? opt.widget : view;
        const QStyle *style = widget->style();
        const QRect textRect = style->subElementRect(QStyle::SE_ItemViewItemText, &opt, widget);
        const int margin = style->pixelMetric(QStyle::PM_FocusFrameHMargin, nullptr, widget) + 1;
        const int textWidth = opt.fontMetrics.horizontalAdvance(opt.text);
        if (textWidth > textRect.width() - 2 * margin)
            tip = tip.isEmpty() ? opt.text : opt.text + QLatin1Char('\n') + tip;
    }
    if (tip.isEmpty()) {
        QToolTip::hideText();
        return true;
    }
    QToolTip::showText(event->globalPos(), tip, view, view->visualRect(index));
    return true;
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

void ItemsView::restoreDragDrop()
{
    setDragEnabled(true);
    setAcceptDrops(true);
    viewport()->setAcceptDrops(true);
}

void ItemsView::setModel(QAbstractItemModel *newModel)
{
    for (const QMetaObject::Connection &c : std::as_const(m_modelConnections))
        disconnect(c);
    m_modelConnections.clear();
    QListView::setModel(newModel);
    invalidateNameWidth();
    if (!newModel)
        return;

    // QListView clears its cached item size and relayouts after these signals itself.
    m_modelConnections << connect(newModel, &QAbstractItemModel::modelReset, this, &ItemsView::invalidateNameWidth);
    m_modelConnections << connect(newModel, &QAbstractItemModel::rowsInserted, this, &ItemsView::invalidateNameWidth);
    m_modelConnections << connect(newModel, &QAbstractItemModel::rowsRemoved, this, &ItemsView::invalidateNameWidth);
    // Renaming emits dataChanged, which does not trigger a relayout in QListView.
    m_modelConnections << connect(newModel, &QAbstractItemModel::dataChanged, this,
            [this](const QModelIndex &, const QModelIndex &, const QList<int> &roles) {
                if (roles.isEmpty() || roles.contains(Qt::DisplayRole)) {
                    invalidateNameWidth();
                    if (viewMode() == ListMode)
                        scheduleDelayedItemsLayout();
                }
            });
}

void ItemsView::invalidateNameWidth()
{
    m_naturalNameWidth = -1;
}

int ItemsView::naturalNameWidth() const
{
    if (m_naturalNameWidth >= 0)
        return m_naturalNameWidth;

    m_naturalNameWidth = 0;
    const QAbstractItemModel *m = model();
    const auto *delegate = qobject_cast<const RenameDelegate *>(itemDelegate());
    if (!m || !delegate)
        return m_naturalNameWidth;

    // Find the longest name by text width only (cheap), then measure that item completely.
    const QModelIndex root = rootIndex();
    const int rows = m->rowCount(root);
    const QFontMetrics fm(font());
    QModelIndex widest;
    int widestText = -1;
    for (int row = 0; row < rows; ++row) {
        const QModelIndex idx = m->index(row, modelColumn(), root);
        const int w = fm.horizontalAdvance(idx.data(Qt::DisplayRole).toString());
        if (w > widestText) {
            widestText = w;
            widest = idx;
        }
    }
    if (widest.isValid()) {
        QStyleOptionViewItem opt;
        initViewItemOption(&opt);
        m_naturalNameWidth = delegate->contentSizeHint(opt, widest).width();
    }
    return m_naturalNameWidth;
}

int ItemsView::maxListColumnWidth() const
{
    return qMax(1, viewport()->width() * 3 / 4);
}

int ItemsView::listColumnWidth() const
{
    m_appliedColumnWidth = qMin(naturalNameWidth(), maxListColumnWidth());
    return m_appliedColumnWidth;
}

void ItemsView::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange)
        invalidateNameWidth();
    QListView::changeEvent(event);
}

void ItemsView::resizeEvent(QResizeEvent *event)
{
    QListView::resizeEvent(event);
    // QListView in top-to-bottom flow only relayouts when the height changes. The column
    // width depends on the viewport width though, so relayout if the limit changes the width.
    if (viewMode() == ListMode && m_appliedColumnWidth >= 0
        && qMin(naturalNameWidth(), maxListColumnWidth()) != m_appliedColumnWidth)
        scheduleDelayedItemsLayout();
}

void ItemsView::contextMenuEvent(QContextMenuEvent *event)
{
    QPoint pos;
    bool onItem = false;
    prepareContextMenu(this, event, pos, onItem);
    event->accept();
    Q_EMIT contextMenuRequested(pos, onItem, event->reason() == QContextMenuEvent::Mouse);
}

// In icon mode QListView treats drags inside the view as repositioning the items
// (free movement). Files are moved by the model instead, so use the plain
// QAbstractItemView behavior as in the details view.
void ItemsView::startDrag(Qt::DropActions supportedActions)
{
    QAbstractItemView::startDrag(supportedActions);
}

void ItemsView::dragMoveEvent(QDragMoveEvent *event)
{
    QAbstractItemView::dragMoveEvent(event);
}

void ItemsView::dropEvent(QDropEvent *event)
{
    QAbstractItemView::dropEvent(event);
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
