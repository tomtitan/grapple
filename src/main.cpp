// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#include "mainwindow.h"

#include <QApplication>
#include <QIcon>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("TomTitan"));
    QApplication::setOrganizationDomain(QStringLiteral("pinske.org"));
    QApplication::setApplicationName(QStringLiteral("Grapple"));
    QApplication::setApplicationVersion(QStringLiteral(GRAPPLE_VERSION));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/grapple.png")));

    // Optional start folder: Grapple.exe "C:\Pfad"
    QString startPath;
    const QStringList args = QApplication::arguments();
    if (args.size() > 1)
        startPath = args.at(1);

    MainWindow window(startPath);
    window.show();
    return app.exec();
}
