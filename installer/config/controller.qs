// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

// Controls the wizard: where Grapple is installed and which pages are shown.

var updateQuestion = {
    en: "Grapple is already installed in \"%1\".\n\nRemove the installed version and continue? Your settings are kept.",
    de: "Grapple ist bereits in \"%1\" installiert.\n\nInstallierte Version entfernen und fortfahren? Ihre Einstellungen bleiben erhalten.",
    fr: "Grapple est déjà installé dans « %1 ».\n\nSupprimer la version installée et continuer ? Vos paramètres sont conservés."
};

function translated(texts)
{
    return texts[installer.value("UILanguage").substring(0, 2)] || texts.en;
}

function Controller()
{
    if (!installer.isInstaller())
        return;

    if (installer.hasAdminRights()) {
        // Started with administrator rights: install for all users. "AllUsers" also makes the
        // framework register the uninstaller for all users.
        installer.setValue("AllUsers", "true");
        installer.setValue("TargetDir", installer.value("ApplicationsDirX64") + "/Grapple");
        // Grapple would inherit the administrator rights: do not offer to start it.
        installer.setValue("RunProgram", "");
    } else {
        var localAppData = installer.environmentVariable("LOCALAPPDATA");
        if (localAppData)
            installer.setValue("TargetDir", localAppData.replace(/\\/g, "/") + "/Programs/Grapple");
    }

    // The page only asks for a folder name. Whether there is a Start menu entry at all is
    // chosen on the component page.
    installer.setDefaultPageVisible(QInstaller.StartMenuSelection, false);
}

// The framework refuses to install over an existing installation: offer to remove it first.
Controller.prototype.TargetDirectoryPageCallback = function()
{
    if (!installer.isInstaller())
        return;
    var dir = installer.value("TargetDir");
    var uninstaller = dir + "/Uninstall.exe";
    if (!installer.fileExists(uninstaller))
        return;
    var answer = QMessageBox.question("grapple.update", "Grapple",
                                      translated(updateQuestion).replace("%1", dir.replace(/\//g, "\\")),
                                      QMessageBox.Yes | QMessageBox.No, QMessageBox.Yes);
    if (answer !== QMessageBox.Yes)
        return;
    installer.execute(uninstaller, ["purge", "--confirm-command"]);
    // The uninstaller deletes itself shortly after it has ended.
    for (var i = 0; i < 20 && installer.fileExists(uninstaller); ++i)
        installer.execute("ping", ["-n", "2", "127.0.0.1"]);
    // Let the page check the folder again.
    var page = gui.currentPageWidget();
    if (page) {
        page.TargetDirectoryLineEdit.setText("");
        page.TargetDirectoryLineEdit.setText(dir.replace(/\//g, "\\"));
    }
}
