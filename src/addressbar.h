// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#pragma once

#include <QWidget>

class QFileSystemModel;
class QHBoxLayout;
class QLineEdit;
class QStackedLayout;
class QToolButton;

// Explorer-like address bar: breadcrumb buttons with drop-down menus for sub folders.
// A click on the free area (or Alt+D / Ctrl+L / F4) switches to a text field for typing a path.
class AddressBar : public QWidget
{
    Q_OBJECT
public:
    explicit AddressBar(QWidget *parent = nullptr);

    void setPath(const QString &path); // "" = Dieser PC
    QString path() const { return m_path; }
    void startEditing();
    void stopEditing();

    QSize sizeHint() const override;

Q_SIGNALS:
    void navigateRequested(const QString &pathOrText);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct Crumb
    {
        QString path;
        QToolButton *button = nullptr;
        QToolButton *arrow = nullptr;
    };

    void rebuildCrumbs();
    void fitCrumbs();
    QToolButton *makeArrow(const QString &folder);
    void fillSubfolderMenu(class QMenu *menu, const QString &folder);

    QStackedLayout *m_stack = nullptr;
    QWidget *m_crumbWidget = nullptr;
    QHBoxLayout *m_crumbLayout = nullptr;
    QToolButton *m_overflow = nullptr;
    QLineEdit *m_edit = nullptr;
    QFileSystemModel *m_completionModel = nullptr;
    QList<Crumb> m_crumbs;
    QString m_path;
};
