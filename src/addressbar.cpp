// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#include "addressbar.h"
#include "async.h"
#include "directoryreader.h"
#include "iconloader.h"
#include "pathutil.h"
#include "shellintegration.h"

#include <QAbstractItemView>
#include <QCompleter>
#include <QFileIconProvider>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPointer>
#include <QStackedLayout>
#include <QStringListModel>
#include <QStyleOptionFrame>
#include <QToolButton>

#include <algorithm>

namespace {

const char *const kArrowStyle =
    "QToolButton { padding: 0px 2px; }"
    "QToolButton::menu-indicator { image: none; width: 0px; }";

QIcon folderIcon()
{
    static QFileIconProvider provider;
    static const QIcon icon = provider.icon(QFileIconProvider::Folder);
    return icon;
}

} // namespace

AddressBar::AddressBar(QWidget *parent)
    : QWidget(parent)
{
    setAutoFillBackground(true);
    setBackgroundRole(QPalette::Base);
    setCursor(Qt::IBeamCursor);

    m_stack = new QStackedLayout(this);
    m_stack->setContentsMargins(2, 2, 2, 2);

    m_crumbWidget = new QWidget(this);
    m_crumbWidget->setCursor(Qt::ArrowCursor);
    m_crumbLayout = new QHBoxLayout(m_crumbWidget);
    m_crumbLayout->setContentsMargins(0, 0, 0, 0);
    m_crumbLayout->setSpacing(0);
    m_stack->addWidget(m_crumbWidget);

    m_edit = new QLineEdit(this);
    m_edit->setFrame(false);
    m_edit->installEventFilter(this);
    m_stack->addWidget(m_edit);

    // Completion: the sub folders of the folder typed so far, read in a worker thread.
    m_completionModel = new QStringListModel(this);
    m_completer = new QCompleter(m_completionModel, this);
    m_completer->setCaseSensitivity(PathUtil::caseSensitivity());
    m_completer->setCompletionMode(QCompleter::PopupCompletion);
    m_edit->setCompleter(m_completer);
    connect(m_edit, &QLineEdit::textEdited, this, &AddressBar::updateCompletions);

    connect(m_edit, &QLineEdit::returnPressed, this, [this]() {
        const QString text = m_edit->text();
        stopEditing();
        Q_EMIT navigateRequested(text);
    });

    m_stack->setCurrentWidget(m_crumbWidget);
}

QSize AddressBar::sizeHint() const
{
    const QSize s = m_edit->sizeHint();
    return QSize(400, s.height() + 8);
}

void AddressBar::setPath(const QString &path)
{
    m_path = path;
    rebuildCrumbs();
    if (m_stack->currentWidget() == m_edit && !m_edit->hasFocus())
        stopEditing();
}

void AddressBar::startEditing()
{
    m_hasCompletionFolder = false; // read the candidates again: the folder may have changed
    m_edit->setText(m_path.isEmpty() ? tr("This PC") : PathUtil::toNative(m_path));
    updateCompletions(m_edit->text());
    m_stack->setCurrentWidget(m_edit);
    m_edit->setFocus(Qt::ShortcutFocusReason);
    m_edit->selectAll();
}

void AddressBar::stopEditing()
{
    m_stack->setCurrentWidget(m_crumbWidget);
}

bool AddressBar::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_edit) {
        if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
            stopEditing();
            return true;
        }
        if (event->type() == QEvent::FocusOut) {
            const QCompleter *c = m_edit->completer();
            if (!(c && c->popup() && c->popup()->isVisible()))
                stopEditing();
        }
    }
    return QWidget::eventFilter(watched, event);
}

void AddressBar::mousePressEvent(QMouseEvent *event)
{
    // Click on the free area behind the breadcrumbs -> edit the path as text.
    if (m_stack->currentWidget() == m_crumbWidget) {
        startEditing();
        return;
    }
    QWidget::mousePressEvent(event);
}

void AddressBar::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    fitCrumbs();
}

void AddressBar::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    QStyleOptionFrame opt;
    opt.initFrom(this);
    opt.rect = rect();
    opt.lineWidth = style()->pixelMetric(QStyle::PM_DefaultFrameWidth, &opt, this);
    opt.midLineWidth = 0;
    opt.state |= QStyle::State_Sunken;
    style()->drawPrimitive(QStyle::PE_PanelLineEdit, &opt, &p, this);
}

namespace {

// Entry of a sub folder menu, prepared in a worker thread.
struct MenuItem
{
    QString path;
    QString text;
    QList<QImage> icon; // drives only
    bool offline = false;
};

QList<MenuItem> readMenuItems(const QString &folder)
{
    QList<MenuItem> items;
    if (folder.isEmpty()) {
        const FileEntryList drives = DirectoryReader::drives();
        for (const FileEntry &d : drives) {
            MenuItem item;
            item.path = d.path;
            item.text = d.displayName;
            item.offline = d.isOffline;
            // Do not probe a disconnected network drive: it may block until a timeout.
            if (!d.isOffline)
                item.icon = IconLoader::loadImages(d.path, {16});
            items << item;
        }
        return items;
    }
    const QStringList names = DirectoryReader::subfolderNames(folder, false, false);
    for (const QString &name : names) {
        MenuItem item;
        item.path = PathUtil::join(folder, name);
        item.text = name;
        items << item;
    }
    return items;
}

} // namespace

void AddressBar::fillSubfolderMenu(QMenu *menu, const QString &folder)
{
    // The menu opens at once with a hint; the entries replace it when the folder has been read.
    menu->clear();
    menu->addAction(tr("Loading…"))->setEnabled(false);

    const quint64 request = ++m_menuRequest;
    QPointer<QMenu> guard(menu);
    Async::run(this, [folder]() { return readMenuItems(folder); },
               [this, guard, request](const QList<MenuItem> &items) {
        if (!guard || request != m_menuRequest)
            return; // the breadcrumbs have been rebuilt or another menu has been opened
        QMenu *menu = guard;
        menu->clear();
        if (items.isEmpty()) {
            menu->addAction(tr("(No subfolders)"))->setEnabled(false);
            return;
        }
        for (const MenuItem &item : items) {
            QIcon icon = folderIcon();
            if (item.offline)
                icon = ShellIntegration::disconnectedDriveIcon();
            else if (!item.icon.isEmpty())
                icon = IconLoader::toIcon(item.icon);
            QString text = item.text;
            QAction *a = menu->addAction(icon, text.replace(QLatin1Char('&'), QLatin1String("&&")));
            const QString target = item.path;
            connect(a, &QAction::triggered, this, [this, target]() { Q_EMIT navigateRequested(target); });
        }
    });
}

void AddressBar::updateCompletions(const QString &text)
{
    // Folder part of the text typed so far: "C:\Users\Pub" -> "C:/Users/". Without a
    // separator the drives are offered.
    const QString typed = QDir::fromNativeSeparators(text.trimmed());
    const int slash = typed.lastIndexOf(QLatin1Char('/'));
    QString folder;
    if (slash >= 0) {
        // "\\server" and "\\server\share" are no folders that could be listed.
        if (typed.startsWith(QLatin1String("//")) && typed.count(QLatin1Char('/')) < 4)
            return;
        folder = PathUtil::normalize(typed.left(slash + 1));
        if (folder.isEmpty() || QDir::isRelativePath(folder))
            return;
    }
    if (m_hasCompletionFolder && PathUtil::equals(folder, m_completionFolder))
        return;
    m_completionFolder = folder;
    m_hasCompletionFolder = true;

    Async::run(this, [folder]() {
        QStringList candidates;
        if (folder.isEmpty()) {
            const FileEntryList drives = DirectoryReader::drives();
            for (const FileEntry &d : drives)
                candidates << PathUtil::toNative(d.path);
            return candidates;
        }
        const QStringList names = DirectoryReader::subfolderNames(folder, false, false);
        for (const QString &name : names)
            candidates << PathUtil::toNative(PathUtil::join(folder, name));
        return candidates;
    }, [this, folder](const QStringList &candidates) {
        if (!PathUtil::equals(folder, m_completionFolder))
            return; // the user has typed on meanwhile
        m_completionModel->setStringList(candidates);
        // Offer the new candidates for what has been typed in the meantime.
        if (m_edit->hasFocus() && !candidates.isEmpty() && !m_edit->text().isEmpty()
            && m_edit->selectedText().isEmpty()) {
            m_completer->setCompletionPrefix(m_edit->text());
            if (m_completer->completionCount() > 0)
                m_completer->complete();
        }
    });
}

QToolButton *AddressBar::makeArrow(const QString &folder)
{
    auto *arrow = new QToolButton(m_crumbWidget);
    arrow->setText(QString(QChar(0x203A))); // ›
    arrow->setAutoRaise(true);
    arrow->setPopupMode(QToolButton::InstantPopup);
    arrow->setStyleSheet(QLatin1String(kArrowStyle));
    arrow->setFocusPolicy(Qt::NoFocus);
    auto *menu = new QMenu(arrow);
    connect(menu, &QMenu::aboutToShow, this, [this, menu, folder]() { fillSubfolderMenu(menu, folder); });
    arrow->setMenu(menu);
    return arrow;
}

void AddressBar::rebuildCrumbs()
{
    // Remove old widgets.
    while (QLayoutItem *item = m_crumbLayout->takeAt(0)) {
        if (QWidget *w = item->widget()) {
            // Hide at once: the deletion is deferred and does not happen while a dialog is open.
            w->hide();
            w->deleteLater();
        }
        delete item;
    }
    m_crumbs.clear();

    m_overflow = new QToolButton(m_crumbWidget);
    m_overflow->setText(QString(QChar(0x00AB))); // «
    m_overflow->setAutoRaise(true);
    m_overflow->setPopupMode(QToolButton::InstantPopup);
    m_overflow->setStyleSheet(QLatin1String(kArrowStyle));
    m_overflow->setFocusPolicy(Qt::NoFocus);
    m_overflow->setMenu(new QMenu(m_overflow));
    m_overflow->hide();
    m_crumbLayout->addWidget(m_overflow);

    // Build (path, label) pairs: "This PC" > drive > folders...
    QList<QPair<QString, QString>> parts;
    parts.append({QString(), tr("This PC")});
    if (!m_path.isEmpty()) {
        QString root;
        if (m_path.size() >= 3 && m_path.at(1) == QLatin1Char(':'))
            root = m_path.left(3);
        else if (m_path.startsWith(QLatin1Char('/')) && !m_path.startsWith(QLatin1String("//")))
            root = QStringLiteral("/");

        if (root.isEmpty()) {
            parts.append({m_path, PathUtil::toNative(m_path)}); // UNC or unknown -> single crumb
        } else {
            // Never ask the shell here: that blocks for a drive that does not answer.
            parts.append({root, DirectoryReader::cachedDisplayName(root)});
            QString current = root;
            const QStringList segments = m_path.mid(root.size()).split(QLatin1Char('/'), Qt::SkipEmptyParts);
            for (const QString &s : segments) {
                current = PathUtil::join(current, s);
                parts.append({current, s});
            }
        }
    }

    for (const auto &part : std::as_const(parts)) {
        Crumb c;
        c.path = part.first;
        c.button = new QToolButton(m_crumbWidget);
        c.button->setText(QString(part.second).replace(QLatin1Char('&'), QLatin1String("&&")));
        c.button->setAutoRaise(true);
        c.button->setFocusPolicy(Qt::NoFocus);
        c.button->setToolButtonStyle(Qt::ToolButtonTextOnly);
        const QString target = part.first;
        connect(c.button, &QToolButton::clicked, this, [this, target]() { Q_EMIT navigateRequested(target); });
        c.arrow = makeArrow(part.first);
        m_crumbLayout->addWidget(c.button);
        m_crumbLayout->addWidget(c.arrow);
        m_crumbs.append(c);
    }
    m_crumbLayout->addStretch(1);
    fitCrumbs();
}

void AddressBar::fitCrumbs()
{
    if (m_crumbs.isEmpty() || !m_overflow)
        return;
    const int available = width() - 40; // keep some free space for clicking into the text field
    int total = 0;
    for (const Crumb &c : std::as_const(m_crumbs)) {
        c.button->show();
        c.arrow->show();
        total += c.button->sizeHint().width() + c.arrow->sizeHint().width();
    }
    int hidden = 0;
    const int overflowWidth = m_overflow->sizeHint().width();
    while (hidden < m_crumbs.size() - 1 && total + (hidden > 0 ? overflowWidth : 0) > available) {
        const Crumb &c = m_crumbs.at(hidden);
        total -= c.button->sizeHint().width() + c.arrow->sizeHint().width();
        c.button->hide();
        c.arrow->hide();
        ++hidden;
    }
    QMenu *menu = m_overflow->menu();
    menu->clear();
    for (int i = hidden - 1; i >= 0; --i) {
        const QString target = m_crumbs.at(i).path;
        QAction *a = menu->addAction(folderIcon(), m_crumbs.at(i).button->text().replace(QLatin1String("&&"), QLatin1String("&")));
        connect(a, &QAction::triggered, this, [this, target]() { Q_EMIT navigateRequested(target); });
    }
    m_overflow->setVisible(hidden > 0);
}
