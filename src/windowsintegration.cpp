// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#include "windowsintegration.h"
#include "pathutil.h"

#include <QCoreApplication>
#include <QDir>
#include <QPointer>

#ifdef Q_OS_WIN
#include <windows.h>
#include <asyncinfo.h>
#include <inspectable.h>
#include <roapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <winstring.h>
#include <string>
#endif

namespace WindowsIntegration {

#ifdef Q_OS_WIN
namespace {

// Minimal COM smart pointer (as in shellintegration.cpp).
template <class T>
class ComPtr
{
public:
    ComPtr() = default;
    ~ComPtr() { reset(); }
    ComPtr(const ComPtr &) = delete;
    ComPtr &operator=(const ComPtr &) = delete;
    ComPtr(ComPtr &&other) noexcept : m_p(other.m_p) { other.m_p = nullptr; }
    void reset() { if (m_p) { m_p->Release(); m_p = nullptr; } }
    T **put() { reset(); return &m_p; }
    void **putVoid() { return reinterpret_cast<void **>(put()); }
    T *get() const { return m_p; }
    T *operator->() const { return m_p; }
    explicit operator bool() const { return m_p != nullptr; }
private:
    T *m_p = nullptr;
};

// Balances CoInitializeEx() (the GUI thread is usually initialized by Qt already).
struct ComScope
{
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~ComScope() { if (SUCCEEDED(hr)) CoUninitialize(); }
};

constexpr wchar_t kAppUserModelId[] = L"TomTitan.Grapple";
constexpr wchar_t kStartMenuShortcut[] = L"Grapple.lnk";

// Defined locally so that no special import library is needed.
const GUID kFOLDERID_UserPinned = {0x9e3995ab, 0x1f9c, 0x4f13, {0xb8, 0x27, 0x48, 0xb2, 0x4b, 0x6c, 0x71, 0x74}};
const PROPERTYKEY kPKEY_AppUserModel_ID = {{0x9f4c2855, 0x9f79, 0x4b39, {0xa8, 0xd0, 0xe1, 0xd4, 0x2d, 0xe1, 0xd5, 0xf3}}, 5};

// --- Shortcuts --------------------------------------------------------------

QString knownFolder(const KNOWNFOLDERID &id)
{
    PWSTR path = nullptr;
    QString result;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &path)) && path)
        result = PathUtil::normalize(QString::fromWCharArray(path));
    CoTaskMemFree(path);
    return result;
}

QString exePath()
{
    return PathUtil::normalize(QCoreApplication::applicationFilePath());
}

struct ShortcutInfo
{
    QString target; // file system target, empty for app pins (Store apps, File Explorer)
    QString appId;  // System.AppUserModel.ID of the shortcut, if set
};

// Reads a .lnk file. Requires COM.
bool readShortcut(const QString &path, ShortcutInfo *info)
{
    ComPtr<IShellLinkW> link;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, link.putVoid())))
        return false;
    ComPtr<IPersistFile> file;
    if (FAILED(link->QueryInterface(IID_IPersistFile, file.putVoid())))
        return false;
    const std::wstring native = PathUtil::toNative(path).toStdWString();
    if (FAILED(file->Load(native.c_str(), STGM_READ)))
        return false;

    wchar_t target[MAX_PATH] = {};
    if (link->GetPath(target, MAX_PATH, nullptr, SLGP_RAWPATH) == S_OK && target[0])
        info->target = PathUtil::normalize(QString::fromWCharArray(target));

    ComPtr<IPropertyStore> props;
    if (SUCCEEDED(link->QueryInterface(IID_IPropertyStore, props.putVoid()))) {
        PROPVARIANT value;
        PropVariantInit(&value);
        if (SUCCEEDED(props->GetValue(kPKEY_AppUserModel_ID, &value)) && value.vt == VT_LPWSTR && value.pwszVal)
            info->appId = QString::fromWCharArray(value.pwszVal);
        PropVariantClear(&value);
    }
    return true;
}

QString startMenuShortcutPath(bool allUsers)
{
    const QString programs = knownFolder(allUsers ? FOLDERID_CommonPrograms : FOLDERID_Programs);
    return programs.isEmpty() ? QString() : programs + QLatin1Char('/') + QString::fromWCharArray(kStartMenuShortcut);
}

// Whether the Start menu of the user or of all users has an entry for this Grapple.exe.
// A "Grapple.lnk" of another copy of Grapple does not count: adding replaces it. Requires COM.
bool hasStartMenuShortcut(bool allUsers)
{
    ShortcutInfo info;
    return readShortcut(startMenuShortcutPath(allUsers), &info) && PathUtil::equals(info.target, exePath());
}

// Taskbar pin of Grapple in "User Pinned\TaskBar", or an empty string. Requires COM.
QString taskbarPinShortcut()
{
    const QString pinned = knownFolder(kFOLDERID_UserPinned);
    if (pinned.isEmpty())
        return QString();
    const QDir dir(pinned + QStringLiteral("/TaskBar"));
    const QString exe = exePath();
    const QString appId = QString::fromWCharArray(kAppUserModelId);
    const QStringList links = dir.entryList({QStringLiteral("*.lnk")}, QDir::Files | QDir::Hidden);
    for (const QString &name : links) {
        ShortcutInfo info;
        const QString path = dir.filePath(name);
        if (!readShortcut(path, &info))
            continue;
        // Pins made through TaskbarManager or of a window with Grapple's AppUserModelID carry
        // the ID; older pins (before Grapple set one) only the path.
        if (info.appId.compare(appId, Qt::CaseInsensitive) == 0
            || (!info.target.isEmpty() && PathUtil::equals(info.target, exe)))
            return path;
    }
    return QString();
}

PIDLIST_ABSOLUTE parsePath(const QString &path)
{
    PIDLIST_ABSOLUTE pidl = nullptr;
    const std::wstring native = PathUtil::toNative(path).toStdWString();
    if (FAILED(SHParseDisplayName(native.c_str(), nullptr, &pidl, 0, nullptr)))
        return nullptr;
    return pidl;
}

// --- Undocumented taskbar pin list ------------------------------------------

// Interface of the taskbar pin list (CLSID_TaskbandPin), implemented by shell32.dll and
// used by Explorer's "Pin to taskbar" verb. Layout as of Windows 10 1809 up to Windows 11;
// only Modify() is called, the other methods are placeholders that keep the vtable layout.
enum PinnedListModifyCaller { PlmcExplorer = 4 };

struct IPinnedList3 : public IUnknown
{
    virtual HRESULT STDMETHODCALLTYPE EnumObjects(void *) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPinnableInfo(void *, int, void *, void *, void *, void *) = 0;
    virtual HRESULT STDMETHODCALLTYPE IsPinnable(void *, int) = 0;
    virtual HRESULT STDMETHODCALLTYPE Resolve(HWND, ULONG, PCIDLIST_ABSOLUTE, PIDLIST_ABSOLUTE *) = 0;
    virtual HRESULT STDMETHODCALLTYPE LegacyModify(PCIDLIST_ABSOLUTE, PCIDLIST_ABSOLUTE) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetChangeCount(ULONG *) = 0;
    virtual HRESULT STDMETHODCALLTYPE IsPinned(PCIDLIST_ABSOLUTE) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPinnedItem(PCIDLIST_ABSOLUTE, PIDLIST_ABSOLUTE *) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetAppIDForPinnedItem(PCIDLIST_ABSOLUTE, PWSTR *) = 0;
    virtual HRESULT STDMETHODCALLTYPE ItemChangeNotify(PCIDLIST_ABSOLUTE, PCIDLIST_ABSOLUTE) = 0;
    virtual HRESULT STDMETHODCALLTYPE UpdateForRemovedItemsAsNecessary() = 0;
    virtual HRESULT STDMETHODCALLTYPE PinShellLink(PCWSTR, IShellLinkW *) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPinnedItemForAppID(PCWSTR, PIDLIST_ABSOLUTE *) = 0;
    // (nullptr, item) pins, (item, nullptr) unpins.
    virtual HRESULT STDMETHODCALLTYPE Modify(PCIDLIST_ABSOLUTE unpin, PCIDLIST_ABSOLUTE pin,
                                             PinnedListModifyCaller caller) = 0;
};

const CLSID kCLSID_TaskbandPin = {0x90aa3a4e, 0x1cba, 0x4233, {0xb8, 0xbb, 0x53, 0x57, 0x73, 0xd4, 0x84, 0x49}};
const IID kIID_IPinnedList3 = {0x0dd79ae2, 0xd156, 0x45d4, {0x9e, 0xeb, 0x3b, 0x54, 0x97, 0x69, 0xe9, 0x40}};

bool modifyPinnedList(const QString &unpin, const QString &pin)
{
    ComPtr<IPinnedList3> pinnedList;
    if (FAILED(CoCreateInstance(kCLSID_TaskbandPin, nullptr, CLSCTX_INPROC_SERVER, kIID_IPinnedList3,
                                pinnedList.putVoid())))
        return false;
    PIDLIST_ABSOLUTE unpinId = unpin.isEmpty() ? nullptr : parsePath(unpin);
    PIDLIST_ABSOLUTE pinId = pin.isEmpty() ? nullptr : parsePath(pin);
    HRESULT hr = E_INVALIDARG;
    if (unpinId || pinId)
        hr = pinnedList->Modify(unpinId, pinId, PlmcExplorer);
    CoTaskMemFree(unpinId);
    CoTaskMemFree(pinId);
    return SUCCEEDED(hr);
}

// --- TaskbarManager (WinRT, Windows.UI.Shell) -------------------------------
// llvm-mingw has no header for Windows.UI.Shell, so the ABI interfaces are declared here.
// IIDs and method order from the Windows metadata (Windows.UI.Shell.winmd); the IIDs of the
// parameterized types are derived from their signatures as WinRT specifies.

struct IAsyncOperationBool;

// AsyncOperationCompletedHandler<Boolean>
struct IAsyncOperationCompletedHandlerBool : public IUnknown
{
    virtual HRESULT STDMETHODCALLTYPE Invoke(IAsyncOperationBool *operation, AsyncStatus status) = 0;
};

// IAsyncOperation<Boolean>
struct IAsyncOperationBool : public IInspectable
{
    virtual HRESULT STDMETHODCALLTYPE put_Completed(IAsyncOperationCompletedHandlerBool *handler) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Completed(IAsyncOperationCompletedHandlerBool **handler) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetResults(boolean *result) = 0;
};

struct ITaskbarManager : public IInspectable
{
    virtual HRESULT STDMETHODCALLTYPE get_IsSupported(boolean *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_IsPinningAllowed(boolean *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE IsCurrentAppPinnedAsync(IAsyncOperationBool **operation) = 0;
    virtual HRESULT STDMETHODCALLTYPE IsAppListEntryPinnedAsync(IInspectable *entry, IAsyncOperationBool **operation) = 0;
    virtual HRESULT STDMETHODCALLTYPE RequestPinCurrentAppAsync(IAsyncOperationBool **operation) = 0;
    virtual HRESULT STDMETHODCALLTYPE RequestPinAppListEntryAsync(IInspectable *entry, IAsyncOperationBool **operation) = 0;
};

struct ITaskbarManagerStatics : public IInspectable
{
    virtual HRESULT STDMETHODCALLTYPE GetDefault(ITaskbarManager **manager) = 0;
};

const IID kIID_ITaskbarManagerStatics = {0xdb32ab74, 0xde52, 0x4fe6, {0xb7, 0xb6, 0x95, 0xff, 0x9f, 0x83, 0x95, 0xdf}};
// Marker interface: present if TaskbarManager supports desktop (Win32) apps.
const IID kIID_ITaskbarManagerDesktopAppSupportStatics = {0xcdfefd63, 0xe879, 0x4134, {0xb9, 0xa7, 0x82, 0x83, 0xf0, 0x5f, 0x94, 0x80}};
const IID kIID_AsyncOperationCompletedHandlerBool = {0xc1d3d1a2, 0xae17, 0x5a5f, {0xb5, 0xa2, 0xbd, 0xcc, 0x88, 0x44, 0x88, 0x9a}};
const IID kIID_IAgileObject = {0x94ea2b94, 0xe9cc, 0x49e0, {0xc0, 0xff, 0xee, 0x64, 0xca, 0x8f, 0x5b, 0x90}};

// Default TaskbarManager, if it supports desktop apps. Requires COM.
ComPtr<ITaskbarManager> taskbarManager()
{
    ComPtr<ITaskbarManager> manager;
    static const wchar_t className[] = L"Windows.UI.Shell.TaskbarManager";
    HSTRING name = nullptr;
    if (FAILED(WindowsCreateString(className, UINT32(wcslen(className)), &name)))
        return manager;
    ComPtr<IUnknown> marker;
    ComPtr<ITaskbarManagerStatics> statics;
    if (SUCCEEDED(RoGetActivationFactory(name, kIID_ITaskbarManagerDesktopAppSupportStatics, marker.putVoid()))
        && SUCCEEDED(RoGetActivationFactory(name, kIID_ITaskbarManagerStatics, statics.putVoid()))) {
        statics->GetDefault(manager.put());
    }
    WindowsDeleteString(name);
    return manager;
}

// Completion handler of RequestPinCurrentAppAsync(). Windows calls it on a thread pool
// thread (it is agile), so the result is forwarded to the GUI thread.
class PinCompletedHandler final : public IAsyncOperationCompletedHandlerBool
{
public:
    PinCompletedHandler(QObject *receiver, const std::function<void(bool)> &done)
        : m_receiver(receiver), m_done(done)
    {
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **object) override
    {
        if (!object)
            return E_POINTER;
        if (IsEqualIID(iid, IID_IUnknown) || IsEqualIID(iid, kIID_AsyncOperationCompletedHandlerBool)
            || IsEqualIID(iid, kIID_IAgileObject)) {
            *object = static_cast<IAsyncOperationCompletedHandlerBool *>(this);
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ULONG(InterlockedIncrement(&m_refs)); }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const LONG refs = InterlockedDecrement(&m_refs);
        if (refs == 0)
            delete this;
        return ULONG(refs);
    }

    HRESULT STDMETHODCALLTYPE Invoke(IAsyncOperationBool *operation, AsyncStatus status) override
    {
        boolean result = false;
        if (status == Completed && operation && FAILED(operation->GetResults(&result)))
            result = false;
        const QPointer<QObject> receiver = m_receiver;
        const std::function<void(bool)> done = m_done;
        const bool pinned = result;
        QMetaObject::invokeMethod(QCoreApplication::instance(), [receiver, done, pinned]() {
            if (receiver)
                done(pinned);
        }, Qt::QueuedConnection);
        return S_OK;
    }

private:
    ~PinCompletedHandler() = default;

    LONG m_refs = 1;
    QPointer<QObject> m_receiver; // created in the GUI thread, only copied in Invoke()
    std::function<void(bool)> m_done;
};

} // namespace
#endif

bool isSupported()
{
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

QString appUserModelId()
{
#ifdef Q_OS_WIN
    return QString::fromWCharArray(kAppUserModelId);
#else
    return QString();
#endif
}

void applyAppUserModelId()
{
#ifdef Q_OS_WIN
    SetCurrentProcessExplicitAppUserModelID(kAppUserModelId);
#endif
}

bool isInStartMenu()
{
#ifdef Q_OS_WIN
    const ComScope com;
    return hasStartMenuShortcut(false) || hasStartMenuShortcut(true);
#else
    return false;
#endif
}

bool setInStartMenu(bool add, bool allUsers)
{
#ifdef Q_OS_WIN
    const ComScope com;
    if (!add) {
        bool ok = true;
        for (const bool common : {false, true}) {
            if (!hasStartMenuShortcut(common))
                continue;
            const std::wstring shortcut = PathUtil::toNative(startMenuShortcutPath(common)).toStdWString();
            if (DeleteFileW(shortcut.c_str()))
                SHChangeNotify(SHCNE_DELETE, SHCNF_PATHW, shortcut.c_str(), nullptr);
            else
                ok = false;
        }
        return ok;
    }

    const QString path = startMenuShortcutPath(allUsers);
    if (path.isEmpty())
        return false;
    const std::wstring nativePath = PathUtil::toNative(path).toStdWString();

    // Like the shortcut an installer creates (see "How to add shortcuts to the Start menu" and
    // "Application User Model IDs" in the Windows documentation).
    ComPtr<IShellLinkW> link;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, link.putVoid())))
        return false;
    const QString exe = exePath();
    const std::wstring nativeExe = PathUtil::toNative(exe).toStdWString();
    const std::wstring nativeDir = PathUtil::toNative(PathUtil::parentOf(exe)).toStdWString();
    link->SetPath(nativeExe.c_str());
    link->SetWorkingDirectory(nativeDir.c_str());
    link->SetDescription(L"Grapple");

    ComPtr<IPropertyStore> props;
    if (FAILED(link->QueryInterface(IID_IPropertyStore, props.putVoid())))
        return false;
    PROPVARIANT value;
    PropVariantInit(&value);
    value.vt = VT_LPWSTR;
    if (FAILED(SHStrDupW(kAppUserModelId, &value.pwszVal)))
        return false;
    const HRESULT setHr = props->SetValue(kPKEY_AppUserModel_ID, value);
    PropVariantClear(&value);
    if (FAILED(setHr) || FAILED(props->Commit()))
        return false;

    ComPtr<IPersistFile> file;
    if (FAILED(link->QueryInterface(IID_IPersistFile, file.putVoid()))
        || FAILED(file->Save(nativePath.c_str(), TRUE)))
        return false;
    SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW, nativePath.c_str(), nullptr);
    return true;
#else
    Q_UNUSED(add);
    Q_UNUSED(allUsers);
    return false;
#endif
}

bool isPinnedToTaskbar()
{
#ifdef Q_OS_WIN
    const ComScope com;
    return !taskbarPinShortcut().isEmpty();
#else
    return false;
#endif
}

bool canRequestPinToTaskbar()
{
#ifdef Q_OS_WIN
    const ComScope com;
    const ComPtr<ITaskbarManager> manager = taskbarManager();
    boolean supported = false;
    boolean allowed = false;
    return manager && SUCCEEDED(manager->get_IsSupported(&supported)) && supported
        && SUCCEEDED(manager->get_IsPinningAllowed(&allowed)) && allowed;
#else
    return false;
#endif
}

bool requestPinToTaskbar(QObject *receiver, const std::function<void(bool pinned)> &done)
{
#ifdef Q_OS_WIN
    const ComScope com;
    const ComPtr<ITaskbarManager> manager = taskbarManager();
    ComPtr<IAsyncOperationBool> operation;
    if (!manager || FAILED(manager->RequestPinCurrentAppAsync(operation.put())) || !operation)
        return false;
    // The operation holds the handler until it has completed.
    auto *handler = new PinCompletedHandler(receiver, done);
    const HRESULT hr = operation->put_Completed(handler);
    handler->Release();
    return SUCCEEDED(hr);
#else
    Q_UNUSED(receiver);
    Q_UNUSED(done);
    return false;
#endif
}

bool pinToTaskbarDirectly()
{
#ifdef Q_OS_WIN
    const ComScope com;
    // Windows creates the pin shortcut itself (named after the FileDescription of the version
    // resource). Outside of Explorer, Windows 10/11 answer with S_OK but ignore the request
    // (the handler's IExplorerCommand::GetState reports ECS_HIDDEN, invoking it through
    // Explorer's automation objects has no effect either), hence the check afterwards.
    return modifyPinnedList(QString(), exePath()) && !taskbarPinShortcut().isEmpty();
#else
    return false;
#endif
}

bool unpinFromTaskbar()
{
#ifdef Q_OS_WIN
    const ComScope com;
    // The pin list identifies its entries by their shortcuts.
    const QString shortcut = taskbarPinShortcut();
    if (shortcut.isEmpty())
        return true;
    return modifyPinnedList(shortcut, QString()) && taskbarPinShortcut().isEmpty();
#else
    return false;
#endif
}

} // namespace WindowsIntegration
