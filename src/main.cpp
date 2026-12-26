// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#include "localization.h"
#include "mainwindow.h"
#include "windowsintegration.h"

#include <QApplication>
#include <QCoreApplication>
#include <QIcon>

namespace {

// Commands for the installer: they add or remove the Start menu entry and exit without a window.
//   Grapple.exe --add-to-start-menu [--all-users]
//   Grapple.exe --remove-from-start-menu
// Returns false if the command line contains no such command.
bool runInstallerCommand(int &argc, char *argv[], int *exitCode)
{
    if (argc < 2)
        return false;
    const QByteArray command(argv[1]);
    const bool add = command == "--add-to-start-menu";
    if (!add && command != "--remove-from-start-menu")
        return false;
    const QCoreApplication app(argc, argv); // needed for the path of the executable
    const bool allUsers = QCoreApplication::arguments().contains(QLatin1String("--all-users"));
    *exitCode = WindowsIntegration::setInStartMenu(add, allUsers) ? 0 : 1;
    return true;
}

} // namespace

int main(int argc, char *argv[])
{
    int exitCode = 0;
    if (runInstallerCommand(argc, argv, &exitCode))
        return exitCode;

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
