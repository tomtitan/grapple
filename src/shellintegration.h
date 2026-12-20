// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#pragma once

#include <QByteArray>
#include <QIcon>
#include <QList>
#include <QPoint>
#include <QString>
#include <QStringList>

class QWidget;

// Thin wrapper around the Windows shell (context menus, recycle bin, file operations,
// Quick Access). On other platforms portable fallbacks are used where possible.
namespace ShellIntegration {

// Entry of an additional (non-shell) menu item that is merged into a shell context menu.
struct MenuEntry
{
    int id = 0;                   // > 0, returned in ContextMenuResult::extraId
    QString text;                 // '&' marks the accelerator
    bool checked = false;
    bool enabled = true;
    bool separator = false;
    QList<MenuEntry> children;    // non-empty -> sub menu

    static MenuEntry action(int id, const QString &text, bool checked = false, bool enabled = true)
    {
        MenuEntry e; e.id = id; e.text = text; e.checked = checked; e.enabled = enabled; return e;
    }
    static MenuEntry submenu(const QString &text, const QList<MenuEntry> &children)
    {
        MenuEntry e; e.text = text; e.children = children; return e;
    }
    static MenuEntry sep() { MenuEntry e; e.separator = true; return e; }
};

struct ContextMenuResult
{
    enum Kind {
        Unsupported, // no shell context menu available -> caller shows its own menu
        Cancelled,
        Executed,    // a shell command was executed
        Rename,      // user chose "Umbenennen" -> caller starts inline editing
        Navigate,    // "Öffnen" on a folder -> caller navigates into it
        NewWindow,   // "In neuem Fenster öffnen"
        Extra        // one of the extra entries was chosen (extraId)
    };
    Kind kind = Cancelled;
    int extraId = 0;
    QString verb;
};

// Classic Explorer context menu for one or more items (all in the same folder).
// 'atCursor' uses the current mouse position, otherwise 'globalPos' (logical Qt coordinates).
// For a single folder pinned to Quick Access "An Schnellzugriff anheften" is replaced by
// "Vom Schnellzugriff lösen" (see isPinnedToQuickAccess()).
ContextMenuResult showItemMenu(QWidget *owner, const QStringList &paths, const QPoint &globalPos,
                               bool atCursor, bool canRename,
                               const QList<MenuEntry> &extraTop = {});

// Context menu for the folder background (empty area). 'extraTop' entries are inserted at the top.
ContextMenuResult showBackgroundMenu(QWidget *owner, const QString &folder, const QPoint &globalPos,
                                     bool atCursor, const QList<MenuEntry> &extraTop);

// Must be called from the owner's nativeEvent() so that shell sub menus ("Senden an",
// "Öffnen mit", "Neu") are populated while a context menu is shown.
bool handleNativeMenuMessage(void *message, qintptr *result);

// Drives coming and going (USB, network drives, VPN): watchDriveChanges() asks the shell to
// notify the window (returns an id for unwatchDriveChanges(), 0 on failure);
// isDriveChangeMessage() tells, from the window's nativeEvent(), whether a message says that
// the set of drives has changed.
quint32 watchDriveChanges(quintptr window);
void unwatchDriveChanges(quint32 id);
bool isDriveChangeMessage(void *message);

// Opens a file with its associated application. Returns false and sets 'error' on failure.
// 'parentWindow' is the native handle of the owner window. Blocking (the shell reads from the
// file); may be called from a worker thread.
bool openFile(quintptr parentWindow, const QString &path, QString *error = nullptr);

// Deletes items. toRecycleBin = true moves them to the recycle bin, otherwise they are removed permanently.
bool deleteItems(QWidget *owner, const QStringList &paths, bool toRecycleBin);

// Copies or moves items into 'targetFolder' (with shell progress dialog and collision handling).
bool copyItems(QWidget *owner, const QStringList &paths, const QString &targetFolder, bool move);

// Invokes a shell verb (e.g. "properties") on the given items without showing a menu.
bool invokeVerb(QWidget *owner, const QStringList &paths, const char *verb);

// Shows the Windows properties dialog for the items.
void showProperties(QWidget *owner, const QStringList &paths);

// Item of Quick Access in Windows Explorer.
struct QuickAccessItem
{
    QString path;       // internal normalized path
    QByteArray idList;  // absolute ID list of the item below Quick Access (usable in any thread)
};

// The folders shown in Quick Access: pinned ones and frequently used ones, in the order of
// Explorer. Blocking (shell), but does not wait for the folders themselves; worker thread.
QList<QuickAccessItem> quickAccessFolders();

// Whether the item is pinned (rather than just frequently used). Asks the context menu of the
// item, which may wait for a folder on a slow network drive: call it from a worker thread,
// one call per item in parallel. Pinned items are remembered for the pin entry of showItemMenu().
bool isPinnedToQuickAccess(const QuickAccessItem &item);

// Replaces the items remembered for showItemMenu() once all items have been checked.
void setQuickAccessPinned(const QList<QuickAccessItem> &pinned);

// Puts the files on the clipboard like Explorer does (Ctrl+C / Ctrl+X).
void setClipboardFiles(const QStringList &paths, bool cut);

// Reads files from the clipboard. 'cut' tells whether they were cut (move) or copied.
QStringList clipboardFiles(bool *cut);

// Icon of a remembered network drive that is not connected (as shown by Explorer).
QIcon disconnectedDriveIcon();

} // namespace ShellIntegration
