// ==WindhawkMod==
// @id              explorer-multipane
// @name            资源管理器多窗格
// @description     在 Windows 11 资源管理器的文件列表区域内嵌独立 Shell 文件视图
// @version         0.3.8
// @author          Ancho
// @github          https://github.com/Ancho5515/sidebar
// @license         MIT
// @include         explorer.exe
// @architecture    amd64
// @compilerOptions -lcomctl32 -lole32 -loleaut32 -lshell32 -luuid -lgdi32 -ladvapi32 -luxtheme
// ==/WindhawkMod==

// ==WindhawkModReadme==
/*
# 资源管理器多窗格

在资源管理器中按 `Alt+空格`，选择「多窗格」及所需布局。分栏后，可使用文件区上方的图标切换布局，拖动分隔线调整大小。图标悬停显示名称。

每个窗格都有独立的地址栏、图标按钮和状态栏。蓝色线标出当前窗格，点击左侧导航树的文件夹在当前窗格打开。原生顶栏的地址、搜索和命令仍对应主窗格。需要在主窗格打开附加窗格的当前目录时，可使用附加窗格底部的文件夹图标。
*/
// ==/WindhawkModReadme==

// ==WindhawkModSettings==
// - startupLayout: 0
//   $name: 初始布局
//   $description: 从单窗格开始时，可通过窗口系统菜单手动开启分栏。
//   $options:
//   - 0: 原生单窗格
//   - 1: 左右双窗格
//   - 2: 上下双窗格
//   - 3: 四窗格
//   - 4: 恢复主目录对应的工作区
// - rememberWorkspace: false
//   $name: 保存目录工作区
//   $description: 将布局、分隔比例、附加窗格路径保存在本机 Windhawk 数据目录。
// ==/WindhawkModSettings==

// SPDX-License-Identifier: MIT

#include <windows.h>
#include <winternl.h>
#include <windowsx.h>
#include <commctrl.h>
#include <exdisp.h>
#include <exdispid.h>
#include <shldisp.h>
#include <shdispid.h>
#include <shlguid.h>
#include <shlobj.h>
#include <uxtheme.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <cwchar>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace {

using Microsoft::WRL::ComPtr;
constexpr UINT_PTR kSubclassId = 1;
constexpr UINT kMenuRoot = 0xA590;
constexpr UINT kMenuFirst = 0xA5A0;
constexpr UINT kLayoutButton = 100;
constexpr UINT kBack = 200, kForward = 201, kUp = 202, kRefresh = 203, kGo = 204, kOpenInPrimary = 205;
constexpr UINT kCut = 206, kCopy = 207, kPaste = 208, kChangeView = 209;
constexpr UINT kNavigationResult = WM_APP + 1;
constexpr UINT kContentsChanged = WM_APP + 2;
constexpr unsigned kPrimaryPane = 3;
constexpr int kDividerThickness = 5;
constexpr wchar_t kTabClass[] = L"ShellTabWindowClass";
constexpr wchar_t kNativeHostClass[] = L"DUIViewWndClassName";
constexpr wchar_t kViewClass[] = L"SHELLDLL_DefView";
constexpr wchar_t kSurfaceClass[] = L"Ancho.ExplorerMultiPane.Surface.2";
constexpr wchar_t kHotButton[] = L"Ancho.ExplorerMultiPane.ButtonHot";
constexpr wchar_t kMenuTitle[] = L"多窗格";
constexpr std::array kLayoutNames{L"原生单窗格", L"左右双窗格", L"上下双窗格", L"四窗格"};
constexpr std::array kPaneCommands{
    L"后退", L"前进", L"上一级", L"刷新", L"转到", L"在主窗格打开",
    L"剪切", L"复制", L"粘贴", L"切换详细信息和缩略图",
};
constexpr std::array kPaneIcons{
    L'\uE72B', L'\uE72A', L'\uE74A', L'\uE72C', L'\uE8AD', L'\uE8DA',
    L'\uE8C6', L'\uE8C8', L'\uE77F', L'\uECA5',
};

enum class Layout : unsigned { Single, LeftRight, TopBottom, Grid };
enum class SurfaceKind { Bar, Pane, Footer, DividerX, DividerY };

constexpr unsigned ExtraCount(Layout layout) {
    if (layout == Layout::Single) return 0;
    return layout == Layout::Grid ? 3 : 1;
}

struct SavedLayout {
    Layout mode = Layout::Single;
    int horizontal = 500;
    int vertical = 500;
    std::array<std::wstring, 3> paths;
};

std::atomic<bool> g_running{false};
unsigned g_startupLayout;
bool g_rememberWorkspace;
HINSTANCE g_module;
UINT g_attachMessage;
UINT g_detachMessage;
UINT g_refreshMessage;
UINT g_listaryMessage;
decltype(&CreateWindowExW) g_createWindowExW;

bool DescendantOrSelf(HWND parent, HWND window) {
    return parent && window && (parent == window || IsChild(parent, window));
}

void Position(HWND window, const RECT& area, UINT flags = 0) {
    SetWindowPos(window, nullptr, area.left, area.top, area.right - area.left, area.bottom - area.top,
                 flags | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

// A stalled or reentrant apartment keeps its callback code mapped until Explorer exits.
void KeepModuleMapped() {
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                       reinterpret_cast<PCWSTR>(&KeepModuleMapped), &module);
}

bool HasClass(HWND window, PCWSTR expected) {
    wchar_t name[80];
    return GetClassNameW(window, name, ARRAYSIZE(name)) && wcscmp(name, expected) == 0;
}

bool IsExplorerFrame(HWND window) {
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    return process == GetCurrentProcessId() && GetAncestor(window, GA_ROOT) == window &&
           HasClass(window, L"CabinetWClass");
}

HWND FrontTab(HWND frame) {
    // Explorer keeps inactive tabs visible behind the selected tab on some builds.
    for (HWND tab = nullptr; (tab = FindWindowExW(frame, tab, kTabClass, nullptr));) {
        if (GetWindowThreadProcessId(tab, nullptr) == GetCurrentThreadId() &&
            (GetWindowLongPtrW(tab, GWL_STYLE) & WS_VISIBLE)) return tab;
    }
    return nullptr;
}

struct Slot {
    HWND parent = nullptr;
    HWND view = nullptr;
};

HWND TabForFileSlot(HWND parent) {
    if (!HasClass(parent, L"CtrlNotifySink")) return nullptr;
    HWND direct = GetParent(parent);
    HWND dui = GetParent(direct);
    HWND tab = GetParent(dui);
    return HasClass(direct, L"DirectUIHWND") && HasClass(dui, kNativeHostClass) && HasClass(tab, kTabClass)
               ? tab : nullptr;
}

Slot FindSlot(HWND tab, bool requireFullSize = true) {
    HWND duiView = FindWindowExW(tab, nullptr, kNativeHostClass, nullptr);
    if (!duiView) return {};
    HWND directUI = FindWindowExW(duiView, nullptr, L"DirectUIHWND", nullptr);
    if (!directUI) return {};
    Slot slot;
    for (HWND sink = nullptr; (sink = FindWindowExW(directUI, sink, L"CtrlNotifySink", nullptr));) {
        HWND view = FindWindowExW(sink, nullptr, kViewClass, nullptr);
        if (!view || !(GetWindowLongPtrW(view, GWL_STYLE) & WS_VISIBLE)) continue;
        RECT bounds{}, client{};
        GetWindowRect(view, &bounds);
        MapWindowPoints(HWND_DESKTOP, sink, reinterpret_cast<POINT*>(&bounds), 2);
        GetClientRect(sink, &client);
        if (slot.view || IsRectEmpty(&client) || (requireFullSize && !EqualRect(&bounds, &client)) ||
            GetWindowThreadProcessId(view, nullptr) != GetCurrentThreadId() ||
            GetWindowThreadProcessId(sink, nullptr) != GetCurrentThreadId()) return {};
        slot = {sink, view};
    }
    return slot;
}

using Pidl = std::unique_ptr<ITEMIDLIST, decltype(&CoTaskMemFree)>;

ComPtr<IShellBrowser> FindPrimaryBrowser(HWND tab, ComPtr<IServiceProvider>* provider = nullptr,
                                       ComPtr<IDispatch>* automation = nullptr) {
    HWND frame = GetAncestor(tab, GA_ROOT);
    ComPtr<IShellWindows> windows;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER,
                                IID_PPV_ARGS(windows.GetAddressOf())))) return {};
    long count = 0;
    if (FAILED(windows->get_Count(&count))) return {};
    for (long i = 0; i < count; ++i) {
        VARIANT index{};
        index.vt = VT_I4;
        index.lVal = i;
        ComPtr<IDispatch> item;
        ComPtr<IWebBrowser2> web;
        SHANDLE_PTR frameId = 0;
        if (FAILED(windows->Item(index, item.GetAddressOf())) || !item ||
            FAILED(item.As(&web)) || FAILED(web->get_HWND(&frameId)) ||
            reinterpret_cast<HWND>(frameId) != frame) continue;
        ComPtr<IServiceProvider> services;
        ComPtr<IShellBrowser> browser;
        HWND tabWindow = nullptr;
        if (FAILED(item.As(&services)) ||
            FAILED(services->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(browser.GetAddressOf()))) ||
            FAILED(browser->GetWindow(&tabWindow)) || tabWindow != tab) continue;
        if (provider) *provider = std::move(services);
        if (automation) *automation = std::move(item);
        return browser;
    }
    return {};
}

Pidl FolderOfView(IShellView* view) {
    ComPtr<IFolderView> folder;
    ComPtr<IPersistFolder2> persist;
    PIDLIST_ABSOLUTE pidl = nullptr;
    if (view && SUCCEEDED(view->QueryInterface(IID_PPV_ARGS(folder.GetAddressOf()))) &&
        SUCCEEDED(folder->GetFolder(IID_PPV_ARGS(persist.GetAddressOf())))) persist->GetCurFolder(&pidl);
    return Pidl(pidl, CoTaskMemFree);
}

Pidl PrimaryFolder(HWND tab, HWND nativeView) {
    auto browser = FindPrimaryBrowser(tab);
    ComPtr<IShellView> view;
    HWND actual = nullptr;
    if (browser && SUCCEEDED(browser->QueryActiveShellView(view.GetAddressOf())) && view &&
        SUCCEEDED(view->GetWindow(&actual)) && actual == nativeView) return FolderOfView(view.Get());
    return Pidl(nullptr, CoTaskMemFree);
}

std::wstring ParsingName(PCIDLIST_ABSOLUTE folder) {
    PWSTR path = nullptr;
    if (folder) SHGetNameFromIDList(folder, SIGDN_DESKTOPABSOLUTEPARSING, &path);
    std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> owned(path, CoTaskMemFree);
    return path ? std::wstring(path) : std::wstring{};
}

std::wstring AddressText(PCIDLIST_ABSOLUTE folder, const std::wstring& parsingName) {
    if (!parsingName.starts_with(L"::{")) return parsingName;
    PWSTR name = nullptr;
    if (folder) SHGetNameFromIDList(folder, SIGDN_NORMALDISPLAY, &name);
    std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> owned(name, CoTaskMemFree);
    return name ? std::wstring(name) : parsingName;
}

Pidl ParseFolder(PCWSTR path) {
    PIDLIST_ABSOLUTE pidl = nullptr;
    SFGAOF attrs = 0;
    if (path[0]) SHParseDisplayName(path, nullptr, &pidl, SFGAO_FOLDER, &attrs);
    Pidl result(pidl, CoTaskMemFree);
    if (!(attrs & SFGAO_FOLDER)) result.reset();
    return result;
}

std::wstring WorkspaceKey(std::wstring_view path) {
    uint64_t hash = 14695981039346656037ULL;
    for (wchar_t ch : path) hash = (hash ^ static_cast<uint16_t>(ch)) * 1099511628211ULL;
    wchar_t key[36];
    swprintf(key, ARRAYSIZE(key), L"workspace_v1_%016llx", static_cast<unsigned long long>(hash));
    return key;
}

constexpr wchar_t kFieldSeparator = L'\x1f';
constexpr size_t kMaxStoredPath = 4096;

bool CanStorePath(std::wstring_view path) {
    return path.size() <= kMaxStoredPath && path.find_first_of(L"\x1f\r\n") == std::wstring_view::npos;
}

SavedLayout ReadWorkspace(const std::wstring& primary) {
    SavedLayout saved;
    if (primary.empty() || !CanStorePath(primary)) return saved;
    const auto key = WorkspaceKey(primary);
    std::wstring buffer(4 * kMaxStoredPath + 32, L'\0');
    size_t chars = Wh_GetStringValue(key.c_str(), buffer.data(), buffer.size());
    if (chars == 0 || chars >= buffer.size()) return saved;
    buffer.resize(chars);
    std::array<std::wstring_view, 7> fields;
    std::wstring_view remainder(buffer);
    for (size_t i = 0; i < fields.size() - 1; ++i) {
        size_t separator = remainder.find(kFieldSeparator);
        if (separator == std::wstring_view::npos) return saved;
        fields[i] = remainder.substr(0, separator);
        remainder.remove_prefix(separator + 1);
    }
    fields.back() = remainder;
    if (fields[3] != primary) return saved;
    auto number = [](std::wstring_view field) {
        if (field.empty() || field.size() > 3) return -1;
        int result = 0;
        for (wchar_t ch : field) {
            if (ch < L'0' || ch > L'9') return -1;
            result = 10 * result + ch - L'0';
        }
        return result;
    };
    int mode = number(fields[0]);
    int horizontal = number(fields[1]);
    int vertical = number(fields[2]);
    if (mode < 0 || mode > 3 || horizontal < 1 || horizontal > 999 || vertical < 1 || vertical > 999) return saved;
    saved.mode = static_cast<Layout>(mode);
    saved.horizontal = horizontal;
    saved.vertical = vertical;
    for (unsigned i = 0; i < saved.paths.size(); ++i) {
        if (CanStorePath(fields[i + 4])) saved.paths[i] = fields[i + 4];
    }
    return saved;
}

void SaveWorkspace(const std::wstring& primary, const SavedLayout& saved) {
    if (!g_running || !g_rememberWorkspace || primary.empty() || !CanStorePath(primary)) return;
    auto value = std::to_wstring(static_cast<unsigned>(saved.mode)) + kFieldSeparator +
                 std::to_wstring(saved.horizontal) + kFieldSeparator + std::to_wstring(saved.vertical) +
                 kFieldSeparator + primary;
    for (const auto& path : saved.paths) {
        value.push_back(kFieldSeparator);
        if (CanStorePath(path)) value += path;
    }
    Wh_SetStringValue(WorkspaceKey(primary).c_str(), value.c_str());
}

class NavigationEvents final : public IExplorerBrowserEvents {
public:
    explicit NavigationEvents(HWND window) : window_(window) {}
    void Disconnect() { window_ = nullptr; }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** result) override {
        if (!result) return E_POINTER;
        *result = nullptr;
        if (iid != IID_IUnknown && iid != IID_IExplorerBrowserEvents) return E_NOINTERFACE;
        *result = static_cast<IExplorerBrowserEvents*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG remaining = --refs_;
        if (!remaining) delete this;
        return remaining;
    }
    HRESULT STDMETHODCALLTYPE OnNavigationPending(PCIDLIST_ABSOLUTE) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnViewCreated(IShellView*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnNavigationComplete(PCIDLIST_ABSOLUTE) override { return Report(true); }
    HRESULT STDMETHODCALLTYPE OnNavigationFailed(PCIDLIST_ABSOLUTE) override { return Report(false); }

private:
    HRESULT Report(bool ok) {
        HWND window = window_;
        if (window) PostMessageW(window, kNavigationResult, ok, 0);
        return S_OK;
    }
    std::atomic<ULONG> refs_{1};
    std::atomic<HWND> window_;
};

class PaneDispatchEvents final : public IDispatch {
public:
    PaneDispatchEvents(HWND window, REFIID eventIid) : window_(window), eventIid_(eventIid) {}
    void Disconnect() { window_ = nullptr; }
    void Acknowledge() { queued_ = false; }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** result) override {
        if (!result) return E_POINTER;
        *result = nullptr;
        if (iid != IID_IUnknown && iid != IID_IDispatch && iid != eventIid_) return E_NOINTERFACE;
        *result = static_cast<IDispatch*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG remaining = --refs_;
        if (!remaining) delete this;
        return remaining;
    }
    HRESULT STDMETHODCALLTYPE GetTypeInfoCount(UINT* count) override {
        if (!count) return E_POINTER;
        *count = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetTypeInfo(UINT, LCID, ITypeInfo**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetIDsOfNames(REFIID, LPOLESTR*, UINT, LCID, DISPID*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Invoke(DISPID id, REFIID, LCID, WORD, DISPPARAMS*, VARIANT*, EXCEPINFO*, UINT*) override {
        HWND window = window_;
        if (!window) return S_OK;
        if (eventIid_ == DIID_DWebBrowserEvents2) {
            if (id == DISPID_NAVIGATECOMPLETE2 || id == DISPID_DOCUMENTCOMPLETE) {
                PostMessageW(window, kNavigationResult, TRUE, id == DISPID_DOCUMENTCOMPLETE);
            }
        } else if (id == DISPID_SELECTIONCHANGED || id == DISPID_FILELISTENUMDONE || id == DISPID_CONTENTSCHANGED) {
            if (!queued_.exchange(true) && !PostMessageW(window, kContentsChanged, 0, 0)) queued_ = false;
        }
        return S_OK;
    }

private:
    std::atomic<ULONG> refs_{1};
    std::atomic<HWND> window_;
    std::atomic<bool> queued_{false};
    const IID eventIid_;
};

struct PaneConnection {
    ComPtr<IConnectionPoint> point;
    ComPtr<PaneDispatchEvents> sink;
    DWORD cookie = 0;

    void Connect(IUnknown* object, HWND window, REFIID eventIid) {
        ComPtr<IConnectionPointContainer> container;
        if (!object || FAILED(object->QueryInterface(IID_PPV_ARGS(container.GetAddressOf()))) ||
            FAILED(container->FindConnectionPoint(eventIid, point.GetAddressOf()))) return;
        sink.Attach(new (std::nothrow) PaneDispatchEvents(window, eventIid));
        if (!sink || FAILED(point->Advise(sink.Get(), &cookie))) {
            point.Reset();
            sink.Reset();
        }
    }

    void Disconnect() {
        if (sink) sink->Disconnect();
        if (point && FAILED(point->Unadvise(cookie))) KeepModuleMapped();
        point.Reset();
        sink.Reset();
    }
};

struct Workspace;

struct Surface {
    Workspace* owner;
    SurfaceKind kind;
    unsigned index = 0;
    HWND window = nullptr;
};

struct Pane {
    Pane(Workspace* owner, unsigned index)
        : surface{owner, SurfaceKind::Pane, index}, footer{owner, SurfaceKind::Footer, index} {}

    bool IsPrimary() const { return surface.index == kPrimaryPane; }
    unsigned Activity() const { return IsPrimary() ? 0 : surface.index + 1; }

    Surface surface;
    Surface footer;
    HWND address = nullptr;
    HWND status = nullptr;
    HWND observedView = nullptr;
    int itemCount = -2;
    int selectedCount = -2;
    RECT addressBounds{};
    std::array<HWND, kPaneCommands.size()> buttons{};
    std::wstring location;
    std::wstring displayAddress;
    Pidl folder{nullptr, CoTaskMemFree};
    PaneConnection contents;
    ComPtr<IExplorerBrowser> browser;
    ComPtr<NavigationEvents> events;
    DWORD cookie = 0;
    bool advised = false;
    bool initialized = false;
    FOLDERVIEWMODE mode = FVM_DETAILS;
    int iconSize = 16;
};

struct InputHooks {
    HHOOK messages = nullptr;
    HHOOK focus = nullptr;
    HHOOK listaryReply = nullptr;
    HWINEVENTHOOK parentChange = nullptr;
    unsigned users = 0;
};

thread_local InputHooks g_input;

LRESULT CALLBACK SurfaceProc(HWND, UINT, WPARAM, LPARAM);
LRESULT CALLBACK MessageHook(int, WPARAM, LPARAM);
LRESULT CALLBACK FocusHook(int, WPARAM, LPARAM);
LRESULT CALLBACK ListaryReplyHook(int, WPARAM, LPARAM);
void CALLBACK ParentChangeHook(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD);

LRESULT CALLBACK IconButtonProc(HWND window, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    // DrawIconButton 会覆盖整个按钮，避免系统在两次绘制间先擦成浅色。
    if (msg == WM_ERASEBKGND) return TRUE;
    if (msg == WM_MOUSEMOVE && !GetPropW(window, kHotButton)) {
        TRACKMOUSEEVENT mouse{sizeof(mouse), TME_LEAVE, window, 0};
        if (TrackMouseEvent(&mouse)) {
            SetPropW(window, kHotButton, reinterpret_cast<HANDLE>(1));
            InvalidateRect(window, nullptr, FALSE);
        }
    } else if (msg == WM_MOUSELEAVE || msg == WM_ENABLE || msg == WM_NCDESTROY) {
        RemovePropW(window, kHotButton);
        if (msg == WM_NCDESTROY) RemoveWindowSubclass(window, IconButtonProc, kSubclassId);
        else InvalidateRect(window, nullptr, FALSE);
    }
    return DefSubclassProc(window, msg, wp, lp);
}

bool EnableInputHooks() {
    if (!g_input.users) {
        DWORD thread = GetCurrentThreadId();
        g_input.messages = SetWindowsHookExW(WH_GETMESSAGE, MessageHook, nullptr, thread);
        if (!g_input.messages) return false;
        g_input.focus = SetWindowsHookExW(WH_CBT, FocusHook, nullptr, thread);
        g_input.parentChange = SetWinEventHook(EVENT_OBJECT_PARENTCHANGE, EVENT_OBJECT_PARENTCHANGE, g_module,
                                               ParentChangeHook, GetCurrentProcessId(), thread, WINEVENT_INCONTEXT);
        if (!g_input.focus || !g_input.parentChange) {
            if (g_input.parentChange) UnhookWinEvent(g_input.parentChange);
            if (g_input.focus) UnhookWindowsHookEx(g_input.focus);
            UnhookWindowsHookEx(g_input.messages);
            g_input = {};
            return false;
        }
        if (g_listaryMessage) g_input.listaryReply = SetWindowsHookExW(WH_CALLWNDPROCRET, ListaryReplyHook, nullptr, thread);
    }
    ++g_input.users;
    return true;
}

void DisableInputHooks() {
    if (--g_input.users == 0) {
        UnhookWinEvent(g_input.parentChange);
        if (g_input.listaryReply) UnhookWindowsHookEx(g_input.listaryReply);
        UnhookWindowsHookEx(g_input.messages);
        UnhookWindowsHookEx(g_input.focus);
        g_input = {};
    }
}

bool IsDark() {
    DWORD value = 1, size = sizeof(value);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &size);
    return value == 0;
}

int Density(HWND window) {
    UINT dpi = GetDpiForWindow(window);
    return dpi ? dpi : USER_DEFAULT_SCREEN_DPI;
}

int Scale(int logical, int dpi) { return MulDiv(logical, dpi, USER_DEFAULT_SCREEN_DPI); }

int Cut(int length, int ratio, int minimum) {
    return std::clamp(MulDiv(length, ratio, 1000), minimum, length - minimum);
}

struct Geometry {
    RECT bar{}, xDivider{}, yDivider{};
    RECT primaryView{};
    std::array<RECT, 4> cells{};
    bool visible = false;
};

int PaneHeaderHeight(int dpi) { return Scale(32, dpi); }
int PaneFooterHeight(int dpi) { return Scale(24, dpi); }

Geometry CalculateGeometry(RECT rect, int dpi, const SavedLayout& saved) {
    Geometry geometry;
    geometry.primaryView = rect;
    const bool columns = saved.mode == Layout::LeftRight || saved.mode == Layout::Grid;
    const bool rows = saved.mode == Layout::TopBottom || saved.mode == Layout::Grid;
    const int gap = Scale(kDividerThickness, dpi);
    const int bar = Scale(28, dpi);
    const int minWidth = Scale(252, dpi);
    const int minHeight = Scale(132, dpi);
    const int width = rect.right;
    const int height = rect.bottom - bar;
    if (saved.mode == Layout::Single || width < (columns ? 2 * minWidth + gap : minWidth) ||
        height < (rows ? 2 * minHeight + gap : minHeight)) return geometry;
    geometry.visible = true;
    geometry.bar = {0, 0, width, bar};
    const int x = columns ? Cut(width - gap, saved.horizontal, minWidth) : width;
    const int y = rows ? bar + Cut(height - gap, saved.vertical, minHeight) : rect.bottom;
    geometry.cells[0] = {0, bar, x, y};
    geometry.primaryView = {0, bar + PaneHeaderHeight(dpi), x, y - PaneFooterHeight(dpi)};
    if (columns) {
        geometry.xDivider = {x, bar, x + gap, rect.bottom};
        geometry.cells[1] = {x + gap, bar, width, y};
    }
    if (rows) {
        geometry.yDivider = {0, y, width, y + gap};
        geometry.cells[columns ? 2 : 1] = {0, y + gap, x, rect.bottom};
        if (columns) geometry.cells[3] = {x + gap, y + gap, width, rect.bottom};
    }
    return geometry;
}

struct Workspace : std::enable_shared_from_this<Workspace> {
    explicit Workspace(HWND tab) : tab_(tab) {}

    static std::shared_ptr<Workspace> Get(HWND tab) {
        DWORD_PTR data = 0;
        if (!GetWindowSubclass(tab, TabProc, kSubclassId, &data)) return {};
        return reinterpret_cast<Workspace*>(data)->shared_from_this();
    }

    static std::shared_ptr<Workspace> Create(HWND tab) {
        auto workspace = std::make_shared<Workspace>(tab);
        if (!SetWindowSubclass(tab, TabProc, kSubclassId, reinterpret_cast<DWORD_PTR>(workspace.get()))) return {};
        workspace->owner_ = workspace;
        return workspace;
    }

    Layout Mode() const { return saved_.mode; }

    void SetMode(Layout requested, bool startup = false) {
        if (busy_ || detached_ || !g_running) return;
        if (startup && loaded_) return;
        if (!startup && requested == Layout::Single) {
            saved_.mode = Layout::Single;
            customized_ = true;
            SaveWorkspace(primary_, saved_);
            ClearSurface(true);
            return;
        }
        Operation operation(*this);
        const Slot slot = slot_.view ? slot_ : FindSlot(tab_, !bar_.window);
        if (!slot.view) return;

        Pidl initial(nullptr, CoTaskMemFree);
        if (!loaded_ || primary_.empty() || !slot_.parent || ExtraCount(requested) > count_) {
            initial = PrimaryFolder(tab_, slot.view);
            if (Interrupted()) return;
        }
        if (!loaded_) {
            auto path = ParsingName(initial.get());
            if (Interrupted()) return;
            if (startup && path.empty()) return;
            primary_ = std::move(path);
            loaded_ = true;
            if (g_rememberWorkspace || (startup && g_startupLayout == 4)) saved_ = ReadWorkspace(primary_);
            if (startup && g_startupLayout == 4) requested = saved_.mode;
            saved_.mode = Layout::Single;
        } else if (primary_.empty() && initial) {
            primary_ = ParsingName(initial.get());
        }
        if (requested == Layout::Single) return;
        Apply(requested, slot, initial.get());
        if (!startup && saved_.mode == requested && slot_.view) customized_ = true;
    }

    void Refresh() {
        if (busy_ || detached_ || !g_running || saved_.mode == Layout::Single) return;
        if (slot_.view) return;
        Operation operation(*this);
        const Slot slot = FindSlot(tab_, !bar_.window);
        if (!slot.view) return;
        if (bar_.window && count_) {
            if (WatchNativeSlot(slot)) Arrange();
            return;
        }
        auto folder = PrimaryFolder(tab_, slot.view);
        if (Interrupted()) return;
        if (!customized_ && g_startupLayout == 4) {
            // A new frame may register Home before it reaches the requested path.
            // Recheck a startup workspace when the original Shell view changes.
            if (!folder) return;
            auto primary = ParsingName(folder.get());
            if (Interrupted()) return;
            if (primary != primary_) {
                primary_ = std::move(primary);
                saved_ = ReadWorkspace(primary_);
                if (saved_.mode == Layout::Single) {
                    ReleaseSurface(false);
                    return;
                }
            }
        }
        Apply(saved_.mode, slot, folder.get());
    }

    void RestoreOnNavigation() {
        if (!customized_ && g_startupLayout == 4 && saved_.mode == Layout::Single) loaded_ = false;
        if (!loaded_ && g_startupLayout) {
            auto mode = g_startupLayout == 4 ? Layout::Single : static_cast<Layout>(g_startupLayout);
            SetMode(mode, true);
        }
        else Refresh();
    }

    bool Detach(bool restore) {
        detached_ = true;
        RemoveWindowSubclass(tab_, TabProc, kSubclassId);
        ClearSurface(restore);
        if (busy_) return false;
        owner_.reset();
        return true;
    }

    void UpdateActivity(HWND target) {
        if (detached_ || !geometry_.visible) return;
        if (DescendantOrSelf(slot_.view, target)) {
            MarkActive(0);
            return;
        }
        if (Pane* pane = PaneForControls(target)) MarkActive(pane->Activity());
    }

    PCIDLIST_ABSOLUTE ActiveExtraFolder() const {
        if (Interrupted() || !geometry_.visible || !active_ || active_ > count_) return nullptr;
        return panes_[active_ - 1].folder.get();
    }

    bool BoundPrimarySlot(HWND parent, RECT& rect) const {
        if (!parent || !geometry_.visible || Interrupted()) return false;
        rect = geometry_.primaryView;
        // Explorer can create its new list under the tab and move it to the file slot later.
        if (parent == tab_) {
            OffsetRect(&rect, fileArea_.left, fileArea_.top);
            return !IsRectEmpty(&rect);
        }
        if (TabForFileSlot(parent) != tab_) return false;
        if (parent != slot_.parent) {
            if (Density(parent) != dpi_) return false;
            RECT bounds{};
            if (!GetClientRect(parent, &bounds)) return false;
            MapWindowPoints(parent, tab_, reinterpret_cast<POINT*>(&bounds), 2);
            if (!EqualRect(&bounds, &fileArea_)) return false;
        }
        return !IsRectEmpty(&rect);
    }

    bool AdoptPrimaryView(HWND parent, HWND view) {
        RECT rect{};
        if (!bar_.window || (slot_.view && parent != slot_.parent) || !BoundPrimarySlot(parent, rect) ||
            GetParent(view) != parent ||
            GetWindowThreadProcessId(view, nullptr) != GetCurrentThreadId()) return false;
        if (!WatchNativeSlot({parent, view})) return false;
        Position(view, rect);
        return true;
    }

    void TrackIncomingView(HWND view) {
        if (!geometry_.visible || Interrupted() || GetParent(view) != tab_ || view == slot_.view ||
            GetWindowThreadProcessId(view, nullptr) != GetCurrentThreadId()) return;
        if (!SetWindowSubclass(view, ViewProc, kSubclassId, reinterpret_cast<DWORD_PTR>(this))) return;
        if (incomingView_ && incomingView_ != view) RemoveWindowSubclass(incomingView_, ViewProc, kSubclassId);
        incomingView_ = view;
    }

    void RefreshPrimaryChrome() {
        if (bar_.window && count_ && !busy_ && !Interrupted()) {
            Operation operation(*this);
            AttachNavigationTree();
            SyncPrimarySlot(false);
            UpdateAddress(primaryPane_, true);
        }
    }

    bool Translate(MSG& msg) {
        if (busy_ || detached_ || !geometry_.visible ||
            (msg.message != WM_KEYDOWN && msg.message != WM_SYSKEYDOWN)) return false;
        if (msg.hwnd != GetFocus()) return false;
        if (Pane* control = PaneForControls(msg.hwnd); control && control->IsPrimary()) {
            Operation operation(*this);
            return PaneKey(*control, msg);
        }
        for (Pane& pane : panes_) {
            if (OwnsControls(pane, msg.hwnd)) {
                Operation operation(*this);
                return PaneKey(pane, msg);
            }
        }
        return false;
    }

    LRESULT OnSurface(Surface& surface, UINT msg, WPARAM wp, LPARAM lp) {
        const bool isPane = surface.kind == SurfaceKind::Pane || surface.kind == SurfaceKind::Footer;
        switch (msg) {
            case WM_COMMAND:
                if (surface.kind == SurfaceKind::Pane && (HIWORD(wp) == EN_SETFOCUS || HIWORD(wp) == EN_KILLFOCUS)) {
                    InvalidateRect(surface.window, nullptr, FALSE);
                    return 0;
                }
                if (!g_running || HIWORD(wp) != BN_CLICKED || !lp || busy_ || detached_ ||
                    FrontTab(GetAncestor(tab_, GA_ROOT)) != tab_) break;
                if (surface.kind == SurfaceKind::Bar && LOWORD(wp) >= kLayoutButton &&
                    LOWORD(wp) < kLayoutButton + kLayoutNames.size()) {
                    SetMode(static_cast<Layout>(LOWORD(wp) - kLayoutButton));
                    return 0;
                }
                if (isPane && LOWORD(wp) >= kBack && LOWORD(wp) <= kChangeView) {
                    Operation operation(*this);
                    Pane& pane = PaneAt(surface.index);
                    MarkActive(pane.Activity());
                    Navigate(pane, LOWORD(wp));
                    return 0;
                }
                break;
            case WM_DRAWITEM:
                if (lp && reinterpret_cast<const DRAWITEMSTRUCT*>(lp)->CtlType == ODT_BUTTON) {
                    DrawIconButton(*reinterpret_cast<const DRAWITEMSTRUCT*>(lp));
                    return TRUE;
                }
                break;
            case kNavigationResult:
                if (surface.kind == SurfaceKind::Pane && !detached_ && g_running) {
                    if (busy_) {
                        navigationResults_[surface.index] = wp ? 1 : -1;
                        if (surface.index == kPrimaryPane && lp) primaryNavigationComplete_ = true;
                    } else {
                        Operation operation(*this);
                        if (surface.index == kPrimaryPane) SyncPrimarySlot(lp != 0);
                        if (!Interrupted()) UpdateAddress(PaneAt(surface.index), wp != 0);
                    }
                    return 0;
                }
                break;
            case kContentsChanged:
                if (surface.kind == SurfaceKind::Pane && !Interrupted()) {
                    Pane& pane = PaneAt(surface.index);
                    if (pane.contents.sink) pane.contents.sink->Acknowledge();
                    if (busy_) {
                        contentsChanged_[surface.index] = true;
                    } else {
                        Operation operation(*this);
                        UpdatePaneStatus(pane, CurrentView(pane).Get());
                    }
                    return 0;
                }
                break;
            case WM_PAINT: {
                PAINTSTRUCT paint{};
                HDC dc = BeginPaint(surface.window, &paint);
                RECT area{};
                GetClientRect(surface.window, &area);
                FillRect(dc, &area, Background(false));
                if (IsDivider(surface.kind)) {
                    RECT line = area;
                    if (surface.kind == SurfaceKind::DividerX) {
                        line.left = (area.right + area.left) / 2;
                        line.right = line.left + 1;
                    } else {
                        line.top = (area.bottom + area.top) / 2;
                        line.bottom = line.top + 1;
                    }
                    FillRect(dc, &line, dragWindow_ == surface.window ? GetSysColorBrush(COLOR_HIGHLIGHT) :
                             dark_ ? DividerBrush(dc) : GetSysColorBrush(COLOR_3DSHADOW));
                }
                if (surface.kind == SurfaceKind::Footer) {
                    RECT line = area;
                    line.bottom = line.top + 1;
                    FillRect(dc, &line, dark_ ? DividerBrush(dc) : GetSysColorBrush(COLOR_3DLIGHT));
                    if (PaneAt(surface.index).Activity() == active_) {
                        RECT marker{area.left, line.bottom, area.left + Scale(2, dpi_), area.bottom};
                        FillRect(dc, &marker, GetSysColorBrush(COLOR_HIGHLIGHT));
                    }
                }
                if (surface.kind == SurfaceKind::Pane && !IsRectEmpty(&PaneAt(surface.index).addressBounds)) {
                    const Pane& pane = PaneAt(surface.index);
                    RECT bounds = pane.addressBounds;
                    DrawRoundedFill(dc, bounds, dark_ ? kDarkField : GetSysColor(COLOR_WINDOW));
                    if (GetFocus() == pane.address) {
                        bounds.left += Scale(4, dpi_);
                        bounds.right -= Scale(4, dpi_);
                        bounds.top = bounds.bottom - Scale(2, dpi_);
                        FillRect(dc, &bounds, GetSysColorBrush(COLOR_HIGHLIGHT));
                    }
                }
                if (surface.kind == SurfaceKind::Pane && PaneAt(surface.index).Activity() == active_) {
                    area.bottom = area.top + Scale(2, dpi_);
                    FillRect(dc, &area, GetSysColorBrush(COLOR_HIGHLIGHT));
                }
                EndPaint(surface.window, &paint);
                return 0;
            }
            case WM_CTLCOLORSTATIC:
            case WM_CTLCOLOREDIT: {
                if (!dark_) break;
                HDC dc = reinterpret_cast<HDC>(wp);
                const bool edit = msg == WM_CTLCOLOREDIT;
                SetTextColor(dc, RGB(240, 240, 240));
                SetBkColor(dc, edit ? kDarkField : kDarkBar);
                return reinterpret_cast<LRESULT>(Background(edit));
            }
            case WM_SETCURSOR:
                if (IsDivider(surface.kind)) {
                    SetCursor(LoadCursorW(nullptr, surface.kind == SurfaceKind::DividerX ? IDC_SIZEWE : IDC_SIZENS));
                    return TRUE;
                }
                break;
            case WM_LBUTTONDOWN:
                if (IsDivider(surface.kind) && slot_.parent && geometry_.visible) {
                    BeginDrag(surface);
                    return 0;
                }
                break;
            case WM_MOUSEMOVE:
                if (dragWindow_ == surface.window && GetCapture() == slot_.parent && !busy_) {
                    // A window-scoped message sender can still address the divider directly.
                    MoveDivider({dragOrigin_.x + GET_X_LPARAM(lp), dragOrigin_.y + GET_Y_LPARAM(lp)});
                    return 0;
                }
                break;
            case WM_LBUTTONUP:
            case WM_CANCELMODE:
                if (dragWindow_ == surface.window && GetCapture() == slot_.parent) ReleaseCapture();
                break;
        }
        return DefWindowProcW(surface.window, msg, wp, lp);
    }

private:
    struct TreePress {
        HTREEITEM item = nullptr;
        unsigned pane = 0;
        POINT point{};
    };

    class Operation {
    public:
        explicit Operation(Workspace& workspace) : workspace_(workspace) { workspace_.busy_ = true; }
        ~Operation() {
            workspace_.busy_ = false;
            if (workspace_.clearRequested_) {
                workspace_.clearRequested_ = false;
                workspace_.ClearSurface(workspace_.restoreRequested_);
            } else {
                workspace_.PostDeferredNavigation();
            }
            if (workspace_.detached_) workspace_.owner_.reset();
        }
    private:
        Workspace& workspace_;
    };

    bool Interrupted() const { return detached_ || clearRequested_ || !g_running; }

    Pane& PaneAt(unsigned index) { return index == kPrimaryPane ? primaryPane_ : panes_[index]; }

    static bool OwnsControls(const Pane& pane, HWND window) {
        return DescendantOrSelf(pane.surface.window, window) || DescendantOrSelf(pane.footer.window, window);
    }

    Pane* PaneForControls(HWND window) {
        if (OwnsControls(primaryPane_, window)) return &primaryPane_;
        for (auto& pane : panes_) {
            if (OwnsControls(pane, window)) return &pane;
        }
        return nullptr;
    }

    void ConnectPrimaryBrowser() {
        if (primaryBrowser_ || Interrupted()) return;
        ComPtr<IServiceProvider> provider;
        ComPtr<IDispatch> automation;
        auto browser = FindPrimaryBrowser(tab_, &provider, &automation);
        if (Interrupted()) return;
        primaryBrowser_ = std::move(browser);
        primaryServices_ = std::move(provider);
        primaryNavigation_.Connect(automation.Get(), primaryPane_.surface.window, DIID_DWebBrowserEvents2);
    }

    void SyncPrimarySlot(bool completed) {
        if (!primaryBrowser_ || Interrupted()) return;
        ComPtr<IShellView> view;
        HWND window = nullptr;
        if (SUCCEEDED(primaryBrowser_->QueryActiveShellView(view.GetAddressOf())) && view) view->GetWindow(&window);
        if (!window || Interrupted()) return;
        HWND parent = GetParent(window);
        if (HasClass(window, kViewClass)) {
            if (parent == tab_) return;  // DocumentComplete can arrive before Explorer moves this window.
            if (TabForFileSlot(parent) == tab_) {
                if ((slot_.parent != parent || slot_.view != window) && WatchNativeSlot({parent, window})) Arrange();
                return;
            }
        }
        if (completed && IsWindowVisible(window) && IsChild(tab_, window)) {
            ClearSurface(true);
        }
    }

    void AttachNavigationTree() {
        ConnectPrimaryBrowser();
        if (treeWindow_ || Interrupted()) return;
        auto provider = primaryServices_;
        auto browser = primaryBrowser_;
        ComPtr<INameSpaceTreeControl> tree;
        ComPtr<IOleWindow> treeSite;
        HWND host = nullptr;
        if (!provider || Interrupted() ||
            FAILED(provider->QueryService(SID_SNavigationPane, IID_PPV_ARGS(tree.GetAddressOf()))) || !tree) return;
        if (FAILED(tree.As(&treeSite)) || FAILED(treeSite->GetWindow(&host)) || !host) {
            if (!browser || FAILED(browser->GetControlWindow(FCW_TREE, &host))) return;
        }
        if (Interrupted() || !IsChild(tab_, host) || !HasClass(host, L"NamespaceTreeControl")) return;
        HWND window = FindWindowExW(host, nullptr, WC_TREEVIEWW, nullptr);
        if (!window || GetWindowThreadProcessId(window, nullptr) != GetCurrentThreadId() ||
            !SetWindowSubclass(window, NavigationTreeProc, kSubclassId, reinterpret_cast<DWORD_PTR>(this))) return;
        treeWindow_ = window;
        treeHost_ = host;
        navigationTree_ = std::move(tree);
    }

    void DetachNavigationTree() {
        HWND window = std::exchange(treeWindow_, nullptr);
        treeHost_ = nullptr;
        treePress_ = {};
        if (window) {
            RemoveWindowSubclass(window, NavigationTreeProc, kSubclassId);
            if (GetCapture() == window) ReleaseCapture();
        }
        navigationTree_.Reset();
    }

    static HTREEITEM TreeItemAt(HWND window, POINT point) {
        TVHITTESTINFO hit{};
        hit.pt = point;
        TreeView_HitTest(window, &hit);
        constexpr UINT itemArea = TVHT_ONITEMICON | TVHT_ONITEMLABEL | TVHT_ONITEMRIGHT;
        return (hit.flags & itemArea) && !(hit.flags & TVHT_ONITEMBUTTON) ? hit.hItem : nullptr;
    }

    bool BeginTreePress(HWND window, WPARAM keys, POINT point) {
        if (!active_ || active_ > count_ || !navigationTree_ || !geometry_.visible || busy_ || Interrupted() ||
            (keys & (MK_CONTROL | MK_SHIFT | MK_RBUTTON | MK_MBUTTON)) || (GetKeyState(VK_MENU) & 0x8000) ||
            FrontTab(GetAncestor(tab_, GA_ROOT)) != tab_) return false;
        HTREEITEM item = TreeItemAt(window, point);
        if (!item) return false;
        treePress_ = {item, active_, point};
        SetCapture(window);
        if (GetCapture() == window) return true;
        treePress_ = {};
        return false;
    }

    void EndTreePress(HWND window, POINT point) {
        const TreePress press = std::exchange(treePress_, {});
        if (GetCapture() == window) ReleaseCapture();
        if (busy_ || Interrupted() || press.pane > count_ || press.pane != active_ ||
            !navigationTree_ || TreeItemAt(window, point) != press.item) return;
        Operation operation(*this);
        MapWindowPoints(window, treeHost_, &point, 1);
        auto tree = navigationTree_;
        ComPtr<IShellItem> item;
        SFGAOF attrs = 0;
        PIDLIST_ABSOLUTE folder = nullptr;
        if (FAILED(tree->HitTest(&point, item.GetAddressOf())) || !item ||
            FAILED(item->GetAttributes(SFGAO_FOLDER, &attrs)) || !(attrs & SFGAO_FOLDER) ||
            FAILED(SHGetIDListFromObject(item.Get(), &folder))) return;
        Pidl target(folder, CoTaskMemFree);
        if (Interrupted() || FrontTab(GetAncestor(tab_, GA_ROOT)) != tab_) return;
        auto browser = panes_[press.pane - 1].browser;
        if (!browser) return;
        customized_ = true;
        HRESULT result = browser->BrowseToIDList(target.get(), SBSP_ABSOLUTE);
        if (FAILED(result) && g_running) Wh_Log(L"左侧导航树打开附加窗格失败 0x%08X", static_cast<unsigned>(result));
    }

    static LRESULT CALLBACK NavigationTreeProc(HWND window, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
        auto self = reinterpret_cast<Workspace*>(data)->shared_from_this();
        POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        switch (msg) {
            case WM_LBUTTONDOWN:
            case WM_LBUTTONDBLCLK:
                if (self->BeginTreePress(window, wp, point)) return 0;
                break;
            case WM_LBUTTONUP:
                if (self->treePress_.item) {
                    self->EndTreePress(window, point);
                    return 0;
                }
                break;
            case WM_MOUSEMOVE:
                if (const auto press = self->treePress_; press.item) {
                    const int dpi = Density(window);
                    if (std::abs(point.x - press.point.x) >= GetSystemMetricsForDpi(SM_CXDRAG, dpi) ||
                        std::abs(point.y - press.point.y) >= GetSystemMetricsForDpi(SM_CYDRAG, dpi)) {
                        self->treePress_ = {};
                        if (GetCapture() == window) ReleaseCapture();
                    }
                    return 0;
                }
                break;
            case WM_CANCELMODE:
                if (self->treePress_.item && GetCapture() == window) ReleaseCapture();
                break;
            case WM_CAPTURECHANGED:
                self->treePress_ = {};
                break;
            case WM_NCDESTROY:
                self->DetachNavigationTree();
                break;
        }
        return DefSubclassProc(window, msg, wp, lp);
    }

    bool WatchNativeSlot(Slot slot) {
        if (!slot.parent || !slot.view) return false;
        const bool newParent = slot.parent != slot_.parent;
        const bool newView = slot.view != slot_.view;
        const auto data = reinterpret_cast<DWORD_PTR>(this);
        if (newParent && !SetWindowSubclass(slot.parent, ParentProc, kSubclassId, data)) return false;
        if (newView && !SetWindowSubclass(slot.view, ViewProc, kSubclassId, data)) {
            if (newParent) RemoveWindowSubclass(slot.parent, ParentProc, kSubclassId);
            return false;
        }
        if (slot.view == incomingView_) incomingView_ = nullptr;
        if (newView && slot_.view) RemoveWindowSubclass(slot_.view, ViewProc, kSubclassId);
        if (newParent && slot_.parent) RemoveWindowSubclass(slot_.parent, ParentProc, kSubclassId);
        slot_ = slot;
        WatchNativeHost(GetParent(GetParent(slot.parent)));
        return true;
    }

    void WatchNativeHost(HWND host) {
        if (host == nativeHost_) return;
        if (HWND previous = std::exchange(nativeHost_, nullptr)) {
            RemoveWindowSubclass(previous, NativeHostProc, kSubclassId);
            if (std::exchange(addedClipping_, false) && GetParent(previous) == tab_ &&
                HasClass(previous, kNativeHostClass)) {
                const auto style = GetWindowLongPtrW(previous, GWL_STYLE);
                SetWindowLongPtrW(previous, GWL_STYLE, style & ~static_cast<LONG_PTR>(WS_CLIPSIBLINGS));
            }
        }
        if (!host || GetParent(host) != tab_ || !HasClass(host, kNativeHostClass) ||
            !SetWindowSubclass(host, NativeHostProc, kSubclassId, reinterpret_cast<DWORD_PTR>(this))) return;
        nativeHost_ = host;
        const auto style = GetWindowLongPtrW(host, GWL_STYLE);
        addedClipping_ = !(style & WS_CLIPSIBLINGS) && SetWindowLongPtrW(host, GWL_STYLE, style | WS_CLIPSIBLINGS);
        KeepPanesAboveHost();
    }

    void KeepPanesAboveHost() const {
        if (!nativeHost_ || !geometry_.visible || Interrupted()) return;
        HWND last = nullptr;
        for (HWND child = GetWindow(nativeHost_, GW_HWNDNEXT); child; child = GetWindow(child, GW_HWNDNEXT)) {
            if (HasClass(child, kSurfaceClass) && (GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE)) last = child;
        }
        if (last) SetWindowPos(nativeHost_, last, 0, 0, 0, 0,
                               SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING);
    }

    void PostDeferredNavigation() {
        for (unsigned i = 0; i < navigationResults_.size(); ++i) {
            HWND window = PaneAt(i).surface.window;
            int result = std::exchange(navigationResults_[i], 0);
            const LPARAM completed = i == kPrimaryPane && std::exchange(primaryNavigationComplete_, false);
            if (result && window) PostMessageW(window, kNavigationResult, result > 0, completed);
            if (std::exchange(contentsChanged_[i], false) && window) PostMessageW(window, kContentsChanged, 0, 0);
        }
    }

    static bool IsDivider(SurfaceKind kind) {
        return kind == SurfaceKind::DividerX || kind == SurfaceKind::DividerY;
    }

    static constexpr COLORREF kDarkBar = RGB(32, 32, 32);
    static constexpr COLORREF kDarkField = RGB(45, 45, 45);

    static HBRUSH DividerBrush(HDC dc) {
        SetDCBrushColor(dc, RGB(66, 66, 66));
        return static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    }

    void DrawRoundedFill(HDC dc, RECT bounds, COLORREF color) const {
        HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
        HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(DC_BRUSH));
        COLORREF oldColor = SetDCBrushColor(dc, color);
        const int radius = Scale(7, dpi_);
        RoundRect(dc, bounds.left, bounds.top, bounds.right, bounds.bottom, radius, radius);
        SetDCBrushColor(dc, oldColor);
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
    }

    void DrawLayoutIcon(HDC dc, const RECT& area, Layout mode, COLORREF color) const {
        int width = Scale(16, dpi_), height = Scale(13, dpi_);
        int x = (area.left + area.right - width) / 2;
        int y = (area.top + area.bottom - height) / 2;
        HPEN border = CreatePen(PS_SOLID, Scale(1, dpi_), color);
        if (!border) return;
        HGDIOBJ oldPen = SelectObject(dc, border);
        HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
        const int corners = Scale(3, dpi_);
        RoundRect(dc, x, y, x + width, y + height, corners, corners);
        if (mode == Layout::LeftRight || mode == Layout::Grid) {
            MoveToEx(dc, x + width / 2, y + 1, nullptr);
            LineTo(dc, x + width / 2, y + height - 1);
        }
        if (mode == Layout::TopBottom || mode == Layout::Grid) {
            MoveToEx(dc, x + 1, y + height / 2, nullptr);
            LineTo(dc, x + width - 1, y + height / 2);
        }
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        DeleteObject(border);
    }

    void DrawIconButton(const DRAWITEMSTRUCT& draw) const {
        const bool isLayout = draw.CtlID >= kLayoutButton && draw.CtlID < kLayoutButton + kLayoutNames.size();
        const bool isCommand = draw.CtlID >= kBack && draw.CtlID < kBack + kPaneIcons.size();
        if (!isLayout && !isCommand) return;
        RECT bounds = draw.rcItem;
        FillRect(draw.hDC, &bounds, Background(false));
        const bool disabled = (draw.itemState & ODS_DISABLED) != 0;
        const bool pressed = (draw.itemState & ODS_SELECTED) != 0;
        const bool hot = !disabled && (GetPropW(draw.hwndItem, kHotButton) || (draw.itemState & ODS_HOTLIGHT));
        const bool checked = isLayout && draw.CtlID - kLayoutButton == static_cast<unsigned>(saved_.mode);
        const bool highlight = !disabled && (pressed || hot || checked);
        if (highlight) {
            InflateRect(&bounds, -Scale(1, dpi_), -Scale(1, dpi_));
            COLORREF background = GetSysColor(COLOR_HIGHLIGHT);
            if (!highContrast_) {
                background = dark_ ? (pressed ? RGB(63, 63, 63) : RGB(47, 47, 47)) :
                                      (pressed ? RGB(219, 219, 219) : RGB(233, 233, 233));
            }
            DrawRoundedFill(draw.hDC, bounds, background);
        }
        COLORREF color = disabled ? GetSysColor(COLOR_GRAYTEXT) : GetSysColor(COLOR_BTNTEXT);
        if (highContrast_ && highlight) color = GetSysColor(COLOR_HIGHLIGHTTEXT);
        else if (dark_) color = disabled ? RGB(117, 117, 117) : (checked ? RGB(127, 194, 255) : RGB(225, 225, 225));
        else if (checked) color = GetSysColor(COLOR_HIGHLIGHT);
        if (isLayout) {
            DrawLayoutIcon(draw.hDC, bounds, static_cast<Layout>(draw.CtlID - kLayoutButton), color);
        } else {
            int savedDC = SaveDC(draw.hDC);
            if (savedDC) {
                if (icons_) SelectObject(draw.hDC, icons_);
                SetBkMode(draw.hDC, TRANSPARENT);
                SetTextColor(draw.hDC, color);
                wchar_t glyph = kPaneIcons[draw.CtlID - kBack];
                DrawTextW(draw.hDC, &glyph, 1, &bounds, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                RestoreDC(draw.hDC, savedDC);
            }
        }
        if ((draw.itemState & (ODS_FOCUS | ODS_NOFOCUSRECT)) == ODS_FOCUS) {
            InflateRect(&bounds, -Scale(2, dpi_), -Scale(2, dpi_));
            DrawFocusRect(draw.hDC, &bounds);
        }
    }

    HWND CreateSurface(Surface& surface, PCWSTR label) {
        return CreateWindowExW(WS_EX_NOPARENTNOTIFY, kSurfaceClass, label,
                               WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 0, 0,
                               tab_, nullptr, g_module, &surface);
    }

    HWND CreateControl(HWND parent, PCWSTR kind, PCWSTR label, DWORD style, UINT id, DWORD exStyle = 0) {
        return CreateWindowExW(exStyle, kind, label, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style,
                               0, 0, 0, 0, parent, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)),
                               g_module, nullptr);
    }

    HWND CreateIconButton(HWND parent, PCWSTR label, UINT id) {
        HWND button = CreateControl(parent, WC_BUTTONW, label, BS_OWNERDRAW | WS_CLIPSIBLINGS, id);
        if (button && SetWindowSubclass(button, IconButtonProc, kSubclassId, 0)) {
            if (tooltip_) {
                TOOLINFOW tip{};
                tip.cbSize = sizeof(tip);
                tip.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
                tip.hwnd = parent;
                tip.uId = reinterpret_cast<UINT_PTR>(button);
                tip.lpszText = const_cast<PWSTR>(label);
                SendMessageW(tooltip_, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tip));
            }
            return button;
        }
        if (button) DestroyWindow(button);
        return nullptr;
    }

    bool BindSurface(Slot slot) {
        if (!bar_.window) {
            if (FAILED(OleInitialize(nullptr))) return false;
            ole_ = true;
            if (!CreateSurface(bar_, L"多窗格布局") || !CreateSurface(xDivider_, L"左右分隔线") ||
                !CreateSurface(yDivider_, L"上下分隔线")) return false;
            tooltip_ = CreateWindowExW(WS_EX_TOOLWINDOW, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_NOPREFIX,
                                       CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                                       bar_.window, nullptr, g_module, nullptr);
            for (unsigned i = 0; i < layoutButtons_.size(); ++i) {
                layoutButtons_[i] = CreateIconButton(bar_.window, kLayoutNames[i], kLayoutButton + i);
                if (!layoutButtons_[i]) return false;
            }
            hooks_ = EnableInputHooks();
            if (!hooks_ || !CreatePaneControls(primaryPane_)) return false;
        }
        return WatchNativeSlot(slot);
    }

    bool CreatePaneControls(Pane& pane) {
        const auto title = L"文件窗格 " + std::to_wstring(pane.Activity() + 1);
        const auto footer = title + L" 状态栏";
        if (!CreateSurface(pane.surface, title.c_str()) || !CreateSurface(pane.footer, footer.c_str())) return false;
        for (unsigned i = 0; i < pane.buttons.size(); ++i) {
            UINT command = kBack + i;
            if (pane.IsPrimary() && command == kOpenInPrimary) continue;
            pane.buttons[i] = CreateIconButton(command <= kGo ? pane.surface.window : pane.footer.window,
                                              kPaneCommands[i], command);
            if (!pane.buttons[i]) return false;
        }
        pane.address = CreateControl(pane.surface.window, WC_EDITW, L"", ES_AUTOHSCROLL, 220);
        if (!pane.address) return false;
        SendMessageW(pane.address, EM_SETLIMITTEXT, 32767, 0);
        pane.status = CreateWindowExW(0, WC_STATICW, L"", WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE | SS_ENDELLIPSIS,
                                      0, 0, 0, 0, pane.footer.window, nullptr, g_module, nullptr);
        return pane.status != nullptr;
    }

    bool AddPane(unsigned index, PCIDLIST_ABSOLUTE initial) {
        Pane& pane = panes_[index];
        if (!CreatePaneControls(pane)) return false;

        HRESULT hr = CoCreateInstance(CLSID_ExplorerBrowser, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(pane.browser.GetAddressOf()));
        if (FAILED(hr) || Interrupted()) return false;
        hr = pane.browser->SetOptions(EBO_NOBORDER | EBO_NOPERSISTVIEWSTATE);
        const RECT first{0, 0, 1, 1};
        const FOLDERSETTINGS settings{static_cast<UINT>(pane.mode), FWF_AUTOARRANGE};
        if (SUCCEEDED(hr) && !Interrupted()) {
            hr = pane.browser->Initialize(pane.surface.window, &first, &settings);
            pane.initialized = SUCCEEDED(hr);
        }
        if (FAILED(hr) || Interrupted()) return false;
        pane.events.Attach(new (std::nothrow) NavigationEvents(pane.surface.window));
        if (!pane.events) return false;
        hr = pane.browser->Advise(pane.events.Get(), &pane.cookie);
        pane.advised = SUCCEEDED(hr);
        if (FAILED(hr) || Interrupted()) return false;

        auto requested = ParseFolder(saved_.paths[index].c_str());
        if (Interrupted()) return false;
        if (requested) hr = pane.browser->BrowseToIDList(requested.get(), SBSP_ABSOLUTE);
        if ((!requested || FAILED(hr)) && initial && !Interrupted()) hr = pane.browser->BrowseToIDList(initial, SBSP_ABSOLUTE);
        if ((!requested && !initial) || FAILED(hr)) {
            PIDLIST_ABSOLUTE profile = nullptr;
            if (Interrupted() || FAILED(SHGetKnownFolderIDList(FOLDERID_Profile, 0, nullptr, &profile))) return false;
            Pidl owned(profile, CoTaskMemFree);
            hr = pane.browser->BrowseToIDList(owned.get(), SBSP_ABSOLUTE);
        }
        Wh_Log(L"Shell 窗格 %u 初始化 0x%08X", index + 2, static_cast<unsigned>(hr));
        return SUCCEEDED(hr) && !Interrupted();
    }

    void RemovePane(Pane& pane) {
        pane.contents.Disconnect();
        if (pane.events) pane.events->Disconnect();
        if (std::exchange(pane.advised, false)) pane.browser->Unadvise(pane.cookie);
        if (std::exchange(pane.initialized, false)) pane.browser->Destroy();
        pane.browser.Reset();
        pane.events.Reset();
        if (tooltip_) {
            TOOLINFOW tip{};
            tip.cbSize = sizeof(tip);
            tip.uFlags = TTF_IDISHWND;
            for (HWND button : pane.buttons) {
                if (!button) continue;
                tip.hwnd = GetParent(button);
                tip.uId = reinterpret_cast<UINT_PTR>(button);
                SendMessageW(tooltip_, TTM_DELTOOLW, 0, reinterpret_cast<LPARAM>(&tip));
            }
        }
        if (pane.footer.window) DestroyWindow(pane.footer.window);
        if (pane.surface.window) DestroyWindow(pane.surface.window);
        pane.address = nullptr;
        pane.status = nullptr;
        pane.observedView = nullptr;
        pane.itemCount = pane.selectedCount = -2;
        pane.location.clear();
        pane.displayAddress.clear();
        pane.folder.reset();
        pane.addressBounds = {};
        pane.buttons.fill(nullptr);
        navigationResults_[pane.surface.index] = 0;
        contentsChanged_[pane.surface.index] = false;
    }

    void Apply(Layout requested, Slot slot, PCIDLIST_ABSOLUTE initial) {
        if (!BindSurface(slot)) {
            ReleaseSurface(true);
            return;
        }
        if (Interrupted()) return;
        const unsigned previous = count_;
        const unsigned requestedCount = ExtraCount(requested);
        while (count_ < requestedCount) {
            if (!AddPane(count_, initial)) {
                RemovePane(panes_[count_]);
                while (count_ > previous) RemovePane(panes_[--count_]);
                if (previous == 0) ReleaseSurface(true);
                return;
            }
            ++count_;
        }
        while (count_ > requestedCount) RemovePane(panes_[--count_]);
        if (Interrupted()) return;
        saved_.mode = requested;
        MarkActive(std::min(active_, count_));
        if (count_ != previous) UpdateAppearance(true);
        Arrange();
        AttachNavigationTree();
        UpdateAddress(primaryPane_, true);
        SaveWorkspace(primary_, saved_);
    }

    void ClearSurface(bool restore) {
        if (busy_) {
            restoreRequested_ = restore;
            clearRequested_ = true;
            return;
        }
        Operation operation(*this);
        ReleaseSurface(restore);
    }

    void ReleaseSurface(bool restore) {
        DetachNavigationTree();
        primaryNavigation_.Disconnect();
        primaryNavigationComplete_ = false;
        if (dragWindow_ && GetCapture() == slot_.parent) ReleaseCapture();
        dragWindow_ = nullptr;
        const Slot previous = std::exchange(slot_, {});
        geometry_ = {};
        fileArea_ = {};
        if (incomingView_) RemoveWindowSubclass(std::exchange(incomingView_, nullptr), ViewProc, kSubclassId);
        if (previous.view) RemoveWindowSubclass(previous.view, ViewProc, kSubclassId);
        if (previous.parent) RemoveWindowSubclass(previous.parent, ParentProc, kSubclassId);
        if (std::exchange(hooks_, false)) DisableInputHooks();
        if (restore && previous.view && GetParent(previous.view) == previous.parent) {
            HWND focused = GetFocus();
            for (const auto& pane : panes_) {
                if (OwnsControls(pane, focused)) SetFocus(previous.view);
            }
            if (OwnsControls(primaryPane_, focused)) SetFocus(previous.view);
            RECT area{};
            GetClientRect(previous.parent, &area);
            Position(previous.view, area);
        }
        RemovePane(primaryPane_);
        while (count_) RemovePane(panes_[--count_]);
        primaryBrowser_.Reset();
        primaryServices_.Reset();
        if (tooltip_) DestroyWindow(std::exchange(tooltip_, nullptr));
        for (Surface* surface : {&bar_, &xDivider_, &yDivider_}) {
            if (surface->window) DestroyWindow(surface->window);
        }
        WatchNativeHost(nullptr);
        layoutButtons_.fill(nullptr);
        active_ = 0;
        if (font_) DeleteObject(std::exchange(font_, nullptr));
        if (icons_) DeleteObject(std::exchange(icons_, nullptr));
        if (darkBackground_) DeleteObject(std::exchange(darkBackground_, nullptr));
        if (darkEdit_) DeleteObject(std::exchange(darkEdit_, nullptr));
        if (std::exchange(ole_, false)) OleUninitialize();
    }

    HBRUSH Background(bool edit) const {
        HBRUSH dark = edit ? darkEdit_ : darkBackground_;
        return dark_ && dark ? dark : GetSysColorBrush(edit ? COLOR_WINDOW : COLOR_BTNFACE);
    }

    void UpdateAppearance(bool force) {
        if (!slot_.parent || !bar_.window) return;
        int dpi = Density(slot_.parent);
        if (!force && dpi_ == dpi) return;
        dpi_ = dpi;
        HIGHCONTRASTW contrast{};
        contrast.cbSize = sizeof(contrast);
        highContrast_ = SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
                        (contrast.dwFlags & HCF_HIGHCONTRASTON);
        dark_ = !highContrast_ && IsDark();
        if (dark_ && !darkBackground_) darkBackground_ = CreateSolidBrush(kDarkBar);
        if (dark_ && !darkEdit_) darkEdit_ = CreateSolidBrush(kDarkField);
        NONCLIENTMETRICSW metrics{};
        metrics.cbSize = sizeof(metrics);
        HFONT old = font_;
        HFONT oldIcons = icons_;
        font_ = SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi) ?
                    CreateFontIndirectW(&metrics.lfMessageFont) : nullptr;
        icons_ = CreateFontW(-Scale(16, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH,
                             L"Segoe Fluent Icons");
        HFONT assigned = font_ ? font_ : static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
        auto style = [this, assigned](HWND control) {
            if (!control) return;
            SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(assigned), TRUE);
            SetWindowTheme(control, dark_ ? L"DarkMode_Explorer" : nullptr, nullptr);
        };
        for (HWND button : layoutButtons_) style(button);
        auto stylePane = [&](Pane& pane) {
            for (HWND button : pane.buttons) style(button);
            style(pane.address);
            style(pane.status);
            if (pane.surface.window) InvalidateRect(pane.surface.window, nullptr, FALSE);
            if (pane.footer.window) InvalidateRect(pane.footer.window, nullptr, FALSE);
        };
        stylePane(primaryPane_);
        for (Pane& pane : panes_) stylePane(pane);
        InvalidateRect(bar_.window, nullptr, FALSE);
        if (old) DeleteObject(old);
        if (oldIcons) DeleteObject(oldIcons);
    }

    void PlaceControls(Pane& pane, int width, bool widthOnly) {
        const int inset = Scale(4, dpi_);
        const int buttonHeight = Scale(25, dpi_);
        const int buttonWidth = Scale(26, dpi_);
        // 横向拖动时先移动“转到”按钮，由 Arrange 在本帧统一重绘。
        int x = inset;
        const auto place = [&](UINT command) {
            if (!widthOnly || command == kGo) {
                HWND button = pane.buttons[command - kBack];
                Position(button, {x, inset, x + buttonWidth, inset + buttonHeight}, widthOnly ? SWP_NOREDRAW : 0);
                if (widthOnly) InvalidateRect(button, nullptr, FALSE);
            }
            x += buttonWidth;
        };
        for (UINT command : {kBack, kForward, kUp, kRefresh}) place(command);
        const int addressWidth = width - x - buttonWidth - 3 * inset;
        pane.addressBounds = {x + inset, inset + 1, x + inset + addressWidth, inset + buttonHeight - 1};
        const int addressPadding = Scale(7, dpi_);
        const int textTop = inset + Scale(5, dpi_);
        Position(pane.address, {x + inset + addressPadding, textTop,
                               x + inset + addressWidth - addressPadding, inset + buttonHeight - Scale(3, dpi_)});
        x += addressWidth + 2 * inset;
        place(kGo);
        InvalidateRect(pane.surface.window, nullptr, FALSE);

        const int footerHeight = PaneFooterHeight(dpi_);
        // 状态栏一次绘制全部新位置，避免逐个搬移旧像素，也让长文本重新计算省略号。
        const int footerButtonWidth = Scale(25, dpi_);
        int right = width - inset;
        for (UINT command : {kChangeView, kPaste, kCopy, kCut, kOpenInPrimary}) {
            HWND button = pane.buttons[command - kBack];
            if (!button) continue;
            Position(button, {right - footerButtonWidth, 1, right, footerHeight - 1}, SWP_NOREDRAW);
            right -= footerButtonWidth;
        }
        Position(pane.status, {2 * inset, 1, right - inset, footerHeight}, SWP_NOREDRAW);
        RedrawWindow(pane.footer.window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
    }

    void Arrange() {
        if (!slot_.view || !slot_.parent || count_ == 0 || Interrupted()) return;
        // 导航时旧容器可能带着列表一起移出标签，新容器的初始尺寸也可能为零。
        // 这两个阶段都沿用上次的分栏位置，等待标签内的有效文件区。
        if (GetParent(slot_.view) != slot_.parent || TabForFileSlot(slot_.parent) != tab_) return;
        RECT rect{};
        if (!GetClientRect(slot_.parent, &rect) || IsRectEmpty(&rect)) return;
        RECT fileArea = rect;
        MapWindowPoints(slot_.parent, tab_, reinterpret_cast<POINT*>(&fileArea), 2);
        const int previousDpi = dpi_;
        UpdateAppearance(false);
        const auto next = CalculateGeometry(rect, dpi_, saved_);
        const bool sameBounds = EqualRect(&fileArea, &fileArea_) && previousDpi == dpi_;
        const bool sameLayout = sameBounds &&
            std::equal(next.cells.begin(), next.cells.end(), geometry_.cells.begin(),
                       [](const RECT& a, const RECT& b) { return EqualRect(&a, &b); });
        // 仅移动分隔线时保持现有层叠顺序，工具栏和固定按钮无需重复定位。
        const bool dividerOnly = dragWindow_ && sameBounds && geometry_.visible && next.visible;
        const bool resizeControls = !dividerOnly || next.cells[0].right != geometry_.cells[0].right;
        fileArea_ = fileArea;
        geometry_ = next;
        RECT primaryBounds{};
        GetWindowRect(slot_.view, &primaryBounds);
        MapWindowPoints(HWND_DESKTOP, slot_.parent, reinterpret_cast<POINT*>(&primaryBounds), 2);
        if (!EqualRect(&primaryBounds, &geometry_.primaryView)) Position(slot_.view, geometry_.primaryView);
        // Replacing the native view at the same size leaves the other three views and their paint state alone.
        if (sameLayout || Interrupted()) return;
        auto show = [&](HWND window, RECT area) {
            if (!window) return;
            if (IsRectEmpty(&area)) ShowWindow(window, SW_HIDE);
            else {
                OffsetRect(&area, fileArea.left, fileArea.top);
                SetWindowPos(window, HWND_TOP, area.left, area.top, area.right - area.left, area.bottom - area.top,
                             SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOOWNERZORDER | (dividerOnly ? SWP_NOZORDER : 0));
            }
        };
        if (!dividerOnly) show(bar_.window, geometry_.bar);
        show(xDivider_.window, geometry_.xDivider);
        show(yDivider_.window, geometry_.yDivider);
        if (geometry_.visible && !dividerOnly) {
            const int inset = Scale(2, dpi_);
            const int width = Scale(31, dpi_);
            const int height = Scale(24, dpi_);
            const int span = width + Scale(2, dpi_);
            int x = static_cast<int>(rect.right) - inset - span * static_cast<int>(layoutButtons_.size());
            for (HWND button : layoutButtons_) {
                Position(button, {x, inset, x + width, inset + height});
                if (!dragWindow_) InvalidateRect(button, nullptr, FALSE);
                x += span;
            }
        }
        const auto placePane = [&](Pane& pane, RECT area) {
            if (!geometry_.visible) {
                show(pane.surface.window, {});
                show(pane.footer.window, {});
                return;
            }
            const int bottom = area.bottom - PaneFooterHeight(dpi_);
            const LONG hostBottom = pane.IsPrimary() ? area.top + PaneHeaderHeight(dpi_) : bottom;
            show(pane.surface.window, {area.left, area.top, area.right, hostBottom});
            show(pane.footer.window, {area.left, bottom, area.right, area.bottom});
            if (Interrupted()) return;
            const int width = area.right - area.left;
            if (resizeControls) PlaceControls(pane, width, dividerOnly);
            if (pane.browser) pane.browser->SetRect(nullptr, {0, PaneHeaderHeight(dpi_), width, bottom - area.top});
        };
        placePane(primaryPane_, geometry_.cells[0]);
        for (unsigned i = 0; i < count_ && !Interrupted(); ++i) {
            placePane(panes_[i], geometry_.cells[i + 1]);
        }
        if (geometry_.visible && !Interrupted()) {
            // 分隔线居中绘制，尺寸变化后系统保留的旧像素可能仍在原来的中心位置。
            // 控件全部就位后使可见分隔线的整个客户区失效，再统一绘制；不强制刷新文件列表。
            if (xDivider_.window && !IsRectEmpty(&geometry_.xDivider)) {
                InvalidateRect(xDivider_.window, nullptr, FALSE);
            }
            if (yDivider_.window && !IsRectEmpty(&geometry_.yDivider)) {
                InvalidateRect(yDivider_.window, nullptr, FALSE);
            }
            // 连续拖动时，控件就位后一起绘制新旧位置的待更新区域，避免图标残影。
            RedrawWindow(tab_, &fileArea_, nullptr, RDW_UPDATENOW | RDW_ALLCHILDREN);
        }
    }

    void ArrangeFromMessage() {
        if (busy_ || detached_ || !g_running) return;
        Operation operation(*this);
        Arrange();
    }

    void MarkActive(unsigned index) {
        if (index == active_) return;
        const unsigned previous = std::exchange(active_, index);
        for (unsigned activity : {previous, index}) {
            const Pane& pane = activity ? panes_[activity - 1] : primaryPane_;
            if (pane.surface.window) InvalidateRect(pane.surface.window, nullptr, FALSE);
            if (pane.footer.window) InvalidateRect(pane.footer.window, nullptr, FALSE);
        }
    }

    void BeginDrag(const Surface& surface) {
        dragWindow_ = surface.window;
        dragKind_ = surface.kind;
        dragOrigin_ = {};
        MapWindowPoints(surface.window, slot_.parent, &dragOrigin_, 1);
        // Capture belongs to the stationary parent so input stays in one coordinate system.
        SetCapture(slot_.parent);
        if (GetCapture() != slot_.parent) dragWindow_ = nullptr;
        InvalidateRect(surface.window, nullptr, FALSE);
    }

    void EndDrag() {
        if (!dragWindow_) return;
        InvalidateRect(std::exchange(dragWindow_, nullptr), nullptr, FALSE);
        customized_ = true;
        SaveWorkspace(primary_, saved_);
    }

    void MoveDivider(POINT pointer) {
        RECT area{};
        GetClientRect(slot_.parent, &area);
        const int gap = Scale(kDividerThickness, dpi_);
        if (dragKind_ == SurfaceKind::DividerX && area.right > gap) {
            saved_.horizontal = std::clamp(MulDiv(pointer.x - gap / 2, 1000, area.right - gap), 1, 999);
        }
        const int top = geometry_.bar.bottom;
        if (dragKind_ == SurfaceKind::DividerY && area.bottom > top + gap) {
            saved_.vertical = std::clamp(MulDiv(pointer.y - top - gap / 2, 1000, area.bottom - top - gap), 1, 999);
        }
        ArrangeFromMessage();
    }

    ComPtr<IShellView> CurrentView(const Pane& pane) const {
        ComPtr<IShellView> view;
        if (pane.IsPrimary()) {
            HWND actual = nullptr;
            if (primaryBrowser_ && SUCCEEDED(primaryBrowser_->QueryActiveShellView(view.GetAddressOf())) && view &&
                SUCCEEDED(view->GetWindow(&actual)) && actual == slot_.view) return view;
            return {};
        }
        if (pane.browser) pane.browser->GetCurrentView(IID_PPV_ARGS(view.GetAddressOf()));
        return view;
    }

    void ObserveView(Pane& pane, IShellView* view) {
        HWND viewWindow = nullptr;
        if (!view || FAILED(view->GetWindow(&viewWindow)) || viewWindow == pane.observedView || Interrupted()) return;
        pane.contents.Disconnect();
        pane.observedView = viewWindow;
        ComPtr<IDispatch> background;
        if (SUCCEEDED(view->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARGS(background.GetAddressOf()))) && !Interrupted()) {
            pane.contents.Connect(background.Get(), pane.surface.window, DIID_DShellFolderViewEvents);
        }
    }

    void UpdatePaneStatus(Pane& pane, IShellView* view) {
        if (!pane.status || Interrupted()) return;
        ComPtr<IFolderView> folder;
        int count = -1, selected = 0;
        if (view && SUCCEEDED(view->QueryInterface(IID_PPV_ARGS(folder.GetAddressOf())))) {
            folder->ItemCount(SVGIO_ALLVIEW, &count);
            folder->ItemCount(SVGIO_SELECTION, &selected);
        }
        if (Interrupted() || (pane.itemCount == count && pane.selectedCount == selected)) return;
        pane.itemCount = count;
        pane.selectedCount = selected;
        wchar_t label[64]{};
        if (count >= 0) {
            if (selected > 0) swprintf(label, ARRAYSIZE(label), L"%d 个项目 · 已选 %d", count, selected);
            else swprintf(label, ARRAYSIZE(label), L"%d 个项目", count);
        }
        SetWindowTextW(pane.status, label);
    }

    void UpdateAddress(Pane& pane, bool success) {
        auto view = CurrentView(pane);
        auto pidl = FolderOfView(view.Get());
        auto path = ParsingName(pidl.get());
        if (Interrupted() || !pane.address) return;
        if (!path.empty() && (pane.location != path || !success)) {
            auto display = AddressText(pidl.get(), path);
            if (Interrupted()) return;
            SetWindowTextW(pane.address, display.c_str());
            pane.location = path;
            pane.displayAddress = std::move(display);
            if (!pane.IsPrimary()) {
                auto& savedPath = saved_.paths[pane.surface.index];
                if (savedPath != path) {
                    savedPath = std::move(path);
                    SaveWorkspace(primary_, saved_);
                }
            }
        }
        if (!pane.IsPrimary() && success && pane.mode == FVM_ICON && pane.iconSize >= 64 && !Interrupted()) {
            ComPtr<IFolderView2> folder;
            if (view && SUCCEEDED(view.As(&folder))) folder->SetViewModeAndIconSize(pane.mode, pane.iconSize);
        }
        if (!pane.IsPrimary() && !Interrupted()) pane.folder = std::move(pidl);
        ObserveView(pane, view.Get());
        UpdatePaneStatus(pane, view.Get());
        if (!success) {
            EnableWindow(pane.buttons[kRefresh - kBack], view != nullptr);
            Wh_Log(L"窗格 %u 导航失败", pane.surface.index + 2);
        } else {
            EnableWindow(pane.buttons[kRefresh - kBack], TRUE);
        }
    }

    HRESULT Browse(Pane& pane, PCUIDLIST_RELATIVE pidl, UINT flags) {
        if (Interrupted()) return E_ABORT;
        if (pane.IsPrimary()) {
            auto browser = primaryBrowser_;
            return browser ? browser->BrowseObject(pidl, flags | SBSP_SAMEBROWSER) : E_NOINTERFACE;
        }
        auto browser = pane.browser;
        return browser ? browser->BrowseToIDList(pidl, flags) : E_NOINTERFACE;
    }

    void Navigate(Pane& pane, UINT command) {
        if (pane.IsPrimary()) ConnectPrimaryBrowser();
        if (Interrupted()) return;
        HRESULT result = S_OK;
        switch (command) {
            case kBack: result = Browse(pane, nullptr, SBSP_NAVIGATEBACK); break;
            case kForward: result = Browse(pane, nullptr, SBSP_NAVIGATEFORWARD); break;
            case kUp: result = Browse(pane, nullptr, SBSP_PARENT); break;
            case kRefresh:
                if (auto view = CurrentView(pane)) result = view->Refresh();
                break;
            case kGo: {
                const int length = GetWindowTextLengthW(pane.address);
                if (length <= 0) return;
                std::wstring path(length + 1, L'\0');
                path.resize(GetWindowTextW(pane.address, path.data(), length + 1));
                if (path == pane.displayAddress) return;
                auto pidl = ParseFolder(path.c_str());
                if (Interrupted()) return;
                result = pidl ? Browse(pane, pidl.get(), SBSP_ABSOLUTE) : E_INVALIDARG;
                if (FAILED(result)) {
                    MessageBeep(MB_ICONWARNING);
                    SendMessageW(pane.address, EM_SETSEL, 0, -1);
                }
                break;
            }
            case kOpenInPrimary: {
                auto folder = FolderOfView(CurrentView(pane).Get());
                ConnectPrimaryBrowser();
                if (folder && !Interrupted() && FrontTab(GetAncestor(tab_, GA_ROOT)) == tab_) {
                    result = Browse(primaryPane_, folder.get(), SBSP_ABSOLUTE);
                }
                break;
            }
            case kCut:
                InvokeFileVerb(CurrentView(pane).Get(), SVGIO_SELECTION, "cut");
                break;
            case kCopy:
                InvokeFileVerb(CurrentView(pane).Get(), SVGIO_SELECTION, "copy");
                break;
            case kPaste:
                InvokeFileVerb(CurrentView(pane).Get(), SVGIO_BACKGROUND, "paste");
                break;
            case kChangeView: {
                ComPtr<IFolderView2> folder;
                FOLDERVIEWMODE mode = FVM_DETAILS;
                int size = 0;
                auto view = CurrentView(pane);
                if (view && SUCCEEDED(view.As(&folder)) && SUCCEEDED(folder->GetViewModeAndIconSize(&mode, &size))) {
                    const bool thumbnails = mode == FVM_ICON && size >= 64;
                    const auto next = thumbnails ? FVM_DETAILS : FVM_ICON;
                    const int pixels = thumbnails ? 16 : 96;
                    result = folder->SetViewModeAndIconSize(next, pixels);
                    if (SUCCEEDED(result)) {
                        pane.mode = next;
                        pane.iconSize = pixels;
                    }
                }
                break;
            }
        }
        if (FAILED(result) && g_running) Wh_Log(L"窗格 %u 的导航命令失败 0x%08X", pane.Activity() + 1,
                                                static_cast<unsigned>(result));
    }

    void InvokeFileVerb(IShellView* view, UINT object, PCSTR verb) {
        if (!view) return;
        ComPtr<IContextMenu> menu;
        if (FAILED(view->GetItemObject(object, IID_PPV_ARGS(menu.GetAddressOf()))) || Interrupted()) return;
        HMENU commands = CreatePopupMenu();
        if (!commands) return;
        if (SUCCEEDED(menu->QueryContextMenu(commands, 0, 1, 0x7FFF, CMF_NORMAL)) && !Interrupted()) {
            CMINVOKECOMMANDINFO operation{};
            operation.cbSize = sizeof(operation);
            operation.hwnd = GetAncestor(tab_, GA_ROOT);
            operation.lpVerb = verb;
            operation.nShow = SW_SHOWNORMAL;
            menu->InvokeCommand(&operation);
        }
        DestroyMenu(commands);
    }

    bool PaneKey(Pane& pane, MSG& msg) {
        const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
        const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        const auto key = msg.wParam;
        if (ctrl && !alt && key == 'L') {
            SetFocus(pane.address);
            SendMessageW(pane.address, EM_SETSEL, 0, -1);
            return true;
        }
        if (msg.hwnd == pane.address && key == VK_RETURN) {
            Navigate(pane, kGo);
            return true;
        }
        if (msg.hwnd == pane.address || HasClass(msg.hwnd, WC_EDITW)) {
            // 保留路径编辑和 Shell 重命名框的普通文本快捷键。
            if (ctrl && !alt && !shift) {
                switch (key) {
                    case 'A': SendMessageW(msg.hwnd, EM_SETSEL, 0, -1); return true;
                    case 'C': SendMessageW(msg.hwnd, WM_COPY, 0, 0); return true;
                    case 'V': SendMessageW(msg.hwnd, WM_PASTE, 0, 0); return true;
                    case 'X': SendMessageW(msg.hwnd, WM_CUT, 0, 0); return true;
                }
            }
            return false;
        }
        if (alt && !ctrl) {
            switch (key) {
                case VK_LEFT: Navigate(pane, kBack); return true;
                case VK_RIGHT: Navigate(pane, kForward); return true;
                case VK_UP: Navigate(pane, kUp); return true;
            }
        }
        if ((!ctrl && !alt && key == VK_F5) || (ctrl && !alt && !shift && key == 'R')) {
            Navigate(pane, kRefresh);
            return true;
        }
        auto view = CurrentView(pane);
        HWND viewWindow = nullptr;
        if (!view || FAILED(view->GetWindow(&viewWindow)) || !DescendantOrSelf(viewWindow, msg.hwnd)) return false;
        if (view->TranslateAccelerator(&msg) == S_OK) return true;
        if (Interrupted()) return true;
        if (ctrl && !alt && !shift) {
            switch (key) {
                case 'C': case VK_INSERT: InvokeFileVerb(view.Get(), SVGIO_SELECTION, "copy"); return true;
                case 'X': InvokeFileVerb(view.Get(), SVGIO_SELECTION, "cut"); return true;
                case 'V': InvokeFileVerb(view.Get(), SVGIO_BACKGROUND, "paste"); return true;
                case 'A': return true;
            }
        }
        if (!ctrl && !alt && shift && key == VK_INSERT) {
            InvokeFileVerb(view.Get(), SVGIO_BACKGROUND, "paste");
            return true;
        }
        if (!ctrl && !alt && !shift && key == VK_DELETE) {
            InvokeFileVerb(view.Get(), SVGIO_SELECTION, "delete");
            return true;
        }
        // 防止原生 Explorer 帧将这些命令发给左上角的文件列表。
        return (!ctrl && !alt && (key == VK_DELETE || key == VK_F2)) ||
               (ctrl && !alt && shift && key == 'N');
    }

    static LRESULT CALLBACK TabProc(HWND window, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
        auto self = reinterpret_cast<Workspace*>(data)->shared_from_this();
        if (msg == g_detachMessage || msg == WM_NCDESTROY) {
            const bool cleaned = self->Detach(msg == g_detachMessage);
            if (msg == g_detachMessage) return cleaned ? 1 : -1;
        }
        if (msg == g_refreshMessage) {
            self->RestoreOnNavigation();
            self->RefreshPrimaryChrome();
            return 0;
        }
        auto result = DefSubclassProc(window, msg, wp, lp);
        if ((msg == WM_SHOWWINDOW || msg == WM_WINDOWPOSCHANGED) && !self->slot_.view &&
            self->saved_.mode != Layout::Single && !self->detached_ && g_running) {
            PostMessageW(window, g_refreshMessage, 0, 0);
        }
        return result;
    }

    static LRESULT CALLBACK NativeHostProc(HWND window, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
        auto self = reinterpret_cast<Workspace*>(data)->shared_from_this();
        if (msg == WM_NCDESTROY) {
            RemoveWindowSubclass(window, NativeHostProc, kSubclassId);
            self->nativeHost_ = nullptr;
            self->addedClipping_ = false;
        } else if (msg == WM_WINDOWPOSCHANGED && !(reinterpret_cast<WINDOWPOS*>(lp)->flags & SWP_NOZORDER)) {
            self->KeepPanesAboveHost();
        }
        auto result = DefSubclassProc(window, msg, wp, lp);
        if (msg == WM_WINDOWPOSCHANGING && window == self->nativeHost_ && self->geometry_.visible && !self->Interrupted()) {
            reinterpret_cast<WINDOWPOS*>(lp)->flags |= SWP_NOZORDER;
        }
        return result;
    }

    static LRESULT CALLBACK ParentProc(HWND window, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
        auto self = reinterpret_cast<Workspace*>(data)->shared_from_this();
        if (self->dragWindow_) {
            if (msg == WM_MOUSEMOVE && !self->busy_ && GetCapture() == window) {
                self->MoveDivider({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
                return 0;
            }
            if (msg == WM_CAPTURECHANGED) self->EndDrag();
            if ((msg == WM_LBUTTONUP || msg == WM_CANCELMODE) && GetCapture() == window) {
                ReleaseCapture();
                return 0;
            }
        }
        if (msg == WM_DESTROY) {
            if (self->dragWindow_ && GetCapture() == window) ReleaseCapture();
            RemoveWindowSubclass(window, ParentProc, kSubclassId);
            if (self->slot_.parent == window) {
                if (self->slot_.view) RemoveWindowSubclass(self->slot_.view, ViewProc, kSubclassId);
                self->slot_ = {};
            }
            if (g_running && !self->detached_) PostMessageW(self->tab_, g_refreshMessage, 0, 0);
        }
        auto result = DefSubclassProc(window, msg, wp, lp);
        if (msg == WM_SIZE || msg == WM_MOVE || msg == WM_DPICHANGED_AFTERPARENT) self->ArrangeFromMessage();
        if (msg == WM_THEMECHANGED || msg == WM_SETTINGCHANGE || msg == WM_SYSCOLORCHANGE) self->UpdateAppearance(true);
        return result;
    }

    static LRESULT CALLBACK ViewProc(HWND window, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
        auto self = reinterpret_cast<Workspace*>(data)->shared_from_this();
        if (msg == WM_NCDESTROY) {
            RemoveWindowSubclass(window, ViewProc, kSubclassId);
            if (self->incomingView_ == window) self->incomingView_ = nullptr;
            if (self->slot_.view == window) {
                self->slot_.view = nullptr;
                if (g_running && !self->detached_) PostMessageW(self->tab_, g_refreshMessage, 0, 0);
            }
        }
        auto result = DefSubclassProc(window, msg, wp, lp);
        if ((msg == WM_WINDOWPOSCHANGING || msg == WM_WINDOWPOSCHANGED) &&
            (window == self->slot_.view || window == self->incomingView_)) {
            auto& pos = *reinterpret_cast<WINDOWPOS*>(lp);
            HWND parent = GetParent(window);
            RECT rect{};
            if ((pos.flags & (SWP_NOMOVE | SWP_NOSIZE)) != (SWP_NOMOVE | SWP_NOSIZE) && parent != self->tab_ &&
                self->BoundPrimarySlot(parent, rect)) {
                if (msg == WM_WINDOWPOSCHANGING) {
                    pos.flags &= ~(SWP_NOMOVE | SWP_NOSIZE);
                    pos.x = rect.left;
                    pos.y = rect.top;
                    pos.cx = rect.right - rect.left;
                    pos.cy = rect.bottom - rect.top;
                } else if ((!(pos.flags & SWP_NOMOVE) && (pos.x != rect.left || pos.y != rect.top)) ||
                           (!(pos.flags & SWP_NOSIZE) && (pos.cx != rect.right - rect.left || pos.cy != rect.bottom - rect.top))) {
                    Position(window, rect);
                }
            }
        }
        return result;
    }

    const HWND tab_;
    Slot slot_{};
    HWND incomingView_ = nullptr;
    HWND nativeHost_ = nullptr;
    bool addedClipping_ = false;
    ComPtr<IShellBrowser> primaryBrowser_;
    ComPtr<IServiceProvider> primaryServices_;
    PaneConnection primaryNavigation_;
    ComPtr<INameSpaceTreeControl> navigationTree_;
    HWND treeHost_ = nullptr;
    HWND treeWindow_ = nullptr;
    TreePress treePress_{};
    SavedLayout saved_{};
    std::wstring primary_;
    Geometry geometry_{};
    RECT fileArea_{};
    Surface bar_{this, SurfaceKind::Bar};
    Surface xDivider_{this, SurfaceKind::DividerX};
    Surface yDivider_{this, SurfaceKind::DividerY};
    Pane primaryPane_{this, kPrimaryPane};
    std::array<Pane, 3> panes_{{{this, 0}, {this, 1}, {this, 2}}};
    std::array<HWND, kLayoutNames.size()> layoutButtons_{};
    std::array<int, 4> navigationResults_{};
    std::array<bool, 4> contentsChanged_{};
    bool primaryNavigationComplete_ = false;
    HWND tooltip_ = nullptr;
    HWND dragWindow_ = nullptr;
    POINT dragOrigin_{};
    SurfaceKind dragKind_ = SurfaceKind::DividerX;
    HFONT font_ = nullptr;
    HFONT icons_ = nullptr;
    HBRUSH darkBackground_ = nullptr;
    HBRUSH darkEdit_ = nullptr;
    std::shared_ptr<Workspace> owner_;
    unsigned active_ = 0;
    unsigned count_ = 0;
    int dpi_ = USER_DEFAULT_SCREEN_DPI;
    bool dark_ = false;
    bool highContrast_ = false;
    bool loaded_ = false;
    bool customized_ = false;
    bool ole_ = false;
    bool hooks_ = false;
    bool busy_ = false;
    bool detached_ = false;
    bool clearRequested_ = false;
    bool restoreRequested_ = false;
};

LRESULT CALLBACK SurfaceProc(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
    auto* surface = reinterpret_cast<Surface*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        surface = static_cast<Surface*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        surface->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(surface));
    }
    if (!surface) return DefWindowProcW(window, msg, wp, lp);
    auto self = surface->owner->shared_from_this();
    if (msg == WM_NCDESTROY) {
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        surface->window = nullptr;
        return DefWindowProcW(window, msg, wp, lp);
    }
    return self->OnSurface(*surface, msg, wp, lp);
}

std::shared_ptr<Workspace> WorkspaceForWindow(HWND window) {
    for (HWND child = window; child; child = GetAncestor(child, GA_PARENT)) {
        if (HasClass(child, kTabClass)) return Workspace::Get(child);
        if (HasClass(child, L"CabinetWClass")) return Workspace::Get(FrontTab(child));
    }
    return {};
}

LRESULT CALLBACK MessageHook(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && wp == PM_REMOVE && g_running) {
        auto& msg = *reinterpret_cast<MSG*>(lp);
        if (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) {
            if (auto workspace = WorkspaceForWindow(msg.hwnd); workspace && workspace->Translate(msg)) {
                msg.message = WM_NULL;
                msg.wParam = 0;
                msg.lParam = 0;
            }
        } else if (msg.message == WM_LBUTTONDOWN || msg.message == WM_RBUTTONDOWN) {
            if (auto workspace = WorkspaceForWindow(msg.hwnd)) workspace->UpdateActivity(msg.hwnd);
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

LRESULT CALLBACK FocusHook(int code, WPARAM wp, LPARAM lp) {
    if (code == HCBT_SETFOCUS && g_running) {
        HWND focused = reinterpret_cast<HWND>(wp);
        if (auto workspace = WorkspaceForWindow(focused)) workspace->UpdateActivity(focused);
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

LRESULT CALLBACK ListaryReplyHook(int code, WPARAM wp, LPARAM lp) {
    const auto result = CallNextHookEx(nullptr, code, wp, lp);
    if (code != HC_ACTION || !g_running) return result;
    const auto& reply = *reinterpret_cast<const CWPRETSTRUCT*>(lp);
    // Listary 6 GetFolderPidl. Only replace a reply accepted by Listary's native Explorer integration.
    constexpr WPARAM getFolder = 0x8131;
    constexpr LRESULT folderReady = 0x1276;
    if (reply.message != g_listaryMessage || reply.wParam != getFolder || reply.lParam ||
        reply.lResult != folderReady) return result;
    // Windows 11 上 Listary 直接查询 ShellTabWindowClass。仅框架查询需要查找前台标签。
    if (!HasClass(reply.hwnd, kTabClass) && !IsExplorerFrame(reply.hwnd)) return result;
    auto workspace = WorkspaceForWindow(reply.hwnd);
    if (!workspace) return result;
    const auto folder = workspace->ActiveExtraFolder();
    if (!folder) return result;

    constexpr size_t folderOffset = 36;
    constexpr size_t folderCapacity = 65536;
    const UINT size = ILGetSize(folder);
    if (!size || size > folderCapacity) return result;
    HANDLE mapping = OpenFileMappingW(FILE_MAP_WRITE, FALSE, L"ListaryX_MainSharedMemory");
    if (!mapping) return result;
    auto* bytes = static_cast<BYTE*>(MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, folderOffset + folderCapacity));
    if (bytes) {
        std::memcpy(bytes + folderOffset, folder, size);
        UnmapViewOfFile(bytes);
    }
    CloseHandle(mapping);
    return result;
}

void CALLBACK ParentChangeHook(HWINEVENTHOOK, DWORD, HWND window, LONG object, LONG child, DWORD, DWORD) {
    if (!g_running || object != OBJID_WINDOW || child != CHILDID_SELF || !HasClass(window, kViewClass)) return;
    HWND parent = GetParent(window);
    if (HWND tab = TabForFileSlot(parent)) {
        if (auto workspace = Workspace::Get(tab)) {
            workspace->AdoptPrimaryView(parent, window);
            PostMessageW(tab, g_refreshMessage, 0, 0);
        }
    }
}

UINT ModeCommand(unsigned mode) { return kMenuFirst + 0x10 * mode; }

LRESULT CALLBACK FrameProc(HWND window, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    if (msg == WM_NCDESTROY || msg == g_detachMessage || !g_running) {
        bool clean = true;
        for (HWND tab = nullptr; (tab = FindWindowExW(window, tab, kTabClass, nullptr));) {
            if (auto workspace = Workspace::Get(tab)) clean = workspace->Detach(msg != WM_NCDESTROY) && clean;
        }
        if (!clean && msg != WM_NCDESTROY) KeepModuleMapped();
        if (msg != WM_NCDESTROY) {
            if (HMENU menu = GetSystemMenu(window, FALSE)) DeleteMenu(menu, kMenuRoot, MF_BYCOMMAND);
        }
        RemoveWindowSubclass(window, FrameProc, kSubclassId);
        if (msg == g_detachMessage) return 1;
    } else if (msg == WM_INITMENUPOPUP && reinterpret_cast<HMENU>(wp) == reinterpret_cast<HMENU>(data)) {
        auto workspace = Workspace::Get(FrontTab(window));
        const auto mode = workspace ? workspace->Mode() : Layout::Single;
        CheckMenuRadioItem(reinterpret_cast<HMENU>(data), ModeCommand(0), ModeCommand(3),
                           ModeCommand(static_cast<unsigned>(mode)), MF_BYCOMMAND);
    } else if (msg == g_refreshMessage) {
        if (HWND tab = FrontTab(window)) {
            if (auto workspace = Workspace::Get(tab)) workspace->RestoreOnNavigation();
            else if (g_startupLayout && !IsIconic(window) && FindSlot(tab).view) {
                if (auto created = Workspace::Create(tab)) {
                    auto mode = g_startupLayout == 4 ? Layout::Single : static_cast<Layout>(g_startupLayout);
                    created->SetMode(mode, true);
                }
            }
        }
        return 0;
    } else if ((msg == WM_SYSCOMMAND || (msg == WM_COMMAND && !lp && !HIWORD(wp))) &&
               wp >= ModeCommand(0) && wp <= ModeCommand(3) && (wp - ModeCommand(0)) % 0x10 == 0) {
        if (HWND tab = FrontTab(window)) {
            const auto mode = static_cast<Layout>((wp - ModeCommand(0)) / 0x10);
            auto workspace = Workspace::Get(tab);
            if (!workspace && mode != Layout::Single && FindSlot(tab).view) workspace = Workspace::Create(tab);
            if (workspace) workspace->SetMode(mode);
        }
        return 0;
    } else if (msg == WM_SIZE && g_startupLayout && wp != SIZE_MINIMIZED) {
        PostMessageW(window, g_refreshMessage, 0, 0);
    }
    return DefSubclassProc(window, msg, wp, lp);
}

void AttachFrame(HWND window) {
    if (!g_running || !IsExplorerFrame(window) || GetWindowSubclass(window, FrameProc, kSubclassId, nullptr)) return;
    HMENU menu = GetSystemMenu(window, FALSE);
    if (!menu || GetMenuState(menu, kMenuRoot, MF_BYCOMMAND) != static_cast<UINT>(-1)) return;
    HMENU layouts = CreatePopupMenu();
    if (!layouts) return;
    for (unsigned i = 0; i < kLayoutNames.size(); ++i) {
        if (!AppendMenuW(layouts, MF_STRING, ModeCommand(i), kLayoutNames[i])) {
            DestroyMenu(layouts);
            return;
        }
    }
    MENUITEMINFOW item{};
    item.cbSize = sizeof(item);
    item.fMask = MIIM_ID | MIIM_STRING | MIIM_SUBMENU;
    item.wID = kMenuRoot;
    item.hSubMenu = layouts;
    item.dwTypeData = const_cast<PWSTR>(kMenuTitle);
    if (!InsertMenuItemW(menu, SC_CLOSE, FALSE, &item)) {
        DestroyMenu(layouts);
        return;
    }
    if (!SetWindowSubclass(window, FrameProc, kSubclassId, reinterpret_cast<DWORD_PTR>(layouts))) {
        DeleteMenu(menu, kMenuRoot, MF_BYCOMMAND);
        return;
    }
    if (g_startupLayout && !IsIconic(window)) PostMessageW(window, g_refreshMessage, 0, 0);
}

LRESULT CALLBACK AttachHook(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION) {
        const auto& message = *reinterpret_cast<const CWPSTRUCT*>(lp);
        if (message.message == g_attachMessage) AttachFrame(message.hwnd);
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

BOOL CALLBACK AttachExisting(HWND window, LPARAM) {
    if (!IsExplorerFrame(window)) return TRUE;
    const DWORD thread = GetWindowThreadProcessId(window, nullptr);
    if (thread == GetCurrentThreadId()) {
        AttachFrame(window);
    } else if (HHOOK hook = SetWindowsHookExW(WH_CALLWNDPROC, AttachHook, nullptr, thread)) {
        SendMessageTimeoutW(window, g_attachMessage, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 1500, nullptr);
        UnhookWindowsHookEx(hook);
    }
    return TRUE;
}

BOOL CALLBACK DetachExisting(HWND window, LPARAM) {
    if (IsExplorerFrame(window) &&
        !SendMessageTimeoutW(window, g_detachMessage, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 1500, nullptr) &&
        IsWindow(window)) {
        KeepModuleMapped();
        PostMessageW(window, g_detachMessage, 0, 0);
        Wh_Log(L"Explorer UI 线程暂未响应。回调保留至清理完成或 Explorer 退出。");
    }
    return TRUE;
}

HWND WINAPI CreateWindowHook(DWORD exStyle, LPCWSTR className, LPCWSTR title, DWORD style, int x, int y,
                             int width, int height, HWND parent, HMENU menu, HINSTANCE instance, LPVOID param) {
    const bool atom = IS_INTRESOURCE(className);
    const bool nativeView = (style & WS_CHILD) && className && !atom && wcscmp(className, kViewClass) == 0;
    if (g_running && g_input.users && nativeView) {
        HWND tab = HasClass(parent, kTabClass) ? parent : TabForFileSlot(parent);
        if (auto workspace = Workspace::Get(tab)) {
            RECT rect{};
            if (workspace->BoundPrimarySlot(parent, rect)) {
                x = rect.left;
                y = rect.top;
                width = rect.right - rect.left;
                height = rect.bottom - rect.top;
            }
        }
    }
    HWND window = g_createWindowExW(exStyle, className, title, style, x, y, width, height, parent, menu, instance, param);
    if (!window || !g_running || !className) return window;
    if (!(style & WS_CHILD) && (atom ? HasClass(window, L"CabinetWClass") : wcscmp(className, L"CabinetWClass") == 0)) {
        AttachFrame(window);
    }
    if (nativeView || ((style & WS_CHILD) && atom && HasClass(window, kViewClass))) {
        if (g_input.users && HasClass(parent, kTabClass)) {
            if (auto workspace = Workspace::Get(parent)) workspace->TrackIncomingView(window);
        } else if (HWND tab = TabForFileSlot(parent)) {
            if (auto workspace = Workspace::Get(tab)) {
                workspace->AdoptPrimaryView(parent, window);
                PostMessageW(tab, g_refreshMessage, 0, 0);
            }
            else if (g_startupLayout && IsExplorerFrame(GetParent(tab))) {
                PostMessageW(GetParent(tab), g_refreshMessage, 0, 0);
            }
        }
    }
    if (g_input.users && (style & WS_CHILD) && HasClass(parent, L"NamespaceTreeControl") &&
        HasClass(window, WC_TREEVIEWW)) {
        HWND direct = GetParent(GetParent(parent));
        HWND tab = GetParent(GetParent(direct));
        if (HasClass(tab, kTabClass) && Workspace::Get(tab)) PostMessageW(tab, g_refreshMessage, 0, 0);
    }
    return window;
}

bool SupportedWindows() {
    using RtlGetVersionFn = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
    auto versionFunction = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"),
                                                                           "RtlGetVersion"));
    RTL_OSVERSIONINFOEXW version{};
    version.dwOSVersionInfoSize = sizeof(version);
    return versionFunction && versionFunction(reinterpret_cast<PRTL_OSVERSIONINFOW>(&version)) == 0 &&
           version.dwMajorVersion == 10 && version.dwBuildNumber >= 22621 && version.wProductType == VER_NT_WORKSTATION;
}

}  // namespace

BOOL Wh_ModInit() {
    if (!SupportedWindows()) return FALSE;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<PCWSTR>(&SurfaceProc), &g_module)) return FALSE;
    g_attachMessage = RegisterWindowMessageW(L"Ancho.ExplorerMultiPane.Attach.2");
    g_detachMessage = RegisterWindowMessageW(L"Ancho.ExplorerMultiPane.Detach.2");
    g_refreshMessage = RegisterWindowMessageW(L"Ancho.ExplorerMultiPane.Refresh.2");
    g_listaryMessage = RegisterWindowMessageW(L"WM_LISTARY_SENDMESSAGE");
    g_startupLayout = static_cast<unsigned>(std::clamp(Wh_GetIntSetting(L"startupLayout"), 0, 4));
    g_rememberWorkspace = Wh_GetIntSetting(L"rememberWorkspace") != 0;
    if (!g_attachMessage || !g_detachMessage || !g_refreshMessage) return FALSE;
    WNDCLASSW surface{};
    surface.hInstance = g_module;
    surface.lpszClassName = kSurfaceClass;
    surface.lpfnWndProc = SurfaceProc;
    surface.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassW(&surface)) return FALSE;
    if (!Wh_SetFunctionHook(reinterpret_cast<void*>(CreateWindowExW), reinterpret_cast<void*>(CreateWindowHook),
                            reinterpret_cast<void**>(&g_createWindowExW))) {
        UnregisterClassW(kSurfaceClass, g_module);
        return FALSE;
    }
    g_running = true;
    return TRUE;
}

void Wh_ModAfterInit() {
    EnumWindows(AttachExisting, 0);
}

void Wh_ModBeforeUninit() {
    g_running = false;
    EnumWindows(DetachExisting, 0);
}

void Wh_ModUninit() {
    if (!UnregisterClassW(kSurfaceClass, g_module)) KeepModuleMapped();
}

BOOL Wh_ModSettingsChanged(BOOL* reload) {
    *reload = TRUE;
    return TRUE;
}
