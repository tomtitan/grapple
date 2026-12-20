// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#pragma once

#include <QWidget>

class NavigationModel;
class QToolButton;
class StatusOverlay;
class QTreeView;

// Left pane: a collapsible "Quick access" list on top (height fits its content, so it is
// reachable without scrolling) and the "This PC" tree below. While the favorites are being
// read, the list shows a "Loading…" hint; if there are none, it says so. Both views share one
// NavigationModel; the favorites view shows the children of the favorites section as a
// flat list, the tree view hides the favorites section.
class NavigationPane : public QWidget
{
    Q_OBJECT
public:
    explicit NavigationPane(NavigationModel *model, QWidget *parent = nullptr);

    QTreeView *favoritesView() const { return m_favView; }
    QTreeView *treeView() const { return m_treeView; }

    // Height of the favorites list needed for all its entries (without the cap that
    // keeps room for the drive tree). Saved on exit and restored on the next start.
    int favoritesHeight() const { return m_contentHeight; }

    // Height to keep while the favorites are still being loaded (< 0 = none).
    void setRestoredFavoritesHeight(int height);

    // Called once all favorites are known: from now on the height follows the entries, and an
    // empty list says so instead of "Loading…".
    void setFavoritesLoaded();

    // The view of this pane that has the keyboard focus, or nullptr.
    QTreeView *focusedView() const;

Q_SIGNALS:
    void favoritesMenuRequested(const QPoint &globalPos);

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    void setupRoots();
    void updateFavoritesHeight();
    QTreeView *createView();

    NavigationModel *m_model = nullptr;
    QToolButton *m_header = nullptr;
    QTreeView *m_favView = nullptr;
    QTreeView *m_treeView = nullptr;
    StatusOverlay *m_favOverlay = nullptr;
    int m_restoredHeight = -1;
    int m_contentHeight = 0;
    int m_rowHeight = 0;
    bool m_favoritesLoaded = false;
};
