// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

function Component()
{
}

Component.prototype.createOperations = function()
{
    component.createOperations();
    // Grapple creates the shortcut itself: it needs the AppUserModelID of Grapple (taskbar pin),
    // which the operation "CreateShortcut" of the framework cannot set. The component
    // org.pinske.grapple.app removes it when uninstalling.
    if (installer.value("AllUsers") === "true")
        component.addElevatedOperation("Execute", "@TargetDir@/Grapple.exe", "--add-to-start-menu", "--all-users");
    else
        component.addOperation("Execute", "@TargetDir@/Grapple.exe", "--add-to-start-menu");
}
