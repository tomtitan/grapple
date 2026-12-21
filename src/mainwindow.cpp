// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#include "mainwindow.h"
#include "addressbar.h"
#include "async.h"
#include "directoryreader.h"
#include "fileentry.h"
#include "fileviews.h"
#include "folderwatcher.h"
#include "icons.h"
#include "localization.h"
#include "foldermodel.h"
#include "navigationmodel.h"
#include "navigationpane.h"
#include "pathutil.h"
#include "statusoverlay.h"
#include "thumbnailprovider.h"
#include "windowsintegration.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollBar>
#include <QSettings>
#include <QSlider>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTextBrowser>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeView>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace {

constexpr int kMinIconSize = 32;
constexpr int kMaxIconSize = 256;

// First path component below 'ancestor' on the way to 'path' (used to re-select the
// folder we came from when going up or back).
QString immediateChild(const QString &ancestor, const QString &path)
{
    if (path.isEmpty() || PathUtil::equals(ancestor, path) || !PathUtil::isInside(path, ancestor))
        return QString();
    if (ancestor.isEmpty()) {
        if (path.size() >= 3 && path.at(1) == QLatin1Char(':'))
            return path.left(3);
        return QStringLiteral("/");
    }
    QString base = ancestor;
    if (!base.endsWith(QLatin1Char('/')))
        base += QLatin1Char('/');
    const QString rest = path.mid(base.size());
    const int slash = rest.indexOf(QLatin1Char('/'));
    return PathUtil::join(ancestor, slash < 0 ? rest : rest.left(slash));
}

QString expandEnvironment(QString text)
{
    static const QRegularExpression re(QStringLiteral("%([^%]+)%"));
    const QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    QRegularExpressionMatch m;
    int from = 0;
    while ((m = re.match(text, from)).hasMatch()) {
        const QString value = env.value(m.captured(1));
        if (value.isEmpty()) {
            from = m.capturedEnd();
            continue;
        }
        text.replace(m.capturedStart(), m.capturedLength(), value);
        from = m.capturedStart() + value.size();
    }
    return text;
}

// Name of the virtual location "This PC" on the command line or in the address bar:
// the English and the translated name, plus the German one of earlier versions.
bool isComputerName(const QString &text)
{
    const QString t = text.trimmed();
    for (const QString &name : {QStringLiteral("This PC"), MainWindow::tr("This PC"), QStringLiteral("Dieser PC")}) {
        if (t.compare(name, Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

} // namespace

MainWindow::MainWindow(const QString &startPath, QWidget *parent)
    : QMainWindow(parent)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowIcon(QIcon(QStringLiteral(":/grapple.png")));
    resize(1200, 760);

    m_thumbnails = new ThumbnailProvider(this);
    m_model = new FolderModel(m_thumbnails, this);
    m_model->setOwnerWidget(this);
    m_navModel = new NavigationModel(this);
    m_navModel->setOwnerWidget(this);

    m_watcher = new FolderWatcher(this);
    m_reloadTimer = new QTimer(this);
    m_reloadTimer->setSingleShot(true);
    m_reloadTimer->setInterval(300);
    connect(m_watcher, &FolderWatcher::changed, this, [this]() { m_reloadTimer->start(); });
    connect(m_reloadTimer, &QTimer::timeout, this, &MainWindow::reloadCurrent);

    // Drives come and go (USB, network drives, VPN): update the tree and the current view.
    m_driveTimer = new QTimer(this);
    m_driveTimer->setSingleShot(true);
    m_driveTimer->setInterval(500);
    connect(m_driveTimer, &QTimer::timeout, this, [this]() {
        m_navModel->refreshDrives();
        reloadCurrent(); // "This PC" shows the drives; a folder on a removed drive is left
    });
    m_driveWatch = ShellIntegration::watchDriveChanges(quintptr(winId()));

    m_revealTimer = new QTimer(this);
    m_revealTimer->setSingleShot(true);
    m_revealTimer->setInterval(120);
    connect(m_revealTimer, &QTimer::timeout, this, &MainWindow::revealContent);

    m_treeNavTimer = new QTimer(this);
    m_treeNavTimer->setSingleShot(true);
    m_treeNavTimer->setInterval(120);
    connect(m_treeNavTimer, &QTimer::timeout, this, [this]() {
        if (!m_treeNavSource)
            return;
        const QModelIndex idx = m_treeNavSource->currentIndex();
        if (!idx.isValid())
            return;
        const NavigationModel::Kind kind = m_navModel->kindOf(idx);
        if (kind == NavigationModel::FavoritesSection || kind == NavigationModel::Placeholder)
            return;
        const QString path = kind == NavigationModel::ComputerSection ? QString() : m_navModel->pathOf(idx);
        if (m_hasLocation && PathUtil::equals(path, m_current) && path.isEmpty() == m_current.isEmpty())
            return;
        // A favorite is not part of the drive tree: let navigateTo() sync the tree.
        const bool fromTree = m_treeNavSource == m_navView;
        navigateTo(path, History::Push, fromTree);
        if (fromTree)
            syncFavorites();
    });

    createActions();
    createCentralWidgets();
    createToolBar();
    createMenus();
    createStatusBar();

    connect(m_model, &FolderModel::structureChanged, this, &MainWindow::onStructureChanged);
    connect(m_model, &FolderModel::stateChanged, this, [this]() {
        updateOverlays();
        updateStatus();
    });
    connect(m_model, &FolderModel::loadFinished, this, &MainWindow::onLoadFinished);
    connect(m_model, &FolderModel::reloadReady, this, &MainWindow::onReloadReady);
    connect(m_model, &FolderModel::reloadFailed, this, &MainWindow::onReloadFailed);
    connect(m_model, &FolderModel::errorOccurred, this, [this](const QString &msg) {
        QMessageBox::warning(this, QStringLiteral("Grapple"), msg);
    });
    connect(m_navModel, &NavigationModel::loaded, this, [this](const QString &path) {
        if (path.isEmpty()) {
            // The display names of the drives are known now.
            m_address->refreshLabels();
            updateTitle();
        }
        if (m_treeSyncPending)
            syncTree();
    });

    qApp->installEventFilter(this);

    loadSettings(startPath);
    loadFavorites();
    // Like in Explorer the keyboard starts in the folder content, not in the navigation pane.
    activeView()->setFocus();
}

MainWindow::~MainWindow()
{
    ShellIntegration::unwatchDriveChanges(m_driveWatch);
    qApp->removeEventFilter(this);
}

// ---------------------------------------------------------------------------
// Setup

void MainWindow::createActions()
{
    m_actBack = new QAction(Icons::icon(Icons::Id::Back), tr("&Back"), this);
    m_actBack->setShortcuts({QKeySequence(Qt::ALT | Qt::Key_Left), QKeySequence(Qt::Key_Backspace)});
    connect(m_actBack, &QAction::triggered, this, &MainWindow::goBack);

    m_actForward = new QAction(Icons::icon(Icons::Id::Forward), tr("&Forward"), this);
    m_actForward->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Right));
    connect(m_actForward, &QAction::triggered, this, &MainWindow::goForward);

    m_actUp = new QAction(Icons::icon(Icons::Id::Up), tr("&Up"), this);
    m_actUp->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Up));
    connect(m_actUp, &QAction::triggered, this, &MainWindow::goUp);

    m_actRefresh = new QAction(Icons::icon(Icons::Id::Refresh), tr("&Refresh"), this);
    m_actRefresh->setShortcuts({QKeySequence(Qt::Key_F5), QKeySequence(Qt::CTRL | Qt::Key_R)});
    connect(m_actRefresh, &QAction::triggered, this, [this]() {
        if (m_current.isEmpty())
            m_navModel->refreshDrives();
        reloadCurrent();
        syncTree();
    });

    m_actComputer = new QAction(Icons::icon(Icons::Id::ThisPC), tr("&This PC"), this);
    connect(m_actComputer, &QAction::triggered, this, [this]() { navigateTo(QString()); });

    m_actAddress = new QAction(tr("&Address bar"), this);
    m_actAddress->setShortcuts({QKeySequence(Qt::ALT | Qt::Key_D), QKeySequence(Qt::CTRL | Qt::Key_L), QKeySequence(Qt::Key_F4)});
    connect(m_actAddress, &QAction::triggered, this, [this]() { m_address->startEditing(); });

    m_actNewWindow = new QAction(Icons::icon(Icons::Id::NewWindow), tr("New &window"), this);
    m_actNewWindow->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_N));
    connect(m_actNewWindow, &QAction::triggered, this, [this]() { openNewWindow(m_current); });

    m_actNewFolder = new QAction(Icons::icon(Icons::Id::NewFolder), tr("New &folder"), this);
    m_actNewFolder->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N));
    connect(m_actNewFolder, &QAction::triggered, this, &MainWindow::createNewFolder);

    m_actOpen = new QAction(Icons::icon(Icons::Id::Open), tr("&Open"), this);
    connect(m_actOpen, &QAction::triggered, this, &MainWindow::openSelected);

    m_actProperties = new QAction(Icons::icon(Icons::Id::Properties), tr("P&roperties"), this);
    m_actProperties->setShortcuts({QKeySequence(Qt::ALT | Qt::Key_Return), QKeySequence(Qt::ALT | Qt::Key_Enter)});
    connect(m_actProperties, &QAction::triggered, this, &MainWindow::showPropertiesOfSelection);

    m_actDelete = new QAction(Icons::icon(Icons::Id::Delete), tr("&Delete (Recycle Bin)"), this);
    m_actDelete->setShortcut(QKeySequence::Delete);
    connect(m_actDelete, &QAction::triggered, this, [this]() { deleteSelected(true); });

    m_actDeletePermanent = new QAction(Icons::icon(Icons::Id::DeletePermanently), tr("Delete &permanently"), this);
    m_actDeletePermanent->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_Delete));
    connect(m_actDeletePermanent, &QAction::triggered, this, [this]() { deleteSelected(false); });

    m_actRename = new QAction(Icons::icon(Icons::Id::Rename), tr("Rena&me"), this);
    m_actRename->setShortcut(QKeySequence(Qt::Key_F2));
    connect(m_actRename, &QAction::triggered, this, &MainWindow::renameSelected);

    m_actClose = new QAction(Icons::icon(Icons::Id::Close), tr("&Close"), this);
    m_actClose->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_W));
    connect(m_actClose, &QAction::triggered, this, &QWidget::close);

    m_actCut = new QAction(Icons::icon(Icons::Id::Cut), tr("Cu&t"), this);
    m_actCut->setShortcut(QKeySequence::Cut);
    connect(m_actCut, &QAction::triggered, this, [this]() { copySelected(true); });

    m_actCopy = new QAction(Icons::icon(Icons::Id::Copy), tr("&Copy"), this);
    m_actCopy->setShortcut(QKeySequence::Copy);
    connect(m_actCopy, &QAction::triggered, this, [this]() { copySelected(false); });

    m_actPaste = new QAction(Icons::icon(Icons::Id::Paste), tr("&Paste"), this);
    m_actPaste->setShortcut(QKeySequence::Paste);
    connect(m_actPaste, &QAction::triggered, this, &MainWindow::paste);

    m_actSelectAll = new QAction(Icons::icon(Icons::Id::SelectAll), tr("Select &all"), this);
    m_actSelectAll->setShortcut(QKeySequence::SelectAll);
    connect(m_actSelectAll, &QAction::triggered, this, [this]() { activeView()->selectAll(); activeView()->setFocus(); });

    m_actInvertSelection = new QAction(tr("&Invert selection"), this);
    connect(m_actInvertSelection, &QAction::triggered, this, &MainWindow::invertSelection);

    m_actCopyPath = new QAction(tr("Copy as pat&h"), this);
    m_actCopyPath->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C));
    connect(m_actCopyPath, &QAction::triggered, this, &MainWindow::copyPathToClipboard);

    m_viewGroup = new QActionGroup(this);
    m_viewGroup->setExclusive(true);
    m_actViewList = new QAction(Icons::icon(Icons::Id::ViewList), tr("&List"), m_viewGroup);
    m_actViewList->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_1));
    m_actViewDetails = new QAction(Icons::icon(Icons::Id::ViewDetails), tr("&Details"), m_viewGroup);
    m_actViewDetails->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_2));
    m_actViewIcons = new QAction(Icons::icon(Icons::Id::ViewIcons), tr("&Icons"), m_viewGroup);
    m_actViewIcons->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_3));
    for (QAction *a : {m_actViewList, m_actViewDetails, m_actViewIcons})
        a->setCheckable(true);
    connect(m_actViewList, &QAction::triggered, this, [this]() { setViewMode(ListMode); });
    connect(m_actViewDetails, &QAction::triggered, this, [this]() { setViewMode(DetailsMode); });
    connect(m_actViewIcons, &QAction::triggered, this, [this]() { setViewMode(IconsMode); });

    m_actShowHidden = new QAction(Icons::icon(Icons::Id::HiddenItems), tr("&Hidden items"), this);
    m_actShowHidden->setCheckable(true);
    m_actShowHidden->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_H));
    connect(m_actShowHidden, &QAction::toggled, this, &MainWindow::setShowHidden);

    m_actShowSystem = new QAction(Icons::icon(Icons::Id::SystemFiles), tr("Protected system &files"), this);
    m_actShowSystem->setCheckable(true);
    connect(m_actShowSystem, &QAction::toggled, this, &MainWindow::setShowSystem);

    m_actNavPane = new QAction(Icons::icon(Icons::Id::NavigationPane), tr("&Navigation pane"), this);
    m_actNavPane->setCheckable(true);
    m_actNavPane->setChecked(true);

    m_actReloadFavorites = new QAction(tr("&Reload Quick access"), this);
    connect(m_actReloadFavorites, &QAction::triggered, this, &MainWindow::loadFavorites);

    // Windows integration: text and icon follow the current state (updateWindowsIntegrationActions()).
    m_actStartMenu = new QAction(this);
    connect(m_actStartMenu, &QAction::triggered, this, &MainWindow::toggleStartMenuEntry);
    m_actPinToTaskbar = new QAction(this);
    connect(m_actPinToTaskbar, &QAction::triggered, this, &MainWindow::togglePinToTaskbar);

    // Sorting
    auto *sortGroup = new QActionGroup(this);
    for (int c = 0; c < FolderModel::ColumnCount; ++c) {
        auto *a = new QAction(FolderModel::columnTitle(c), sortGroup);
        a->setCheckable(true);
        connect(a, &QAction::triggered, this, [this, c]() { setSort(c, m_model->sortOrder()); });
        m_sortColumnActions << a;
    }
    auto *orderGroup = new QActionGroup(this);
    m_actSortAsc = new QAction(Icons::icon(Icons::Id::SortAscending), tr("&Ascending"), orderGroup);
    m_actSortDesc = new QAction(Icons::icon(Icons::Id::SortDescending), tr("&Descending"), orderGroup);
    m_actSortAsc->setCheckable(true);
    m_actSortDesc->setCheckable(true);
    connect(m_actSortAsc, &QAction::triggered, this, [this]() { setSort(m_model->sortColumn(), Qt::AscendingOrder); });
    connect(m_actSortDesc, &QAction::triggered, this, [this]() { setSort(m_model->sortColumn(), Qt::DescendingOrder); });
    m_actFoldersFirst = new QAction(Icons::icon(Icons::Id::FoldersFirst), tr("&Folders first"), this);
    m_actFoldersFirst->setCheckable(true);
    m_actFoldersFirst->setChecked(true);
    connect(m_actFoldersFirst, &QAction::toggled, this, [this](bool on) { m_model->setFoldersFirst(on); });

    // Grouping
    auto *groupGroup = new QActionGroup(this);
    auto *none = new QAction(tr("(&None)"), groupGroup);
    none->setCheckable(true);
    connect(none, &QAction::triggered, this, [this]() { setGroupColumn(-1); });
    m_groupActions << none;
    for (int c = 1; c < FolderModel::ColumnCount; ++c) {
        auto *a = new QAction(FolderModel::columnTitle(c), groupGroup);
        a->setCheckable(true);
        connect(a, &QAction::triggered, this, [this, c]() { setGroupColumn(c); });
        m_groupActions << a;
    }

    // Make all shortcuts work regardless of the focused child widget.
    for (QAction *a : findChildren<QAction *>())
        addAction(a);
}

void MainWindow::createCentralWidgets()
{
    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->setChildrenCollapsible(false);

    m_navPane = new NavigationPane(m_navModel, m_splitter);
    m_navView = m_navPane->treeView();
    m_favView = m_navPane->favoritesView();
    for (QTreeView *view : {m_favView, m_navView}) {
        connect(view->selectionModel(), &QItemSelectionModel::currentChanged, this, [this, view]() {
            if (m_syncingTree)
                return;
            m_treeNavSource = view;
            // A favorite is a single click target: no delay for keyboard browsing needed.
            if (view == m_favView)
                m_treeNavTimer->start(0);
            else
                m_treeNavTimer->start(120);
        });
        connect(view, &QTreeView::customContextMenuRequested, this,
                [this, view](const QPoint &pos) { onTreeContextMenu(view, pos); });
    }
    connect(m_navPane, &NavigationPane::favoritesMenuRequested, this, [this](const QPoint &globalPos) {
        QMenu menu(this);
        menu.addAction(m_actReloadFavorites);
        menu.exec(globalPos);
    });
    connect(m_actNavPane, &QAction::toggled, m_navPane, &QWidget::setVisible);

    m_stack = new QStackedWidget(m_splitter);

    m_details = new DetailsView(m_stack);
    m_details->setModel(m_model);
    QHeaderView *header = m_details->header();
    header->resizeSection(FolderModel::NameColumn, 320);
    header->resizeSection(FolderModel::ModifiedColumn, 140);
    header->resizeSection(FolderModel::TypeColumn, 170);
    header->resizeSection(FolderModel::SizeColumn, 100);
    header->resizeSection(FolderModel::CreatedColumn, 140);
    header->resizeSection(FolderModel::AttributesColumn, 70);
    header->setSectionHidden(FolderModel::CreatedColumn, true);
    header->setSectionHidden(FolderModel::AttributesColumn, true);
    header->setSortIndicatorShown(true);
    header->setSortIndicator(FolderModel::NameColumn, Qt::AscendingOrder);
    m_details->setSortingEnabled(true);
    connect(header, &QHeaderView::sortIndicatorChanged, this, [this]() { updateSortGroupActions(); });
    connect(header, &QHeaderView::customContextMenuRequested, this, &MainWindow::showHeaderMenu);
    m_stack->addWidget(m_details);

    m_items = new ItemsView(m_stack);
    m_items->setModel(m_model);
    m_stack->addWidget(m_items);

    m_detailsOverlay = new StatusOverlay(m_details);
    m_itemsOverlay = new StatusOverlay(m_items);

    for (QAbstractItemView *view : {static_cast<QAbstractItemView *>(m_details), static_cast<QAbstractItemView *>(m_items)}) {
        connect(view, &QAbstractItemView::doubleClicked, this, &MainWindow::openIndex);
        connect(view->selectionModel(), &QItemSelectionModel::selectionChanged, this, &MainWindow::updateStatus);
    }
    connect(m_details, &DetailsView::openRequested, this, &MainWindow::openSelected);
    connect(m_items, &ItemsView::openRequested, this, &MainWindow::openSelected);
    connect(m_details, &DetailsView::contextMenuRequested, this, &MainWindow::onViewContextMenu);
    connect(m_items, &ItemsView::contextMenuRequested, this, &MainWindow::onViewContextMenu);
    connect(m_items, &ItemsView::zoomRequested, this, [this](int steps) {
        if (m_viewMode == IconsMode)
            setIconSize(m_iconSize + steps * 16);
    });

    m_splitter->addWidget(m_navPane);
    m_splitter->addWidget(m_stack);
    m_splitter->setStretchFactor(0, 0);
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setSizes({250, 950});
    setCentralWidget(m_splitter);
}

void MainWindow::createToolBar()
{
    QToolBar *tb = addToolBar(tr("Navigation"));
    tb->setObjectName(QStringLiteral("navigationToolBar"));
    tb->setMovable(false);
    tb->setFloatable(false);
    tb->setIconSize(QSize(20, 20));
    tb->setContextMenuPolicy(Qt::PreventContextMenu);
    tb->addAction(m_actBack);
    tb->addAction(m_actForward);
    tb->addAction(m_actUp);

    m_address = new AddressBar(tb);
    m_address->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_address, &AddressBar::navigateRequested, this, &MainWindow::navigateFromAddressBar);
    tb->addWidget(m_address);
    tb->addAction(m_actRefresh);
}

void MainWindow::createMenus()
{
    QMenu *file = menuBar()->addMenu(tr("&File"));
    file->addAction(m_actNewWindow);
    file->addAction(m_actNewFolder);
    file->addSeparator();
    file->addAction(m_actOpen);
    file->addAction(m_actProperties);
    file->addSeparator();
    file->addAction(m_actDelete);
    file->addAction(m_actDeletePermanent);
    file->addAction(m_actRename);
    file->addSeparator();
    file->addAction(m_actClose);

    QMenu *edit = menuBar()->addMenu(tr("&Edit"));
    edit->addAction(m_actCut);
    edit->addAction(m_actCopy);
    edit->addAction(m_actPaste);
    edit->addSeparator();
    edit->addAction(m_actSelectAll);
    edit->addAction(m_actInvertSelection);
    edit->addSeparator();
    edit->addAction(m_actCopyPath);

    m_viewMenu = menuBar()->addMenu(tr("&View"));
    m_viewMenu->addAction(m_actViewList);
    m_viewMenu->addAction(m_actViewDetails);
    m_viewMenu->addAction(m_actViewIcons);
    m_iconSizeMenu = m_viewMenu->addMenu(tr("Icon si&ze"));
    const QList<QPair<QString, int>> sizes = {
        {tr("&Medium (48)"), 48}, {tr("&Large (96)"), 96},
        {tr("&Very large (160)"), 160}, {tr("&Extra large (256)"), 256}};
    for (const auto &s : sizes) {
        const int size = s.second;
        m_iconSizeMenu->addAction(s.first, this, [this, size]() {
            setIconSize(size);
            setViewMode(IconsMode);
        });
    }
    m_viewMenu->addSeparator();
    m_sortMenu = m_viewMenu->addMenu(Icons::icon(Icons::Id::SortBy), tr("&Sort by"));
    for (QAction *a : std::as_const(m_sortColumnActions))
        m_sortMenu->addAction(a);
    m_sortMenu->addSeparator();
    m_sortMenu->addAction(m_actSortAsc);
    m_sortMenu->addAction(m_actSortDesc);
    m_sortMenu->addSeparator();
    m_sortMenu->addAction(m_actFoldersFirst);
    m_groupMenu = m_viewMenu->addMenu(Icons::icon(Icons::Id::GroupBy), tr("&Group by"));
    for (QAction *a : std::as_const(m_groupActions)) {
        m_groupMenu->addAction(a);
        if (a == m_groupActions.first())
            m_groupMenu->addSeparator();
    }
    m_viewMenu->addSeparator();
    m_viewMenu->addAction(m_actShowHidden);
    m_viewMenu->addAction(m_actShowSystem);
    m_viewMenu->addSeparator();
    m_viewMenu->addAction(m_actNavPane);
    m_viewMenu->addAction(m_actRefresh);
    m_viewMenu->addSeparator();
    createLanguageMenu(m_viewMenu->addMenu(Icons::icon(Icons::Id::Language), tr("Lang&uage")));

    QMenu *go = menuBar()->addMenu(tr("&Go"));
    go->addAction(m_actBack);
    go->addAction(m_actForward);
    go->addAction(m_actUp);
    go->addSeparator();
    go->addAction(m_actComputer);
    go->addAction(m_actAddress);
    go->addSeparator();
    go->addAction(m_actReloadFavorites);

    // Commands that integrate Grapple into Windows. Their state can change outside of Grapple
    // (taskbar context menu, Start menu), so it is read each time the menu opens.
    if (WindowsIntegration::isSupported()) {
        QMenu *tools = menuBar()->addMenu(tr("&Tools"));
        tools->addAction(m_actStartMenu);
        tools->addAction(m_actPinToTaskbar);
        connect(tools, &QMenu::aboutToShow, this, &MainWindow::updateWindowsIntegrationActions);
    }

    QMenu *help = menuBar()->addMenu(tr("&Help"));
    help->addAction(Icons::icon(Icons::Id::KeyboardShortcuts), tr("&Keyboard shortcuts"), this, &MainWindow::showShortcutHelp);
    help->addSeparator();
    help->addAction(Icons::icon(Icons::Id::About), tr("&About Grapple"), this, &MainWindow::showAbout);
    help->addAction(Icons::icon(Icons::Id::AboutQt), tr("About &Qt"), qApp, &QApplication::aboutQt);
    help->addAction(Icons::icon(Icons::Id::Licenses), tr("Third-party &licenses"), this, &MainWindow::showThirdPartyLicenses);
}

void MainWindow::createStatusBar()
{
    QStatusBar *sb = statusBar();
    m_statusCount = new QLabel(sb);
    m_statusSelection = new QLabel(sb);
    sb->addWidget(m_statusCount);
    sb->addWidget(m_statusSelection);

    m_zoomSlider = new QSlider(Qt::Horizontal, sb);
    m_zoomSlider->setRange(kMinIconSize, kMaxIconSize);
    m_zoomSlider->setSingleStep(8);
    m_zoomSlider->setPageStep(32);
    m_zoomSlider->setFixedWidth(130);
    m_zoomSlider->setToolTip(tr("Icon size (Ctrl+Mouse wheel)"));
    connect(m_zoomSlider, &QSlider::valueChanged, this, [this](int v) { setIconSize(v); });
    sb->addPermanentWidget(m_zoomSlider);

    auto makeButton = [sb](QAction *a) {
        auto *b = new QToolButton(sb);
        b->setDefaultAction(a);
        b->setAutoRaise(true);
        b->setIconSize(QSize(16, 16));
        sb->addPermanentWidget(b);
        return b;
    };
    m_btnList = makeButton(m_actViewList);
    m_btnDetails = makeButton(m_actViewDetails);
    m_btnIcons = makeButton(m_actViewIcons);
}

void MainWindow::loadSettings(const QString &startPath)
{
    QSettings s;
    restoreGeometry(s.value(QStringLiteral("window/geometry")).toByteArray());
    m_splitter->restoreState(s.value(QStringLiteral("window/splitter")).toByteArray());
    const QByteArray headerState = s.value(QStringLiteral("details/header")).toByteArray();
    if (!headerState.isEmpty())
        m_details->header()->restoreState(headerState);
    m_actNavPane->setChecked(s.value(QStringLiteral("window/navigationPane"), true).toBool());
    m_navPane->setRestoredFavoritesHeight(s.value(QStringLiteral("window/quickAccessHeight"), -1).toInt());

    const bool showHidden = s.value(QStringLiteral("filter/hidden"), false).toBool();
    const bool showSystem = s.value(QStringLiteral("filter/system"), false).toBool();
    m_model->setShowHidden(showHidden);
    m_model->setShowSystem(showSystem);
    m_navModel->setFilters(showHidden, showSystem);
    {
        const QSignalBlocker b1(m_actShowHidden);
        const QSignalBlocker b2(m_actShowSystem);
        m_actShowHidden->setChecked(showHidden);
        m_actShowSystem->setChecked(showSystem);
    }

    const bool foldersFirst = s.value(QStringLiteral("sort/foldersFirst"), true).toBool();
    {
        const QSignalBlocker b(m_actFoldersFirst);
        m_actFoldersFirst->setChecked(foldersFirst);
    }
    m_model->setFoldersFirst(foldersFirst);
    const int sortColumn = qBound(0, s.value(QStringLiteral("sort/column"), 0).toInt(), FolderModel::ColumnCount - 1);
    const Qt::SortOrder sortOrder = s.value(QStringLiteral("sort/descending"), false).toBool() ? Qt::DescendingOrder
                                                                                              : Qt::AscendingOrder;
    setSort(sortColumn, sortOrder);
    m_model->setGroupColumn(s.value(QStringLiteral("group/column"), -1).toInt());

    m_iconSize = qBound(kMinIconSize, s.value(QStringLiteral("view/iconSize"), 96).toInt(), kMaxIconSize);
    {
        const QSignalBlocker b(m_zoomSlider);
        m_zoomSlider->setValue(m_iconSize);
    }
    const int mode = qBound(0, s.value(QStringLiteral("view/mode"), int(DetailsMode)).toInt(), 2);
    setViewMode(ViewMode(mode));

    // Start location: command line > last location > home folder > This PC. Whether a folder
    // exists is found out in the worker thread that reads it; the next candidate is the
    // fallback (see navigateTo()).
    QStringList candidates;
    if (!startPath.isNull())
        candidates << startPath;
    if (s.contains(QStringLiteral("location/last")))
        candidates << s.value(QStringLiteral("location/last")).toString();
    candidates << QDir::homePath();
    QStringList locations;
    for (const QString &c : std::as_const(candidates)) {
        QString p = isComputerName(c) ? QString() : PathUtil::normalize(c);
        // A relative folder on the command line ("Grapple.exe .") refers to the working directory.
        if (!p.isEmpty() && QDir::isRelativePath(p))
            p = PathUtil::normalize(QDir::current().absoluteFilePath(p));
        locations << p;
    }
    locations << QString();
    const QString first = locations.takeFirst();
    navigateTo(first, History::None, false, QString(), locations);
    updateSortGroupActions();
}

void MainWindow::saveSettings()
{
    QSettings s;
    s.setValue(QStringLiteral("window/geometry"), saveGeometry());
    s.setValue(QStringLiteral("window/splitter"), m_splitter->saveState());
    s.setValue(QStringLiteral("window/navigationPane"), m_actNavPane->isChecked());
    s.setValue(QStringLiteral("window/quickAccessHeight"), m_navPane->favoritesHeight());
    s.remove(QStringLiteral("window/quickAccess")); // obsolete: the list is always expanded on start
    s.setValue(QStringLiteral("details/header"), m_details->header()->saveState());
    s.setValue(QStringLiteral("filter/hidden"), m_model->showHidden());
    s.setValue(QStringLiteral("filter/system"), m_model->showSystem());
    s.setValue(QStringLiteral("sort/foldersFirst"), m_model->foldersFirst());
    s.setValue(QStringLiteral("sort/column"), m_model->sortColumn());
    s.setValue(QStringLiteral("sort/descending"), m_model->sortOrder() == Qt::DescendingOrder);
    s.setValue(QStringLiteral("group/column"), m_model->groupColumn());
    s.setValue(QStringLiteral("view/iconSize"), m_iconSize);
    s.setValue(QStringLiteral("view/mode"), int(m_viewMode));
    // The folder to start in next time: the last one that could be read. A folder that is
    // still loading or not available (network drive, VPN) would only delay the next start.
    if (m_hasLastLoaded)
        s.setValue(QStringLiteral("location/last"), m_lastLoaded);
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    saveSettings();
    QMainWindow::closeEvent(event);
}

// ---------------------------------------------------------------------------
// Navigation

void MainWindow::navigateTo(const QString &rawPath, History history, bool fromTree, const QString &selectAfter,
                            const QStringList &fallbacks)
{
    const QString path = PathUtil::normalize(rawPath);
    if (!path.isEmpty() && QDir::isRelativePath(path)) {
        // Internal paths are always absolute (see pathutil.h); never depend on the working directory.
        QMessageBox::warning(this, QStringLiteral("Grapple"),
                             tr("\"%1\" is not available.\n\nThe folder does not exist or the drive "
                                "is not ready.").arg(PathUtil::toNative(path)));
        return;
    }

    const bool changed = !m_hasLocation || !PathUtil::equals(path, m_current) || path.isEmpty() != m_current.isEmpty();
    if (changed && m_hasLocation) {
        switch (history) {
        case History::Push:
            m_backStack << m_current;
            m_forwardStack.clear();
            break;
        case History::Back:
            m_forwardStack << m_current;
            break;
        case History::Forward:
            m_backStack << m_current;
            break;
        case History::None:
            break;
        }
        while (m_backStack.size() > 100)
            m_backStack.removeFirst();
    }
    m_current = path;
    m_hasLocation = true;
    m_fallbacks = fallbacks;
    m_typedPending = false;
    m_pendingSelect = selectAfter;
    m_pendingEdit = false;

    m_address->setPath(path);
    updateTitle();
    m_watcher->watch(QString()); // watched again once the folder has been read

    // The folder is read in a worker thread; the model is empty until the content arrives.
    // A local folder takes a few milliseconds: keep the previous content on screen for that
    // moment instead of flashing an empty view (see revealContent()).
    if (isVisible()) {
        m_stack->setUpdatesEnabled(false);
        m_revealTimer->start();
    }
    m_model->setDirectory(path);

    m_treeSyncPending = false;
    if (!fromTree)
        syncTree();
    updateNavigationActions();
    updateStatus();
}

// The folder requested by navigateTo() has been read (or could not be read).
void MainWindow::onLoadFinished(const QString &path, bool ok, bool driveRestored)
{
    revealContent();
    if (driveRestored && path.size() >= 3)
        m_navModel->refreshDrive(path.left(3));
    if (!ok) {
        if (m_typedPending && m_model->loadNotFound()) {
            revertTypedNavigation(path, m_model->loadIsFile());
            return;
        }
        m_typedPending = false;
        if (!m_fallbacks.isEmpty()) {
            QStringList rest = m_fallbacks;
            const QString next = rest.takeFirst();
            navigateTo(next, History::None, false, QString(), rest);
        }
        // Otherwise the view shows why the folder is not available (updateOverlays()).
        return;
    }
    m_lastLoaded = m_current;
    m_hasLastLoaded = true;
    m_fallbacks.clear();
    m_typedPending = false;
    m_watcher->watch(m_current);
    if (m_refreshTreeOnLoad) {
        m_refreshTreeOnLoad = false;
        m_navModel->refreshFolder(m_current);
    }
    applyPendingSelection();
    m_pendingSelect.clear();
    m_pendingEdit = false;
    updateStatus();
}

void MainWindow::revealContent()
{
    m_revealTimer->stop();
    if (!m_stack->updatesEnabled())
        m_stack->setUpdatesEnabled(true);
}

void MainWindow::applyPendingSelection()
{
    if (m_pendingSelect.isEmpty())
        return;
    const QModelIndex idx = m_model->indexForPath(m_pendingSelect);
    if (!idx.isValid())
        return;
    QAbstractItemView *view = activeView();
    view->selectionModel()->setCurrentIndex(idx, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    view->scrollTo(idx, QAbstractItemView::PositionAtCenter);
    if (m_pendingEdit) {
        view->setFocus();
        view->edit(idx);
    }
    m_pendingSelect.clear();
    m_pendingEdit = false;
}

void MainWindow::updateTitle()
{
    // cachedDisplayName() never asks the shell; the title is updated once the drives are known.
    const QString title = m_current.isEmpty() ? tr("This PC")
                                              : (PathUtil::isRoot(m_current) ? DirectoryReader::cachedDisplayName(m_current)
                                                                             : PathUtil::fileName(m_current));
    setWindowTitle(QStringLiteral("%1 - Grapple").arg(title.isEmpty() ? PathUtil::toNative(m_current) : title));
}

void MainWindow::navigateFromAddressBar(const QString &text)
{
    QString t = text.trimmed();
    if (t.size() >= 2 && t.startsWith(QLatin1Char('"')) && t.endsWith(QLatin1Char('"')))
        t = t.mid(1, t.size() - 2).trimmed();
    // Breadcrumb "This PC" sends an empty path.
    if (t.isEmpty() || isComputerName(t)) {
        navigateTo(QString());
        return;
    }
    t = expandEnvironment(t);
    QString p = PathUtil::normalize(t);
    if (QDir::isRelativePath(p)) {
        // Relative input is resolved against the current folder only. In "This PC" there is
        // none; resolving against the process working directory would open or run files
        // from an unexpected place.
        p = m_current.isEmpty() ? QString() : PathUtil::normalize(PathUtil::join(m_current, p));
    }

    const QString shown = text.trimmed();
    if (p.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Grapple"),
                             tr("\"%1\" was not found. Check the spelling and try again.").arg(shown));
        m_address->setPath(m_current);
        return;
    }
    // Folder, file or nothing? Finding that out may take long on a network drive. Navigate
    // right away, so the view shows that Grapple is working (and a disconnected network drive
    // gets connected); if the path turns out to be no folder, onLoadFinished() undoes the
    // navigation (revertTypedNavigation()) and opens the file or reports the mistake.
    const QStringList backStack = m_backStack;
    const QStringList forwardStack = m_forwardStack;
    const QString previous = m_current;
    navigateTo(p);
    m_typedPending = true;
    m_typedText = shown;
    m_typedPrevious = previous;
    m_typedBackStack = backStack;
    m_typedForwardStack = forwardStack;
}

// The path entered in the address bar is no folder: back to where the user was (without
// reading that folder again), then open the file or say that the path was not found.
void MainWindow::revertTypedNavigation(const QString &path, bool isFile)
{
    const QString shown = m_typedText;
    m_typedPending = false;
    m_backStack = m_typedBackStack;
    m_forwardStack = m_typedForwardStack;
    m_current = m_typedPrevious;
    m_fallbacks.clear();
    m_pendingSelect.clear();
    if (m_model->restorePrevious()) {
        m_address->setPath(m_current);
        updateTitle();
        m_watcher->watch(m_current);
        syncTree();
        updateNavigationActions();
        updateStatus();
        m_model->reload(); // in the background: the content may have changed meanwhile
    } else {
        navigateTo(m_current, History::None);
    }

    if (isFile) {
        openEntry(path, false);
    } else {
        QMessageBox::warning(this, QStringLiteral("Grapple"),
                             tr("\"%1\" was not found. Check the spelling and try again.").arg(shown));
    }
}

void MainWindow::goBack()
{
    if (m_backStack.isEmpty())
        return;
    const QString from = m_current;
    const QString target = m_backStack.takeLast();
    navigateTo(target, History::Back, false, immediateChild(target, from));
}

void MainWindow::goForward()
{
    if (m_forwardStack.isEmpty())
        return;
    const QString from = m_current;
    const QString target = m_forwardStack.takeLast();
    navigateTo(target, History::Forward, false, immediateChild(target, from));
}

void MainWindow::goUp()
{
    if (m_current.isEmpty())
        return;
    const QString from = m_current;
    navigateTo(PathUtil::parentOf(from), History::Push, false, from);
}

void MainWindow::syncTree()
{
    // The tree reads the nodes on the way to the current folder in worker threads. Until
    // all of them are there, the deepest node known so far is selected; the model reports
    // every step (NavigationModel::loaded()) and this function runs again.
    m_syncingTree = true;
    bool complete = true;
    const QModelIndex idx = m_navModel->locate(m_current, &complete);
    m_treeSyncPending = !complete;
    if (idx.isValid()) {
        for (QModelIndex p = idx.parent(); p.isValid(); p = p.parent())
            m_navView->expand(p);
        m_navView->selectionModel()->setCurrentIndex(idx, QItemSelectionModel::ClearAndSelect);
        m_navView->scrollTo(idx);
    } else {
        m_navView->selectionModel()->clear();
    }
    m_syncingTree = false;
    syncFavorites();
}

void MainWindow::syncFavorites()
{
    // Highlight the favorite that matches the current folder, if any.
    m_syncingTree = true;
    const QModelIndex favRoot = m_navModel->favoritesIndex();
    QModelIndex match;
    if (!m_current.isEmpty()) {
        for (int row = 0, n = m_navModel->rowCount(favRoot); row < n; ++row) {
            const QModelIndex idx = m_navModel->index(row, 0, favRoot);
            if (PathUtil::equals(m_navModel->pathOf(idx), m_current)) {
                match = idx;
                break;
            }
        }
    }
    if (match.isValid())
        m_favView->selectionModel()->setCurrentIndex(match, QItemSelectionModel::ClearAndSelect);
    else
        m_favView->selectionModel()->clear();
    m_syncingTree = false;
}

QTreeView *MainWindow::focusedNavView() const
{
    return m_navPane->focusedView();
}

void MainWindow::updateNavigationActions()
{
    m_actBack->setEnabled(!m_backStack.isEmpty());
    m_actForward->setEnabled(!m_forwardStack.isEmpty());
    m_actUp->setEnabled(!m_current.isEmpty());
    const bool inFolder = !m_current.isEmpty();
    m_actNewFolder->setEnabled(inFolder);
    m_actPaste->setEnabled(inFolder || focusedNavView());
}

bool MainWindow::suspendWatcherFor(const QStringList &paths)
{
    // On Windows the watcher keeps a handle on the current folder, which blocks deleting,
    // renaming or moving that folder or one of its parents. Release it for such operations;
    // the next reload re-establishes it.
    if (m_current.isEmpty())
        return false;
    for (const QString &p : paths) {
        if (PathUtil::isInside(m_current, p)) {
            m_watcher->release();
            return true;
        }
    }
    return false;
}

void MainWindow::reloadCurrent()
{
    // Never reset the model while the user is renaming an item.
    if (m_details->isEditing() || m_items->isEditing()) {
        m_reloadTimer->start();
        return;
    }
    // Read in a worker thread; continues in onReloadReady() or onReloadFailed().
    m_model->reload();
}

// The current folder has been read again: replace the content, keep selection and position.
void MainWindow::onReloadReady()
{
    if (m_details->isEditing() || m_items->isEditing()) {
        m_model->discardPendingReload();
        m_reloadTimer->start();
        return;
    }
    QAbstractItemView *view = activeView();
    const QStringList selection = selectedPaths();
    const QString current = view->currentIndex().data(FolderModel::PathRole).toString();
    const int vScroll = view->verticalScrollBar()->value();
    const int hScroll = view->horizontalScrollBar()->value();

    if (!m_model->applyPendingReload())
        return;
    restoreSelection(selection, current);
    view->verticalScrollBar()->setValue(vScroll);
    view->horizontalScrollBar()->setValue(hScroll);
    m_navModel->refreshFolder(m_current);
    if (!m_current.isEmpty() && !PathUtil::equals(m_watcher->path(), m_current))
        m_watcher->watch(m_current);
    applyPendingSelection();
    updateStatus();
}

// The current folder cannot be read any more (deleted, renamed, drive gone):
// go to the nearest parent that still exists.
void MainWindow::onReloadFailed()
{
    if (m_current.isEmpty())
        return;
    QStringList parents;
    for (QString p = PathUtil::parentOf(m_current);; p = PathUtil::parentOf(p)) {
        parents << p;
        if (p.isEmpty())
            break;
    }
    const QString first = parents.takeFirst();
    m_refreshTreeOnLoad = true;
    navigateTo(first, History::None, false, QString(), parents);
}

// Quick Access is read in steps, none of them in the GUI thread:
//  1. At once: the list of the last session (settings), so the pane is usable immediately.
//  2. The folders Explorer shows in Quick Access (pinned and frequently used ones).
//  3. Per folder, in parallel: is it pinned? That may wait for a slow network drive, so the
//     list is updated with every answer instead of waiting for the slowest one.
void MainWindow::loadFavorites()
{
    const quint64 run = ++m_favoritesRun; // answers of an earlier run are ignored
    m_favoriteItems.clear();
    m_favoritePinned.clear();

    if (!m_favoritesShown) {
        const QStringList cached = QSettings().value(QStringLiteral("quickAccess/pinned")).toStringList();
        if (!cached.isEmpty())
            showFavorites(cached, false);
    }

    Async::run(this, []() { return ShellIntegration::quickAccessFolders(); },
               [this, run](const QList<ShellIntegration::QuickAccessItem> &items) {
        if (run != m_favoritesRun)
            return;
        if (items.isEmpty()) {
            loadDefaultFavorites(run);
            return;
        }
        m_favoriteItems = items;
        m_favoritePinned.fill(-1, items.size());
        updateFavorites();
        for (int i = 0; i < items.size(); ++i) {
            const ShellIntegration::QuickAccessItem item = items.at(i);
            Async::run(this, [item]() { return ShellIntegration::isPinnedToQuickAccess(item); },
                       [this, run, i](bool pinned) {
                if (run != m_favoritesRun)
                    return;
                m_favoritePinned[i] = pinned ? 1 : 0;
                updateFavorites();
            });
        }
    });
}

// Shows what is known so far about the Quick Access items of the current run.
void MainWindow::updateFavorites()
{
    const bool complete = !m_favoritePinned.contains(-1);
    if (complete) {
        QStringList pinned;
        QStringList all;
        QList<ShellIntegration::QuickAccessItem> pinnedItems;
        for (int i = 0; i < m_favoriteItems.size(); ++i) {
            all << m_favoriteItems.at(i).path;
            if (m_favoritePinned.at(i) == 1) {
                pinned << m_favoriteItems.at(i).path;
                pinnedItems << m_favoriteItems.at(i);
            }
        }
        ShellIntegration::setQuickAccessPinned(pinnedItems);
        // Pin state could not be determined -> show everything from Quick Access.
        const QStringList list = pinned.isEmpty() ? all : pinned;
        QSettings().setValue(QStringLiteral("quickAccess/pinned"), list);
        showFavorites(list, true);
        return;
    }
    // Not all answers are there yet: pinned folders, plus the ones still unanswered that
    // have been shown so far (they most likely still are pinned).
    const QStringList shown = m_navModel->favorites();
    QStringList list;
    for (int i = 0; i < m_favoriteItems.size(); ++i) {
        const QString &path = m_favoriteItems.at(i).path;
        const int state = m_favoritePinned.at(i);
        if (state == 1 || (state == -1 && shown.contains(path)))
            list << path;
    }
    showFavorites(list, false);
}

// Fallback when Quick Access cannot be read: Explorer's default pins.
void MainWindow::loadDefaultFavorites(quint64 run)
{
    Async::run(this, []() {
        QStringList list;
        const QList<QStandardPaths::StandardLocation> defaults = {
            QStandardPaths::DesktopLocation, QStandardPaths::DownloadLocation, QStandardPaths::DocumentsLocation,
            QStandardPaths::PicturesLocation, QStandardPaths::MusicLocation, QStandardPaths::MoviesLocation};
        for (auto loc : defaults) {
            const QString p = PathUtil::normalize(QStandardPaths::writableLocation(loc));
            if (!p.isEmpty() && QFileInfo(p).isDir() && !list.contains(p))
                list << p;
        }
        return list;
    }, [this, run](const QStringList &list) {
        if (run == m_favoritesRun)
            showFavorites(list, true);
    });
}

void MainWindow::showFavorites(const QStringList &paths, bool complete)
{
    m_favoritesShown = true;
    m_syncingTree = true;
    m_navModel->setFavorites(paths);
    if (complete)
        m_navPane->setFavoritesLoaded();
    m_syncingTree = false;
    syncFavorites();
}

// ---------------------------------------------------------------------------
// Views

QAbstractItemView *MainWindow::activeView() const
{
    if (m_viewMode == DetailsMode)
        return m_details;
    return m_items;
}

void MainWindow::setViewMode(ViewMode mode)
{
    const QStringList selection = selectedPaths();
    const QString current = activeView()->currentIndex().data(FolderModel::PathRole).toString();
    const bool hadFocus = activeView()->hasFocus();

    m_viewMode = mode;
    m_model->setGroupingEnabled(mode == DetailsMode);
    applyIconSizeToView();
    m_stack->setCurrentWidget(mode == DetailsMode ? static_cast<QWidget *>(m_details) : static_cast<QWidget *>(m_items));
    restoreSelection(selection, current);
    if (hadFocus)
        activeView()->setFocus();

    m_actViewList->setChecked(mode == ListMode);
    m_actViewDetails->setChecked(mode == DetailsMode);
    m_actViewIcons->setChecked(mode == IconsMode);
    m_zoomSlider->setVisible(mode == IconsMode);
    m_groupMenu->setEnabled(mode == DetailsMode);
    onStructureChanged();
}

void MainWindow::setIconSize(int size)
{
    size = qBound(kMinIconSize, size, kMaxIconSize);
    m_iconSize = size;
    {
        const QSignalBlocker b(m_zoomSlider);
        m_zoomSlider->setValue(size);
    }
    if (m_viewMode == IconsMode)
        applyIconSizeToView();
}

void MainWindow::applyIconSizeToView()
{
    switch (m_viewMode) {
    case ListMode:
        m_items->setViewMode(QListView::ListMode);
        m_items->setFlow(QListView::TopToBottom);
        m_items->setWrapping(true);
        m_items->setMovement(QListView::Static);
        m_items->setIconSize(QSize(16, 16));
        m_items->setGridSize(QSize());
        m_items->setSpacing(0);
        m_items->setWordWrap(false);
        m_items->setTextElideMode(Qt::ElideRight);
        m_model->setThumbnailSize(0);
        m_model->setIconSize(16);
        break;
    case IconsMode: {
        m_items->setViewMode(QListView::IconMode);
        m_items->setFlow(QListView::LeftToRight);
        m_items->setWrapping(true);
        m_items->setMovement(QListView::Static);
        m_items->setResizeMode(QListView::Adjust);
        m_items->setIconSize(QSize(m_iconSize, m_iconSize));
        const int lineHeight = m_items->fontMetrics().height();
        const int width = qMax(m_iconSize + 24, 96);
        m_items->setGridSize(QSize(width, m_iconSize + 2 * lineHeight + 14));
        m_items->setSpacing(0);
        m_items->setWordWrap(true);
        m_items->setTextElideMode(Qt::ElideRight);
        m_model->setThumbnailSize(m_iconSize >= 48 ? m_iconSize : 0);
        m_model->setIconSize(m_iconSize);
        break;
    }
    case DetailsMode:
        m_model->setThumbnailSize(0);
        m_model->setIconSize(16);
        break;
    }
    m_items->restoreDragDrop();
}

void MainWindow::onStructureChanged()
{
    const bool grouped = m_model->isGrouped();
    m_details->setRootIsDecorated(grouped);
    m_details->setUniformRowHeights(!grouped);
    if (grouped) {
        const int groups = m_model->rowCount();
        for (int r = 0; r < groups; ++r)
            m_details->setFirstColumnSpanned(r, QModelIndex(), true);
        m_details->expandAll();
    }
    updateOverlays();
    updateStatus();
}

QList<const FileEntry *> MainWindow::selectedEntries() const
{
    QList<const FileEntry *> result;
    QAbstractItemView *view = activeView();
    if (!view->selectionModel())
        return result;
    QSet<const FileEntry *> seen;
    const QModelIndexList indexes = view->selectionModel()->selectedIndexes();
    for (const QModelIndex &idx : indexes) {
        if (idx.column() != 0)
            continue;
        const FileEntry *e = m_model->entry(idx);
        if (e && !seen.contains(e)) {
            seen.insert(e);
            result << e;
        }
    }
    return result;
}

QStringList MainWindow::selectedPaths() const
{
    QStringList paths;
    for (const FileEntry *e : selectedEntries())
        paths << e->path;
    return paths;
}

void MainWindow::restoreSelection(const QStringList &paths, const QString &current)
{
    QAbstractItemView *view = activeView();
    QItemSelection selection;
    for (const QString &p : paths) {
        const QModelIndex idx = m_model->indexForPath(p);
        if (idx.isValid())
            selection.select(idx, idx.siblingAtColumn(FolderModel::ColumnCount - 1));
    }
    view->selectionModel()->select(selection, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    const QModelIndex cur = m_model->indexForPath(current);
    if (cur.isValid()) {
        view->selectionModel()->setCurrentIndex(cur, QItemSelectionModel::NoUpdate);
        view->scrollTo(cur);
    }
}

void MainWindow::updateStatus()
{
    if (!m_statusCount)
        return;
    const int count = m_model->visibleCount();
    if (m_model->state() == FolderModel::State::Loading)
        m_statusCount->setText(tr("Loading…"));
    else
        m_statusCount->setText(tr("%n item(s)", nullptr, count));

    const QList<const FileEntry *> sel = selectedEntries();
    if (sel.isEmpty()) {
        m_statusSelection->clear();
    } else {
        qint64 bytes = 0;
        bool onlyFiles = true;
        for (const FileEntry *e : sel) {
            if (e->isDir)
                onlyFiles = false;
            else
                bytes += qMax<qint64>(0, e->size);
        }
        QString text = tr("%n item(s) selected", nullptr, int(sel.size()));
        if (onlyFiles)
            text += QStringLiteral(", %1").arg(QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat));
        m_statusSelection->setText(QStringLiteral("  |  ") + text);
    }
}

// Hint in the (empty) views: loading, the reason why the folder cannot be shown, or "empty".
void MainWindow::updateOverlays()
{
    if (!m_detailsOverlay)
        return;
    QString text;
    bool loading = false;
    switch (m_model->state()) {
    case FolderModel::State::Idle:
        break;
    case FolderModel::State::Loading:
        loading = true;
        break;
    case FolderModel::State::Failed:
        if (m_model->loadNotFound()) {
            text = tr("\"%1\" is not available.\n\nThe folder does not exist or the drive "
                      "is not ready.").arg(PathUtil::toNative(m_model->directory()));
        } else {
            text = tr("\"%1\" is not accessible.\n\n%2")
                       .arg(PathUtil::toNative(m_model->directory()), m_model->loadError());
        }
        break;
    case FolderModel::State::Ready:
        if (m_model->visibleCount() == 0)
            text = tr("This folder is empty.");
        break;
    }
    for (StatusOverlay *overlay : {m_detailsOverlay, m_itemsOverlay}) {
        if (loading)
            overlay->showLoading(tr("Loading…"));
        else if (text.isEmpty())
            overlay->clear();
        else
            overlay->showMessage(text);
    }
}

void MainWindow::updateSortGroupActions()
{
    const int col = m_model->sortColumn();
    for (int c = 0; c < m_sortColumnActions.size(); ++c)
        m_sortColumnActions.at(c)->setChecked(c == col);
    m_actSortAsc->setChecked(m_model->sortOrder() == Qt::AscendingOrder);
    m_actSortDesc->setChecked(m_model->sortOrder() == Qt::DescendingOrder);
    const int group = m_model->groupColumn();
    for (int i = 0; i < m_groupActions.size(); ++i)
        m_groupActions.at(i)->setChecked(i == 0 ? group < 0 : group == i);
}

void MainWindow::setSort(int column, Qt::SortOrder order)
{
    // The header forwards the change to FolderModel::sort().
    m_details->header()->setSortIndicator(column, order);
    if (m_model->sortColumn() != column || m_model->sortOrder() != order)
        m_model->sort(column, order);
    updateSortGroupActions();
}

void MainWindow::setGroupColumn(int column)
{
    const QStringList selection = selectedPaths();
    const QString current = activeView()->currentIndex().data(FolderModel::PathRole).toString();
    m_model->setGroupColumn(column);
    restoreSelection(selection, current);
    updateSortGroupActions();
}

void MainWindow::setShowHidden(bool on)
{
    const QStringList selection = selectedPaths();
    m_model->setShowHidden(on);
    m_navModel->setFilters(m_model->showHidden(), m_model->showSystem());
    restoreSelection(selection, QString());
    syncTree();
    {
        const QSignalBlocker b(m_actShowHidden);
        m_actShowHidden->setChecked(on);
    }
}

void MainWindow::setShowSystem(bool on)
{
    const QStringList selection = selectedPaths();
    m_model->setShowSystem(on);
    m_navModel->setFilters(m_model->showHidden(), m_model->showSystem());
    restoreSelection(selection, QString());
    syncTree();
    {
        const QSignalBlocker b(m_actShowSystem);
        m_actShowSystem->setChecked(on);
    }
}

// ---------------------------------------------------------------------------
// Actions

QStringList MainWindow::actionTargets() const
{
    if (const QTreeView *navView = focusedNavView()) {
        const QModelIndex idx = navView->currentIndex();
        const NavigationModel::Kind kind = m_navModel->kindOf(idx);
        if (idx.isValid() && (kind == NavigationModel::Folder || kind == NavigationModel::Favorite
                              || kind == NavigationModel::Drive))
            return {m_navModel->pathOf(idx)};
        return {};
    }
    return selectedPaths();
}

void MainWindow::openSelected()
{
    const QList<const FileEntry *> entries = selectedEntries();
    if (entries.isEmpty())
        return;
    QString firstDir;
    QStringList files;
    for (const FileEntry *e : entries) {
        if (e->isDir) {
            if (firstDir.isEmpty())
                firstDir = e->path;
        } else {
            files << e->path;
        }
    }
    if (!files.isEmpty()) {
        for (const QString &f : std::as_const(files))
            openEntry(f, false);
    } else if (!firstDir.isEmpty()) {
        navigateTo(firstDir);
    }
}

void MainWindow::openIndex(const QModelIndex &index)
{
    if (!index.isValid())
        return;
    if (index.data(FolderModel::IsGroupRole).toBool()) {
        const QModelIndex group = index.siblingAtColumn(0);
        m_details->setExpanded(group, !m_details->isExpanded(group));
        return;
    }
    const FileEntry *e = m_model->entry(index);
    if (e)
        openEntry(e->path, e->isDir);
}

void MainWindow::openEntry(const QString &path, bool isDir)
{
    if (isDir) {
        navigateTo(path);
        return;
    }
#ifdef Q_OS_WIN
    // Shortcuts (.lnk) to folders are opened inside Grapple. Resolving the shortcut and
    // looking at its target may block (network): do it in a worker thread.
    if (path.endsWith(QLatin1String(".lnk"), Qt::CaseInsensitive)) {
        Async::run(this, [path]() {
            const QFileInfo fi(path);
            const QString target = fi.isShortcut() ? fi.symLinkTarget() : QString();
            return (!target.isEmpty() && QFileInfo(target).isDir()) ? target : QString();
        }, [this, path](const QString &folder) {
            if (folder.isEmpty())
                launchFile(path);
            else
                navigateTo(folder);
        });
        return;
    }
#endif
    launchFile(path);
}

// Opens a file with its associated application. The shell reads from the file before it
// starts the application, so this runs in a worker thread as well.
void MainWindow::launchFile(const QString &path)
{
    const quintptr window = quintptr(winId());
    Async::run(this, [window, path]() {
        QString error;
        const bool ok = ShellIntegration::openFile(window, path, &error);
        return std::make_pair(ok, error);
    }, [this, path](const std::pair<bool, QString> &result) {
        if (!result.first) {
            QMessageBox::warning(this, QStringLiteral("Grapple"),
                                 tr("\"%1\" could not be opened.\n\n%2")
                                     .arg(PathUtil::fileName(path), result.second));
        }
    });
}

void MainWindow::deleteSelected(bool toRecycleBin)
{
    QStringList paths;
    for (const QString &p : actionTargets()) {
        if (!PathUtil::isRoot(p))
            paths << p;
    }
    if (paths.isEmpty())
        return;
    suspendWatcherFor(paths);
    ShellIntegration::deleteItems(this, paths, toRecycleBin);
    m_reloadTimer->start();
}

void MainWindow::renameSelected()
{
    if (focusedNavView() || m_current.isEmpty())
        return;
    QAbstractItemView *view = activeView();
    QModelIndex idx = view->currentIndex();
    if (!idx.isValid() || !view->selectionModel()->isSelected(idx)) {
        const QModelIndexList sel = view->selectionModel()->selectedIndexes();
        idx = sel.isEmpty() ? QModelIndex() : sel.first();
    }
    if (!idx.isValid() || !m_model->entry(idx))
        return;
    idx = idx.siblingAtColumn(FolderModel::NameColumn);
    view->setCurrentIndex(idx);
    view->scrollTo(idx);
    view->edit(idx);
}

void MainWindow::copySelected(bool cut)
{
    const QStringList paths = actionTargets();
    if (!paths.isEmpty())
        ShellIntegration::setClipboardFiles(paths, cut);
}

void MainWindow::paste()
{
    bool cut = false;
    const QStringList paths = ShellIntegration::clipboardFiles(&cut);
    if (paths.isEmpty())
        return;
    QString target = m_current;
    if (focusedNavView()) {
        const QStringList t = actionTargets();
        target = t.isEmpty() ? QString() : t.first();
    }
    if (target.isEmpty())
        return;
    if (cut)
        suspendWatcherFor(paths);
    const bool ok = ShellIntegration::copyItems(this, paths, target, cut);
    if (ok && cut)
        QGuiApplication::clipboard()->clear();
    m_reloadTimer->start();
}

void MainWindow::createNewFolder()
{
    if (m_current.isEmpty())
        return;
    const QString folder = m_current;
    const QString base = tr("New folder");
    // Finding a free name and creating the folder touches the file system: worker thread.
    Async::run(this, [folder, base]() {
        QString name = base;
        for (int n = 2; QFileInfo::exists(PathUtil::join(folder, name)); ++n)
            name = QStringLiteral("%1 (%2)").arg(base).arg(n);
        return QDir(folder).mkdir(name) ? PathUtil::join(folder, name) : QString();
    }, [this, folder](const QString &created) {
        if (created.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("Grapple"),
                                 tr("The folder could not be created.\nYou may not have permission to write to "
                                    "\"%1\".").arg(PathUtil::toNative(folder)));
            return;
        }
        if (!PathUtil::equals(folder, m_current))
            return; // the user has moved on meanwhile
        // Select the new folder and start renaming it as soon as the reload shows it.
        m_pendingSelect = created;
        m_pendingEdit = true;
        m_model->reload();
    });
}

void MainWindow::showPropertiesOfSelection()
{
    QStringList paths = actionTargets();
    if (paths.isEmpty() && !m_current.isEmpty())
        paths << m_current;
    ShellIntegration::showProperties(this, paths);
}

void MainWindow::copyPathToClipboard()
{
    QStringList paths = actionTargets();
    if (paths.isEmpty() && !m_current.isEmpty())
        paths << m_current;
    if (paths.isEmpty())
        return;
    QStringList quoted;
    for (const QString &p : std::as_const(paths))
        quoted << QStringLiteral("\"%1\"").arg(PathUtil::toNative(p));
    QGuiApplication::clipboard()->setText(quoted.join(QStringLiteral("\r\n")));
}

void MainWindow::openNewWindow(const QString &path)
{
    QStringList args;
    args << (path.isEmpty() ? QStringLiteral("This PC") : PathUtil::toNative(path)); // language independent
    QProcess::startDetached(QCoreApplication::applicationFilePath(), args);
}

void MainWindow::invertSelection()
{
    QAbstractItemView *view = activeView();
    QItemSelection all;
    const int lastCol = FolderModel::ColumnCount - 1;
    if (m_model->isGrouped()) {
        for (int g = 0; g < m_model->rowCount(); ++g) {
            const QModelIndex parent = m_model->index(g, 0);
            const int n = m_model->rowCount(parent);
            if (n > 0)
                all.select(m_model->index(0, 0, parent), m_model->index(n - 1, lastCol, parent));
        }
    } else if (m_model->rowCount() > 0) {
        all.select(m_model->index(0, 0), m_model->index(m_model->rowCount() - 1, lastCol));
    }
    view->selectionModel()->select(all, QItemSelectionModel::Toggle | QItemSelectionModel::Rows);
    view->setFocus();
}

// ---------------------------------------------------------------------------
// Context menus

void MainWindow::onViewContextMenu(const QPoint &globalPos, bool onItem, bool byMouse)
{
    using ShellIntegration::ContextMenuResult;
    updateStatus();
    if (onItem) {
        const QStringList paths = selectedPaths();
        if (paths.isEmpty())
            return;
        const bool canRename = !m_current.isEmpty();
        const bool suspended = suspendWatcherFor(paths);
        const ContextMenuResult r = ShellIntegration::showItemMenu(this, paths, globalPos, byMouse, canRename);
        if (suspended)
            m_reloadTimer->start();
        if (r.kind == ContextMenuResult::Unsupported)
            showFallbackItemMenu(globalPos);
        else
            handleMenuResult(r, paths);
        return;
    }
    const ContextMenuResult r = ShellIntegration::showBackgroundMenu(this, m_current, globalPos, byMouse,
                                                                     backgroundMenuEntries());
    if (r.kind == ContextMenuResult::Unsupported)
        showFallbackBackgroundMenu(globalPos);
    else
        handleMenuResult(r, QStringList());
}

void MainWindow::onTreeContextMenu(QTreeView *view, const QPoint &pos)
{
    using ShellIntegration::ContextMenuResult;
    const QModelIndex idx = view->indexAt(pos);
    const QPoint globalPos = view->viewport()->mapToGlobal(pos);
    if (!idx.isValid()) {
        if (view == m_favView) {
            QMenu menu(this);
            menu.addAction(m_actReloadFavorites);
            menu.exec(globalPos);
        }
        return;
    }
    const NavigationModel::Kind kind = m_navModel->kindOf(idx);
    if (kind == NavigationModel::Placeholder)
        return;
    if (kind == NavigationModel::FavoritesSection || kind == NavigationModel::ComputerSection) {
        QMenu menu(this);
        if (kind == NavigationModel::FavoritesSection)
            menu.addAction(m_actReloadFavorites);
        else
            menu.addAction(tr("&Open"), this, [this]() { navigateTo(QString()); });
        menu.exec(globalPos);
        return;
    }
    const QString path = m_navModel->pathOf(idx);
    const bool suspended = suspendWatcherFor({path});
    const ContextMenuResult r = ShellIntegration::showItemMenu(this, {path}, globalPos, true, false);
    if (suspended)
        m_reloadTimer->start();
    if (r.kind == ContextMenuResult::Unsupported) {
        QMenu menu(this);
        menu.addAction(tr("&Open"), this, [this, path]() { navigateTo(path); });
        menu.addAction(tr("Open in new &window"), this, [this, path]() { openNewWindow(path); });
        menu.addSeparator();
        menu.addAction(tr("P&roperties"), this, [this, path]() { ShellIntegration::showProperties(this, {path}); });
        menu.exec(globalPos);
        return;
    }
    handleMenuResult(r, {path});
}

void MainWindow::handleMenuResult(const ShellIntegration::ContextMenuResult &result, const QStringList &paths)
{
    using ShellIntegration::ContextMenuResult;
    switch (result.kind) {
    case ContextMenuResult::Rename:
        renameSelected();
        break;
    case ContextMenuResult::Navigate:
        if (!paths.isEmpty())
            navigateTo(paths.first());
        break;
    case ContextMenuResult::NewWindow:
        if (!paths.isEmpty())
            openNewWindow(paths.first());
        break;
    case ContextMenuResult::Extra:
        handleExtraMenuId(result.extraId);
        break;
    case ContextMenuResult::Executed: {
        const QString verb = result.verb.toLower();
        if (verb.contains(QLatin1String("pintohome")) || verb.contains(QLatin1String("unpinfromhome"))
            || verb.contains(QLatin1String("pintoquickaccess")))
            QTimer::singleShot(500, this, &MainWindow::loadFavorites);
        m_reloadTimer->start();
        break;
    }
    default:
        break;
    }
}

QList<ShellIntegration::MenuEntry> MainWindow::backgroundMenuEntries() const
{
    using ME = ShellIntegration::MenuEntry;
    const QList<ME> view = {
        ME::action(ExViewIcons, tr("&Icons"), m_viewMode == IconsMode),
        ME::action(ExViewList, tr("&List"), m_viewMode == ListMode),
        ME::action(ExViewDetails, tr("&Details"), m_viewMode == DetailsMode),
    };
    QList<ME> sort;
    for (int c = 0; c < FolderModel::ColumnCount; ++c)
        sort << ME::action(ExSortBase + c, FolderModel::columnTitle(c), m_model->sortColumn() == c);
    sort << ME::sep()
         << ME::action(ExSortAsc, tr("&Ascending"), m_model->sortOrder() == Qt::AscendingOrder)
         << ME::action(ExSortDesc, tr("&Descending"), m_model->sortOrder() == Qt::DescendingOrder)
         << ME::sep()
         << ME::action(ExFoldersFirst, tr("&Folders first"), m_model->foldersFirst());
    QList<ME> group;
    group << ME::action(ExGroupNone, tr("(&None)"), m_model->groupColumn() < 0) << ME::sep();
    for (int c = 1; c < FolderModel::ColumnCount; ++c)
        group << ME::action(ExGroupBase + c, FolderModel::columnTitle(c), m_model->groupColumn() == c);

    ME groupMenu = ME::submenu(tr("&Group by"), group);
    groupMenu.enabled = (m_viewMode == DetailsMode);

    // Native menus show the shortcut after a tab, in the key names translated by Qt.
    const auto withShortcut = [](const QAction *a) {
        return a->text() + QLatin1Char('\t') + a->shortcut().toString(QKeySequence::NativeText);
    };
    return {
        ME::submenu(tr("&View"), view),
        ME::submenu(tr("&Sort by"), sort),
        groupMenu,
        ME::action(ExRefresh, withShortcut(m_actRefresh)),
        ME::sep(),
        ME::action(ExNewFolder, withShortcut(m_actNewFolder), false, !m_current.isEmpty()),
    };
}

void MainWindow::handleExtraMenuId(int id)
{
    if (id == ExViewList)
        setViewMode(ListMode);
    else if (id == ExViewDetails)
        setViewMode(DetailsMode);
    else if (id == ExViewIcons)
        setViewMode(IconsMode);
    else if (id >= ExSortBase && id < ExSortBase + FolderModel::ColumnCount)
        setSort(id - ExSortBase, m_model->sortOrder());
    else if (id == ExSortAsc)
        setSort(m_model->sortColumn(), Qt::AscendingOrder);
    else if (id == ExSortDesc)
        setSort(m_model->sortColumn(), Qt::DescendingOrder);
    else if (id == ExFoldersFirst)
        m_actFoldersFirst->setChecked(!m_actFoldersFirst->isChecked());
    else if (id == ExGroupNone)
        setGroupColumn(-1);
    else if (id > ExGroupBase && id < ExGroupBase + FolderModel::ColumnCount)
        setGroupColumn(id - ExGroupBase);
    else if (id == ExRefresh)
        m_actRefresh->trigger();
    else if (id == ExNewFolder)
        createNewFolder();
    else if (id == ExPaste)
        paste();
}

void MainWindow::showFallbackItemMenu(const QPoint &globalPos)
{
    QMenu menu(this);
    menu.addAction(m_actOpen);
    menu.addSeparator();
    menu.addAction(m_actCut);
    menu.addAction(m_actCopy);
    menu.addAction(m_actCopyPath);
    menu.addSeparator();
    menu.addAction(m_actDelete);
    menu.addAction(m_actDeletePermanent);
    menu.addAction(m_actRename);
    menu.addSeparator();
    menu.addAction(m_actProperties);
    menu.exec(globalPos);
}

void MainWindow::showFallbackBackgroundMenu(const QPoint &globalPos)
{
    QMenu menu(this);
    QMenu *view = menu.addMenu(tr("&View"));
    view->addAction(m_actViewIcons);
    view->addAction(m_actViewList);
    view->addAction(m_actViewDetails);
    menu.addMenu(m_sortMenu);
    menu.addMenu(m_groupMenu);
    menu.addAction(m_actRefresh);
    menu.addSeparator();
    menu.addAction(m_actPaste);
    menu.addAction(m_actNewFolder);
    menu.addSeparator();
    menu.addAction(m_actProperties);
    menu.exec(globalPos);
}

void MainWindow::showHeaderMenu(const QPoint &pos)
{
    QHeaderView *header = m_details->header();
    QMenu menu(this);
    for (int c = 1; c < FolderModel::ColumnCount; ++c) {
        QAction *a = menu.addAction(FolderModel::columnTitle(c));
        a->setCheckable(true);
        a->setChecked(!header->isSectionHidden(c));
        connect(a, &QAction::toggled, header, [header, c](bool on) { header->setSectionHidden(c, !on); });
    }
    menu.exec(header->viewport()->mapToGlobal(pos));
}

// ---------------------------------------------------------------------------
// Misc

bool MainWindow::nativeEvent(const QByteArray &eventType, void *message, qintptr *result)
{
#ifdef Q_OS_WIN
    if (eventType == "windows_generic_MSG") {
        if (ShellIntegration::handleNativeMenuMessage(message, result))
            return true;
        // A drive was added or removed: several messages may arrive for one change.
        if (ShellIntegration::isDriveChangeMessage(message))
            m_driveTimer->start();
    }
#endif
    return QMainWindow::nativeEvent(eventType, message, result);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    // Mouse buttons 4/5 navigate back/forward like in Explorer.
    if (event->type() == QEvent::MouseButtonPress && watched->isWidgetType()) {
        auto *w = static_cast<QWidget *>(watched);
        if (w->window() == this) {
            const auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::BackButton) {
                goBack();
                return true;
            }
            if (me->button() == Qt::ForwardButton) {
                goForward();
                return true;
            }
        }
    }
    if (event->type() == QEvent::FocusIn && (watched == m_navView || watched == m_favView))
        updateNavigationActions();
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::showShortcutHelp()
{
    // Key names come from QKeySequence, so they appear like in the menus (translated by Qt).
    const auto keys = [](const QList<QKeySequence> &sequences, const QString &separator = QStringLiteral(", ")) {
        QStringList parts;
        for (const QKeySequence &k : sequences)
            parts << k.toString(QKeySequence::NativeText);
        return parts.join(separator);
    };
    const QString slash = QStringLiteral(" / ");
    const QList<QPair<QString, QString>> rows = {
        {keys({QKeySequence(Qt::Key_Return)}) + QStringLiteral(", ") + tr("Double-click"), tr("Open, or go to folder")},
        {keys(m_actBack->shortcuts()), tr("Back")},
        {keys(m_actForward->shortcuts()), tr("Forward")},
        {keys(m_actUp->shortcuts()), tr("Parent folder")},
        {keys(m_actAddress->shortcuts()), tr("Edit address bar")},
        {keys(m_actRefresh->shortcuts()), tr("Refresh")},
        {keys(m_actRename->shortcuts()), tr("Rename")},
        {keys(m_actDelete->shortcuts()), tr("Move to Recycle Bin")},
        {keys(m_actDeletePermanent->shortcuts()), tr("Delete permanently (bypassing the Recycle Bin)")},
        {keys({m_actCut->shortcut(), m_actCopy->shortcut(), m_actPaste->shortcut()}, slash), tr("Cut / Copy / Paste")},
        {keys(m_actCopyPath->shortcuts()), tr("Copy as path")},
        {keys({m_actSelectAll->shortcut()}), tr("Select all")},
        {keys(m_actNewFolder->shortcuts()), tr("New folder")},
        {keys(m_actNewWindow->shortcuts()), tr("New window")},
        {keys(m_actClose->shortcuts()), tr("Close window")},
        {keys({m_actProperties->shortcut()}), tr("Properties")},
        {keys({m_actViewList->shortcut(), m_actViewDetails->shortcut(), m_actViewIcons->shortcut()}, slash),
         tr("List / Details / Icons view")},
        {tr("Ctrl+Mouse wheel"), tr("Change icon size (Icons view)")},
        {keys(m_actShowHidden->shortcuts()), tr("Show/hide hidden items")},
        {tr("Mouse buttons 4/5"), tr("Back / Forward")},
    };
    QString text = QStringLiteral("<table cellspacing='4'>");
    for (const auto &row : rows)
        text += QStringLiteral("<tr><td><b>%1</b></td><td>%2</td></tr>").arg(row.first.toHtmlEscaped(),
                                                                          row.second.toHtmlEscaped());
    text += QStringLiteral("</table>");
    QMessageBox::information(this, tr("Keyboard shortcuts"), text);
}

void MainWindow::showAbout()
{
    QMessageBox::about(this, tr("About Grapple"),
                       QStringLiteral("<h3>Grapple %1</h3>"
                                      "<p>%2</p>"
                                      "<p>%3<br>"
                                      "<a href=\"https://github.com/tomtitan/grapple\">"
                                      "github.com/tomtitan/grapple</a></p>"
                                      "<p>%4</p>"
                                      "<p>Copyright &copy; 2026 Thomas Pinske.<br>%5</p>"
                                      "<p>%6<br>%7</p>")
                           .arg(QStringLiteral(GRAPPLE_VERSION),
                                tr("A lean file manager in the style of Windows Explorer."),
                                tr("Project page and bug reports:"),
                                tr("Built with Qt<sup>®</sup> %1.").arg(QString::fromLatin1(qVersion())),
                                tr("Released under the MIT License."),
                                tr("Qt is used under the GNU LGPL v3 (see “Help › About Qt”)."),
                                tr("Icons: Fluent UI System Icons, © Microsoft Corporation, "
                                   "MIT License (see “Help › Third-party licenses”).")));
}

void MainWindow::showThirdPartyLicenses()
{
    // The notices are embedded from THIRD_PARTY_NOTICES.md, so they ship with every copy of the EXE.
    QFile file(QStringLiteral(":/licenses/THIRD_PARTY_NOTICES.md"));
    QString text;
    if (file.open(QIODevice::ReadOnly | QIODevice::Text))
        text = QString::fromUtf8(file.readAll());

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Third-party licenses"));
    auto *layout = new QVBoxLayout(&dlg);
    auto *browser = new QTextBrowser(&dlg);
    browser->setOpenExternalLinks(true);
    browser->setMarkdown(text);
    layout->addWidget(browser);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    layout->addWidget(buttons);
    dlg.resize(QSize(640, 560).boundedTo(screen()->availableSize() * 0.9));
    dlg.exec();
}

// ---------------------------------------------------------------------------
// Windows integration (menu "Tools")

void MainWindow::updateWindowsIntegrationActions()
{
    const bool inStartMenu = WindowsIntegration::isInStartMenu();
    m_actStartMenu->setText(inStartMenu ? tr("Remove from &Start menu") : tr("Add to &Start menu"));
    m_actStartMenu->setIcon(Icons::icon(inStartMenu ? Icons::Id::RemoveFromStartMenu : Icons::Id::AddToStartMenu));

    const bool pinned = WindowsIntegration::isPinnedToTaskbar();
    m_actPinToTaskbar->setText(pinned ? tr("Un&pin from taskbar") : tr("&Pin to taskbar"));
    m_actPinToTaskbar->setIcon(Icons::icon(pinned ? Icons::Id::UnpinFromTaskbar : Icons::Id::PinToTaskbar));
}

void MainWindow::toggleStartMenuEntry()
{
    const bool add = !WindowsIntegration::isInStartMenu();
    if (!WindowsIntegration::setInStartMenu(add)) {
        QMessageBox::warning(this, QStringLiteral("Grapple"),
                             add ? tr("Grapple could not be added to the Start menu.")
                                 : tr("Grapple could not be removed from the Start menu."));
    }
    updateWindowsIntegrationActions();
}

void MainWindow::togglePinToTaskbar()
{
    if (WindowsIntegration::isPinnedToTaskbar()) {
        if (!WindowsIntegration::unpinFromTaskbar()) {
            QMessageBox::warning(this, QStringLiteral("Grapple"),
                                 tr("Grapple could not be unpinned from the taskbar.\n\n"
                                    "Right-click the Grapple button on the taskbar and choose \"Unpin from taskbar\"."));
        }
        updateWindowsIntegrationActions();
        return;
    }

    // Windows asks the user to confirm; the result arrives asynchronously. Windows only allows
    // this for an unpackaged program with a Start menu entry (separate command, not added here).
    if (WindowsIntegration::canRequestPinToTaskbar()
        && WindowsIntegration::requestPinToTaskbar(this, [this](bool) { updateWindowsIntegrationActions(); }))
        return;

    // No TaskbarManager prompt possible (no Start menu entry, older Windows, group policy, ...):
    // try the undocumented way, else explain the remedies.
    if (!WindowsIntegration::pinToTaskbarDirectly()) {
        const QString manual = tr("Right-click the Grapple button on the taskbar and choose \"Pin to taskbar\".");
        const QString text = WindowsIntegration::isInStartMenu()
            // Windows needs a few seconds to recognize a newly added Start menu entry.
            ? tr("Windows does not let Grapple pin itself to the taskbar at the moment. If Grapple has just been "
                 "added to the Start menu, wait a few seconds and try again.") + QStringLiteral("\n\n") + manual
            : tr("Windows only lets Grapple pin itself to the taskbar if it has an entry in the Start menu. "
                 "Choose \"Add to Start menu\" in the Tools menu and try again.\n\n"
                 "Alternatively: %1").arg(manual);
        QMessageBox::information(this, QStringLiteral("Grapple"), text);
    }
    updateWindowsIntegrationActions();
}

// ---------------------------------------------------------------------------
// Language

void MainWindow::createLanguageMenu(QMenu *menu)
{
    const QList<Localization::Language> languages = Localization::availableLanguages();
    QString configured = Localization::configuredLanguage();
    if (std::none_of(languages.cbegin(), languages.cend(),
                     [&](const Localization::Language &l) { return l.code == configured; }))
        configured.clear(); // no longer shipped: automatic mode is in effect

    auto *group = new QActionGroup(menu);
    const auto add = [&](const QString &text, const QString &code) {
        QAction *a = menu->addAction(text);
        a->setCheckable(true);
        a->setChecked(code == configured);
        group->addAction(a);
        connect(a, &QAction::triggered, this, [this, code]() { changeLanguage(code); });
    };
    add(tr("&Automatic (%1)").arg(Localization::nativeName(Localization::systemLanguage())), QString());
    menu->addSeparator();
    // Native names, so that everybody finds their language regardless of the current one.
    for (const Localization::Language &l : languages)
        add(l.name, l.code);
}

void MainWindow::changeLanguage(const QString &code)
{
    if (code == Localization::configuredLanguage())
        return;
    Localization::setConfiguredLanguage(code);
    const QString previous = Localization::currentLanguage();
    Localization::apply();
    if (Localization::currentLanguage() == previous)
        return; // e.g. "Automatic" resolves to the language already in use

    // All texts are set while the window is built: replace it by a new one in the same state
    // (settings, folder, history). The old window deletes itself on close.
    saveSettings();
    auto *window = new MainWindow(m_current);
    window->takeHistory(*this);
    window->show();
    close();
}

void MainWindow::takeHistory(const MainWindow &other)
{
    m_backStack = other.m_backStack;
    m_forwardStack = other.m_forwardStack;
    updateNavigationActions();
}
