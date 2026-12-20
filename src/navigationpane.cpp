// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#include "navigationpane.h"
#include "navigationmodel.h"
#include "statusoverlay.h"

#include <QHBoxLayout>
#include <QToolButton>
#include <QTreeView>
#include <QVBoxLayout>

NavigationPane::NavigationPane(NavigationModel *model, QWidget *parent)
    : QWidget(parent)
    , m_model(model)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);

    // Header: toggles the favorites list.
    m_header = new QToolButton(this);
    m_header->setText(tr("Quick access"));
    m_header->setToolTip(tr("Show/hide Quick access"));
    m_header->setCheckable(true);
    m_header->setChecked(true);
    m_header->setAutoRaise(true);
    m_header->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_header->setArrowType(Qt::DownArrow);
    m_header->setContextMenuPolicy(Qt::CustomContextMenu);
    QFont f = m_header->font();
    f.setBold(true);
    m_header->setFont(f);
    auto *headerRow = new QHBoxLayout;
    headerRow->setContentsMargins(0, 0, 0, 0);
    headerRow->addWidget(m_header);
    headerRow->addStretch(1);
    layout->addLayout(headerRow);

    m_favView = createView();
    m_favView->setRootIsDecorated(false);
    m_favView->setItemsExpandable(false);
    m_favView->setExpandsOnDoubleClick(false);
    m_favView->setIndentation(0);
    m_favView->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_favView->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    layout->addWidget(m_favView);
    m_favOverlay = new StatusOverlay(m_favView);

    m_treeView = createView();
    m_treeView->setIndentation(14);
    layout->addWidget(m_treeView, 1);

    setMinimumWidth(150);
    setupRoots();

    connect(m_header, &QToolButton::toggled, this, [this](bool on) {
        m_header->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
        m_favView->setVisible(on);
    });
    connect(m_header, &QToolButton::customContextMenuRequested, this, [this](const QPoint &pos) {
        Q_EMIT favoritesMenuRequested(m_header->mapToGlobal(pos));
    });

    // The views reset their root index on a model reset; restore both roots afterwards.
    connect(m_model, &QAbstractItemModel::modelReset, this, &NavigationPane::setupRoots);
    connect(m_model, &QAbstractItemModel::rowsInserted, this, &NavigationPane::updateFavoritesHeight);
    connect(m_model, &QAbstractItemModel::rowsRemoved, this, &NavigationPane::updateFavoritesHeight);
}

QTreeView *NavigationPane::createView()
{
    auto *view = new QTreeView(this);
    view->setModel(m_model);
    view->setHeaderHidden(true);
    view->setUniformRowHeights(true);
    view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    view->setContextMenuPolicy(Qt::CustomContextMenu);
    view->setAcceptDrops(true);
    view->setDropIndicatorShown(true);
    view->setDragDropMode(QAbstractItemView::DropOnly);
    view->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    return view;
}

void NavigationPane::setupRoots()
{
    m_favView->setRootIndex(m_model->favoritesIndex());
    m_treeView->setRootIndex(QModelIndex());
    m_treeView->setRowHidden(m_model->favoritesIndex().row(), QModelIndex(), true);
    m_treeView->expand(m_model->computerIndex());
    updateFavoritesHeight();
}

void NavigationPane::updateFavoritesHeight()
{
    const int frame = 2 * m_favView->frameWidth();
    const int rows = m_model->rowCount(m_model->favoritesIndex());
    // Hint only while the list is empty: entries may show up before all of them are known.
    if (rows > 0)
        m_favOverlay->clear();
    else if (m_favoritesLoaded)
        m_favOverlay->showMessage(tr("No pinned folders"));
    else
        m_favOverlay->showLoading(tr("Loading…"));

    int rowHeight = rows > 0 ? m_favView->sizeHintForRow(0) : 0;
    if (rowHeight > 0)
        m_rowHeight = rowHeight;
    else
        rowHeight = m_rowHeight;

    // While the favorites are still loading, keep the height of the last session so
    // the drive tree does not jump once they arrive.
    m_contentHeight = rows * rowHeight + frame;
    if (rows == 0)
        m_contentHeight += m_favOverlay->minimumHeightHint(); // room for the hint text
    if (!m_favoritesLoaded)
        m_contentHeight = qMax(m_contentHeight, m_restoredHeight);

    int h = m_contentHeight;
    // Keep enough room for the drive tree; beyond that the list scrolls.
    if (height() > 0)
        h = qMin(h, qMax(height() / 2, rowHeight * 3 + frame));
    m_favView->setFixedHeight(qMax(h, frame));
}

void NavigationPane::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateFavoritesHeight();
}

void NavigationPane::setRestoredFavoritesHeight(int height)
{
    m_restoredHeight = height;
    updateFavoritesHeight();
}

void NavigationPane::setFavoritesLoaded()
{
    m_favoritesLoaded = true;
    updateFavoritesHeight();
}

QTreeView *NavigationPane::focusedView() const
{
    if (m_favView->hasFocus())
        return m_favView;
    if (m_treeView->hasFocus())
        return m_treeView;
    return nullptr;
}
