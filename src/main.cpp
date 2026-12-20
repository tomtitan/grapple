// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#include "localization.h"
#include "mainwindow.h"
#include "windowsintegration.h"

#include <QApplication>
#include <QIcon>

int main(int argc, char *argv[])
{
    // Before any window exists: taskbar buttons, Start menu entry and taskbar pins are matched by it.
    WindowsIntegration::applyAppUserModelId();

    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("TomTitan"));
    QApplication::setOrganizationDomain(QStringLiteral("pinske.org"));
    QApplication::setApplicationName(QStringLiteral("Grapple"));
    QApplication::setApplicationVersion(QStringLiteral(GRAPPLE_VERSION));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/grapple.png")));

    // Needs the settings (organization/application name) set above.
    Localization::apply();

    // Optional start folder: Grapple.exe "C:\Path"
    QString startPath;
    const QStringList args = QApplication::arguments();
    if (args.size() > 1)
        startPath = args.at(1);

    // Deletes itself on close; a language change replaces it by a new window.
    auto *window = new MainWindow(startPath);
    window->show();
    return app.exec();
}
