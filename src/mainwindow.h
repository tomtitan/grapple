// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#pragma once

#include "shellintegration.h"

#include <QMainWindow>
#include <QPointer>
#include <QStringList>

class AddressBar;
class DetailsView;
class FolderModel;
class FolderWatcher;
class ItemsView;
class NavigationModel;
class NavigationPane;
class QAbstractItemView;
class QAction;
class QActionGroup;
class QLabel;
class QMenu;
class QSlider;
class QSplitter;
class QStackedWidget;
class QTimer;
class QToolButton;
class QTreeView;
class StatusOverlay;
class ThumbnailProvider;
struct FileEntry;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(const QString &startPath = QString(), QWidget *parent = nullptr);
    ~MainWindow() override;

    enum ViewMode { ListMode = 0, DetailsMode = 1, IconsMode = 2 };

protected:
    bool nativeEvent(const QByteArray &eventType, void *message, qintptr *result) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private:
    enum class History { Push, Back, Forward, None };
    enum ExtraMenuId {
        ExViewList = 100, ExViewDetails, ExViewIcons,
        ExSortBase = 200, ExSortAsc = 220, ExSortDesc, ExFoldersFirst,
        ExGroupNone = 300, ExGroupBase = 300,
        ExRefresh = 400, ExNewFolder, ExPaste
    };

    // Setup
    void createActions();
    void createMenus();
    void createToolBar();
    void createCentralWidgets();
    void createStatusBar();
    void loadSettings(const QString &startPath);
    void takeHistory(const MainWindow &other);
    void saveSettings();

    // Navigation
    // Switches to 'path' at once; the content follows when the folder has been read in a
    // worker thread (onLoadFinished()). If it cannot be read, the view shows the reason, or,
    // if 'fallbacks' are given, the first of them that can be read is shown instead.
    void navigateTo(const QString &path, History history = History::Push, bool fromTree = false,
                    const QString &selectAfter = QString(), const QStringList &fallbacks = QStringList());
    void onLoadFinished(const QString &path, bool ok, bool driveRestored);
    void onReloadReady();
    void onReloadFailed();
    void applyPendingSelection();
    void revealContent();
    void updateTitle();
    void navigateFromAddressBar(const QString &text);
    void revertTypedNavigation(const QString &path, bool isFile);
    void goBack();
    void goForward();
    void goUp();
    void syncTree();
    void syncFavorites();
    void updateNavigationActions();
    void launchFile(const QString &path);
    bool suspendWatcherFor(const QStringList &paths);
    void reloadCurrent();
    void loadFavorites();
    void updateFavorites();
    void loadDefaultFavorites(quint64 run);
    void showFavorites(const QStringList &paths, bool complete);

    // Views
    QAbstractItemView *activeView() const;
    void setViewMode(ViewMode mode);
    void setIconSize(int size);
    void applyIconSizeToView();
    void onStructureChanged();
    QStringList selectedPaths() const;
    QList<const FileEntry *> selectedEntries() const;
    void restoreSelection(const QStringList &paths, const QString &current);
    void updateStatus();
    void updateOverlays();
    void updateSortGroupActions();
    void setSort(int column, Qt::SortOrder order);
    void setGroupColumn(int column);
    void setShowHidden(bool on);
    void setShowSystem(bool on);

    // Actions
    QStringList actionTargets() const; // selection in view or folder in tree (depending on focus)
    void openSelected();
    void openIndex(const QModelIndex &index);
    void openEntry(const QString &path, bool isDir);
    void deleteSelected(bool toRecycleBin);
    void renameSelected();
    void copySelected(bool cut);
    void paste();
    void createNewFolder();
    void showPropertiesOfSelection();
    void copyPathToClipboard();
    void openNewWindow(const QString &path);
    void invertSelection();

    // Context menus
    void onViewContextMenu(const QPoint &globalPos, bool onItem, bool byMouse);
    void onTreeContextMenu(QTreeView *view, const QPoint &pos);
    QTreeView *focusedNavView() const;
    void handleMenuResult(const ShellIntegration::ContextMenuResult &result, const QStringList &paths);
    QList<ShellIntegration::MenuEntry> backgroundMenuEntries() const;
    void handleExtraMenuId(int id);
    void showFallbackItemMenu(const QPoint &globalPos);
    void showFallbackBackgroundMenu(const QPoint &globalPos);
    void showHeaderMenu(const QPoint &pos);

    void showShortcutHelp();
    void showAbout();
    void showThirdPartyLicenses();

    // Language
    void createLanguageMenu(QMenu *menu);
    void changeLanguage(const QString &code);

    // Windows integration (menu "Tools")
    void updateWindowsIntegrationActions();
    void toggleStartMenuEntry();
    void togglePinToTaskbar();

    // Data
    ThumbnailProvider *m_thumbnails = nullptr;
    FolderModel *m_model = nullptr;
    NavigationModel *m_navModel = nullptr;

    // Widgets
    AddressBar *m_address = nullptr;
    QSplitter *m_splitter = nullptr;
    NavigationPane *m_navPane = nullptr;
    QTreeView *m_navView = nullptr; // "This PC" tree
    QTreeView *m_favView = nullptr; // "Quick access" list
    QTreeView *m_treeNavSource = nullptr; // view whose current item m_treeNavTimer follows
    QStackedWidget *m_stack = nullptr;
    DetailsView *m_details = nullptr;
    ItemsView *m_items = nullptr;
    QLabel *m_statusCount = nullptr;
    QLabel *m_statusSelection = nullptr;
    QSlider *m_zoomSlider = nullptr;
    QToolButton *m_btnList = nullptr;
    QToolButton *m_btnDetails = nullptr;
    QToolButton *m_btnIcons = nullptr;

    StatusOverlay *m_detailsOverlay = nullptr; // "Loading…", "This folder is empty." or an error
    StatusOverlay *m_itemsOverlay = nullptr;

    FolderWatcher *m_watcher = nullptr;
    QTimer *m_reloadTimer = nullptr;
    QTimer *m_driveTimer = nullptr;  // debounces drive change notifications
    quint32 m_driveWatch = 0;        // ShellIntegration::watchDriveChanges()
    QTimer *m_treeNavTimer = nullptr;
    QTimer *m_revealTimer = nullptr; // see navigateTo()

    // State
    QString m_current;
    QStringList m_backStack;
    QStringList m_forwardStack;
    ViewMode m_viewMode = DetailsMode;
    int m_iconSize = 96;
    bool m_syncingTree = false;
    bool m_hasLocation = false;
    bool m_treeSyncPending = false;  // the tree is still loading nodes on the way to m_current
    quint64 m_favoritesRun = 0;      // see loadFavorites()
    bool m_favoritesShown = false;
    QList<ShellIntegration::QuickAccessItem> m_favoriteItems;
    QList<int> m_favoritePinned;     // per item: -1 = not answered yet, 0 = no, 1 = pinned
    bool m_refreshTreeOnLoad = false;
    QStringList m_fallbacks;         // locations to try if m_current cannot be read
    bool m_hasLastLoaded = false;    // a folder has been read in this window
    QString m_lastLoaded;            // ... the most recent one ("" = This PC), saved as start folder
    bool m_typedPending = false;     // navigation from the address bar, not yet known to be a folder
    QString m_typedText;             // ... what the user entered
    QString m_typedPrevious;         // ... and the state to return to if it is none
    QStringList m_typedBackStack;
    QStringList m_typedForwardStack;
    QString m_pendingSelect;         // item to select once it shows up in the model
    bool m_pendingEdit = false;      // ... and to rename (new folder)

    // Actions
    QAction *m_actBack = nullptr;
    QAction *m_actForward = nullptr;
    QAction *m_actUp = nullptr;
    QAction *m_actRefresh = nullptr;
    QAction *m_actComputer = nullptr;
    QAction *m_actAddress = nullptr;
    QAction *m_actNewWindow = nullptr;
    QAction *m_actNewFolder = nullptr;
    QAction *m_actOpen = nullptr;
    QAction *m_actProperties = nullptr;
    QAction *m_actDelete = nullptr;
    QAction *m_actDeletePermanent = nullptr;
    QAction *m_actRename = nullptr;
    QAction *m_actClose = nullptr;
    QAction *m_actCut = nullptr;
    QAction *m_actCopy = nullptr;
    QAction *m_actPaste = nullptr;
    QAction *m_actSelectAll = nullptr;
    QAction *m_actInvertSelection = nullptr;
    QAction *m_actCopyPath = nullptr;
    QAction *m_actViewList = nullptr;
    QAction *m_actViewDetails = nullptr;
    QAction *m_actViewIcons = nullptr;
    QActionGroup *m_viewGroup = nullptr;
    QAction *m_actShowHidden = nullptr;
    QAction *m_actShowSystem = nullptr;
    QAction *m_actNavPane = nullptr;
    QAction *m_actReloadFavorites = nullptr;
    QAction *m_actStartMenu = nullptr;
    QAction *m_actPinToTaskbar = nullptr;
    QList<QAction *> m_sortColumnActions;
    QAction *m_actSortAsc = nullptr;
    QAction *m_actSortDesc = nullptr;
    QAction *m_actFoldersFirst = nullptr;
    QList<QAction *> m_groupActions; // index 0 = none, else column
    QMenu *m_sortMenu = nullptr;
    QMenu *m_groupMenu = nullptr;
    QMenu *m_viewMenu = nullptr;
    QMenu *m_iconSizeMenu = nullptr;
};
