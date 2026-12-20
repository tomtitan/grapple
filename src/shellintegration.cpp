// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#include "shellintegration.h"
#include "pathutil.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHash>
#include <QImage>
#include <QPixmap>
#include <QLocale>
#include <QMessageBox>
#include <QMutex>
#include <QMutexLocker>
#include <QMimeData>
#include <QScreen>
#include <QStyleHints>
#include <QUrl>
#include <QWidget>

#include <cstring>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <dbt.h>
#include <string>
#include <vector>
#endif

namespace ShellIntegration {

namespace {

const char *const kDropEffectMime = "application/x-qt-windows-mime;value=\"Preferred DropEffect\"";

#ifdef Q_OS_WIN

// Minimal COM smart pointer (avoids a dependency on WRL/ATL, which MinGW may lack).
template <class T>
class ComPtr
{
public:
    ComPtr() = default;
    explicit ComPtr(T *p) : m_p(p) {}
    ~ComPtr() { reset(); }
    ComPtr(const ComPtr &) = delete;
    ComPtr &operator=(const ComPtr &) = delete;
    void reset() { if (m_p) { m_p->Release(); m_p = nullptr; } }
    T **put() { reset(); return &m_p; }
    void **putVoid() { return reinterpret_cast<void **>(put()); }
    T *get() const { return m_p; }
    T *operator->() const { return m_p; }
    explicit operator bool() const { return m_p != nullptr; }
private:
    T *m_p = nullptr;
};

// GUIDs defined locally so that no special import library is needed.
const GUID kBHID_EnumItems = {0x94f60519, 0x2850, 0x4924, {0xaa, 0x5a, 0xd1, 0x5e, 0x84, 0x86, 0x80, 0x39}};
const GUID kBHID_SFUIObject = {0x3981e225, 0xf559, 0x11d3, {0x8e, 0x3a, 0x00, 0xc0, 0x4f, 0x68, 0x37, 0xd5}};
const GUID kBHID_DataObject = {0xb8c0bd9f, 0xed24, 0x455c, {0x83, 0xe6, 0xd5, 0x39, 0x0c, 0x4f, 0xe8, 0xc4}};

constexpr UINT kShellFirst = 1;
constexpr UINT kShellLast = 0x6FFF;
constexpr UINT kExtraBase = 0x7000;
constexpr UINT kQuickAccessFirst = 0x8000; // ids of the Quick Access item menu (see runMenu)
constexpr UINT kQuickAccessLast = 0xEFFF;

IContextMenu2 *g_menu2 = nullptr;
IContextMenu3 *g_menu3 = nullptr;

// Absolute ID lists of the pinned Quick Access items (key: lower case path), filled by
// isPinnedToQuickAccess() in worker threads. ID lists are plain memory blocks and
// can be used from any thread. A context menu created through these items offers
// "Vom Schnellzugriff lösen"; one created through the file system parent folder only
// "An Schnellzugriff anheften".
QMutex g_quickAccessMutex;
QHash<QString, QByteArray> g_quickAccessIds;

QString quickAccessKey(const QString &path)
{
    return PathUtil::normalize(path).toLower();
}

struct PidlList
{
    std::vector<PIDLIST_ABSOLUTE> items;
    ~PidlList() { for (auto p : items) CoTaskMemFree(p); }
};

std::wstring toW(const QString &s)
{
    return PathUtil::toNative(s).toStdWString();
}

HWND hwndOf(QWidget *w)
{
    return w ? reinterpret_cast<HWND>(w->window()->winId()) : nullptr;
}

PIDLIST_ABSOLUTE parsePath(const QString &path)
{
    PIDLIST_ABSOLUTE pidl = nullptr;
    SFGAOF sfgao = 0;
    const std::wstring w = toW(path);
    if (FAILED(SHParseDisplayName(w.c_str(), nullptr, &pidl, 0, &sfgao)))
        return nullptr;
    return pidl;
}

POINT menuPoint(QWidget *owner, const QPoint &globalPos, bool atCursor)
{
    POINT pt{};
    if (atCursor && GetCursorPos(&pt))
        return pt;
    // Convert logical Qt coordinates into physical screen coordinates.
    QScreen *screen = owner ? owner->screen() : QGuiApplication::primaryScreen();
    const qreal dpr = screen ? screen->devicePixelRatio() : 1.0;
    const QPoint origin = screen ? screen->geometry().topLeft() : QPoint();
    pt.x = LONG(origin.x() + (globalPos.x() - origin.x()) * dpr);
    pt.y = LONG(origin.y() + (globalPos.y() - origin.y()) * dpr);
    return pt;
}

// Native popup menus (TrackPopupMenuEx) are drawn by Windows and ignore the Qt palette.
// Dark menus are only available through undocumented uxtheme.dll exports (by ordinal,
// Windows 10 1809+): 135 = SetPreferredAppMode (AllowDarkModeForApp before 1903),
// 136 = FlushMenuThemes. Called before every menu so that theme changes are picked up.
void applyMenuTheme()
{
    using SetPreferredAppModeFn = int(WINAPI *)(int);
    using FlushMenuThemesFn = void(WINAPI *)();
    static SetPreferredAppModeFn setPreferredAppMode = nullptr;
    static FlushMenuThemesFn flushMenuThemes = nullptr;
    static bool resolved = false;
    if (!resolved) {
        resolved = true;
        if (HMODULE uxtheme = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
            setPreferredAppMode = reinterpret_cast<SetPreferredAppModeFn>(
                reinterpret_cast<void *>(GetProcAddress(uxtheme, MAKEINTRESOURCEA(135))));
            flushMenuThemes = reinterpret_cast<FlushMenuThemesFn>(
                reinterpret_cast<void *>(GetProcAddress(uxtheme, MAKEINTRESOURCEA(136))));
        }
    }
    if (!setPreferredAppMode)
        return;

    // Follow the color scheme Qt uses for the rest of the UI (which follows the OS).
    // 2 = ForceDark (true for the older bool variant), 0 = Default (light menus).
    const bool dark = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
    setPreferredAppMode(dark ? 2 : 0);
    if (flushMenuThemes)
        flushMenuThemes();
}

void insertEntry(HMENU menu, UINT pos, const MenuEntry &e)
{
    if (e.separator) {
        InsertMenuW(menu, pos, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);
        return;
    }
    const std::wstring text = e.text.toStdWString();
    const UINT state = e.enabled ? 0 : MF_GRAYED;
    if (!e.children.isEmpty()) {
        HMENU sub = CreatePopupMenu();
        UINT i = 0;
        for (const MenuEntry &c : e.children)
            insertEntry(sub, i++, c);
        InsertMenuW(menu, pos, MF_BYPOSITION | MF_POPUP | MF_STRING | state,
                    reinterpret_cast<UINT_PTR>(sub), text.c_str());
        return;
    }
    InsertMenuW(menu, pos, MF_BYPOSITION | MF_STRING | state | (e.checked ? MF_CHECKED : 0),
                kExtraBase + UINT(e.id), text.c_str());
}

QString verbOf(IContextMenu *cm, UINT offset)
{
    wchar_t buf[260] = {};
    if (SUCCEEDED(cm->GetCommandString(offset, GCS_VERBW, nullptr, reinterpret_cast<LPSTR>(buf), 259)))
        return QString::fromWCharArray(buf);
    return QString();
}

void invokeCommand(QWidget *owner, IContextMenu *cm, UINT offset, POINT pt, const QString &directory)
{
    const std::wstring dir = toW(directory);
    CMINVOKECOMMANDINFOEX info{};
    info.cbSize = sizeof(info);
    info.fMask = CMIC_MASK_UNICODE | CMIC_MASK_PTINVOKE;
    if (GetKeyState(VK_CONTROL) < 0)
        info.fMask |= CMIC_MASK_CONTROL_DOWN;
    if (GetKeyState(VK_SHIFT) < 0)
        info.fMask |= CMIC_MASK_SHIFT_DOWN;
    info.hwnd = hwndOf(owner);
    info.lpVerb = MAKEINTRESOURCEA(offset);
    info.lpVerbW = MAKEINTRESOURCEW(offset);
    info.lpDirectoryW = directory.isEmpty() ? nullptr : dir.c_str();
    info.nShow = SW_SHOWNORMAL;
    info.ptInvoke = pt;
    cm->InvokeCommand(reinterpret_cast<LPCMINVOKECOMMANDINFO>(&info));
}

// Returns the id of the top level item of 'menu' whose verb is 'verb' (case insensitive)
// and its position, or 0 if there is none.
UINT findVerb(HMENU menu, IContextMenu *cm, UINT first, UINT last, const char *verb, int *position = nullptr)
{
    const int count = GetMenuItemCount(menu);
    for (int i = 0; i < count; ++i) {
        const UINT id = GetMenuItemID(menu, i);
        if (id == UINT(-1) || id < first || id > last)
            continue;
        if (verbOf(cm, id - first).compare(QLatin1String(verb), Qt::CaseInsensitive) == 0) {
            if (position)
                *position = i;
            return id;
        }
    }
    return 0;
}

// Replaces "An Schnellzugriff anheften" in 'menu' by "Vom Schnellzugriff lösen" taken from
// the menu of the folder's Quick Access item ('qaCm', filled into 'qaMenu'). Returns false
// if there is nothing to replace.
bool replacePinEntry(HMENU menu, IContextMenu *cm, HMENU qaMenu, IContextMenu *qaCm)
{
    int pinPos = -1;
    if (!findVerb(menu, cm, kShellFirst, kShellLast, "pintohome", &pinPos))
        return false;
    if (FAILED(qaCm->QueryContextMenu(qaMenu, 0, kQuickAccessFirst, kQuickAccessLast, CMF_NORMAL)))
        return false;
    const UINT unpinId = findVerb(qaMenu, qaCm, kQuickAccessFirst, kQuickAccessLast, "unpinfromhome");
    if (!unpinId)
        return false;
    wchar_t text[256] = {};
    if (GetMenuStringW(qaMenu, unpinId, text, 255, MF_BYCOMMAND) <= 0)
        return false;
    return ModifyMenuW(menu, UINT(pinPos), MF_BYPOSITION | MF_STRING, unpinId, text) != FALSE;
}

// 'quickAccessCm' (optional): context menu of the item's Quick Access entry; used to offer
// "Vom Schnellzugriff lösen" instead of "An Schnellzugriff anheften" for a pinned folder.
ContextMenuResult runMenu(QWidget *owner, IContextMenu *cm, POINT pt, UINT flags,
                          const QList<MenuEntry> &extraTop, bool interceptOpen, bool canRename,
                          const QString &directory, IContextMenu *quickAccessCm = nullptr)
{
    ContextMenuResult result;
    HMENU menu = CreatePopupMenu();
    if (FAILED(cm->QueryContextMenu(menu, 0, kShellFirst, kShellLast, flags))) {
        DestroyMenu(menu);
        result.kind = ContextMenuResult::Unsupported;
        return result;
    }

    HMENU qaMenu = nullptr;
    if (quickAccessCm) {
        qaMenu = CreatePopupMenu();
        if (!replacePinEntry(menu, cm, qaMenu, quickAccessCm))
            quickAccessCm = nullptr;
    }

    if (!extraTop.isEmpty()) {
        UINT pos = 0;
        for (const MenuEntry &e : extraTop)
            insertEntry(menu, pos++, e);
        if (GetMenuItemCount(menu) > int(pos))
            InsertMenuW(menu, pos, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);
    }

    // Keep the IContextMenu2/3 interfaces alive while the menu is open so that
    // owner-drawn and lazily filled sub menus work (see handleNativeMenuMessage).
    ComPtr<IContextMenu3> cm3;
    ComPtr<IContextMenu2> cm2;
    if (SUCCEEDED(cm->QueryInterface(IID_IContextMenu3, cm3.putVoid())))
        g_menu3 = cm3.get();
    else if (SUCCEEDED(cm->QueryInterface(IID_IContextMenu2, cm2.putVoid())))
        g_menu2 = cm2.get();

    HWND hwnd = hwndOf(owner);
    SetForegroundWindow(hwnd);
    applyMenuTheme();
    const UINT cmd = UINT(TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, hwnd, nullptr));
    g_menu3 = nullptr;
    g_menu2 = nullptr;

    if (cmd == 0) {
        result.kind = ContextMenuResult::Cancelled;
    } else if (quickAccessCm && cmd >= kQuickAccessFirst && cmd <= kQuickAccessLast) {
        const UINT offset = cmd - kQuickAccessFirst;
        result.verb = verbOf(quickAccessCm, offset);
        invokeCommand(owner, quickAccessCm, offset, pt, directory);
        result.kind = ContextMenuResult::Executed;
    } else if (cmd >= kExtraBase) {
        result.kind = ContextMenuResult::Extra;
        result.extraId = int(cmd - kExtraBase);
    } else {
        const UINT offset = cmd - kShellFirst;
        result.verb = verbOf(cm, offset);
        const QString verb = result.verb.toLower();
        if (canRename && verb == QLatin1String("rename")) {
            result.kind = ContextMenuResult::Rename;
        } else if (interceptOpen && (verb == QLatin1String("open") || verb == QLatin1String("explore"))) {
            result.kind = ContextMenuResult::Navigate;
        } else if (interceptOpen && verb == QLatin1String("opennewwindow")) {
            result.kind = ContextMenuResult::NewWindow;
        } else {
            invokeCommand(owner, cm, offset, pt, directory);
            result.kind = ContextMenuResult::Executed;
        }
    }
    DestroyMenu(menu);
    if (qaMenu)
        DestroyMenu(qaMenu);
    return result;
}

// Creates the context menu of the Quick Access item for 'path' if the folder is pinned
// (see isPinnedToQuickAccess()). Cheap for folders that are not pinned.
bool quickAccessContextMenu(QWidget *owner, const QString &path, ComPtr<IContextMenu> &cm)
{
    QByteArray id;
    {
        const QMutexLocker lock(&g_quickAccessMutex);
        id = g_quickAccessIds.value(quickAccessKey(path));
    }
    if (id.isEmpty())
        return false;
    ComPtr<IShellFolder> quickAccess;
    PCUITEMID_CHILD child = nullptr;
    const auto pidl = reinterpret_cast<PCIDLIST_ABSOLUTE>(id.constData());
    if (FAILED(SHBindToParent(pidl, IID_IShellFolder, quickAccess.putVoid(), &child)))
        return false;
    return SUCCEEDED(quickAccess->GetUIObjectOf(hwndOf(owner), 1, &child, IID_IContextMenu, nullptr, cm.putVoid()));
}

// Creates the IContextMenu for items that share the same parent folder.
bool itemContextMenu(QWidget *owner, const QStringList &paths, PidlList &pidls, ComPtr<IContextMenu> &cm)
{
    for (const QString &p : paths) {
        PIDLIST_ABSOLUTE pidl = parsePath(p);
        if (pidl)
            pidls.items.push_back(pidl);
    }
    if (pidls.items.empty())
        return false;

    ComPtr<IShellFolder> parent;
    PCUITEMID_CHILD firstChild = nullptr;
    if (FAILED(SHBindToParent(pidls.items.front(), IID_IShellFolder, parent.putVoid(), &firstChild)))
        return false;

    std::vector<PCUITEMID_CHILD> children;
    children.reserve(pidls.items.size());
    children.push_back(firstChild);
    for (size_t i = 1; i < pidls.items.size(); ++i)
        children.push_back(ILFindLastID(pidls.items[i]));

    return SUCCEEDED(parent->GetUIObjectOf(hwndOf(owner), UINT(children.size()), children.data(),
                                           IID_IContextMenu, nullptr, cm.putVoid()));
}

// Minimal folder view site for background context menus. Explorer sets its
// folder view as the menu's site; static verbs with sub commands (registry value
// "ExtendedSubCommandsKey", e.g. "PowerShell 7") query SID_SFolderView for
// IFolderView::Items() when their sub menu is filled. Without a site the sub
// menu stays empty. The folder itself is reported as the view's items.
class FolderViewSite final : public IServiceProvider, public IFolderView
{
public:
    FolderViewSite(PCIDLIST_ABSOLUTE folderPidl, IShellFolder *folder)
        : m_pidl(ILCloneFull(folderPidl)), m_folder(folder)
    {
        if (m_folder)
            m_folder->AddRef();
    }

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IServiceProvider)
            *ppv = static_cast<IServiceProvider *>(this);
        else if (riid == IID_IFolderView)
            *ppv = static_cast<IFolderView *>(this);
        else {
            *ppv = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ULONG(InterlockedIncrement(&m_ref)); }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const LONG ref = InterlockedDecrement(&m_ref);
        if (ref == 0)
            delete this;
        return ULONG(ref);
    }

    // IServiceProvider
    HRESULT STDMETHODCALLTYPE QueryService(REFGUID service, REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        *ppv = nullptr;
        if (service == IID_IFolderView) // SID_SFolderView
            return QueryInterface(riid, ppv);
        return E_NOINTERFACE;
    }

    // IFolderView
    HRESULT STDMETHODCALLTYPE GetCurrentViewMode(UINT *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetCurrentViewMode(UINT) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetFolder(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        *ppv = nullptr;
        return m_folder ? m_folder->QueryInterface(riid, ppv) : E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE Item(int, PITEMID_CHILD *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE ItemCount(UINT, int *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Items(UINT, REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        *ppv = nullptr;
        if (!m_pidl)
            return E_FAIL;
        ComPtr<IShellItemArray> items;
        PCIDLIST_ABSOLUTE list[1] = {m_pidl};
        HRESULT hr = SHCreateShellItemArrayFromIDLists(1, list, items.put());
        if (FAILED(hr))
            return hr;
        hr = items->QueryInterface(riid, ppv);
        if (hr == E_NOINTERFACE && riid == IID_IDataObject)
            hr = items->BindToHandler(nullptr, kBHID_DataObject, riid, ppv);
        return hr;
    }
    HRESULT STDMETHODCALLTYPE GetSelectionMarkedItem(int *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetFocusedItem(int *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetItemPosition(PCUITEMID_CHILD, POINT *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetSpacing(POINT *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetDefaultSpacing(POINT *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetAutoArrange() override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SelectItem(int, DWORD) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SelectAndPositionItems(UINT, PCUITEMID_CHILD_ARRAY, POINT *, DWORD) override
    {
        return E_NOTIMPL;
    }

private:
    ~FolderViewSite()
    {
        if (m_folder)
            m_folder->Release();
        CoTaskMemFree(m_pidl);
    }

    LONG m_ref = 1;
    PIDLIST_ABSOLUTE m_pidl = nullptr;
    IShellFolder *m_folder = nullptr;
};

bool runFileOperation(QWidget *owner, UINT func, const QStringList &paths, const QString &target, FILEOP_FLAGS flags)
{
    if (paths.isEmpty())
        return false;
    std::wstring from;
    for (const QString &p : paths) {
        from += toW(p);
        from.push_back(L'\0');
    }
    from.push_back(L'\0');
    std::wstring to;
    if (!target.isEmpty()) {
        to = toW(target);
        to.push_back(L'\0');
        to.push_back(L'\0');
    }
    SHFILEOPSTRUCTW op{};
    op.hwnd = hwndOf(owner);
    op.wFunc = func;
    op.pFrom = from.c_str();
    op.pTo = to.empty() ? nullptr : to.c_str();
    op.fFlags = flags;
    const int rc = SHFileOperationW(&op);
    return rc == 0 && !op.fAnyOperationsAborted;
}

#else // !Q_OS_WIN

bool copyRecursively(const QString &src, const QString &dst)
{
    QFileInfo fi(src);
    if (fi.isDir()) {
        if (!QDir().mkpath(dst))
            return false;
        const QStringList entries = QDir(src).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
        for (const QString &e : entries) {
            if (!copyRecursively(PathUtil::join(src, e), PathUtil::join(dst, e)))
                return false;
        }
        return true;
    }
    return QFile::copy(src, dst);
}

QString uniqueTarget(const QString &folder, const QString &name)
{
    QString candidate = PathUtil::join(folder, name);
    int n = 2;
    while (QFileInfo::exists(candidate))
        candidate = PathUtil::join(folder, QStringLiteral("%1 (%2)").arg(name).arg(n++));
    return candidate;
}

#endif

} // namespace

ContextMenuResult showItemMenu(QWidget *owner, const QStringList &paths, const QPoint &globalPos,
                               bool atCursor, bool canRename, const QList<MenuEntry> &extraTop)
{
#ifdef Q_OS_WIN
    PidlList pidls;
    ComPtr<IContextMenu> cm;
    if (!itemContextMenu(owner, paths, pidls, cm)) {
        ContextMenuResult r;
        r.kind = ContextMenuResult::Unsupported;
        return r;
    }
    UINT flags = CMF_NORMAL | CMF_EXPLORE | CMF_ITEMMENU;
    if (canRename)
        flags |= CMF_CANRENAME;
    if (GetKeyState(VK_SHIFT) < 0)
        flags |= CMF_EXTENDEDVERBS;

    bool singleFolder = false;
    ComPtr<IContextMenu> quickAccessCm;
    if (paths.size() == 1) {
        const QFileInfo fi(paths.first());
        singleFolder = fi.isDir();
        // A pinned folder gets "Vom Schnellzugriff lösen" (only a hash lookup otherwise).
        if (singleFolder)
            quickAccessContextMenu(owner, paths.first(), quickAccessCm);
    }
    return runMenu(owner, cm.get(), menuPoint(owner, globalPos, atCursor), flags, extraTop, singleFolder,
                   canRename, PathUtil::parentOf(paths.first()), quickAccessCm.get());
#else
    Q_UNUSED(owner) Q_UNUSED(paths) Q_UNUSED(globalPos) Q_UNUSED(atCursor) Q_UNUSED(canRename) Q_UNUSED(extraTop)
    ContextMenuResult r;
    r.kind = ContextMenuResult::Unsupported;
    return r;
#endif
}

ContextMenuResult showBackgroundMenu(QWidget *owner, const QString &folder, const QPoint &globalPos,
                                     bool atCursor, const QList<MenuEntry> &extraTop)
{
#ifdef Q_OS_WIN
    ContextMenuResult unsupported;
    unsupported.kind = ContextMenuResult::Unsupported;
    if (folder.isEmpty())
        return unsupported;

    PidlList pidls;
    PIDLIST_ABSOLUTE pidl = parsePath(folder);
    if (!pidl)
        return unsupported;
    pidls.items.push_back(pidl);

    ComPtr<IShellFolder> desktop;
    if (FAILED(SHGetDesktopFolder(desktop.put())))
        return unsupported;
    ComPtr<IShellFolder> shellFolder;
    if (FAILED(desktop->BindToObject(pidl, nullptr, IID_IShellFolder, shellFolder.putVoid())))
        return unsupported;
    ComPtr<IContextMenu> cm;
    if (FAILED(shellFolder->CreateViewObject(hwndOf(owner), IID_IContextMenu, cm.putVoid())))
        return unsupported;

    // Provide a folder view site like Explorer does (see FolderViewSite).
    ComPtr<IObjectWithSite> withSite;
    ComPtr<FolderViewSite> site(new FolderViewSite(pidl, shellFolder.get()));
    if (SUCCEEDED(cm->QueryInterface(IID_IObjectWithSite, withSite.putVoid())))
        withSite->SetSite(static_cast<IServiceProvider *>(site.get()));

    UINT flags = CMF_NORMAL | CMF_EXPLORE;
    if (GetKeyState(VK_SHIFT) < 0)
        flags |= CMF_EXTENDEDVERBS;
    const ContextMenuResult result = runMenu(owner, cm.get(), menuPoint(owner, globalPos, atCursor), flags,
                                             extraTop, false, false, folder);
    if (withSite)
        withSite->SetSite(nullptr);
    return result;
#else
    Q_UNUSED(owner) Q_UNUSED(folder) Q_UNUSED(globalPos) Q_UNUSED(atCursor) Q_UNUSED(extraTop)
    ContextMenuResult r;
    r.kind = ContextMenuResult::Unsupported;
    return r;
#endif
}

bool handleNativeMenuMessage(void *message, qintptr *result)
{
#ifdef Q_OS_WIN
    if (!g_menu2 && !g_menu3)
        return false;
    MSG *msg = static_cast<MSG *>(message);
    switch (msg->message) {
    case WM_INITMENUPOPUP:
    case WM_DRAWITEM:
    case WM_MEASUREITEM:
    case WM_MENUCHAR:
        if (g_menu3) {
            LRESULT lr = 0;
            if (SUCCEEDED(g_menu3->HandleMenuMsg2(msg->message, msg->wParam, msg->lParam, &lr))) {
                if (result)
                    *result = lr;
                return true;
            }
        } else if (g_menu2 && msg->message != WM_MENUCHAR) {
            if (SUCCEEDED(g_menu2->HandleMenuMsg(msg->message, msg->wParam, msg->lParam))) {
                if (result)
                    *result = 0;
                return true;
            }
        }
        break;
    default:
        break;
    }
    return false;
#else
    Q_UNUSED(message) Q_UNUSED(result)
    return false;
#endif
}

bool openFile(quintptr parentWindow, const QString &path, QString *error)
{
    // Only existing files given by an absolute path: ShellExecuteEx would otherwise search the
    // working directory and PATH, or hand URLs and protocols ("ms-settings:", "http:") to
    // their handlers. No parameters are ever passed, so nothing can be appended to a command.
    const QFileInfo fi(path);
    if (path.isEmpty() || fi.isRelative() || !fi.isFile()) {
        if (error)
            *error = QCoreApplication::translate("ShellIntegration", "The file does not exist.");
        return false;
    }
#ifdef Q_OS_WIN
    const std::wstring file = toW(path);
    const std::wstring dir = toW(PathUtil::parentOf(path));
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    // SEE_MASK_NOASYNC: the calling worker thread ends right afterwards and has no message loop.
    sei.fMask = SEE_MASK_INVOKEIDLIST | SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    const HWND owner = reinterpret_cast<HWND>(parentWindow);
    sei.hwnd = owner;
    sei.lpFile = file.c_str();
    sei.lpDirectory = dir.empty() ? nullptr : dir.c_str();
    sei.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&sei))
        return true;
    const DWORD err = GetLastError();
    if (err == ERROR_NO_ASSOCIATION) {
        // Let Windows ask which program should be used ("Öffnen mit").
        OPENASINFO oai{};
        oai.pcszFile = file.c_str();
        oai.oaifInFlags = OAIF_ALLOW_REGISTRATION | OAIF_REGISTER_EXT | OAIF_EXEC;
        if (SUCCEEDED(SHOpenWithDialog(owner, &oai)))
            return true;
    }
    if (err == ERROR_CANCELLED)
        return true;
    if (error) {
        wchar_t *buf = nullptr;
        FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                       nullptr, err, 0, reinterpret_cast<LPWSTR>(&buf), 0, nullptr);
        *error = buf ? QString::fromWCharArray(buf).trimmed() : QCoreApplication::translate("ShellIntegration", "Error %1").arg(err);
        if (buf)
            LocalFree(buf);
    }
    return false;
#else
    Q_UNUSED(parentWindow)
    if (QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
        return true;
    if (error)
        *error = QCoreApplication::translate("ShellIntegration", "No app is associated with this file.");
    return false;
#endif
}

bool deleteItems(QWidget *owner, const QStringList &paths, bool toRecycleBin)
{
#ifdef Q_OS_WIN
    // Without FOF_NOCONFIRMATION the shell asks before deleting permanently, exactly like Explorer.
    const FILEOP_FLAGS flags = toRecycleBin ? FILEOP_FLAGS(FOF_ALLOWUNDO | FOF_WANTNUKEWARNING) : FILEOP_FLAGS(0);
    return runFileOperation(owner, FO_DELETE, paths, QString(), flags);
#else
    if (paths.isEmpty())
        return false;
    if (!toRecycleBin) {
        const QString question = paths.size() == 1
            ? QCoreApplication::translate("ShellIntegration", "Are you sure you want to permanently delete \"%1\"?")
                  .arg(PathUtil::fileName(paths.first()))
            : QCoreApplication::translate("ShellIntegration", "Are you sure you want to permanently delete these %n items?", nullptr,
                                          int(paths.size()));
        if (QMessageBox::warning(owner, QCoreApplication::translate("ShellIntegration", "Delete permanently"), question,
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return false;
    }
    bool ok = true;
    for (const QString &p : paths) {
        if (toRecycleBin) {
            ok &= QFile::moveToTrash(p);
        } else if (QFileInfo(p).isDir()) {
            ok &= QDir(p).removeRecursively();
        } else {
            ok &= QFile::remove(p);
        }
    }
    return ok;
#endif
}

bool copyItems(QWidget *owner, const QStringList &paths, const QString &targetFolder, bool move)
{
    if (paths.isEmpty() || targetFolder.isEmpty())
        return false;
#ifdef Q_OS_WIN
    bool sameFolder = false;
    for (const QString &p : paths) {
        if (PathUtil::equals(PathUtil::parentOf(p), targetFolder))
            sameFolder = true;
    }
    if (move && sameFolder)
        return false; // moving onto itself is a no-op
    FILEOP_FLAGS flags = FOF_ALLOWUNDO;
    if (sameFolder)
        flags |= FOF_RENAMEONCOLLISION; // "Datei - Kopie.txt" like Explorer
    return runFileOperation(owner, move ? FO_MOVE : FO_COPY, paths, targetFolder, flags);
#else
    Q_UNUSED(owner)
    bool ok = true;
    for (const QString &p : paths) {
        const QString name = PathUtil::fileName(p);
        if (move) {
            if (PathUtil::equals(PathUtil::parentOf(p), targetFolder))
                continue;
            ok &= QFile::rename(p, uniqueTarget(targetFolder, name));
        } else {
            ok &= copyRecursively(p, uniqueTarget(targetFolder, name));
        }
    }
    return ok;
#endif
}

bool invokeVerb(QWidget *owner, const QStringList &paths, const char *verb)
{
#ifdef Q_OS_WIN
    PidlList pidls;
    ComPtr<IContextMenu> cm;
    if (!itemContextMenu(owner, paths, pidls, cm))
        return false;
    HMENU menu = CreatePopupMenu();
    cm->QueryContextMenu(menu, 0, kShellFirst, kShellLast, CMF_NORMAL);
    const std::wstring verbW = QString::fromLatin1(verb).toStdWString();
    CMINVOKECOMMANDINFOEX info{};
    info.cbSize = sizeof(info);
    info.fMask = CMIC_MASK_UNICODE;
    info.hwnd = hwndOf(owner);
    info.lpVerb = verb;
    info.lpVerbW = verbW.c_str();
    info.nShow = SW_SHOWNORMAL;
    const HRESULT hr = cm->InvokeCommand(reinterpret_cast<LPCMINVOKECOMMANDINFO>(&info));
    DestroyMenu(menu);
    return SUCCEEDED(hr);
#else
    Q_UNUSED(owner) Q_UNUSED(paths) Q_UNUSED(verb)
    return false;
#endif
}

void showProperties(QWidget *owner, const QStringList &paths)
{
    if (paths.isEmpty())
        return;
#ifdef Q_OS_WIN
    if (paths.size() == 1) {
        const std::wstring p = toW(paths.first());
        SHObjectProperties(hwndOf(owner), SHOP_FILEPATH, p.c_str(), nullptr);
        return;
    }
    invokeVerb(owner, paths, "properties");
#else
    const QFileInfo fi(paths.first());
    QMessageBox::information(owner, QCoreApplication::translate("ShellIntegration", "Properties"),
                             QCoreApplication::translate("ShellIntegration", "%1\n\nSize: %2 bytes\nModified: %3")
                                 .arg(PathUtil::toNative(fi.absoluteFilePath()))
                                 .arg(fi.size())
                                 .arg(QLocale::system().toString(fi.lastModified(), QLocale::ShortFormat)));
#endif
}

QList<QuickAccessItem> quickAccessFolders()
{
    QList<QuickAccessItem> result;
#ifdef Q_OS_WIN
    ComPtr<IShellItem> quickAccess;
    if (FAILED(SHCreateItemFromParsingName(L"shell:::{679f85cb-0220-4080-b29b-5540cc05aab6}", nullptr,
                                           IID_IShellItem, quickAccess.putVoid())))
        return result;
    ComPtr<IEnumShellItems> items;
    if (FAILED(quickAccess->BindToHandler(nullptr, kBHID_EnumItems, IID_IEnumShellItems, items.putVoid())))
        return result;
    IShellItem *raw = nullptr;
    while (items->Next(1, &raw, nullptr) == S_OK) {
        ComPtr<IShellItem> item(raw);
        // Folders of the file system only. SFGAO_STREAM excludes archives such as .zip files,
        // which the shell presents as folders. Unlike asking the file system, this does not
        // wait for a folder on a network drive that answers slowly or not at all.
        SFGAOF attrs = 0;
        item->GetAttributes(SFGAO_FOLDER | SFGAO_FILESYSTEM | SFGAO_STREAM, &attrs);
        if ((attrs & (SFGAO_FOLDER | SFGAO_FILESYSTEM | SFGAO_STREAM)) != (SFGAO_FOLDER | SFGAO_FILESYSTEM))
            continue;
        PWSTR fsPath = nullptr;
        if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &fsPath)) || !fsPath)
            continue;
        QuickAccessItem entry;
        entry.path = PathUtil::normalize(QString::fromWCharArray(fsPath));
        CoTaskMemFree(fsPath);
        PIDLIST_ABSOLUTE pidl = nullptr;
        if (FAILED(SHGetIDListFromObject(item.get(), &pidl)) || !pidl)
            continue;
        entry.idList = QByteArray(reinterpret_cast<const char *>(pidl), int(ILGetSize(pidl)));
        CoTaskMemFree(pidl);
        result << entry;
    }
#endif
    return result;
}

bool isPinnedToQuickAccess(const QuickAccessItem &item)
{
#ifdef Q_OS_WIN
    // Pinned items offer the verb "unpinfromhome" ("Von Schnellzugriff lösen"),
    // frequently used ones only "pintohome".
    ComPtr<IShellItem> shellItem;
    if (FAILED(SHCreateItemFromIDList(reinterpret_cast<PCIDLIST_ABSOLUTE>(item.idList.constData()),
                                      IID_IShellItem, shellItem.putVoid())))
        return false;
    ComPtr<IContextMenu> cm;
    if (FAILED(shellItem->BindToHandler(nullptr, kBHID_SFUIObject, IID_IContextMenu, cm.putVoid())))
        return false;
    HMENU menu = CreatePopupMenu();
    const bool pinned = SUCCEEDED(cm->QueryContextMenu(menu, 0, kShellFirst, kShellLast, CMF_NORMAL))
        && findVerb(menu, cm.get(), kShellFirst, kShellLast, "unpinfromhome");
    DestroyMenu(menu);
    if (pinned) {
        const QMutexLocker lock(&g_quickAccessMutex);
        g_quickAccessIds.insert(quickAccessKey(item.path), item.idList);
    }
    return pinned;
#else
    Q_UNUSED(item)
    return false;
#endif
}

void setQuickAccessPinned(const QList<QuickAccessItem> &pinned)
{
#ifdef Q_OS_WIN
    QHash<QString, QByteArray> ids;
    for (const QuickAccessItem &item : pinned)
        ids.insert(quickAccessKey(item.path), item.idList);
    const QMutexLocker lock(&g_quickAccessMutex);
    g_quickAccessIds = std::move(ids);
#else
    Q_UNUSED(pinned)
#endif
}

void setClipboardFiles(const QStringList &paths, bool cut)
{
    auto *mime = new QMimeData;
    QList<QUrl> urls;
    for (const QString &p : paths)
        urls << QUrl::fromLocalFile(p);
    mime->setUrls(urls);
    // DROPEFFECT_MOVE (2) for cut, DROPEFFECT_COPY | DROPEFFECT_LINK (5) for copy – same as Explorer.
    const quint32 effect = cut ? 2u : 5u;
    QByteArray data(4, '\0');
    std::memcpy(data.data(), &effect, 4);
    mime->setData(QString::fromLatin1(kDropEffectMime), data);
    QGuiApplication::clipboard()->setMimeData(mime);
}

QStringList clipboardFiles(bool *cut)
{
    QStringList paths;
    if (cut)
        *cut = false;
    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    if (!mime || !mime->hasUrls())
        return paths;
    for (const QUrl &url : mime->urls()) {
        if (url.isLocalFile())
            paths << PathUtil::normalize(url.toLocalFile());
    }
    const QByteArray effect = mime->data(QString::fromLatin1(kDropEffectMime));
    if (cut && effect.size() >= 4) {
        quint32 value = 0;
        std::memcpy(&value, effect.constData(), 4);
        *cut = (value & 2u) && !(value & 1u);
    }
    return paths;
}

QIcon disconnectedDriveIcon()
{
    static QIcon icon;
    if (!icon.isNull())
        return icon;
#ifdef Q_OS_WIN
    // Stock icon of a disconnected network drive (drive with red cross, as in Explorer).
    for (const UINT size : {UINT(SHGSI_SMALLICON), UINT(SHGSI_LARGEICON)}) {
        SHSTOCKICONINFO sii{};
        sii.cbSize = sizeof(sii);
        if (FAILED(SHGetStockIconInfo(SIID_DRIVENETDISABLED, SHGSI_ICON | size, &sii)) || !sii.hIcon)
            continue;
        const QImage image = QImage::fromHICON(sii.hIcon);
        DestroyIcon(sii.hIcon);
        if (!image.isNull())
            icon.addPixmap(QPixmap::fromImage(image));
    }
#endif
    if (icon.isNull())
        icon = QFileIconProvider().icon(QFileIconProvider::Network);
    return icon;
}

#ifdef Q_OS_WIN
namespace {
// Message the shell sends to a window registered with watchDriveChanges().
const UINT kDriveChangeMessage = WM_APP + 0x4750;
} // namespace
#endif

quint32 watchDriveChanges(quintptr window)
{
#ifdef Q_OS_WIN
    // Mapping or disconnecting a network drive is only reported by the shell; no pidl with
    // fRecursive means "everywhere".
    SHChangeNotifyEntry entry = {nullptr, TRUE};
    return SHChangeNotifyRegister(reinterpret_cast<HWND>(window), SHCNRF_ShellLevel | SHCNRF_NewDelivery,
                                  SHCNE_DRIVEADD | SHCNE_DRIVEREMOVED | SHCNE_MEDIAINSERTED | SHCNE_MEDIAREMOVED,
                                  kDriveChangeMessage, 1, &entry);
#else
    Q_UNUSED(window);
    return 0;
#endif
}

void unwatchDriveChanges(quint32 id)
{
#ifdef Q_OS_WIN
    if (id)
        SHChangeNotifyDeregister(id);
#else
    Q_UNUSED(id);
#endif
}

bool isDriveChangeMessage(void *message)
{
#ifdef Q_OS_WIN
    const MSG *msg = static_cast<const MSG *>(message);
    if (msg->message == kDriveChangeMessage)
        return true;
    // Windows broadcasts the arrival and removal of volumes (USB, optical media, subst) to
    // all top-level windows.
    if (msg->message == WM_DEVICECHANGE
        && (msg->wParam == DBT_DEVICEARRIVAL || msg->wParam == DBT_DEVICEREMOVECOMPLETE) && msg->lParam) {
        return reinterpret_cast<const DEV_BROADCAST_HDR *>(msg->lParam)->dbch_devicetype == DBT_DEVTYP_VOLUME;
    }
#else
    Q_UNUSED(message);
#endif
    return false;
}

} // namespace ShellIntegration
