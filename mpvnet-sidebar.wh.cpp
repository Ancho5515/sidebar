// ==WindhawkMod==
// @id              mpvnet-sidebar
// @name            mpv.net 播放列表侧栏
// @description     在 mpv.net 右侧内嵌可搜索的播放列表，F8 切换
// @version         0.2.4
// @author          Ancho
// @include         mpvnet.exe
// @architecture    amd64
// @compilerOptions -lcomctl32 -lgdi32 -ladvapi32 -lshell32 -lole32 -luuid -lcomdlg32
// ==/WindhawkMod==

// ==WindhawkModReadme==
/*
# mpv.net 播放列表侧栏

启用后启动 mpv.net。按 F8 展开或收起，拖动左边缘调宽。双击播放，Delete 只移除列表条目。
在搜索框按 Esc 清空。点击加号或将文件、文件夹拖到侧栏添加。右键可复制路径、打开所在文件夹或清空列表。
窗口模式下为侧栏额外留宽，全屏时自动隐藏。侧栏按扩展名只显示和添加音视频，拖入文件夹可递归添加。已播放条目右侧显示总时长。
使用播放器进程内的 libmpv，无需设置 IPC 或安装脚本。
*/
// ==/WindhawkModReadme==

// ==WindhawkModSettings==
/*
- ShowOnStart: true
  $name: 启动时显示侧栏
- Width: 280
  $name: 默认宽度 (DIP)
- RememberWidth: true
  $name: 记忆宽度
- RememberOpen: true
  $name: 记忆展开状态
- Follow: true
  $name: 当前播放项自动定位
- Debug: false
  $name: 调试日志
*/
// ==/WindhawkModSettings==

#include <windhawk_utils.h>
#include <windowsx.h>
#include <shlobj.h>
#include <commdlg.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
#include <utility>

namespace {
using std::wstring;
using std::vector;
using std::string;
using namespace WindhawkUtils;
constexpr wchar_t panelClass[] = L"Ancho.Mpvnet.Playlist";
constexpr char section[] = "ancho_mpvnet_sidebar";
HINSTANCE module;
UINT syncMsg, layoutMsg, attachMsg, detachMsg, toggleMsg, settingsMsg;
HWND frame, video, panel, edit;
std::atomic<HWND> settingsTarget{};
std::atomic<int> inset{};
std::atomic<bool> stopping{}, claimed{}, debug{};
HANDLE worker, cancel, ready;

// Small ABI subset of mpv/client.h. No import library or headers to deploy.
namespace mp {
enum { None = 0, String = 1, Flag = 3, Int64 = 4, Double = 5, NodeFormat = 6, Array = 7, Map = 8 };
struct List;
struct Node {
    union { char* str; int flag; int64_t number; List* list; };
    int format;
};
struct List { int num; Node* values; char** keys; };
struct Event { int id, error; uint64_t user; void* data; };
struct Message { int num; char** args; };
using Handle = void*;
Event* (*waitEvent)(Handle, double);
int (*initialize)(Handle);
Handle (*weak)(Handle, const char*);
int (*observe)(Handle, uint64_t, const char*, int);
int (*get)(Handle, const char*, int, void*);
void (*release)(void*);
void (*freeNode)(Node*);
int (*command)(Handle, const char**);
void (*wake)(Handle);
void (*destroy)(Handle);
const char* (*name)(Handle);
Handle client;
static_assert(sizeof(Node) == 16 && sizeof(Event) == 24);
}

wstring Wide(const char* s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    if (n <= 1) return {};
    wstring out(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s, -1, out.data(), n);
    out.pop_back();
    return out;
}

string Utf8(const wstring& s) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr);
    string out(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}

struct Entry {
    int64_t id;
    wstring path;
    size_t offset;
    int seconds;
    const wchar_t* label() const { return path.c_str() + offset; }
};
struct Snapshot {
    vector<Entry> rows;
    int64_t current = -1;
    bool fullscreen = false;
    int videoWidth = 0, videoHeight = 0;
};
enum Action { Play = 1, Add, Remove, Clear, Locate, Copy };
struct Request { Action action; int64_t id; wstring path; };
std::mutex guard;
vector<Request> requests;
Snapshot pending;
bool posted;

// Only the worker calls blocking player APIs. UI messages carry no pointers.
void Queue(Action action, int64_t id = -1, wstring path = {}) {
    std::lock_guard lock(guard);
    if (!mp::client || stopping) return;
    requests.push_back({action, id, std::move(path)});
    mp::wake(mp::client);
}

bool IsLocalPath(const wstring& path) {
    return !path.empty() && path.find(L"://") == wstring::npos;
}

bool LocalDirectory(const wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY);
}

bool ReadOption(const char* key, string& value) {
    char* text = nullptr;
    if (mp::get(mp::client,key,mp::String,&text) < 0) return false;
    value = text;
    mp::release(text);
    return true;
}

vector<wstring> mediaExtensions;

void ReadMediaExtensions() {
    for (auto key : {"video-exts", "audio-exts"}) {
        string list;
        if (!ReadOption(key, list)) continue;
        for (size_t start = 0; start < list.size();) {
            auto end = list.find(',', start);
            if (end != start) mediaExtensions.push_back(L"." + Wide(list.substr(start, end-start).c_str()));
            if (end == string::npos) break;
            start = end + 1;
        }
    }
}

bool IsMedia(const wstring& path) {
    auto end = IsLocalPath(path) ? path.size() : path.find_first_of(L"?#");
    if (end == wstring::npos) end = path.size();
    auto dot = path.rfind(L'.', end);
    if (dot == wstring::npos) return false;
    for (const auto& ext : mediaExtensions)
        if (ext.size() == end-dot && !_wcsnicmp(path.data()+dot, ext.c_str(), ext.size())) return true;
    return false;
}

// Keep metadata for live playlist IDs only. Duplicate paths can have different histories.
struct ItemInfo { bool directory, media; int seconds; };
std::unordered_map<int64_t, ItemInfo> known;

int Duration(int index, int64_t id, int previous) {
    using namespace mp;
    double value = 0;
    int64_t pos = -1, check = -1;
    // Recheck the playing ID after the read, in case the file changed during the snapshot.
    if (get(client,"duration",Double,&value) >= 0 && value > 0 && value < INT_MAX &&
        get(client,"playlist-playing-pos",Int64,&pos) >= 0 && pos == index &&
        get(client,("playlist/"+std::to_string(index)+"/id").c_str(),Int64,&check) >= 0 && check == id)
        return std::max(1, int(std::lround(value)));
    return previous;
}

bool ReadPlaylist(Snapshot* out, int64_t wanted = -1, int* index = nullptr,
                  vector<Request>* folders = nullptr) {
    using namespace mp;
    Node root{};
    if (get(client, "playlist", NodeFormat, &root) < 0) return false;
    bool valid = root.format == Array && root.list;
    if (valid) {
        std::unordered_map<int64_t, ItemInfo> next;
        // 键借用本次快照中的 UTF-8 字符串，在 freeNode 前释放。时长仍按条目 ID 保存。
        std::unordered_map<std::string_view, bool> directories;
        const auto isDirectory = [&](const char* key, const wstring& path) {
            if (!IsLocalPath(path)) return false;
            auto [entry, inserted] = directories.try_emplace(key);
            if (inserted) entry->second = LocalDirectory(path);
            return entry->second;
        };
        if (out) {
            out->rows.reserve(root.list->num);
            next.reserve(root.list->num);
        }
        for (int i = 0; i < root.list->num; ++i) {
            Node& item = root.list->values[i];
            if (item.format != Map) continue;
            int64_t id = -1;
            const char* filename = "";
            const char* source = nullptr;
            bool playing = false, current = false;
            for (int j = 0; j < item.list->num; ++j) {
                auto key = item.list->keys[j];
                auto& val = item.list->values[j];
                if (val.format == Int64 && !strcmp(key, "id")) id = val.number;
                if (!out) continue;
                if (val.format == String && !strcmp(key, "filename")) filename = val.str;
                if (val.format == String && !strcmp(key, "playlist-path")) source = val.str;
                if (val.format == Flag && !strcmp(key, "playing")) playing = val.flag;
                if (val.format == Flag && !strcmp(key, "current")) current = val.flag;
            }
            if (id < 0) continue;
            if (index && id == wanted) { *index = i; break; }
            if (out) {
                auto path = Wide(filename);
                auto old = known.find(id);
                ItemInfo info = old == known.end() ? ItemInfo{isDirectory(filename, path), IsMedia(path), 0}
                                                   : old->second;
                if (playing && info.media && !info.directory) info.seconds = Duration(i,id,info.seconds);
                next.emplace(id, info);
                if (info.directory) {
                    // A single opened file can auto-list sibling folders. Don't scan those.
                    if (folders && old == known.end() && !current && !playing &&
                        (!source || isDirectory(source, Wide(source))))
                        folders->push_back({Add, id, std::move(path)});
                    continue;
                }
                if (!info.media) continue;
                auto offset = path.find_last_of(L"\\/") + 1;
                if (offset == path.size()) offset = 0;
                out->rows.push_back({id, std::move(path), offset, info.seconds});
                if (playing || (current && out->current == -1)) out->current = id;
            }
        }
        if (out) known.swap(next);
    }
    freeNode(&root);
    return valid;
}

int Command(const char* cmd, const char* first = nullptr, const char* second = nullptr,
            const char* third = nullptr) {
    const char* args[] = {cmd, first, second, third, nullptr};
    int result = mp::command(mp::client, args);
    if (result < 0 && debug) Wh_Log(L"%S failed (%d)", cmd, result);
    return result;
}

// loadlist expands a directory immediately, even when another item is playing.
// Limit the process-wide options to this single synchronous command.
bool LoadFolder(const wstring& path, int index = -1) {
    string mode, types;
    if (!ReadOption("directory-mode",mode) || !ReadOption("directory-filter-types",types) ||
        Command("set","directory-mode","recursive") < 0) return false;
    bool added = false;
    if (Command("set","directory-filter-types","video,audio") >= 0) {
        added = Command("loadlist", Utf8(path).c_str(), index < 0 ? "append-play" : "insert-at",
                        index < 0 ? nullptr : std::to_string(index).c_str()) >= 0;
        Command("set","directory-filter-types",types.c_str());
    }
    Command("set","directory-mode",mode.c_str());
    return added;
}

void Execute(const Request& r) {
    if (r.action == Add) {
        // mpv 0.41 uses append-play. The +play syntax requires 0.42.
        if (IsLocalPath(r.path) && LocalDirectory(r.path)) LoadFolder(r.path);
        else if (IsMedia(r.path)) Command("loadfile", Utf8(r.path).c_str(), "append-play");
    } else if (r.action == Clear) {
        Command("stop");
    } else {
        int index = -1;
        ReadPlaylist(nullptr, r.id, &index);
        if (index >= 0)
            Command(r.action == Play ? "playlist-play-index" : "playlist-remove",
                    std::to_string(index).c_str());
    }
}

void Publish() {
    Snapshot next;
    int full = 0;
    vector<Request> folders;
    if (!ReadPlaylist(&next, -1, nullptr, &folders)) return;
    for (auto& folder : folders) {
        if (stopping) return;
        int index = -1;
        ReadPlaylist(nullptr, folder.id, &index);
        if (index >= 0 && LoadFolder(folder.path, index))
            Execute({Remove, folder.id, {}});
    }
    // Newly inserted files arrive in the next observed playlist change.
    mp::get(mp::client, "fullscreen", mp::Flag, &full);
    next.fullscreen = full;
    int64_t w = 0, h = 0, rotate = 0;
    if (mp::get(mp::client,"dwidth",mp::Int64,&w) >= 0 &&
        mp::get(mp::client,"dheight",mp::Int64,&h) >= 0 && w > 0 && h > 0) {
        mp::get(mp::client,"video-out-params/rotate",mp::Int64,&rotate);
        if (rotate == 90 || rotate == 270) std::swap(w,h);
        next.videoWidth = int(w);
        next.videoHeight = int(h);
    }
    std::lock_guard lock(guard);
    pending = std::move(next);
    if (!posted) posted = PostMessageW(frame, syncMsg, 0, 0);
}

// All UI state below is owned by the mpv.net frame thread.
Snapshot data;
vector<int> visible;
int64_t selected = -1;
int dpi = 96, width = 280, scroll, hover = -1, wheel;
bool expanded = true, rememberWidth, rememberOpen, follow, resizing, scrolling;
int thumbGrab;
wstring query;
HFONT normal, bold, small;
HBRUSH field;
struct Colors { COLORREF bg, line, text, muted, accent, active, hover, selection, input; } colors;

int D(int dip) { return MulDiv(dip, dpi, 96); }
RECT Bounds(HWND h) { RECT r{}; GetClientRect(h, &r); return r; }
int Top() { return D(94); }
int Row() { return D(26); }
int Page() { return std::max(1, (int(Bounds(panel).bottom) - Top() - D(4)) / Row()); }
int Limit() { return std::max(0, int(visible.size()) - Page()); }
void Redraw() { InvalidateRect(panel, nullptr, FALSE); }

void Settings(bool initial) {
    rememberOpen = Wh_GetIntSetting(L"RememberOpen");
    rememberWidth = Wh_GetIntSetting(L"RememberWidth");
    follow = Wh_GetIntSetting(L"Follow");
    debug = Wh_GetIntSetting(L"Debug");
    int base = Wh_GetIntSetting(L"Width");
    width = std::clamp(rememberWidth ? Wh_GetIntValue(L"Width", base) : base, 196, 720);
    if (initial) {
        bool open = Wh_GetIntSetting(L"ShowOnStart");
        expanded = rememberOpen ? Wh_GetIntValue(L"Open", open) : open;
    }
}

void Theme() {
    DWORD light = 1, bytes = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &bytes);
    colors = light ? Colors{RGB(249,250,252),RGB(221,225,231),RGB(30,35,44),RGB(94,104,119),
                            RGB(0,94,173),RGB(222,237,254),RGB(235,239,244),RGB(226,230,238),RGB(255,255,255)}
                   : Colors{RGB(30,32,36),RGB(61,65,72),RGB(235,238,243),RGB(167,175,189),
                            RGB(112,193,255),RGB(33,61,86),RGB(46,50,57),RGB(56,62,73),RGB(40,43,49)};
    if (field) DeleteObject(field);
    field = CreateSolidBrush(colors.input);
    InvalidateRect(edit, nullptr, TRUE);
    Redraw();
}

void Fonts() {
    dpi = GetDpiForWindow(frame);
    auto font = [](int size, int weight) {
        return CreateFontW(-D(size), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH, L"Microsoft YaHei UI");
    };
    HFONT old = normal;
    normal = font(13, FW_NORMAL);
    SendMessageW(edit, WM_SETFONT, WPARAM(normal), TRUE);
    if (old) DeleteObject(old);
    if (bold) DeleteObject(bold);
    if (small) DeleteObject(small);
    bold = font(15, FW_SEMIBOLD);
    small = font(12, FW_NORMAL);
}

void Reveal(int i) {
    if (i < scroll) scroll = i;
    if (i >= scroll + Page()) scroll = i - Page() + 1;
    scroll = std::clamp(scroll, 0, Limit());
}

void Filter(bool locate) {
    visible.clear();
    int current = -1;
    bool found = false;
    for (int i = 0; i < int(data.rows.size()); ++i) {
        auto& e = data.rows[i];
        if (!query.empty() && FindStringOrdinal(FIND_FROMSTART, e.label(), -1, query.c_str(), -1, TRUE) < 0)
            continue;
        if (e.id == data.current) current = int(visible.size());
        if (e.id == selected) found = true;
        visible.push_back(i);
    }
    if (!found) selected = -1;
    scroll = std::clamp(scroll, 0, Limit());
    if (locate && follow && current >= 0) Reveal(current);
    hover = -1;
    SetWindowTextW(panel,(L"播放列表 · " + std::to_wstring(data.rows.size())).c_str());
    Redraw();
}

// Keep the video-only size separate from the final client size. Repeated player
// notifications, maximization and fullscreen restores must not add the inset twice.
SIZE plain{}, fitted{};
bool sizingFrame, fitting, fitPosted, synced;

void FitFrame() {
    if (!synced || fitting || sizingFrame || data.fullscreen || IsZoomed(frame) || IsIconic(frame)) return;
    auto r = Bounds(frame);
    RECT window{};
    MONITORINFO monitor{sizeof(monitor)};
    if (!GetWindowRect(frame,&window) ||
        !GetMonitorInfoW(MonitorFromWindow(frame,MONITOR_DEFAULTTONEAREST),&monitor)) return;
    auto work = monitor.rcWork;
    int borderX = window.right - window.left - r.right;
    int borderY = window.bottom - window.top - r.bottom;
    int maxW = work.right - work.left - borderX, maxH = work.bottom - work.top - borderY;
    bool same = r.right == fitted.cx && r.bottom == fitted.cy;
    if (!same) {
        plain = {r.right, r.bottom};
        fitted = {};
    }
    if (!expanded && !same) return;
    if (maxW < D(416) || maxH < D(148) || plain.cx < D(220) || plain.cy < D(148)) return;

    int side = expanded ? std::min(D(width),maxW-D(220)) : 0;
    int h = std::min(int(plain.cy),maxH);
    int w = plain.cx;
    if (side && data.videoWidth && data.videoHeight) {
        // mpv.net sizes its whole client to the video aspect, including on file changes.
        int target = MulDiv(h,data.videoWidth,data.videoHeight);
        if (target > 0 && std::abs(target-w) > 1) w = std::max(D(220),target);
        plain.cx = w;
    }
    if (w > maxW-side) {
        h = std::max(D(148),MulDiv(h,maxW-side,w));
        w = maxW-side;
    }
    int outerW = w + side + borderX, outerH = h + borderY;
    // mpv.net recenters its own video-only rectangle when loading a file.
    // Preserve that center, or each file change shifts the window half a sidebar.
    int x = resizing ? window.right - outerW : window.left + (r.right-w-side)/2;
    x = std::clamp(x,int(work.left),int(work.right)-outerW);
    int y = std::clamp(int(window.top),int(work.top),int(work.bottom)-outerH);
    fitted = side ? SIZE{w+side,h} : SIZE{};
    if (r.right == w+side && r.bottom == h) return;
    fitting = true;
    SetWindowPos(frame,nullptr,x,y,outerW,outerH,SWP_NOACTIVATE | SWP_NOZORDER);
    fitting = false;
}

void Arrange() {
    if (!panel || IsIconic(frame)) return;
    FitFrame();
    RECT r = Bounds(frame);
    int side = expanded && !data.fullscreen && r.right >= D(416) && r.bottom >= D(148)
             ? std::min(D(width), int(r.right) - D(220)) : 0;
    inset = side;
    if (!side && (GetFocus() == edit || GetFocus() == panel)) SetFocus(frame);
    SetWindowPos(panel, HWND_TOP, r.right - side, 0, side, r.bottom,
                 SWP_NOACTIVATE | (side ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    PostMessageW(video, layoutMsg, 0, 0);
}

void Toggle() {
    if (data.fullscreen) return;
    expanded = !expanded;
    if (rememberOpen) Wh_SetIntValue(L"Open", expanded);
    Arrange();
}


RECT Thumb() {
    RECT r = Bounds(panel);
    int track = r.bottom - Top() - D(4);
    if (!Limit() || track <= 0) return {};
    int height = std::max(D(24), MulDiv(track, Page(), int(visible.size())));
    int y = Top() + MulDiv(track - height, scroll, Limit());
    return {r.right - D(6), y, r.right - D(3), y + height};
}

void SetHover(int hit) {
    if (hover == hit) return;
    auto dirty = Bounds(panel);
    for (int i : {hover, hit}) {
        if (i == -2) {
            dirty.top = 0;
            dirty.bottom = D(48);
        } else if (i >= 0) {
            dirty.top = Top() + (i - scroll) * Row();
            dirty.bottom = dirty.top + Row();
        } else continue;
        InvalidateRect(panel, &dirty, FALSE);
    }
    hover = hit;
}

void ScrollTo(int next) {
    next = std::clamp(next, 0, Limit());
    if (next == scroll) return;
    const int delta = std::exchange(scroll, next) - next;
    // 仅平移列表里的完整行和裁切行。搜索栏保持原位，滚动条单独更新。
    auto area = Bounds(panel);
    area.top = Top();
    area.right -= D(7);
    if (std::abs(delta) >= Page() ||
        ScrollWindowEx(panel, 0, delta * Row(), &area, &area, nullptr, nullptr, SW_INVALIDATE) == ERROR) {
        Redraw();
        return;
    }
    area.left = area.right;
    area.right += D(7);
    InvalidateRect(panel, &area, FALSE);
}

void Paint(HDC dc, HDC target = nullptr) {
    auto r = Bounds(panel);
    const int w = r.right, h = r.bottom;
    if (!w || !h) return;
    auto& c = colors;
    int saved = SaveDC(dc);
    SetBkMode(dc, TRANSPARENT);
    SelectObject(dc, GetStockObject(DC_BRUSH));
    SelectObject(dc, GetStockObject(DC_PEN));
    auto box = [&](int x, int y, int right, int bottom, COLORREF fill, COLORREF edge, int radius) {
        SetDCBrushColor(dc, fill);
        SetDCPenColor(dc, edge);
        RoundRect(dc, x, y, right, bottom, D(radius), D(radius));
    };
    auto label = [&](const wchar_t* str, HFONT f, COLORREF color, int x, int y, int right, int bottom, UINT align = DT_LEFT) {
        RECT a{x,y,right,bottom};
        SelectObject(dc, f);
        SetTextColor(dc, color);
        DrawTextW(dc, str, -1, &a, align | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
    };
    auto line = [&](int x, int y, int right, int bottom, COLORREF color) {
        RECT a{x,y,right,bottom};
        SetDCBrushColor(dc, color);
        FillRect(dc, &a, HBRUSH(GetStockObject(DC_BRUSH)));
    };
    line(0,0,w,h,c.bg);
    line(0,0,resizing ? D(3) : 1,h,resizing ? c.accent : c.line);
    label(L"播放列表", bold, c.text, D(16), 0, D(90), D(48));
    wstring count = std::to_wstring(data.rows.size());
    if (!query.empty()) count = std::to_wstring(visible.size()) + L" / " + count;
    label(count.c_str(), small, c.muted, D(94), 0, w-D(46), D(48));
    if (hover == -2) box(w-D(42),D(9),w-D(12),D(39),c.hover,c.hover,10);
    line(w-D(34),D(24)-1,w-D(20),D(24)+1,c.text);
    line(w-D(27)-1,D(17),w-D(27)+1,D(31),c.text);
    box(D(14),D(48),w-D(14),D(80),c.input,GetFocus()==edit ? c.accent : c.line,10);
    SetDCPenColor(dc, c.muted);
    Ellipse(dc,D(25),D(58),D(35),D(68));
    MoveToEx(dc,D(33),D(66),nullptr); LineTo(dc,D(38),D(71));
    if (!query.empty())
        label(L"×",bold,c.muted,w-D(44),D(48),w-D(14),D(80),DT_CENTER);
    line(D(14),D(88),w-D(14),D(88)+1,c.line);
    if (visible.empty()) {
        int mid = Top() + (h-Top())/2;
        label(query.empty()? L"播放列表为空" : L"没有匹配的文件",normal,c.text,D(8),mid-D(24),w-D(8),mid,DT_CENTER);
        if (h-Top() > D(60))
            label(query.empty()? L"拖入文件或文件夹，或点击 +" : L"按 Esc 清空搜索",small,c.muted,
                  D(8),mid,w-D(8),mid+D(24),DT_CENTER);
    }
    auto measure = [&](const wchar_t* text) {
        SelectObject(dc,small);
        SIZE size{};
        GetTextExtentPoint32W(dc,text,int(wcslen(text)),&size);
        return int(size.cx);
    };
    int gutter = D(13) + measure(std::to_wstring(data.rows.size()).c_str());
    for (int i = scroll, y = Top(); i < int(visible.size()) && y < h; ++i, y += Row()) {
        // 双缓冲位图没有原窗口的更新区域。跳过最终不会复制到窗口的行。
        RECT row{0, y, w - D(7), y + Row()};
        if (target && !RectVisible(target, &row)) continue;
        int index = visible[i];
        auto& e = data.rows[index];
        bool playing = e.id == data.current, sel = e.id == selected;
        COLORREF fill = playing ? c.active : sel ? c.selection : c.hover;
        if (playing || sel || i == hover)
            box(D(5),y+D(1),w-D(8),y+Row()-D(1),fill,sel ? c.accent : fill,7);
        if (playing) box(D(6),y+D(6),D(9),y+Row()-D(6),c.accent,c.accent,3);
        label(std::to_wstring(index+1).c_str(),small,playing ? c.accent : c.muted,
              D(11),y,gutter,y+Row(),DT_RIGHT);
        int right = w-D(13);
        if (int s = e.seconds) {
            wchar_t time[24];
            if (s >= 3600) swprintf_s(time,L"%d:%02d:%02d",s/3600,s/60%60,s%60);
            else swprintf_s(time,L"%02d:%02d",s/60,s%60);
            int left = right - measure(time) - D(2);
            label(time,small,playing ? c.accent : c.muted,left,y,right,y+Row(),DT_RIGHT);
            right = left - D(5);
        }
        label(e.label(),normal,playing ? c.accent : c.text,gutter+D(6),y,right,y+Row());
    }
    auto thumb = Thumb();
    if (thumb.bottom) box(thumb.left,thumb.top,thumb.right,thumb.bottom,c.muted,c.muted,3);
    RestoreDC(dc, saved);
}

void AddFiles() {
    vector<wchar_t> buf(65536);
    OPENFILENAMEW of{sizeof(of)};
    of.hwndOwner = frame;
    of.lpstrTitle = L"添加到播放列表";
    wstring filter = L"音视频文件";
    filter.push_back(0);
    for (const auto& ext : mediaExtensions) {
        if (filter.back()) filter += L';';
        filter += L"*" + ext;
    }
    filter.push_back(0);
    of.lpstrFilter = filter.c_str();
    of.lpstrFile = buf.data();
    of.nMaxFile = DWORD(buf.size());
    of.Flags = OFN_EXPLORER | OFN_ALLOWMULTISELECT | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_DONTADDTORECENT;
    if (!GetOpenFileNameW(&of)) return;
    wstring first = buf.data();
    auto next = buf.data() + first.size() + 1;
    if (!*next) Queue(Add, -1, first);
    else for (; *next; next += wcslen(next)+1) Queue(Add, -1, first + L"\\" + next);
}

void DropFiles(HDROP drop) {
    UINT n = DragQueryFileW(drop, 0xffffffff, nullptr, 0);
    for (UINT i = 0; i < n; ++i) {
        wstring s(DragQueryFileW(drop, i, nullptr, 0)+1, 0);
        if (DragQueryFileW(drop, i, s.data(), UINT(s.size()))) {
            s.pop_back();
            Queue(Add, -1, std::move(s));
        }
    }
}

// WinForms already uses OLE drops on the host. Register only our child.
struct FileDrop final : IDropTarget {
    FORMATETC format{CF_HDROP,nullptr,DVASPECT_CONTENT,-1,TYMED_HGLOBAL};
    bool accept = false;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** p) override {
        if (!p) return E_POINTER;
        *p = id == IID_IUnknown || id == IID_IDropTarget ? this : nullptr;
        if (!*p) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* obj, DWORD, POINTL, DWORD* effect) override {
        accept = obj->QueryGetData(&format) == S_OK;
        *effect &= accept ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL, DWORD* effect) override {
        *effect &= accept ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragLeave() override { accept = false; return S_OK; }
    HRESULT STDMETHODCALLTYPE Drop(IDataObject* obj, DWORD, POINTL, DWORD* effect) override {
        STGMEDIUM medium{};
        if ((*effect & DROPEFFECT_COPY) && SUCCEEDED(obj->GetData(&format, &medium))) {
            DropFiles(HDROP(medium.hGlobal));
            ReleaseStgMedium(&medium);
            *effect = DROPEFFECT_COPY;
        } else *effect = DROPEFFECT_NONE;
        return S_OK;
    }
} dropTarget;
bool ole, registered;

void CopyPath(const wstring& path) {
    size_t size = (path.size()+1)*sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!mem) return;
    void* p = GlobalLock(mem);
    if (p) {
        memcpy(p,path.c_str(),size);
        GlobalUnlock(mem);
        if (OpenClipboard(panel)) {
            if (EmptyClipboard() && SetClipboardData(CF_UNICODETEXT,mem)) mem = nullptr;
            CloseClipboard();
        }
    }
    if (mem) GlobalFree(mem);
}

int Hit(int x, int y) {
    int w = Bounds(panel).right;
    if (y >= D(6) && y < D(44) && x >= w-D(46)) return -2;
    if (y >= D(48) && y < D(80) && x >= w-D(46) && !query.empty()) return -3;
    if (y < Top() || x < D(7) || x >= w-D(7)) return -1;
    int i = (y-Top()) / Row() + scroll;
    return i < int(visible.size()) ? i : -1;
}

void Menu(POINT pt) {
    int hit = Hit(pt.x, pt.y);
    wstring path;
    int64_t id = -1;
    if (hit >= 0) {
        auto& e = data.rows[visible[hit]];
        selected = id = e.id;
        path = e.path;
        Redraw();
    }
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    UINT item = id < 0 ? MF_GRAYED : MF_STRING;
    AppendMenuW(menu,item,Play,L"播放");
    AppendMenuW(menu,MF_STRING,Add,L"添加文件…");
    AppendMenuW(menu,item,Remove,L"从播放列表移除\tDel");
    AppendMenuW(menu,data.rows.empty() ? MF_GRAYED : MF_STRING,Clear,L"清空播放列表");
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    AppendMenuW(menu,path.find(L"://") != wstring::npos ? MF_GRAYED : item,Locate,L"打开文件所在文件夹");
    AppendMenuW(menu,item,Copy,L"复制文件路径");
    ClientToScreen(panel,&pt);
    int action = TrackPopupMenu(menu,TPM_RETURNCMD | TPM_RIGHTBUTTON,pt.x,pt.y,0,panel,nullptr);
    DestroyMenu(menu);
    if (action == Add) AddFiles();
    else if (action == Copy) CopyPath(path);
    else if (action == Locate) {
        std::replace(path.begin(),path.end(),L'/',L'\\');
        if (auto pidl = ILCreateFromPathW(path.c_str())) {
            SHOpenFolderAndSelectItems(pidl,0,nullptr,0);
            ILFree(pidl);
        }
    } else if (action) Queue(Action(action),id);
}

LRESULT CALLBACK EditProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    if ((msg == WM_PAINT || msg == WM_PRINTCLIENT) && query.empty() && GetFocus() != h) {
        PAINTSTRUCT ps{};
        HDC dc = msg == WM_PAINT ? BeginPaint(h,&ps) : HDC(wp);
        auto r = Bounds(h);
        FillRect(dc,&r,field);
        int saved = SaveDC(dc);
        SetBkMode(dc,TRANSPARENT);
        SetTextColor(dc,colors.muted);
        SelectObject(dc,normal);
        DrawTextW(dc,L"搜索文件名",-1,&r,DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        RestoreDC(dc,saved);
        if (msg == WM_PAINT) EndPaint(h,&ps);
        return 0;
    }
    if (msg == WM_KEYDOWN) {
        if (wp == VK_ESCAPE) { SetWindowTextW(h,L""); SetFocus(panel); return 0; }
        if (wp == VK_F8) { if (!(lp & (1L<<30))) Toggle(); return 0; }
        if (wp == VK_RETURN && !visible.empty()) { Queue(Play,data.rows[visible.front()].id); return 0; }
        if (wp == 'A' && GetKeyState(VK_CONTROL) < 0) { SendMessageW(h,EM_SETSEL,0,-1); return 0; }
    }
    if (msg == WM_CHAR && (wp == VK_RETURN || wp == VK_ESCAPE)) return 0;
    if (msg == WM_SETFOCUS || msg == WM_KILLFOCUS) { Redraw(); InvalidateRect(h,nullptr,TRUE); }
    return DefSubclassProc(h,msg,wp,lp);
}

LRESULT CALLBACK PanelProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
    switch (msg) {
    case WM_GETDLGCODE: return DLGC_WANTARROWS | DLGC_WANTALLKEYS;
    case WM_ERASEBKGND: return 1;
    case WM_PRINTCLIENT: Paint(HDC(wp)); return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        auto dc = BeginPaint(h,&ps);
        RECT r = Bounds(h);
        auto mem = CreateCompatibleDC(dc);
        auto bitmap = CreateCompatibleBitmap(dc,r.right,r.bottom);
        auto old = SelectObject(mem,bitmap);
        Paint(mem,dc);
        BitBlt(dc,0,0,r.right,r.bottom,mem,0,0,SRCCOPY);
        SelectObject(mem,old);
        DeleteObject(bitmap);
        DeleteDC(mem);
        EndPaint(h,&ps);
        return 0;
    }
    case WM_CTLCOLOREDIT:
        SetTextColor(HDC(wp),colors.text);
        SetBkColor(HDC(wp),colors.input);
        return LRESULT(field);
    case WM_SIZE:
        if (edit && LOWORD(lp)) {
            MoveWindow(edit,D(43),D(54),LOWORD(lp)-D(87),D(21),TRUE);
            scroll = std::min(scroll,Limit());
            Redraw();
        }
        return 0;
    case WM_COMMAND:
        if (HWND(lp) == edit && HIWORD(wp) == EN_CHANGE) {
            query.resize(GetWindowTextLengthW(edit)+1);
            query.resize(GetWindowTextW(edit,query.data(),int(query.size())));
            scroll = 0;
            Filter(query.empty());
        }
        return 0;
    case WM_DROPFILES: DropFiles(HDROP(wp)); DragFinish(HDROP(wp)); return 0;
    case WM_SETCURSOR: {
        POINT p;
        GetCursorPos(&p);
        ScreenToClient(h,&p);
        SetCursor(LoadCursorW(nullptr,p.x < D(6) || resizing ? IDC_SIZEWE :
                              Hit(p.x,p.y) <= -2 ? IDC_HAND : IDC_ARROW));
        return TRUE;
    }
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        int hit = Hit(x,y);
        if (x < D(6)) { resizing = true; SetCapture(h); Redraw(); }
        else if (hit == -2) AddFiles();
        else if (hit == -3) { SetWindowTextW(edit,L""); SetFocus(edit); }
        else if (y >= D(48) && y < D(80)) SetFocus(edit);
        else if (x >= Bounds(h).right-D(8) && y >= Top() && Limit()) {
            RECT thumb = Thumb();
            if (y >= thumb.top && y < thumb.bottom) {
                scrolling = true; thumbGrab = y-thumb.top; SetCapture(h);
            } else scroll = std::clamp(scroll+(y < thumb.top ? -Page() : Page()),0,Limit());
            Redraw();
        } else {
            SetFocus(h);
            selected = hit < 0 ? -1 : data.rows[visible[hit]].id;
            if (msg == WM_LBUTTONDBLCLK && selected >= 0) Queue(Play,selected);
            Redraw();
        }
        return 0;
    }
    case WM_LBUTTONUP:
        if (GetCapture() == h) ReleaseCapture();
        return 0;
    case WM_CAPTURECHANGED:
        if (resizing && rememberWidth) Wh_SetIntValue(L"Width",width);
        resizing = scrolling = false;
        Redraw();
        return 0;
    case WM_MOUSEMOVE: {
        if (resizing) {
            width = std::clamp(MulDiv(Bounds(h).right-x,96,dpi),196,720);
            Arrange();
        } else if (scrolling) {
            auto t = Thumb();
            int range = Bounds(h).bottom-D(4)-Top()-(t.bottom-t.top);
            if (range > 0) ScrollTo(MulDiv(y-Top()-thumbGrab,Limit(),range));
        } else {
            int hit = Hit(x,y);
            if (hover != hit) {
                SetHover(hit);
                TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,h,0};
                TrackMouseEvent(&track);
            }
        }
        return 0;
    }
    case WM_MOUSELEAVE: SetHover(-1); return 0;
    case WM_MOUSEWHEEL: {
        wheel += GET_WHEEL_DELTA_WPARAM(wp);
        SetHover(-1);
        ScrollTo(scroll-3*(wheel/WHEEL_DELTA));
        wheel %= WHEEL_DELTA;
        return 0;
    }
    case WM_RBUTTONUP: Menu({x,y}); return 0;
    case WM_KEYDOWN:
        if (wp == VK_F8) { if (!(lp & (1L<<30))) Toggle(); return 0; }
        if (wp == VK_DELETE && selected >= 0 && !(lp & (1L<<30))) Queue(Remove,selected);
        if (wp == VK_RETURN && selected >= 0) Queue(Play,selected);
        if (wp == VK_ESCAPE) { SetWindowTextW(edit,L""); SetFocus(frame); }
        if ((wp == VK_UP || wp == VK_DOWN) && !visible.empty()) {
            int i = 0;
            while (i < int(visible.size()) && data.rows[visible[i]].id != selected) ++i;
            i = i == int(visible.size()) ? scroll : std::clamp(i+(wp == VK_DOWN ? 1 : -1),0,int(visible.size())-1);
            selected = data.rows[visible[i]].id;
            Reveal(i);
            Redraw();
        }
        return 0;
    case WM_DESTROY:
        if (registered) RevokeDragDrop(h);
        if (ole) OleUninitialize();
        registered = ole = false;
        edit = nullptr;
        break;
    }
    return DefWindowProcW(h,msg,wp,lp);
}


// libmpv requests the entire client on every parent WM_WINDOWPOSCHANGED,
// even for a pure move. Let VideoProc clamp that async request before commit.
decltype(&SetWindowPos) originalSetWindowPos;
BOOL WINAPI SetWindowPosHook(HWND h, HWND after, int x, int y, int cx, int cy, UINT flags) {
    constexpr UINT asyncResize = SWP_ASYNCWINDOWPOS | SWP_NOSENDCHANGING;
    if ((flags & (asyncResize | SWP_NOSIZE)) == asyncResize && inset && h == video && !stopping)
        flags &= ~SWP_NOSENDCHANGING;
    return originalSetWindowPos(h,after,x,y,cx,cy,flags);
}

// Video and frame belong to different threads. Never synchronously resize
// the video from the UI thread. mpv can also resize its own child later.
LRESULT CALLBACK VideoProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, DWORD_PTR) {
    if (msg == layoutMsg || msg == detachMsg) {
        auto r = Bounds(frame);
        int side = msg == detachMsg ? 0 : inset.load();
        if (r.right > side && r.bottom > 0)
            SetWindowPos(h,nullptr,0,0,r.right-side,r.bottom,
                         SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOSENDCHANGING);
        return 0;
    }
    if (msg == WM_WINDOWPOSCHANGED && inset && !stopping) {
        // Some mpv.net transitions use SWP_NOSENDCHANGING, bypassing the clamp.
        auto pos = reinterpret_cast<WINDOWPOS*>(lp);
        auto r = Bounds(frame);
        int available = r.right - inset;
        if (!(pos->flags & SWP_NOSIZE) && available > 0 &&
            (pos->cx != available || pos->cy != r.bottom))
            PostMessageW(h,layoutMsg,0,0);
    }
    if (msg == WM_WINDOWPOSCHANGING && inset) {
        auto pos = reinterpret_cast<WINDOWPOS*>(lp);
        int available = Bounds(frame).right - inset;
        if (!(pos->flags & SWP_NOSIZE) && available > 0 && pos->cx > available)
            pos->cx = available;
    }
    return DefSubclassProc(h,msg,wp,lp);
}

bool CreatePanel() {
    Settings(true);
    panel = CreateWindowExW(WS_EX_ACCEPTFILES,panelClass,L"播放列表",WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                            0,0,1,1,frame,nullptr,module,nullptr);
    if (!panel) return false;
    edit = CreateWindowExW(0,L"EDIT",L"",WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                           0,0,1,1,panel,nullptr,module,nullptr);
    if (!edit) { DestroyWindow(panel); panel = nullptr; return false; }
    SetWindowSubclass(edit,EditProc,1,0);
    SendMessageW(edit,EM_SETLIMITTEXT,512,0);
    ole = SUCCEEDED(OleInitialize(nullptr));
    registered = ole && SUCCEEDED(RegisterDragDrop(panel,&dropTarget));
    Fonts();
    Theme();
    return true;
}

LRESULT CALLBACK FrameProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, DWORD_PTR) {
    if (msg == attachMsg) return !stopping && !panel && CreatePanel();
    if (msg == detachMsg || msg == WM_DESTROY) {
        if (msg == detachMsg && panel) {
            expanded = false;
            FitFrame();
        }
        inset = 0;
        if (panel) {
            if (GetFocus() == edit || GetFocus() == panel) SetFocus(h);
            DestroyWindow(panel);
        }
        panel = nullptr;
        if (msg == detachMsg) return 0;
    }
    if (!panel || stopping) return DefSubclassProc(h,msg,wp,lp);
    if (msg == syncMsg) {
        int64_t previous = data.current;
        {
            std::lock_guard lock(guard);
            if (!posted) return 0;
            data = std::move(pending);
            posted = false;
        }
        synced = true;
        Arrange();
        Filter(previous != data.current);
        if (debug) Wh_Log(L"playlist=%zu current=%lld",data.rows.size(),data.current);
        return 0;
    }
    if (msg == toggleMsg) { Toggle(); return 0; }
    if (msg == settingsMsg) { Settings(false); Arrange(); return 0; }
    if (msg == layoutMsg) { fitPosted = false; Arrange(); return 0; }
    if (msg == WM_ENTERSIZEMOVE) sizingFrame = true;
    if (msg == WM_SIZING && inset && !data.fullscreen) {
        // Let the host enforce its own keepaspect-window setting on the video area.
        auto rect = reinterpret_cast<RECT*>(lp);
        int side = inset;
        if (rect->right - rect->left > side + D(220)) {
            rect->right -= side;
            auto result = DefSubclassProc(h,msg,wp,lp);
            rect->right += side;
            return result;
        }
    }
    if (msg == WM_SETTINGCHANGE || msg == WM_THEMECHANGED) Theme();
    if (msg == WM_MOUSEWHEEL && IsWindowVisible(panel)) {
        POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        RECT r;
        GetWindowRect(panel,&r);
        if (PtInRect(&r,p)) return SendMessageW(panel,msg,wp,lp);
    }
    LRESULT ret = DefSubclassProc(h,msg,wp,lp);
    if (msg == WM_EXITSIZEMOVE) {
        sizingFrame = false;
        auto r = Bounds(h);
        if (inset && !IsZoomed(h) && !IsIconic(h) && !data.fullscreen &&
            (r.right != fitted.cx || r.bottom != fitted.cy)) {
            fitted = {r.right,r.bottom};
            plain = {r.right-inset,r.bottom};
        }
    }
    if (panel && (msg == WM_DPICHANGED || msg == WM_EXITSIZEMOVE || (msg == WM_SIZE && wp != SIZE_MINIMIZED))) {
        if (dpi != int(GetDpiForWindow(h))) Fonts();
        if (!fitPosted && !fitting) fitPosted = PostMessageW(h,layoutMsg,0,0);
    }
    return ret;
}

BOOL CALLBACK FindFrame(HWND h, LPARAM) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h,&pid);
    if (pid != GetCurrentProcessId()) return TRUE;
    auto child = FindWindowExW(h,nullptr,L"mpv",nullptr);
    if (!child) return TRUE;
    frame = h;
    video = child;
    return FALSE;
}

// mpv_create_weak_client itself calls mpv_wait_event. Elect one creator
// before entering libmpv, with no lock held across the reentrant call.
void Claim(mp::Handle source) {
    if (stopping || claimed.exchange(true)) return;
    auto weak = mp::weak(source,section);
    if (!weak) { claimed = false; return; }
    {
        std::lock_guard lock(guard);
        if (!stopping) {
            mp::client = weak;
            SetEvent(ready);
            return;
        }
    }
    mp::destroy(weak);
}

mp::Event* WaitHook(mp::Handle h, double seconds) {
    if (!claimed && seconds != 0) Claim(h);
    return mp::waitEvent(h,seconds);
}
int InitHook(mp::Handle h) {
    int result = mp::initialize(h);
    if (result >= 0) Claim(h);
    return result;
}
int GetHook(mp::Handle h, const char* key, int format, void* dest) {
    int result = mp::get(h,key,format,dest);
    if (result >= 0 && !claimed) Claim(h);
    return result;
}

bool Install(HMODULE lib) {
    using namespace mp;
#define API(fn, symbol) fn = reinterpret_cast<decltype(fn)>(GetProcAddress(lib, "mpv_" #symbol)); if (!fn) return false
    API(weak,create_weak_client);
    API(observe,observe_property);
    API(get,get_property);
    API(release,free);
    API(freeNode,free_node_contents);
    API(command,command);
    API(wake,wakeup);
    API(destroy,destroy);
    API(name,client_name);
    API(waitEvent,wait_event);
    API(initialize,initialize);
#undef API
    return SetFunctionHook(initialize,InitHook,&initialize) &&
           SetFunctionHook(waitEvent,WaitHook,&waitEvent) &&
           SetFunctionHook(get,GetHook,&get) &&
           SetFunctionHook(SetWindowPos,SetWindowPosHook,&originalSetWindowPos) &&
           Wh_ApplyHookOperations();
}

bool frameHook, videoHook;
void Observe() {
    using namespace mp;
    if (observe(client,1,"playlist",None) < 0 ||
        observe(client,2,"playlist-playing-pos",None) < 0 ||
        observe(client,3,"fullscreen",None) < 0 ||
        observe(client,4,"duration",None) < 0 ||
        observe(client,5,"video-out-params",None) < 0) return;
    string binding = string("F8 script-message-to ") + name(client) + " toggle";
    Command("define-section",section,binding.c_str(),"force");
    Command("enable-section",section);
    Publish(); // do not depend on delivery of an initial change notification
    bool shutdown = false;
    while (!stopping && !shutdown) {
        bool changed = false;
        auto event = waitEvent(client,-1);
        while (event->id && !stopping) {
            if (event->id == 1) { shutdown = true; break; }
            if (event->id == 22 || event->id == 24) changed = true;
            if (event->id == 16 && event->data) {
                auto msg = static_cast<Message*>(event->data);
                if (msg->num && !strcmp(msg->args[0],"toggle")) PostMessageW(frame,toggleMsg,0,0);
            }
            event = waitEvent(client,0);
        }
        if (shutdown || stopping) break;
        vector<Request> batch;
        {
            std::lock_guard lock(guard);
            requests.swap(batch);
        }
        for (auto& r : batch) {
            if (stopping) break;
            Execute(r);
        }
        if (changed || !batch.empty()) Publish();
    }
    if (!shutdown) {
        Command("disable-section",section);
        Command("define-section",section,"");
    }
}

DWORD WINAPI Worker(void*) {
    HMODULE lib;
    while (!(lib = GetModuleHandleW(L"libmpv-2.dll")))
        if (WaitForSingleObject(cancel,10) == WAIT_OBJECT_0) return 0;
    if (!Install(lib)) return 0;
    HANDLE events[] = {cancel,ready};
    // On hot enable all player clients may already be asleep in wait_event.
    // A one-off video size change makes mpv send its normal resize event.
    while (!stopping && !frame) {
        EnumWindows(FindFrame,0);
        if (!frame && WaitForSingleObject(cancel,50) == WAIT_OBJECT_0) break;
        if (!frame && WaitForSingleObject(ready,0) == WAIT_OBJECT_0) {
            // A player can be closed before it creates its video window.
            if (mp::waitEvent(mp::client,0)->id == 1) break;
        }
    }
    if (!stopping && frame) {
        if (WaitForMultipleObjects(2,events,FALSE,150) == WAIT_TIMEOUT && IsWindow(video)) {
            auto r = Bounds(video);
            if (r.right > 1 && r.bottom > 0) {
                constexpr UINT flags = SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOZORDER;
                SetWindowPos(video,nullptr,0,0,r.right-1,r.bottom,flags);
                WaitForMultipleObjects(2,events,FALSE,250);
                auto now = Bounds(video);
                if (now.right == r.right-1 && now.bottom == r.bottom)
                    SetWindowPos(video,nullptr,0,0,r.right,r.bottom,flags);
            }
        }
        WaitForMultipleObjects(2,events,FALSE,INFINITE);
    }
    if (!stopping && frame) {
        ReadMediaExtensions();
        settingsTarget = frame;
        videoHook = SetWindowSubclassFromAnyThread(video,VideoProc,0);
        frameHook = SetWindowSubclassFromAnyThread(frame,FrameProc,0);
        if (videoHook && frameHook && SendMessageW(frame,attachMsg,0,0)) Observe();
    }
    settingsTarget = nullptr;
    mp::Handle old;
    {
        std::lock_guard lock(guard);
        old = std::exchange(mp::client,nullptr);
    }
    if (old) mp::destroy(old);
    return 0;
}
} // namespace

BOOL Wh_ModInit() {
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&PanelProc),&module)) return FALSE;
    syncMsg = RegisterWindowMessageW(L"Ancho.Mpvnet.Sync");
    layoutMsg = RegisterWindowMessageW(L"Ancho.Mpvnet.Layout");
    attachMsg = RegisterWindowMessageW(L"Ancho.Mpvnet.Attach");
    detachMsg = RegisterWindowMessageW(L"Ancho.Mpvnet.Detach");
    toggleMsg = RegisterWindowMessageW(L"Ancho.Mpvnet.Toggle");
    settingsMsg = RegisterWindowMessageW(L"Ancho.Mpvnet.Settings");
    WNDCLASSW wc{};
    wc.hInstance = module;
    wc.style = CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW;
    wc.lpszClassName = panelClass;
    wc.lpfnWndProc = PanelProc;
    wc.hCursor = LoadCursorW(nullptr,IDC_ARROW);
    if (!RegisterClassW(&wc)) return FALSE;
    cancel = CreateEventW(nullptr,TRUE,FALSE,nullptr);
    ready = CreateEventW(nullptr,TRUE,FALSE,nullptr);
    if (cancel && ready) return TRUE;
    if (cancel) CloseHandle(cancel);
    if (ready) CloseHandle(ready);
    UnregisterClassW(panelClass,module);
    return FALSE;
}

void Wh_ModAfterInit() { worker = CreateThread(nullptr,0,Worker,nullptr,0,nullptr); }
void Wh_ModSettingsChanged() { if (auto h = settingsTarget.load()) PostMessageW(h,settingsMsg,0,0); }

void Wh_ModBeforeUninit() {
    {
        std::lock_guard lock(guard);
        stopping = true;
        SetEvent(cancel);
        if (mp::client) mp::wake(mp::client);
    }
    if (worker) {
        WaitForSingleObject(worker,INFINITE);
        CloseHandle(worker);
    }
    if (frameHook && IsWindow(frame)) {
        SendMessageW(frame,detachMsg,0,0);
        RemoveWindowSubclassFromAnyThread(frame,FrameProc);
    }
    if (videoHook && IsWindow(video)) {
        SendMessageW(video,detachMsg,0,0);
        RemoveWindowSubclassFromAnyThread(video,VideoProc);
    }
}

void Wh_ModUninit() {
    CloseHandle(cancel);
    CloseHandle(ready);
    if (normal) DeleteObject(normal);
    if (bold) DeleteObject(bold);
    if (small) DeleteObject(small);
    if (field) DeleteObject(field);
    UnregisterClassW(panelClass,module);
}
