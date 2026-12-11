// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#include "addressbar.h"
#include "directoryreader.h"
#include "pathutil.h"

#include <QAbstractItemView>
#include <QCollator>
#include <QCompleter>
#include <QFileIconProvider>
#include <QFileSystemModel>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QStackedLayout>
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

    m_completionModel = new QFileSystemModel(this);
    m_completionModel->setFilter(QDir::AllDirs | QDir::NoDotAndDotDot | QDir::Drives);
    m_completionModel->setRootPath(QString());
    auto *completer = new QCompleter(m_completionModel, this);
    completer->setCaseSensitivity(PathUtil::caseSensitivity());
    completer->setCompletionMode(QCompleter::PopupCompletion);
    m_edit->setCompleter(completer);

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
    m_edit->setText(m_path.isEmpty() ? QStringLiteral("Dieser PC") : PathUtil::toNative(m_path));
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

void AddressBar::fillSubfolderMenu(QMenu *menu, const QString &folder)
{
    menu->clear();
    if (folder.isEmpty()) {
        QFileIconProvider provider;
        const FileEntryList drives = DirectoryReader::drives();
        for (const FileEntry &d : drives) {
            QAction *a = menu->addAction(provider.icon(QFileInfo(d.path)), d.displayName);
            const QString target = d.path;
            connect(a, &QAction::triggered, this, [this, target]() { Q_EMIT navigateRequested(target); });
        }
        return;
    }
    FileEntryList entries;
    DirectoryReader::read(folder, entries, nullptr, true);
    QStringList names;
    for (const FileEntry &e : std::as_const(entries)) {
        if (e.isDir && !e.isHidden() && !e.isSystem())
            names << e.name;
    }
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(names.begin(), names.end(), [&](const QString &a, const QString &b) { return collator.compare(a, b) < 0; });
    if (names.isEmpty()) {
        QAction *a = menu->addAction(QStringLiteral("(Keine Unterordner)"));
        a->setEnabled(false);
        return;
    }
    for (const QString &name : std::as_const(names)) {
        QAction *a = menu->addAction(folderIcon(), name);
        const QString target = PathUtil::join(folder, name);
        connect(a, &QAction::triggered, this, [this, target]() { Q_EMIT navigateRequested(target); });
    }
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
        if (QWidget *w = item->widget())
            w->deleteLater();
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

    // Build (path, label) pairs: "Dieser PC" > drive > folders...
    QList<QPair<QString, QString>> parts;
    parts.append({QString(), QStringLiteral("Dieser PC")});
    if (!m_path.isEmpty()) {
        QString root;
        if (m_path.size() >= 3 && m_path.at(1) == QLatin1Char(':'))
            root = m_path.left(3);
        else if (m_path.startsWith(QLatin1Char('/')) && !m_path.startsWith(QLatin1String("//")))
            root = QStringLiteral("/");

        if (root.isEmpty()) {
            parts.append({m_path, PathUtil::toNative(m_path)}); // UNC or unknown -> single crumb
        } else {
            parts.append({root, DirectoryReader::driveDisplayName(root)});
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
