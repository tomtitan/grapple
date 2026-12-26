// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

function Component()
{
    // Windows cannot delete the files of a running program: the framework ends it before uninstalling.
    // The full path leaves copies of Grapple in other folders alone.
    component.addStopProcessForUpdateRequest("@TargetDir@/Grapple.exe");
}

Component.prototype.createOperations = function()
{
    component.createOperations();
    // Uninstalling removes the Start menu entry, no matter whether the installer or the Tools menu
    // of Grapple created it. The command only touches entries for this Grapple.exe, so running it
    // during the installation as well (an operation needs a command for both) changes nothing.
    var args = ["@TargetDir@/Grapple.exe", "--remove-from-start-menu", "UNDOEXECUTE",
                "@TargetDir@/Grapple.exe", "--remove-from-start-menu"];
    if (installer.value("AllUsers") === "true")
        component.addElevatedOperation("Execute", args);
    else
        component.addOperation("Execute", args);
}
