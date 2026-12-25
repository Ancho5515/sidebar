// ==WindhawkMod==
// @id              notepad4-embedded-sidebar
// @name            Notepad4 内嵌侧栏
// @description     在 Notepad4 主窗口内切换文档并预览 Markdown
// @version         0.3.23
// @author          Ancho
// @include         %USERPROFILE%\Downloads\Compressed\Notepad4_HD_zh-Hans_AVX2_v26.10r6392\Notepad4.exe
// @architecture    amd64
// @compilerOptions -lcomctl32 -lgdi32 -luxtheme -ladvapi32 -ldwmapi -ld2d1 -ldwrite -licu -lgdiplus -lole32 -luuid -lshell32 -loleaut32 -lshlwapi
// ==/WindhawkMod==

// ==WindhawkModReadme==
/*
# Notepad4 内嵌侧栏

在原版 Notepad4 主窗口内添加文档标签和 Markdown 预览。每份文档由自己的 Notepad4 窗口管理，切换标签时只显示当前文档的窗口。

## 使用

- 点击标签切换文档。新打开的文件和新建的空白文档都追加到左栏末尾。
- 打开「查找」或「替换」时，双击其他文件仍会合并到侧栏。对话框随原文档隐藏，切回时恢复并保留输入内容。
- 双击文件标签，在资源管理器中打开文件所在目录并定位该文件。未保存的空白文档没有所在目录。
- 点击左栏最后一个标签下方的「＋」，或双击标签下方的空白处，新建空白文档。标签排满时，「＋」固定在左栏底部。
- 鼠标悬浮在标签上时，点击右侧「×」可关闭对应文档。关闭当前文档后，剩余窗口沿用当前的位置和大小。
- 点击主窗口右上角的「×」可依次关闭当前标签组。遇到未保存的修改时，选择「取消」会停止本次批量关闭。
- 拖动左栏右缘调整宽度，点击箭头收起或展开。左栏顶部的「完整路径」会让长路径自动换行。
- 打开 `.md` 文件后，点击菜单栏最右侧的「Markdown 预览」。右栏会随未保存的正文更新，支持表格、代码块、Mermaid 流程图和基础时序图。拖动正文与预览之间的分隔线可调整预览宽度。
- 表格单元格中可以混排中文、行内代码和 ⚠️、1️⃣ 等符号。
- 在右侧 Markdown 预览中选中文字后，按 Ctrl+C 或 Ctrl+Insert 复制渲染后的内容；Ctrl+A 全选预览文字，也可使用右键菜单。预览仍为只读。
- 按住 Ctrl 点击预览中的链接：文档内标题锚点滚动定位，文件或目录路径通过资源管理器定位（相对路径以当前 Markdown 文件目录为准），HTTP/HTTPS 网页及 mailto 邮件链接使用系统默认应用打开。普通点击仍可选择文字。
- 在 Windhawk 停用 Mod 后，编辑区恢复原版布局，隐藏的文档窗口恢复显示。

## 兼容性

已在 Windows 11 x64、Notepad4 26.10.6392 x64 和 Windhawk 1.7.3 上验收。Notepad4 的安装路径不同时，把源码顶部的 `@include` 改为实际 `Notepad4.exe` 的完整路径，然后重新编译。

Markdown 预览适用于 256 KiB 以内的文档。窗口太窄时，预览会暂时收起。
*/
// ==/WindhawkModReadme==

#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <windowsx.h>
#include <windhawk_utils.h>

#line 1 "ui/markdown_preview.h"


#line 1 "preview/markdown.h"


#line 1 "ui/theme.h"


#include <cstdint>

namespace sidebar {

enum class Appearance { Light, Dark };

struct Color {
    std::uint8_t red, green, blue;

    constexpr std::uint32_t value() const {
        return red | (static_cast<std::uint32_t>(green) << 8) | (static_cast<std::uint32_t>(blue) << 16);
    }
};

struct Palette {
    Color surface, canvas, text, link, secondary, code, selection, disabled, border;
};

constexpr Palette palette(Appearance appearance) {
    if (appearance == Appearance::Dark) {
        return {{32, 36, 44}, {24, 27, 33}, {235, 239, 248}, {133, 201, 255}, {183, 196, 216},
                {52, 60, 74}, {45, 67, 99}, {156, 169, 188}, {109, 123, 145}};
    }
    return {{244, 246, 249}, {255, 255, 255}, {28, 35, 46}, {0, 91, 163}, {77, 89, 107},
            {233, 239, 248}, {218, 231, 248}, {82, 90, 103}, {112, 124, 141}};
}

constexpr Appearance editorAppearance(std::uint32_t background) {
    const auto luma = (background & 255) * 299 + ((background >> 8) & 255) * 587 + ((background >> 16) & 255) * 114;
    return luma < 128000 ? Appearance::Dark : Appearance::Light;
}

} // namespace sidebar
#line 4 "preview/markdown.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace sidebar {

inline constexpr std::size_t markdownByteLimit = 256 * 1024;

// Return a stable document label, excluding the edit/read-only indicators.
std::wstring_view markdownDocument(std::wstring_view caption);

inline constexpr std::wstring_view markdownLinkPrefix = L"https://preview.invalid/notepad4/";
struct RenderedMarkdown {
    std::string rtf;
    std::vector<std::wstring> links;
    std::vector<std::wstring> headings;
};
RenderedMarkdown renderMarkdown(std::wstring_view text, int widthDip, Appearance appearance);

} // namespace sidebar
#line 4 "ui/markdown_preview.h"

#include <windows.h>

#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <thread>

namespace sidebar {

class MarkdownPreview {
public:
    ~MarkdownPreview();
    bool create(HWND host, int id, UINT readyMessage, WPARAM readyCommand);
    void close();
    bool place(const RECT& bounds, UINT dpi);
    HWND window() const { return window_; }
    HWND focusedContent() const { return displayed_ && content_ && GetFocus() == content_ ? content_ : nullptr; }
    bool displayed() const { return displayed_; }
    void setAppearance(Appearance appearance);
    void invalidate();
    void resetDocument();
    void update(HWND editor);
    void showResult();

private:
    struct Request {
        std::uint64_t revision;
        std::wstring text;
        int widthDip;
        Appearance appearance;
    };
    struct Result {
        std::uint64_t revision;
        RenderedMarkdown rendered;
    };

    static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data);
    void run(std::stop_token stop);
    void resizeContent();
    void applyTextColors();
    void showStatus(const wchar_t* status);
    bool openLink(LONG first, LONG last);
    bool jumpToHeading(std::wstring_view anchor);
    bool revealPath(std::wstring_view target);

    std::vector<std::wstring> displayedHeadings_;
    std::vector<std::wstring> displayedLinks_;
    HWND host_{}, window_{}, content_{};
    HMODULE richEdit_{};
    UINT readyMessage_{}, dpi_ = 96;
    WPARAM readyCommand_{};
    RECT bounds_{};
    bool displayed_ = false;
    Appearance appearance_ = Appearance::Light;
    std::uint64_t revision_{};
    std::mutex lock_;
    std::condition_variable_any available_;
    std::optional<Request> pending_;
    std::optional<Result> ready_;
    std::jthread worker_;
};

} // namespace sidebar
#line 41 "notepad4-embedded-sidebar.wh.cpp"
#line 1 "ui/tab_list.h"


#line 1 "ui/tab_labels.h"


#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace sidebar {

struct Tab {
    std::uint64_t key{};
    std::wstring title, label;
    bool operator==(const Tab&) const = default;
};

struct TextSpan {
    std::size_t start, length;
    bool operator==(const TextSpan&) const = default;
};

struct TabLabel {
    std::wstring name, directory;
    std::vector<TextSpan> differences;
    bool operator==(const TabLabel&) const = default;
};

std::vector<TabLabel> tabLabels(std::span<const Tab> tabs);

} // namespace sidebar
#line 4 "ui/tab_list.h"
#line 5 "ui/tab_list.h"

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

namespace sidebar {

inline constexpr UINT tabActivateMessage = WM_APP + 9;
inline constexpr UINT tabCloseMessage = WM_APP + 10;
inline constexpr UINT tabNewMessage = WM_APP + 11;
inline constexpr UINT tabOpenFolderMessage = WM_APP + 12;
inline constexpr wchar_t tabClickProperty[] = L"Windhawk.Notepad4EmbeddedSidebar.TabClick";

class TabList {
public:
    TabList() = default;
    ~TabList();
    TabList(const TabList&) = delete;
    TabList& operator=(const TabList&) = delete;

    HWND create(HWND parent, UINT id);
    HWND window() const { return window_; }
    void setFont(const LOGFONTW& font, UINT dpi);
    void setAppearance(Appearance appearance);
    void setFullPaths(bool fullPaths);
    void update(std::vector<Tab> tabs, std::uint64_t active);

private:
    struct Row {
        HWND button{};
        TabLabel label;
        Microsoft::WRL::ComPtr<IDWriteTextLayout> name, directory;
        int top{}, height{}, nameHeight{};
    };
    struct ScrollAnchor {
        std::uint64_t key{};
        int offset{};
    };

    static LRESULT CALLBACK windowProcedure(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    static LRESULT CALLBACK buttonProcedure(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    LRESULT message(UINT message, WPARAM w, LPARAM l);
    int index(HWND button) const;
    void activate(int index, LPARAM click = 0) const;
    bool continueTabClick(LPARAM click) const;
    ScrollAnchor scrollAnchor() const;
    void layout(ScrollAnchor anchor, bool reuseRows = false);
    int newButtonHeight() const { return lineStep_ + 2 * padY_; }
    int viewHeight() const;
    void scrollTo(int position, bool relayout = false);
    void reveal(const Row& row);
    void updateCloseButton();
    void hideCloseButton();
    void drawActionButton(const DRAWITEMSTRUCT& item) const;
    void draw(const DRAWITEMSTRUCT& item);
    bool prepareTarget();

    HWND window_{}, tooltip_{}, closeButton_{}, newButton_{};
    std::vector<Tab> tabs_;
    std::vector<Row> rows_;
    std::uint64_t active_{}, closeKey_{};
    LPARAM mouseDown_{}, mouseClick_{};
    Appearance appearance_ = Appearance::Light;
    bool fullPaths_{};
    int scroll_{}, totalHeight_{}, width_{}, wheelRemainder_{};
    int padX_{}, padY_{}, gap_{}, lineStep_{};
    Microsoft::WRL::ComPtr<IDWriteFactory> writer_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> format_;
    Microsoft::WRL::ComPtr<ID2D1Factory> painter_;
    Microsoft::WRL::ComPtr<ID2D1DCRenderTarget> target_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> text_, directory_, difference_;
};

} // namespace sidebar
#line 42 "notepad4-embedded-sidebar.wh.cpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr wchar_t kStateProperty[] = L"Windhawk.Notepad4EmbeddedSidebar.State";
constexpr wchar_t kVisibilityProperty[] = L"Windhawk.Notepad4EmbeddedSidebar.Visibility";
constexpr wchar_t kPaneSettingsProperty[] = L"Windhawk.Notepad4EmbeddedSidebar.PaneSettings";
constexpr wchar_t kCloseGroupProperty[] = L"Windhawk.Notepad4EmbeddedSidebar.CloseGroup";
constexpr UINT_PTR kChildSubclass = 1;
constexpr UINT_PTR kGroupTimer = 0x7E1051;
constexpr UINT_PTR kPreviewTimer = 0x7E1052;
constexpr int kPanelId = 0x7E10;
constexpr int kPreviewId = 0x7E11;
constexpr UINT kPreviewCommand = 0x7E12;
constexpr int kToggleId = 1;
constexpr int kTabsId = 2;
constexpr int kGripId = 3;
constexpr int kPathId = 4;
constexpr int kStatusId = 0xFB00;
constexpr int kFileNameId = 0xFB05; // Notepad4 的隐藏文件名控件。
constexpr UINT kFileNewWindowCommand = 40011; // Notepad4 的 IDM_FILE_NEWWINDOW。
constexpr UINT kFileExitCommand = 40021; // Notepad4 的 IDM_FILE_EXIT，走原版保存提示。
constexpr UINT kEditCopyCommand = 40303; // IDM_EDIT_COPY
constexpr UINT kEditSelectAllCommand = 40310; // IDM_EDIT_SELECTALL
constexpr UINT kToolbarCopyCommand = 40607; // IDT_EDIT_COPY
constexpr UINT kFileOpenContainingFolderCommand = 40023; // Notepad4 的 IDM_FILE_OPEN_CONTAINING_FOLDER。
constexpr int kStatusPartCount = 13;
constexpr int kStatusSpacerPart = 6;
constexpr int kRailWidth = 34;
constexpr int kPanelWidth = 224;
constexpr int kGripWidth = 6;
constexpr int kHeaderHeight = 34;
constexpr int kMinimumPanelWidth = 136;
constexpr int kMaximumPanelWidth = 560;
constexpr int kMinimumEditorWidth = 156;
constexpr int kMinimumPreviewWidth = 224;
constexpr int kMaximumPreviewWidth = 640;
constexpr UINT_PTR kFullPathsSetting = 1u << 16;
constexpr UINT_PTR kPreviewSetting = 1u << 17;
constexpr int kPreviewWidthShift = 18;
constexpr UINT kStyleGetBack = 2482;
constexpr UINT kEditorGetModify = 2159; // SCI_GETMODIFY
constexpr WPARAM kDefaultStyle = 0; // Notepad4 的 Scintilla 使用 0，32 是行号样式。
constexpr UINT kDocumentModified = 2008; // SCN_MODIFIED

enum ControlMessage : WPARAM {
    Attach, Detach, RefreshColors, RefreshLayout, RefreshGroup, SwitchIn, RevealNext, RefreshDocument, PreviewReady,
    PrepareReveal, CloseTab, SwitchBeforeClose, CloseGroupNext
};
enum class Visibility : UINT_PTR { Starting, Current, Parked, OpeningDialog };

struct Document {
    HWND window;
    DWORD pid;
    std::wstring title;
    std::uint64_t processCreated;
    int instance = 1;
    bool operator==(const Document&) const = default;
};

struct Colors {
    COLORREF surface, header, text, secondary, border, selected, selectedText;
    bool dark;
    bool operator==(const Colors&) const = default;
};

struct WindowPlacement {
    WINDOWPLACEMENT value{sizeof(WINDOWPLACEMENT)};
    HMONITOR monitor{};
};

struct RevealPlacement {
    HWND source;
    WindowPlacement placement;
};

struct Sidebar {
    HWND host, editor;
    HWND panel{}, toggle{}, pathToggle{}, grip{}, status{};
    HFONT font{}, strongFont{};
    std::vector<Document> documents;
    sidebar::TabList tabs;
    sidebar::MarkdownPreview preview;
    std::wstring markdown;
    HMENU previewMenu{};
    Colors colors{};
    std::optional<RevealPlacement> revealPlacement;
    HWND* nextGroupClose{};
    HWND parkedSearch{};
    UINT dpi{};
    DWORD activateAfterClose{};
    LPARAM layoutPass{};
    int widthDip = kPanelWidth;
    int previewWidthDip{};
    int gripOffset{};
    bool expanded = true;
    bool wide = false;
    bool fullPaths = false;
    bool previewRequested = false;
    bool switching = false;
    bool parkedMinimized = false;
    bool openingCloaked = false;

    ~Sidebar() {
        if (font) DeleteObject(font);
        if (strongFont) DeleteObject(strongFont);
    }
};

UINT g_controlMessage;
UINT g_taskbarCreated;
std::atomic<bool> g_accepting;
decltype(&CreateWindowExW) g_createWindowEx;
decltype(&DestroyWindow) g_destroyWindow;
decltype(&TranslateAcceleratorW) g_translateAccelerator;
std::wstring g_imagePath;
DWORD g_integrity;

int Pixels(int dip, UINT dpi) {
    return MulDiv(dip, dpi, USER_DEFAULT_SCREEN_DPI);
}

void SavePaneSettings(const Sidebar& side) {
    const auto value = static_cast<UINT_PTR>(side.widthDip) | (side.fullPaths ? kFullPathsSetting : 0) |
                       (side.previewRequested ? kPreviewSetting : 0) |
                       (static_cast<UINT_PTR>(side.previewWidthDip) << kPreviewWidthShift);
    SetPropW(side.host, kPaneSettingsProperty, reinterpret_cast<HANDLE>(value));
}

bool IsDarkEditor(COLORREF background) {
    // 与旧 Sidebar 使用相同的亮度判定，颜色取自当前 Scintilla 样式。
    return GetRValue(background) * 299 + GetGValue(background) * 587 + GetBValue(background) * 114 < 128000;
}

Colors GetColors(HWND editor) {
    HIGHCONTRASTW contrast{sizeof(contrast)};
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
        (contrast.dwFlags & HCF_HIGHCONTRASTON)) {
        return {GetSysColor(COLOR_WINDOW), GetSysColor(COLOR_WINDOW), GetSysColor(COLOR_WINDOWTEXT),
                GetSysColor(COLOR_WINDOWTEXT), GetSysColor(COLOR_WINDOWTEXT), GetSysColor(COLOR_HIGHLIGHT),
                GetSysColor(COLOR_HIGHLIGHTTEXT), false};
    }
    const auto background = static_cast<COLORREF>(SendMessageW(editor, kStyleGetBack, kDefaultStyle, 0));
    if (IsDarkEditor(background)) {
        return {RGB(35, 35, 35), RGB(42, 42, 42), RGB(235, 239, 248), RGB(183, 196, 216),
                RGB(72, 72, 72), RGB(45, 67, 99), RGB(235, 239, 248), true};
    }
    return {RGB(248, 248, 248), RGB(243, 243, 243), RGB(28, 35, 46), RGB(77, 89, 107),
            RGB(215, 215, 215), RGB(218, 231, 248), RGB(28, 35, 46), false};
}

sidebar::Appearance Appearance(const Sidebar& side) {
    return side.colors.dark ? sidebar::Appearance::Dark : sidebar::Appearance::Light;
}

void SchedulePreview(Sidebar& side) {
    if (!side.preview.displayed() || !IsWindowVisible(side.host) || IsIconic(side.host)) return;
    side.preview.invalidate();
    SetTimer(side.host, kPreviewTimer, 120, nullptr);
}

void RefreshPalette(Sidebar& side) {
    const auto colors = GetColors(side.editor);
    if (side.colors == colors) return;
    side.colors = colors;
    side.tabs.setAppearance(Appearance(side));
    side.preview.setAppearance(Appearance(side));
    SchedulePreview(side);
    RedrawWindow(side.panel, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

void UpdateDpi(Sidebar& side, UINT dpi) {
    if (!dpi || side.dpi == dpi) return;
    side.dpi = dpi;
    NONCLIENTMETRICSW metrics{sizeof(metrics)};
    if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi)) return;
    side.tabs.setFont(metrics.lfMessageFont, dpi);
    if (auto font = CreateFontIndirectW(&metrics.lfMessageFont)) {
        SendMessageW(side.toggle, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        SendMessageW(side.pathToggle, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        if (side.font) DeleteObject(side.font);
        side.font = font;
    }
    metrics.lfMessageFont.lfWeight = FW_SEMIBOLD;
    if (auto font = CreateFontIndirectW(&metrics.lfMessageFont)) {
        if (side.strongFont) DeleteObject(side.strongFont);
        side.strongFont = font;
    }
}

int SidebarWidth(const Sidebar& side, int width) {
    const int available = width - Pixels(kMinimumEditorWidth, side.dpi);
    const int rail = Pixels(kRailWidth, side.dpi);
    if (available < rail) return 0;
    if (side.expanded && available >= Pixels(kMinimumPanelWidth, side.dpi)) {
        return std::min(available, Pixels(side.widthDip, side.dpi));
    }
    return rail;
}

int PreviewWidth(const Sidebar& side, int width, int left) {
    if (!side.previewRequested || side.markdown.empty() || !side.preview.window()) return 0;
    const int remaining = width - left;
    const int minimum = Pixels(kMinimumPreviewWidth, side.dpi);
    const int available = remaining - Pixels(kMinimumEditorWidth, side.dpi);
    if (available < minimum) return 0;
    if (side.previewWidthDip) return std::clamp(Pixels(side.previewWidthDip, side.dpi), minimum, available);
    return std::clamp(remaining * 43 / 100, minimum, std::min(available, Pixels(kMaximumPreviewWidth, side.dpi)));
}

RECT ChildBounds(HWND child, HWND parent) {
    RECT rect{};
    GetWindowRect(child, &rect);
    MapWindowPoints(nullptr, parent, reinterpret_cast<POINT*>(&rect), 2);
    return rect;
}

void PositionPanel(Sidebar& side) {
    const RECT editor = ChildBounds(side.editor, side.host);
    RECT client{};
    GetClientRect(side.host, &client);
    const long previewRight = side.previewRequested && !side.markdown.empty() ? client.right : editor.right;
    if (side.preview.place({editor.right, editor.top, previewRight, editor.bottom}, side.dpi)) SchedulePreview(side);
    if (side.status && (GetWindowLongPtrW(side.status, GWL_STYLE) & WS_VISIBLE)) {
        const auto status = ChildBounds(side.status, side.host);
        if (status.left != editor.left || status.right != client.right) {
            SetWindowPos(side.status, nullptr, editor.left, status.top, client.right - editor.left,
                         status.bottom - status.top, SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
    const bool visible = editor.left > 0 && editor.bottom > editor.top;
    const bool currentlyVisible = (GetWindowLongPtrW(side.panel, GWL_STYLE) & WS_VISIBLE) != 0;
    if (!visible) {
        if (currentlyVisible) ShowWindow(side.panel, SW_HIDE);
        return;
    }
    const RECT target{0, editor.top, editor.left, client.bottom};
    const RECT current = ChildBounds(side.panel, side.host);
    if (currentlyVisible && EqualRect(&target, &current)) return;
    SetWindowPos(side.panel, nullptr, target.left, target.top, target.right, target.bottom - target.top,
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void ResizeChildren(Sidebar& side) {
    RECT client{};
    GetClientRect(side.panel, &client);
    const bool wide = client.right > Pixels(kRailWidth, side.dpi);
    if (side.wide != wide) {
        side.wide = wide;
        SetWindowTextW(side.toggle, wide ? L"收起文档侧栏" : L"展开文档侧栏");
        if (wide) PostMessageW(side.host, g_controlMessage, RefreshGroup, 0);
    }
    const int grip = std::min<int>(client.right, Pixels(kGripWidth, side.dpi));
    const int width = std::max(0L, client.right - (wide ? grip : 1));
    const int header = std::min<int>(client.bottom, Pixels(kHeaderHeight, side.dpi));
    const int pathWidth = wide ? std::min(width, Pixels(64, side.dpi)) : 0;
    SetWindowPos(side.toggle, nullptr, 0, 0, width - pathWidth, header, SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(side.pathToggle, nullptr, width - pathWidth, 0, pathWidth, header,
                 SWP_NOZORDER | SWP_NOACTIVATE | (wide ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    SetWindowPos(side.tabs.window(), nullptr, 0, header, width, client.bottom - header,
                 SWP_NOZORDER | SWP_NOACTIVATE | (wide && client.bottom > header ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    SetWindowPos(side.grip, nullptr, width, 0, grip, client.bottom,
                 SWP_NOZORDER | SWP_NOACTIVATE | (wide ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    // 右边框随宽度移动，不能只绘制系统标记的新露出区域。
    // 面板使用 WS_CLIPCHILDREN，只重绘自绘背景及边框，不使子控件失效。
    InvalidateRect(side.panel, nullptr, FALSE);
    if (wide && side.grip) InvalidateRect(side.grip, nullptr, FALSE);
}

void RequestNativeLayout(HWND host) {
    if (IsIconic(host)) return;
    RECT client{};
    if (GetClientRect(host, &client)) {
        SendMessageW(host, WM_SIZE, IsZoomed(host) ? SIZE_MAXIMIZED : SIZE_RESTORED,
                     MAKELPARAM(client.right, client.bottom));
    }
}

void FinishDpiLayout(const Sidebar& side, LPARAM previousPass) {
    if (side.layoutPass != previousPass) {
        RECT client{};
        GetClientRect(side.host, &client);
        const auto toolbar = FindWindowExW(side.host, nullptr, REBARCLASSNAMEW, nullptr);
        // 跨屏时 Notepad4 可能在 WM_SIZE 之后按窗口外宽再次设置工具栏。
        if (!IsWindowVisible(toolbar) || ChildBounds(toolbar, side.host).right == client.right) return;
    }
    RequestNativeLayout(side.host);
}

LRESULT CALLBACK StatusProc(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    auto& side = *reinterpret_cast<Sidebar*>(data);
    if (message == WM_NCDESTROY) {
        side.status = nullptr;
        RemoveWindowSubclass(window, StatusProc, kChildSubclass);
        return DefSubclassProc(window, message, wp, lp);
    }
    if (message == WM_WINDOWPOSCHANGING || message == SB_SETPARTS) {
        RECT client{};
        GetClientRect(side.host, &client);
        const int sidebar = SidebarWidth(side, client.right);
        if (sidebar && message == WM_WINDOWPOSCHANGING) {
            auto& position = *reinterpret_cast<WINDOWPOS*>(lp);
            if (!(position.flags & (SWP_NOMOVE | SWP_NOSIZE)) && position.x == 0 && position.cx == client.right) {
                position.x = sidebar;
                position.cx -= sidebar;
            }
        }
        if (sidebar && message == SB_SETPARTS && wp == kStatusPartCount && lp) {
            // Notepad4 按主窗口全宽计算分区。先缩减中间空白，窄窗口再按比例压缩字段。
            const auto source = reinterpret_cast<const int*>(lp);
            std::array<int, kStatusPartCount> parts{};
            const int width = client.right - sidebar;
            const int used = source[kStatusSpacerPart - 1] + source[kStatusPartCount - 1] - source[kStatusSpacerPart];
            const auto fit = [&](int offset) { return used > width ? MulDiv(offset, width, used) : offset; };
            for (int i = 0; i < kStatusPartCount; ++i) {
                parts[i] = i < kStatusSpacerPart ? fit(source[i]) : width - fit(source[kStatusPartCount - 1] - source[i]);
            }
            return DefSubclassProc(window, message, wp, reinterpret_cast<LPARAM>(parts.data()));
        }
    }
    return DefSubclassProc(window, message, wp, lp);
}

void BindStatusBar(Sidebar& side) {
    const auto status = GetDlgItem(side.host, kStatusId);
    if (status == side.status) return;
    if (side.status) RemoveWindowSubclass(side.status, StatusProc, kChildSubclass);
    side.status = nullptr;
    if (status && SetWindowSubclass(status, StatusProc, kChildSubclass, reinterpret_cast<DWORD_PTR>(&side))) {
        side.status = status;
    }
}

std::wstring WindowCaption(HWND window) {
    std::wstring title(GetWindowTextLengthW(window) + 1, L'\0');
    title.resize(GetWindowTextW(window, title.data(), static_cast<int>(title.size())));
    return title;
}

void UpdatePreviewMenu(Sidebar& side) {
    const auto menu = GetMenu(side.host);
    if (!menu) return;
    if (side.previewMenu && side.previewMenu != menu && IsMenu(side.previewMenu)) {
        RemoveMenu(side.previewMenu, kPreviewCommand, MF_BYCOMMAND);
        side.previewMenu = nullptr;
    }
    MENUITEMINFOW item{sizeof(item)};
    item.fMask = MIIM_STATE;
    const UINT state = side.markdown.empty() ? MFS_DISABLED : side.previewRequested ? MFS_CHECKED : MFS_ENABLED;
    if (menu == side.previewMenu && GetMenuItemInfoW(menu, kPreviewCommand, FALSE, &item)) {
        if ((item.fState & (MFS_DISABLED | MFS_CHECKED)) == state) return;
        item.fState = state;
        if (!SetMenuItemInfoW(menu, kPreviewCommand, FALSE, &item)) return;
    } else {
        wchar_t label[] = L"Markdown 预览";
        item.fMask = MIIM_FTYPE | MIIM_ID | MIIM_STRING | MIIM_STATE;
        item.fType = MFT_STRING | MFT_RIGHTJUSTIFY;
        item.fState = state;
        item.wID = kPreviewCommand;
        item.dwTypeData = label;
        if (!InsertMenuItemW(menu, GetMenuItemCount(menu), TRUE, &item)) return;
        side.previewMenu = menu;
    }
    DrawMenuBar(side.host);
}

LRESULT CALLBACK GripProc(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data);

void PreparePreview(Sidebar& side) {
    if (side.previewRequested && !side.markdown.empty() && !side.preview.window()) {
        if (!side.preview.create(side.host, kPreviewId, g_controlMessage, PreviewReady) ||
            !SetWindowSubclass(side.preview.window(), GripProc, kChildSubclass, reinterpret_cast<DWORD_PTR>(&side))) {
            side.preview.close();
            side.previewRequested = false;
            SavePaneSettings(side);
            MessageBeep(MB_ICONWARNING);
            Wh_Log(L"无法创建 Markdown 预览。");
        }
        side.preview.setAppearance(Appearance(side));
    }
    UpdatePreviewMenu(side);
}

void RefreshPreviewDocument(Sidebar& side) {
    const auto title = WindowCaption(side.host);
    const auto document = sidebar::markdownDocument(title);
    if (document == side.markdown) {
        UpdatePreviewMenu(side);
        return;
    }
    side.markdown = document;
    side.preview.resetDocument();
    PreparePreview(side);
    if (side.preview.window()) {
        RequestNativeLayout(side.host);
        SchedulePreview(side);
    }
}

void UpdatePathMode(Sidebar& side) {
    SetWindowTextW(side.pathToggle, side.fullPaths ? L"简略路径" : L"完整路径");
    side.tabs.setFullPaths(side.fullPaths);
    InvalidateRect(side.pathToggle, nullptr, FALSE);
}

Visibility GetVisibility(HWND window) {
    return static_cast<Visibility>(reinterpret_cast<UINT_PTR>(GetPropW(window, kVisibilityProperty)));
}

bool SetVisibility(HWND window, Visibility value) {
    return SetPropW(window, kVisibilityProperty, reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(value)));
}

bool ReadIntegrity(HANDLE process, DWORD& integrity) {
    HANDLE token = nullptr;
    if (!OpenProcessToken(process, TOKEN_QUERY, &token)) return false;
    alignas(TOKEN_MANDATORY_LABEL) BYTE buffer[sizeof(TOKEN_MANDATORY_LABEL) + SECURITY_MAX_SID_SIZE];
    DWORD length = 0;
    const bool found = GetTokenInformation(token, TokenIntegrityLevel, buffer, sizeof(buffer), &length);
    CloseHandle(token);
    if (!found) return false;
    const auto sid = reinterpret_cast<const TOKEN_MANDATORY_LABEL*>(buffer)->Label.Sid;
    integrity = *GetSidSubAuthority(sid, *GetSidSubAuthorityCount(sid) - 1);
    return true;
}

bool OnCurrentDesktop(HWND window) {
    DWORD cloaked = 0;
    const auto result = DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    // 接续窗口重绘期间会临时设置 DWM_CLOAKED_APP，仍属于当前桌面的标签组。
    return FAILED(result) || !(cloaked & ~DWM_CLOAKED_APP);
}

bool IsPeer(HWND host, HWND window, DWORD pid) {
    if (!GetPropW(window, kStateProperty) || GetVisibility(window) == Visibility::Starting || !OnCurrentDesktop(window)) return false;
    if (host == window) return true;
    wchar_t hostClass[24]{}, windowClass[24]{};
    GetClassNameW(host, hostClass, ARRAYSIZE(hostClass));
    GetClassNameW(window, windowClass, ARRAYSIZE(windowClass));
    if (std::wstring_view(hostClass) != windowClass) return false;
    if (pid == GetCurrentProcessId()) return true;
    const auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return false;
    std::wstring image(g_imagePath.size() + 1, L'\0');
    DWORD length = static_cast<DWORD>(image.size());
    DWORD integrity = 0;
    const bool compatible = QueryFullProcessImageNameW(process, 0, image.data(), &length) &&
        CompareStringOrdinal(image.data(), length, g_imagePath.data(), g_imagePath.size(), TRUE) == CSTR_EQUAL &&
        ReadIntegrity(process, integrity) && integrity == g_integrity;
    CloseHandle(process);
    return compatible;
}

struct Member {
    HWND window;
    DWORD pid;
    Visibility visibility;
};

std::vector<Member> GroupMembers(HWND host) {
    struct Search { HWND host; std::vector<Member> found; } search{host, {}};
    EnumWindows([](HWND window, LPARAM data) -> BOOL {
        auto& search = *reinterpret_cast<Search*>(data);
        DWORD pid = 0;
        GetWindowThreadProcessId(window, &pid);
        if (IsPeer(search.host, window, pid)) search.found.push_back({window, pid, GetVisibility(window)});
        return TRUE;
    }, reinterpret_cast<LPARAM>(&search));
    return search.found;
}

HWND ForegroundOwner() {
    return GetAncestor(GetForegroundWindow(), GA_ROOTOWNER);
}

const Member* NextParked(const std::vector<Member>& members) {
    const Member* next = nullptr;
    for (const auto& member : members) {
        if (member.visibility == Visibility::Parked && !IsHungAppWindow(member.window) && (!next || member.pid < next->pid ||
            (member.pid == next->pid && reinterpret_cast<UINT_PTR>(member.window) < reinterpret_cast<UINT_PTR>(next->window)))) {
            next = &member;
        }
    }
    return next;
}

HWND CurrentMember(const std::vector<Member>& members) {
    const auto foreground = ForegroundOwner();
    HWND firstCurrent = nullptr;
    HWND firstDisplayed = nullptr;
    for (const auto& member : members) {
        if (member.visibility != Visibility::Current) continue;
        if (member.window == foreground) return foreground;
        if (!firstCurrent) firstCurrent = member.window;
        if (!firstDisplayed && IsWindowVisible(member.window) && !IsIconic(member.window)) firstDisplayed = member.window;
    }
    return firstDisplayed ? firstDisplayed : firstCurrent;
}

std::wstring InstanceSuffix(const Document& document) {
    return document.instance > 1 ? L" [" + std::to_wstring(document.instance) + L"]" : std::wstring{};
}

bool IsSearchDialog(HWND host, HWND window) {
    // Notepad4 查找和替换共用查找输入框、下拉列表及搜索选项，避免依赖本地化标题。
    if (GetWindow(window, GW_OWNER) != host) return false;
    wchar_t name[24]{};
    GetClassNameW(GetDlgItem(window, 100), name, ARRAYSIZE(name));
    return std::wstring_view(name) == L"ComboBox" && GetDlgItem(window, 102) && GetDlgItem(window, 103) &&
           GetDlgItem(window, 110) && GetDlgItem(window, 111);
}

bool CanPark(HWND host, HWND* search = nullptr) {
    if (!IsWindowEnabled(host)) return false;
    struct Check { HWND host; HWND* search; } check{host, search};
    const auto thread = GetWindowThreadProcessId(host, nullptr);
    return EnumThreadWindows(thread, [](HWND window, LPARAM data) -> BOOL {
        const auto [host, search] = *reinterpret_cast<Check*>(data);
        if (window == host || !IsWindowVisible(window) || GetAncestor(window, GA_ROOTOWNER) != host) return TRUE;
        wchar_t name[24]{};
        GetClassNameW(window, name, ARRAYSIZE(name));
        if (std::wstring_view(name) != L"#32770") return TRUE;
        if (!IsWindowEnabled(window) || !IsSearchDialog(host, window)) return FALSE;
        if (search) *search = window;
        return TRUE;
    }, reinterpret_cast<LPARAM>(&check));
}

void RestoreSearch(Sidebar& side) {
    if (!side.parkedSearch || !IsWindowVisible(side.host)) return;
    const auto dialog = std::exchange(side.parkedSearch, nullptr);
    if (IsSearchDialog(side.host, dialog)) ShowWindow(dialog, SW_SHOWNOACTIVATE);
}

std::uint64_t ProcessCreationTime(DWORD pid) {
    const auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return UINT64_MAX;
    FILETIME created{}, exited{}, kernel{}, user{};
    const bool found = GetProcessTimes(process, &created, &exited, &kernel, &user);
    CloseHandle(process);
    return found ? (std::uint64_t{created.dwHighDateTime} << 32) | created.dwLowDateTime : UINT64_MAX;
}

void RefreshTabs(Sidebar& side, const std::vector<Member>& members) {
    std::vector<Document> documents;
    documents.reserve(members.size());
    for (const auto& member : members) {
        auto title = WindowCaption(member.window);
        if (!title.empty()) documents.push_back({member.window, member.pid, std::move(title), ProcessCreationTime(member.pid)});
    }
    // 进程 ID 会被复用，按 Notepad4 实例的创建时间保持文档的打开顺序。
    std::sort(documents.begin(), documents.end(), [](const Document& left, const Document& right) {
        if (left.processCreated != right.processCreated) return left.processCreated < right.processCreated;
        if (left.pid != right.pid) return left.pid < right.pid;
        return reinterpret_cast<UINT_PTR>(left.window) < reinterpret_cast<UINT_PTR>(right.window);
    });
    for (auto item = documents.begin(); item != documents.end(); ++item) {
        item->instance += static_cast<int>(std::count_if(documents.begin(), item, [&](const Document& other) {
            return other.title == item->title;
        }));
    }
    if (documents == side.documents) return;

    side.documents = std::move(documents);
    std::vector<sidebar::Tab> tabs;
    tabs.reserve(side.documents.size());
    for (const auto& document : side.documents) {
        tabs.push_back({reinterpret_cast<UINT_PTR>(document.window), document.title, document.title + InstanceSuffix(document)});
    }
    side.tabs.update(std::move(tabs), reinterpret_cast<UINT_PTR>(side.host));
}

bool SetCloak(HWND window, BOOL cloak) {
    return SUCCEEDED(DwmSetWindowAttribute(window, DWMWA_CLOAK, &cloak, sizeof(cloak)));
}

void ReleaseOpeningCloak(Sidebar& side) {
    if (side.openingCloaked) {
        SetCloak(side.host, FALSE);
        side.openingCloaked = false;
    }
}

std::optional<WindowPlacement> CaptureWindowPlacement(HWND source) {
    WindowPlacement result;
    auto& placement = result.value;
    if (IsIconic(source) || !GetWindowPlacement(source, &placement)) return std::nullopt;
    placement.flags = 0;
    result.monitor = MonitorFromWindow(source, MONITOR_DEFAULTTONEAREST);
    if (IsZoomed(source)) {
        placement.showCmd = SW_SHOWMAXIMIZED;
    } else {
        MONITORINFO workArea{sizeof(workArea)};
        // 对贴靠的窗口使用屏幕上的实际边界，包括 Windows 的不可见调整大小边框。
        RECT rect{};
        if (!GetMonitorInfoW(result.monitor, &workArea) || !GetWindowRect(source, &rect)) return std::nullopt;
        // WINDOWPLACEMENT 使用工作区坐标，GetWindowRect 使用屏幕坐标。
        OffsetRect(&rect, workArea.rcMonitor.left - workArea.rcWork.left, workArea.rcMonitor.top - workArea.rcWork.top);
        placement.rcNormalPosition = rect;
        placement.showCmd = SW_SHOWNOACTIVATE;
    }
    return result;
}

bool PlaceAndDrawWindow(const Sidebar& side, const WindowPlacement& source) {
    const auto target = side.host;
    const auto& placement = source.value;
    const bool maximized = placement.showCmd == SW_SHOWMAXIMIZED;
    const auto previousDpi = GetDpiForWindow(target);
    if (maximized && MonitorFromWindow(target, MONITOR_DEFAULTTONEAREST) != source.monitor) {
        MONITORINFO workArea{sizeof(workArea)};
        if (!GetMonitorInfoW(source.monitor, &workArea)) return false;
        // 已最大化的窗口只更新还原矩形。先在目标屏幕内还原并最大化，再写入原窗口的还原矩形。
        auto moving = placement;
        moving.rcNormalPosition = workArea.rcWork;
        InflateRect(&moving.rcNormalPosition, -(workArea.rcWork.right - workArea.rcWork.left) / 8,
                    -(workArea.rcWork.bottom - workArea.rcWork.top) / 8);
        OffsetRect(&moving.rcNormalPosition, workArea.rcMonitor.left - workArea.rcWork.left,
                   workArea.rcMonitor.top - workArea.rcWork.top);
        moving.showCmd = SW_SHOWNOACTIVATE;
        if (!SetWindowPlacement(target, &moving)) return false;
        ShowWindow(target, SW_SHOWMAXIMIZED);
    }
    if (!SetWindowPlacement(target, &placement)) return false;
    if (GetDpiForWindow(target) != previousDpi) {
        // 跨屏的 WM_DPICHANGED 可能按旧 DPI 重算还原矩形。迁移完成后按新 DPI 校正一次。
        WINDOWPLACEMENT applied{sizeof(applied)};
        if (GetWindowPlacement(target, &applied) && !EqualRect(&applied.rcNormalPosition, &placement.rcNormalPosition)) {
            if (!SetWindowPlacement(target, &placement)) return false;
        }
    }
    if (!IsWindowVisible(target) || (maximized && (!IsZoomed(target) ||
        MonitorFromWindow(target, MONITOR_DEFAULTTONEAREST) != source.monitor))) return false;
    RequestNativeLayout(target);
    RedrawWindow(target, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    GdiFlush();
    return true;
}

bool SwitchToWindow(Sidebar& target, HWND source) {
    const bool opening = target.openingCloaked;
    DWORD pid = 0;
    GetWindowThreadProcessId(source, &pid);
    if (!g_accepting.load() || target.switching || source == target.host ||
        (!opening && ForegroundOwner() != source) || !IsWindowVisible(source) || IsIconic(source) ||
        !IsPeer(target.host, source, pid) || GetVisibility(source) != Visibility::Current ||
        GetVisibility(target.host) != (opening ? Visibility::Starting : Visibility::Parked) ||
        !CanPark(source) || !IsWindowEnabled(target.host)) return false;

    const auto placement = CaptureWindowPlacement(source);
    if (!placement) return false;
    target.switching = true;
    // 确认目标已显示且收到前台焦点后，再让原窗口进入隐藏状态。
    const bool wasExpanded = target.expanded;
    const int previousWidth = target.widthDip;
    const int previousPreviewWidth = target.previewWidthDip;
    const bool previousPaths = target.fullPaths;
    const bool previousPreview = target.previewRequested;
    const auto paneSettings = reinterpret_cast<UINT_PTR>(GetPropW(source, kPaneSettingsProperty));
    const int sourceWidth = LOWORD(paneSettings);
    if (sourceWidth >= kMinimumPanelWidth && sourceWidth <= kMaximumPanelWidth) {
        target.widthDip = sourceWidth;
        target.previewWidthDip = static_cast<int>(paneSettings >> kPreviewWidthShift);
        target.fullPaths = (paneSettings & kFullPathsSetting) != 0;
        target.previewRequested = (paneSettings & kPreviewSetting) != 0;
    }
    target.expanded = true;
    RefreshPalette(target);
    PreparePreview(target);
    if (previousPaths != target.fullPaths) UpdatePathMode(target);
    auto members = GroupMembers(target.host);
    if (opening) members.push_back({target.host, GetCurrentProcessId(), Visibility::Starting});
    RefreshTabs(target, members);

    // SetWindowPlacement 会同时显示窗口。先完成布局和首次绘制，再让 DWM 呈现目标窗口。
    const bool cloaked = opening || SetCloak(target.host, TRUE);
    const bool visible = PlaceAndDrawWindow(target, *placement);
    if (cloaked) {
        if (!visible && !opening) ShowWindow(target.host, SW_HIDE);
        SetCloak(target.host, FALSE);
        target.openingCloaked = false;
    }
    if (visible && ForegroundOwner() != target.host) SetForegroundWindow(target.host);
    const bool switched = visible && ForegroundOwner() == target.host && SetVisibility(target.host, Visibility::Current);
    if (switched) {
        SavePaneSettings(target);
        PostMessageW(source, g_controlMessage, RefreshGroup, 0);
        PostMessageW(target.host, g_controlMessage, RefreshGroup, 0);
    } else if (!opening) {
        ShowWindow(target.host, SW_HIDE);
        target.expanded = wasExpanded;
        target.widthDip = previousWidth;
        target.previewWidthDip = previousPreviewWidth;
        if (target.fullPaths != previousPaths) {
            target.fullPaths = previousPaths;
            UpdatePathMode(target);
        }
        target.previewRequested = previousPreview;
        PreparePreview(target);
        RequestNativeLayout(target.host);
    }
    target.switching = false;
    return switched;
}

bool HideOpeningDialogOwner(Sidebar& side) {
    const auto host = side.host;
    if (IsWindowEnabled(host) || !IsWindowVisible(host)) return false;
    const auto fileName = GetDlgItem(host, kFileNameId);
    if (!fileName || GetWindowTextLengthW(fileName) || SendMessageW(side.editor, kEditorGetModify, 0, 0)) return false;

    const auto popup = GetWindow(host, GW_ENABLEDPOPUP);
    if (popup == host || GetWindow(popup, GW_OWNER) != host || !IsWindowVisible(popup)) return false;
    wchar_t windowClass[24]{};
    GetClassNameW(popup, windowClass, ARRAYSIZE(windowClass));
    if (std::wstring_view(windowClass) != L"#32770" || !GetDlgItem(popup, IDYES) ||
        !GetDlgItem(popup, IDNO) || !GetDlgItem(popup, IDCANCEL) ||
        !SetVisibility(host, Visibility::OpeningDialog)) return false;

    // Windhawk 可能在原生提示显示之后才挂载。隐藏空白编辑窗口，保留其拥有的提示。
    ShowWindow(host, SW_HIDE);
    ReleaseOpeningCloak(side);
    const auto members = GroupMembers(host);
    if (const auto current = CurrentMember(members)) {
        PostMessageW(current, g_controlMessage, RefreshGroup, 0);
    } else if (const auto next = NextParked(members)) {
        PostMessageW(next->window, g_controlMessage, RevealNext, 0);
    }
    return true;
}

void RefreshWindowGroup(Sidebar& side, bool activateNext = false) {
    if (!g_accepting.load() || side.switching || !OnCurrentDesktop(side.host) ||
        GetVisibility(side.host) == Visibility::OpeningDialog ||
        HideOpeningDialogOwner(side)) return;
    if (side.openingCloaked) {
        if (!IsWindowVisible(side.host)) return;
        const auto source = CurrentMember(GroupMembers(side.host));
        if (!IsIconic(side.host) && source && SwitchToWindow(side, source)) return;
        ReleaseOpeningCloak(side);
    }
    auto ownVisibility = GetVisibility(side.host);
    if (ownVisibility != Visibility::Current && IsWindowVisible(side.host)) {
        if (!SetVisibility(side.host, Visibility::Current)) return;
        ownVisibility = Visibility::Current;
    }
    if (ownVisibility == Visibility::Starting) return;
    const auto members = GroupMembers(side.host);
    const auto current = CurrentMember(members);
    if (ownVisibility == Visibility::Parked) {
        if (current) {
            if (side.revealPlacement && side.revealPlacement->source != current) side.revealPlacement.reset();
            return;
        }
        const auto next = NextParked(members);
        if (next && next->window == side.host && SetVisibility(side.host, Visibility::Current)) {
            const auto placement = std::exchange(side.revealPlacement, std::nullopt);
            const bool cloaked = placement && SetCloak(side.host, TRUE);
            if (!placement || !PlaceAndDrawWindow(side, placement->placement)) {
                ShowWindow(side.host, side.parkedMinimized ? SW_SHOWNOACTIVATE : SW_SHOWNA);
            }
            if (cloaked) SetCloak(side.host, FALSE);
            if (activateNext) SetForegroundWindow(side.host);
            if (side.wide && !IsIconic(side.host)) RefreshTabs(side, members);
        }
        return;
    }
    side.revealPlacement.reset();
    HWND search = nullptr;
    if (current && current != side.host && IsWindowVisible(current) && IsWindowVisible(side.host) && CanPark(side.host, &search) &&
        SetVisibility(side.host, Visibility::Parked)) {
        side.parkedMinimized = IsIconic(side.host);
        if (search) {
            side.parkedSearch = search;
            ShowWindow(search, SW_HIDE);
        }
        ShowWindow(side.host, SW_HIDE);
        return;
    }
    RestoreSearch(side);
    if (side.wide && IsWindowVisible(side.host) && !IsIconic(side.host)) RefreshTabs(side, members);
}

void ResumeAfterOpeningDialog(Sidebar& side) {
    if (!g_accepting.load() || !OnCurrentDesktop(side.host) || !CanPark(side.host)) return;
    const auto source = CurrentMember(GroupMembers(side.host));
    if (source && SetVisibility(side.host, Visibility::Starting)) {
        side.openingCloaked = SetCloak(side.host, TRUE);
        if (side.openingCloaked && SwitchToWindow(side, source)) return;
        if (IsWindowVisible(side.host)) ShowWindow(side.host, SW_HIDE);
        ReleaseOpeningCloak(side);
    }

    if (!SetVisibility(side.host, Visibility::Parked)) return;
    if (source) PostMessageW(source, g_controlMessage, RefreshGroup, 0);
    else RefreshWindowGroup(side, true);
}

void SelectDocument(Sidebar& side, HWND window, LPARAM click = 0) {
    const auto found = std::find_if(side.documents.begin(), side.documents.end(),
                                    [&](const Document& item) { return item.window == window; });
    if (found == side.documents.end()) return;
    const auto& document = *found;
    SetFocus(side.editor);
    if (document.window == side.host || !g_accepting.load() || !CanPark(side.host)) return;
    DWORD pid = 0;
    GetWindowThreadProcessId(document.window, &pid);
    if (pid != document.pid || !IsPeer(side.host, document.window, pid)) return;
    if (!IsWindowEnabled(document.window)) {
        const auto popup = GetWindow(document.window, GW_ENABLEDPOPUP);
        if (popup != document.window && IsWindowVisible(popup) && GetAncestor(popup, GA_ROOTOWNER) == document.window) {
            SetForegroundWindow(popup);
        }
        return;
    }
    // 第一次单击会切换主窗口。把鼠标消息的时间和屏幕坐标传给目标窗口识别第二次按下。
    if (click) SetPropW(document.window, sidebar::tabClickProperty, reinterpret_cast<HANDLE>(click));
    else RemovePropW(document.window, sidebar::tabClickProperty);
    if (GetVisibility(document.window) == Visibility::Current && IsWindowVisible(document.window)) {
        if (IsIconic(document.window)) ShowWindowAsync(document.window, SW_RESTORE);
        SetForegroundWindow(document.window);
    } else if (AllowSetForegroundWindow(pid)) {
        PostMessageW(document.window, g_controlMessage, SwitchIn, reinterpret_cast<LPARAM>(side.host));
    }
}

void CloseDocument(Sidebar& side, HWND window) {
    if (!g_accepting.load()) return;
    const auto document = std::ranges::find(side.documents, window, &Document::window);
    if (document == side.documents.end()) return;
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid != document->pid || !IsPeer(side.host, window, pid)) return;
    if (!IsWindowEnabled(window)) {
        SelectDocument(side, window);
        return;
    }
    SetFocus(side.editor);
    if (window == side.host) {
        PostMessageW(window, WM_CLOSE, 0, 0);
    } else {
        AllowSetForegroundWindow(pid);
        PostMessageW(window, g_controlMessage, CloseTab, reinterpret_cast<LPARAM>(side.host));
    }
}

void ClearCloseGroup(HANDLE group) {
    EnumWindows([](HWND window, LPARAM data) -> BOOL {
        if (GetPropW(window, kCloseGroupProperty) == reinterpret_cast<HANDLE>(data)) {
            RemovePropW(window, kCloseGroupProperty);
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(group));
}

bool StartCloseGroup(Sidebar& side) {
    if (!g_accepting.load() || GetVisibility(side.host) != Visibility::Current || ForegroundOwner() != side.host) return false;
    if (GetPropW(side.host, kCloseGroupProperty)) return true;
    const auto members = GroupMembers(side.host);
    for (const auto& member : members) {
        if (member.visibility == Visibility::OpeningDialog || !IsWindowEnabled(member.window)) {
            SelectDocument(side, member.window);
            return true;
        }
    }

    // 标记点击时的标签。批量关闭期间新打开的文档不参与本次操作。
    const HANDLE group = side.host;
    for (const auto& member : members) {
        if (GetPropW(member.window, kCloseGroupProperty) || !SetPropW(member.window, kCloseGroupProperty, group)) {
            ClearCloseGroup(group);
            return true;
        }
    }
    SetFocus(side.editor);
    if (!PostMessageW(side.host, g_controlMessage, CloseGroupNext, reinterpret_cast<LPARAM>(group))) {
        ClearCloseGroup(group);
    }
    return true;
}

void NotifyClosing(Sidebar& side) {
    const auto visibility = GetVisibility(side.host);
    if (visibility == Visibility::Starting || !g_accepting.load()) return;
    auto members = GroupMembers(side.host);
    std::erase_if(members, [&](const Member& member) { return member.window == side.host; });
    const auto current = CurrentMember(members);
    const auto next = visibility == Visibility::Current && !current ? NextParked(members) : nullptr;
    if (next) {
        // 接续窗口先记录尺寸。移除当前标记后，定时器才会显示接续窗口。
        SendMessageTimeoutW(next->window, g_controlMessage, PrepareReveal, reinterpret_cast<LPARAM>(side.host),
                            SMTO_ABORTIFHUNG | SMTO_ERRORONEXIT, 250, nullptr);
    }
    RemovePropW(side.host, kVisibilityProperty);
    if (current) PostMessageW(current, g_controlMessage, RefreshGroup, 0);
    if (next) {
        PostMessageW(next->window, g_controlMessage, RevealNext, next->pid == side.activateAfterClose);
    }
    if (side.nextGroupClose) {
        *side.nextGroupClose = next ? next->window : current;
        RemovePropW(side.host, kCloseGroupProperty);
    }
}

void Fill(HDC dc, const RECT& rect, COLORREF color) {
    SetDCBrushColor(dc, color);
    FillRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}

void DrawToggle(const Sidebar& side, const DRAWITEMSTRUCT& item) {
    const auto dc = item.hDC;
    const RECT box = item.rcItem;
    Fill(dc, box, (item.itemState & ODS_SELECTED) ? side.colors.selected : side.colors.header);
    Fill(dc, {box.left, box.bottom - 1, box.right, box.bottom}, side.colors.border);

    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, side.colors.text);
    if (side.strongFont) SelectObject(dc, side.strongFont);
    const int padding = Pixels(11, side.dpi);
    if (side.wide) {
        RECT label{padding, 0, box.right - Pixels(32, side.dpi), box.bottom};
        DrawTextW(dc, L"文档", -1, &label, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    }
    const int x = side.wide ? box.right - Pixels(17, side.dpi) : box.right / 2;
    const int y = box.bottom / 2;
    const int arrow = Pixels(4, side.dpi);
    const int direction = side.wide ? -1 : 1;
    const POINT points[]{{x - arrow * direction, y - arrow}, {x, y},
                         {x - arrow * direction, y + arrow}};
    SelectObject(dc, GetStockObject(DC_PEN));
    SetDCPenColor(dc, side.colors.text);
    Polyline(dc, points, ARRAYSIZE(points));
    if (item.itemState & ODS_FOCUS) {
        RECT focus = box;
        InflateRect(&focus, -2, -2);
        DrawFocusRect(dc, &focus);
    }
}

void DrawPathButton(const Sidebar& side, const DRAWITEMSTRUCT& item) {
    const auto dc = item.hDC;
    RECT rect = item.rcItem;
    Fill(dc, rect, (item.itemState & ODS_SELECTED) ? side.colors.selected : side.colors.header);
    Fill(dc, {rect.left, rect.bottom - 1, rect.right, rect.bottom}, side.colors.border);
    Fill(dc, {rect.left, rect.top + 4, rect.left + 1, rect.bottom - 4}, side.colors.border);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, side.colors.text);
    if (side.font) SelectObject(dc, side.font);
    DrawTextW(dc, side.fullPaths ? L"简略路径" : L"完整路径", -1, &rect,
              DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
    if (item.itemState & ODS_FOCUS) {
        InflateRect(&rect, -2, -2);
        DrawFocusRect(dc, &rect);
    }
}

LRESULT CALLBACK GripProc(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    auto& side = *reinterpret_cast<Sidebar*>(data);
    const bool resizePreview = window != side.grip;
    switch (message) {
        case WM_SETCURSOR:
            if (reinterpret_cast<HWND>(wp) != window) break;
            SetCursor(LoadCursorW(nullptr, IDC_SIZEWE));
            return TRUE;
        case WM_LBUTTONDOWN: {
            RECT client{};
            GetClientRect(window, &client);
            side.gripOffset = resizePreview ? GET_X_LPARAM(lp) : client.right - GET_X_LPARAM(lp);
            SetCapture(window);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (GetCapture() == window) {
                POINT cursor{GET_X_LPARAM(lp), 0};
                MapWindowPoints(window, side.host, &cursor, 1);
                RECT client{};
                GetClientRect(side.host, &client);
                const int budget = client.right - Pixels(kMinimumEditorWidth, side.dpi);
                int& savedWidth = resizePreview ? side.previewWidthDip : side.widthDip;
                const int minimum = resizePreview ? kMinimumPreviewWidth : kMinimumPanelWidth;
                const int maximum = resizePreview
                    ? std::max(minimum, MulDiv(budget - SidebarWidth(side, client.right), 96, side.dpi))
                    : std::clamp(MulDiv(budget, 96, side.dpi), minimum, kMaximumPanelWidth);
                const int dragged = resizePreview ? client.right - cursor.x + side.gripOffset : cursor.x + side.gripOffset;
                const int width = std::clamp(MulDiv(dragged, 96, side.dpi), minimum, maximum);
                if (width != savedWidth) {
                    savedWidth = width;
                    SavePaneSettings(side);
                    RequestNativeLayout(side.host);
                }
                return 0;
            }
            break;
        case WM_LBUTTONUP:
        case WM_CANCELMODE:
            if (GetCapture() == window) ReleaseCapture();
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            if (resizePreview) break;
            PAINTSTRUCT paint{};
            const auto dc = BeginPaint(window, &paint);
            RECT region{};
            GetClientRect(window, &region);
            Fill(dc, region, side.colors.surface);
            Fill(dc, {region.right - 1, 0, region.right, region.bottom}, side.colors.border);
            EndPaint(window, &paint);
            return 0;
        }
        case WM_NCDESTROY:
            if (!resizePreview) side.grip = nullptr;
            RemoveWindowSubclass(window, GripProc, kChildSubclass);
            break;
    }
    return DefSubclassProc(window, message, wp, lp);
}

LRESULT CALLBACK PanelProc(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    auto& side = *reinterpret_cast<Sidebar*>(data);
    switch (message) {
        case sidebar::tabActivateMessage:
            SelectDocument(side, reinterpret_cast<HWND>(wp), lp);
            return 0;
        case sidebar::tabOpenFolderMessage: {
            const auto target = reinterpret_cast<HWND>(wp);
            const auto document = std::ranges::find(side.documents, target, &Document::window);
            DWORD pid = 0;
            GetWindowThreadProcessId(target, &pid);
            if (g_accepting.load() && document != side.documents.end() && document->pid == pid &&
                IsWindowEnabled(target) && IsPeer(side.host, target, pid)) {
                RemovePropW(target, sidebar::tabClickProperty);
                PostMessageW(target, WM_COMMAND, kFileOpenContainingFolderCommand, 0);
            }
            return 0;
        }
        case sidebar::tabCloseMessage:
            CloseDocument(side, reinterpret_cast<HWND>(wp));
            return 0;
        case sidebar::tabNewMessage:
            if (g_accepting.load() && IsWindowEnabled(side.host)) {
                SetFocus(side.editor);
                SendMessageW(side.host, WM_COMMAND, kFileNewWindowCommand, 0);
            }
            return 0;
        case WM_SIZE:
            ResizeChildren(side);
            break;
        case WM_CTLCOLORBTN:
            // 顶栏按钮在 WM_DRAWITEM 中绘制整个背景，避免系统先擦成浅色。
            return reinterpret_cast<LRESULT>(GetStockObject(NULL_BRUSH));
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT paint{};
            const auto dc = BeginPaint(window, &paint);
            RECT client{};
            GetClientRect(window, &client);
            Fill(dc, client, side.colors.surface);
            Fill(dc, {client.right - 1, 0, client.right, client.bottom}, side.colors.border);
            EndPaint(window, &paint);
            return 0;
        }
        case WM_DRAWITEM: {
            const auto& item = *reinterpret_cast<DRAWITEMSTRUCT*>(lp);
            if (item.hwndItem == side.toggle || item.hwndItem == side.pathToggle) {
                const int saved = SaveDC(item.hDC);
                if (item.hwndItem == side.toggle) DrawToggle(side, item);
                else DrawPathButton(side, item);
                RestoreDC(item.hDC, saved);
                return TRUE;
            }
            break;
        }
        case WM_COMMAND:
            if (reinterpret_cast<HWND>(lp) == side.toggle && HIWORD(wp) == BN_CLICKED) {
                side.expanded = !side.wide;
                SetFocus(side.editor);
                RequestNativeLayout(side.host);
                return 0;
            }
            if (reinterpret_cast<HWND>(lp) == side.pathToggle && HIWORD(wp) == BN_CLICKED) {
                side.fullPaths = !side.fullPaths;
                UpdatePathMode(side);
                SavePaneSettings(side);
                SetFocus(side.editor);
                return 0;
            }
            break;
        case WM_NCDESTROY:
            side.panel = nullptr;
            side.toggle = side.pathToggle = nullptr;
            RemoveWindowSubclass(window, PanelProc, kChildSubclass);
            break;
    }
    return DefSubclassProc(window, message, wp, lp);
}

LRESULT CALLBACK EditorProc(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    auto& side = *reinterpret_cast<Sidebar*>(data);
    if (message == WM_WINDOWPOSCHANGING) {
        auto& position = *reinterpret_cast<WINDOWPOS*>(lp);
        // Notepad4 的 MsgSize 每次以 x=0 和全宽布置 Scintilla。先修改这一次的目标矩形。
        if (side.panel && !(position.flags & (SWP_NOMOVE | SWP_NOSIZE)) && position.x == 0) {
            const int left = SidebarWidth(side, position.cx);
            const int right = PreviewWidth(side, position.cx, left);
            position.x += left;
            position.cx -= left + right;
            ++side.layoutPass;
        }
    } else if (message == WM_WINDOWPOSCHANGED && side.panel) {
        PositionPanel(side);
    } else if (message == WM_NCDESTROY) {
        side.editor = nullptr;
        RemoveWindowSubclass(window, EditorProc, kChildSubclass);
    }
    return DefSubclassProc(window, message, wp, lp);
}

void CreateSidebar(HWND host) {
    if (!g_accepting.load() || GetPropW(host, kStateProperty)) return;
    const auto editor = FindWindowExW(host, nullptr, L"Scintilla", nullptr);
    if (!editor) return;
    auto side = std::make_unique<Sidebar>();
    side->host = host;
    side->editor = editor;
    const auto instance = GetModuleHandleW(nullptr);
    side->panel = CreateWindowExW(0, WC_STATICW, L"文档侧栏", WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                                  0, 0, 0, 0, host, reinterpret_cast<HMENU>(kPanelId), instance, nullptr);
    if (!side->panel) return;
    side->toggle = CreateWindowExW(0, WC_BUTTONW, L"展开文档侧栏", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                   0, 0, 0, 0, side->panel, reinterpret_cast<HMENU>(kToggleId), instance, nullptr);
    side->pathToggle = CreateWindowExW(0, WC_BUTTONW, L"完整路径", WS_CHILD | WS_TABSTOP | BS_OWNERDRAW,
                                       0, 0, 0, 0, side->panel, reinterpret_cast<HMENU>(kPathId), instance, nullptr);
    side->grip = CreateWindowExW(0, WC_STATICW, L"调整侧栏宽度", WS_CHILD | SS_NOTIFY,
                                 0, 0, 0, 0, side->panel, reinterpret_cast<HMENU>(kGripId), instance, nullptr);
    const auto data = reinterpret_cast<DWORD_PTR>(side.get());
    if (!side->toggle || !side->pathToggle || !side->grip || !side->tabs.create(side->panel, kTabsId) ||
        !SetWindowSubclass(side->grip, GripProc, kChildSubclass, data) ||
        !SetWindowSubclass(side->panel, PanelProc, kChildSubclass, data) ||
        !SetWindowSubclass(editor, EditorProc, kChildSubclass, data) ||
        !SetPropW(host, kStateProperty, side.get()) || !SetTimer(host, kGroupTimer, 600, nullptr)) {
        RemovePropW(host, kStateProperty);
        RemoveWindowSubclass(editor, EditorProc, kChildSubclass);
        DestroyWindow(side->panel);
        return;
    }
    UpdateDpi(*side, GetDpiForWindow(host));
    RefreshPalette(*side);
    RefreshPreviewDocument(*side);
    SavePaneSettings(*side);
    side.release();
    RequestNativeLayout(host);
    PostMessageW(host, g_controlMessage, RefreshGroup, 0);
    Wh_Log(L"侧栏已附加到窗口 %p", host);
}

void DestroySidebar(HWND host, bool restoreLayout) {
    const std::unique_ptr<Sidebar> side(static_cast<Sidebar*>(RemovePropW(host, kStateProperty)));
    if (!side) return;
    const auto visibility = GetVisibility(host);
    RemovePropW(host, kVisibilityProperty);
    RemovePropW(host, kPaneSettingsProperty);
    RemovePropW(host, sidebar::tabClickProperty);
    if (const auto group = RemovePropW(host, kCloseGroupProperty)) ClearCloseGroup(group);
    KillTimer(host, kGroupTimer);
    KillTimer(host, kPreviewTimer);
    if (side->status) RemoveWindowSubclass(side->status, StatusProc, kChildSubclass);
    if (side->editor) {
        RemoveWindowSubclass(side->editor, EditorProc, kChildSubclass);
        const auto focus = GetFocus();
        if (restoreLayout && ((side->panel && IsChild(side->panel, focus)) ||
            (side->preview.window() && IsChild(side->preview.window(), focus)))) SetFocus(side->editor);
    }
    if (side->previewMenu && IsMenu(side->previewMenu)) {
        RemoveMenu(side->previewMenu, kPreviewCommand, MF_BYCOMMAND);
        if (restoreLayout && GetMenu(host) == side->previewMenu) DrawMenuBar(host);
    }
    side->preview.close();
    if (side->panel) DestroyWindow(side->panel);
    if (restoreLayout && side->editor) RequestNativeLayout(host);
    ReleaseOpeningCloak(*side);
    if (restoreLayout && (visibility == Visibility::Parked || visibility == Visibility::OpeningDialog)) {
        ShowWindow(host, side->parkedMinimized ? SW_SHOWMINNOACTIVE : SW_SHOWNA);
    }
    if (restoreLayout) RestoreSearch(*side);
}

LRESULT CALLBACK HostProc(HWND window, UINT message, WPARAM wp, LPARAM lp, DWORD_PTR) {
    auto* side = static_cast<Sidebar*>(GetPropW(window, kStateProperty));
    if (message == g_controlMessage) {
        switch (wp) {
            case Attach: CreateSidebar(window); break;
            case Detach: DestroySidebar(window, true); break;
            case RefreshColors: if (side && side->editor) RefreshPalette(*side); break;
            case RefreshLayout: if (side) FinishDpiLayout(*side, lp); break;
            case RefreshGroup: if (side) RefreshWindowGroup(*side); break;
            case SwitchIn: if (side) SwitchToWindow(*side, reinterpret_cast<HWND>(lp)); break;
            case SwitchBeforeClose:
                if (side && SwitchToWindow(*side, reinterpret_cast<HWND>(lp))) DwmFlush();
                break;
            case RevealNext: if (side) RefreshWindowGroup(*side, lp != 0); break;
            case RefreshDocument: if (side) RefreshPreviewDocument(*side); break;
            case PreviewReady: if (side) side->preview.showResult(); break;
            case PrepareReveal: {
                const auto source = reinterpret_cast<HWND>(lp);
                DWORD pid = 0;
                GetWindowThreadProcessId(source, &pid);
                if (side && g_accepting.load() && GetVisibility(window) == Visibility::Parked &&
                    GetVisibility(source) == Visibility::Current && IsPeer(window, source, pid)) {
                    side->revealPlacement.reset();
                    if (const auto placement = CaptureWindowPlacement(source)) {
                        side->revealPlacement = RevealPlacement{source, *placement};
                    }
                }
                break;
            }
            case CloseTab:
                if (side && g_accepting.load() && IsWindowEnabled(window)) {
                    if (side->editor && GetVisibility(window) == Visibility::Parked &&
                        SendMessageW(side->editor, kEditorGetModify, 0, 0)) {
                        // 让原版保存对话框的所属窗口可见，取消后可直接继续编辑。
                        SwitchToWindow(*side, reinterpret_cast<HWND>(lp));
                    }
                    PostMessageW(window, WM_CLOSE, 0, 0);
                }
                break;
            case CloseGroupNext: {
                const auto group = reinterpret_cast<HANDLE>(lp);
                if (!side || side->nextGroupClose || !group || GetPropW(window, kCloseGroupProperty) != group) break;
                HWND successor = nullptr;
                if (g_accepting.load() && GetVisibility(window) == Visibility::Current &&
                    IsWindowVisible(window) && IsWindowEnabled(window) && ForegroundOwner() == window) {
                    side->nextGroupClose = &successor;
                    SendMessageW(window, WM_COMMAND, kFileExitCommand, 0);
                    if (auto* remaining = static_cast<Sidebar*>(GetPropW(window, kStateProperty)); remaining == side) {
                        remaining->nextGroupClose = nullptr;
                    }
                }
                // 等原版保存和退出结束后再处理下一份文档。取消时没有接续窗口。
                if (!successor || GetPropW(successor, kCloseGroupProperty) != group ||
                    !PostMessageW(successor, g_controlMessage, CloseGroupNext, lp)) ClearCloseGroup(group);
                break;
            }
        }
        return 0;
    }
    if (message == WM_NCDESTROY) {
        DestroySidebar(window, false);
    } else if (side) {
        // Explorer 重建任务栏时，原版会为所有隐藏窗口补建托盘图标。
        if (message == g_taskbarCreated && GetVisibility(window) == Visibility::Parked) return 0;
        switch (message) {
            case WM_SYSCOMMAND:
                if ((wp & 0xFFF0) == SC_CLOSE && StartCloseGroup(*side)) return 0;
                break;
            case WM_ENABLE:
                if (!wp) {
                    ReleaseOpeningCloak(*side);
                    PostMessageW(window, g_controlMessage, RefreshGroup, 0);
                }
                break;
            case WM_SIZE: {
                if (wp == SIZE_MINIMIZED) {
                    KillTimer(window, kPreviewTimer);
                    break;
                }
                BindStatusBar(*side);
                const auto result = DefSubclassProc(window, message, wp, lp);
                // 原版完成布局后，一次绘制侧栏、编辑区和预览中已有的更新区域。
                if (IsWindowVisible(window)) RedrawWindow(window, nullptr, nullptr, RDW_UPDATENOW | RDW_ALLCHILDREN);
                return result;
            }
            case WM_DESTROY:
                NotifyClosing(*side);
                break;
            case WM_TIMER:
                if (wp == kGroupTimer) {
                    // 等原版处理完提示结果。取消时，原版先投递关闭消息。
                    if (GetVisibility(window) == Visibility::OpeningDialog) ResumeAfterOpeningDialog(*side);
                    else RefreshWindowGroup(*side);
                    return 0;
                }
                if (wp == kPreviewTimer) {
                    KillTimer(window, kPreviewTimer);
                    if (side->editor && IsWindowVisible(window) && !IsIconic(window)) side->preview.update(side->editor);
                    return 0;
                }
                break;
            case WM_NOTIFY:
                if (const auto notification = reinterpret_cast<const NMHDR*>(lp);
                    notification && notification->hwndFrom == side->editor && notification->code == kDocumentModified) {
                    SchedulePreview(*side);
                }
                break;
            case WM_WINDOWPOSCHANGED:
                if (reinterpret_cast<const WINDOWPOS*>(lp)->flags & SWP_SHOWWINDOW) {
                    PostMessageW(window, g_controlMessage, RefreshGroup, 0);
                    SchedulePreview(*side);
                }
                break;
            case WM_SETTEXT:
                PostMessageW(window, g_controlMessage, RefreshColors, 0);
                PostMessageW(window, g_controlMessage, RefreshDocument, 0);
                [[fallthrough]];
            case WM_ACTIVATE:
                PostMessageW(window, g_controlMessage, RefreshGroup, 0);
                break;
            case WM_DPICHANGED:
                if (const auto capture = GetCapture(); capture && (capture == side->grip || capture == side->preview.window())) {
                    ReleaseCapture();
                }
                UpdateDpi(*side, HIWORD(wp));
                PostMessageW(window, g_controlMessage, RefreshLayout, side->layoutPass);
                break;
            case WM_THEMECHANGED:
            case WM_SETTINGCHANGE:
            case WM_SYSCOLORCHANGE:
                PostMessageW(window, g_controlMessage, RefreshColors, 0);
                break;
            case WM_INITMENU:
                UpdatePreviewMenu(*side);
                break;
            case WM_COMMAND:
                // 编辑菜单/工具栏命令只在预览获得焦点时改派，源码编辑器保持原行为。
                if (const auto preview = side->preview.focusedContent()) {
                    switch (LOWORD(wp)) {
                        case kEditCopyCommand:
                        case kToolbarCopyCommand:
                            SendMessageW(preview, WM_COPY, 0, 0);
                            return 0;
                        case kEditSelectAllCommand:
                            SendMessageW(preview, EM_SETSEL, 0, -1);
                            return 0;
                    }
                }
                if (LOWORD(wp) == kPreviewCommand && lp == 0) {
                    RefreshPreviewDocument(*side);
                    if (!side->markdown.empty()) {
                        side->previewRequested = !side->previewRequested;
                        if (!side->previewRequested && side->preview.window() && IsChild(side->preview.window(), GetFocus())) {
                            SetFocus(side->editor);
                        }
                        PreparePreview(*side);
                        SavePaneSettings(*side);
                        RequestNativeLayout(window);
                    }
                    return 0;
                }
                PostMessageW(window, g_controlMessage, RefreshColors, 0);
                PostMessageW(window, g_controlMessage, RefreshDocument, 0);
                break;
            case WM_SHOWWINDOW:
                if (wp) {
                    PostMessageW(window, g_controlMessage, RefreshGroup, 0);
                } else {
                    KillTimer(window, kPreviewTimer);
                    side->preview.invalidate();
                }
                PostMessageW(window, g_controlMessage, RefreshColors, 0);
                break;
        }
    }
    return DefSubclassProc(window, message, wp, lp);
}

bool IsOwnNotepad4(HWND window) {
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid != GetCurrentProcessId()) return false;
    wchar_t buffer[24];
    const int length = GetClassNameW(window, buffer, ARRAYSIZE(buffer));
    const std::wstring_view name(buffer, length);
    return name == L"Notepad4" || name == L"Notepad4U" || name == L"Notepad4B" || name == L"Notepad4UB";
}

void AttachWindow(HWND window) {
    if (g_accepting.load() && IsOwnNotepad4(window) &&
        WindhawkUtils::SetWindowSubclassFromAnyThread(window, HostProc, 0)) {
        SendMessageW(window, g_controlMessage, Attach, 0);
    }
}

HWND WINAPI CreateWindowExHook(DWORD exStyle, LPCWSTR className, LPCWSTR windowName, DWORD style,
                               int x, int y, int width, int height, HWND parent, HMENU menu,
                               HINSTANCE instance, LPVOID param) {
    const auto window = g_createWindowEx(exStyle, className, windowName, style, x, y, width, height,
                                         parent, menu, instance, param);
    if (window && !(style & WS_CHILD)) {
        AttachWindow(window);
        if (auto* side = static_cast<Sidebar*>(GetPropW(window, kStateProperty)); side && !IsWindowVisible(window)) {
            const auto source = CurrentMember(GroupMembers(window));
            // 原版先显示主窗口，再读取命令行文件。推迟第一帧，沿用现有窗口的位置和布局。
            if (source && IsWindowVisible(source) && !IsIconic(source) && CanPark(source)) {
                side->openingCloaked = SetCloak(window, TRUE);
            }
        }
    }
    return window;
}

int WINAPI TranslateAcceleratorHook(HWND window, HACCEL accelerators, LPMSG message) {
    // Notepad4 在 DispatchMessage 前处理主窗口快捷键，可能因源码区未选中而禁用复制菜单。
    // 在原版加速键处理前，仅将预览区的标准复制/全选快捷键交给 RichEdit。
    if (g_accepting.load() && message && message->message == WM_KEYDOWN &&
        (GetKeyState(VK_CONTROL) & 0x8000) &&
        !(GetKeyState(VK_SHIFT) & 0x8000) && !(GetKeyState(VK_MENU) & 0x8000)) {
        if (auto* side = static_cast<Sidebar*>(GetPropW(window, kStateProperty))) {
            if (const auto preview = side->preview.focusedContent(); preview && message->hwnd == preview) {
                switch (message->wParam) {
                    case 'C':
                    case VK_INSERT:
                        SendMessageW(preview, WM_COPY, 0, 0);
                        return 1;
                    case 'A':
                        SendMessageW(preview, EM_SETSEL, 0, -1);
                        return 1;
                }
            }
        }
    }
    return g_translateAccelerator(window, accelerators, message);
}

BOOL WINAPI DestroyWindowHook(HWND window) {
    if (g_accepting.load() && GetVisibility(window) == Visibility::Current &&
        GetWindowThreadProcessId(window, nullptr) == GetCurrentThreadId() && ForegroundOwner() == window) {
        if (auto* side = static_cast<Sidebar*>(GetPropW(window, kStateProperty))) {
            // 原版已确认关闭。保留当前画面，等接续窗口完成重绘并接过前台焦点后再销毁。
            const auto members = GroupMembers(window);
            const auto next = NextParked(members);
            side->activateAfterClose = next && AllowSetForegroundWindow(next->pid) ? next->pid : 0;
            if (side->activateAfterClose && std::ranges::count(members, Visibility::Current, &Member::visibility) == 1) {
                SendMessageTimeoutW(next->window, g_controlMessage, SwitchBeforeClose, reinterpret_cast<LPARAM>(window),
                                    SMTO_ABORTIFHUNG | SMTO_ERRORONEXIT, 250, nullptr);
            }
        }
    }
    return g_destroyWindow(window);
}

} // namespace

BOOL Wh_ModInit() {
    wchar_t image[32768];
    const DWORD length = GetModuleFileNameW(nullptr, image, ARRAYSIZE(image));
    if (!length || length >= ARRAYSIZE(image) || !ReadIntegrity(GetCurrentProcess(), g_integrity)) return FALSE;
    g_imagePath.assign(image, length);
    g_controlMessage = RegisterWindowMessageW(L"Windhawk.Notepad4EmbeddedSidebar.Control");
    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    if (!g_controlMessage || !WindhawkUtils::SetFunctionHook(CreateWindowExW, CreateWindowExHook, &g_createWindowEx) ||
        !WindhawkUtils::SetFunctionHook(DestroyWindow, DestroyWindowHook, &g_destroyWindow) ||
        !WindhawkUtils::SetFunctionHook(TranslateAcceleratorW, TranslateAcceleratorHook, &g_translateAccelerator)) {
        return FALSE;
    }
    g_accepting.store(true);
    return TRUE;
}

void Wh_ModAfterInit() {
    EnumWindows([](HWND window, LPARAM) -> BOOL { AttachWindow(window); return TRUE; }, 0);
}

void Wh_ModBeforeUninit() {
    g_accepting.store(false);
}

void Wh_ModUninit() {
    EnumWindows([](HWND window, LPARAM) -> BOOL {
        if (IsOwnNotepad4(window)) {
            SendMessageW(window, g_controlMessage, Detach, 0);
            WindhawkUtils::RemoveWindowSubclassFromAnyThread(window, HostProc);
        }
        return TRUE;
    }, 0);
}

#line 1 "ui/tab_labels.cpp"
#line 2 "ui/tab_labels.cpp"
#line 1 "ui/document_title.h"


#include <initializer_list>
#include <string_view>

namespace sidebar {

inline bool drivePath(std::wstring_view path) {
    return path.size() >= 3 && ((path[0] >= L'A' && path[0] <= L'Z') || (path[0] >= L'a' && path[0] <= L'z')) &&
           path[1] == L':' && (path[2] == L'/' || path[2] == L'\\');
}

struct DocumentPath {
    std::wstring_view filename, directory;
};

inline DocumentPath splitDocumentPath(std::wstring_view document) {
    if (document.ends_with(L']')) {
        for (auto split = document.find(L" ["); split != document.npos; split = document.find(L" [", split + 2)) {
            const auto directory = document.substr(split + 2, document.size() - split - 3);
            if (drivePath(directory) || directory.starts_with(L"\\\\")) return {document.substr(0, split), directory};
        }
    }
    if (drivePath(document) || document.starts_with(L"\\\\")) {
        const auto split = document.find_last_of(L"/\\");
        return {document.substr(split + 1), document.substr(0, split == 2 ? 3 : split)};
    }
    return {document, {}};
}

struct DocumentTitle {
    std::wstring_view document, dirty, readOnly;
};

inline DocumentTitle splitDocumentTitle(std::wstring_view caption) {
    constexpr std::wstring_view app = L" - Notepad4";
    if (!caption.ends_with(app)) return {};
    caption.remove_suffix(app.size());
    DocumentTitle title;
    if (caption.starts_with(L"* ")) {
        title.dirty = caption.substr(0, 2);
        caption.remove_prefix(2);
    }
    for (const std::wstring_view suffix : {L" (只读文件)", L" (只读模式)", L" (Read Only File)", L" (Read Only Mode)"}) {
        if (caption.ends_with(suffix)) {
            title.readOnly = suffix;
            caption.remove_suffix(suffix.size());
            break;
        }
    }
    title.document = caption;
    return title;
}

} // namespace sidebar
#line 3 "ui/tab_labels.cpp"

#include <windows.h>

#include <algorithm>

namespace sidebar {
namespace {

bool equal(std::wstring_view lhs, std::wstring_view rhs) {
    return CompareStringOrdinal(lhs.data(), static_cast<int>(lhs.size()), rhs.data(), static_cast<int>(rhs.size()), TRUE) == CSTR_EQUAL;
}

std::vector<TextSpan> components(std::wstring_view directory) {
    constexpr std::wstring_view separators = L"/\\";
    std::vector<TextSpan> parts;
    for (auto start = directory.find_first_not_of(separators); start != directory.npos;) {
        const auto end = directory.find_first_of(separators, start);
        parts.push_back({start, std::min(end, directory.size()) - start});
        start = end == directory.npos ? directory.npos : directory.find_first_not_of(separators, end);
    }
    return parts;
}

void markDifferences(std::wstring_view directory, std::span<const TextSpan> parts,
                     std::wstring_view peerDirectory, std::span<const TextSpan> peer, std::vector<bool>& different) {
    const auto match = [&](std::size_t left, std::size_t right) {
        return equal(directory.substr(parts[left].start, parts[left].length),
                     peerDirectory.substr(peer[right].start, peer[right].length));
    };
    std::size_t first = 0, end = parts.size(), peerEnd = peer.size();
    while (first < end && first < peerEnd && match(first, first)) ++first;
    while (first < end && first < peerEnd && match(end - 1, peerEnd - 1)) { --end; --peerEnd; }
    for (auto i = first; i < end; ++i) {
        if (i >= peerEnd || !match(i, i)) different[i] = true;
    }
}

} // namespace

std::vector<TabLabel> tabLabels(std::span<const Tab> tabs) {
    struct PathParts { std::wstring_view file; std::vector<TextSpan> folders; };
    std::vector<TabLabel> labels;
    std::vector<PathParts> paths;
    labels.reserve(tabs.size());
    paths.reserve(tabs.size());
    for (const auto& tab : tabs) {
        const auto title = splitDocumentTitle(tab.title);
        const auto path = splitDocumentPath(title.document);
        auto& label = labels.emplace_back();
        paths.push_back({path.filename, components(path.directory)});
        if (path.filename.empty()) {
            label.name = tab.label.empty() ? tab.title : tab.label;
            continue;
        }
        label.name = title.dirty;
        label.name += path.filename;
        label.name += title.readOnly;
        if (tab.label.size() > tab.title.size() && tab.label.starts_with(tab.title)) label.name += tab.label.substr(tab.title.size());
        label.directory = path.directory;
    }
    for (std::size_t i = 0; i < labels.size(); ++i) {
        const auto& path = paths[i];
        if (path.folders.empty()) continue;
        std::vector<bool> different(path.folders.size());
        for (std::size_t j = 0; j < labels.size(); ++j) {
            if (i == j || paths[j].folders.empty() || !equal(path.file, paths[j].file) ||
                equal(labels[i].directory, labels[j].directory)) continue;
            markDifferences(labels[i].directory, path.folders, labels[j].directory, paths[j].folders, different);
        }
        for (std::size_t n = 0; n < path.folders.size(); ++n) {
            if (different[n]) labels[i].differences.push_back(path.folders[n]);
        }
    }
    return labels;
}

} // namespace sidebar
#line 1294 "notepad4-embedded-sidebar.wh.cpp"
#line 1 "ui/tab_list.cpp"
#line 2 "ui/tab_list.cpp"

#include <commctrl.h>
#include <uxtheme.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace sidebar {
namespace {
using Microsoft::WRL::ComPtr;

constexpr UINT_PTR tabSubclass = 1;

void configureTabWrapping(IDWriteFactory& writer, IDWriteTextFormat& format, bool fullPaths) {
    DWRITE_TRIMMING trimming{};
    ComPtr<IDWriteInlineObject> ellipsis;
    if (fullPaths) {
        format.SetWordWrapping(DWRITE_WORD_WRAPPING_EMERGENCY_BREAK);
    } else {
        format.SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        trimming.granularity = DWRITE_TRIMMING_GRANULARITY_CHARACTER;
        writer.CreateEllipsisTrimmingSign(&format, ellipsis.GetAddressOf());
    }
    format.SetTrimming(&trimming, ellipsis.Get());
}

ComPtr<IDWriteTextLayout> createTabLayout(IDWriteFactory& writer, IDWriteTextFormat& format,
                                        std::wstring_view text, float width) {
    ComPtr<IDWriteTextLayout> layout;
    if (!text.empty()) {
        writer.CreateTextLayout(text.data(), static_cast<UINT32>(text.size()), &format, width,
                                std::numeric_limits<float>::max(), layout.GetAddressOf());
    }
    return layout;
}

D2D1_COLOR_F paintColor(Color color) {
    return D2D1::ColorF(color.red / 255.0f, color.green / 255.0f, color.blue / 255.0f);
}

void fillTabRect(HDC dc, const RECT& rect, Color color) {
    SetDCBrushColor(dc, color.value());
    FillRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}

TOOLINFOW tabTool(HWND owner, HWND button) {
    TOOLINFOW info{};
    info.cbSize = sizeof(info);
    info.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    info.hwnd = owner;
    info.uId = reinterpret_cast<UINT_PTR>(button);
    info.lpszText = LPSTR_TEXTCALLBACKW;
    return info;
}

LPARAM tabClick(HWND control, LPARAM position) {
    POINT screen{GET_X_LPARAM(position), GET_Y_LPARAM(position)};
    ClientToScreen(control, &screen);
    const auto time = static_cast<DWORD>(GetMessageTime());
    return static_cast<LPARAM>((static_cast<UINT_PTR>(time) << 32) |
                              static_cast<DWORD>(MAKELONG(screen.x, screen.y)));
}
} // namespace

TabList::~TabList() {
    if (window_) DestroyWindow(window_);
}

HWND TabList::create(HWND parent, UINT id) {
    if (window_) return window_;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(writer_.ReleaseAndGetAddressOf()))) ||
        FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, painter_.ReleaseAndGetAddressOf()))) return nullptr;
    const auto instance = GetModuleHandleW(nullptr);
    const auto window = CreateWindowExW(WS_EX_CONTROLPARENT, WC_STATICW, L"文档标签",
                           WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_VSCROLL | SS_NOTIFY, 0, 0, 0, 0, parent,
                           reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)), instance, nullptr);
    if (!window) return nullptr;
    if (!SetWindowSubclass(window, windowProcedure, tabSubclass, reinterpret_cast<DWORD_PTR>(this))) {
        DestroyWindow(window);
        return nullptr;
    }
    window_ = window;
    newButton_ = CreateWindowExW(0, WC_BUTTONW, L"新建空白文档", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                0, 0, 0, 0, window, nullptr, instance, nullptr);
    if (!newButton_ || !SetWindowSubclass(newButton_, buttonProcedure, tabSubclass, reinterpret_cast<DWORD_PTR>(this))) {
        DestroyWindow(window);
        return nullptr;
    }
    closeButton_ = CreateWindowExW(0, WC_BUTTONW, L"关闭文档", WS_CHILD | BS_OWNERDRAW,
                                  0, 0, 0, 0, window, nullptr, instance, nullptr);
    if (closeButton_ && !SetWindowSubclass(closeButton_, buttonProcedure, tabSubclass, reinterpret_cast<DWORD_PTR>(this))) {
        DestroyWindow(std::exchange(closeButton_, nullptr));
    }
    const INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_BAR_CLASSES};
    InitCommonControlsEx(&controls);
    tooltip_ = CreateWindowExW(WS_EX_TOOLWINDOW, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_NOPREFIX,
        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, window, nullptr, instance, nullptr);
    if (tooltip_) {
        auto tip = tabTool(window_, newButton_);
        SendMessageW(tooltip_, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tip));
    }
    SetWindowTheme(window, appearance_ == Appearance::Dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    return window;
}

void TabList::setFont(const LOGFONTW& font, UINT dpi) {
    if (!window_ || !dpi) return;
    const float height = static_cast<float>(std::max<LONG>(1, std::abs(font.lfHeight)));
    ComPtr<IDWriteTextFormat> format;
    if (FAILED(writer_->CreateTextFormat(font.lfFaceName, nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, height, L"",
                                         format.GetAddressOf()))) return;
    configureTabWrapping(*writer_.Get(), *format.Get(), fullPaths_);
    format_ = std::move(format);
    padX_ = MulDiv(7, dpi, USER_DEFAULT_SCREEN_DPI);
    padY_ = MulDiv(5, dpi, USER_DEFAULT_SCREEN_DPI);
    gap_ = MulDiv(2, dpi, USER_DEFAULT_SCREEN_DPI);
    lineStep_ = MulDiv(18, dpi, USER_DEFAULT_SCREEN_DPI);
    if (tooltip_) SendMessageW(tooltip_, TTM_SETMAXTIPWIDTH, 0, MulDiv(600, dpi, USER_DEFAULT_SCREEN_DPI));
    layout(scrollAnchor());
}

void TabList::setAppearance(Appearance appearance) {
    if (appearance_ == appearance) return;
    appearance_ = appearance;
    if (window_) {
        SetWindowTheme(window_, appearance_ == Appearance::Dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
        RedrawWindow(window_, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
    }
}

void TabList::setFullPaths(bool fullPaths) {
    if (fullPaths_ == fullPaths) return;
    fullPaths_ = fullPaths;
    if (format_) {
        configureTabWrapping(*writer_.Get(), *format_.Get(), fullPaths_);
        layout(scrollAnchor());
    }
}

void TabList::update(std::vector<Tab> tabs, std::uint64_t active) {
    if (!window_) return;
    const bool changed = tabs_ != tabs;
    if (!changed && active_ == active) return;
    if (changed) {
        const auto anchor = scrollAnchor();
        if (tooltip_) SendMessageW(tooltip_, TTM_POP, 0, 0);
        auto labels = tabLabels(tabs);
        bool reuseRows = rows_.size() == tabs.size();
        while (rows_.size() > tabs.size()) {
            if (const auto button = rows_.back().button) {
                if (tooltip_) {
                    auto tip = tabTool(window_, button);
                    SendMessageW(tooltip_, TTM_DELTOOLW, 0, reinterpret_cast<LPARAM>(&tip));
                }
                DestroyWindow(button);
            }
            rows_.pop_back();
        }
        for (std::size_t i = 0; i < tabs.size(); ++i) {
            if (i == rows_.size()) rows_.emplace_back();
            auto& row = rows_[i];
            const auto& label = tabs[i].label.empty() ? tabs[i].title : tabs[i].label;
            if (!row.button) {
                reuseRows = false;
                row.button = CreateWindowExW(0, WC_BUTTONW, label.c_str(),
                    WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW | BS_NOTIFY, 0, 0, 0, 0, window_,
                    reinterpret_cast<HMENU>(i + 1), nullptr, nullptr);
                if (row.button && !SetWindowSubclass(row.button, buttonProcedure, tabSubclass,
                                                     reinterpret_cast<DWORD_PTR>(this))) {
                    DestroyWindow(std::exchange(row.button, nullptr));
                }
                if (row.button && tooltip_) {
                    auto tip = tabTool(window_, row.button);
                    SendMessageW(tooltip_, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tip));
                }
            } else if (tabs_[i] != tabs[i]) {
                SetWindowTextW(row.button, label.c_str());
            }
            // 同名文件增删时，其他行的路径差异标记也可能变化。
            if (row.label != labels[i]) {
                row.label = std::move(labels[i]);
                row.name.Reset();
                row.directory.Reset();
            }
        }
        tabs_ = std::move(tabs);
        layout(anchor, reuseRows);
    }
    const bool selectionChanged = active_ != active;
    active_ = active;
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const auto button = rows_[i].button;
        if (!button) continue;
        const auto style = GetWindowLongPtrW(button, GWL_STYLE);
        const bool selected = tabs_[i].key == active_;
        const auto next = selected ? style | WS_TABSTOP : style & ~static_cast<LONG_PTR>(WS_TABSTOP);
        if (next != style) SetWindowLongPtrW(button, GWL_STYLE, next);
        if (selected && selectionChanged) reveal(rows_[i]);
        if (next != style) InvalidateRect(button, nullptr, FALSE);
    }
}

TabList::ScrollAnchor TabList::scrollAnchor() const {
    const auto row = std::ranges::find_if(rows_, [&](const Row& item) { return item.top + item.height > scroll_; });
    if (row == rows_.end()) return {};
    return {tabs_[row - rows_.begin()].key, scroll_ - row->top};
}

void TabList::layout(ScrollAnchor anchor, bool reuseRows) {
    if (!window_ || !format_) return;
    RECT client{};
    GetClientRect(window_, &client);
    reuseRows = reuseRows && width_ == client.right;
    width_ = client.right;
    if (width_ <= 0) return;
    const int closeSpace = closeButton_ ? lineStep_ + gap_ : 0;
    const auto available = static_cast<float>(std::max(1, width_ - 2 * padX_ - closeSpace));
    const auto height = [](IDWriteTextLayout* layout) {
        DWRITE_TEXT_METRICS metrics{};
        return layout && SUCCEEDED(layout->GetMetrics(&metrics)) ? static_cast<int>(std::ceil(metrics.height)) : 0;
    };
    bool reposition = !reuseRows;
    totalHeight_ = 0;
    for (auto& row : rows_) {
        row.top = totalHeight_;
        if (reuseRows && row.name && (row.label.directory.empty() || row.directory)) {
            totalHeight_ += row.height;
            continue;
        }
        row.name = createTabLayout(*writer_.Get(), *format_.Get(), row.label.name, available);
        if (row.name) {
            row.name->SetFontWeight(DWRITE_FONT_WEIGHT_SEMI_BOLD, {0, static_cast<UINT32>(row.label.name.size())});
        }
        row.directory = createTabLayout(*writer_.Get(), *format_.Get(), row.label.directory, available);
        if (row.directory) {
            for (const auto range : row.label.differences) {
                row.directory->SetFontWeight(DWRITE_FONT_WEIGHT_BOLD, {static_cast<UINT32>(range.start), static_cast<UINT32>(range.length)});
            }
        }
        const int oldHeight = row.height;
        row.nameHeight = std::max(lineStep_, height(row.name.Get()));
        row.height = row.nameHeight + 2 * padY_ + 1;
        if (row.directory) row.height += gap_ + height(row.directory.Get());
        if (row.height != oldHeight) reposition = true;
        if (!reposition && row.button) InvalidateRect(row.button, nullptr, FALSE);
        totalHeight_ += row.height;
    }
    int scroll = scroll_;
    const auto found = std::ranges::find(tabs_, anchor.key, &Tab::key);
    if (found != tabs_.end()) {
        const auto& row = rows_[found - tabs_.begin()];
        scroll = row.top + std::min(anchor.offset, std::max(0, row.height - 1));
    }
    if (reposition || scroll != scroll_ || closeKey_) {
        scrollTo(scroll, true);
    }
}

int TabList::viewHeight() const {
    RECT client{};
    GetClientRect(window_, &client);
    return std::max(0, static_cast<int>(client.bottom) - newButtonHeight());
}

void TabList::scrollTo(int position, bool relayout) {
    RECT client{};
    GetClientRect(window_, &client);
    const int buttonHeight = std::min(newButtonHeight(), static_cast<int>(client.bottom));
    const int height = client.bottom - buttonHeight;
    const int previous = scroll_;
    scroll_ = std::clamp(position, 0, std::max(0, totalHeight_ - std::max(1, height)));
    if (!relayout && previous == scroll_) return;
    SCROLLINFO info{sizeof(info), SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL,
                    0, std::max(totalHeight_ - 1, 0), static_cast<UINT>(height), scroll_, 0};
    SetScrollInfo(window_, SB_VERT, &info, TRUE);
    // 只滚动标签区域。先移开悬浮关闭按钮，底部的新建按钮保持原位。
    const bool updateClose = closeKey_ && GetCapture() != closeButton_;
    if (updateClose) hideCloseButton();
    const int delta = previous - scroll_;
    RECT area{0, 0, client.right, height};
    const bool shifted = !relayout && !closeKey_ && std::abs(delta) < height &&
        ScrollWindowEx(window_, 0, delta, &area, &area, nullptr, nullptr, SW_SCROLLCHILDREN | SW_INVALIDATE) != ERROR;
    const auto [first, last] = std::minmax(previous, scroll_);
    auto placement = rows_.empty() ? nullptr : BeginDeferWindowPos(static_cast<int>(rows_.size()));
    for (const auto& row : rows_) {
        if (!placement) break;
        if (!row.button) continue;
        // 仅重排穿过视口边缘的按钮。完整可见的行已随像素一起移动。
        if (shifted && (row.top + row.height <= first || row.top >= last + height ||
                        (row.top >= last && row.top + row.height <= first + height))) continue;
        // 将原生按钮限定在视口内，超长标签的剩余位置由像素滚动控制。
        const int top = std::clamp(row.top - scroll_, 0, height);
        const int bottom = std::clamp(row.top + row.height - scroll_, 0, height);
        placement = DeferWindowPos(placement, row.button, nullptr, 0, top, width_, bottom - top,
                                   SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOCOPYBITS);
    }
    if (placement) EndDeferWindowPos(placement);
    if (newButton_ && relayout) {
        SetWindowPos(newButton_, nullptr, 0, std::min(totalHeight_, height), client.right, buttonHeight,
                     SWP_NOACTIVATE | SWP_NOZORDER);
    }
    if (updateClose) updateCloseButton();
    if (!shifted) RedrawWindow(window_, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

void TabList::reveal(const Row& row) {
    const int visible = viewHeight();
    if (row.top + row.height <= scroll_ || row.top >= scroll_ + visible) scrollTo(row.top);
    else if (row.height <= visible && row.top < scroll_) scrollTo(row.top);
    else if (row.height <= visible && row.top + row.height > scroll_ + visible) scrollTo(row.top + row.height - visible);
}

void TabList::hideCloseButton() {
    if (!closeKey_) return;
    closeKey_ = 0;
    ShowWindow(closeButton_, SW_HIDE);
}

void TabList::updateCloseButton() {
    if (!closeButton_ || GetCapture() == closeButton_) return;
    POINT cursor{};
    const auto hit = GetCursorPos(&cursor) ? WindowFromPoint(cursor) : nullptr;
    if (hit == closeButton_) return;
    const int i = index(hit);
    if (i < 0 || static_cast<std::size_t>(i) >= tabs_.size()) {
        hideCloseButton();
        return;
    }
    if (closeKey_ == tabs_[i].key) return;
    RECT row{};
    GetWindowRect(hit, &row);
    MapWindowPoints(nullptr, window_, reinterpret_cast<POINT*>(&row), 2);
    const int size = std::min(lineStep_, static_cast<int>(row.bottom - row.top));
    if (size < lineStep_ / 2) {
        hideCloseButton();
        return;
    }
    closeKey_ = tabs_[i].key;
    SetWindowPos(closeButton_, HWND_TOP, row.right - padX_ - size, (row.top + row.bottom - size) / 2,
                 size, size, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void TabList::drawActionButton(const DRAWITEMSTRUCT& item) const {
    const auto colors = palette(appearance_);
    const auto dc = item.hDC;
    const auto& rect = item.rcItem;
    const bool newDocument = item.hwndItem == newButton_;
    const auto background = newDocument ? colors.surface : colors.code;
    fillTabRect(dc, rect, (item.itemState & ODS_SELECTED) ? colors.selection : background);
    const int x = (rect.left + rect.right) / 2;
    const int y = (rect.top + rect.bottom) / 2;
    const int radius = (rect.bottom - rect.top) / 4;
    const auto pen = CreatePen(PS_SOLID, std::max(1, lineStep_ / 12), colors.text.value());
    if (!pen) return;
    const auto previous = SelectObject(dc, pen);
    if (newDocument) {
        MoveToEx(dc, x - radius, y, nullptr);
        LineTo(dc, x + radius + 1, y);
        MoveToEx(dc, x, y - radius, nullptr);
        LineTo(dc, x, y + radius + 1);
    } else {
        MoveToEx(dc, x - radius, y - radius, nullptr);
        LineTo(dc, x + radius + 1, y + radius + 1);
        MoveToEx(dc, x - radius, y + radius, nullptr);
        LineTo(dc, x + radius + 1, y - radius - 1);
    }
    SelectObject(dc, previous);
    DeleteObject(pen);
    if (newDocument && (item.itemState & (ODS_FOCUS | ODS_NOFOCUSRECT)) == ODS_FOCUS) {
        auto focus = rect;
        InflateRect(&focus, -gap_, -gap_);
        if (!IsRectEmpty(&focus)) DrawFocusRect(dc, &focus);
    }
}

bool TabList::prepareTarget() {
    if (target_) return true;
    const auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96.0f, 96.0f);
    const bool ready = SUCCEEDED(painter_->CreateDCRenderTarget(&properties, target_.GetAddressOf())) &&
           SUCCEEDED(target_->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), text_.ReleaseAndGetAddressOf())) &&
           SUCCEEDED(target_->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), directory_.ReleaseAndGetAddressOf())) &&
           SUCCEEDED(target_->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), difference_.ReleaseAndGetAddressOf()));
    if (!ready) target_.Reset();
    return ready;
}

void TabList::draw(const DRAWITEMSTRUCT& item) {
    const auto i = index(item.hwndItem);
    if (i < 0 || static_cast<std::size_t>(i) >= tabs_.size()) return;
    const auto& row = rows_[i];
    const auto colors = palette(appearance_);
    const auto bg = tabs_[i].key == active_ ? colors.selection : colors.canvas;
    const auto dc = item.hDC;
    fillTabRect(dc, item.rcItem, bg);
    const int clippedTop = std::max(0, scroll_ - row.top);
    RECT clip{}, painted{};
    GetClipBox(dc, &clip);
    if (IntersectRect(&painted, &clip, &item.rcItem) && row.name && prepareTarget() &&
        SUCCEEDED(target_->BindDC(dc, &painted))) {
        text_->SetColor(paintColor(colors.text));
        directory_->SetColor(paintColor(colors.secondary));
        difference_->SetColor(paintColor(colors.link));
        const float x = static_cast<float>(item.rcItem.left + padX_ - painted.left);
        const float y = static_cast<float>(item.rcItem.top + padY_ - clippedTop - painted.top);
        target_->BeginDraw();
        target_->Clear(paintColor(bg));
        target_->DrawTextLayout({x, y}, row.name.Get(), text_.Get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
        if (row.directory) {
            for (const auto range : row.label.differences) {
                row.directory->SetDrawingEffect(difference_.Get(), {static_cast<UINT32>(range.start), static_cast<UINT32>(range.length)});
            }
            target_->DrawTextLayout({x, y + row.nameHeight + gap_}, row.directory.Get(), directory_.Get(),
                                    D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
        }
        if (FAILED(target_->EndDraw())) target_.Reset();
    }
    if (static_cast<std::size_t>(i) + 1 < rows_.size() &&
        clippedTop + item.rcItem.bottom - item.rcItem.top >= row.height) {
        const RECT divider{item.rcItem.left, item.rcItem.bottom - 1, item.rcItem.right, item.rcItem.bottom};
        fillTabRect(dc, divider, colors.border);
    }
    if ((item.itemState & (ODS_FOCUS | ODS_NOFOCUSRECT)) == ODS_FOCUS) {
        auto rect = item.rcItem;
        InflateRect(&rect, -gap_, -gap_);
        if (!IsRectEmpty(&rect)) DrawFocusRect(dc, &rect);
    }
}

int TabList::index(HWND button) const {
    if (!button || GetParent(button) != window_) return -1;
    const int i = GetDlgCtrlID(button) - 1;
    return i >= 0 && static_cast<std::size_t>(i) < rows_.size() && rows_[i].button == button ? i : -1;
}

void TabList::activate(int i, LPARAM click) const {
    if (i >= 0 && static_cast<std::size_t>(i) < tabs_.size()) {
        PostMessageW(GetParent(window_), tabActivateMessage, static_cast<WPARAM>(tabs_[i].key), click);
    }
}

bool TabList::continueTabClick(LPARAM click) const {
    const auto host = GetAncestor(window_, GA_ROOT);
    const auto previous = reinterpret_cast<LPARAM>(RemovePropW(host, tabClickProperty));
    if (!previous) return false;
    const DWORD time = static_cast<UINT_PTR>(click) >> 32;
    const DWORD previousTime = static_cast<UINT_PTR>(previous) >> 32;
    if (time - previousTime > GetDoubleClickTime() ||
        std::abs(GET_X_LPARAM(click) - GET_X_LPARAM(previous)) > GetSystemMetrics(SM_CXDOUBLECLK) / 2 ||
        std::abs(GET_Y_LPARAM(click) - GET_Y_LPARAM(previous)) > GetSystemMetrics(SM_CYDOUBLECLK) / 2) return false;
    PostMessageW(GetParent(window_), tabOpenFolderMessage, reinterpret_cast<WPARAM>(host), 0);
    return true;
}

LRESULT CALLBACK TabList::windowProcedure(HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
    const auto self = reinterpret_cast<TabList*>(data);
    if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(window, windowProcedure, id);
        self->window_ = nullptr;
        self->newButton_ = nullptr;
        self->rows_.clear();
        self->tabs_.clear();
        self->active_ = 0;
        self->scroll_ = self->width_ = self->totalHeight_ = self->wheelRemainder_ = 0;
        self->format_.Reset();
        return DefSubclassProc(window, message, w, l);
    }
    return self->message(message, w, l);
}

LRESULT CALLBACK TabList::buttonProcedure(HWND button, UINT message, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
    const auto self = reinterpret_cast<TabList*>(data);
    if (message == WM_ERASEBKGND) return TRUE;
    if (message == WM_LBUTTONDOWN) {
        const auto click = tabClick(button, l);
        if (self->continueTabClick(click)) return 0;
        if (button != self->newButton_ && button != self->closeButton_) self->mouseDown_ = click;
    }
    if (button == self->newButton_) {
        if (message == WM_NCDESTROY) RemoveWindowSubclass(button, buttonProcedure, id);
        return DefSubclassProc(button, message, w, l);
    }
    if (message == WM_MOUSEMOVE) {
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, button, 0};
        TrackMouseEvent(&track);
        self->updateCloseButton();
    } else if (message == WM_MOUSELEAVE) {
        self->updateCloseButton();
    }
    if (button == self->closeButton_) {
        if (message == WM_NCDESTROY) {
            self->closeButton_ = nullptr;
            self->closeKey_ = 0;
            RemoveWindowSubclass(button, buttonProcedure, id);
        }
        const auto result = DefSubclassProc(button, message, w, l);
        if (message == WM_LBUTTONUP || message == WM_CANCELMODE) self->updateCloseButton();
        return result;
    }
    if (message == WM_LBUTTONDBLCLK) {
        const int i = self->index(button);
        if (i >= 0) PostMessageW(GetParent(self->window_), tabOpenFolderMessage, static_cast<WPARAM>(self->tabs_[i].key), 0);
        return 0;
    }
    if (message == WM_LBUTTONUP) {
        self->mouseClick_ = std::exchange(self->mouseDown_, 0);
        const auto result = DefSubclassProc(button, message, w, l);
        self->mouseClick_ = 0;
        return result;
    }
    if (message == WM_CAPTURECHANGED || message == WM_CANCELMODE) self->mouseDown_ = 0;
    if (message == WM_GETDLGCODE) {
        const auto code = DefSubclassProc(button, message, w, l) | DLGC_WANTARROWS;
        return w == VK_RETURN ? code | DLGC_WANTMESSAGE : code;
    }
    if (message == WM_KEYDOWN) {
        const int i = self->index(button);
        const int last = static_cast<int>(self->rows_.size()) - 1;
        if (i < 0) return DefSubclassProc(button, message, w, l);
        switch (w) {
        case VK_UP: SetFocus(self->rows_[std::max(0, i - 1)].button); return 0;
        case VK_DOWN: SetFocus(self->rows_[std::min(i + 1, last)].button); return 0;
        case VK_HOME: SetFocus(self->rows_.front().button); return 0;
        case VK_END: SetFocus(self->rows_.back().button); return 0;
        case VK_PRIOR: self->scrollTo(self->scroll_ - self->viewHeight()); return 0;
        case VK_NEXT: self->scrollTo(self->scroll_ + self->viewHeight()); return 0;
        case VK_RETURN: self->activate(i); return 0;
        }
    }
    if (message == WM_NCDESTROY) RemoveWindowSubclass(button, buttonProcedure, id);
    return DefSubclassProc(button, message, w, l);
}

LRESULT TabList::message(UINT message, WPARAM w, LPARAM l) {
    switch (message) {
    case WM_DESTROY:
        if (tooltip_) DestroyWindow(std::exchange(tooltip_, nullptr));
        break;
    case WM_SIZE: {
        RECT client{};
        GetClientRect(window_, &client);
        if (client.right != width_) layout(scrollAnchor());
        else scrollTo(scroll_, true);
        return 0;
    }
    case WM_ERASEBKGND: return TRUE;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        const auto dc = BeginPaint(window_, &paint);
        fillTabRect(dc, paint.rcPaint, palette(appearance_).canvas);
        EndPaint(window_, &paint);
        return 0;
    }
    case WM_PRINTCLIENT: {
        RECT client{};
        GetClientRect(window_, &client);
        fillTabRect(reinterpret_cast<HDC>(w), client, palette(appearance_).canvas);
        return 0;
    }
    case WM_DRAWITEM: {
        const auto& item = *reinterpret_cast<const DRAWITEMSTRUCT*>(l);
        if (item.hwndItem == closeButton_ || item.hwndItem == newButton_) drawActionButton(item);
        else draw(item);
        return TRUE;
    }
    case WM_NOTIFY: {
        auto* tip = reinterpret_cast<NMTTDISPINFOW*>(l);
        if (tip->hdr.hwndFrom != tooltip_) break;
        if (tip->hdr.code == TTN_GETDISPINFOW) {
            const auto button = reinterpret_cast<HWND>(tip->hdr.idFrom);
            if (button == newButton_) {
                GetWindowTextW(newButton_, tip->szText, ARRAYSIZE(tip->szText));
                tip->lpszText = tip->szText;
                return 0;
            }
            const int i = index(button);
            if (i >= 0 && static_cast<std::size_t>(i) < tabs_.size()) tip->lpszText = tabs_[i].title.data();
            return 0;
        }
        if (tip->hdr.code == TTN_SHOW && closeKey_) {
            RECT tooltip{}, button{}, overlap{};
            if (GetWindowRect(tooltip_, &tooltip) && GetWindowRect(closeButton_, &button) &&
                IntersectRect(&overlap, &tooltip, &button)) {
                const LONG height = tooltip.bottom - tooltip.top;
                LONG top = button.bottom + gap_;
                MONITORINFO monitor{sizeof(monitor)};
                if (GetMonitorInfoW(MonitorFromRect(&button, MONITOR_DEFAULTTONEAREST), &monitor) &&
                    top + height > monitor.rcWork.bottom) top = button.top - gap_ - height;
                return SetWindowPos(tooltip_, nullptr, tooltip.left, top, 0, 0,
                                    SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
        }
        break;
    }
    case WM_LBUTTONDOWN:
        if (continueTabClick(tabClick(window_, l))) return 0;
        break;
    case WM_LBUTTONDBLCLK:
        if (GET_Y_LPARAM(l) >= totalHeight_ + newButtonHeight()) {
            PostMessageW(GetParent(window_), tabNewMessage, 0, 0);
        }
        return 0;
    case WM_COMMAND: {
        const auto button = reinterpret_cast<HWND>(l);
        if (button && button == newButton_) {
            if (HIWORD(w) == BN_CLICKED) PostMessageW(GetParent(window_), tabNewMessage, 0, 0);
            return 0;
        }
        if (button && button == closeButton_) {
            if (HIWORD(w) == BN_CLICKED && closeKey_) {
                PostMessageW(GetParent(window_), tabCloseMessage, static_cast<WPARAM>(closeKey_), 0);
            }
            return 0;
        }
        const int i = index(button);
        if (i < 0) break;
        if (HIWORD(w) == BN_CLICKED) activate(i, mouseClick_);
        if (HIWORD(w) == BN_SETFOCUS) reveal(rows_[i]);
        return 0;
    }
    case WM_MOUSEWHEEL: {
        UINT lines = 3;
        SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
        wheelRemainder_ += GET_WHEEL_DELTA_WPARAM(w);
        const int step = lines == WHEEL_PAGESCROLL ? viewHeight() : static_cast<int>(lines) * lineStep_;
        const int change = wheelRemainder_ / WHEEL_DELTA;
        wheelRemainder_ %= WHEEL_DELTA;
        if (change) scrollTo(scroll_ - change * step);
        return 0;
    }
    case WM_VSCROLL: {
        int position = scroll_;
        switch (LOWORD(w)) {
        case SB_LINEUP: position -= lineStep_; break;
        case SB_LINEDOWN: position += lineStep_; break;
        case SB_PAGEUP: position -= viewHeight(); break;
        case SB_PAGEDOWN: position += viewHeight(); break;
        case SB_TOP: position = 0; break;
        case SB_BOTTOM: position = totalHeight_; break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: {
            SCROLLINFO info{};
            info.cbSize = sizeof(info);
            info.fMask = SIF_TRACKPOS;
            if (GetScrollInfo(window_, SB_VERT, &info)) position = info.nTrackPos;
            break;
        }
        }
        if (position != scroll_) scrollTo(position);
        return 0;
    }
    }
    return DefSubclassProc(window_, message, w, l);
}

} // namespace sidebar
#line 1295 "notepad4-embedded-sidebar.wh.cpp"
#line 1 "ui/markdown_preview.cpp"
#line 2 "ui/markdown_preview.cpp"

#include <cguid.h>
#include <commctrl.h>
#include <ole2.h>
#include <richedit.h>
#include <richole.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <tom.h>
#include <oleauto.h>
#include <uxtheme.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstring>
#include <new>
#include <system_error>
#include <utility>

namespace sidebar {
namespace {

constexpr UINT_PTR previewSubclass = 1;
constexpr UINT_PTR previewContentSubclass = 1;
constexpr UINT sciGetLength = 2006;

// 与 Markdown 渲染器使用同一标题规范化规则。
std::wstring headingId(std::wstring_view title);

Microsoft::WRL::ComPtr<ITextDocument> previewTextDocument(HWND content) {
    Microsoft::WRL::ComPtr<IRichEditOle> ole;
    Microsoft::WRL::ComPtr<ITextDocument> document;
    if (SendMessageW(content, EM_GETOLEINTERFACE, 0, reinterpret_cast<LPARAM>(ole.GetAddressOf())) && ole) {
        // Microsoft TOM IID_ITextDocument；旧版 MinGW 的 tom.h 缺少 __mingw_uuidof 特化。
        constexpr IID textDocumentIid{0x8CC497C0, 0xA1DF, 0x11CE,
                                      {0x80, 0x98, 0x00, 0xAA, 0x00, 0x47, 0xBE, 0x5D}};
        ole->QueryInterface(textDocumentIid, reinterpret_cast<void**>(document.GetAddressOf()));
    }
    return document;
}

std::wstring percentDecoded(std::wstring_view value) {
    // 只解码有效的 UTF-8 百分号序列，保留原始 Unicode 和无效转义。
    std::wstring decoded;
    auto hex = [](wchar_t c) -> int {
        if (c >= L'0' && c <= L'9') return c - L'0';
        if (c >= L'a' && c <= L'f') return c - L'a' + 10;
        if (c >= L'A' && c <= L'F') return c - L'A' + 10;
        return -1;
    };
    for (std::size_t i = 0; i < value.size();) {
        const auto begin = i;
        std::string bytes;
        while (i + 2 < value.size() && value[i] == L'%' && hex(value[i+1]) >= 0 && hex(value[i+2]) >= 0) {
            bytes += static_cast<char>(hex(value[i+1]) * 16 + hex(value[i+2]));
            i += 3;
        }
        if (bytes.empty()) {
            decoded += value[i++];
            continue;
        }
        const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
        if (!size) decoded += value.substr(begin, i - begin);
        else {
            std::wstring units(size, L'\0');
            MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), static_cast<int>(bytes.size()), units.data(), size);
            decoded += units;
        }
    }
    return decoded;
}

bool safeLinkText(std::wstring_view text) {
    return !text.empty() && std::none_of(text.begin(), text.end(), [](wchar_t c) { return c < 32 || c == 127; });
}

bool linkStartsWith(std::wstring_view text, std::wstring_view prefix) {
    return text.size() >= prefix.size() &&
        CompareStringOrdinal(text.data(), static_cast<int>(prefix.size()), prefix.data(),
                             static_cast<int>(prefix.size()), TRUE) == CSTR_EQUAL;
}

LRESULT CALLBACK previewContentProcedure(HWND window, UINT message, WPARAM wp, LPARAM lp,
                                         UINT_PTR id, DWORD_PTR) {
    if (message == WM_CONTEXTMENU) {
        SetFocus(window);
        CHARRANGE selection{};
        SendMessageW(window, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&selection));
        if (const auto menu = CreatePopupMenu()) {
            constexpr UINT copy = 1, selectAll = 2;
            AppendMenuW(menu, MF_STRING | (selection.cpMin == selection.cpMax ? MF_GRAYED : MF_ENABLED),
                        copy, L"复制(&C)\tCtrl+C");
            AppendMenuW(menu, MF_STRING, selectAll, L"全选(&A)\tCtrl+A");
            POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            if (lp == -1) {
                RECT bounds{};
                GetClientRect(window, &bounds);
                point = {bounds.right / 2, bounds.bottom / 2};
                ClientToScreen(window, &point);
            }
            const auto command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
                                                point.x, point.y, 0, window, nullptr);
            DestroyMenu(menu);
            if (command == copy) SendMessageW(window, WM_COPY, 0, 0);
            else if (command == selectAll) SendMessageW(window, EM_SETSEL, 0, -1);
            return 0;
        }
    } else if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(window, previewContentProcedure, id);
    }
    return DefSubclassProc(window, message, wp, lp);
}

// Rich Edit 为旧渲染器生成的 EMF 建立内存存储，仅接受图元文件对象。
class PictureStorage final : public IRichEditOleCallback {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** result) noexcept override {
        if (!result) return E_POINTER;
        *result = nullptr;
        if (iid != IID_IUnknown && iid != IID_IRichEditOleCallback) return E_NOINTERFACE;
        *result = static_cast<IRichEditOleCallback*>(this);
        AddRef();
        return S_OK;
    }

    ULONG STDMETHODCALLTYPE AddRef() noexcept override { return InterlockedIncrement(&refs_); }
    ULONG STDMETHODCALLTYPE Release() noexcept override {
        const ULONG remaining = InterlockedDecrement(&refs_);
        if (!remaining) delete this;
        return remaining;
    }

    HRESULT STDMETHODCALLTYPE GetNewStorage(IStorage** storage) noexcept override {
        Microsoft::WRL::ComPtr<ILockBytes> bytes;
        const auto created = CreateILockBytesOnHGlobal(nullptr, TRUE, bytes.GetAddressOf());
        return FAILED(created) ? created : StgCreateDocfileOnILockBytes(bytes.Get(),
            STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE, 0, storage);
    }

    HRESULT STDMETHODCALLTYPE QueryInsertObject(LPCLSID clsid, IStorage*, LONG) noexcept override {
        return clsid && *clsid == CLSID_Picture_EnhMetafile ? S_OK : E_ACCESSDENIED;
    }
    HRESULT STDMETHODCALLTYPE GetInPlaceContext(LPOLEINPLACEFRAME*, LPOLEINPLACEUIWINDOW*, LPOLEINPLACEFRAMEINFO) noexcept override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE ShowContainerUI(BOOL) noexcept override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE DeleteObject(IOleObject*) noexcept override { return S_OK; }
    HRESULT STDMETHODCALLTYPE QueryAcceptData(IDataObject*, CLIPFORMAT*, DWORD, BOOL, HGLOBAL) noexcept override { return E_ACCESSDENIED; }
    HRESULT STDMETHODCALLTYPE ContextSensitiveHelp(BOOL) noexcept override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetClipboardData(CHARRANGE*, DWORD, IDataObject**) noexcept override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetDragDropEffect(BOOL, DWORD, LPDWORD) noexcept override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetContextMenu(WORD, IOleObject*, CHARRANGE*, HMENU*) noexcept override { return E_NOTIMPL; }

private:
    LONG refs_ = 1;
};

DWORD CALLBACK streamRtf(DWORD_PTR cookie, BYTE* output, LONG capacity, LONG* written) {
    auto& input = *reinterpret_cast<std::string_view*>(cookie);
    const auto count = std::min(input.size(), static_cast<std::size_t>(capacity));
    if (count) std::memcpy(output, input.data(), count);
    input.remove_prefix(count);
    *written = static_cast<LONG>(count);
    return 0;
}

} // namespace

MarkdownPreview::~MarkdownPreview() { close(); }

bool MarkdownPreview::create(HWND host, int id, UINT readyMessage, WPARAM readyCommand) {
    if (window_) return true;
    richEdit_ = LoadLibraryExW(L"Msftedit.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!richEdit_) return false;
    const auto instance = GetModuleHandleW(nullptr);
    window_ = CreateWindowExW(0, WC_STATICW, L"Markdown 预览", WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | SS_NOTIFY,
                              0, 0, 0, 0, host, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)), instance, nullptr);
    if (!window_ || !SetWindowSubclass(window_, procedure, previewSubclass, reinterpret_cast<DWORD_PTR>(this))) {
        close();
        return false;
    }
    content_ = CreateWindowExW(0, MSFTEDIT_CLASS, nullptr,
                               WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_READONLY,
                               0, 0, 0, 0, window_, reinterpret_cast<HMENU>(1), instance, nullptr);
    auto* pictures = new (std::nothrow) PictureStorage;
    const bool attached = content_ && pictures && SendMessageW(content_, EM_SETOLECALLBACK, 0, reinterpret_cast<LPARAM>(pictures));
    if (pictures) pictures->Release();
    if (!attached || !SetWindowSubclass(content_, previewContentProcedure, previewContentSubclass, 0)) {
        close();
        return false;
    }
    host_ = host;
    readyMessage_ = readyMessage;
    readyCommand_ = readyCommand;
    SendMessageW(content_, EM_SETUNDOLIMIT, 0, 0);
    SendMessageW(content_, EM_AUTOURLDETECT, FALSE, 0);
    SendMessageW(content_, EM_SETEVENTMASK, 0, SendMessageW(content_, EM_GETEVENTMASK, 0, 0) | ENM_LINK);
    // Windows SDK Richedit.h 定义 SES_NOFOCUSLINKNOTIFY 为 32；旧版 MinGW 头文件可能缺少该宏。
    constexpr DWORD noFocusLinkNotify = 0x00000020;
    SendMessageW(content_, EM_SETEDITSTYLE, noFocusLinkNotify, noFocusLinkNotify);
    SendMessageW(content_, EM_EXLIMITTEXT, 0, markdownByteLimit + 6000);
    applyTextColors();
    return true;
}

void MarkdownPreview::close() {
    if (worker_.joinable()) {
        worker_.request_stop();
        available_.notify_one();
        worker_.join();
    }
    invalidate();
    if (auto window = std::exchange(window_, nullptr)) DestroyWindow(window);
    content_ = nullptr;
    displayedLinks_.clear();
    displayedHeadings_.clear();
    if (auto library = std::exchange(richEdit_, nullptr)) FreeLibrary(library);
    displayed_ = false;
}

bool MarkdownPreview::place(const RECT& bounds, UINT dpi) {
    if (!window_) return false;
    const int width = bounds.right - bounds.left;
    const int height = bounds.bottom - bounds.top;
    if (width <= 0 || height <= 0) {
        if (displayed_) {
            displayed_ = false;
            ShowWindow(window_, SW_HIDE);
            invalidate();
        }
        return false;
    }
    const bool rescale = !displayed_ || dpi != dpi_;
    const bool needsRender = rescale || width != bounds_.right - bounds_.left;
    dpi_ = dpi;
    if (!displayed_ || !EqualRect(&bounds, &bounds_)) {
        bounds_ = bounds;
        displayed_ = true;
        SetWindowPos(window_, nullptr, bounds.left, bounds.top, width, height, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    if (rescale) resizeContent();
    return needsRender;
}

void MarkdownPreview::setAppearance(Appearance appearance) {
    if (appearance_ == appearance) return;
    appearance_ = appearance;
    if (window_) InvalidateRect(window_, nullptr, FALSE);
    applyTextColors();
}

void MarkdownPreview::invalidate() {
    ++revision_;
    std::scoped_lock guard(lock_);
    pending_.reset();
    ready_.reset();
}

void MarkdownPreview::resetDocument() {
    invalidate();
    if (content_) showStatus(L"");
}

void MarkdownPreview::update(HWND editor) {
    if (!displayed_ || !content_) return;
    const auto length = SendMessageW(editor, sciGetLength, 0, 0);
    if (length < 0 || static_cast<std::size_t>(length) > markdownByteLimit) {
        showStatus(L"文档超过 256 KiB，预览已暂停。");
        return;
    }
    std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
    const auto read = SendMessageW(editor, WM_GETTEXT, text.size(), reinterpret_cast<LPARAM>(text.data()));
    if (read < 0 || static_cast<std::size_t>(read) >= text.size()) {
        showStatus(L"暂时无法读取当前文档。");
        return;
    }
    text.resize(static_cast<std::size_t>(read));
    RECT view{};
    GetClientRect(content_, &view);
    const int widthDip = std::max(1, MulDiv(view.right, 96, dpi_));
    if (!worker_.joinable()) {
        try {
            worker_ = std::jthread([this](std::stop_token stop) { run(stop); });
        } catch (const std::system_error&) {
            showStatus(L"无法启动 Markdown 预览。");
            return;
        }
    }
    {
        std::scoped_lock guard(lock_);
        pending_ = Request{revision_, std::move(text), widthDip, appearance_};
    }
    available_.notify_one();
}

void MarkdownPreview::run(std::stop_token stop) {
    while (!stop.stop_requested()) {
        std::optional<Request> next;
        {
            std::unique_lock guard(lock_);
            if (!available_.wait(guard, stop, [&] { return pending_.has_value(); })) return;
            next = std::exchange(pending_, std::nullopt);
        }
        RenderedMarkdown rendered;
        try {
            rendered = renderMarkdown(next->text, next->widthDip, next->appearance);
        } catch (const std::exception&) {
            // 预览失败由正文旁的状态文字反馈。
        }
        {
            std::scoped_lock guard(lock_);
            ready_ = Result{next->revision, std::move(rendered)};
        }
        PostMessageW(host_, readyMessage_, readyCommand_, 0);
    }
}

void MarkdownPreview::showResult() {
    std::optional<Result> result;
    {
        std::scoped_lock guard(lock_);
        result = std::exchange(ready_, std::nullopt);
    }
    if (!displayed_ || !content_ || !result || result->revision != revision_) return;
    if (result->rendered.rtf.empty()) return showStatus(L"当前文档超出 Markdown 排版上限。");

    POINT scroll{};
    SendMessageW(content_, EM_GETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&scroll));
    SendMessageW(content_, WM_SETREDRAW, FALSE, 0);
    displayedLinks_.clear();
    displayedHeadings_.clear();
    std::string_view input(result->rendered.rtf);
    EDITSTREAM stream{reinterpret_cast<DWORD_PTR>(&input), 0, streamRtf};
    // 在文档深处直接覆盖会让 RichEdit 反复排版到原位置。先在停止重绘期间清空，导入后只排版一次。
    if (scroll.y > 0) SetWindowTextW(content_, L"");
    SendMessageW(content_, EM_STREAMIN, SF_RTF, reinterpret_cast<LPARAM>(&stream));
    if (stream.dwError) {
        showStatus(L"无法显示 Markdown 预览。");
    } else {
        displayedLinks_ = std::move(result->rendered.links);
        displayedHeadings_ = std::move(result->rendered.headings);
        // 导入 RTF 会重置 Msftedit 的缩放。按当前屏幕 DPI 重新应用后再恢复滚动位置。
        SendMessageW(content_, EM_SETZOOM, dpi_, GetDpiForSystem());
        // 短文隐藏滚动条后仍可能读到旧范围。长文仅在目标位置尚未排版时补齐行数。
        if (scroll.y > 0 && (GetWindowLongPtrW(content_, GWL_STYLE) & WS_VSCROLL)) {
            SCROLLINFO info{sizeof(info), SIF_RANGE | SIF_PAGE};
            const auto bottom = [&] { return std::max(0L, info.nMax - static_cast<LONG>(info.nPage)); };
            if (GetScrollInfo(content_, SB_VERT, &info) && scroll.y > bottom()) {
                SendMessageW(content_, EM_GETLINECOUNT, 0, 0);
                if (GetScrollInfo(content_, SB_VERT, &info)) scroll.y = std::min(scroll.y, bottom());
            }
            SendMessageW(content_, EM_SETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&scroll));
        }
    }
    SendMessageW(content_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(content_, nullptr, TRUE);
}

void MarkdownPreview::showStatus(const wchar_t* status) {
    displayedLinks_.clear();
    displayedHeadings_.clear();
    SetWindowTextW(content_, L"");
    applyTextColors();
    SetWindowTextW(content_, status);
    SendMessageW(content_, EM_SETZOOM, dpi_, GetDpiForSystem());
}

bool MarkdownPreview::jumpToHeading(std::wstring_view anchor) {
    const auto decoded = percentDecoded(anchor);
    if (!safeLinkText(decoded) && !decoded.empty()) return false;
    const auto wanted = headingId(decoded);
    const auto found = std::find(displayedHeadings_.begin(), displayedHeadings_.end(), wanted);
    if (!decoded.empty() && found == displayedHeadings_.end()) return false;
    if (decoded.empty()) {
        SendMessageW(content_, EM_SETSEL, 0, 0);
        SendMessageW(content_, EM_SCROLLCARET, 0, 0);
        POINT top{};
        SendMessageW(content_, EM_SETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&top));
        return true;
    }
    // 以真正的段落范围定位，不依赖换行后的视觉行号或正文字符偏移。
    const auto document = previewTextDocument(content_);
    if (!document) return false;
    Microsoft::WRL::ComPtr<ITextRange> range;
    if (FAILED(document->Range(0, 0, range.GetAddressOf())) || !range) return false;
    std::vector<LONG> styled, matching;
    std::size_t next = 0;
    LONG first = 0;
    for (unsigned i = 0; i < 16000; ++i) {
        LONG expanded = 0;
        if (FAILED(range->SetRange(first, first)) || FAILED(range->Expand(tomParagraph, &expanded))) break;
        LONG end = 0, begin = 0;
        if (FAILED(range->GetEnd(&end)) || FAILED(range->GetStart(&begin)) || end <= first) break;
        Microsoft::WRL::ComPtr<ITextPara> para;
        LONG style = 0;
        const bool isHeading = SUCCEEDED(range->GetPara(para.GetAddressOf())) && para &&
            SUCCEEDED(para->GetStyle(&style)) &&
            ((style <= -2 && style >= -10) || (style >= 1 && style <= 6)); // TOM Heading 1..9 = -2..-10
        if (isHeading) styled.push_back(begin);
        // 某些 RichEdit 版本不会保留自定义样式；以标题文本顺序作为兼容回退。
        if (next < displayedHeadings_.size()) {
            BSTR text = nullptr;
            const HRESULT hr = range->GetText(&text);
            if (SUCCEEDED(hr) && text) {
                std::wstring_view title(text, SysStringLen(text));
                while (!title.empty() && (title.back() == L'\r' || title.back() == L'\n')) title.remove_suffix(1);
                std::wstring visible(title);
                // TOM 1 的 GetText 可能包含 RTF 超链接隐藏指令，先移除内部链接地址。
                for (auto link = visible.find(L"HYPERLINK "); link != visible.npos; link = visible.find(L"HYPERLINK ", link)) {
                    auto address = visible.find(markdownLinkPrefix, link);
                    if (address == visible.npos || address - link > 16) { link += 10; continue; }
                    auto quote = visible.find(L'"', address + markdownLinkPrefix.size());
                    if (quote == visible.npos) break;
                    visible.erase(link, quote - link + 1);
                }
                const auto slug = headingId(visible);
                const auto& id = displayedHeadings_[next];
                const bool numbered = id.size() > slug.size() + 1 && id.starts_with(slug) && id[slug.size()] == L'-' &&
                    std::all_of(id.begin() + slug.size() + 1, id.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; });
                if (slug == id || numbered) {
                    matching.push_back(begin);
                    ++next;
                }
            }
            if (text) SysFreeString(text);
        }
        first = end;
    }
    const auto index = static_cast<std::size_t>(found - displayedHeadings_.begin());
    LONG position = -1;
    if (styled.size() == displayedHeadings_.size()) position = styled[index];
    else if (matching.size() == displayedHeadings_.size()) position = matching[index];
    if (position < 0) return false;
    SendMessageW(content_, EM_SETSEL, position, position);
    SendMessageW(content_, EM_SCROLLCARET, 0, 0);
    // 将目标标题尽量置于预览顶部，而不仅是滚动到刚好可见。
    POINT location{}, scroll{};
    SendMessageW(content_, EM_POSFROMCHAR, reinterpret_cast<WPARAM>(&location), position);
    SendMessageW(content_, EM_GETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&scroll));
    scroll.y = std::max<LONG>(0, scroll.y + location.y);
    SendMessageW(content_, EM_SETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&scroll));
    return true;
}

bool MarkdownPreview::revealPath(std::wstring_view target) {
    std::wstring path;
    if (linkStartsWith(target, L"file:")) {
        DWORD size = 32768;
        path.resize(size);
        if (FAILED(PathCreateFromUrlW(std::wstring(target).c_str(), path.data(), &size, 0))) return false;
        path.resize(wcslen(path.c_str()));
    } else {
        path = percentDecoded(target);
    }
    if (!safeLinkText(path)) return false;
    std::replace(path.begin(), path.end(), L'/', L'\\');
    // 只接受普通文件系统路径，不允许设备路径、Shell 命名空间或 ADS。
    if (path.starts_with(L"\\\\.\\") || path.starts_with(L"\\\\?\\") || path.starts_with(L"\\??\\")) return false;
    const auto colon = path.find(L':');
    if (colon != path.npos && (!drivePath(path) || colon != 1 || path.find(L':', 2) != path.npos)) return false;
    if (path.find_first_of(L"<>\"|?*") != path.npos) return false;
    if (!drivePath(path) && !path.starts_with(L"\\\\")) {
        // 原版 Notepad4 的隐藏文件名控件存储当前文件的完整路径。
        const HWND filename = GetDlgItem(host_, kFileNameId);
        if (!filename) return false;
        auto documentPath = WindowCaption(filename);
        if (!drivePath(documentPath) && !documentPath.starts_with(L"\\\\")) return false;
        const auto separator = documentPath.find_last_of(L"\\/");
        if (separator == documentPath.npos) return false;
        if (path.starts_with(L"\\")) {
            if (!drivePath(documentPath)) return false;
            path = documentPath.substr(0, 2) + path;
        } else {
            path = documentPath.substr(0, separator + 1) + path;
        }
    }
    const DWORD needed = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (!needed || needed > 32768) return false;
    std::wstring absolute(needed, L'\0');
    const DWORD written = GetFullPathNameW(path.c_str(), needed, absolute.data(), nullptr);
    if (!written || written >= needed) return false;
    absolute.resize(written);
    const DWORD attributes = GetFileAttributesW(absolute.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) return false;
    // 文件只在 Explorer 中选中，不执行；目录直接在 Explorer 中打开。
    PIDLIST_ABSOLUTE item = nullptr;
    if (FAILED(SHParseDisplayName(absolute.c_str(), nullptr, &item, 0, nullptr)) || !item) return false;
    HRESULT result;
    if (attributes & FILE_ATTRIBUTE_DIRECTORY) {
        result = SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
    } else {
        PIDLIST_ABSOLUTE parent = ILCloneFull(item);
        PCUITEMID_CHILD child = ILFindLastID(item);
        result = parent && child && ILRemoveLastID(parent) ?
            SHOpenFolderAndSelectItems(parent, 1, &child, 0) : E_FAIL;
        if (parent) CoTaskMemFree(parent);
    }
    CoTaskMemFree(item);
    return SUCCEEDED(result);
}

bool MarkdownPreview::openLink(LONG first, LONG last) {
    if (!displayed_ || !content_ || displayedLinks_.empty() || first < 0 || last <= first) return false;
    // TOM 1 是 Windhawk MinGW 头文件支持的接口；先读取实际链接范围，再回退至 RichEdit 消息。
    std::wstring token;
    if (const auto document = previewTextDocument(content_)) {
        Microsoft::WRL::ComPtr<ITextRange> range;
        if (SUCCEEDED(document->Range(first, std::min<LONG>(last, first + 127), range.GetAddressOf())) && range) {
            BSTR text = nullptr;
            if (SUCCEEDED(range->GetText(&text)) && text) token.assign(text, SysStringLen(text));
            if (text) SysFreeString(text);
        }
    }
    if (token.find(markdownLinkPrefix) == token.npos) {
        // 较旧的 RichEdit 回退：允许 EN_LINK 范围同时包含指令和可见链接名。
        wchar_t buffer[128]{};
        TEXTRANGEW range{{first, first + std::min<LONG>(last - first, 127)}, buffer};
        const auto count = SendMessageW(content_, EM_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&range));
        if (count <= 0 || count >= 128) return false;
        token.assign(buffer, static_cast<std::size_t>(count));
    }
    const auto offset = token.find(markdownLinkPrefix);
    if (offset == token.npos) return false;
    std::wstring_view number(token);
    number.remove_prefix(offset + markdownLinkPrefix.size());
    std::size_t index = 0, digits = 0;
    for (const auto c : number) {
        if (c == L'"') break;
        if (c < L'0' || c > L'9' || ++digits > 9) return false;
        index = index * 10 + static_cast<std::size_t>(c - L'0');
    }
    if (!digits || index >= displayedLinks_.size()) return false;
    const auto target = displayedLinks_[index];
    if (!safeLinkText(target)) return false;
    bool opened = false;
    if (target.starts_with(L"#")) {
        opened = jumpToHeading(std::wstring_view(target).substr(1));
    } else if (linkStartsWith(target, L"http://") || linkStartsWith(target, L"https://") || linkStartsWith(target, L"mailto:")) {
        opened = reinterpret_cast<INT_PTR>(ShellExecuteW(host_, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
    } else {
        opened = revealPath(target);
    }
    if (!opened) MessageBeep(MB_ICONWARNING);
    return opened;
}

void MarkdownPreview::applyTextColors() {
    if (!content_) return;
    const auto colors = palette(appearance_);
    SetWindowTheme(content_, appearance_ == Appearance::Dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    SendMessageW(content_, EM_SETBKGNDCOLOR, FALSE, colors.canvas.value());
    CHARFORMAT2W format{};
    format.cbSize = sizeof(format);
    format.dwMask = CFM_COLOR;
    format.crTextColor = colors.text.value();
    SendMessageW(content_, EM_SETCHARFORMAT, SCF_DEFAULT, reinterpret_cast<LPARAM>(&format));
}

void MarkdownPreview::resizeContent() {
    if (!content_) return;
    RECT bounds{};
    GetClientRect(window_, &bounds);
    const int grip = std::min<int>(bounds.right, MulDiv(6, dpi_, 96));
    SetWindowPos(content_, nullptr, grip, 0, bounds.right - grip, bounds.bottom, SWP_NOZORDER | SWP_NOACTIVATE);
    const int margin = MulDiv(12, dpi_, 96);
    SendMessageW(content_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(margin, margin));
    // DPI 或尺寸改变时重绘预览窗自身的分隔条，不强制刷新 RichEdit 内容。
    InvalidateRect(window_, nullptr, FALSE);
}

LRESULT CALLBACK MarkdownPreview::procedure(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    auto& self = *reinterpret_cast<MarkdownPreview*>(data);
    switch (message) {
        case WM_NOTIFY: {
            const auto* notification = reinterpret_cast<const NMHDR*>(lp);
            if (notification && notification->hwndFrom == self.content_ && notification->code == EN_LINK) {
                const auto* link = reinterpret_cast<const ENLINK*>(lp);
                if (link->msg == WM_LBUTTONUP && (link->wParam & MK_CONTROL) &&
                    !(link->wParam & MK_SHIFT) && !(GetKeyState(VK_MENU) & 0x8000)) {
                    self.openLink(link->chrg.cpMin, link->chrg.cpMax);
                }
                return 0; // 保留 RichEdit 原生鼠标选择及释放捕获行为。
            }
            break;
        }
        case WM_SIZE:
            self.resizeContent();
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT paint{};
            const auto dc = BeginPaint(window, &paint);
            RECT area{};
            GetClientRect(window, &area);
            const auto brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
            SetDCBrushColor(dc, palette(self.appearance_).canvas.value());
            FillRect(dc, &area, brush);
            area.right = 1;
            SetDCBrushColor(dc, palette(self.appearance_).border.value());
            FillRect(dc, &area, brush);
            EndPaint(window, &paint);
            return 0;
        }
        case WM_NCDESTROY:
            self.window_ = self.content_ = nullptr;
            RemoveWindowSubclass(window, procedure, id);
            break;
    }
    return DefSubclassProc(window, message, wp, lp);
}

} // namespace sidebar
#line 1296 "notepad4-embedded-sidebar.wh.cpp"
#line 1 "preview/renderer.cpp"
// Windhawk compiles a single translation unit. Link with icu, gdiplus and gdi32.
#include <windows.h>

#pragma push_macro("MD4C_USE_UTF16")
#ifndef MD4C_USE_UTF16
#define MD4C_USE_UTF16
#endif

#line 1 "preview/markdown.cpp"
#line 2 "preview/markdown.cpp"
#line 3 "preview/markdown.cpp"
#line 1 "preview/mermaid_picture.h"


#line 4 "preview/mermaid_picture.h"

#include <string>
#include <string_view>

namespace sidebar {

std::string mermaidPicture(std::wstring_view source, int widthDip, Appearance appearance);

} // namespace sidebar
#line 4 "preview/markdown.cpp"

#line 1 "preview/third_party/md4c/entity.h"
/*
 * MD4C: Markdown parser for C
 * (http://github.com/mity/md4c)
 *
 * Copyright (c) 2016-2024 Martin Mitáš
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
 * OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
 * IN THE SOFTWARE.
 */

#ifndef MD4C_ENTITY_H
#define MD4C_ENTITY_H

#include <stdlib.h>


/* Most entities are formed by single Unicode codepoint, few by two codepoints.
 * Single-codepoint entities have codepoints[1] set to zero. */
typedef struct ENTITY_tag ENTITY;
struct ENTITY_tag {
    const char* name;
    unsigned codepoints[2];
};

const ENTITY* entity_lookup(const char* name, size_t name_size);


#endif  /* MD4C_ENTITY_H */
#line 6 "preview/markdown.cpp"
#line 1 "preview/third_party/md4c/md4c.h"
/*
 * MD4C: Markdown parser for C
 * (http://github.com/mity/md4c)
 *
 * Copyright (c) 2016-2024 Martin Mitáš
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
 * OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
 * IN THE SOFTWARE.
 */

#ifndef MD4C_H
#define MD4C_H

#ifdef __cplusplus
    extern "C" {
#endif

#if defined MD4C_USE_UTF16
    /* Magic to support UTF-16. Note that in order to use it, you have to define
     * the macro MD4C_USE_UTF16 both when building MD4C as well as when
     * including this header in your code. */
    #ifdef _WIN32
        #include <windows.h>
        typedef WCHAR       MD_CHAR;
    #else
        #error MD4C_USE_UTF16 is only supported on Windows.
    #endif
#else
    typedef char            MD_CHAR;
#endif

typedef unsigned MD_SIZE;
typedef unsigned MD_OFFSET;


/* Block represents a part of document hierarchy structure like a paragraph
 * or list item.
 */
typedef enum MD_BLOCKTYPE {
    /* <body>...</body> */
    MD_BLOCK_DOC = 0,

    /* <blockquote>...</blockquote> */
    MD_BLOCK_QUOTE,

    /* <ul>...</ul>
     * Detail: Structure MD_BLOCK_UL_DETAIL. */
    MD_BLOCK_UL,

    /* <ol>...</ol>
     * Detail: Structure MD_BLOCK_OL_DETAIL. */
    MD_BLOCK_OL,

    /* <li>...</li>
     * Detail: Structure MD_BLOCK_LI_DETAIL. */
    MD_BLOCK_LI,

    /* <hr> */
    MD_BLOCK_HR,

    /* <h1>...</h1> (for levels up to 6)
     * Detail: Structure MD_BLOCK_H_DETAIL. */
    MD_BLOCK_H,

    /* <pre><code>...</code></pre>
     * Note the text lines within code blocks are terminated with '\n'
     * instead of explicit MD_TEXT_BR. */
    MD_BLOCK_CODE,

    /* Raw HTML block. This itself does not correspond to any particular HTML
     * tag. The contents of it _is_ raw HTML source intended to be put
     * in verbatim form to the HTML output. */
    MD_BLOCK_HTML,

    /* <p>...</p> */
    MD_BLOCK_P,

    /* <table>...</table> and its contents.
     * Detail: Structure MD_BLOCK_TABLE_DETAIL (for MD_BLOCK_TABLE),
     *         structure MD_BLOCK_TD_DETAIL (for MD_BLOCK_TH and MD_BLOCK_TD)
     * Note all of these are used only if extension MD_FLAG_TABLES is enabled. */
    MD_BLOCK_TABLE,
    MD_BLOCK_THEAD,
    MD_BLOCK_TBODY,
    MD_BLOCK_TR,
    MD_BLOCK_TH,
    MD_BLOCK_TD
} MD_BLOCKTYPE;

/* Span represents an in-line piece of a document which should be rendered with
 * the same font, color and other attributes. A sequence of spans forms a block
 * like paragraph or list item. */
typedef enum MD_SPANTYPE {
    /* <em>...</em> */
    MD_SPAN_EM,

    /* <strong>...</strong> */
    MD_SPAN_STRONG,

    /* <a href="xxx">...</a>
     * Detail: Structure MD_SPAN_A_DETAIL. */
    MD_SPAN_A,

    /* <img src="xxx">...</a>
     * Detail: Structure MD_SPAN_IMG_DETAIL.
     * Note: Image text can contain nested spans and even nested images.
     * If rendered into ALT attribute of HTML <IMG> tag, it's responsibility
     * of the parser to deal with it.
     */
    MD_SPAN_IMG,

    /* <code>...</code> */
    MD_SPAN_CODE,

    /* <del>...</del>
     * Note: Recognized only when MD_FLAG_STRIKETHROUGH is enabled.
     */
    MD_SPAN_DEL,

    /* For recognizing inline ($) and display ($$) equations
     * Note: Recognized only when MD_FLAG_LATEXMATHSPANS is enabled.
     */
    MD_SPAN_LATEXMATH,
    MD_SPAN_LATEXMATH_DISPLAY,

    /* Wiki links
     * Note: Recognized only when MD_FLAG_WIKILINKS is enabled.
     */
    MD_SPAN_WIKILINK,

    /* <u>...</u>
     * Note: Recognized only when MD_FLAG_UNDERLINE is enabled. */
    MD_SPAN_U
} MD_SPANTYPE;

/* Text is the actual textual contents of span. */
typedef enum MD_TEXTTYPE {
    /* Normal text. */
    MD_TEXT_NORMAL = 0,

    /* NULL character. CommonMark requires replacing NULL character with
     * the replacement char U+FFFD, so this allows caller to do that easily. */
    MD_TEXT_NULLCHAR,

    /* Line breaks.
     * Note these are not sent from blocks with verbatim output (MD_BLOCK_CODE
     * or MD_BLOCK_HTML). In such cases, '\n' is part of the text itself. */
    MD_TEXT_BR,         /* <br> (hard break) */
    MD_TEXT_SOFTBR,     /* '\n' in source text where it is not semantically meaningful (soft break) */

    /* Entity.
     * (a) Named entity, e.g. &nbsp;
     *     (Note MD4C does not have a list of known entities.
     *     Anything matching the regexp /&[A-Za-z][A-Za-z0-9]{1,47};/ is
     *     treated as a named entity.)
     * (b) Numerical entity, e.g. &#1234;
     * (c) Hexadecimal entity, e.g. &#x12AB;
     *
     * As MD4C is mostly encoding agnostic, application gets the verbatim
     * entity text into the MD_PARSER::text_callback(). */
    MD_TEXT_ENTITY,

    /* Text in a code block (inside MD_BLOCK_CODE) or inlined code (`code`).
     * If it is inside MD_BLOCK_CODE, it includes spaces for indentation and
     * '\n' for new lines. MD_TEXT_BR and MD_TEXT_SOFTBR are not sent for this
     * kind of text. */
    MD_TEXT_CODE,

    /* Text is a raw HTML. If it is contents of a raw HTML block (i.e. not
     * an inline raw HTML), then MD_TEXT_BR and MD_TEXT_SOFTBR are not used.
     * The text contains verbatim '\n' for the new lines. */
    MD_TEXT_HTML,

    /* Text is inside an equation. This is processed the same way as inlined code
     * spans (`code`). */
    MD_TEXT_LATEXMATH
} MD_TEXTTYPE;


/* Alignment enumeration. */
typedef enum MD_ALIGN {
    MD_ALIGN_DEFAULT = 0,   /* When unspecified. */
    MD_ALIGN_LEFT,
    MD_ALIGN_CENTER,
    MD_ALIGN_RIGHT
} MD_ALIGN;


/* String attribute.
 *
 * This wraps strings which are outside of a normal text flow and which are
 * propagated within various detailed structures, but which still may contain
 * string portions of different types like e.g. entities.
 *
 * So, for example, lets consider this image:
 *
 *     ![image alt text](http://example.org/image.png 'foo &quot; bar')
 *
 * The image alt text is propagated as a normal text via the MD_PARSER::text()
 * callback. However, the image title ('foo &quot; bar') is propagated as
 * MD_ATTRIBUTE in MD_SPAN_IMG_DETAIL::title.
 *
 * Then the attribute MD_SPAN_IMG_DETAIL::title shall provide the following:
 *  -- [0]: "foo "   (substr_types[0] == MD_TEXT_NORMAL; substr_offsets[0] == 0)
 *  -- [1]: "&quot;" (substr_types[1] == MD_TEXT_ENTITY; substr_offsets[1] == 4)
 *  -- [2]: " bar"   (substr_types[2] == MD_TEXT_NORMAL; substr_offsets[2] == 10)
 *  -- [3]: (n/a)    (n/a                              ; substr_offsets[3] == 14)
 *
 * Note that these invariants are always guaranteed:
 *  -- substr_offsets[0] == 0
 *  -- substr_offsets[LAST+1] == size
 *  -- Currently, only MD_TEXT_NORMAL, MD_TEXT_ENTITY, MD_TEXT_NULLCHAR
 *     substrings can appear. This could change only of the specification
 *     changes.
 */
typedef struct MD_ATTRIBUTE {
    const MD_CHAR* text;
    MD_SIZE size;
    const MD_TEXTTYPE* substr_types;
    const MD_OFFSET* substr_offsets;
} MD_ATTRIBUTE;


/* Detailed info for MD_BLOCK_UL. */
typedef struct MD_BLOCK_UL_DETAIL {
    int is_tight;           /* Non-zero if tight list, zero if loose. */
    MD_CHAR mark;           /* Item bullet character in MarkDown source of the list, e.g. '-', '+', '*'. */
} MD_BLOCK_UL_DETAIL;

/* Detailed info for MD_BLOCK_OL. */
typedef struct MD_BLOCK_OL_DETAIL {
    unsigned start;         /* Start index of the ordered list. */
    int is_tight;           /* Non-zero if tight list, zero if loose. */
    MD_CHAR mark_delimiter; /* Character delimiting the item marks in MarkDown source, e.g. '.' or ')' */
} MD_BLOCK_OL_DETAIL;

/* Detailed info for MD_BLOCK_LI. */
typedef struct MD_BLOCK_LI_DETAIL {
    int is_task;            /* Can be non-zero only with MD_FLAG_TASKLISTS */
    MD_CHAR task_mark;      /* If is_task, then one of 'x', 'X' or ' '. Undefined otherwise. */
    MD_OFFSET task_mark_offset;  /* If is_task, then offset in the input of the char between '[' and ']'. */
} MD_BLOCK_LI_DETAIL;

/* Detailed info for MD_BLOCK_H. */
typedef struct MD_BLOCK_H_DETAIL {
    unsigned level;         /* Header level (1 - 6) */
} MD_BLOCK_H_DETAIL;

/* Detailed info for MD_BLOCK_CODE. */
typedef struct MD_BLOCK_CODE_DETAIL {
    MD_ATTRIBUTE info;
    MD_ATTRIBUTE lang;
    MD_CHAR fence_char;     /* The character used for fenced code block; or zero for indented code block. */
} MD_BLOCK_CODE_DETAIL;

/* Detailed info for MD_BLOCK_TABLE. */
typedef struct MD_BLOCK_TABLE_DETAIL {
    unsigned col_count;         /* Count of columns in the table. */
    unsigned head_row_count;    /* Count of rows in the table header (currently always 1) */
    unsigned body_row_count;    /* Count of rows in the table body */
} MD_BLOCK_TABLE_DETAIL;

/* Detailed info for MD_BLOCK_TH and MD_BLOCK_TD. */
typedef struct MD_BLOCK_TD_DETAIL {
    MD_ALIGN align;
} MD_BLOCK_TD_DETAIL;

/* Detailed info for MD_SPAN_A. */
typedef struct MD_SPAN_A_DETAIL {
    MD_ATTRIBUTE href;
    MD_ATTRIBUTE title;
    int is_autolink;            /* nonzero if this is an autolink */
} MD_SPAN_A_DETAIL;

/* Detailed info for MD_SPAN_IMG. */
typedef struct MD_SPAN_IMG_DETAIL {
    MD_ATTRIBUTE src;
    MD_ATTRIBUTE title;
} MD_SPAN_IMG_DETAIL;

/* Detailed info for MD_SPAN_WIKILINK. */
typedef struct MD_SPAN_WIKILINK {
    MD_ATTRIBUTE target;
} MD_SPAN_WIKILINK_DETAIL;

/* Flags specifying extensions/deviations from CommonMark specification.
 *
 * By default (when MD_PARSER::flags == 0), we follow CommonMark specification.
 * The following flags may allow some extensions or deviations from it.
 */
#define MD_FLAG_COLLAPSEWHITESPACE          0x0001  /* In MD_TEXT_NORMAL, collapse non-trivial whitespace into single ' ' */
#define MD_FLAG_PERMISSIVEATXHEADERS        0x0002  /* Do not require space in ATX headers ( ###header ) */
#define MD_FLAG_PERMISSIVEURLAUTOLINKS      0x0004  /* Recognize URLs as autolinks even without '<', '>' */
#define MD_FLAG_PERMISSIVEEMAILAUTOLINKS    0x0008  /* Recognize e-mails as autolinks even without '<', '>' and 'mailto:' */
#define MD_FLAG_NOINDENTEDCODEBLOCKS        0x0010  /* Disable indented code blocks. (Only fenced code works.) */
#define MD_FLAG_NOHTMLBLOCKS                0x0020  /* Disable raw HTML blocks. */
#define MD_FLAG_NOHTMLSPANS                 0x0040  /* Disable raw HTML (inline). */
#define MD_FLAG_TABLES                      0x0100  /* Enable tables extension. */
#define MD_FLAG_STRIKETHROUGH               0x0200  /* Enable strikethrough extension. */
#define MD_FLAG_PERMISSIVEWWWAUTOLINKS      0x0400  /* Enable WWW autolinks (even without any scheme prefix, if they begin with 'www.') */
#define MD_FLAG_TASKLISTS                   0x0800  /* Enable task list extension. */
#define MD_FLAG_LATEXMATHSPANS              0x1000  /* Enable $ and $$ containing LaTeX equations. */
#define MD_FLAG_WIKILINKS                   0x2000  /* Enable wiki links extension. */
#define MD_FLAG_UNDERLINE                   0x4000  /* Enable underline extension (and disables '_' for normal emphasis). */
#define MD_FLAG_HARD_SOFT_BREAKS            0x8000  /* Force all soft breaks to act as hard breaks. */

#define MD_FLAG_PERMISSIVEAUTOLINKS         (MD_FLAG_PERMISSIVEEMAILAUTOLINKS | MD_FLAG_PERMISSIVEURLAUTOLINKS | MD_FLAG_PERMISSIVEWWWAUTOLINKS)
#define MD_FLAG_NOHTML                      (MD_FLAG_NOHTMLBLOCKS | MD_FLAG_NOHTMLSPANS)

/* Convenient sets of flags corresponding to well-known Markdown dialects.
 *
 * Note we may only support subset of features of the referred dialect.
 * The constant just enables those extensions which bring us as close as
 * possible given what features we implement.
 *
 * ABI compatibility note: Meaning of these can change in time as new
 * extensions, bringing the dialect closer to the original, are implemented.
 */
#define MD_DIALECT_COMMONMARK               0
#define MD_DIALECT_GITHUB                   (MD_FLAG_PERMISSIVEAUTOLINKS | MD_FLAG_TABLES | MD_FLAG_STRIKETHROUGH | MD_FLAG_TASKLISTS)

/* Parser structure.
 */
typedef struct MD_PARSER {
    /* Reserved. Set to zero.
     */
    unsigned abi_version;

    /* Dialect options. Bitmask of MD_FLAG_xxxx values.
     */
    unsigned flags;

    /* Caller-provided rendering callbacks.
     *
     * For some block/span types, more detailed information is provided in a
     * type-specific structure pointed by the argument 'detail'.
     *
     * The last argument of all callbacks, 'userdata', is just propagated from
     * md_parse() and is available for any use by the application.
     *
     * Note any strings provided to the callbacks as their arguments or as
     * members of any detail structure are generally not zero-terminated.
     * Application has to take the respective size information into account.
     *
     * Any rendering callback may abort further parsing of the document by
     * returning non-zero.
     */
    int (*enter_block)(MD_BLOCKTYPE /*type*/, void* /*detail*/, void* /*userdata*/);
    int (*leave_block)(MD_BLOCKTYPE /*type*/, void* /*detail*/, void* /*userdata*/);

    int (*enter_span)(MD_SPANTYPE /*type*/, void* /*detail*/, void* /*userdata*/);
    int (*leave_span)(MD_SPANTYPE /*type*/, void* /*detail*/, void* /*userdata*/);

    int (*text)(MD_TEXTTYPE /*type*/, const MD_CHAR* /*text*/, MD_SIZE /*size*/, void* /*userdata*/);

    /* Debug callback. Optional (may be NULL).
     *
     * If provided and something goes wrong, this function gets called.
     * This is intended for debugging and problem diagnosis for developers;
     * it is not intended to provide any errors suitable for displaying to an
     * end user.
     */
    void (*debug_log)(const char* /*msg*/, void* /*userdata*/);

    /* Reserved. Set to NULL.
     */
    void (*syntax)(void);
} MD_PARSER;


/* For backward compatibility. Do not use in new code.
 */
typedef MD_PARSER MD_RENDERER;


/* Parse the Markdown document stored in the string 'text' of size 'size'.
 * The parser provides callbacks to be called during the parsing so the
 * caller can render the document on the screen or convert the Markdown
 * to another format.
 *
 * Zero is returned on success. If a runtime error occurs (e.g. a memory
 * fails), -1 is returned. If the processing is aborted due any callback
 * returning non-zero, the return value of the callback is returned.
 */
int md_parse(const MD_CHAR* text, MD_SIZE size, const MD_PARSER* parser, void* userdata);


#ifdef __cplusplus
    }  /* extern "C" { */
#endif

#endif  /* MD4C_H */
#line 7 "preview/markdown.cpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <map>
#include <new>
#include <utility>
#include <vector>

// Windows ICU exports these functions under their unsuffixed names.
extern "C" {
__declspec(dllimport) std::int8_t __cdecl u_isUWhiteSpace(std::int32_t);
__declspec(dllimport) std::int8_t __cdecl u_charType(std::int32_t);
__declspec(dllimport) std::int32_t __cdecl u_tolower(std::int32_t);
}

namespace sidebar {

std::wstring_view markdownDocument(std::wstring_view caption) {
    const auto document = splitDocumentTitle(caption).document;
    const auto file = splitDocumentPath(document).filename;
    if (file.size() >= 3 && file[file.size() - 3] == L'.' &&
        (file[file.size() - 2] == L'm' || file[file.size() - 2] == L'M') &&
        (file.back() == L'd' || file.back() == L'D')) return document;
    return {};
}

namespace {

std::array<unsigned, 2> entityCodePoints(std::wstring_view text) {
    char name[40];
    if (text.size() < 3 || text.size() >= sizeof(name)) return {};
    for (std::size_t i = 0; i < text.size(); ++i) name[i] = static_cast<char>(text[i]);
    if (text.starts_with(L"&#")) {
        const bool hex = text[2] == L'x' || text[2] == L'X';
        unsigned value{};
        const char* const end = name + text.size() - 1;
        const auto [after, error] = std::from_chars(name + (hex ? 3 : 2), end, value, hex ? 16 : 10);
        if (error == std::errc{} && after == end) return {value ? value : 0xfffd, 0};
    } else if (const auto match = entity_lookup(name, text.size())) {
        return {match->codepoints[0], match->codepoints[1]};
    }
    return {};
}

template<class Emit> void utf16(unsigned value, Emit emit) {
    if (value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) value = 0xfffd;
    if (value <= 0xffff) emit(static_cast<wchar_t>(value));
    else {
        value -= 0x10000;
        emit(static_cast<wchar_t>(0xd800 + (value >> 10)));
        emit(static_cast<wchar_t>(0xdc00 + (value & 0x3ff)));
    }
}

std::wstring linkText(const MD_ATTRIBUTE& attribute) {
    std::wstring result;
    result.reserve(attribute.size);
    const std::wstring_view text(attribute.text, attribute.size);
    for (std::size_t i = 0; attribute.substr_offsets && attribute.substr_offsets[i] < text.size(); ++i) {
        const auto begin = attribute.substr_offsets[i];
        const auto part = text.substr(begin, attribute.substr_offsets[i + 1] - begin);
        if (attribute.substr_types[i] == MD_TEXT_NULLCHAR) result += L'\0';
        else if (attribute.substr_types[i] == MD_TEXT_ENTITY) {
            const auto codePoints = entityCodePoints(part);
            if (!codePoints[0]) result += part;
            for (unsigned code : codePoints) if (code) utf16(code, [&](wchar_t c) { result += c; });
        } else result += part;
    }
    return result;
}

std::int32_t nextCodePoint(std::wstring_view text, std::size_t& offset) {
    const std::int32_t first = text[offset++];
    if (first >= 0xd800 && first <= 0xdbff && offset < text.size()) {
        const std::int32_t second = text[offset];
        if (second >= 0xdc00 && second <= 0xdfff) {
            ++offset;
            return 0x10000 + ((first - 0xd800) << 10) + (second - 0xdc00);
        }
    }
    return first;
}

std::wstring headingId(std::wstring_view title) {
    while (!title.empty() && u_isUWhiteSpace(title.front())) title.remove_prefix(1);
    while (!title.empty() && u_isUWhiteSpace(title.back())) title.remove_suffix(1);
    // ICU's UCharCategory assigns 1–11 to letters, marks and numbers.
    constexpr int firstLetterCategory = 1, lastNumberCategory = 11;
    std::wstring id;
    for (std::size_t i = 0; i < title.size();) {
        const auto c = nextCodePoint(title, i);
        if (c == L' ') {
            id += L'-';
            continue;
        }
        const auto category = u_charType(c);
        if (c == L'-' || c == L'_' || (category >= firstLetterCategory && category <= lastNumberCategory)) {
            utf16(static_cast<unsigned>(u_tolower(c)), [&](wchar_t unit) { id += unit; });
        }
    }
    return id;
}

struct Rtf {
    std::string out = "{\\rtf1\\ansi\\uc1\\deff0"
                      "{\\fonttbl{\\f0 Segoe UI;}{\\f1 Consolas;}"
                      "{\\f2\\fcharset0\\cpg65001 Segoe UI Emoji;}}{\\colortbl;";
    std::vector<std::wstring> links;
    std::vector<std::wstring> headings;
    std::map<std::wstring, unsigned> usedHeadingIds;
    std::wstring headingText;
    std::size_t linkUnits = 0;
    struct List { bool ordered; unsigned next; };
    std::vector<List> lists;
    unsigned quotes = 0, columns = 0, paragraphs = 0;
    int widthDip;
    Appearance appearance;
    int tableWidth;
    bool paragraph = false, opensWithBullet = false;
    bool inHeading = false;
    bool inMermaid = false;
    unsigned attemptedDiagrams = 0;
    std::size_t diagramBudget = 768 * 1024;
    std::wstring diagramSource;

    Rtf(int width, Appearance theme) : widthDip(width), appearance(theme), tableWidth(std::clamp(width - 36, 160, 4000) * 15) {
        const auto colors = palette(theme);
        for (auto color : {colors.text, colors.link, colors.secondary, colors.code}) {
            out += "\\red" + std::to_string(color.red) + "\\green" + std::to_string(color.green) +
                   "\\blue" + std::to_string(color.blue) + ';';
        }
        out += "}\n{\\stylesheet{\\s0 Normal;}";
        for (unsigned level = 1; level <= 6; ++level) {
            out += "{\\s" + std::to_string(level) + "\\outlinelevel" + std::to_string(level - 1) +
                   " Heading " + std::to_string(level) + ";}";
        }
        out += "}\n";
    }

    bool tooComplex() const { return out.size() > 2 * 1024 * 1024 || paragraphs > 6000 || columns > 32; }

    void codeUnit(unsigned unit) {
        out += "\\u";
        out += std::to_string(unit > 32767 ? static_cast<int>(unit) - 65536 : static_cast<int>(unit));
        out += '?';
    }

    void literal(std::wstring_view text) {
        for (const wchar_t c : text) {
            switch (c) {
            case L'\\': case L'{': case L'}': out += '\\'; out += static_cast<char>(c); break;
            case L'\n': out += "\\line "; break;
            case L'\t': out += "\\tab "; break;
            case L'\r': break;
            // RichEdit 导入 \u 形式的键帽组合符或变体选择符时可能吞掉前面的 \cell。
            // 用 f2 单独转义这些字符的 UTF-8 字节。
            case L'\u20e3': out += "{\\f2\\'e2\\'83\\'a3}"; break;
            default:
                if (c >= 0xfe00 && c <= 0xfe0f) {
                    out += "{\\f2\\'ef\\'b8\\'8";
                    out += "0123456789abcdef"[c - 0xfe00];
                    out += '}';
                } else if (c >= 32 && c < 127) out += static_cast<char>(c);
                else if (c >= 127) codeUnit(c);
                break;
            }
        }
    }

    void entity(std::wstring_view text) {
        const auto codePoints = entityCodePoints(text);
        if (!codePoints[0]) return write(text);
        for (unsigned code : codePoints) if (code) utf16(code, [&](wchar_t c) { write({&c, 1}); });
    }

    void write(std::wstring_view text) {
        if (inHeading) headingText += text;
        literal(text);
    }

    void finishHeading() {
        auto id = headingId(headingText);
        auto [entry, unique] = usedHeadingIds.try_emplace(id, 0);
        if (!unique) {
            do { id = entry->first + L'-' + std::to_wstring(++entry->second); }
            while (!usedHeadingIds.try_emplace(id, 0).second);
        }
        headings.push_back(std::move(id));
        headingText.clear();
        inHeading = false;
    }

    void finishParagraph() {
        if (paragraph) out += "\\par\n";
        paragraph = opensWithBullet = false;
    }

    void startParagraph(unsigned headingLevel = 0) {
        finishParagraph();
        ++paragraphs;
        paragraph = true;
        out += "\\pard";
        if (headingLevel) out += "\\s" + std::to_string(headingLevel);
        out += "\\sa150\\f0\\fs22\\b0\\i0\\cf";
        out += quotes ? "3" : "1";
        out += "\\li" + std::to_string(360 * std::min<std::size_t>(lists.size() + quotes, 8)) + ' ';
    }

    void startRow() {
        out += "{\\trowd\\trgaph60\\trleft0";
        for (unsigned c = 1; c <= columns; ++c) {
            out += "\\clbrdrt\\brdrs\\brdrw8\\brdrcf3\\clbrdrl\\brdrs\\brdrw8\\brdrcf3"
                   "\\clbrdrb\\brdrs\\brdrw8\\brdrcf3\\clbrdrr\\brdrs\\brdrw8\\brdrcf3\\cellx";
            out += std::to_string(tableWidth * static_cast<int>(c) / static_cast<int>(columns));
        }
        out += '\n';
    }

    void startCode(const MD_BLOCK_CODE_DETAIL& code) {
        startParagraph();
        constexpr std::wstring_view name = L"mermaid";
        inMermaid = attemptedDiagrams < 12 && diagramBudget && code.fence_char && code.lang.size == name.size() &&
            std::equal(name.begin(), name.end(), code.lang.text, [](wchar_t expected, wchar_t given) {
                return given == expected || given == expected - (L'a' - L'A');
            });
        if (inMermaid) ++attemptedDiagrams;
        else out += "\\f1\\fs20\\highlight4 ";
    }

    void finishCode() {
        if (inMermaid) {
            const int indent = 24 * static_cast<int>(std::min<std::size_t>(lists.size() + quotes, 8));
            auto picture = mermaidPicture(diagramSource, widthDip - 44 - indent, appearance);
            if (!picture.empty() && picture.size() <= diagramBudget) {
                diagramBudget -= picture.size();
                out += picture;
            } else {
                out += "\\f1\\fs20\\highlight4 ";
                literal(diagramSource);
            }
            diagramSource.clear();
            inMermaid = false;
        }
        out += "\\highlight0 ";
        finishParagraph();
    }

    void enter(MD_BLOCKTYPE type, const void* detail) {
        switch (type) {
        case MD_BLOCK_QUOTE: finishParagraph(); ++quotes; break;
        case MD_BLOCK_UL: finishParagraph(); lists.push_back({false, 0}); break;
        case MD_BLOCK_OL: finishParagraph(); lists.push_back({true, static_cast<const MD_BLOCK_OL_DETAIL*>(detail)->start}); break;
        case MD_BLOCK_LI: {
            startParagraph();
            auto& list = lists.back();
            const auto& item = *static_cast<const MD_BLOCK_LI_DETAIL*>(detail);
            out += "\\fi-240 ";
            if (list.ordered) out += std::to_string(list.next++) + '.';
            if (list.ordered && item.is_task) out += ' ';
            if (item.is_task) codeUnit(item.task_mark == L' ' ? 9744u : 9745u);
            else if (!list.ordered) codeUnit(8226);
            out += ' ';
            opensWithBullet = true;
            break;
        }
        case MD_BLOCK_P:
            if (!opensWithBullet) startParagraph();
            opensWithBullet = false;
            break;
        case MD_BLOCK_H: {
            const auto level = static_cast<const MD_BLOCK_H_DETAIL*>(detail)->level;
            startParagraph(level);
            inHeading = true;
            constexpr int headingSizes[] = {44, 36, 30, 26, 24, 22};
            out += "\\sb140\\keepn\\b\\fs" + std::to_string(headingSizes[level - 1]) + ' ';
            break;
        }
        case MD_BLOCK_CODE: startCode(*static_cast<const MD_BLOCK_CODE_DETAIL*>(detail)); break;
        case MD_BLOCK_HR: startParagraph(); out += "\\brdrb\\brdrs\\brdrw12\\brdrcf3 "; finishParagraph(); break;
        case MD_BLOCK_TABLE: finishParagraph(); columns = static_cast<const MD_BLOCK_TABLE_DETAIL*>(detail)->col_count; break;
        case MD_BLOCK_TR: ++paragraphs; startRow(); break;
        case MD_BLOCK_TH: case MD_BLOCK_TD: {
            const auto alignment = static_cast<const MD_BLOCK_TD_DETAIL*>(detail)->align;
            out += "\\pard\\intbl\\f0\\fs20\\cf1";
            if (alignment == MD_ALIGN_CENTER) out += "\\qc";
            if (alignment == MD_ALIGN_RIGHT) out += "\\qr";
            out += type == MD_BLOCK_TH ? "\\b " : "\\b0 ";
            break;
        }
        default: break;
        }
    }

    void leave(MD_BLOCKTYPE type) {
        switch (type) {
        case MD_BLOCK_QUOTE: finishParagraph(); --quotes; break;
        case MD_BLOCK_UL: case MD_BLOCK_OL: finishParagraph(); lists.pop_back(); break;
        case MD_BLOCK_H: finishHeading(); finishParagraph(); break;
        case MD_BLOCK_P: case MD_BLOCK_LI: finishParagraph(); break;
        case MD_BLOCK_CODE: finishCode(); break;
        case MD_BLOCK_TH: case MD_BLOCK_TD: out += "\\cell "; break;
        case MD_BLOCK_TR: out += "\\row}\n"; break;
        case MD_BLOCK_TABLE: columns = 0; out += "\\pard\\par\n"; break;
        default: break;
        }
    }

    void span(MD_SPANTYPE type, const void* detail) {
        switch (type) {
        case MD_SPAN_EM: out += "{\\i "; break;
        case MD_SPAN_STRONG: out += "{\\b "; break;
        case MD_SPAN_CODE: out += "{\\f1\\highlight4 "; break;
        case MD_SPAN_DEL: out += "{\\strike "; break;
        case MD_SPAN_A: {
            const auto& href = static_cast<const MD_SPAN_A_DETAIL*>(detail)->href;
            out += "{\\field{\\*\\fldinst HYPERLINK \"";
            literal(markdownLinkPrefix);
            out += std::to_string(links.size()) + "\"}{\\fldrslt{\\ul\\cf2 ";
            if (href.size && href.size < 32768 && href.size <= markdownByteLimit - linkUnits) {
                linkUnits += href.size;
                links.push_back(linkText(href));
            } else links.emplace_back();
            break;
        }
        case MD_SPAN_IMG: out += "{\\i\\cf3 ["; break;
        default: out += '{'; break;
        }
    }

    void endSpan(MD_SPANTYPE type) {
        if (type == MD_SPAN_A) out += "}}}";
        else if (type == MD_SPAN_IMG) out += "]}";
        else out += '}';
    }

    void text(MD_TEXTTYPE type, std::wstring_view text) {
        if (inMermaid) {
            if (type == MD_TEXT_NULLCHAR) diagramSource += L'\ufffd';
            else diagramSource += text;
            return;
        }
        switch (type) {
        case MD_TEXT_SOFTBR: write(L" "); break;
        case MD_TEXT_BR:
            if (inHeading) headingText += L' ';
            out += "\\line ";
            break;
        case MD_TEXT_NULLCHAR: codeUnit(0xfffd); break;
        case MD_TEXT_ENTITY: entity(text); break;
        default: write(text); break;
        }
    }
};

template<class Operation> int emit(void* state, Operation operation) noexcept {
    auto& rtf = *static_cast<Rtf*>(state);
    try {
        operation(rtf);
        return rtf.tooComplex() ? 1 : 0;
    } catch (const std::bad_alloc&) {
        return 1;
    }
}

} // namespace

RenderedMarkdown renderMarkdown(std::wstring_view text, int widthDip, Appearance appearance) {
    if (text.size() > markdownByteLimit) return {};
    Rtf rtf(widthDip, appearance);
    const MD_PARSER parser{
        0, MD_DIALECT_GITHUB | MD_FLAG_NOHTML,
        [](MD_BLOCKTYPE type, void* detail, void* state) { return emit(state, [&](Rtf& r) { r.enter(type, detail); }); },
        [](MD_BLOCKTYPE type, void*, void* state) { return emit(state, [&](Rtf& r) { r.leave(type); }); },
        [](MD_SPANTYPE type, void* detail, void* state) { return emit(state, [&](Rtf& r) { r.span(type, detail); }); },
        [](MD_SPANTYPE type, void*, void* state) { return emit(state, [&](Rtf& r) { r.endSpan(type); }); },
        [](MD_TEXTTYPE type, const MD_CHAR* text, MD_SIZE size, void* state) {
            return emit(state, [&](Rtf& r) { r.text(type, {text, size}); });
        }, nullptr, nullptr
    };
    if (md_parse(text.empty() ? L"" : text.data(), static_cast<MD_SIZE>(text.size()), &parser, &rtf) != 0) return {};
    rtf.out += '}';
    return {std::move(rtf.out), std::move(rtf.links), std::move(rtf.headings)};
}

} // namespace sidebar
#line 10 "preview/renderer.cpp"
#line 1 "preview/mermaid_picture.cpp"
#line 2 "preview/mermaid_picture.cpp"

#line 1 "preview/third_party/tinta/mermaid.h"
#ifndef TINTA_MERMAID_H
#define TINTA_MERMAID_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace mermaid {

enum class Direction {
    TopToBottom,
    BottomToTop,
    LeftToRight,
    RightToLeft,
};

enum class NodeShape {
    Rectangle,
    RoundedRectangle,
    Diamond,
    Stadium,
    Circle,
    Hexagon,
    Asymmetric,  // id>text]: a rectangle notched in on its left side
};

struct Color {
    uint32_t rgb = 0;
    float alpha = 1.0f;
};

struct Style {
    bool hasFill = false;
    bool hasStroke = false;
    bool hasText = false;
    bool hasStrokeWidth = false;
    Color fill;
    Color stroke;
    Color text;
    float strokeWidth = 1.0f;
};

struct Node {
    std::string id;
    std::string label;
    NodeShape shape = NodeShape::Rectangle;
    std::string className;
    Style style;
    size_t sourceOffset = 0;
};

struct Edge {
    size_t from = 0;
    size_t to = 0;
    std::string label;
    bool directed = true;
    bool dashed = false;
    float strokeScale = 1.0f;
    bool bidirectional = false;
};

struct Subgraph {
    std::string id;
    std::string label;
    size_t parent = SIZE_MAX;    // enclosing subgraph, SIZE_MAX = top level
    std::vector<size_t> nodes;   // nodes first defined inside this subgraph
    bool hasDirection = false;   // a "direction" statement of its own (#326)
    Direction direction = Direction::TopToBottom;
    Style style;
};

struct Diagram {
    Direction direction = Direction::TopToBottom;
    std::vector<Node> nodes;
    std::vector<Edge> edges;
    std::vector<Subgraph> subgraphs;
    std::unordered_map<std::string, Style> classStyles;
};

struct ParseResult {
    Diagram diagram;
    bool success = false;
    size_t errorLine = 0;
    std::string error;
};

struct Size {
    float width = 0.0f;
    float height = 0.0f;
};

struct Rect {
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
};

struct Point {
    float x = 0.0f;
    float y = 0.0f;
};

inline bool isEmpty(const Rect& rect) { return rect.right < rect.left; }

// The distances a flowchart is laid out and drawn with
struct LayoutOptions {
    float nodeGap = 0.0f;       // between two nodes of a rank
    float rankGap = 0.0f;       // between two ranks
    // Group boxes: the room around a group's members, the title strip above
    // them, and the least distance between the boxes of two groups
    float groupPad = 0.0f;
    float groupTitle = 0.0f;
    float groupGap = 0.0f;
    // The width each subgraph's title takes (none: no least width). A block
    // is made as wide, where its nodes alone would leave the title to wrap
    std::vector<float> groupTitles;
    // Edge labels, one size per edge (none or zero: no label). A rank gap is
    // at least as long as a label that sits in it, plus labelRankGap
    std::vector<Size> edgeLabels;
    float labelRankGap = 0.0f;
    float labelStep = 0.0f;     // between two labels pushed apart
    // An edge that cannot run straight to the next rank takes a lane beside
    // the nodes: lane n runs (laneStart + n * laneStep) * laneScale away
    float laneStart = 0.0f;
    float laneStep = 0.0f;
    float laneScale = 1.0f;
    float arrow = 0.0f;         // room an arrowhead needs around a line
};

// What the viewer and the exports use, at a scale
LayoutOptions drawingOptions(float scale);

struct Layout {
    std::vector<Rect> nodes;
    // Layer index per node, counted inside the layout the node is part of
    std::vector<size_t> ranks;
    // A subgraph with a direction of its own and no edge across its border
    // is laid out on its own and set into its parent as one block (#326).
    // blocks: such subgraphs. scopes: per node, the layout it is part of,
    // 0 for the diagram's and s + 1 for subgraph s. directions: per node,
    // the direction of that layout
    std::vector<bool> blocks;
    std::vector<size_t> scopes;
    std::vector<Direction> directions;
    // Per subgraph: the layout it lies in, numbered as in scopes, and for a
    // block its rank there
    std::vector<size_t> groupScopes;
    std::vector<size_t> groupRanks;
    std::vector<Rect> groups;   // box per subgraph; isEmpty() with no nodes
    float width = 0.0f;         // the nodes' extent; group boxes reach past it
    float height = 0.0f;
};

struct EdgeRoute {
    std::vector<Point> points;
    bool hasLabel = false;
    Rect label;
};

// A layout moved to where it is drawn
struct Placement {
    std::vector<Rect> nodes;
    std::vector<Rect> groups;       // isEmpty() for a subgraph with no nodes
    std::vector<EdgeRoute> edges;   // empty points for an edge left out
};

ParseResult parse(std::string_view source);
Layout layout(const Diagram& diagram, const std::vector<Size>& nodeSizes,
              const LayoutOptions& options);
Layout layout(const Diagram& diagram, const std::vector<Size>& nodeSizes,
              float nodeGap, float rankGap);
Placement place(const Diagram& diagram, const Layout& layout,
                const LayoutOptions& options, float originX, float originY);

// How far a node's left side is notched in at mid-height. Mermaid draws the
// asymmetric shape through (0,0) (w,0) (w,h) (0,h) and (h/2,h/2); its label
// and edges keep to the rectangle beside the notch.
inline float leftNotch(NodeShape shape, float height) {
    return shape == NodeShape::Asymmetric ? height * 0.5f : 0.0f;
}

} // namespace mermaid

#endif // TINTA_MERMAID_H
#line 4 "preview/mermaid_picture.cpp"
#include <windows.h>
#include <ole2.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <memory>
#include <vector>

namespace sidebar {
namespace {

namespace gdi = Gdiplus;

struct DrawingSession {
    ULONG_PTR token{};

    DrawingSession() {
        gdi::GdiplusStartupInput input;
        input.SuppressExternalCodecs = TRUE;
        if (gdi::GdiplusStartup(&token, &input, nullptr) != gdi::Ok) token = 0;
    }
    ~DrawingSession() { if (token) gdi::GdiplusShutdown(token); }
};

std::wstring wideLabel(std::string_view utf8) {
    if (utf8.empty()) return {};
    const int size = static_cast<int>(utf8.size());
    std::wstring label(static_cast<std::size_t>(MultiByteToWideChar(CP_UTF8, 0, utf8.data(), size, nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), size, label.data(), static_cast<int>(label.size()));
    return label;
}

struct Label {
    std::wstring text;
    mermaid::Size size;
};

Label measure(gdi::Graphics& graphics, const gdi::Font& font, const gdi::StringFormat& format, std::string_view source) {
    Label label{wideLabel(source), {}};
    gdi::RectF size;
    if (!label.text.empty() && graphics.MeasureString(label.text.data(), static_cast<int>(label.text.size()),
            &font, gdi::PointF{}, &format, &size) == gdi::Ok) label.size = {size.Width, size.Height};
    return label;
}

gdi::Color color(Color value) { return {255, value.red, value.green, value.blue}; }

gdi::Color color(mermaid::Color value) {
    return gdi::Color((static_cast<DWORD>(std::lround(value.alpha * 255.0f)) << 24) | value.rgb);
}

gdi::RectF rect(mermaid::Rect value) {
    return {value.left, value.top, value.right - value.left, value.bottom - value.top};
}

void drawLabel(gdi::Graphics& graphics, const gdi::Font& font, const gdi::StringFormat& format,
               const Label& label, const gdi::RectF& area, gdi::Color ink) {
    if (label.text.empty()) return;
    const gdi::SolidBrush brush(ink);
    graphics.DrawString(label.text.data(), static_cast<int>(label.text.size()), &font, area, &format, &brush);
}

void shapePath(gdi::GraphicsPath& path, const gdi::RectF& area, mermaid::NodeShape shape) {
    const float left = area.X, right = area.GetRight(), top = area.Y, bottom = area.GetBottom();
    const float x = area.X + area.Width / 2, y = area.Y + area.Height / 2;
    switch (shape) {
    case mermaid::NodeShape::Circle:
        path.AddEllipse(area);
        break;
    case mermaid::NodeShape::RoundedRectangle:
    case mermaid::NodeShape::Stadium: {
        const float diameter = shape == mermaid::NodeShape::Stadium ? std::min(area.Height, area.Width) : 12.0f;
        path.AddArc(left, top, diameter, diameter, 180, 90);
        path.AddArc(right - diameter, top, diameter, diameter, 270, 90);
        path.AddArc(right - diameter, bottom - diameter, diameter, diameter, 0, 90);
        path.AddArc(left, bottom - diameter, diameter, diameter, 90, 90);
        path.CloseFigure();
        break;
    }
    case mermaid::NodeShape::Diamond: {
        const gdi::PointF points[]{{left, y}, {x, top}, {right, y}, {x, bottom}};
        path.AddPolygon(points, static_cast<INT>(std::size(points)));
        break;
    }
    case mermaid::NodeShape::Hexagon: {
        const float inset = std::min(12.0f, area.Width / 4);
        const gdi::PointF points[]{{left, y}, {left + inset, top}, {right - inset, top},
                                  {right, y}, {right - inset, bottom}, {left + inset, bottom}};
        path.AddPolygon(points, static_cast<INT>(std::size(points)));
        break;
    }
    case mermaid::NodeShape::Asymmetric: {
        const gdi::PointF points[]{{left, top}, {right, top}, {right, bottom}, {left, bottom},
                                  {left + mermaid::leftNotch(shape, area.Height), y}};
        path.AddPolygon(points, static_cast<INT>(std::size(points)));
        break;
    }
    case mermaid::NodeShape::Rectangle:
        path.AddRectangle(area);
        break;
    }
}

void drawShape(gdi::Graphics& graphics, const gdi::RectF& area, mermaid::NodeShape shape,
               const mermaid::Style& style, Color background, Color outline) {
    const gdi::SolidBrush fill(style.hasFill ? color(style.fill) : color(background));
    const float width = style.hasStrokeWidth ? std::clamp(style.strokeWidth, 0.0f, 5.0f) : 1.2f;
    const gdi::Pen pen(style.hasStroke ? color(style.stroke) : color(outline), width);
    gdi::GraphicsPath path;
    shapePath(path, area, shape);
    graphics.FillPath(&fill, &path);
    if (width > 0) graphics.DrawPath(&pen, &path);
}

void arrow(gdi::Graphics& graphics, const gdi::Brush& brush, gdi::PointF tip, gdi::PointF previous) {
    const float dx = tip.X - previous.X, dy = tip.Y - previous.Y;
    const float length = std::hypot(dx, dy);
    if (length < 0.1f) return;
    const float x = dx / length, y = dy / length;
    const gdi::PointF points[]{tip, {tip.X - 8 * x + 4 * y, tip.Y - 8 * y - 4 * x},
                                   {tip.X - 8 * x - 4 * y, tip.Y - 8 * y + 4 * x}};
    graphics.FillPolygon(&brush, points, static_cast<INT>(std::size(points)));
}

void drawEdge(gdi::Graphics& graphics, const mermaid::Edge& edge, const mermaid::EdgeRoute& route, Color ink) {
    std::vector<gdi::PointF> points;
    for (const auto point : route.points) {
        if (points.empty() || points.back().X != point.x || points.back().Y != point.y) points.emplace_back(point.x, point.y);
    }
    if (points.size() < 2) return;
    gdi::Pen pen(color(ink), 1.4f * edge.strokeScale);
    pen.SetLineJoin(gdi::LineJoinRound);
    if (edge.dashed) pen.SetDashStyle(gdi::DashStyleDash);
    graphics.DrawLines(&pen, points.data(), static_cast<INT>(points.size()));
    const gdi::SolidBrush brush(color(ink));
    if (edge.directed) arrow(graphics, brush, points.back(), points[points.size() - 2]);
    if (edge.bidirectional) arrow(graphics, brush, points.front(), points[1]);
}

std::string metafileRtf(gdi::Metafile& metafile, int widthDip, int heightDip) {
    const std::unique_ptr<std::remove_pointer_t<HENHMETAFILE>, decltype(&DeleteEnhMetaFile)> drawing(
        metafile.GetHENHMETAFILE(), DeleteEnhMetaFile);
    if (!drawing) return {};
    const auto count = GetEnhMetaFileBits(drawing.get(), 0, nullptr);
    if (count == 0 || count > 256 * 1024) return {};
    std::vector<BYTE> data(count);
    if (GetEnhMetaFileBits(drawing.get(), count, data.data()) != count) return {};

    std::string out = "{\\pict\\emfblip\\picw" + std::to_string(widthDip) +
        "\\pich" + std::to_string(heightDip) + "\\picwgoal" + std::to_string(widthDip * 15) +
        "\\pichgoal" + std::to_string(heightDip * 15) + '\n';
    out.reserve(out.size() + data.size() * 2 + 1);
    constexpr char hex[] = "0123456789abcdef";
    for (const auto byte : data) {
        out += hex[byte >> 4];
        out += hex[byte & 15];
    }
    out += '}';
    return out;
}

// Both diagram types embed the same vector format, which RichEdit can scale at the editor's DPI.
template<class Draw>
std::string recordPicture(int width, int height, const Palette& colors, Draw draw) {
    const HDC screen = GetDC(nullptr);
    if (!screen) return {};
    gdi::Metafile metafile(screen, gdi::Rect{0, 0, width, height},
                           gdi::MetafileFrameUnitPixel, gdi::EmfTypeEmfPlusDual);
    ReleaseDC(nullptr, screen);
    {
        gdi::Graphics graphics(&metafile);
        if (graphics.GetLastStatus() != gdi::Ok) return {};
        graphics.Clear(color(colors.canvas));
        graphics.SetPageUnit(gdi::UnitPixel);
        graphics.SetSmoothingMode(gdi::SmoothingModeAntiAlias);
        graphics.SetTextRenderingHint(gdi::TextRenderingHintAntiAliasGridFit);
        draw(graphics);
    }
    return metafileRtf(metafile, width, height);
}

std::wstring_view trimSequenceLine(std::wstring_view text) {
    const auto first = text.find_first_not_of(L" \t\r\n");
    return first == text.npos ? std::wstring_view{} : text.substr(first, text.find_last_not_of(L" \t\r\n") - first + 1);
}

struct Sequence {
    enum class Kind { Message, Alt, Else, End };
    struct Participant { std::wstring_view id, label; };
    struct Event {
        Kind kind;
        std::wstring_view label;
        size_t from{}, to{};
        bool dashed{};
    };
    std::vector<Participant> people;
    std::vector<Event> events;
};

bool parseSequence(std::wstring_view source, Sequence& seq) {
    auto participant = [&](std::wstring_view id) -> size_t {
        if (id.empty() || id.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != id.npos)
            return SIZE_MAX;
        for (size_t i = 0; i < seq.people.size(); ++i)
            if (seq.people[i].id == id) return i;
        if (seq.people.size() >= 16) return SIZE_MAX;
        seq.people.push_back({id, id});
        return seq.people.size() - 1;
    };
    bool header = false, branch = false, hasMessage = false;
    while (!source.empty()) {
        const auto end = source.find(L'\n');
        auto line = trimSequenceLine(source.substr(0, end));
        source.remove_prefix(end == source.npos ? source.size() : end + 1);
        if (line.empty() || line.starts_with(L"%%")) continue;
        if (!header) {
            if (line != L"sequenceDiagram") return false;
            header = true;
            continue;
        }
        if (seq.events.size() >= 200) return false;
        auto tokenEnd = line.find_first_of(L" \t");
        auto token = line.substr(0, tokenEnd);
        auto rest = tokenEnd == line.npos ? std::wstring_view{} : trimSequenceLine(line.substr(tokenEnd));
        if (token == L"participant") {
            auto idEnd = rest.find_first_of(L" \t");
            size_t index = participant(rest.substr(0, idEnd));
            if (index == SIZE_MAX) return false;
            if (idEnd != rest.npos) {
                auto alias = trimSequenceLine(rest.substr(idEnd));
                if (!alias.starts_with(L"as ") && !alias.starts_with(L"as\t")) return false;
                alias = trimSequenceLine(alias.substr(3));
                if (alias.empty()) return false;
                seq.people[index].label = alias;
            }
        } else if (token == L"alt" || token == L"else") {
            if ((token == L"alt") == branch || rest.empty()) return false;
            branch = true;
            seq.events.push_back({token == L"alt" ? Sequence::Kind::Alt : Sequence::Kind::Else, rest});
        } else if (line == L"end") {
            if (!branch) return false;
            branch = false;
            seq.events.push_back({Sequence::Kind::End, {}});
        } else {
            const auto dash = line.find(L'-'), colon = line.find(L':');
            if (dash == line.npos || colon == line.npos || colon <= dash) return false;
            auto arrowText = line.substr(dash, colon - dash);
            const bool dashed = arrowText.starts_with(L"-->>");
            if (!dashed && !arrowText.starts_with(L"->>")) return false;
            const size_t from = participant(trimSequenceLine(line.substr(0, dash)));
            const size_t to = participant(trimSequenceLine(arrowText.substr(dashed ? 4 : 3)));
            auto label = trimSequenceLine(line.substr(colon + 1));
            if (from == SIZE_MAX || to == SIZE_MAX || label.empty()) return false;
            seq.events.push_back({Sequence::Kind::Message, label, from, to, dashed});
            hasMessage = true;
        }
    }
    return hasMessage && !branch;
}

std::string sequencePicture(const Sequence& seq, int widthDip, const Palette& colors,
                            gdi::Graphics& sizing, const gdi::Font& font) {
    const int width = std::min(widthDip, 1400);
    const float margin = 6, gap = 4;
    const float column = (width - 2 * margin) / static_cast<float>(seq.people.size());
    if (column < 28) return {};
    const auto x = [&](size_t person) { return margin + (person + 0.5f) * column; };
    gdi::StringFormat format;
    format.SetAlignment(gdi::StringAlignmentCenter);
    format.SetLineAlignment(gdi::StringAlignmentCenter);
    auto textSize = [&](std::wstring_view text, float available) {
        gdi::RectF bounds;
        sizing.MeasureString(text.data(), static_cast<INT>(text.size()), &font,
                             gdi::RectF(0, 0, available, 8192), &format, &bounds);
        return mermaid::Size{std::min(available, std::ceil(bounds.Width) + 2), std::ceil(bounds.Height) + 4};
    };
    float header = 32;
    for (const auto& p : seq.people)
        header = std::max(header, textSize(p.label, column - gap - 4).height + 4);

    struct Row { std::wstring label; gdi::RectF area; float lineY; };
    std::vector<Row> rows;
    float y = margin + header + 8;
    for (const auto& event : seq.events) {
        Row row{};
        row.label = event.label;
        if (event.kind == Sequence::Kind::Message) {
            const float available = width - 4 * margin;
            auto size = textSize(row.label, available);
            float center = (x(event.from) + x(event.to)) * 0.5f;
            const float left = std::clamp(center - size.width * 0.5f, 2 * margin, width - 2 * margin - size.width);
            row.area = {left, y, size.width, size.height};
            row.lineY = row.area.GetBottom() + 3;
            y = row.lineY + (event.from == event.to ? 21 : 10);
        } else if (event.kind != Sequence::Kind::End) {
            row.label.insert(0, event.kind == Sequence::Kind::Alt ? L"alt   " : L"else   ");
            const float available = width - 4 * margin;
            auto size = textSize(row.label, available);
            row.area = {2 * margin, y, available, size.height + 2};
            y = row.area.GetBottom() + 4;
        } else {
            row.lineY = y;
            y += 8;
        }
        if (y > 3200) return {};
        rows.push_back(std::move(row));
    }
    const int height = static_cast<int>(std::ceil(y + margin));
    return recordPicture(width, height, colors, [&](gdi::Graphics& graphics) {
        gdi::Pen lifeline(color(colors.border), 1), solid(color(colors.secondary), 1.4f),
                 dashed(color(colors.secondary), 1.4f), frame(color(colors.link), 1);
        lifeline.SetDashStyle(gdi::DashStyleDot);
        dashed.SetDashStyle(gdi::DashStyleDash);
        gdi::SolidBrush ink(color(colors.text)), arrowInk(color(colors.secondary)), canvas(color(colors.canvas)), band(color(colors.code));
        auto text = [&](std::wstring_view label, const gdi::RectF& area) {
            graphics.DrawString(label.data(), static_cast<INT>(label.size()), &font, area, &format, &ink);
        };
        for (size_t i = 0; i < seq.people.size(); ++i) {
            const float cx = x(i);
            graphics.DrawLine(&lifeline, cx, margin + header, cx, y);
            gdi::RectF box(cx - (column - gap) / 2, margin, column - gap, header);
            drawShape(graphics, box, mermaid::NodeShape::Rectangle, {}, colors.code, colors.link);
            box.Inflate(-2, 0);
            text(seq.people[i].label, box);
        }
        float branchTop = 0;
        for (size_t i = 0; i < rows.size(); ++i) {
            const auto& event = seq.events[i];
            const auto& row = rows[i];
            if (event.kind == Sequence::Kind::Message) {
                graphics.FillRectangle(&canvas, row.area);
                text(row.label, row.area);
                const auto* pen = event.dashed ? &dashed : &solid;
                const float a = x(event.from), b = x(event.to), line = row.lineY;
                if (a == b) {
                    const float side = a + (event.from + 1 == seq.people.size() ? -1 : 1) * std::min(24.0f, column / 2 - 2);
                    const gdi::PointF loop[]{{a, line}, {side, line}, {side, line + 12}, {a, line + 12}};
                    graphics.DrawLines(pen, loop, 4);
                    arrow(graphics, arrowInk, loop[3], loop[2]);
                } else {
                    graphics.DrawLine(pen, a, line, b, line);
                    arrow(graphics, arrowInk, {b, line}, {a, line});
                }
            } else if (event.kind == Sequence::Kind::End) {
                graphics.DrawRectangle(&frame, margin, branchTop, width - 2 * margin, row.lineY - branchTop);
            } else {
                graphics.FillRectangle(&band, margin, row.area.Y, width - 2 * margin, row.area.Height);
                if (event.kind == Sequence::Kind::Alt) branchTop = row.area.Y;
                else graphics.DrawLine(&dashed, margin, row.area.Y, width - margin, row.area.Y);
                text(row.label, row.area);
            }
        }
    });
}

} // namespace

std::string mermaidPicture(std::wstring_view source, int widthDip, Appearance appearance) {
    if (source.empty() || source.size() > 16 * 1024 || widthDip < 100) return {};

    // A rendering call owns GDI+ so its shutdown runs outside DLL detach.
    const DrawingSession drawing;
    if (!drawing.token) return {};
    const gdi::Font nodeFont(L"Segoe UI", 16, gdi::FontStyleRegular, gdi::UnitPixel);
    const gdi::Font detailFont(L"Segoe UI", 14, gdi::FontStyleRegular, gdi::UnitPixel);
    gdi::StringFormat format(gdi::StringFormatFlagsNoWrap | gdi::StringFormatFlagsNoClip);
    format.SetAlignment(gdi::StringAlignmentCenter);
    format.SetLineAlignment(gdi::StringAlignmentCenter);
    gdi::Bitmap sizingSurface(1, 1, PixelFormat32bppPARGB);
    gdi::Graphics sizing(&sizingSurface);
    sizing.SetPageUnit(gdi::UnitPixel);
    const auto colors = palette(appearance);
    Sequence seq;
    if (parseSequence(source, seq)) return sequencePicture(seq, widthDip, colors, sizing, detailFont);
    const int length = static_cast<int>(source.size());
    const int utf8Length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, source.data(), length, nullptr, 0, nullptr, nullptr);
    if (!utf8Length) return {};
    std::string utf8(static_cast<std::size_t>(utf8Length), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, source.data(), length, utf8.data(), utf8Length, nullptr, nullptr);
    auto parsed = mermaid::parse(utf8);
    auto& diagram = parsed.diagram;
    if (!parsed.success || diagram.nodes.size() > 100 || diagram.edges.size() > 200 || diagram.subgraphs.size() > 20) return {};
    auto options = mermaid::drawingOptions(1);
    options.rankGap = 52;
    std::vector<Label> nodes, groups, edges;
    std::vector<mermaid::Size> nodeSizes;
    for (const auto& node : diagram.nodes) {
        const auto& label = nodes.emplace_back(measure(sizing, nodeFont, format, node.label));
        const auto shape = node.shape;
        float width = std::max(64.0f, label.size.width + 26), height = std::max(36.0f, label.size.height + 16);
        if (shape == mermaid::NodeShape::Diamond) { width *= 1.6f; height *= 1.6f; }
        if (shape == mermaid::NodeShape::Circle) width = height = std::hypot(width, height);
        if (shape == mermaid::NodeShape::Asymmetric) width += mermaid::leftNotch(shape, height);
        nodeSizes.push_back({width, height});
    }
    for (const auto& group : diagram.subgraphs) {
        const auto& label = groups.emplace_back(measure(sizing, detailFont, format, group.label));
        options.groupTitle = std::max(options.groupTitle, label.size.height + 4);
        options.groupTitles.push_back(label.size.width + 2 * options.groupPad);
    }
    for (const auto& edge : diagram.edges) {
        const auto& label = edges.emplace_back(measure(sizing, detailFont, format, edge.label));
        options.edgeLabels.push_back(label.text.empty() ? label.size : mermaid::Size{label.size.width + 8, label.size.height + 4});
    }

    constexpr float padding = 10;
    struct FlowPicture {
        mermaid::Placement placed;
        mermaid::Rect extent;
        float width, height, fit;
    };
    auto arrange = [&](bool sideTitles) {
        // Reserve a title column in a reflowed chart. Incoming vertical arrows can
        // then cross nested frames without passing through their captions.
        auto slots = nodeSizes;
        float titleColumn = 0;
        if (sideTitles && !groups.empty()) {
            titleColumn = *std::max_element(options.groupTitles.begin(), options.groupTitles.end());
            for (auto& slot : slots) slot.width += titleColumn;
        }
        for (size_t i = 0; i < diagram.subgraphs.size(); ++i) {
            const auto& members = diagram.subgraphs[i].nodes;
            if (members.size() == 1)
                slots[members[0]].width = std::max(slots[members[0]].width, groups[i].size.width);
        }
        auto layout = mermaid::layout(diagram, slots, options);
        // Keep the measured node size and connect to its visible outline.
        for (size_t i = 0; i < layout.nodes.size(); ++i) {
            auto& area = layout.nodes[i];
            area.left += (slots[i].width - nodeSizes[i].width + titleColumn) * 0.5f;
            area.right = area.left + nodeSizes[i].width;
        }
        FlowPicture picture{};
        picture.placed = mermaid::place(diagram, layout, options, 0, 0);
        picture.placed.groups = std::move(layout.groups);
        if (picture.placed.nodes.empty()) return picture;
        auto& extent = picture.extent = picture.placed.nodes.front();
        const auto include = [&](mermaid::Rect area) {
            if (mermaid::isEmpty(area)) return;
            extent.left = std::min(extent.left, area.left);
            extent.top = std::min(extent.top, area.top);
            extent.right = std::max(extent.right, area.right);
            extent.bottom = std::max(extent.bottom, area.bottom);
        };
        for (const auto area : picture.placed.nodes) include(area);
        for (const auto area : picture.placed.groups) include(area);
        for (const auto& route : picture.placed.edges) {
            for (const auto point : route.points) include({point.x, point.y, point.x, point.y});
            if (route.hasLabel) include(route.label);
        }
        picture.width = extent.right - extent.left + 2 * padding;
        picture.height = extent.bottom - extent.top + 2 * padding;
        picture.fit = std::min({1.0f, static_cast<float>(std::min(widthDip, 1400)) / picture.width,
                                1600.0f / picture.height});
        return picture;
    };
    auto picture = arrange(false);
    bool sideTitles = false;
    using Direction = mermaid::Direction;
    if (picture.fit < 0.8f && (diagram.direction == Direction::LeftToRight || diagram.direction == Direction::RightToLeft)) {
        diagram.direction = diagram.direction == Direction::LeftToRight ? Direction::TopToBottom : Direction::BottomToTop;
        auto vertical = arrange(true);
        if (vertical.fit > picture.fit) {
            picture = std::move(vertical);
            sideTitles = true;
        }
    }
    const auto& [placed, extent, width, height, fit] = picture;
    if (fit < 0.45f) return {};
    const int displayWidth = static_cast<int>(std::ceil(width * fit)), displayHeight = static_cast<int>(std::ceil(height * fit));
    return recordPicture(displayWidth, displayHeight, colors, [&](gdi::Graphics& graphics) {
        const gdi::Matrix transform(fit, 0, 0, fit, (padding - extent.left) * fit, (padding - extent.top) * fit);
        graphics.SetTransform(&transform);

        for (std::size_t i = 0; i < placed.groups.size(); ++i) {
            if (mermaid::isEmpty(placed.groups[i])) continue;
            auto area = rect(placed.groups[i]);
            const auto& style = diagram.subgraphs[i].style;
            drawShape(graphics, area, mermaid::NodeShape::Rectangle, style, colors.surface, colors.border);
            area.Height = options.groupTitle;
            if (sideTitles) {
                area.X += options.groupPad;
                area.Width = groups[i].size.width + 2;
            }
            drawLabel(graphics, detailFont, format, groups[i], area, style.hasText ? color(style.text) : color(colors.text));
        }
        for (std::size_t i = 0; i < placed.edges.size(); ++i) drawEdge(graphics, diagram.edges[i], placed.edges[i], colors.secondary);
        for (std::size_t i = 0; i < placed.nodes.size(); ++i) {
            auto area = rect(placed.nodes[i]);
            const auto& node = diagram.nodes[i];
            drawShape(graphics, area, node.shape, node.style, colors.code, colors.link);
            const float notch = mermaid::leftNotch(node.shape, area.Height);
            area.X += notch;
            area.Width -= notch;
            drawLabel(graphics, nodeFont, format, nodes[i], area, node.style.hasText ? color(node.style.text) : color(colors.text));
        }
        const gdi::SolidBrush back(color(colors.canvas));
        for (std::size_t i = 0; i < placed.edges.size(); ++i) {
            const auto& route = placed.edges[i];
            if (!route.hasLabel) continue;
            const auto area = rect(route.label);
            graphics.FillRectangle(&back, area);
            drawLabel(graphics, detailFont, format, edges[i], area, color(colors.text));
        }
    });
}

} // namespace sidebar
#line 11 "preview/renderer.cpp"
#line 1 "preview/third_party/tinta/mermaid.cpp"
/*
MIT License

Copyright (c) 2024 oipoistar

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

#line 26 "preview/third_party/tinta/mermaid.cpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <limits>
#include <numeric>
#include <unordered_map>
#include <unordered_set>

namespace mermaid {
namespace {

struct NodeSpec {
    std::string id;
    std::string label;
    NodeShape shape = NodeShape::Rectangle;
    std::string className;
    bool hasDefinition = false;
    size_t sourceOffset = 0;
};

struct ArrowSpec {
    bool directed = true;
    bool dashed = false;
    float strokeScale = 1.0f;
    std::string label;
    bool bidirectional = false;
};

struct Delimiter {
    std::string_view open;
    std::string_view close;
    NodeShape shape;
};

constexpr Delimiter kDelimiters[] = {
    { "((", "))", NodeShape::Circle },
    { "([", "])", NodeShape::Stadium },
    { "[(", ")]", NodeShape::RoundedRectangle },
    { "[[", "]]", NodeShape::Rectangle },
    { "{{", "}}", NodeShape::Hexagon },
    { "[/", "/]", NodeShape::Rectangle },
    { "[\\", "\\]", NodeShape::Rectangle },
    { ">", "]", NodeShape::Asymmetric },
    { "(", ")", NodeShape::RoundedRectangle },
    { "{", "}", NodeShape::Diamond },
    { "[", "]", NodeShape::Rectangle },
};

bool isSpace(char c) {
    return std::isspace(static_cast<unsigned char>(c)) != 0;
}

char lowerAscii(char c) {
    if (c >= 'A' && c <= 'Z') return static_cast<char>(c - 'A' + 'a');
    return c;
}

std::string_view trim(std::string_view value) {
    while (!value.empty() && isSpace(value.front())) value.remove_prefix(1);
    while (!value.empty() && isSpace(value.back())) value.remove_suffix(1);
    return value;
}

bool equalsIgnoreCase(std::string_view left, std::string_view right) {
    if (left.size() != right.size()) return false;
    for (size_t i = 0; i < left.size(); i++) {
        if (lowerAscii(left[i]) != lowerAscii(right[i])) return false;
    }
    return true;
}

[[maybe_unused]] bool startsWithIgnoreCase(std::string_view value, std::string_view prefix) {
    return value.size() >= prefix.size() &&
        equalsIgnoreCase(value.substr(0, prefix.size()), prefix);
}

bool startsWithAt(std::string_view value, size_t position, std::string_view prefix) {
    return position <= value.size() &&
        value.size() - position >= prefix.size() &&
        value.substr(position, prefix.size()) == prefix;
}

void skipSpaces(std::string_view value, size_t& position) {
    while (position < value.size() && isSpace(value[position])) position++;
}

std::string_view readWord(std::string_view value, size_t& position) {
    skipSpaces(value, position);
    size_t start = position;
    while (position < value.size() && !isSpace(value[position])) position++;
    return value.substr(start, position - start);
}

// A Mermaid link. A longer one (--->, ===>, -..->, ----) is the same edge
// as its short form: Mermaid stretches it over more ranks, which Tinta's
// layout does not, since an edge across ranks would go round them.
struct Link {
    size_t length = 0;         // 0: no whole link here
    bool unsupported = false;  // circle or cross ends, ~~~: not drawn
    bool directed = false;
    bool bidirectional = false;
    bool dashed = false;
    float strokeScale = 1.0f;
};

// The link at position, or the end of dotted edge text (.->, ..-) when
// dottedEnd is set
Link linkAt(std::string_view value, size_t position, bool dottedEnd = false) {
    auto at = [&](size_t i) { return i < value.size() ? value[i] : '\0'; };
    Link link;
    const bool bidirectional = !dottedEnd && at(position) == '<';
    const size_t start = position + (bidirectional ? 1 : 0);
    size_t end = start;
    const char first = at(start);
    if (dottedEnd || (first == '-' && at(start + 1) == '.')) {
        // Dotted: -.- and -.->, with any number of dots
        end = dottedEnd ? start : start + 1;
        if (at(end) != '.') return link;
        while (at(end) == '.') end++;
        if (at(end) != '-') return link;  // "-." opens dotted edge text
        end++;
        link.dashed = true;
    } else if (first == '-' || first == '=') {
        // Solid and thick: two or more before a '>', three or more open
        while (at(end) == first) end++;
        if (end - start < 2) return link;
        link.strokeScale = first == '=' ? 2.0f : 1.0f;
        if (at(end) != '>' && end - start < 3) {
            // "--" and "==" open edge text, but --o and --x are ends
            link.unsupported = at(end) == 'o' || at(end) == 'x';
            return link;
        }
    } else {
        while (at(end) == '~') end++;
        link.unsupported = end - position >= 3;  // ~~~, an invisible link
        return link;
    }
    if (at(end) == '>') {
        link.directed = true;
        end++;
    } else if (at(end) == 'o' || at(end) == 'x') {
        link.unsupported = true;
        return link;
    }
    if (bidirectional && !link.directed) return {};
    link.bidirectional = bidirectional;
    link.length = end - position;
    return link;
}

// "-- text -->", "== text ==>" and "-. text .->" open with two characters
bool opensLinkText(std::string_view value, size_t position) {
    return startsWithAt(value, position, "--") || startsWithAt(value, position, "==") ||
           startsWithAt(value, position, "-.");
}

bool isArrowAt(std::string_view value, size_t position) {
    const Link link = linkAt(value, position);
    return link.length > 0 || link.unsupported || opensLinkText(value, position);
}

// The ']' closing the unquoted label of an asymmetric node (id>text])
// whose '>' is at position, or npos. A '>' after anything but a node ID
// opens no label, nor does one that meets an arrow or the line's end first;
// a quoted label is kept whole by its quotes.
size_t asymmetricLabelEnd(std::string_view text, size_t position) {
    const auto before = static_cast<unsigned char>(position > 0 ? text[position - 1] : ' ');
    if (!std::isalnum(before) && before != '_' && before < 0x80) {
        return std::string_view::npos;
    }
    size_t i = position + 1;
    while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) i++;
    if (i < text.size() && (text[i] == '"' || text[i] == '\'')) {
        return std::string_view::npos;
    }
    for (; i < text.size() && text[i] != '\n'; i++) {
        if (text[i] == ']') return i;
        if (isArrowAt(text, i)) break;
    }
    return std::string_view::npos;
}

// A line break inside a double-quoted string, kept in the statement as one
// character of the same width (#281)
constexpr char kQuotedLineBreak = '\x1F';

std::string decodeLabel(std::string_view encoded) {
    std::string decoded;
    decoded.reserve(encoded.size());

    for (size_t i = 0; i < encoded.size();) {
        if (encoded[i] == kQuotedLineBreak) {
            // The label's own line break; the source's indentation and
            // line endings around it are not part of the text
            while (!decoded.empty() && isSpace(decoded.back())) decoded.pop_back();
            decoded.push_back('\n');
            i++;
            while (i < encoded.size() && isSpace(encoded[i])) i++;
            continue;
        }

        if (encoded[i] == '\\' && i + 1 < encoded.size()) {
            char next = encoded[i + 1];
            if (next == '"' || next == '\'' || next == '\\') {
                decoded.push_back(next);
                i += 2;
                continue;
            }
            if (next == 'n') {
                // Mermaid renders a literal \n in labels as a line break
                decoded.push_back('\n');
                i += 2;
                continue;
            }
        }

        if (encoded[i] == '<') {
            size_t close = encoded.find('>', i + 1);
            if (close != std::string_view::npos) {
                std::string_view tag = trim(encoded.substr(i + 1, close - i - 1));
                if (!tag.empty() && tag.back() == '/') {
                    tag.remove_suffix(1);
                    tag = trim(tag);
                }
                if (equalsIgnoreCase(tag, "br")) {
                    decoded.push_back('\n');
                    i = close + 1;
                    continue;
                }
            }
        }

        struct Entity {
            std::string_view encoded;
            std::string_view decoded;
        };
        constexpr Entity entities[] = {
            { "&amp;", "&" },
            { "&lt;", "<" },
            { "&gt;", ">" },
            { "&quot;", "\"" },
            { "&#39;", "'" },
        };

        bool matchedEntity = false;
        for (const auto& entity : entities) {
            if (startsWithAt(encoded, i, entity.encoded)) {
                decoded.append(entity.decoded);
                i += entity.encoded.size();
                matchedEntity = true;
                break;
            }
        }
        if (matchedEntity) continue;

        decoded.push_back(encoded[i]);
        i++;
    }

    return decoded;
}

bool parseHexDigit(char c, uint32_t& value) {
    if (c >= '0' && c <= '9') {
        value = static_cast<uint32_t>(c - '0');
        return true;
    }
    c = lowerAscii(c);
    if (c >= 'a' && c <= 'f') {
        value = static_cast<uint32_t>(c - 'a' + 10);
        return true;
    }
    return false;
}

bool parseColor(std::string_view value, Color& color) {
    value = trim(value);
    if (equalsIgnoreCase(value, "transparent") || equalsIgnoreCase(value, "none")) {
        color = {0, 0.0f};
        return true;
    }

    struct NamedColor {
        std::string_view name;
        uint32_t rgb;
    };
    constexpr NamedColor namedColors[] = {
        { "black", 0x000000 },
        { "white", 0xFFFFFF },
        { "red", 0xFF0000 },
        { "green", 0x008000 },
        { "blue", 0x0000FF },
        { "gray", 0x808080 },
        { "grey", 0x808080 },
        { "yellow", 0xFFFF00 },
        { "orange", 0xFFA500 },
        { "purple", 0x800080 },
    };
    for (const auto& named : namedColors) {
        if (equalsIgnoreCase(value, named.name)) {
            color = {named.rgb, 1.0f};
            return true;
        }
    }

    if (value.empty() || value.front() != '#') return false;
    value.remove_prefix(1);

    if (value.size() == 3 || value.size() == 4) {
        uint32_t components[4] = {};
        for (size_t i = 0; i < value.size(); i++) {
            if (!parseHexDigit(value[i], components[i])) return false;
            components[i] = components[i] * 17;
        }
        color.rgb = (components[0] << 16) | (components[1] << 8) | components[2];
        color.alpha = value.size() == 4 ? components[3] / 255.0f : 1.0f;
        return true;
    }

    if (value.size() == 6 || value.size() == 8) {
        uint32_t components[8] = {};
        for (size_t i = 0; i < value.size(); i++) {
            if (!parseHexDigit(value[i], components[i])) return false;
        }
        auto byteAt = [&](size_t index) {
            return (components[index] << 4) | components[index + 1];
        };
        color.rgb = (byteAt(0) << 16) | (byteAt(2) << 8) | byteAt(4);
        color.alpha = value.size() == 8 ? byteAt(6) / 255.0f : 1.0f;
        return true;
    }

    return false;
}

bool parseStrokeWidth(std::string_view value, float& width) {
    std::string text(trim(value));
    if (text.empty()) return false;

    errno = 0;
    char* end = nullptr;
    float parsed = std::strtof(text.c_str(), &end);
    if (end == text.c_str() || errno == ERANGE || !std::isfinite(parsed) || parsed < 0.0f) {
        return false;
    }
    while (*end != '\0' && isSpace(*end)) end++;
    if (*end != '\0' && std::string_view(end) != "px") return false;

    width = parsed;
    return true;
}

void mergeStyle(Style& target, const Style& source) {
    if (source.hasFill) {
        target.hasFill = true;
        target.fill = source.fill;
    }
    if (source.hasStroke) {
        target.hasStroke = true;
        target.stroke = source.stroke;
    }
    if (source.hasText) {
        target.hasText = true;
        target.text = source.text;
    }
    if (source.hasStrokeWidth) {
        target.hasStrokeWidth = true;
        target.strokeWidth = source.strokeWidth;
    }
}

bool parseStyleList(std::string_view value, Style& style, std::string& error) {
    size_t position = 0;
    while (position <= value.size()) {
        size_t comma = value.find(',', position);
        if (comma == std::string_view::npos) comma = value.size();
        std::string_view item = trim(value.substr(position, comma - position));
        if (!item.empty()) {
            size_t colon = item.find(':');
            if (colon == std::string_view::npos) {
                // Continuation of an unknown comma-valued property
                // (stroke-dasharray: 9,5): skip it like the property itself
                if (comma == value.size()) break;
                position = comma + 1;
                continue;
            }

            std::string_view key = trim(item.substr(0, colon));
            std::string_view styleValue = trim(item.substr(colon + 1));
            Color color;

            if (equalsIgnoreCase(key, "fill")) {
                if (!parseColor(styleValue, color)) {
                    error = "Invalid fill color";
                    return false;
                }
                style.hasFill = true;
                style.fill = color;
            } else if (equalsIgnoreCase(key, "stroke")) {
                if (!parseColor(styleValue, color)) {
                    error = "Invalid stroke color";
                    return false;
                }
                style.hasStroke = true;
                style.stroke = color;
            } else if (equalsIgnoreCase(key, "color")) {
                if (!parseColor(styleValue, color)) {
                    error = "Invalid text color";
                    return false;
                }
                style.hasText = true;
                style.text = color;
            } else if (equalsIgnoreCase(key, "stroke-width")) {
                if (!parseStrokeWidth(styleValue, style.strokeWidth)) {
                    error = "Invalid stroke width";
                    return false;
                }
                style.hasStrokeWidth = true;
            }
        }

        if (comma == value.size()) break;
        position = comma + 1;
    }
    return true;
}

bool parseNodeSpec(std::string_view line, size_t& position, size_t sourceOffset,
                   NodeSpec& spec, std::string& error) {
    skipSpaces(line, position);
    size_t idStart = position;

    while (position < line.size()) {
        char c = line[position];
        if (isSpace(c) || c == '[' || c == '(' || c == '{' || c == '>' ||
            c == '<' || c == ':' || c == ';' || c == ',') {
            break;
        }
        if (isArrowAt(line, position)) break;
        position++;
    }

    // A '>' straight after '-' or '=' heads an arrow Mermaid does not have
    // (->, =>), not an asymmetric node
    if (position > 0 && position < line.size() && line[position] == '>' &&
        (line[position - 1] == '-' || line[position - 1] == '=')) {
        error = "Unsupported edge syntax";
        return false;
    }

    if (position == idStart) {
        error = "Expected a node identifier";
        return false;
    }

    spec.id = std::string(line.substr(idStart, position - idStart));
    spec.label = spec.id;
    spec.sourceOffset = sourceOffset + idStart;
    skipSpaces(line, position);

    // Mermaid v11 attribute syntax (A@{ shape: ..., label: ... }) is not
    // supported — fail so the block falls back to a readable code block
    // instead of rendering the raw attributes as a diamond label
    if (!spec.id.empty() && spec.id.back() == '@' &&
        position < line.size() && line[position] == '{') {
        error = "Mermaid '@{ }' attribute syntax is not supported";
        return false;
    }

    const Delimiter* delimiter = nullptr;
    for (const auto& candidate : kDelimiters) {
        if (startsWithAt(line, position, candidate.open)) {
            delimiter = &candidate;
            break;
        }
    }

    if (delimiter) {
        spec.hasDefinition = true;
        spec.shape = delimiter->shape;
        position += delimiter->open.size();
        skipSpaces(line, position);

        std::string_view encodedLabel;
        if (position < line.size() && (line[position] == '"' || line[position] == '\'')) {
            char quote = line[position++];
            size_t labelStart = position;
            bool escaped = false;
            while (position < line.size()) {
                char c = line[position];
                if (c == quote && !escaped) break;
                if (c == '\\' && !escaped) {
                    escaped = true;
                } else {
                    escaped = false;
                }
                position++;
            }
            if (position >= line.size()) {
                error = "Unterminated quoted node label";
                return false;
            }
            encodedLabel = line.substr(labelStart, position - labelStart);
            position++;
            skipSpaces(line, position);
            if (!startsWithAt(line, position, delimiter->close)) {
                error = "Expected closing node delimiter";
                return false;
            }
            position += delimiter->close.size();
        } else {
            size_t close = line.find(delimiter->close, position);
            if (close == std::string_view::npos) {
                error = "Unterminated node label";
                return false;
            }
            encodedLabel = trim(line.substr(position, close - position));
            position = close + delimiter->close.size();
        }
        spec.label = decodeLabel(encodedLabel);
    }

    skipSpaces(line, position);
    if (startsWithAt(line, position, ":::")) {
        position += 3;
        size_t classStart = position;
        while (position < line.size() && !isSpace(line[position]) &&
               line[position] != ';' && !isArrowAt(line, position)) {
            position++;
        }
        if (position == classStart) {
            error = "Expected a class name after ':::'";
            return false;
        }
        spec.className = std::string(line.substr(classStart, position - classStart));
    }

    return true;
}

// An edge's text. Quotes around it delimit a Mermaid string, as they do in
// a node's label, and are not part of the text (#281).
std::string decodeEdgeLabel(std::string_view text) {
    text = trim(text);
    if (text.size() >= 2 && text.front() == '"' && text.back() == '"') {
        text = text.substr(1, text.size() - 2);
    }
    return decodeLabel(text);
}

// Past the double-quoted string starting at position, or position itself
// when none starts there
size_t skipQuotedString(std::string_view line, size_t position) {
    if (position >= line.size() || line[position] != '"') return position;
    for (size_t i = position + 1; i < line.size(); i++) {
        if (line[i] == '\\') {
            i++;
        } else if (line[i] == '"') {
            return i + 1;
        }
    }
    return position;
}

bool parseArrow(std::string_view line, size_t& position, ArrowSpec& arrow,
                std::string& error,
                std::unordered_set<std::string>* edgeIds = nullptr) {
    skipSpaces(line, position);

    // Mermaid 11 edge IDs ("A e1@--> B") name the edge for styling and
    // animation; the name itself has nothing to draw
    {
        size_t probe = position;
        while (probe < line.size() &&
               (std::isalnum(static_cast<unsigned char>(line[probe])) ||
                line[probe] == '_')) {
            probe++;
        }
        if (probe > position && probe + 1 < line.size() &&
            line[probe] == '@' &&
            (line[probe + 1] == '-' || line[probe + 1] == '=' ||
             line[probe + 1] == '.')) {
            if (edgeIds) {
                edgeIds->insert(
                    std::string(line.substr(position, probe - position)));
            }
            position = probe + 1;
        }
    }

    Link link = linkAt(line, position);
    if (link.unsupported) {
        error = "Unsupported edge syntax";
        return false;
    }
    if (link.length > 0) {
        position += link.length;
    } else if (opensLinkText(line, position)) {
        // "-- text -->", "== text ==>", "-. text .->": the text runs to the
        // first link of its own kind; a quoted text may hold anything, an
        // arrow included
        const char kind = line[position + 1];
        size_t textStart = position + 2;
        skipSpaces(line, textStart);
        size_t textEnd = skipQuotedString(line, textStart);
        for (; textEnd < line.size(); textEnd++) {
            link = linkAt(line, textEnd, kind == '.');
            if (link.length > 0 && (kind == '.' || (!link.dashed &&
                                                    (link.strokeScale > 1.0f) == (kind == '=')))) {
                break;
            }
        }
        if (textEnd >= line.size()) {
            error = "Unsupported edge syntax";
            return false;
        }
        arrow.label = decodeEdgeLabel(line.substr(position + 2, textEnd - position - 2));
        position = textEnd + link.length;
    } else {
        error = "Expected a Mermaid edge";
        return false;
    }
    arrow.directed = link.directed;
    arrow.bidirectional = link.bidirectional;
    arrow.dashed = link.dashed;
    arrow.strokeScale = link.strokeScale;

    skipSpaces(line, position);
    if (position < line.size() && line[position] == '|') {
        size_t labelEnd = line.find('|', position + 1);
        if (labelEnd == std::string_view::npos) {
            error = "Unterminated edge label";
            return false;
        }
        arrow.label = decodeEdgeLabel(line.substr(position + 1, labelEnd - position - 1));
        position = labelEnd + 1;
    }
    return true;
}

size_t ensureNode(Diagram& diagram, std::unordered_map<std::string, size_t>& nodeIds,
                  const NodeSpec& spec) {
    auto existing = nodeIds.find(spec.id);
    if (existing == nodeIds.end()) {
        size_t index = diagram.nodes.size();
        Node node;
        node.id = spec.id;
        node.label = spec.label;
        node.shape = spec.shape;
        node.className = spec.className;
        node.sourceOffset = spec.sourceOffset;
        diagram.nodes.push_back(std::move(node));
        nodeIds.emplace(spec.id, index);
        return index;
    }

    Node& node = diagram.nodes[existing->second];
    if (spec.hasDefinition) {
        node.label = spec.label;
        node.shape = spec.shape;
    }
    if (!spec.className.empty()) node.className = spec.className;
    node.sourceOffset = std::min(node.sourceOffset, spec.sourceOffset);
    return existing->second;
}

bool parseDirection(std::string_view value, Direction& direction) {
    if (equalsIgnoreCase(value, "TB") || equalsIgnoreCase(value, "TD")) {
        direction = Direction::TopToBottom;
    } else if (equalsIgnoreCase(value, "BT")) {
        direction = Direction::BottomToTop;
    } else if (equalsIgnoreCase(value, "LR")) {
        direction = Direction::LeftToRight;
    } else if (equalsIgnoreCase(value, "RL")) {
        direction = Direction::RightToLeft;
    } else {
        return false;
    }
    return true;
}

std::string_view skipFrontMatter(std::string_view source) {
    size_t position = source.starts_with("\xEF\xBB\xBF") ? 3 : 0;
    bool open = false;
    while (position < source.size()) {
        size_t end = source.find('\n', position);
        if (end == std::string_view::npos) end = source.size();
        const auto line = trim(source.substr(position, end - position));
        const size_t next = std::min(end + 1, source.size());
        if (open) {
            if (line == "---") return source.substr(next);
        } else if (line == "---") {
            open = true;
        } else if (!line.empty()) {
            return source;
        }
        position = next;
    }
    return source;
}

ParseResult fail(ParseResult result, size_t line, std::string message) {
    result.success = false;
    result.errorLine = line;
    result.error = std::move(message);
    return result;
}

} // namespace

ParseResult parse(std::string_view source) {
    if (source.empty()) return {};
    std::string normalized(source);
    // YAML front matter (#261) is blanked, its line breaks kept, so error
    // lines still count from the top of the fence
    const size_t frontMatter = static_cast<size_t>(
        skipFrontMatter(source).data() - source.data());
    for (size_t i = 0; i < frontMatter; i++) {
        if (normalized[i] != '\n') normalized[i] = ' ';
    }
    if (normalized.size() >= 3 &&
        static_cast<unsigned char>(normalized[0]) == 0xEF &&
        static_cast<unsigned char>(normalized[1]) == 0xBB &&
        static_cast<unsigned char>(normalized[2]) == 0xBF) {
        normalized[0] = ' ';
        normalized[1] = ' ';
        normalized[2] = ' ';
    }

    char quote = '\0';
    bool escaped = false;
    bool comment = false;
    bool pipeLabel = false;
    int squareDepth = 0;
    int roundDepth = 0;
    int curlyDepth = 0;
    for (size_t i = 0; i < normalized.size(); i++) {
        char& c = normalized[i];
        if (c == '\n') {
            // A double-quoted string runs on to its closing quote, as in
            // Mermaid, and its line breaks are the label's (#281): the
            // statement continues on the next line
            if (quote == '"') {
                c = kQuotedLineBreak;
                continue;
            }
            comment = false;
            pipeLabel = false;
            continue;
        }
        if (comment) continue;
        if (quote != '\0') {
            if (c == quote && !escaped) quote = '\0';
            if (c == '\\' && !escaped) {
                escaped = true;
            } else {
                escaped = false;
            }
            continue;
        }
        if (pipeLabel) {
            if (c == '|') pipeLabel = false;
            continue;
        }
        if (c == '"' || c == '\'') {
            quote = c;
            escaped = false;
            continue;
        }
        if (c == '%' && i + 1 < normalized.size() &&
            normalized[i + 1] == '%' &&
            squareDepth == 0 && roundDepth == 0 && curlyDepth == 0) {
            comment = true;
            continue;
        }
        // An asymmetric node's unquoted label keeps its ';' and '|', as a
        // bracketed one does
        if (c == '>' && squareDepth == 0 && roundDepth == 0 && curlyDepth == 0) {
            size_t close = asymmetricLabelEnd(normalized, i);
            if (close != std::string_view::npos) {
                i = close;
                continue;
            }
        }
        if (c == '|' && squareDepth == 0 && roundDepth == 0 && curlyDepth == 0) {
            pipeLabel = true;
        } else if (c == '[') squareDepth++;
        else if (c == ']' && squareDepth > 0) squareDepth--;
        else if (c == '(') roundDepth++;
        else if (c == ')' && roundDepth > 0) roundDepth--;
        else if (c == '{') curlyDepth++;
        else if (c == '}' && curlyDepth > 0) curlyDepth--;
        else if (c == ';' && squareDepth == 0 && roundDepth == 0 && curlyDepth == 0) {
            c = '\n';
        }
    }
    source = normalized;

    ParseResult result;
    std::unordered_map<std::string, size_t> nodeIds;
    std::unordered_set<std::string> edgeIds;
    std::unordered_map<std::string, Style> styles;
    std::vector<size_t> subgraphStack;
    bool foundHeader = false;

    size_t lineNumber = 0;
    size_t lineOffset = 0;
    while (lineOffset <= source.size()) {
        lineNumber++;
        size_t lineEnd = source.find('\n', lineOffset);
        if (lineEnd == std::string_view::npos) lineEnd = source.size();

        std::string_view line = source.substr(lineOffset, lineEnd - lineOffset);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        line = trim(line);
        if (!line.empty() && line.back() == ';') {
            line.remove_suffix(1);
            line = trim(line);
        }

        if (!line.empty() && !startsWithAt(line, 0, "%%")) {
            size_t position = 0;
            std::string_view keyword = readWord(line, position);

            if (!foundHeader) {
                if (!equalsIgnoreCase(keyword, "flowchart") &&
                    !equalsIgnoreCase(keyword, "graph")) {
                    return fail(std::move(result), lineNumber,
                                "Only Mermaid flowchart and graph diagrams are supported");
                }

                std::string_view direction = readWord(line, position);
                if (!direction.empty() && !parseDirection(direction, result.diagram.direction)) {
                    return fail(std::move(result), lineNumber,
                                "Unsupported flowchart direction");
                }
                foundHeader = true;
            } else if (equalsIgnoreCase(keyword, "classDef")) {
                std::string_view className = readWord(line, position);
                if (className.empty()) {
                    return fail(std::move(result), lineNumber,
                                "Expected a class name after classDef");
                }
                Style style;
                std::string error;
                if (!parseStyleList(trim(line.substr(position)), style, error)) {
                    return fail(std::move(result), lineNumber, std::move(error));
                }
                result.diagram.classStyles[std::string(className)] = style;
            } else if (equalsIgnoreCase(keyword, "class")) {
                std::string_view ids = readWord(line, position);
                std::string_view className = readWord(line, position);
                if (ids.empty() || className.empty()) {
                    return fail(std::move(result), lineNumber,
                                "Expected node IDs and a class name");
                }

                size_t idPosition = 0;
                while (idPosition <= ids.size()) {
                    size_t comma = ids.find(',', idPosition);
                    if (comma == std::string_view::npos) comma = ids.size();
                    std::string_view id = trim(ids.substr(idPosition, comma - idPosition));
                    if (!id.empty() &&
                        edgeIds.find(std::string(id)) == edgeIds.end()) {
                        NodeSpec spec;
                        spec.id = std::string(id);
                        spec.label = spec.id;
                        spec.className = std::string(className);
                        spec.sourceOffset = lineOffset;
                        ensureNode(result.diagram, nodeIds, spec);
                    }
                    if (comma == ids.size()) break;
                    idPosition = comma + 1;
                }
            } else if (equalsIgnoreCase(keyword, "style")) {
                std::string_view id = readWord(line, position);
                if (id.empty()) {
                    return fail(std::move(result), lineNumber,
                                "Expected a node ID after style");
                }
                Style style;
                std::string error;
                if (!parseStyleList(trim(line.substr(position)), style, error)) {
                    return fail(std::move(result), lineNumber, std::move(error));
                }
                mergeStyle(styles[std::string(id)], style);
            } else if (equalsIgnoreCase(keyword, "subgraph")) {
                std::string_view rest = trim(line.substr(position));
                if (rest.empty()) {
                    return fail(std::move(result), lineNumber,
                                "Expected a subgraph name");
                }
                Subgraph subgraph;
                size_t bracket = rest.find('[');
                if (bracket != std::string_view::npos && rest.back() == ']') {
                    subgraph.id = std::string(trim(rest.substr(0, bracket)));
                    std::string_view label = trim(rest.substr(
                        bracket + 1, rest.size() - bracket - 2));
                    if (label.size() >= 2 &&
                        (label.front() == '"' || label.front() == '\'') &&
                        label.back() == label.front()) {
                        label = label.substr(1, label.size() - 2);
                    }
                    subgraph.label = decodeLabel(label);
                } else {
                    subgraph.id = std::string(rest);
                    subgraph.label = decodeLabel(rest);
                }
                subgraph.parent = subgraphStack.empty() ? SIZE_MAX
                                                        : subgraphStack.back();
                result.diagram.subgraphs.push_back(std::move(subgraph));
                subgraphStack.push_back(result.diagram.subgraphs.size() - 1);
            } else if (equalsIgnoreCase(keyword, "end")) {
                if (subgraphStack.empty()) {
                    return fail(std::move(result), lineNumber,
                                "Unmatched subgraph end");
                }
                subgraphStack.pop_back();
            } else if (equalsIgnoreCase(keyword, "direction")) {
                // A subgraph's own direction (#326). Outside a subgraph the
                // header gives the direction and the statement is passed over
                std::string_view value = readWord(line, position);
                if (!subgraphStack.empty() && !value.empty()) {
                    auto& owner =
                        result.diagram.subgraphs[subgraphStack.back()];
                    if (!parseDirection(value, owner.direction)) {
                        return fail(std::move(result), lineNumber,
                                    "Unsupported flowchart direction");
                    }
                    owner.hasDirection = true;
                }
            } else if (equalsIgnoreCase(keyword, "click") ||
                       equalsIgnoreCase(keyword, "linkStyle")) {
                // Click handlers and edge styling have nothing to draw
                // natively; the diagram itself still renders
            } else if (std::string configName; [&] {
                           // Mermaid 11 config: "e1@{ animate: true }" for
                           // edges, "A@{ img: ..., label: ... }" for nodes
                           size_t at = line.find("@{");
                           if (at == std::string_view::npos ||
                               line.back() != '}') {
                               return false;
                           }
                           std::string_view name = trim(line.substr(0, at));
                           if (name.empty()) return false;
                           for (char c : name) {
                               if (!std::isalnum(
                                       static_cast<unsigned char>(c)) &&
                                   c != '_') {
                                   return false;
                               }
                           }
                           configName = std::string(name);
                           return true;
                       }()) {
                // Edge configs are presentation only; node configs keep the
                // node, with its label when one is given (images and fancy
                // shapes degrade to a plain box)
                if (edgeIds.find(configName) == edgeIds.end()) {
                    std::string label = configName;
                    size_t labelKey = line.find("label");
                    if (labelKey != std::string_view::npos) {
                        size_t quoteStart = line.find('"', labelKey);
                        size_t quoteEnd = quoteStart == std::string_view::npos
                            ? std::string_view::npos
                            : line.find('"', quoteStart + 1);
                        if (quoteEnd != std::string_view::npos) {
                            label = decodeLabel(
                                line.substr(quoteStart + 1, quoteEnd - quoteStart - 1));
                        }
                    }
                    size_t nodesBefore = result.diagram.nodes.size();
                    NodeSpec spec;
                    spec.id = configName;
                    spec.label = label;
                    spec.hasDefinition = label != configName;
                    spec.sourceOffset = lineOffset;
                    ensureNode(result.diagram, nodeIds, spec);
                    if (!subgraphStack.empty()) {
                        auto& owner =
                            result.diagram.subgraphs[subgraphStack.back()];
                        for (size_t i = nodesBefore;
                             i < result.diagram.nodes.size(); i++) {
                            owner.nodes.push_back(i);
                        }
                    }
                }
            } else {
                position = 0;
                size_t nodesBefore = result.diagram.nodes.size();
                NodeSpec currentSpec;
                std::string error;
                if (!parseNodeSpec(line, position, lineOffset, currentSpec, error)) {
                    return fail(std::move(result), lineNumber, std::move(error));
                }
                size_t currentNode = ensureNode(result.diagram, nodeIds, currentSpec);

                while (true) {
                    skipSpaces(line, position);
                    if (position >= line.size()) break;

                    ArrowSpec arrow;
                    if (!parseArrow(line, position, arrow, error, &edgeIds)) {
                        return fail(std::move(result), lineNumber, std::move(error));
                    }

                    NodeSpec nextSpec;
                    if (!parseNodeSpec(line, position, lineOffset, nextSpec, error)) {
                        return fail(std::move(result), lineNumber, std::move(error));
                    }
                    size_t nextNode = ensureNode(result.diagram, nodeIds, nextSpec);
                    result.diagram.edges.push_back({
                        currentNode,
                        nextNode,
                        std::move(arrow.label),
                        arrow.directed,
                        arrow.dashed,
                        arrow.strokeScale,
                        arrow.bidirectional,
                    });
                    currentNode = nextNode;
                }

                // Nodes first defined inside an open subgraph belong to it
                if (!subgraphStack.empty()) {
                    auto& owner =
                        result.diagram.subgraphs[subgraphStack.back()];
                    for (size_t i = nodesBefore;
                         i < result.diagram.nodes.size(); i++) {
                        owner.nodes.push_back(i);
                    }
                }
            }
        }

        if (lineEnd == source.size()) break;
        // Lines a quoted string ran over still count for the error lines
        lineNumber += static_cast<size_t>(std::count(
            source.begin() + lineOffset, source.begin() + lineEnd, kQuotedLineBreak));
        lineOffset = lineEnd + 1;
    }

    if (!foundHeader) {
        return fail(std::move(result), 0,
                    "Only Mermaid flowchart and graph diagrams are supported");
    }
    if (result.diagram.nodes.empty()) {
        return fail(std::move(result), 0, "The Mermaid flowchart has no nodes");
    }

    if (!subgraphStack.empty()) {
        return fail(std::move(result), lineNumber, "Unclosed subgraph");
    }
    for (auto& node : result.diagram.nodes) {
        if (const auto match = result.diagram.classStyles.find(node.className); match != result.diagram.classStyles.end()) {
            node.style = match->second;
        }
        if (const auto match = styles.find(node.id); match != styles.end()) mergeStyle(node.style, match->second);
    }
    for (auto& group : result.diagram.subgraphs) {
        if (const auto match = styles.find(group.id); match != styles.end()) group.style = match->second;
    }
    result.success = true;
    return result;
}

namespace {

constexpr int kNoGroup = -1;
constexpr float kNoBox = std::numeric_limits<float>::max();

bool isVertical(Direction direction) {
    return direction == Direction::TopToBottom ||
           direction == Direction::BottomToTop;
}

Rect emptyRect() {
    return {kNoBox, kNoBox, -kNoBox, -kNoBox};
}

void grow(Rect& box, const Rect& rect) {
    box.left = std::min(box.left, rect.left);
    box.top = std::min(box.top, rect.top);
    box.right = std::max(box.right, rect.right);
    box.bottom = std::max(box.bottom, rect.bottom);
}

void shift(Rect& rect, float dx, float dy) {
    rect.left += dx;
    rect.top += dy;
    rect.right += dx;
    rect.bottom += dy;
}

// A gap widened to what group boxes need. Pads that add up to the gap but
// for rounding leave it, and with it the layout, as it was
float atLeast(float gap, float needed) {
    return needed > gap + 0.01f ? needed : gap;
}

// The box of a subgraph that is not a block: around its own nodes and the
// boxes of the subgraphs in it, which come later and are boxed already
Rect groupBox(const Diagram& diagram, size_t subgraph,
              const std::vector<Rect>& nodes, const std::vector<Rect>& groups,
              const LayoutOptions& options) {
    Rect box = emptyRect();
    for (size_t node : diagram.subgraphs[subgraph].nodes) {
        if (node < nodes.size()) grow(box, nodes[node]);
    }
    for (size_t child = subgraph + 1; child < diagram.subgraphs.size(); child++) {
        if (diagram.subgraphs[child].parent == subgraph &&
            child < groups.size() && !isEmpty(groups[child])) {
            grow(box, groups[child]);
        }
    }
    if (isEmpty(box)) return box;
    box.left -= options.groupPad;
    box.top -= options.groupPad + options.groupTitle;
    box.right += options.groupPad;
    box.bottom += options.groupPad;
    return box;
}

// What the edges of one layout share: the lanes taken beside the nodes and
// the labels set down so far
struct EdgeLanes {
    size_t taken = 0;
    std::vector<Rect> labels;
};

// What a rank of a layout covers along the layout's direction
struct RankBand {
    float low = kNoBox;
    float high = -kNoBox;
    bool block = false;  // a block is among its items
};

// Where an edge to the next rank bends: half way between its two nodes. A
// block is far longer than a node of its rank, and half way from that node
// can lie beside the block, the edge then running through it; the bend
// moves into the gap between the two ranks
float clearBend(float bend, const std::vector<RankBand>* bands, size_t fromRank,
                size_t toRank, float margin) {
    if (!bands || fromRank >= bands->size() || toRank >= bands->size()) {
        return bend;
    }
    const RankBand& from = (*bands)[fromRank];
    const RankBand& to = (*bands)[toRank];
    if (!from.block && !to.block) return bend;
    float low = from.high <= to.low ? from.high : to.high;
    float high = from.high <= to.low ? to.low : from.low;
    if (high - low <= margin * 2.0f) return (low + high) * 0.5f;
    return std::min(std::max(bend, low + margin), high - margin);
}

// One edge between two nodes of a layout that runs along `direction`
EdgeRoute routeEdge(const Diagram& diagram, size_t edgeIndex, Direction direction,
                    const std::vector<Rect>& nodes,
                    const std::vector<size_t>& ranks,
                    const LayoutOptions& options, EdgeLanes& lanes,
                    const std::vector<RankBand>* bands = nullptr) {
    const Edge& edge = diagram.edges[edgeIndex];
    const Rect& from = nodes[edge.from];
    const Rect& to = nodes[edge.to];
    const Size label = edgeIndex < options.edgeLabels.size() ? options.edgeLabels[edgeIndex] : Size{};
    const bool vertical = isVertical(direction);
    EdgeRoute route;

    // A node's left side at mid-height, where a notch has its tip
    auto leftSide = [&](size_t node) {
        const Rect& rect = nodes[node];
        return rect.left + leftNotch(diagram.nodes[node].shape,
                                     rect.bottom - rect.top);
    };
    auto nextLane = [&] {
        return (options.laneStart + lanes.taken++ * options.laneStep) *
               options.laneScale;
    };
    // Leave room for the whole label beside every node in the span of an exterior edge.
    auto exteriorLane = [&](float start, float end, bool before) {
        const auto [low, high] = std::minmax(start, end);
        float boundary = before ? kNoBox : -kNoBox;
        for (const auto& node : nodes) {
            if (node.right <= node.left || node.bottom <= node.top) continue;
            const float nodeStart = vertical ? node.top : node.left;
            const float nodeEnd = vertical ? node.bottom : node.right;
            if (nodeEnd < low || nodeStart > high) continue;
            if (before) boundary = std::min(boundary, vertical ? node.left : node.top);
            else boundary = std::max(boundary, vertical ? node.right : node.bottom);
        }
        const float clearance = nextLane() + (vertical ? label.width : label.height) * 0.5f;
        return boundary + (before ? -clearance : clearance);
    };

    float fromCenterX = (from.left + from.right) * 0.5f;
    float fromCenterY = (from.top + from.bottom) * 0.5f;
    float toCenterX = (to.left + to.right) * 0.5f;
    float toCenterY = (to.top + to.bottom) * 0.5f;
    bool selfLoop = edge.from == edge.to;

    // Edges that skip over intermediate ranks would cut straight through
    // the nodes between them (and drop their label onto whatever edge
    // happens to sit at the midpoint) — route those through an exterior
    // lane like back-edges instead
    bool skipsRanks = false;
    if (edge.from < ranks.size() && edge.to < ranks.size()) {
        size_t fromRank = ranks[edge.from];
        size_t toRank = ranks[edge.to];
        skipsRanks = (fromRank < toRank ? toRank - fromRank
                                        : fromRank - toRank) > 1;
    }

    if (vertical) {
        bool topToBottom = direction == Direction::TopToBottom;
        const bool advances = topToBottom ? toCenterY > fromCenterY : toCenterY < fromCenterY;
        const bool forward = !selfLoop && !skipsRanks && advances;
        if (selfLoop) {
            float lane = nextLane();
            Point start{from.right, fromCenterY};
            Point end{fromCenterX, from.bottom};
            float laneX = from.right + lane;
            float laneY = from.bottom + lane;
            route.points = {
                start,
                {laneX, start.y},
                {laneX, laneY},
                {end.x, laneY},
                end,
            };
        } else if (forward) {
            Point start{fromCenterX, topToBottom ? from.bottom : from.top};
            Point end{toCenterX, topToBottom ? to.top : to.bottom};
            float middleY = clearBend((start.y + end.y) * 0.5f, bands,
                                      ranks[edge.from], ranks[edge.to],
                                      options.groupGap);
            route.points = {
                start,
                {start.x, middleY},
                {end.x, middleY},
                end,
            };
        } else {
            const bool before = !advances && fromCenterY != toCenterY;
            const Point start{before ? leftSide(edge.from) : from.right, fromCenterY};
            const Point end{before ? leftSide(edge.to) : to.right, toCenterY};
            const float laneX = exteriorLane(start.y, end.y, before);
            route.points = {
                start,
                {laneX, start.y},
                {laneX, end.y},
                end,
            };
        }
    } else {
        bool leftToRight = direction == Direction::LeftToRight;
        const bool advances = leftToRight ? toCenterX > fromCenterX : toCenterX < fromCenterX;
        const bool forward = !selfLoop && !skipsRanks && advances;
        if (selfLoop) {
            float lane = nextLane();
            Point start{fromCenterX, from.bottom};
            Point end{from.right, fromCenterY};
            float laneX = from.right + lane;
            float laneY = from.bottom + lane;
            route.points = {
                start,
                {start.x, laneY},
                {laneX, laneY},
                {laneX, end.y},
                end,
            };
        } else if (forward) {
            Point start{leftToRight ? from.right : leftSide(edge.from), fromCenterY};
            Point end{leftToRight ? leftSide(edge.to) : to.right, toCenterY};
            float middleX = clearBend((start.x + end.x) * 0.5f, bands,
                                      ranks[edge.from], ranks[edge.to],
                                      options.groupGap);
            route.points = {
                start,
                {middleX, start.y},
                {middleX, end.y},
                end,
            };
        } else {
            const bool before = !advances && fromCenterX != toCenterX;
            const Point start{fromCenterX, before ? from.top : from.bottom};
            const Point end{toCenterX, before ? to.top : to.bottom};
            const float laneY = exteriorLane(start.x, end.x, before);
            route.points = {
                start,
                {start.x, laneY},
                {end.x, laneY},
                end,
            };
        }
    }

    if (label.width <= 0.0f && label.height <= 0.0f) return route;

    size_t middle = route.points.size() / 2;
    const Point& middleStart = route.points[middle - 1];
    const Point& middleEnd = route.points[middle];
    float centerX = (middleStart.x + middleEnd.x) * 0.5f;
    float centerY = (middleStart.y + middleEnd.y) * 0.5f;
    auto chipAt = [&](float cx, float cy) {
        return Rect{cx - label.width * 0.5f, cy - label.height * 0.5f,
                    cx + label.width * 0.5f, cy + label.height * 0.5f};
    };
    Rect labelRect = chipAt(centerX, centerY);

    // Parallel exterior lanes sit only a few pixels apart, so their
    // midpoint chips stack on top of each other — slide an overlapping
    // chip along its own segment until it finds space
    bool segVertical = std::abs(middleEnd.x - middleStart.x) <
                       std::abs(middleEnd.y - middleStart.y);
    float stepX = segVertical ? 0.0f : label.width + options.labelStep;
    float stepY = segVertical ? label.height + options.labelStep : 0.0f;
    auto overlapsPlaced = [&](const Rect& rect) {
        for (const auto& placed : lanes.labels) {
            if (rect.left < placed.right && rect.right > placed.left &&
                rect.top < placed.bottom && rect.bottom > placed.top) {
                return true;
            }
        }
        return false;
    };
    for (int attempt = 1; attempt <= 8 && overlapsPlaced(labelRect); attempt++) {
        float side = (attempt % 2 == 1) ? 1.0f : -1.0f;
        float magnitude = static_cast<float>((attempt + 1) / 2);
        labelRect = chipAt(centerX + stepX * side * magnitude,
                           centerY + stepY * side * magnitude);
    }
    lanes.labels.push_back(labelRect);
    route.hasLabel = true;
    route.label = labelRect;
    return route;
}

// A flowchart is one layout, or several: a subgraph that has a direction of
// its own and no edge across its border is a block (#326). A block is laid
// out first, on its own and along its direction, and then takes part in the
// layout around it as one item of the size of its group box. A subgraph
// with an edge to the outside is none: Mermaid has it take its parent's
// direction, and its nodes are ranked with the nodes around it.
class FlowLayout {
public:
    FlowLayout(const Diagram& diagram, const std::vector<Size>& nodeSizes,
               const LayoutOptions& options, Layout& result)
        : diagram(diagram), nodeSizes(nodeSizes), options(options),
          result(result) {}

    void run() {
        const size_t nodeCount = diagram.nodes.size();
        const size_t groupCount = diagram.subgraphs.size();
        findBlocks();
        result.nodes.assign(nodeCount, Rect{});
        result.ranks.assign(nodeCount, 0);
        result.directions.assign(nodeCount, diagram.direction);
        result.scopes.assign(nodeCount, 0);
        for (size_t node = 0; node < nodeCount; node++) {
            result.scopes[node] = static_cast<size_t>(nodeScope[node] + 1);
        }
        result.blocks = block;
        result.groups.assign(groupCount, emptyRect());
        result.groupRanks.assign(groupCount, 0);
        result.groupScopes.assign(groupCount, 0);
        for (size_t s = 0; s < groupCount; s++) {
            result.groupScopes[s] = static_cast<size_t>(groupScope[s] + 1);
        }
        blockBounds.assign(groupCount, Rect{});
        // Inner blocks come later and are laid out first
        for (size_t s = groupCount; s-- > 0;) {
            if (block[s]) layoutScope(static_cast<int>(s));
        }
        layoutScope(kNoGroup);
    }

private:
    // A node, or a block, of one layout
    struct Item {
        size_t key = 0;        // where it sorts: a node's index, a block's first node
        size_t index = 0;      // the node, or the block's subgraph
        bool block = false;
        int group = kNoGroup;  // innermost subgraph around it in this layout
        float width = 0.0f;
        float height = 0.0f;
    };

    const Diagram& diagram;
    const std::vector<Size>& nodeSizes;
    const LayoutOptions& options;
    Layout& result;

    std::vector<int> groupOf;        // innermost subgraph of a node
    std::vector<int> parentOf;       // the subgraph around a subgraph
    std::vector<bool> block;
    std::vector<int> nodeScope;      // the block a node is laid out in
    std::vector<int> groupScope;     // the block around a subgraph
    std::vector<size_t> firstNode;   // lowest node in a subgraph, nested ones included
    std::vector<Rect> blockBounds;   // all a block draws, in its own space

    bool holds(int group, size_t node) const {
        for (int g = groupOf[node]; g != kNoGroup; g = parentOf[g]) {
            if (g == group) return true;
        }
        return false;
    }

    bool isInside(size_t subgraph, int group) const {
        for (int g = parentOf[subgraph]; g != kNoGroup; g = parentOf[g]) {
            if (g == group) return true;
        }
        return false;
    }

    void findBlocks() {
        const size_t nodeCount = diagram.nodes.size();
        const size_t groupCount = diagram.subgraphs.size();
        groupOf.assign(nodeCount, kNoGroup);
        parentOf.assign(groupCount, kNoGroup);
        for (size_t s = 0; s < groupCount; s++) {
            // A subgraph is declared inside its parent, so after it
            if (diagram.subgraphs[s].parent < s) {
                parentOf[s] = static_cast<int>(diagram.subgraphs[s].parent);
            }
            for (size_t node : diagram.subgraphs[s].nodes) {
                if (node < nodeCount) groupOf[node] = static_cast<int>(s);
            }
        }

        std::vector<bool> populated(groupCount, false);
        std::vector<bool> crossed(groupCount, false);
        firstNode.assign(groupCount, SIZE_MAX);
        for (size_t node = 0; node < nodeCount; node++) {
            for (int g = groupOf[node]; g != kNoGroup; g = parentOf[g]) {
                populated[g] = true;
                firstNode[g] = std::min(firstNode[g], node);
            }
        }
        for (const auto& edge : diagram.edges) {
            if (edge.from >= nodeCount || edge.to >= nodeCount) continue;
            for (int g = groupOf[edge.from]; g != kNoGroup; g = parentOf[g]) {
                if (!holds(g, edge.to)) crossed[g] = true;
            }
            for (int g = groupOf[edge.to]; g != kNoGroup; g = parentOf[g]) {
                if (!holds(g, edge.from)) crossed[g] = true;
            }
        }

        block.assign(groupCount, false);
        for (size_t s = 0; s < groupCount; s++) {
            block[s] = diagram.subgraphs[s].hasDirection && populated[s] &&
                       !crossed[s];
        }
        auto nearestBlock = [&](int group) {
            while (group != kNoGroup && !block[group]) group = parentOf[group];
            return group;
        };
        nodeScope.assign(nodeCount, kNoGroup);
        for (size_t node = 0; node < nodeCount; node++) {
            nodeScope[node] = nearestBlock(groupOf[node]);
        }
        groupScope.assign(groupCount, kNoGroup);
        for (size_t s = 0; s < groupCount; s++) {
            groupScope[s] = nearestBlock(parentOf[s]);
        }
    }

    // Lays out the diagram (kNoGroup) or one block. The blocks inside it
    // are laid out already
    void layoutScope(int scope) {
        const size_t nodeCount = diagram.nodes.size();
        const size_t groupCount = diagram.subgraphs.size();
        const Direction direction = scope == kNoGroup
            ? diagram.direction
            : diagram.subgraphs[scope].direction;
        const bool vertical = isVertical(direction);
        const float nodeGap = options.nodeGap;

        std::vector<Item> items;
        for (size_t node = 0; node < nodeCount; node++) {
            if (nodeScope[node] != scope) continue;
            Item item;
            item.key = node;
            item.index = node;
            item.group = groupOf[node] == scope ? kNoGroup : groupOf[node];
            item.width = std::max(1.0f, nodeSizes[node].width);
            item.height = std::max(1.0f, nodeSizes[node].height);
            items.push_back(item);
        }
        bool hasBlocks = false;
        for (size_t s = 0; s < groupCount; s++) {
            if (!block[s] || groupScope[s] != scope) continue;
            Item item;
            item.key = firstNode[s];
            item.index = s;
            item.block = true;
            item.group = parentOf[s] == scope ? kNoGroup : parentOf[s];
            const Rect& bounds = blockBounds[s];
            item.width = bounds.right - bounds.left + options.groupPad * 2.0f;
            if (s < options.groupTitles.size()) {
                item.width = std::max(item.width, options.groupTitles[s]);
            }
            item.height = bounds.bottom - bounds.top + options.groupPad * 2.0f +
                          options.groupTitle;
            items.push_back(item);
            hasBlocks = true;
        }
        if (hasBlocks) {
            std::sort(items.begin(), items.end(),
                      [](const Item& left, const Item& right) {
                          return left.key < right.key;
                      });
        }
        const size_t itemCount = items.size();
        if (itemCount == 0) return;

        std::vector<size_t> itemOf(nodeCount, SIZE_MAX);
        for (size_t i = 0; i < itemCount; i++) {
            if (!items[i].block) itemOf[items[i].index] = i;
        }

        // The edges of this layout. An edge never leaves it: one that did
        // would cross a block's border, and the block would be none
        std::vector<size_t> scopeEdges;
        std::vector<std::vector<size_t>> outgoing(itemCount);
        std::vector<std::vector<size_t>> incoming(itemCount);
        std::vector<size_t> indegree(itemCount, 0);
        for (size_t e = 0; e < diagram.edges.size(); e++) {
            const auto& edge = diagram.edges[e];
            if (edge.from >= nodeCount || edge.to >= nodeCount) continue;
            if (nodeScope[edge.from] != scope || nodeScope[edge.to] != scope) {
                continue;
            }
            size_t from = itemOf[edge.from];
            size_t to = itemOf[edge.to];
            outgoing[from].push_back(to);
            incoming[to].push_back(from);
            indegree[to]++;
            scopeEdges.push_back(e);
        }

        std::deque<size_t> ready;
        for (size_t i = 0; i < itemCount; i++) {
            if (indegree[i] == 0) ready.push_back(i);
        }

        std::vector<size_t> rank(itemCount, 0);
        std::vector<bool> processed(itemCount, false);
        size_t maxRank = 0;
        while (!ready.empty()) {
            size_t item = ready.front();
            ready.pop_front();
            processed[item] = true;
            maxRank = std::max(maxRank, rank[item]);

            for (size_t target : outgoing[item]) {
                rank[target] = std::max(rank[target], rank[item] + 1);
                if (--indegree[target] == 0) ready.push_back(target);
            }
        }

        bool processedAny = std::any_of(
            processed.begin(), processed.end(), [](bool value) { return value; });
        size_t nextRank = processedAny ? maxRank + 1 : 0;
        for (size_t i = 0; i < itemCount; i++) {
            if (!processed[i]) rank[i] = nextRank++;
        }
        for (size_t value : rank) maxRank = std::max(maxRank, value);

        std::vector<std::vector<size_t>> ranks(maxRank + 1);
        for (size_t i = 0; i < itemCount; i++) ranks[rank[i]].push_back(i);

        // Subgraph members must stay adjacent within a rank so their group
        // box encloses them without swallowing strangers
        std::vector<float> order(itemCount, 0.0f);
        for (size_t level = 0; level < ranks.size(); level++) {
            if (level > 0) {
                std::stable_sort(ranks[level].begin(), ranks[level].end(),
                    [&](size_t left, size_t right) {
                        auto barycenter = [&](size_t item) {
                            if (incoming[item].empty()) {
                                return static_cast<float>(items[item].key);
                            }
                            float total = 0.0f;
                            size_t count = 0;
                            for (size_t parent : incoming[item]) {
                                if (rank[parent] < level) {
                                    total += order[parent];
                                    count++;
                                }
                            }
                            return count > 0 ? total / static_cast<float>(count)
                                             : static_cast<float>(items[item].key);
                        };
                        return barycenter(left) < barycenter(right);
                    });
            }
            if (groupCount > 0 && ranks[level].size() > 1) {
                std::vector<float> position(itemCount, 0.0f);
                for (size_t i = 0; i < ranks[level].size(); i++) {
                    position[ranks[level][i]] = static_cast<float>(i);
                }
                std::vector<float> groupTotal(groupCount, 0.0f);
                std::vector<int> groupSize(groupCount, 0);
                for (size_t item : ranks[level]) {
                    int group = items[item].group;
                    if (group >= 0) {
                        groupTotal[group] += position[item];
                        groupSize[group]++;
                    }
                }
                auto sortKey = [&](size_t item) {
                    int group = items[item].group;
                    if (group < 0 || groupSize[group] == 0) {
                        return position[item];
                    }
                    return groupTotal[group] / groupSize[group];
                };
                std::stable_sort(ranks[level].begin(), ranks[level].end(),
                    [&](size_t left, size_t right) {
                        return sortKey(left) < sortKey(right);
                    });
            }
            for (size_t i = 0; i < ranks[level].size(); i++) {
                order[ranks[level][i]] = static_cast<float>(i);
            }
        }

        // A rank gap is at least as long as the labels that sit in it
        float rankGap = options.rankGap;
        for (size_t e : scopeEdges) {
            if (e >= options.edgeLabels.size()) break;
            const Size& label = options.edgeLabels[e];
            if (label.width <= 0.0f && label.height <= 0.0f) continue;
            float extent = vertical ? label.height : label.width;
            rankGap = std::max(rankGap, extent + options.labelRankGap);
        }

        // Group boxes reach past their members by a pad, and by a title
        // strip above them. Two items a box border runs between are set
        // that much further apart, so the boxes of neighbours stay clear of
        // each other: nodeGap alone is less than a pad, a title and a pad.
        // (Ranks are still centred one by one, so two groups whose members
        // spread unevenly over the ranks can meet.)
        std::vector<std::vector<int>> chains(itemCount);
        std::vector<size_t> firstRank(groupCount, SIZE_MAX);
        std::vector<size_t> lastRank(groupCount, 0);
        for (size_t i = 0; i < itemCount; i++) {
            for (int g = items[i].group; g != kNoGroup && g != scope;
                 g = parentOf[g]) {
                chains[i].push_back(g);
                firstRank[g] = std::min(firstRank[g], rank[i]);
                lastRank[g] = std::max(lastRank[g], rank[i]);
            }
        }
        auto bordersBetween = [&](size_t item, size_t other) {
            int borders = 0;
            for (int g : chains[item]) {
                if (std::find(chains[other].begin(), chains[other].end(), g) ==
                    chains[other].end()) {
                    borders++;
                }
            }
            return borders;
        };
        // Along a rank: the later item's boxes show their left side, or in
        // a layout that runs sideways their top with its title
        const float alongAfter = options.groupPad;
        const float alongBefore =
            options.groupPad + (vertical ? 0.0f : options.groupTitle);
        // From rank to rank: where ranks run downwards a box that ends shows
        // its bottom and one that starts its top; upwards it is the reverse
        float acrossEnd = options.groupPad;
        float acrossStart = options.groupPad;
        if (direction == Direction::TopToBottom) {
            acrossStart += options.groupTitle;
        } else if (direction == Direction::BottomToTop) {
            acrossEnd += options.groupTitle;
        }

        std::vector<std::vector<float>> gapAfter(ranks.size());
        std::vector<float> rankGapAfter(ranks.size(), rankGap);
        for (size_t level = 0; level < ranks.size(); level++) {
            const auto& row = ranks[level];
            gapAfter[level].assign(row.size(), nodeGap);
            for (size_t i = 0; i + 1 < row.size(); i++) {
                int ends = bordersBetween(row[i], row[i + 1]);
                int starts = bordersBetween(row[i + 1], row[i]);
                if (ends + starts == 0) continue;
                gapAfter[level][i] = atLeast(
                    nodeGap, static_cast<float>(ends) * alongAfter +
                                 static_cast<float>(starts) * alongBefore +
                                 options.groupGap);
            }
            if (level + 1 == ranks.size()) continue;
            int ends = 0;
            int starts = 0;
            for (size_t item : row) {
                int count = 0;
                for (int g : chains[item]) {
                    if (lastRank[g] == level) count++;
                }
                ends = std::max(ends, count);
            }
            for (size_t item : ranks[level + 1]) {
                int count = 0;
                for (int g : chains[item]) {
                    if (firstRank[g] == level + 1) count++;
                }
                starts = std::max(starts, count);
            }
            if (ends + starts == 0) continue;
            rankGapAfter[level] = atLeast(
                rankGap, static_cast<float>(ends) * acrossEnd +
                             static_cast<float>(starts) * acrossStart +
                             options.groupGap);
        }

        // Ranks follow each other along the direction; the items of a rank
        // sit side by side across it, centred on the widest rank
        auto along = [&](const Item& item) {
            return vertical ? item.width : item.height;
        };
        auto across = [&](const Item& item) {
            return vertical ? item.height : item.width;
        };
        std::vector<float> rankLength(ranks.size(), 0.0f);
        std::vector<float> rankDepth(ranks.size(), 0.0f);
        float longest = 0.0f;
        for (size_t level = 0; level < ranks.size(); level++) {
            float widened = 0.0f;
            for (size_t i = 0; i < ranks[level].size(); i++) {
                const Item& item = items[ranks[level][i]];
                rankLength[level] += along(item);
                rankDepth[level] = std::max(rankDepth[level], across(item));
                widened += gapAfter[level][i] - nodeGap;
            }
            if (ranks[level].size() > 1) {
                rankLength[level] +=
                    nodeGap * static_cast<float>(ranks[level].size() - 1);
            }
            if (widened > 0.0f) rankLength[level] += widened;
            longest = std::max(longest, rankLength[level]);
        }

        std::vector<Rect> rects(itemCount);
        float depth = 0.0f;
        for (size_t level = 0; level < ranks.size(); level++) {
            float offset = (longest - rankLength[level]) * 0.5f;
            for (size_t i = 0; i < ranks[level].size(); i++) {
                size_t index = ranks[level][i];
                const Item& item = items[index];
                float centred = depth + (rankDepth[level] - across(item)) * 0.5f;
                if (vertical) {
                    rects[index] = {offset, centred, offset + item.width,
                                    centred + item.height};
                } else {
                    rects[index] = {centred, offset, centred + item.width,
                                    offset + item.height};
                }
                offset += along(item) + gapAfter[level][i];
            }
            depth += rankDepth[level];
            if (level + 1 < ranks.size()) depth += rankGapAfter[level];
        }
        const float width = vertical ? longest : depth;
        const float height = vertical ? depth : longest;

        if (direction == Direction::BottomToTop) {
            for (auto& rect : rects) {
                float oldTop = rect.top;
                rect.top = height - rect.bottom;
                rect.bottom = height - oldTop;
            }
        } else if (direction == Direction::RightToLeft) {
            for (auto& rect : rects) {
                float oldLeft = rect.left;
                rect.left = width - rect.right;
                rect.right = width - oldLeft;
            }
        }

        for (size_t i = 0; i < itemCount; i++) {
            const Item& item = items[i];
            if (!item.block) {
                result.nodes[item.index] = rects[i];
                result.ranks[item.index] = rank[i];
                result.directions[item.index] = direction;
                continue;
            }
            // The block's box is the item; what it holds moves inside it,
            // to the middle of a box that its title made wider
            const Rect& bounds = blockBounds[item.index];
            float spare = item.width -
                          (bounds.right - bounds.left + options.groupPad * 2.0f);
            float dx = rects[i].left + spare * 0.5f + options.groupPad -
                       bounds.left;
            float dy = rects[i].top + options.groupPad + options.groupTitle -
                       bounds.top;
            const int moved = static_cast<int>(item.index);
            for (size_t node = 0; node < nodeCount; node++) {
                if (holds(moved, node)) shift(result.nodes[node], dx, dy);
            }
            for (size_t s = 0; s < groupCount; s++) {
                if (isInside(s, moved) && !isEmpty(result.groups[s])) {
                    shift(result.groups[s], dx, dy);
                }
            }
            result.groups[item.index] = rects[i];
            result.groupRanks[item.index] = rank[i];
        }

        Rect bounds{0.0f, 0.0f, width, height};
        for (size_t s = groupCount; s-- > 0;) {
            if (block[s] || groupScope[s] != scope) continue;
            result.groups[s] =
                groupBox(diagram, s, result.nodes, result.groups, options);
            if (!isEmpty(result.groups[s])) grow(bounds, result.groups[s]);
        }

        if (scope == kNoGroup) {
            result.width = width;
            result.height = height;
            return;
        }
        // A block's box holds its edges too: the lanes of those that turn
        // back or skip a rank, and the labels
        EdgeLanes lanes;
        for (size_t e : scopeEdges) {
            EdgeRoute route = routeEdge(diagram, e, direction, result.nodes,
                                        result.ranks, options, lanes);
            for (const Point& point : route.points) {
                grow(bounds, {point.x - options.arrow, point.y - options.arrow,
                              point.x + options.arrow, point.y + options.arrow});
            }
            if (route.hasLabel) grow(bounds, route.label);
        }
        blockBounds[scope] = bounds;
    }
};

} // namespace

LayoutOptions drawingOptions(float scale) {
    LayoutOptions options;
    options.nodeGap = 32.0f * scale;
    options.rankGap = 78.0f * scale;
    options.groupPad = 10.0f * scale;
    options.groupTitle = 20.0f * scale;
    options.groupGap = 12.0f * scale;
    options.labelRankGap = 20.0f * scale;
    options.labelStep = 8.0f * scale;
    options.laneStart = 36.0f;
    options.laneStep = 14.0f;
    options.laneScale = scale;
    options.arrow = 8.0f * scale;
    return options;
}

Layout layout(const Diagram& diagram, const std::vector<Size>& nodeSizes,
              const LayoutOptions& given) {
    Layout result;
    const size_t nodeCount = diagram.nodes.size();
    if (nodeCount == 0 || nodeSizes.size() != nodeCount) return result;

    LayoutOptions options = given;
    options.nodeGap = std::max(0.0f, options.nodeGap);
    options.rankGap = std::max(0.0f, options.rankGap);

    FlowLayout(diagram, nodeSizes, options, result).run();
    return result;
}

Layout layout(const Diagram& diagram, const std::vector<Size>& nodeSizes,
              float nodeGap, float rankGap) {
    LayoutOptions options;
    options.nodeGap = nodeGap;
    options.rankGap = rankGap;
    return layout(diagram, nodeSizes, options);
}

Placement place(const Diagram& diagram, const Layout& layout,
                const LayoutOptions& options, float originX, float originY) {
    Placement placed;
    const size_t nodeCount = diagram.nodes.size();
    const size_t groupCount = diagram.subgraphs.size();
    if (layout.nodes.size() != nodeCount || layout.ranks.size() != nodeCount ||
        layout.scopes.size() != nodeCount ||
        layout.directions.size() != nodeCount ||
        layout.blocks.size() != groupCount ||
        layout.groups.size() != groupCount ||
        layout.groupScopes.size() != groupCount ||
        layout.groupRanks.size() != groupCount) {
        return placed;
    }

    placed.nodes.reserve(nodeCount);
    for (const auto& rect : layout.nodes) {
        placed.nodes.push_back({originX + rect.left, originY + rect.top,
                                originX + rect.right, originY + rect.bottom});
    }

    // Children were declared after their parents, so a reverse pass
    // finalizes leaves first and parents grow around them
    placed.groups.assign(groupCount, emptyRect());
    for (size_t s = groupCount; s-- > 0;) {
        if (!layout.blocks[s]) {
            placed.groups[s] =
                groupBox(diagram, s, placed.nodes, placed.groups, options);
        } else if (!isEmpty(layout.groups[s])) {
            const Rect& box = layout.groups[s];
            placed.groups[s] = {originX + box.left, originY + box.top,
                                originX + box.right, originY + box.bottom};
        }
    }

    // What each rank of each layout covers, for the edges that pass a block
    std::vector<std::vector<RankBand>> bands(groupCount + 1);
    auto cover = [&](size_t scope, size_t rank, const Rect& rect, bool block) {
        if (scope >= bands.size()) return;
        Direction direction = scope == 0 ? diagram.direction
                                         : diagram.subgraphs[scope - 1].direction;
        if (bands[scope].size() <= rank) bands[scope].resize(rank + 1);
        RankBand& band = bands[scope][rank];
        band.low = std::min(band.low, isVertical(direction) ? rect.top : rect.left);
        band.high = std::max(band.high,
                             isVertical(direction) ? rect.bottom : rect.right);
        if (block) band.block = true;
    };
    for (size_t node = 0; node < nodeCount; node++) {
        if (node < layout.ranks.size()) {
            cover(layout.scopes[node], layout.ranks[node], placed.nodes[node], false);
        }
    }
    for (size_t s = 0; s < groupCount; s++) {
        if (layout.blocks[s] && !isEmpty(placed.groups[s])) {
            cover(layout.groupScopes[s], layout.groupRanks[s], placed.groups[s], true);
        }
    }

    placed.edges.resize(diagram.edges.size());
    std::vector<EdgeLanes> lanes(groupCount + 1);
    for (size_t e = 0; e < diagram.edges.size(); e++) {
        const auto& edge = diagram.edges[e];
        if (edge.from >= nodeCount || edge.to >= nodeCount) continue;
        size_t scope = layout.scopes[edge.from];
        if (scope >= lanes.size()) continue;
        placed.edges[e] = routeEdge(diagram, e, layout.directions[edge.from],
                                    placed.nodes, layout.ranks, options,
                                    lanes[scope], &bands[scope]);
    }
    return placed;
}

} // namespace mermaid
#line 12 "preview/renderer.cpp"
#line 1 "preview/third_party/md4c/entity.c"
/*
 * MD4C: Markdown parser for C
 * (http://github.com/mity/md4c)
 *
 * Copyright (c) 2016-2024 Martin Mitáš
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
 * OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
 * IN THE SOFTWARE.
 */

#line 27 "preview/third_party/md4c/entity.c"
#include <string.h>


/* Generated by scripts/build_entity_map.py. */
static const ENTITY ENTITY_MAP[] = {
    { "&AElig;", { 198, 0 } },
    { "&AMP;", { 38, 0 } },
    { "&Aacute;", { 193, 0 } },
    { "&Abreve;", { 258, 0 } },
    { "&Acirc;", { 194, 0 } },
    { "&Acy;", { 1040, 0 } },
    { "&Afr;", { 120068, 0 } },
    { "&Agrave;", { 192, 0 } },
    { "&Alpha;", { 913, 0 } },
    { "&Amacr;", { 256, 0 } },
    { "&And;", { 10835, 0 } },
    { "&Aogon;", { 260, 0 } },
    { "&Aopf;", { 120120, 0 } },
    { "&ApplyFunction;", { 8289, 0 } },
    { "&Aring;", { 197, 0 } },
    { "&Ascr;", { 119964, 0 } },
    { "&Assign;", { 8788, 0 } },
    { "&Atilde;", { 195, 0 } },
    { "&Auml;", { 196, 0 } },
    { "&Backslash;", { 8726, 0 } },
    { "&Barv;", { 10983, 0 } },
    { "&Barwed;", { 8966, 0 } },
    { "&Bcy;", { 1041, 0 } },
    { "&Because;", { 8757, 0 } },
    { "&Bernoullis;", { 8492, 0 } },
    { "&Beta;", { 914, 0 } },
    { "&Bfr;", { 120069, 0 } },
    { "&Bopf;", { 120121, 0 } },
    { "&Breve;", { 728, 0 } },
    { "&Bscr;", { 8492, 0 } },
    { "&Bumpeq;", { 8782, 0 } },
    { "&CHcy;", { 1063, 0 } },
    { "&COPY;", { 169, 0 } },
    { "&Cacute;", { 262, 0 } },
    { "&Cap;", { 8914, 0 } },
    { "&CapitalDifferentialD;", { 8517, 0 } },
    { "&Cayleys;", { 8493, 0 } },
    { "&Ccaron;", { 268, 0 } },
    { "&Ccedil;", { 199, 0 } },
    { "&Ccirc;", { 264, 0 } },
    { "&Cconint;", { 8752, 0 } },
    { "&Cdot;", { 266, 0 } },
    { "&Cedilla;", { 184, 0 } },
    { "&CenterDot;", { 183, 0 } },
    { "&Cfr;", { 8493, 0 } },
    { "&Chi;", { 935, 0 } },
    { "&CircleDot;", { 8857, 0 } },
    { "&CircleMinus;", { 8854, 0 } },
    { "&CirclePlus;", { 8853, 0 } },
    { "&CircleTimes;", { 8855, 0 } },
    { "&ClockwiseContourIntegral;", { 8754, 0 } },
    { "&CloseCurlyDoubleQuote;", { 8221, 0 } },
    { "&CloseCurlyQuote;", { 8217, 0 } },
    { "&Colon;", { 8759, 0 } },
    { "&Colone;", { 10868, 0 } },
    { "&Congruent;", { 8801, 0 } },
    { "&Conint;", { 8751, 0 } },
    { "&ContourIntegral;", { 8750, 0 } },
    { "&Copf;", { 8450, 0 } },
    { "&Coproduct;", { 8720, 0 } },
    { "&CounterClockwiseContourIntegral;", { 8755, 0 } },
    { "&Cross;", { 10799, 0 } },
    { "&Cscr;", { 119966, 0 } },
    { "&Cup;", { 8915, 0 } },
    { "&CupCap;", { 8781, 0 } },
    { "&DD;", { 8517, 0 } },
    { "&DDotrahd;", { 10513, 0 } },
    { "&DJcy;", { 1026, 0 } },
    { "&DScy;", { 1029, 0 } },
    { "&DZcy;", { 1039, 0 } },
    { "&Dagger;", { 8225, 0 } },
    { "&Darr;", { 8609, 0 } },
    { "&Dashv;", { 10980, 0 } },
    { "&Dcaron;", { 270, 0 } },
    { "&Dcy;", { 1044, 0 } },
    { "&Del;", { 8711, 0 } },
    { "&Delta;", { 916, 0 } },
    { "&Dfr;", { 120071, 0 } },
    { "&DiacriticalAcute;", { 180, 0 } },
    { "&DiacriticalDot;", { 729, 0 } },
    { "&DiacriticalDoubleAcute;", { 733, 0 } },
    { "&DiacriticalGrave;", { 96, 0 } },
    { "&DiacriticalTilde;", { 732, 0 } },
    { "&Diamond;", { 8900, 0 } },
    { "&DifferentialD;", { 8518, 0 } },
    { "&Dopf;", { 120123, 0 } },
    { "&Dot;", { 168, 0 } },
    { "&DotDot;", { 8412, 0 } },
    { "&DotEqual;", { 8784, 0 } },
    { "&DoubleContourIntegral;", { 8751, 0 } },
    { "&DoubleDot;", { 168, 0 } },
    { "&DoubleDownArrow;", { 8659, 0 } },
    { "&DoubleLeftArrow;", { 8656, 0 } },
    { "&DoubleLeftRightArrow;", { 8660, 0 } },
    { "&DoubleLeftTee;", { 10980, 0 } },
    { "&DoubleLongLeftArrow;", { 10232, 0 } },
    { "&DoubleLongLeftRightArrow;", { 10234, 0 } },
    { "&DoubleLongRightArrow;", { 10233, 0 } },
    { "&DoubleRightArrow;", { 8658, 0 } },
    { "&DoubleRightTee;", { 8872, 0 } },
    { "&DoubleUpArrow;", { 8657, 0 } },
    { "&DoubleUpDownArrow;", { 8661, 0 } },
    { "&DoubleVerticalBar;", { 8741, 0 } },
    { "&DownArrow;", { 8595, 0 } },
    { "&DownArrowBar;", { 10515, 0 } },
    { "&DownArrowUpArrow;", { 8693, 0 } },
    { "&DownBreve;", { 785, 0 } },
    { "&DownLeftRightVector;", { 10576, 0 } },
    { "&DownLeftTeeVector;", { 10590, 0 } },
    { "&DownLeftVector;", { 8637, 0 } },
    { "&DownLeftVectorBar;", { 10582, 0 } },
    { "&DownRightTeeVector;", { 10591, 0 } },
    { "&DownRightVector;", { 8641, 0 } },
    { "&DownRightVectorBar;", { 10583, 0 } },
    { "&DownTee;", { 8868, 0 } },
    { "&DownTeeArrow;", { 8615, 0 } },
    { "&Downarrow;", { 8659, 0 } },
    { "&Dscr;", { 119967, 0 } },
    { "&Dstrok;", { 272, 0 } },
    { "&ENG;", { 330, 0 } },
    { "&ETH;", { 208, 0 } },
    { "&Eacute;", { 201, 0 } },
    { "&Ecaron;", { 282, 0 } },
    { "&Ecirc;", { 202, 0 } },
    { "&Ecy;", { 1069, 0 } },
    { "&Edot;", { 278, 0 } },
    { "&Efr;", { 120072, 0 } },
    { "&Egrave;", { 200, 0 } },
    { "&Element;", { 8712, 0 } },
    { "&Emacr;", { 274, 0 } },
    { "&EmptySmallSquare;", { 9723, 0 } },
    { "&EmptyVerySmallSquare;", { 9643, 0 } },
    { "&Eogon;", { 280, 0 } },
    { "&Eopf;", { 120124, 0 } },
    { "&Epsilon;", { 917, 0 } },
    { "&Equal;", { 10869, 0 } },
    { "&EqualTilde;", { 8770, 0 } },
    { "&Equilibrium;", { 8652, 0 } },
    { "&Escr;", { 8496, 0 } },
    { "&Esim;", { 10867, 0 } },
    { "&Eta;", { 919, 0 } },
    { "&Euml;", { 203, 0 } },
    { "&Exists;", { 8707, 0 } },
    { "&ExponentialE;", { 8519, 0 } },
    { "&Fcy;", { 1060, 0 } },
    { "&Ffr;", { 120073, 0 } },
    { "&FilledSmallSquare;", { 9724, 0 } },
    { "&FilledVerySmallSquare;", { 9642, 0 } },
    { "&Fopf;", { 120125, 0 } },
    { "&ForAll;", { 8704, 0 } },
    { "&Fouriertrf;", { 8497, 0 } },
    { "&Fscr;", { 8497, 0 } },
    { "&GJcy;", { 1027, 0 } },
    { "&GT;", { 62, 0 } },
    { "&Gamma;", { 915, 0 } },
    { "&Gammad;", { 988, 0 } },
    { "&Gbreve;", { 286, 0 } },
    { "&Gcedil;", { 290, 0 } },
    { "&Gcirc;", { 284, 0 } },
    { "&Gcy;", { 1043, 0 } },
    { "&Gdot;", { 288, 0 } },
    { "&Gfr;", { 120074, 0 } },
    { "&Gg;", { 8921, 0 } },
    { "&Gopf;", { 120126, 0 } },
    { "&GreaterEqual;", { 8805, 0 } },
    { "&GreaterEqualLess;", { 8923, 0 } },
    { "&GreaterFullEqual;", { 8807, 0 } },
    { "&GreaterGreater;", { 10914, 0 } },
    { "&GreaterLess;", { 8823, 0 } },
    { "&GreaterSlantEqual;", { 10878, 0 } },
    { "&GreaterTilde;", { 8819, 0 } },
    { "&Gscr;", { 119970, 0 } },
    { "&Gt;", { 8811, 0 } },
    { "&HARDcy;", { 1066, 0 } },
    { "&Hacek;", { 711, 0 } },
    { "&Hat;", { 94, 0 } },
    { "&Hcirc;", { 292, 0 } },
    { "&Hfr;", { 8460, 0 } },
    { "&HilbertSpace;", { 8459, 0 } },
    { "&Hopf;", { 8461, 0 } },
    { "&HorizontalLine;", { 9472, 0 } },
    { "&Hscr;", { 8459, 0 } },
    { "&Hstrok;", { 294, 0 } },
    { "&HumpDownHump;", { 8782, 0 } },
    { "&HumpEqual;", { 8783, 0 } },
    { "&IEcy;", { 1045, 0 } },
    { "&IJlig;", { 306, 0 } },
    { "&IOcy;", { 1025, 0 } },
    { "&Iacute;", { 205, 0 } },
    { "&Icirc;", { 206, 0 } },
    { "&Icy;", { 1048, 0 } },
    { "&Idot;", { 304, 0 } },
    { "&Ifr;", { 8465, 0 } },
    { "&Igrave;", { 204, 0 } },
    { "&Im;", { 8465, 0 } },
    { "&Imacr;", { 298, 0 } },
    { "&ImaginaryI;", { 8520, 0 } },
    { "&Implies;", { 8658, 0 } },
    { "&Int;", { 8748, 0 } },
    { "&Integral;", { 8747, 0 } },
    { "&Intersection;", { 8898, 0 } },
    { "&InvisibleComma;", { 8291, 0 } },
    { "&InvisibleTimes;", { 8290, 0 } },
    { "&Iogon;", { 302, 0 } },
    { "&Iopf;", { 120128, 0 } },
    { "&Iota;", { 921, 0 } },
    { "&Iscr;", { 8464, 0 } },
    { "&Itilde;", { 296, 0 } },
    { "&Iukcy;", { 1030, 0 } },
    { "&Iuml;", { 207, 0 } },
    { "&Jcirc;", { 308, 0 } },
    { "&Jcy;", { 1049, 0 } },
    { "&Jfr;", { 120077, 0 } },
    { "&Jopf;", { 120129, 0 } },
    { "&Jscr;", { 119973, 0 } },
    { "&Jsercy;", { 1032, 0 } },
    { "&Jukcy;", { 1028, 0 } },
    { "&KHcy;", { 1061, 0 } },
    { "&KJcy;", { 1036, 0 } },
    { "&Kappa;", { 922, 0 } },
    { "&Kcedil;", { 310, 0 } },
    { "&Kcy;", { 1050, 0 } },
    { "&Kfr;", { 120078, 0 } },
    { "&Kopf;", { 120130, 0 } },
    { "&Kscr;", { 119974, 0 } },
    { "&LJcy;", { 1033, 0 } },
    { "&LT;", { 60, 0 } },
    { "&Lacute;", { 313, 0 } },
    { "&Lambda;", { 923, 0 } },
    { "&Lang;", { 10218, 0 } },
    { "&Laplacetrf;", { 8466, 0 } },
    { "&Larr;", { 8606, 0 } },
    { "&Lcaron;", { 317, 0 } },
    { "&Lcedil;", { 315, 0 } },
    { "&Lcy;", { 1051, 0 } },
    { "&LeftAngleBracket;", { 10216, 0 } },
    { "&LeftArrow;", { 8592, 0 } },
    { "&LeftArrowBar;", { 8676, 0 } },
    { "&LeftArrowRightArrow;", { 8646, 0 } },
    { "&LeftCeiling;", { 8968, 0 } },
    { "&LeftDoubleBracket;", { 10214, 0 } },
    { "&LeftDownTeeVector;", { 10593, 0 } },
    { "&LeftDownVector;", { 8643, 0 } },
    { "&LeftDownVectorBar;", { 10585, 0 } },
    { "&LeftFloor;", { 8970, 0 } },
    { "&LeftRightArrow;", { 8596, 0 } },
    { "&LeftRightVector;", { 10574, 0 } },
    { "&LeftTee;", { 8867, 0 } },
    { "&LeftTeeArrow;", { 8612, 0 } },
    { "&LeftTeeVector;", { 10586, 0 } },
    { "&LeftTriangle;", { 8882, 0 } },
    { "&LeftTriangleBar;", { 10703, 0 } },
    { "&LeftTriangleEqual;", { 8884, 0 } },
    { "&LeftUpDownVector;", { 10577, 0 } },
    { "&LeftUpTeeVector;", { 10592, 0 } },
    { "&LeftUpVector;", { 8639, 0 } },
    { "&LeftUpVectorBar;", { 10584, 0 } },
    { "&LeftVector;", { 8636, 0 } },
    { "&LeftVectorBar;", { 10578, 0 } },
    { "&Leftarrow;", { 8656, 0 } },
    { "&Leftrightarrow;", { 8660, 0 } },
    { "&LessEqualGreater;", { 8922, 0 } },
    { "&LessFullEqual;", { 8806, 0 } },
    { "&LessGreater;", { 8822, 0 } },
    { "&LessLess;", { 10913, 0 } },
    { "&LessSlantEqual;", { 10877, 0 } },
    { "&LessTilde;", { 8818, 0 } },
    { "&Lfr;", { 120079, 0 } },
    { "&Ll;", { 8920, 0 } },
    { "&Lleftarrow;", { 8666, 0 } },
    { "&Lmidot;", { 319, 0 } },
    { "&LongLeftArrow;", { 10229, 0 } },
    { "&LongLeftRightArrow;", { 10231, 0 } },
    { "&LongRightArrow;", { 10230, 0 } },
    { "&Longleftarrow;", { 10232, 0 } },
    { "&Longleftrightarrow;", { 10234, 0 } },
    { "&Longrightarrow;", { 10233, 0 } },
    { "&Lopf;", { 120131, 0 } },
    { "&LowerLeftArrow;", { 8601, 0 } },
    { "&LowerRightArrow;", { 8600, 0 } },
    { "&Lscr;", { 8466, 0 } },
    { "&Lsh;", { 8624, 0 } },
    { "&Lstrok;", { 321, 0 } },
    { "&Lt;", { 8810, 0 } },
    { "&Map;", { 10501, 0 } },
    { "&Mcy;", { 1052, 0 } },
    { "&MediumSpace;", { 8287, 0 } },
    { "&Mellintrf;", { 8499, 0 } },
    { "&Mfr;", { 120080, 0 } },
    { "&MinusPlus;", { 8723, 0 } },
    { "&Mopf;", { 120132, 0 } },
    { "&Mscr;", { 8499, 0 } },
    { "&Mu;", { 924, 0 } },
    { "&NJcy;", { 1034, 0 } },
    { "&Nacute;", { 323, 0 } },
    { "&Ncaron;", { 327, 0 } },
    { "&Ncedil;", { 325, 0 } },
    { "&Ncy;", { 1053, 0 } },
    { "&NegativeMediumSpace;", { 8203, 0 } },
    { "&NegativeThickSpace;", { 8203, 0 } },
    { "&NegativeThinSpace;", { 8203, 0 } },
    { "&NegativeVeryThinSpace;", { 8203, 0 } },
    { "&NestedGreaterGreater;", { 8811, 0 } },
    { "&NestedLessLess;", { 8810, 0 } },
    { "&NewLine;", { 10, 0 } },
    { "&Nfr;", { 120081, 0 } },
    { "&NoBreak;", { 8288, 0 } },
    { "&NonBreakingSpace;", { 160, 0 } },
    { "&Nopf;", { 8469, 0 } },
    { "&Not;", { 10988, 0 } },
    { "&NotCongruent;", { 8802, 0 } },
    { "&NotCupCap;", { 8813, 0 } },
    { "&NotDoubleVerticalBar;", { 8742, 0 } },
    { "&NotElement;", { 8713, 0 } },
    { "&NotEqual;", { 8800, 0 } },
    { "&NotEqualTilde;", { 8770, 824 } },
    { "&NotExists;", { 8708, 0 } },
    { "&NotGreater;", { 8815, 0 } },
    { "&NotGreaterEqual;", { 8817, 0 } },
    { "&NotGreaterFullEqual;", { 8807, 824 } },
    { "&NotGreaterGreater;", { 8811, 824 } },
    { "&NotGreaterLess;", { 8825, 0 } },
    { "&NotGreaterSlantEqual;", { 10878, 824 } },
    { "&NotGreaterTilde;", { 8821, 0 } },
    { "&NotHumpDownHump;", { 8782, 824 } },
    { "&NotHumpEqual;", { 8783, 824 } },
    { "&NotLeftTriangle;", { 8938, 0 } },
    { "&NotLeftTriangleBar;", { 10703, 824 } },
    { "&NotLeftTriangleEqual;", { 8940, 0 } },
    { "&NotLess;", { 8814, 0 } },
    { "&NotLessEqual;", { 8816, 0 } },
    { "&NotLessGreater;", { 8824, 0 } },
    { "&NotLessLess;", { 8810, 824 } },
    { "&NotLessSlantEqual;", { 10877, 824 } },
    { "&NotLessTilde;", { 8820, 0 } },
    { "&NotNestedGreaterGreater;", { 10914, 824 } },
    { "&NotNestedLessLess;", { 10913, 824 } },
    { "&NotPrecedes;", { 8832, 0 } },
    { "&NotPrecedesEqual;", { 10927, 824 } },
    { "&NotPrecedesSlantEqual;", { 8928, 0 } },
    { "&NotReverseElement;", { 8716, 0 } },
    { "&NotRightTriangle;", { 8939, 0 } },
    { "&NotRightTriangleBar;", { 10704, 824 } },
    { "&NotRightTriangleEqual;", { 8941, 0 } },
    { "&NotSquareSubset;", { 8847, 824 } },
    { "&NotSquareSubsetEqual;", { 8930, 0 } },
    { "&NotSquareSuperset;", { 8848, 824 } },
    { "&NotSquareSupersetEqual;", { 8931, 0 } },
    { "&NotSubset;", { 8834, 8402 } },
    { "&NotSubsetEqual;", { 8840, 0 } },
    { "&NotSucceeds;", { 8833, 0 } },
    { "&NotSucceedsEqual;", { 10928, 824 } },
    { "&NotSucceedsSlantEqual;", { 8929, 0 } },
    { "&NotSucceedsTilde;", { 8831, 824 } },
    { "&NotSuperset;", { 8835, 8402 } },
    { "&NotSupersetEqual;", { 8841, 0 } },
    { "&NotTilde;", { 8769, 0 } },
    { "&NotTildeEqual;", { 8772, 0 } },
    { "&NotTildeFullEqual;", { 8775, 0 } },
    { "&NotTildeTilde;", { 8777, 0 } },
    { "&NotVerticalBar;", { 8740, 0 } },
    { "&Nscr;", { 119977, 0 } },
    { "&Ntilde;", { 209, 0 } },
    { "&Nu;", { 925, 0 } },
    { "&OElig;", { 338, 0 } },
    { "&Oacute;", { 211, 0 } },
    { "&Ocirc;", { 212, 0 } },
    { "&Ocy;", { 1054, 0 } },
    { "&Odblac;", { 336, 0 } },
    { "&Ofr;", { 120082, 0 } },
    { "&Ograve;", { 210, 0 } },
    { "&Omacr;", { 332, 0 } },
    { "&Omega;", { 937, 0 } },
    { "&Omicron;", { 927, 0 } },
    { "&Oopf;", { 120134, 0 } },
    { "&OpenCurlyDoubleQuote;", { 8220, 0 } },
    { "&OpenCurlyQuote;", { 8216, 0 } },
    { "&Or;", { 10836, 0 } },
    { "&Oscr;", { 119978, 0 } },
    { "&Oslash;", { 216, 0 } },
    { "&Otilde;", { 213, 0 } },
    { "&Otimes;", { 10807, 0 } },
    { "&Ouml;", { 214, 0 } },
    { "&OverBar;", { 8254, 0 } },
    { "&OverBrace;", { 9182, 0 } },
    { "&OverBracket;", { 9140, 0 } },
    { "&OverParenthesis;", { 9180, 0 } },
    { "&PartialD;", { 8706, 0 } },
    { "&Pcy;", { 1055, 0 } },
    { "&Pfr;", { 120083, 0 } },
    { "&Phi;", { 934, 0 } },
    { "&Pi;", { 928, 0 } },
    { "&PlusMinus;", { 177, 0 } },
    { "&Poincareplane;", { 8460, 0 } },
    { "&Popf;", { 8473, 0 } },
    { "&Pr;", { 10939, 0 } },
    { "&Precedes;", { 8826, 0 } },
    { "&PrecedesEqual;", { 10927, 0 } },
    { "&PrecedesSlantEqual;", { 8828, 0 } },
    { "&PrecedesTilde;", { 8830, 0 } },
    { "&Prime;", { 8243, 0 } },
    { "&Product;", { 8719, 0 } },
    { "&Proportion;", { 8759, 0 } },
    { "&Proportional;", { 8733, 0 } },
    { "&Pscr;", { 119979, 0 } },
    { "&Psi;", { 936, 0 } },
    { "&QUOT;", { 34, 0 } },
    { "&Qfr;", { 120084, 0 } },
    { "&Qopf;", { 8474, 0 } },
    { "&Qscr;", { 119980, 0 } },
    { "&RBarr;", { 10512, 0 } },
    { "&REG;", { 174, 0 } },
    { "&Racute;", { 340, 0 } },
    { "&Rang;", { 10219, 0 } },
    { "&Rarr;", { 8608, 0 } },
    { "&Rarrtl;", { 10518, 0 } },
    { "&Rcaron;", { 344, 0 } },
    { "&Rcedil;", { 342, 0 } },
    { "&Rcy;", { 1056, 0 } },
    { "&Re;", { 8476, 0 } },
    { "&ReverseElement;", { 8715, 0 } },
    { "&ReverseEquilibrium;", { 8651, 0 } },
    { "&ReverseUpEquilibrium;", { 10607, 0 } },
    { "&Rfr;", { 8476, 0 } },
    { "&Rho;", { 929, 0 } },
    { "&RightAngleBracket;", { 10217, 0 } },
    { "&RightArrow;", { 8594, 0 } },
    { "&RightArrowBar;", { 8677, 0 } },
    { "&RightArrowLeftArrow;", { 8644, 0 } },
    { "&RightCeiling;", { 8969, 0 } },
    { "&RightDoubleBracket;", { 10215, 0 } },
    { "&RightDownTeeVector;", { 10589, 0 } },
    { "&RightDownVector;", { 8642, 0 } },
    { "&RightDownVectorBar;", { 10581, 0 } },
    { "&RightFloor;", { 8971, 0 } },
    { "&RightTee;", { 8866, 0 } },
    { "&RightTeeArrow;", { 8614, 0 } },
    { "&RightTeeVector;", { 10587, 0 } },
    { "&RightTriangle;", { 8883, 0 } },
    { "&RightTriangleBar;", { 10704, 0 } },
    { "&RightTriangleEqual;", { 8885, 0 } },
    { "&RightUpDownVector;", { 10575, 0 } },
    { "&RightUpTeeVector;", { 10588, 0 } },
    { "&RightUpVector;", { 8638, 0 } },
    { "&RightUpVectorBar;", { 10580, 0 } },
    { "&RightVector;", { 8640, 0 } },
    { "&RightVectorBar;", { 10579, 0 } },
    { "&Rightarrow;", { 8658, 0 } },
    { "&Ropf;", { 8477, 0 } },
    { "&RoundImplies;", { 10608, 0 } },
    { "&Rrightarrow;", { 8667, 0 } },
    { "&Rscr;", { 8475, 0 } },
    { "&Rsh;", { 8625, 0 } },
    { "&RuleDelayed;", { 10740, 0 } },
    { "&SHCHcy;", { 1065, 0 } },
    { "&SHcy;", { 1064, 0 } },
    { "&SOFTcy;", { 1068, 0 } },
    { "&Sacute;", { 346, 0 } },
    { "&Sc;", { 10940, 0 } },
    { "&Scaron;", { 352, 0 } },
    { "&Scedil;", { 350, 0 } },
    { "&Scirc;", { 348, 0 } },
    { "&Scy;", { 1057, 0 } },
    { "&Sfr;", { 120086, 0 } },
    { "&ShortDownArrow;", { 8595, 0 } },
    { "&ShortLeftArrow;", { 8592, 0 } },
    { "&ShortRightArrow;", { 8594, 0 } },
    { "&ShortUpArrow;", { 8593, 0 } },
    { "&Sigma;", { 931, 0 } },
    { "&SmallCircle;", { 8728, 0 } },
    { "&Sopf;", { 120138, 0 } },
    { "&Sqrt;", { 8730, 0 } },
    { "&Square;", { 9633, 0 } },
    { "&SquareIntersection;", { 8851, 0 } },
    { "&SquareSubset;", { 8847, 0 } },
    { "&SquareSubsetEqual;", { 8849, 0 } },
    { "&SquareSuperset;", { 8848, 0 } },
    { "&SquareSupersetEqual;", { 8850, 0 } },
    { "&SquareUnion;", { 8852, 0 } },
    { "&Sscr;", { 119982, 0 } },
    { "&Star;", { 8902, 0 } },
    { "&Sub;", { 8912, 0 } },
    { "&Subset;", { 8912, 0 } },
    { "&SubsetEqual;", { 8838, 0 } },
    { "&Succeeds;", { 8827, 0 } },
    { "&SucceedsEqual;", { 10928, 0 } },
    { "&SucceedsSlantEqual;", { 8829, 0 } },
    { "&SucceedsTilde;", { 8831, 0 } },
    { "&SuchThat;", { 8715, 0 } },
    { "&Sum;", { 8721, 0 } },
    { "&Sup;", { 8913, 0 } },
    { "&Superset;", { 8835, 0 } },
    { "&SupersetEqual;", { 8839, 0 } },
    { "&Supset;", { 8913, 0 } },
    { "&THORN;", { 222, 0 } },
    { "&TRADE;", { 8482, 0 } },
    { "&TSHcy;", { 1035, 0 } },
    { "&TScy;", { 1062, 0 } },
    { "&Tab;", { 9, 0 } },
    { "&Tau;", { 932, 0 } },
    { "&Tcaron;", { 356, 0 } },
    { "&Tcedil;", { 354, 0 } },
    { "&Tcy;", { 1058, 0 } },
    { "&Tfr;", { 120087, 0 } },
    { "&Therefore;", { 8756, 0 } },
    { "&Theta;", { 920, 0 } },
    { "&ThickSpace;", { 8287, 8202 } },
    { "&ThinSpace;", { 8201, 0 } },
    { "&Tilde;", { 8764, 0 } },
    { "&TildeEqual;", { 8771, 0 } },
    { "&TildeFullEqual;", { 8773, 0 } },
    { "&TildeTilde;", { 8776, 0 } },
    { "&Topf;", { 120139, 0 } },
    { "&TripleDot;", { 8411, 0 } },
    { "&Tscr;", { 119983, 0 } },
    { "&Tstrok;", { 358, 0 } },
    { "&Uacute;", { 218, 0 } },
    { "&Uarr;", { 8607, 0 } },
    { "&Uarrocir;", { 10569, 0 } },
    { "&Ubrcy;", { 1038, 0 } },
    { "&Ubreve;", { 364, 0 } },
    { "&Ucirc;", { 219, 0 } },
    { "&Ucy;", { 1059, 0 } },
    { "&Udblac;", { 368, 0 } },
    { "&Ufr;", { 120088, 0 } },
    { "&Ugrave;", { 217, 0 } },
    { "&Umacr;", { 362, 0 } },
    { "&UnderBar;", { 95, 0 } },
    { "&UnderBrace;", { 9183, 0 } },
    { "&UnderBracket;", { 9141, 0 } },
    { "&UnderParenthesis;", { 9181, 0 } },
    { "&Union;", { 8899, 0 } },
    { "&UnionPlus;", { 8846, 0 } },
    { "&Uogon;", { 370, 0 } },
    { "&Uopf;", { 120140, 0 } },
    { "&UpArrow;", { 8593, 0 } },
    { "&UpArrowBar;", { 10514, 0 } },
    { "&UpArrowDownArrow;", { 8645, 0 } },
    { "&UpDownArrow;", { 8597, 0 } },
    { "&UpEquilibrium;", { 10606, 0 } },
    { "&UpTee;", { 8869, 0 } },
    { "&UpTeeArrow;", { 8613, 0 } },
    { "&Uparrow;", { 8657, 0 } },
    { "&Updownarrow;", { 8661, 0 } },
    { "&UpperLeftArrow;", { 8598, 0 } },
    { "&UpperRightArrow;", { 8599, 0 } },
    { "&Upsi;", { 978, 0 } },
    { "&Upsilon;", { 933, 0 } },
    { "&Uring;", { 366, 0 } },
    { "&Uscr;", { 119984, 0 } },
    { "&Utilde;", { 360, 0 } },
    { "&Uuml;", { 220, 0 } },
    { "&VDash;", { 8875, 0 } },
    { "&Vbar;", { 10987, 0 } },
    { "&Vcy;", { 1042, 0 } },
    { "&Vdash;", { 8873, 0 } },
    { "&Vdashl;", { 10982, 0 } },
    { "&Vee;", { 8897, 0 } },
    { "&Verbar;", { 8214, 0 } },
    { "&Vert;", { 8214, 0 } },
    { "&VerticalBar;", { 8739, 0 } },
    { "&VerticalLine;", { 124, 0 } },
    { "&VerticalSeparator;", { 10072, 0 } },
    { "&VerticalTilde;", { 8768, 0 } },
    { "&VeryThinSpace;", { 8202, 0 } },
    { "&Vfr;", { 120089, 0 } },
    { "&Vopf;", { 120141, 0 } },
    { "&Vscr;", { 119985, 0 } },
    { "&Vvdash;", { 8874, 0 } },
    { "&Wcirc;", { 372, 0 } },
    { "&Wedge;", { 8896, 0 } },
    { "&Wfr;", { 120090, 0 } },
    { "&Wopf;", { 120142, 0 } },
    { "&Wscr;", { 119986, 0 } },
    { "&Xfr;", { 120091, 0 } },
    { "&Xi;", { 926, 0 } },
    { "&Xopf;", { 120143, 0 } },
    { "&Xscr;", { 119987, 0 } },
    { "&YAcy;", { 1071, 0 } },
    { "&YIcy;", { 1031, 0 } },
    { "&YUcy;", { 1070, 0 } },
    { "&Yacute;", { 221, 0 } },
    { "&Ycirc;", { 374, 0 } },
    { "&Ycy;", { 1067, 0 } },
    { "&Yfr;", { 120092, 0 } },
    { "&Yopf;", { 120144, 0 } },
    { "&Yscr;", { 119988, 0 } },
    { "&Yuml;", { 376, 0 } },
    { "&ZHcy;", { 1046, 0 } },
    { "&Zacute;", { 377, 0 } },
    { "&Zcaron;", { 381, 0 } },
    { "&Zcy;", { 1047, 0 } },
    { "&Zdot;", { 379, 0 } },
    { "&ZeroWidthSpace;", { 8203, 0 } },
    { "&Zeta;", { 918, 0 } },
    { "&Zfr;", { 8488, 0 } },
    { "&Zopf;", { 8484, 0 } },
    { "&Zscr;", { 119989, 0 } },
    { "&aacute;", { 225, 0 } },
    { "&abreve;", { 259, 0 } },
    { "&ac;", { 8766, 0 } },
    { "&acE;", { 8766, 819 } },
    { "&acd;", { 8767, 0 } },
    { "&acirc;", { 226, 0 } },
    { "&acute;", { 180, 0 } },
    { "&acy;", { 1072, 0 } },
    { "&aelig;", { 230, 0 } },
    { "&af;", { 8289, 0 } },
    { "&afr;", { 120094, 0 } },
    { "&agrave;", { 224, 0 } },
    { "&alefsym;", { 8501, 0 } },
    { "&aleph;", { 8501, 0 } },
    { "&alpha;", { 945, 0 } },
    { "&amacr;", { 257, 0 } },
    { "&amalg;", { 10815, 0 } },
    { "&amp;", { 38, 0 } },
    { "&and;", { 8743, 0 } },
    { "&andand;", { 10837, 0 } },
    { "&andd;", { 10844, 0 } },
    { "&andslope;", { 10840, 0 } },
    { "&andv;", { 10842, 0 } },
    { "&ang;", { 8736, 0 } },
    { "&ange;", { 10660, 0 } },
    { "&angle;", { 8736, 0 } },
    { "&angmsd;", { 8737, 0 } },
    { "&angmsdaa;", { 10664, 0 } },
    { "&angmsdab;", { 10665, 0 } },
    { "&angmsdac;", { 10666, 0 } },
    { "&angmsdad;", { 10667, 0 } },
    { "&angmsdae;", { 10668, 0 } },
    { "&angmsdaf;", { 10669, 0 } },
    { "&angmsdag;", { 10670, 0 } },
    { "&angmsdah;", { 10671, 0 } },
    { "&angrt;", { 8735, 0 } },
    { "&angrtvb;", { 8894, 0 } },
    { "&angrtvbd;", { 10653, 0 } },
    { "&angsph;", { 8738, 0 } },
    { "&angst;", { 197, 0 } },
    { "&angzarr;", { 9084, 0 } },
    { "&aogon;", { 261, 0 } },
    { "&aopf;", { 120146, 0 } },
    { "&ap;", { 8776, 0 } },
    { "&apE;", { 10864, 0 } },
    { "&apacir;", { 10863, 0 } },
    { "&ape;", { 8778, 0 } },
    { "&apid;", { 8779, 0 } },
    { "&apos;", { 39, 0 } },
    { "&approx;", { 8776, 0 } },
    { "&approxeq;", { 8778, 0 } },
    { "&aring;", { 229, 0 } },
    { "&ascr;", { 119990, 0 } },
    { "&ast;", { 42, 0 } },
    { "&asymp;", { 8776, 0 } },
    { "&asympeq;", { 8781, 0 } },
    { "&atilde;", { 227, 0 } },
    { "&auml;", { 228, 0 } },
    { "&awconint;", { 8755, 0 } },
    { "&awint;", { 10769, 0 } },
    { "&bNot;", { 10989, 0 } },
    { "&backcong;", { 8780, 0 } },
    { "&backepsilon;", { 1014, 0 } },
    { "&backprime;", { 8245, 0 } },
    { "&backsim;", { 8765, 0 } },
    { "&backsimeq;", { 8909, 0 } },
    { "&barvee;", { 8893, 0 } },
    { "&barwed;", { 8965, 0 } },
    { "&barwedge;", { 8965, 0 } },
    { "&bbrk;", { 9141, 0 } },
    { "&bbrktbrk;", { 9142, 0 } },
    { "&bcong;", { 8780, 0 } },
    { "&bcy;", { 1073, 0 } },
    { "&bdquo;", { 8222, 0 } },
    { "&becaus;", { 8757, 0 } },
    { "&because;", { 8757, 0 } },
    { "&bemptyv;", { 10672, 0 } },
    { "&bepsi;", { 1014, 0 } },
    { "&bernou;", { 8492, 0 } },
    { "&beta;", { 946, 0 } },
    { "&beth;", { 8502, 0 } },
    { "&between;", { 8812, 0 } },
    { "&bfr;", { 120095, 0 } },
    { "&bigcap;", { 8898, 0 } },
    { "&bigcirc;", { 9711, 0 } },
    { "&bigcup;", { 8899, 0 } },
    { "&bigodot;", { 10752, 0 } },
    { "&bigoplus;", { 10753, 0 } },
    { "&bigotimes;", { 10754, 0 } },
    { "&bigsqcup;", { 10758, 0 } },
    { "&bigstar;", { 9733, 0 } },
    { "&bigtriangledown;", { 9661, 0 } },
    { "&bigtriangleup;", { 9651, 0 } },
    { "&biguplus;", { 10756, 0 } },
    { "&bigvee;", { 8897, 0 } },
    { "&bigwedge;", { 8896, 0 } },
    { "&bkarow;", { 10509, 0 } },
    { "&blacklozenge;", { 10731, 0 } },
    { "&blacksquare;", { 9642, 0 } },
    { "&blacktriangle;", { 9652, 0 } },
    { "&blacktriangledown;", { 9662, 0 } },
    { "&blacktriangleleft;", { 9666, 0 } },
    { "&blacktriangleright;", { 9656, 0 } },
    { "&blank;", { 9251, 0 } },
    { "&blk12;", { 9618, 0 } },
    { "&blk14;", { 9617, 0 } },
    { "&blk34;", { 9619, 0 } },
    { "&block;", { 9608, 0 } },
    { "&bne;", { 61, 8421 } },
    { "&bnequiv;", { 8801, 8421 } },
    { "&bnot;", { 8976, 0 } },
    { "&bopf;", { 120147, 0 } },
    { "&bot;", { 8869, 0 } },
    { "&bottom;", { 8869, 0 } },
    { "&bowtie;", { 8904, 0 } },
    { "&boxDL;", { 9559, 0 } },
    { "&boxDR;", { 9556, 0 } },
    { "&boxDl;", { 9558, 0 } },
    { "&boxDr;", { 9555, 0 } },
    { "&boxH;", { 9552, 0 } },
    { "&boxHD;", { 9574, 0 } },
    { "&boxHU;", { 9577, 0 } },
    { "&boxHd;", { 9572, 0 } },
    { "&boxHu;", { 9575, 0 } },
    { "&boxUL;", { 9565, 0 } },
    { "&boxUR;", { 9562, 0 } },
    { "&boxUl;", { 9564, 0 } },
    { "&boxUr;", { 9561, 0 } },
    { "&boxV;", { 9553, 0 } },
    { "&boxVH;", { 9580, 0 } },
    { "&boxVL;", { 9571, 0 } },
    { "&boxVR;", { 9568, 0 } },
    { "&boxVh;", { 9579, 0 } },
    { "&boxVl;", { 9570, 0 } },
    { "&boxVr;", { 9567, 0 } },
    { "&boxbox;", { 10697, 0 } },
    { "&boxdL;", { 9557, 0 } },
    { "&boxdR;", { 9554, 0 } },
    { "&boxdl;", { 9488, 0 } },
    { "&boxdr;", { 9484, 0 } },
    { "&boxh;", { 9472, 0 } },
    { "&boxhD;", { 9573, 0 } },
    { "&boxhU;", { 9576, 0 } },
    { "&boxhd;", { 9516, 0 } },
    { "&boxhu;", { 9524, 0 } },
    { "&boxminus;", { 8863, 0 } },
    { "&boxplus;", { 8862, 0 } },
    { "&boxtimes;", { 8864, 0 } },
    { "&boxuL;", { 9563, 0 } },
    { "&boxuR;", { 9560, 0 } },
    { "&boxul;", { 9496, 0 } },
    { "&boxur;", { 9492, 0 } },
    { "&boxv;", { 9474, 0 } },
    { "&boxvH;", { 9578, 0 } },
    { "&boxvL;", { 9569, 0 } },
    { "&boxvR;", { 9566, 0 } },
    { "&boxvh;", { 9532, 0 } },
    { "&boxvl;", { 9508, 0 } },
    { "&boxvr;", { 9500, 0 } },
    { "&bprime;", { 8245, 0 } },
    { "&breve;", { 728, 0 } },
    { "&brvbar;", { 166, 0 } },
    { "&bscr;", { 119991, 0 } },
    { "&bsemi;", { 8271, 0 } },
    { "&bsim;", { 8765, 0 } },
    { "&bsime;", { 8909, 0 } },
    { "&bsol;", { 92, 0 } },
    { "&bsolb;", { 10693, 0 } },
    { "&bsolhsub;", { 10184, 0 } },
    { "&bull;", { 8226, 0 } },
    { "&bullet;", { 8226, 0 } },
    { "&bump;", { 8782, 0 } },
    { "&bumpE;", { 10926, 0 } },
    { "&bumpe;", { 8783, 0 } },
    { "&bumpeq;", { 8783, 0 } },
    { "&cacute;", { 263, 0 } },
    { "&cap;", { 8745, 0 } },
    { "&capand;", { 10820, 0 } },
    { "&capbrcup;", { 10825, 0 } },
    { "&capcap;", { 10827, 0 } },
    { "&capcup;", { 10823, 0 } },
    { "&capdot;", { 10816, 0 } },
    { "&caps;", { 8745, 65024 } },
    { "&caret;", { 8257, 0 } },
    { "&caron;", { 711, 0 } },
    { "&ccaps;", { 10829, 0 } },
    { "&ccaron;", { 269, 0 } },
    { "&ccedil;", { 231, 0 } },
    { "&ccirc;", { 265, 0 } },
    { "&ccups;", { 10828, 0 } },
    { "&ccupssm;", { 10832, 0 } },
    { "&cdot;", { 267, 0 } },
    { "&cedil;", { 184, 0 } },
    { "&cemptyv;", { 10674, 0 } },
    { "&cent;", { 162, 0 } },
    { "&centerdot;", { 183, 0 } },
    { "&cfr;", { 120096, 0 } },
    { "&chcy;", { 1095, 0 } },
    { "&check;", { 10003, 0 } },
    { "&checkmark;", { 10003, 0 } },
    { "&chi;", { 967, 0 } },
    { "&cir;", { 9675, 0 } },
    { "&cirE;", { 10691, 0 } },
    { "&circ;", { 710, 0 } },
    { "&circeq;", { 8791, 0 } },
    { "&circlearrowleft;", { 8634, 0 } },
    { "&circlearrowright;", { 8635, 0 } },
    { "&circledR;", { 174, 0 } },
    { "&circledS;", { 9416, 0 } },
    { "&circledast;", { 8859, 0 } },
    { "&circledcirc;", { 8858, 0 } },
    { "&circleddash;", { 8861, 0 } },
    { "&cire;", { 8791, 0 } },
    { "&cirfnint;", { 10768, 0 } },
    { "&cirmid;", { 10991, 0 } },
    { "&cirscir;", { 10690, 0 } },
    { "&clubs;", { 9827, 0 } },
    { "&clubsuit;", { 9827, 0 } },
    { "&colon;", { 58, 0 } },
    { "&colone;", { 8788, 0 } },
    { "&coloneq;", { 8788, 0 } },
    { "&comma;", { 44, 0 } },
    { "&commat;", { 64, 0 } },
    { "&comp;", { 8705, 0 } },
    { "&compfn;", { 8728, 0 } },
    { "&complement;", { 8705, 0 } },
    { "&complexes;", { 8450, 0 } },
    { "&cong;", { 8773, 0 } },
    { "&congdot;", { 10861, 0 } },
    { "&conint;", { 8750, 0 } },
    { "&copf;", { 120148, 0 } },
    { "&coprod;", { 8720, 0 } },
    { "&copy;", { 169, 0 } },
    { "&copysr;", { 8471, 0 } },
    { "&crarr;", { 8629, 0 } },
    { "&cross;", { 10007, 0 } },
    { "&cscr;", { 119992, 0 } },
    { "&csub;", { 10959, 0 } },
    { "&csube;", { 10961, 0 } },
    { "&csup;", { 10960, 0 } },
    { "&csupe;", { 10962, 0 } },
    { "&ctdot;", { 8943, 0 } },
    { "&cudarrl;", { 10552, 0 } },
    { "&cudarrr;", { 10549, 0 } },
    { "&cuepr;", { 8926, 0 } },
    { "&cuesc;", { 8927, 0 } },
    { "&cularr;", { 8630, 0 } },
    { "&cularrp;", { 10557, 0 } },
    { "&cup;", { 8746, 0 } },
    { "&cupbrcap;", { 10824, 0 } },
    { "&cupcap;", { 10822, 0 } },
    { "&cupcup;", { 10826, 0 } },
    { "&cupdot;", { 8845, 0 } },
    { "&cupor;", { 10821, 0 } },
    { "&cups;", { 8746, 65024 } },
    { "&curarr;", { 8631, 0 } },
    { "&curarrm;", { 10556, 0 } },
    { "&curlyeqprec;", { 8926, 0 } },
    { "&curlyeqsucc;", { 8927, 0 } },
    { "&curlyvee;", { 8910, 0 } },
    { "&curlywedge;", { 8911, 0 } },
    { "&curren;", { 164, 0 } },
    { "&curvearrowleft;", { 8630, 0 } },
    { "&curvearrowright;", { 8631, 0 } },
    { "&cuvee;", { 8910, 0 } },
    { "&cuwed;", { 8911, 0 } },
    { "&cwconint;", { 8754, 0 } },
    { "&cwint;", { 8753, 0 } },
    { "&cylcty;", { 9005, 0 } },
    { "&dArr;", { 8659, 0 } },
    { "&dHar;", { 10597, 0 } },
    { "&dagger;", { 8224, 0 } },
    { "&daleth;", { 8504, 0 } },
    { "&darr;", { 8595, 0 } },
    { "&dash;", { 8208, 0 } },
    { "&dashv;", { 8867, 0 } },
    { "&dbkarow;", { 10511, 0 } },
    { "&dblac;", { 733, 0 } },
    { "&dcaron;", { 271, 0 } },
    { "&dcy;", { 1076, 0 } },
    { "&dd;", { 8518, 0 } },
    { "&ddagger;", { 8225, 0 } },
    { "&ddarr;", { 8650, 0 } },
    { "&ddotseq;", { 10871, 0 } },
    { "&deg;", { 176, 0 } },
    { "&delta;", { 948, 0 } },
    { "&demptyv;", { 10673, 0 } },
    { "&dfisht;", { 10623, 0 } },
    { "&dfr;", { 120097, 0 } },
    { "&dharl;", { 8643, 0 } },
    { "&dharr;", { 8642, 0 } },
    { "&diam;", { 8900, 0 } },
    { "&diamond;", { 8900, 0 } },
    { "&diamondsuit;", { 9830, 0 } },
    { "&diams;", { 9830, 0 } },
    { "&die;", { 168, 0 } },
    { "&digamma;", { 989, 0 } },
    { "&disin;", { 8946, 0 } },
    { "&div;", { 247, 0 } },
    { "&divide;", { 247, 0 } },
    { "&divideontimes;", { 8903, 0 } },
    { "&divonx;", { 8903, 0 } },
    { "&djcy;", { 1106, 0 } },
    { "&dlcorn;", { 8990, 0 } },
    { "&dlcrop;", { 8973, 0 } },
    { "&dollar;", { 36, 0 } },
    { "&dopf;", { 120149, 0 } },
    { "&dot;", { 729, 0 } },
    { "&doteq;", { 8784, 0 } },
    { "&doteqdot;", { 8785, 0 } },
    { "&dotminus;", { 8760, 0 } },
    { "&dotplus;", { 8724, 0 } },
    { "&dotsquare;", { 8865, 0 } },
    { "&doublebarwedge;", { 8966, 0 } },
    { "&downarrow;", { 8595, 0 } },
    { "&downdownarrows;", { 8650, 0 } },
    { "&downharpoonleft;", { 8643, 0 } },
    { "&downharpoonright;", { 8642, 0 } },
    { "&drbkarow;", { 10512, 0 } },
    { "&drcorn;", { 8991, 0 } },
    { "&drcrop;", { 8972, 0 } },
    { "&dscr;", { 119993, 0 } },
    { "&dscy;", { 1109, 0 } },
    { "&dsol;", { 10742, 0 } },
    { "&dstrok;", { 273, 0 } },
    { "&dtdot;", { 8945, 0 } },
    { "&dtri;", { 9663, 0 } },
    { "&dtrif;", { 9662, 0 } },
    { "&duarr;", { 8693, 0 } },
    { "&duhar;", { 10607, 0 } },
    { "&dwangle;", { 10662, 0 } },
    { "&dzcy;", { 1119, 0 } },
    { "&dzigrarr;", { 10239, 0 } },
    { "&eDDot;", { 10871, 0 } },
    { "&eDot;", { 8785, 0 } },
    { "&eacute;", { 233, 0 } },
    { "&easter;", { 10862, 0 } },
    { "&ecaron;", { 283, 0 } },
    { "&ecir;", { 8790, 0 } },
    { "&ecirc;", { 234, 0 } },
    { "&ecolon;", { 8789, 0 } },
    { "&ecy;", { 1101, 0 } },
    { "&edot;", { 279, 0 } },
    { "&ee;", { 8519, 0 } },
    { "&efDot;", { 8786, 0 } },
    { "&efr;", { 120098, 0 } },
    { "&eg;", { 10906, 0 } },
    { "&egrave;", { 232, 0 } },
    { "&egs;", { 10902, 0 } },
    { "&egsdot;", { 10904, 0 } },
    { "&el;", { 10905, 0 } },
    { "&elinters;", { 9191, 0 } },
    { "&ell;", { 8467, 0 } },
    { "&els;", { 10901, 0 } },
    { "&elsdot;", { 10903, 0 } },
    { "&emacr;", { 275, 0 } },
    { "&empty;", { 8709, 0 } },
    { "&emptyset;", { 8709, 0 } },
    { "&emptyv;", { 8709, 0 } },
    { "&emsp13;", { 8196, 0 } },
    { "&emsp14;", { 8197, 0 } },
    { "&emsp;", { 8195, 0 } },
    { "&eng;", { 331, 0 } },
    { "&ensp;", { 8194, 0 } },
    { "&eogon;", { 281, 0 } },
    { "&eopf;", { 120150, 0 } },
    { "&epar;", { 8917, 0 } },
    { "&eparsl;", { 10723, 0 } },
    { "&eplus;", { 10865, 0 } },
    { "&epsi;", { 949, 0 } },
    { "&epsilon;", { 949, 0 } },
    { "&epsiv;", { 1013, 0 } },
    { "&eqcirc;", { 8790, 0 } },
    { "&eqcolon;", { 8789, 0 } },
    { "&eqsim;", { 8770, 0 } },
    { "&eqslantgtr;", { 10902, 0 } },
    { "&eqslantless;", { 10901, 0 } },
    { "&equals;", { 61, 0 } },
    { "&equest;", { 8799, 0 } },
    { "&equiv;", { 8801, 0 } },
    { "&equivDD;", { 10872, 0 } },
    { "&eqvparsl;", { 10725, 0 } },
    { "&erDot;", { 8787, 0 } },
    { "&erarr;", { 10609, 0 } },
    { "&escr;", { 8495, 0 } },
    { "&esdot;", { 8784, 0 } },
    { "&esim;", { 8770, 0 } },
    { "&eta;", { 951, 0 } },
    { "&eth;", { 240, 0 } },
    { "&euml;", { 235, 0 } },
    { "&euro;", { 8364, 0 } },
    { "&excl;", { 33, 0 } },
    { "&exist;", { 8707, 0 } },
    { "&expectation;", { 8496, 0 } },
    { "&exponentiale;", { 8519, 0 } },
    { "&fallingdotseq;", { 8786, 0 } },
    { "&fcy;", { 1092, 0 } },
    { "&female;", { 9792, 0 } },
    { "&ffilig;", { 64259, 0 } },
    { "&fflig;", { 64256, 0 } },
    { "&ffllig;", { 64260, 0 } },
    { "&ffr;", { 120099, 0 } },
    { "&filig;", { 64257, 0 } },
    { "&fjlig;", { 102, 106 } },
    { "&flat;", { 9837, 0 } },
    { "&fllig;", { 64258, 0 } },
    { "&fltns;", { 9649, 0 } },
    { "&fnof;", { 402, 0 } },
    { "&fopf;", { 120151, 0 } },
    { "&forall;", { 8704, 0 } },
    { "&fork;", { 8916, 0 } },
    { "&forkv;", { 10969, 0 } },
    { "&fpartint;", { 10765, 0 } },
    { "&frac12;", { 189, 0 } },
    { "&frac13;", { 8531, 0 } },
    { "&frac14;", { 188, 0 } },
    { "&frac15;", { 8533, 0 } },
    { "&frac16;", { 8537, 0 } },
    { "&frac18;", { 8539, 0 } },
    { "&frac23;", { 8532, 0 } },
    { "&frac25;", { 8534, 0 } },
    { "&frac34;", { 190, 0 } },
    { "&frac35;", { 8535, 0 } },
    { "&frac38;", { 8540, 0 } },
    { "&frac45;", { 8536, 0 } },
    { "&frac56;", { 8538, 0 } },
    { "&frac58;", { 8541, 0 } },
    { "&frac78;", { 8542, 0 } },
    { "&frasl;", { 8260, 0 } },
    { "&frown;", { 8994, 0 } },
    { "&fscr;", { 119995, 0 } },
    { "&gE;", { 8807, 0 } },
    { "&gEl;", { 10892, 0 } },
    { "&gacute;", { 501, 0 } },
    { "&gamma;", { 947, 0 } },
    { "&gammad;", { 989, 0 } },
    { "&gap;", { 10886, 0 } },
    { "&gbreve;", { 287, 0 } },
    { "&gcirc;", { 285, 0 } },
    { "&gcy;", { 1075, 0 } },
    { "&gdot;", { 289, 0 } },
    { "&ge;", { 8805, 0 } },
    { "&gel;", { 8923, 0 } },
    { "&geq;", { 8805, 0 } },
    { "&geqq;", { 8807, 0 } },
    { "&geqslant;", { 10878, 0 } },
    { "&ges;", { 10878, 0 } },
    { "&gescc;", { 10921, 0 } },
    { "&gesdot;", { 10880, 0 } },
    { "&gesdoto;", { 10882, 0 } },
    { "&gesdotol;", { 10884, 0 } },
    { "&gesl;", { 8923, 65024 } },
    { "&gesles;", { 10900, 0 } },
    { "&gfr;", { 120100, 0 } },
    { "&gg;", { 8811, 0 } },
    { "&ggg;", { 8921, 0 } },
    { "&gimel;", { 8503, 0 } },
    { "&gjcy;", { 1107, 0 } },
    { "&gl;", { 8823, 0 } },
    { "&glE;", { 10898, 0 } },
    { "&gla;", { 10917, 0 } },
    { "&glj;", { 10916, 0 } },
    { "&gnE;", { 8809, 0 } },
    { "&gnap;", { 10890, 0 } },
    { "&gnapprox;", { 10890, 0 } },
    { "&gne;", { 10888, 0 } },
    { "&gneq;", { 10888, 0 } },
    { "&gneqq;", { 8809, 0 } },
    { "&gnsim;", { 8935, 0 } },
    { "&gopf;", { 120152, 0 } },
    { "&grave;", { 96, 0 } },
    { "&gscr;", { 8458, 0 } },
    { "&gsim;", { 8819, 0 } },
    { "&gsime;", { 10894, 0 } },
    { "&gsiml;", { 10896, 0 } },
    { "&gt;", { 62, 0 } },
    { "&gtcc;", { 10919, 0 } },
    { "&gtcir;", { 10874, 0 } },
    { "&gtdot;", { 8919, 0 } },
    { "&gtlPar;", { 10645, 0 } },
    { "&gtquest;", { 10876, 0 } },
    { "&gtrapprox;", { 10886, 0 } },
    { "&gtrarr;", { 10616, 0 } },
    { "&gtrdot;", { 8919, 0 } },
    { "&gtreqless;", { 8923, 0 } },
    { "&gtreqqless;", { 10892, 0 } },
    { "&gtrless;", { 8823, 0 } },
    { "&gtrsim;", { 8819, 0 } },
    { "&gvertneqq;", { 8809, 65024 } },
    { "&gvnE;", { 8809, 65024 } },
    { "&hArr;", { 8660, 0 } },
    { "&hairsp;", { 8202, 0 } },
    { "&half;", { 189, 0 } },
    { "&hamilt;", { 8459, 0 } },
    { "&hardcy;", { 1098, 0 } },
    { "&harr;", { 8596, 0 } },
    { "&harrcir;", { 10568, 0 } },
    { "&harrw;", { 8621, 0 } },
    { "&hbar;", { 8463, 0 } },
    { "&hcirc;", { 293, 0 } },
    { "&hearts;", { 9829, 0 } },
    { "&heartsuit;", { 9829, 0 } },
    { "&hellip;", { 8230, 0 } },
    { "&hercon;", { 8889, 0 } },
    { "&hfr;", { 120101, 0 } },
    { "&hksearow;", { 10533, 0 } },
    { "&hkswarow;", { 10534, 0 } },
    { "&hoarr;", { 8703, 0 } },
    { "&homtht;", { 8763, 0 } },
    { "&hookleftarrow;", { 8617, 0 } },
    { "&hookrightarrow;", { 8618, 0 } },
    { "&hopf;", { 120153, 0 } },
    { "&horbar;", { 8213, 0 } },
    { "&hscr;", { 119997, 0 } },
    { "&hslash;", { 8463, 0 } },
    { "&hstrok;", { 295, 0 } },
    { "&hybull;", { 8259, 0 } },
    { "&hyphen;", { 8208, 0 } },
    { "&iacute;", { 237, 0 } },
    { "&ic;", { 8291, 0 } },
    { "&icirc;", { 238, 0 } },
    { "&icy;", { 1080, 0 } },
    { "&iecy;", { 1077, 0 } },
    { "&iexcl;", { 161, 0 } },
    { "&iff;", { 8660, 0 } },
    { "&ifr;", { 120102, 0 } },
    { "&igrave;", { 236, 0 } },
    { "&ii;", { 8520, 0 } },
    { "&iiiint;", { 10764, 0 } },
    { "&iiint;", { 8749, 0 } },
    { "&iinfin;", { 10716, 0 } },
    { "&iiota;", { 8489, 0 } },
    { "&ijlig;", { 307, 0 } },
    { "&imacr;", { 299, 0 } },
    { "&image;", { 8465, 0 } },
    { "&imagline;", { 8464, 0 } },
    { "&imagpart;", { 8465, 0 } },
    { "&imath;", { 305, 0 } },
    { "&imof;", { 8887, 0 } },
    { "&imped;", { 437, 0 } },
    { "&in;", { 8712, 0 } },
    { "&incare;", { 8453, 0 } },
    { "&infin;", { 8734, 0 } },
    { "&infintie;", { 10717, 0 } },
    { "&inodot;", { 305, 0 } },
    { "&int;", { 8747, 0 } },
    { "&intcal;", { 8890, 0 } },
    { "&integers;", { 8484, 0 } },
    { "&intercal;", { 8890, 0 } },
    { "&intlarhk;", { 10775, 0 } },
    { "&intprod;", { 10812, 0 } },
    { "&iocy;", { 1105, 0 } },
    { "&iogon;", { 303, 0 } },
    { "&iopf;", { 120154, 0 } },
    { "&iota;", { 953, 0 } },
    { "&iprod;", { 10812, 0 } },
    { "&iquest;", { 191, 0 } },
    { "&iscr;", { 119998, 0 } },
    { "&isin;", { 8712, 0 } },
    { "&isinE;", { 8953, 0 } },
    { "&isindot;", { 8949, 0 } },
    { "&isins;", { 8948, 0 } },
    { "&isinsv;", { 8947, 0 } },
    { "&isinv;", { 8712, 0 } },
    { "&it;", { 8290, 0 } },
    { "&itilde;", { 297, 0 } },
    { "&iukcy;", { 1110, 0 } },
    { "&iuml;", { 239, 0 } },
    { "&jcirc;", { 309, 0 } },
    { "&jcy;", { 1081, 0 } },
    { "&jfr;", { 120103, 0 } },
    { "&jmath;", { 567, 0 } },
    { "&jopf;", { 120155, 0 } },
    { "&jscr;", { 119999, 0 } },
    { "&jsercy;", { 1112, 0 } },
    { "&jukcy;", { 1108, 0 } },
    { "&kappa;", { 954, 0 } },
    { "&kappav;", { 1008, 0 } },
    { "&kcedil;", { 311, 0 } },
    { "&kcy;", { 1082, 0 } },
    { "&kfr;", { 120104, 0 } },
    { "&kgreen;", { 312, 0 } },
    { "&khcy;", { 1093, 0 } },
    { "&kjcy;", { 1116, 0 } },
    { "&kopf;", { 120156, 0 } },
    { "&kscr;", { 120000, 0 } },
    { "&lAarr;", { 8666, 0 } },
    { "&lArr;", { 8656, 0 } },
    { "&lAtail;", { 10523, 0 } },
    { "&lBarr;", { 10510, 0 } },
    { "&lE;", { 8806, 0 } },
    { "&lEg;", { 10891, 0 } },
    { "&lHar;", { 10594, 0 } },
    { "&lacute;", { 314, 0 } },
    { "&laemptyv;", { 10676, 0 } },
    { "&lagran;", { 8466, 0 } },
    { "&lambda;", { 955, 0 } },
    { "&lang;", { 10216, 0 } },
    { "&langd;", { 10641, 0 } },
    { "&langle;", { 10216, 0 } },
    { "&lap;", { 10885, 0 } },
    { "&laquo;", { 171, 0 } },
    { "&larr;", { 8592, 0 } },
    { "&larrb;", { 8676, 0 } },
    { "&larrbfs;", { 10527, 0 } },
    { "&larrfs;", { 10525, 0 } },
    { "&larrhk;", { 8617, 0 } },
    { "&larrlp;", { 8619, 0 } },
    { "&larrpl;", { 10553, 0 } },
    { "&larrsim;", { 10611, 0 } },
    { "&larrtl;", { 8610, 0 } },
    { "&lat;", { 10923, 0 } },
    { "&latail;", { 10521, 0 } },
    { "&late;", { 10925, 0 } },
    { "&lates;", { 10925, 65024 } },
    { "&lbarr;", { 10508, 0 } },
    { "&lbbrk;", { 10098, 0 } },
    { "&lbrace;", { 123, 0 } },
    { "&lbrack;", { 91, 0 } },
    { "&lbrke;", { 10635, 0 } },
    { "&lbrksld;", { 10639, 0 } },
    { "&lbrkslu;", { 10637, 0 } },
    { "&lcaron;", { 318, 0 } },
    { "&lcedil;", { 316, 0 } },
    { "&lceil;", { 8968, 0 } },
    { "&lcub;", { 123, 0 } },
    { "&lcy;", { 1083, 0 } },
    { "&ldca;", { 10550, 0 } },
    { "&ldquo;", { 8220, 0 } },
    { "&ldquor;", { 8222, 0 } },
    { "&ldrdhar;", { 10599, 0 } },
    { "&ldrushar;", { 10571, 0 } },
    { "&ldsh;", { 8626, 0 } },
    { "&le;", { 8804, 0 } },
    { "&leftarrow;", { 8592, 0 } },
    { "&leftarrowtail;", { 8610, 0 } },
    { "&leftharpoondown;", { 8637, 0 } },
    { "&leftharpoonup;", { 8636, 0 } },
    { "&leftleftarrows;", { 8647, 0 } },
    { "&leftrightarrow;", { 8596, 0 } },
    { "&leftrightarrows;", { 8646, 0 } },
    { "&leftrightharpoons;", { 8651, 0 } },
    { "&leftrightsquigarrow;", { 8621, 0 } },
    { "&leftthreetimes;", { 8907, 0 } },
    { "&leg;", { 8922, 0 } },
    { "&leq;", { 8804, 0 } },
    { "&leqq;", { 8806, 0 } },
    { "&leqslant;", { 10877, 0 } },
    { "&les;", { 10877, 0 } },
    { "&lescc;", { 10920, 0 } },
    { "&lesdot;", { 10879, 0 } },
    { "&lesdoto;", { 10881, 0 } },
    { "&lesdotor;", { 10883, 0 } },
    { "&lesg;", { 8922, 65024 } },
    { "&lesges;", { 10899, 0 } },
    { "&lessapprox;", { 10885, 0 } },
    { "&lessdot;", { 8918, 0 } },
    { "&lesseqgtr;", { 8922, 0 } },
    { "&lesseqqgtr;", { 10891, 0 } },
    { "&lessgtr;", { 8822, 0 } },
    { "&lesssim;", { 8818, 0 } },
    { "&lfisht;", { 10620, 0 } },
    { "&lfloor;", { 8970, 0 } },
    { "&lfr;", { 120105, 0 } },
    { "&lg;", { 8822, 0 } },
    { "&lgE;", { 10897, 0 } },
    { "&lhard;", { 8637, 0 } },
    { "&lharu;", { 8636, 0 } },
    { "&lharul;", { 10602, 0 } },
    { "&lhblk;", { 9604, 0 } },
    { "&ljcy;", { 1113, 0 } },
    { "&ll;", { 8810, 0 } },
    { "&llarr;", { 8647, 0 } },
    { "&llcorner;", { 8990, 0 } },
    { "&llhard;", { 10603, 0 } },
    { "&lltri;", { 9722, 0 } },
    { "&lmidot;", { 320, 0 } },
    { "&lmoust;", { 9136, 0 } },
    { "&lmoustache;", { 9136, 0 } },
    { "&lnE;", { 8808, 0 } },
    { "&lnap;", { 10889, 0 } },
    { "&lnapprox;", { 10889, 0 } },
    { "&lne;", { 10887, 0 } },
    { "&lneq;", { 10887, 0 } },
    { "&lneqq;", { 8808, 0 } },
    { "&lnsim;", { 8934, 0 } },
    { "&loang;", { 10220, 0 } },
    { "&loarr;", { 8701, 0 } },
    { "&lobrk;", { 10214, 0 } },
    { "&longleftarrow;", { 10229, 0 } },
    { "&longleftrightarrow;", { 10231, 0 } },
    { "&longmapsto;", { 10236, 0 } },
    { "&longrightarrow;", { 10230, 0 } },
    { "&looparrowleft;", { 8619, 0 } },
    { "&looparrowright;", { 8620, 0 } },
    { "&lopar;", { 10629, 0 } },
    { "&lopf;", { 120157, 0 } },
    { "&loplus;", { 10797, 0 } },
    { "&lotimes;", { 10804, 0 } },
    { "&lowast;", { 8727, 0 } },
    { "&lowbar;", { 95, 0 } },
    { "&loz;", { 9674, 0 } },
    { "&lozenge;", { 9674, 0 } },
    { "&lozf;", { 10731, 0 } },
    { "&lpar;", { 40, 0 } },
    { "&lparlt;", { 10643, 0 } },
    { "&lrarr;", { 8646, 0 } },
    { "&lrcorner;", { 8991, 0 } },
    { "&lrhar;", { 8651, 0 } },
    { "&lrhard;", { 10605, 0 } },
    { "&lrm;", { 8206, 0 } },
    { "&lrtri;", { 8895, 0 } },
    { "&lsaquo;", { 8249, 0 } },
    { "&lscr;", { 120001, 0 } },
    { "&lsh;", { 8624, 0 } },
    { "&lsim;", { 8818, 0 } },
    { "&lsime;", { 10893, 0 } },
    { "&lsimg;", { 10895, 0 } },
    { "&lsqb;", { 91, 0 } },
    { "&lsquo;", { 8216, 0 } },
    { "&lsquor;", { 8218, 0 } },
    { "&lstrok;", { 322, 0 } },
    { "&lt;", { 60, 0 } },
    { "&ltcc;", { 10918, 0 } },
    { "&ltcir;", { 10873, 0 } },
    { "&ltdot;", { 8918, 0 } },
    { "&lthree;", { 8907, 0 } },
    { "&ltimes;", { 8905, 0 } },
    { "&ltlarr;", { 10614, 0 } },
    { "&ltquest;", { 10875, 0 } },
    { "&ltrPar;", { 10646, 0 } },
    { "&ltri;", { 9667, 0 } },
    { "&ltrie;", { 8884, 0 } },
    { "&ltrif;", { 9666, 0 } },
    { "&lurdshar;", { 10570, 0 } },
    { "&luruhar;", { 10598, 0 } },
    { "&lvertneqq;", { 8808, 65024 } },
    { "&lvnE;", { 8808, 65024 } },
    { "&mDDot;", { 8762, 0 } },
    { "&macr;", { 175, 0 } },
    { "&male;", { 9794, 0 } },
    { "&malt;", { 10016, 0 } },
    { "&maltese;", { 10016, 0 } },
    { "&map;", { 8614, 0 } },
    { "&mapsto;", { 8614, 0 } },
    { "&mapstodown;", { 8615, 0 } },
    { "&mapstoleft;", { 8612, 0 } },
    { "&mapstoup;", { 8613, 0 } },
    { "&marker;", { 9646, 0 } },
    { "&mcomma;", { 10793, 0 } },
    { "&mcy;", { 1084, 0 } },
    { "&mdash;", { 8212, 0 } },
    { "&measuredangle;", { 8737, 0 } },
    { "&mfr;", { 120106, 0 } },
    { "&mho;", { 8487, 0 } },
    { "&micro;", { 181, 0 } },
    { "&mid;", { 8739, 0 } },
    { "&midast;", { 42, 0 } },
    { "&midcir;", { 10992, 0 } },
    { "&middot;", { 183, 0 } },
    { "&minus;", { 8722, 0 } },
    { "&minusb;", { 8863, 0 } },
    { "&minusd;", { 8760, 0 } },
    { "&minusdu;", { 10794, 0 } },
    { "&mlcp;", { 10971, 0 } },
    { "&mldr;", { 8230, 0 } },
    { "&mnplus;", { 8723, 0 } },
    { "&models;", { 8871, 0 } },
    { "&mopf;", { 120158, 0 } },
    { "&mp;", { 8723, 0 } },
    { "&mscr;", { 120002, 0 } },
    { "&mstpos;", { 8766, 0 } },
    { "&mu;", { 956, 0 } },
    { "&multimap;", { 8888, 0 } },
    { "&mumap;", { 8888, 0 } },
    { "&nGg;", { 8921, 824 } },
    { "&nGt;", { 8811, 8402 } },
    { "&nGtv;", { 8811, 824 } },
    { "&nLeftarrow;", { 8653, 0 } },
    { "&nLeftrightarrow;", { 8654, 0 } },
    { "&nLl;", { 8920, 824 } },
    { "&nLt;", { 8810, 8402 } },
    { "&nLtv;", { 8810, 824 } },
    { "&nRightarrow;", { 8655, 0 } },
    { "&nVDash;", { 8879, 0 } },
    { "&nVdash;", { 8878, 0 } },
    { "&nabla;", { 8711, 0 } },
    { "&nacute;", { 324, 0 } },
    { "&nang;", { 8736, 8402 } },
    { "&nap;", { 8777, 0 } },
    { "&napE;", { 10864, 824 } },
    { "&napid;", { 8779, 824 } },
    { "&napos;", { 329, 0 } },
    { "&napprox;", { 8777, 0 } },
    { "&natur;", { 9838, 0 } },
    { "&natural;", { 9838, 0 } },
    { "&naturals;", { 8469, 0 } },
    { "&nbsp;", { 160, 0 } },
    { "&nbump;", { 8782, 824 } },
    { "&nbumpe;", { 8783, 824 } },
    { "&ncap;", { 10819, 0 } },
    { "&ncaron;", { 328, 0 } },
    { "&ncedil;", { 326, 0 } },
    { "&ncong;", { 8775, 0 } },
    { "&ncongdot;", { 10861, 824 } },
    { "&ncup;", { 10818, 0 } },
    { "&ncy;", { 1085, 0 } },
    { "&ndash;", { 8211, 0 } },
    { "&ne;", { 8800, 0 } },
    { "&neArr;", { 8663, 0 } },
    { "&nearhk;", { 10532, 0 } },
    { "&nearr;", { 8599, 0 } },
    { "&nearrow;", { 8599, 0 } },
    { "&nedot;", { 8784, 824 } },
    { "&nequiv;", { 8802, 0 } },
    { "&nesear;", { 10536, 0 } },
    { "&nesim;", { 8770, 824 } },
    { "&nexist;", { 8708, 0 } },
    { "&nexists;", { 8708, 0 } },
    { "&nfr;", { 120107, 0 } },
    { "&ngE;", { 8807, 824 } },
    { "&nge;", { 8817, 0 } },
    { "&ngeq;", { 8817, 0 } },
    { "&ngeqq;", { 8807, 824 } },
    { "&ngeqslant;", { 10878, 824 } },
    { "&nges;", { 10878, 824 } },
    { "&ngsim;", { 8821, 0 } },
    { "&ngt;", { 8815, 0 } },
    { "&ngtr;", { 8815, 0 } },
    { "&nhArr;", { 8654, 0 } },
    { "&nharr;", { 8622, 0 } },
    { "&nhpar;", { 10994, 0 } },
    { "&ni;", { 8715, 0 } },
    { "&nis;", { 8956, 0 } },
    { "&nisd;", { 8954, 0 } },
    { "&niv;", { 8715, 0 } },
    { "&njcy;", { 1114, 0 } },
    { "&nlArr;", { 8653, 0 } },
    { "&nlE;", { 8806, 824 } },
    { "&nlarr;", { 8602, 0 } },
    { "&nldr;", { 8229, 0 } },
    { "&nle;", { 8816, 0 } },
    { "&nleftarrow;", { 8602, 0 } },
    { "&nleftrightarrow;", { 8622, 0 } },
    { "&nleq;", { 8816, 0 } },
    { "&nleqq;", { 8806, 824 } },
    { "&nleqslant;", { 10877, 824 } },
    { "&nles;", { 10877, 824 } },
    { "&nless;", { 8814, 0 } },
    { "&nlsim;", { 8820, 0 } },
    { "&nlt;", { 8814, 0 } },
    { "&nltri;", { 8938, 0 } },
    { "&nltrie;", { 8940, 0 } },
    { "&nmid;", { 8740, 0 } },
    { "&nopf;", { 120159, 0 } },
    { "&not;", { 172, 0 } },
    { "&notin;", { 8713, 0 } },
    { "&notinE;", { 8953, 824 } },
    { "&notindot;", { 8949, 824 } },
    { "&notinva;", { 8713, 0 } },
    { "&notinvb;", { 8951, 0 } },
    { "&notinvc;", { 8950, 0 } },
    { "&notni;", { 8716, 0 } },
    { "&notniva;", { 8716, 0 } },
    { "&notnivb;", { 8958, 0 } },
    { "&notnivc;", { 8957, 0 } },
    { "&npar;", { 8742, 0 } },
    { "&nparallel;", { 8742, 0 } },
    { "&nparsl;", { 11005, 8421 } },
    { "&npart;", { 8706, 824 } },
    { "&npolint;", { 10772, 0 } },
    { "&npr;", { 8832, 0 } },
    { "&nprcue;", { 8928, 0 } },
    { "&npre;", { 10927, 824 } },
    { "&nprec;", { 8832, 0 } },
    { "&npreceq;", { 10927, 824 } },
    { "&nrArr;", { 8655, 0 } },
    { "&nrarr;", { 8603, 0 } },
    { "&nrarrc;", { 10547, 824 } },
    { "&nrarrw;", { 8605, 824 } },
    { "&nrightarrow;", { 8603, 0 } },
    { "&nrtri;", { 8939, 0 } },
    { "&nrtrie;", { 8941, 0 } },
    { "&nsc;", { 8833, 0 } },
    { "&nsccue;", { 8929, 0 } },
    { "&nsce;", { 10928, 824 } },
    { "&nscr;", { 120003, 0 } },
    { "&nshortmid;", { 8740, 0 } },
    { "&nshortparallel;", { 8742, 0 } },
    { "&nsim;", { 8769, 0 } },
    { "&nsime;", { 8772, 0 } },
    { "&nsimeq;", { 8772, 0 } },
    { "&nsmid;", { 8740, 0 } },
    { "&nspar;", { 8742, 0 } },
    { "&nsqsube;", { 8930, 0 } },
    { "&nsqsupe;", { 8931, 0 } },
    { "&nsub;", { 8836, 0 } },
    { "&nsubE;", { 10949, 824 } },
    { "&nsube;", { 8840, 0 } },
    { "&nsubset;", { 8834, 8402 } },
    { "&nsubseteq;", { 8840, 0 } },
    { "&nsubseteqq;", { 10949, 824 } },
    { "&nsucc;", { 8833, 0 } },
    { "&nsucceq;", { 10928, 824 } },
    { "&nsup;", { 8837, 0 } },
    { "&nsupE;", { 10950, 824 } },
    { "&nsupe;", { 8841, 0 } },
    { "&nsupset;", { 8835, 8402 } },
    { "&nsupseteq;", { 8841, 0 } },
    { "&nsupseteqq;", { 10950, 824 } },
    { "&ntgl;", { 8825, 0 } },
    { "&ntilde;", { 241, 0 } },
    { "&ntlg;", { 8824, 0 } },
    { "&ntriangleleft;", { 8938, 0 } },
    { "&ntrianglelefteq;", { 8940, 0 } },
    { "&ntriangleright;", { 8939, 0 } },
    { "&ntrianglerighteq;", { 8941, 0 } },
    { "&nu;", { 957, 0 } },
    { "&num;", { 35, 0 } },
    { "&numero;", { 8470, 0 } },
    { "&numsp;", { 8199, 0 } },
    { "&nvDash;", { 8877, 0 } },
    { "&nvHarr;", { 10500, 0 } },
    { "&nvap;", { 8781, 8402 } },
    { "&nvdash;", { 8876, 0 } },
    { "&nvge;", { 8805, 8402 } },
    { "&nvgt;", { 62, 8402 } },
    { "&nvinfin;", { 10718, 0 } },
    { "&nvlArr;", { 10498, 0 } },
    { "&nvle;", { 8804, 8402 } },
    { "&nvlt;", { 60, 8402 } },
    { "&nvltrie;", { 8884, 8402 } },
    { "&nvrArr;", { 10499, 0 } },
    { "&nvrtrie;", { 8885, 8402 } },
    { "&nvsim;", { 8764, 8402 } },
    { "&nwArr;", { 8662, 0 } },
    { "&nwarhk;", { 10531, 0 } },
    { "&nwarr;", { 8598, 0 } },
    { "&nwarrow;", { 8598, 0 } },
    { "&nwnear;", { 10535, 0 } },
    { "&oS;", { 9416, 0 } },
    { "&oacute;", { 243, 0 } },
    { "&oast;", { 8859, 0 } },
    { "&ocir;", { 8858, 0 } },
    { "&ocirc;", { 244, 0 } },
    { "&ocy;", { 1086, 0 } },
    { "&odash;", { 8861, 0 } },
    { "&odblac;", { 337, 0 } },
    { "&odiv;", { 10808, 0 } },
    { "&odot;", { 8857, 0 } },
    { "&odsold;", { 10684, 0 } },
    { "&oelig;", { 339, 0 } },
    { "&ofcir;", { 10687, 0 } },
    { "&ofr;", { 120108, 0 } },
    { "&ogon;", { 731, 0 } },
    { "&ograve;", { 242, 0 } },
    { "&ogt;", { 10689, 0 } },
    { "&ohbar;", { 10677, 0 } },
    { "&ohm;", { 937, 0 } },
    { "&oint;", { 8750, 0 } },
    { "&olarr;", { 8634, 0 } },
    { "&olcir;", { 10686, 0 } },
    { "&olcross;", { 10683, 0 } },
    { "&oline;", { 8254, 0 } },
    { "&olt;", { 10688, 0 } },
    { "&omacr;", { 333, 0 } },
    { "&omega;", { 969, 0 } },
    { "&omicron;", { 959, 0 } },
    { "&omid;", { 10678, 0 } },
    { "&ominus;", { 8854, 0 } },
    { "&oopf;", { 120160, 0 } },
    { "&opar;", { 10679, 0 } },
    { "&operp;", { 10681, 0 } },
    { "&oplus;", { 8853, 0 } },
    { "&or;", { 8744, 0 } },
    { "&orarr;", { 8635, 0 } },
    { "&ord;", { 10845, 0 } },
    { "&order;", { 8500, 0 } },
    { "&orderof;", { 8500, 0 } },
    { "&ordf;", { 170, 0 } },
    { "&ordm;", { 186, 0 } },
    { "&origof;", { 8886, 0 } },
    { "&oror;", { 10838, 0 } },
    { "&orslope;", { 10839, 0 } },
    { "&orv;", { 10843, 0 } },
    { "&oscr;", { 8500, 0 } },
    { "&oslash;", { 248, 0 } },
    { "&osol;", { 8856, 0 } },
    { "&otilde;", { 245, 0 } },
    { "&otimes;", { 8855, 0 } },
    { "&otimesas;", { 10806, 0 } },
    { "&ouml;", { 246, 0 } },
    { "&ovbar;", { 9021, 0 } },
    { "&par;", { 8741, 0 } },
    { "&para;", { 182, 0 } },
    { "&parallel;", { 8741, 0 } },
    { "&parsim;", { 10995, 0 } },
    { "&parsl;", { 11005, 0 } },
    { "&part;", { 8706, 0 } },
    { "&pcy;", { 1087, 0 } },
    { "&percnt;", { 37, 0 } },
    { "&period;", { 46, 0 } },
    { "&permil;", { 8240, 0 } },
    { "&perp;", { 8869, 0 } },
    { "&pertenk;", { 8241, 0 } },
    { "&pfr;", { 120109, 0 } },
    { "&phi;", { 966, 0 } },
    { "&phiv;", { 981, 0 } },
    { "&phmmat;", { 8499, 0 } },
    { "&phone;", { 9742, 0 } },
    { "&pi;", { 960, 0 } },
    { "&pitchfork;", { 8916, 0 } },
    { "&piv;", { 982, 0 } },
    { "&planck;", { 8463, 0 } },
    { "&planckh;", { 8462, 0 } },
    { "&plankv;", { 8463, 0 } },
    { "&plus;", { 43, 0 } },
    { "&plusacir;", { 10787, 0 } },
    { "&plusb;", { 8862, 0 } },
    { "&pluscir;", { 10786, 0 } },
    { "&plusdo;", { 8724, 0 } },
    { "&plusdu;", { 10789, 0 } },
    { "&pluse;", { 10866, 0 } },
    { "&plusmn;", { 177, 0 } },
    { "&plussim;", { 10790, 0 } },
    { "&plustwo;", { 10791, 0 } },
    { "&pm;", { 177, 0 } },
    { "&pointint;", { 10773, 0 } },
    { "&popf;", { 120161, 0 } },
    { "&pound;", { 163, 0 } },
    { "&pr;", { 8826, 0 } },
    { "&prE;", { 10931, 0 } },
    { "&prap;", { 10935, 0 } },
    { "&prcue;", { 8828, 0 } },
    { "&pre;", { 10927, 0 } },
    { "&prec;", { 8826, 0 } },
    { "&precapprox;", { 10935, 0 } },
    { "&preccurlyeq;", { 8828, 0 } },
    { "&preceq;", { 10927, 0 } },
    { "&precnapprox;", { 10937, 0 } },
    { "&precneqq;", { 10933, 0 } },
    { "&precnsim;", { 8936, 0 } },
    { "&precsim;", { 8830, 0 } },
    { "&prime;", { 8242, 0 } },
    { "&primes;", { 8473, 0 } },
    { "&prnE;", { 10933, 0 } },
    { "&prnap;", { 10937, 0 } },
    { "&prnsim;", { 8936, 0 } },
    { "&prod;", { 8719, 0 } },
    { "&profalar;", { 9006, 0 } },
    { "&profline;", { 8978, 0 } },
    { "&profsurf;", { 8979, 0 } },
    { "&prop;", { 8733, 0 } },
    { "&propto;", { 8733, 0 } },
    { "&prsim;", { 8830, 0 } },
    { "&prurel;", { 8880, 0 } },
    { "&pscr;", { 120005, 0 } },
    { "&psi;", { 968, 0 } },
    { "&puncsp;", { 8200, 0 } },
    { "&qfr;", { 120110, 0 } },
    { "&qint;", { 10764, 0 } },
    { "&qopf;", { 120162, 0 } },
    { "&qprime;", { 8279, 0 } },
    { "&qscr;", { 120006, 0 } },
    { "&quaternions;", { 8461, 0 } },
    { "&quatint;", { 10774, 0 } },
    { "&quest;", { 63, 0 } },
    { "&questeq;", { 8799, 0 } },
    { "&quot;", { 34, 0 } },
    { "&rAarr;", { 8667, 0 } },
    { "&rArr;", { 8658, 0 } },
    { "&rAtail;", { 10524, 0 } },
    { "&rBarr;", { 10511, 0 } },
    { "&rHar;", { 10596, 0 } },
    { "&race;", { 8765, 817 } },
    { "&racute;", { 341, 0 } },
    { "&radic;", { 8730, 0 } },
    { "&raemptyv;", { 10675, 0 } },
    { "&rang;", { 10217, 0 } },
    { "&rangd;", { 10642, 0 } },
    { "&range;", { 10661, 0 } },
    { "&rangle;", { 10217, 0 } },
    { "&raquo;", { 187, 0 } },
    { "&rarr;", { 8594, 0 } },
    { "&rarrap;", { 10613, 0 } },
    { "&rarrb;", { 8677, 0 } },
    { "&rarrbfs;", { 10528, 0 } },
    { "&rarrc;", { 10547, 0 } },
    { "&rarrfs;", { 10526, 0 } },
    { "&rarrhk;", { 8618, 0 } },
    { "&rarrlp;", { 8620, 0 } },
    { "&rarrpl;", { 10565, 0 } },
    { "&rarrsim;", { 10612, 0 } },
    { "&rarrtl;", { 8611, 0 } },
    { "&rarrw;", { 8605, 0 } },
    { "&ratail;", { 10522, 0 } },
    { "&ratio;", { 8758, 0 } },
    { "&rationals;", { 8474, 0 } },
    { "&rbarr;", { 10509, 0 } },
    { "&rbbrk;", { 10099, 0 } },
    { "&rbrace;", { 125, 0 } },
    { "&rbrack;", { 93, 0 } },
    { "&rbrke;", { 10636, 0 } },
    { "&rbrksld;", { 10638, 0 } },
    { "&rbrkslu;", { 10640, 0 } },
    { "&rcaron;", { 345, 0 } },
    { "&rcedil;", { 343, 0 } },
    { "&rceil;", { 8969, 0 } },
    { "&rcub;", { 125, 0 } },
    { "&rcy;", { 1088, 0 } },
    { "&rdca;", { 10551, 0 } },
    { "&rdldhar;", { 10601, 0 } },
    { "&rdquo;", { 8221, 0 } },
    { "&rdquor;", { 8221, 0 } },
    { "&rdsh;", { 8627, 0 } },
    { "&real;", { 8476, 0 } },
    { "&realine;", { 8475, 0 } },
    { "&realpart;", { 8476, 0 } },
    { "&reals;", { 8477, 0 } },
    { "&rect;", { 9645, 0 } },
    { "&reg;", { 174, 0 } },
    { "&rfisht;", { 10621, 0 } },
    { "&rfloor;", { 8971, 0 } },
    { "&rfr;", { 120111, 0 } },
    { "&rhard;", { 8641, 0 } },
    { "&rharu;", { 8640, 0 } },
    { "&rharul;", { 10604, 0 } },
    { "&rho;", { 961, 0 } },
    { "&rhov;", { 1009, 0 } },
    { "&rightarrow;", { 8594, 0 } },
    { "&rightarrowtail;", { 8611, 0 } },
    { "&rightharpoondown;", { 8641, 0 } },
    { "&rightharpoonup;", { 8640, 0 } },
    { "&rightleftarrows;", { 8644, 0 } },
    { "&rightleftharpoons;", { 8652, 0 } },
    { "&rightrightarrows;", { 8649, 0 } },
    { "&rightsquigarrow;", { 8605, 0 } },
    { "&rightthreetimes;", { 8908, 0 } },
    { "&ring;", { 730, 0 } },
    { "&risingdotseq;", { 8787, 0 } },
    { "&rlarr;", { 8644, 0 } },
    { "&rlhar;", { 8652, 0 } },
    { "&rlm;", { 8207, 0 } },
    { "&rmoust;", { 9137, 0 } },
    { "&rmoustache;", { 9137, 0 } },
    { "&rnmid;", { 10990, 0 } },
    { "&roang;", { 10221, 0 } },
    { "&roarr;", { 8702, 0 } },
    { "&robrk;", { 10215, 0 } },
    { "&ropar;", { 10630, 0 } },
    { "&ropf;", { 120163, 0 } },
    { "&roplus;", { 10798, 0 } },
    { "&rotimes;", { 10805, 0 } },
    { "&rpar;", { 41, 0 } },
    { "&rpargt;", { 10644, 0 } },
    { "&rppolint;", { 10770, 0 } },
    { "&rrarr;", { 8649, 0 } },
    { "&rsaquo;", { 8250, 0 } },
    { "&rscr;", { 120007, 0 } },
    { "&rsh;", { 8625, 0 } },
    { "&rsqb;", { 93, 0 } },
    { "&rsquo;", { 8217, 0 } },
    { "&rsquor;", { 8217, 0 } },
    { "&rthree;", { 8908, 0 } },
    { "&rtimes;", { 8906, 0 } },
    { "&rtri;", { 9657, 0 } },
    { "&rtrie;", { 8885, 0 } },
    { "&rtrif;", { 9656, 0 } },
    { "&rtriltri;", { 10702, 0 } },
    { "&ruluhar;", { 10600, 0 } },
    { "&rx;", { 8478, 0 } },
    { "&sacute;", { 347, 0 } },
    { "&sbquo;", { 8218, 0 } },
    { "&sc;", { 8827, 0 } },
    { "&scE;", { 10932, 0 } },
    { "&scap;", { 10936, 0 } },
    { "&scaron;", { 353, 0 } },
    { "&sccue;", { 8829, 0 } },
    { "&sce;", { 10928, 0 } },
    { "&scedil;", { 351, 0 } },
    { "&scirc;", { 349, 0 } },
    { "&scnE;", { 10934, 0 } },
    { "&scnap;", { 10938, 0 } },
    { "&scnsim;", { 8937, 0 } },
    { "&scpolint;", { 10771, 0 } },
    { "&scsim;", { 8831, 0 } },
    { "&scy;", { 1089, 0 } },
    { "&sdot;", { 8901, 0 } },
    { "&sdotb;", { 8865, 0 } },
    { "&sdote;", { 10854, 0 } },
    { "&seArr;", { 8664, 0 } },
    { "&searhk;", { 10533, 0 } },
    { "&searr;", { 8600, 0 } },
    { "&searrow;", { 8600, 0 } },
    { "&sect;", { 167, 0 } },
    { "&semi;", { 59, 0 } },
    { "&seswar;", { 10537, 0 } },
    { "&setminus;", { 8726, 0 } },
    { "&setmn;", { 8726, 0 } },
    { "&sext;", { 10038, 0 } },
    { "&sfr;", { 120112, 0 } },
    { "&sfrown;", { 8994, 0 } },
    { "&sharp;", { 9839, 0 } },
    { "&shchcy;", { 1097, 0 } },
    { "&shcy;", { 1096, 0 } },
    { "&shortmid;", { 8739, 0 } },
    { "&shortparallel;", { 8741, 0 } },
    { "&shy;", { 173, 0 } },
    { "&sigma;", { 963, 0 } },
    { "&sigmaf;", { 962, 0 } },
    { "&sigmav;", { 962, 0 } },
    { "&sim;", { 8764, 0 } },
    { "&simdot;", { 10858, 0 } },
    { "&sime;", { 8771, 0 } },
    { "&simeq;", { 8771, 0 } },
    { "&simg;", { 10910, 0 } },
    { "&simgE;", { 10912, 0 } },
    { "&siml;", { 10909, 0 } },
    { "&simlE;", { 10911, 0 } },
    { "&simne;", { 8774, 0 } },
    { "&simplus;", { 10788, 0 } },
    { "&simrarr;", { 10610, 0 } },
    { "&slarr;", { 8592, 0 } },
    { "&smallsetminus;", { 8726, 0 } },
    { "&smashp;", { 10803, 0 } },
    { "&smeparsl;", { 10724, 0 } },
    { "&smid;", { 8739, 0 } },
    { "&smile;", { 8995, 0 } },
    { "&smt;", { 10922, 0 } },
    { "&smte;", { 10924, 0 } },
    { "&smtes;", { 10924, 65024 } },
    { "&softcy;", { 1100, 0 } },
    { "&sol;", { 47, 0 } },
    { "&solb;", { 10692, 0 } },
    { "&solbar;", { 9023, 0 } },
    { "&sopf;", { 120164, 0 } },
    { "&spades;", { 9824, 0 } },
    { "&spadesuit;", { 9824, 0 } },
    { "&spar;", { 8741, 0 } },
    { "&sqcap;", { 8851, 0 } },
    { "&sqcaps;", { 8851, 65024 } },
    { "&sqcup;", { 8852, 0 } },
    { "&sqcups;", { 8852, 65024 } },
    { "&sqsub;", { 8847, 0 } },
    { "&sqsube;", { 8849, 0 } },
    { "&sqsubset;", { 8847, 0 } },
    { "&sqsubseteq;", { 8849, 0 } },
    { "&sqsup;", { 8848, 0 } },
    { "&sqsupe;", { 8850, 0 } },
    { "&sqsupset;", { 8848, 0 } },
    { "&sqsupseteq;", { 8850, 0 } },
    { "&squ;", { 9633, 0 } },
    { "&square;", { 9633, 0 } },
    { "&squarf;", { 9642, 0 } },
    { "&squf;", { 9642, 0 } },
    { "&srarr;", { 8594, 0 } },
    { "&sscr;", { 120008, 0 } },
    { "&ssetmn;", { 8726, 0 } },
    { "&ssmile;", { 8995, 0 } },
    { "&sstarf;", { 8902, 0 } },
    { "&star;", { 9734, 0 } },
    { "&starf;", { 9733, 0 } },
    { "&straightepsilon;", { 1013, 0 } },
    { "&straightphi;", { 981, 0 } },
    { "&strns;", { 175, 0 } },
    { "&sub;", { 8834, 0 } },
    { "&subE;", { 10949, 0 } },
    { "&subdot;", { 10941, 0 } },
    { "&sube;", { 8838, 0 } },
    { "&subedot;", { 10947, 0 } },
    { "&submult;", { 10945, 0 } },
    { "&subnE;", { 10955, 0 } },
    { "&subne;", { 8842, 0 } },
    { "&subplus;", { 10943, 0 } },
    { "&subrarr;", { 10617, 0 } },
    { "&subset;", { 8834, 0 } },
    { "&subseteq;", { 8838, 0 } },
    { "&subseteqq;", { 10949, 0 } },
    { "&subsetneq;", { 8842, 0 } },
    { "&subsetneqq;", { 10955, 0 } },
    { "&subsim;", { 10951, 0 } },
    { "&subsub;", { 10965, 0 } },
    { "&subsup;", { 10963, 0 } },
    { "&succ;", { 8827, 0 } },
    { "&succapprox;", { 10936, 0 } },
    { "&succcurlyeq;", { 8829, 0 } },
    { "&succeq;", { 10928, 0 } },
    { "&succnapprox;", { 10938, 0 } },
    { "&succneqq;", { 10934, 0 } },
    { "&succnsim;", { 8937, 0 } },
    { "&succsim;", { 8831, 0 } },
    { "&sum;", { 8721, 0 } },
    { "&sung;", { 9834, 0 } },
    { "&sup1;", { 185, 0 } },
    { "&sup2;", { 178, 0 } },
    { "&sup3;", { 179, 0 } },
    { "&sup;", { 8835, 0 } },
    { "&supE;", { 10950, 0 } },
    { "&supdot;", { 10942, 0 } },
    { "&supdsub;", { 10968, 0 } },
    { "&supe;", { 8839, 0 } },
    { "&supedot;", { 10948, 0 } },
    { "&suphsol;", { 10185, 0 } },
    { "&suphsub;", { 10967, 0 } },
    { "&suplarr;", { 10619, 0 } },
    { "&supmult;", { 10946, 0 } },
    { "&supnE;", { 10956, 0 } },
    { "&supne;", { 8843, 0 } },
    { "&supplus;", { 10944, 0 } },
    { "&supset;", { 8835, 0 } },
    { "&supseteq;", { 8839, 0 } },
    { "&supseteqq;", { 10950, 0 } },
    { "&supsetneq;", { 8843, 0 } },
    { "&supsetneqq;", { 10956, 0 } },
    { "&supsim;", { 10952, 0 } },
    { "&supsub;", { 10964, 0 } },
    { "&supsup;", { 10966, 0 } },
    { "&swArr;", { 8665, 0 } },
    { "&swarhk;", { 10534, 0 } },
    { "&swarr;", { 8601, 0 } },
    { "&swarrow;", { 8601, 0 } },
    { "&swnwar;", { 10538, 0 } },
    { "&szlig;", { 223, 0 } },
    { "&target;", { 8982, 0 } },
    { "&tau;", { 964, 0 } },
    { "&tbrk;", { 9140, 0 } },
    { "&tcaron;", { 357, 0 } },
    { "&tcedil;", { 355, 0 } },
    { "&tcy;", { 1090, 0 } },
    { "&tdot;", { 8411, 0 } },
    { "&telrec;", { 8981, 0 } },
    { "&tfr;", { 120113, 0 } },
    { "&there4;", { 8756, 0 } },
    { "&therefore;", { 8756, 0 } },
    { "&theta;", { 952, 0 } },
    { "&thetasym;", { 977, 0 } },
    { "&thetav;", { 977, 0 } },
    { "&thickapprox;", { 8776, 0 } },
    { "&thicksim;", { 8764, 0 } },
    { "&thinsp;", { 8201, 0 } },
    { "&thkap;", { 8776, 0 } },
    { "&thksim;", { 8764, 0 } },
    { "&thorn;", { 254, 0 } },
    { "&tilde;", { 732, 0 } },
    { "&times;", { 215, 0 } },
    { "&timesb;", { 8864, 0 } },
    { "&timesbar;", { 10801, 0 } },
    { "&timesd;", { 10800, 0 } },
    { "&tint;", { 8749, 0 } },
    { "&toea;", { 10536, 0 } },
    { "&top;", { 8868, 0 } },
    { "&topbot;", { 9014, 0 } },
    { "&topcir;", { 10993, 0 } },
    { "&topf;", { 120165, 0 } },
    { "&topfork;", { 10970, 0 } },
    { "&tosa;", { 10537, 0 } },
    { "&tprime;", { 8244, 0 } },
    { "&trade;", { 8482, 0 } },
    { "&triangle;", { 9653, 0 } },
    { "&triangledown;", { 9663, 0 } },
    { "&triangleleft;", { 9667, 0 } },
    { "&trianglelefteq;", { 8884, 0 } },
    { "&triangleq;", { 8796, 0 } },
    { "&triangleright;", { 9657, 0 } },
    { "&trianglerighteq;", { 8885, 0 } },
    { "&tridot;", { 9708, 0 } },
    { "&trie;", { 8796, 0 } },
    { "&triminus;", { 10810, 0 } },
    { "&triplus;", { 10809, 0 } },
    { "&trisb;", { 10701, 0 } },
    { "&tritime;", { 10811, 0 } },
    { "&trpezium;", { 9186, 0 } },
    { "&tscr;", { 120009, 0 } },
    { "&tscy;", { 1094, 0 } },
    { "&tshcy;", { 1115, 0 } },
    { "&tstrok;", { 359, 0 } },
    { "&twixt;", { 8812, 0 } },
    { "&twoheadleftarrow;", { 8606, 0 } },
    { "&twoheadrightarrow;", { 8608, 0 } },
    { "&uArr;", { 8657, 0 } },
    { "&uHar;", { 10595, 0 } },
    { "&uacute;", { 250, 0 } },
    { "&uarr;", { 8593, 0 } },
    { "&ubrcy;", { 1118, 0 } },
    { "&ubreve;", { 365, 0 } },
    { "&ucirc;", { 251, 0 } },
    { "&ucy;", { 1091, 0 } },
    { "&udarr;", { 8645, 0 } },
    { "&udblac;", { 369, 0 } },
    { "&udhar;", { 10606, 0 } },
    { "&ufisht;", { 10622, 0 } },
    { "&ufr;", { 120114, 0 } },
    { "&ugrave;", { 249, 0 } },
    { "&uharl;", { 8639, 0 } },
    { "&uharr;", { 8638, 0 } },
    { "&uhblk;", { 9600, 0 } },
    { "&ulcorn;", { 8988, 0 } },
    { "&ulcorner;", { 8988, 0 } },
    { "&ulcrop;", { 8975, 0 } },
    { "&ultri;", { 9720, 0 } },
    { "&umacr;", { 363, 0 } },
    { "&uml;", { 168, 0 } },
    { "&uogon;", { 371, 0 } },
    { "&uopf;", { 120166, 0 } },
    { "&uparrow;", { 8593, 0 } },
    { "&updownarrow;", { 8597, 0 } },
    { "&upharpoonleft;", { 8639, 0 } },
    { "&upharpoonright;", { 8638, 0 } },
    { "&uplus;", { 8846, 0 } },
    { "&upsi;", { 965, 0 } },
    { "&upsih;", { 978, 0 } },
    { "&upsilon;", { 965, 0 } },
    { "&upuparrows;", { 8648, 0 } },
    { "&urcorn;", { 8989, 0 } },
    { "&urcorner;", { 8989, 0 } },
    { "&urcrop;", { 8974, 0 } },
    { "&uring;", { 367, 0 } },
    { "&urtri;", { 9721, 0 } },
    { "&uscr;", { 120010, 0 } },
    { "&utdot;", { 8944, 0 } },
    { "&utilde;", { 361, 0 } },
    { "&utri;", { 9653, 0 } },
    { "&utrif;", { 9652, 0 } },
    { "&uuarr;", { 8648, 0 } },
    { "&uuml;", { 252, 0 } },
    { "&uwangle;", { 10663, 0 } },
    { "&vArr;", { 8661, 0 } },
    { "&vBar;", { 10984, 0 } },
    { "&vBarv;", { 10985, 0 } },
    { "&vDash;", { 8872, 0 } },
    { "&vangrt;", { 10652, 0 } },
    { "&varepsilon;", { 1013, 0 } },
    { "&varkappa;", { 1008, 0 } },
    { "&varnothing;", { 8709, 0 } },
    { "&varphi;", { 981, 0 } },
    { "&varpi;", { 982, 0 } },
    { "&varpropto;", { 8733, 0 } },
    { "&varr;", { 8597, 0 } },
    { "&varrho;", { 1009, 0 } },
    { "&varsigma;", { 962, 0 } },
    { "&varsubsetneq;", { 8842, 65024 } },
    { "&varsubsetneqq;", { 10955, 65024 } },
    { "&varsupsetneq;", { 8843, 65024 } },
    { "&varsupsetneqq;", { 10956, 65024 } },
    { "&vartheta;", { 977, 0 } },
    { "&vartriangleleft;", { 8882, 0 } },
    { "&vartriangleright;", { 8883, 0 } },
    { "&vcy;", { 1074, 0 } },
    { "&vdash;", { 8866, 0 } },
    { "&vee;", { 8744, 0 } },
    { "&veebar;", { 8891, 0 } },
    { "&veeeq;", { 8794, 0 } },
    { "&vellip;", { 8942, 0 } },
    { "&verbar;", { 124, 0 } },
    { "&vert;", { 124, 0 } },
    { "&vfr;", { 120115, 0 } },
    { "&vltri;", { 8882, 0 } },
    { "&vnsub;", { 8834, 8402 } },
    { "&vnsup;", { 8835, 8402 } },
    { "&vopf;", { 120167, 0 } },
    { "&vprop;", { 8733, 0 } },
    { "&vrtri;", { 8883, 0 } },
    { "&vscr;", { 120011, 0 } },
    { "&vsubnE;", { 10955, 65024 } },
    { "&vsubne;", { 8842, 65024 } },
    { "&vsupnE;", { 10956, 65024 } },
    { "&vsupne;", { 8843, 65024 } },
    { "&vzigzag;", { 10650, 0 } },
    { "&wcirc;", { 373, 0 } },
    { "&wedbar;", { 10847, 0 } },
    { "&wedge;", { 8743, 0 } },
    { "&wedgeq;", { 8793, 0 } },
    { "&weierp;", { 8472, 0 } },
    { "&wfr;", { 120116, 0 } },
    { "&wopf;", { 120168, 0 } },
    { "&wp;", { 8472, 0 } },
    { "&wr;", { 8768, 0 } },
    { "&wreath;", { 8768, 0 } },
    { "&wscr;", { 120012, 0 } },
    { "&xcap;", { 8898, 0 } },
    { "&xcirc;", { 9711, 0 } },
    { "&xcup;", { 8899, 0 } },
    { "&xdtri;", { 9661, 0 } },
    { "&xfr;", { 120117, 0 } },
    { "&xhArr;", { 10234, 0 } },
    { "&xharr;", { 10231, 0 } },
    { "&xi;", { 958, 0 } },
    { "&xlArr;", { 10232, 0 } },
    { "&xlarr;", { 10229, 0 } },
    { "&xmap;", { 10236, 0 } },
    { "&xnis;", { 8955, 0 } },
    { "&xodot;", { 10752, 0 } },
    { "&xopf;", { 120169, 0 } },
    { "&xoplus;", { 10753, 0 } },
    { "&xotime;", { 10754, 0 } },
    { "&xrArr;", { 10233, 0 } },
    { "&xrarr;", { 10230, 0 } },
    { "&xscr;", { 120013, 0 } },
    { "&xsqcup;", { 10758, 0 } },
    { "&xuplus;", { 10756, 0 } },
    { "&xutri;", { 9651, 0 } },
    { "&xvee;", { 8897, 0 } },
    { "&xwedge;", { 8896, 0 } },
    { "&yacute;", { 253, 0 } },
    { "&yacy;", { 1103, 0 } },
    { "&ycirc;", { 375, 0 } },
    { "&ycy;", { 1099, 0 } },
    { "&yen;", { 165, 0 } },
    { "&yfr;", { 120118, 0 } },
    { "&yicy;", { 1111, 0 } },
    { "&yopf;", { 120170, 0 } },
    { "&yscr;", { 120014, 0 } },
    { "&yucy;", { 1102, 0 } },
    { "&yuml;", { 255, 0 } },
    { "&zacute;", { 378, 0 } },
    { "&zcaron;", { 382, 0 } },
    { "&zcy;", { 1079, 0 } },
    { "&zdot;", { 380, 0 } },
    { "&zeetrf;", { 8488, 0 } },
    { "&zeta;", { 950, 0 } },
    { "&zfr;", { 120119, 0 } },
    { "&zhcy;", { 1078, 0 } },
    { "&zigrarr;", { 8669, 0 } },
    { "&zopf;", { 120171, 0 } },
    { "&zscr;", { 120015, 0 } },
    { "&zwj;", { 8205, 0 } },
    { "&zwnj;", { 8204, 0 } }
};


typedef struct ENTITY_KEY_tag ENTITY_KEY;
struct ENTITY_KEY_tag {
    const char* name;
    size_t name_size;
};

static int
entity_cmp(const void* p_key, const void* p_entity)
{
    ENTITY_KEY* key = (ENTITY_KEY*) p_key;
    ENTITY* ent = (ENTITY*) p_entity;

    return strncmp(key->name, ent->name, key->name_size);
}

const ENTITY*
entity_lookup(const char* name, size_t name_size)
{
    ENTITY_KEY key = { name, name_size };

    return (const ENTITY*) bsearch(&key,
                   ENTITY_MAP,
                   sizeof(ENTITY_MAP) / sizeof(ENTITY_MAP[0]),
                   sizeof(ENTITY),
                   entity_cmp);
}
#line 13 "preview/renderer.cpp"

#pragma push_macro("_T")
#pragma push_macro("MAX")
#pragma push_macro("MIN")
#undef MAX
#undef MIN
#line 1 "preview/third_party/md4c/md4c.c"
/*
 * MD4C: Markdown parser for C
 * (http://github.com/mity/md4c)
 *
 * Copyright (c) 2016-2024 Martin Mitáš
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
 * OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
 * IN THE SOFTWARE.
 */

#line 27 "preview/third_party/md4c/md4c.c"

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


/*****************************
 ***  Miscellaneous Stuff  ***
 *****************************/

#if !defined(__cplusplus) && (!defined(__STDC_VERSION__) || __STDC_VERSION__ < 199409L)
    /* C89/90 or old compilers in general may not understand "inline". */
    #if defined __GNUC__
        #define inline __inline__
    #elif defined _MSC_VER
        #define inline __inline
    #else
        #define inline
    #endif
#endif

/* Make the UTF-8 support the default. */
#if !defined MD4C_USE_ASCII && !defined MD4C_USE_UTF8 && !defined MD4C_USE_UTF16
    #define MD4C_USE_UTF8
#endif

/* Magic for making wide literals with MD4C_USE_UTF16. */
#ifdef _T
    #undef _T
#endif
#if defined MD4C_USE_UTF16
    #define _T(x)           L##x
#else
    #define _T(x)           x
#endif

/* Misc. macros. */
#define SIZEOF_ARRAY(a)     (sizeof(a) / sizeof(a[0]))

#define STRINGIZE_(x)       #x
#define STRINGIZE(x)        STRINGIZE_(x)

#define MAX(a,b)            ((a) > (b) ? (a) : (b))
#define MIN(a,b)            ((a) < (b) ? (a) : (b))

#ifndef TRUE
    #define TRUE            1
    #define FALSE           0
#endif

#define MD_LOG(msg)                                                     \
    do {                                                                \
        if(ctx->parser.debug_log != NULL)                               \
            ctx->parser.debug_log((msg), ctx->userdata);                \
    } while(0)

#ifdef DEBUG
    #define MD_ASSERT(cond)                                             \
            do {                                                        \
                if(!(cond)) {                                           \
                    MD_LOG(__FILE__ ":" STRINGIZE(__LINE__) ": "        \
                           "Assertion '" STRINGIZE(cond) "' failed.");  \
                    exit(1);                                            \
                }                                                       \
            } while(0)

    #define MD_UNREACHABLE()        MD_ASSERT(1 == 0)
#else
    #ifdef __GNUC__
        #define MD_ASSERT(cond)     do { if(!(cond)) __builtin_unreachable(); } while(0)
        #define MD_UNREACHABLE()    do { __builtin_unreachable(); } while(0)
    #elif defined _MSC_VER  &&  _MSC_VER > 120
        #define MD_ASSERT(cond)     do { __assume(cond); } while(0)
        #define MD_UNREACHABLE()    do { __assume(0); } while(0)
    #else
        #define MD_ASSERT(cond)     do {} while(0)
        #define MD_UNREACHABLE()    do {} while(0)
    #endif
#endif

/* For falling through case labels in switch statements. */
#if defined __clang__ && __clang_major__ >= 12
    #define MD_FALLTHROUGH()        __attribute__((fallthrough))
#elif defined __GNUC__ && __GNUC__ >= 7
    #define MD_FALLTHROUGH()        __attribute__((fallthrough))
#else
    #define MD_FALLTHROUGH()        ((void)0)
#endif

/* Suppress "unused parameter" warnings. */
#define MD_UNUSED(x)                ((void)x)


/******************************
 ***  Some internal limits  ***
 ******************************/

/* We limit code span marks to lower than 32 backticks. This solves the
 * pathologic case of too many openers, each of different length: Their
 * resolving would be then O(n^2). */
#define CODESPAN_MARK_MAXLEN    32

/* We limit column count of tables to prevent quadratic explosion of output
 * from pathological input of a table thousands of columns and thousands
 * of rows where rows are requested with as little as single character
 * per-line, relying on us to "helpfully" fill all the missing "<td></td>". */
#define TABLE_MAXCOLCOUNT       128


/************************
 ***  Internal Types  ***
 ************************/

/* These are omnipresent so lets save some typing. */
#define CHAR    MD_CHAR
#define SZ      MD_SIZE
#define OFF     MD_OFFSET

typedef struct MD_MARK_tag MD_MARK;
typedef struct MD_BLOCK_tag MD_BLOCK;
typedef struct MD_CONTAINER_tag MD_CONTAINER;
typedef struct MD_REF_DEF_tag MD_REF_DEF;


/* During analyzes of inline marks, we need to manage stacks of unresolved
 * openers of the given type.
 * The stack connects the marks via MD_MARK::next;
 */
typedef struct MD_MARKSTACK_tag MD_MARKSTACK;
struct MD_MARKSTACK_tag {
    int top;        /* -1 if empty. */
};

/* Context propagated through all the parsing. */
typedef struct MD_CTX_tag MD_CTX;
struct MD_CTX_tag {
    /* Immutable stuff (parameters of md_parse()). */
    const CHAR* text;
    SZ size;
    MD_PARSER parser;
    void* userdata;

    /* When this is true, it allows some optimizations. */
    int doc_ends_with_newline;

    /* Helper temporary growing buffer. */
    CHAR* buffer;
    unsigned alloc_buffer;

    /* Reference definitions. */
    MD_REF_DEF* ref_defs;
    int n_ref_defs;
    int alloc_ref_defs;
    void** ref_def_hashtable;
    int ref_def_hashtable_size;
    SZ max_ref_def_output;

    /* Stack of inline/span markers.
     * This is only used for parsing a single block contents but by storing it
     * here we may reuse the stack for subsequent blocks; i.e. we have fewer
     * (re)allocations. */
    MD_MARK* marks;
    int n_marks;
    int alloc_marks;

#if defined MD4C_USE_UTF16
    char mark_char_map[128];
#else
    char mark_char_map[256];
#endif

    /* For resolving of inline spans. */
    MD_MARKSTACK opener_stacks[16];
#define ASTERISK_OPENERS_oo_mod3_0      (ctx->opener_stacks[0])     /* Opener-only */
#define ASTERISK_OPENERS_oo_mod3_1      (ctx->opener_stacks[1])
#define ASTERISK_OPENERS_oo_mod3_2      (ctx->opener_stacks[2])
#define ASTERISK_OPENERS_oc_mod3_0      (ctx->opener_stacks[3])     /* Both opener and closer candidate */
#define ASTERISK_OPENERS_oc_mod3_1      (ctx->opener_stacks[4])
#define ASTERISK_OPENERS_oc_mod3_2      (ctx->opener_stacks[5])
#define UNDERSCORE_OPENERS_oo_mod3_0    (ctx->opener_stacks[6])     /* Opener-only */
#define UNDERSCORE_OPENERS_oo_mod3_1    (ctx->opener_stacks[7])
#define UNDERSCORE_OPENERS_oo_mod3_2    (ctx->opener_stacks[8])
#define UNDERSCORE_OPENERS_oc_mod3_0    (ctx->opener_stacks[9])     /* Both opener and closer candidate */
#define UNDERSCORE_OPENERS_oc_mod3_1    (ctx->opener_stacks[10])
#define UNDERSCORE_OPENERS_oc_mod3_2    (ctx->opener_stacks[11])
#define TILDE_OPENERS_1                 (ctx->opener_stacks[12])
#define TILDE_OPENERS_2                 (ctx->opener_stacks[13])
#define BRACKET_OPENERS                 (ctx->opener_stacks[14])
#define DOLLAR_OPENERS                  (ctx->opener_stacks[15])

    /* Stack of dummies which need to call free() for pointers stored in them.
     * These are constructed during inline parsing and freed after all the block
     * is processed (i.e. all callbacks referring those strings are called). */
    MD_MARKSTACK ptr_stack;

    /* For resolving table rows. */
    int n_table_cell_boundaries;
    int table_cell_boundaries_head;
    int table_cell_boundaries_tail;

    /* For resolving links. */
    int unresolved_link_head;
    int unresolved_link_tail;

    /* For resolving raw HTML. */
    OFF html_comment_horizon;
    OFF html_proc_instr_horizon;
    OFF html_decl_horizon;
    OFF html_cdata_horizon;

    /* For block analysis.
     * Notes:
     *   -- It holds MD_BLOCK as well as MD_LINE structures. After each
     *      MD_BLOCK, its (multiple) MD_LINE(s) follow.
     *   -- For MD_BLOCK_HTML and MD_BLOCK_CODE, MD_VERBATIMLINE(s) are used
     *      instead of MD_LINE(s).
     */
    void* block_bytes;
    MD_BLOCK* current_block;
    int n_block_bytes;
    int alloc_block_bytes;

    /* For container block analysis. */
    MD_CONTAINER* containers;
    int n_containers;
    int alloc_containers;

    /* Minimal indentation to call the block "indented code block". */
    unsigned code_indent_offset;

    /* Contextual info for line analysis. */
    SZ code_fence_length;   /* For checking closing fence length. */
    int html_block_type;    /* For checking closing raw HTML condition. */
    int last_line_has_list_loosening_effect;
    int last_list_item_starts_with_two_blank_lines;
};

enum MD_LINETYPE_tag {
    MD_LINE_BLANK,
    MD_LINE_HR,
    MD_LINE_ATXHEADER,
    MD_LINE_SETEXTHEADER,
    MD_LINE_SETEXTUNDERLINE,
    MD_LINE_INDENTEDCODE,
    MD_LINE_FENCEDCODE,
    MD_LINE_HTML,
    MD_LINE_TEXT,
    MD_LINE_TABLE,
    MD_LINE_TABLEUNDERLINE
};
typedef enum MD_LINETYPE_tag MD_LINETYPE;

typedef struct MD_LINE_ANALYSIS_tag MD_LINE_ANALYSIS;
struct MD_LINE_ANALYSIS_tag {
    MD_LINETYPE type;
    unsigned data;
    int enforce_new_block;
    OFF beg;
    OFF end;
    unsigned indent;        /* Indentation level. */
};

typedef struct MD_LINE_tag MD_LINE;
struct MD_LINE_tag {
    OFF beg;
    OFF end;
};

typedef struct MD_VERBATIMLINE_tag MD_VERBATIMLINE;
struct MD_VERBATIMLINE_tag {
    OFF beg;
    OFF end;
    OFF indent;
};


/*****************
 ***  Helpers  ***
 *****************/

/* Character accessors. */
#define CH(off)                 (ctx->text[(off)])
#define STR(off)                (ctx->text + (off))

/* Character classification.
 * Note we assume ASCII compatibility of code points < 128 here. */
#define ISIN_(ch, ch_min, ch_max)       ((ch_min) <= (unsigned)(ch) && (unsigned)(ch) <= (ch_max))
#define ISANYOF_(ch, palette)           ((ch) != _T('\0')  &&  md_strchr((palette), (ch)) != NULL)
#define ISANYOF2_(ch, ch1, ch2)         ((ch) == (ch1) || (ch) == (ch2))
#define ISANYOF3_(ch, ch1, ch2, ch3)    ((ch) == (ch1) || (ch) == (ch2) || (ch) == (ch3))
#define ISASCII_(ch)                    ((unsigned)(ch) <= 127)
#define ISBLANK_(ch)                    (ISANYOF2_((ch), _T(' '), _T('\t')))
#define ISNEWLINE_(ch)                  (ISANYOF2_((ch), _T('\r'), _T('\n')))
#define ISWHITESPACE_(ch)               (ISBLANK_(ch) || ISANYOF2_((ch), _T('\v'), _T('\f')))
#define ISCNTRL_(ch)                    ((unsigned)(ch) <= 31 || (unsigned)(ch) == 127)
#define ISPUNCT_(ch)                    (ISIN_(ch, 33, 47) || ISIN_(ch, 58, 64) || ISIN_(ch, 91, 96) || ISIN_(ch, 123, 126))
#define ISUPPER_(ch)                    (ISIN_(ch, _T('A'), _T('Z')))
#define ISLOWER_(ch)                    (ISIN_(ch, _T('a'), _T('z')))
#define ISALPHA_(ch)                    (ISUPPER_(ch) || ISLOWER_(ch))
#define ISDIGIT_(ch)                    (ISIN_(ch, _T('0'), _T('9')))
#define ISXDIGIT_(ch)                   (ISDIGIT_(ch) || ISIN_(ch, _T('A'), _T('F')) || ISIN_(ch, _T('a'), _T('f')))
#define ISALNUM_(ch)                    (ISALPHA_(ch) || ISDIGIT_(ch))

#define ISANYOF(off, palette)           ISANYOF_(CH(off), (palette))
#define ISANYOF2(off, ch1, ch2)         ISANYOF2_(CH(off), (ch1), (ch2))
#define ISANYOF3(off, ch1, ch2, ch3)    ISANYOF3_(CH(off), (ch1), (ch2), (ch3))
#define ISASCII(off)                    ISASCII_(CH(off))
#define ISBLANK(off)                    ISBLANK_(CH(off))
#define ISNEWLINE(off)                  ISNEWLINE_(CH(off))
#define ISWHITESPACE(off)               ISWHITESPACE_(CH(off))
#define ISCNTRL(off)                    ISCNTRL_(CH(off))
#define ISPUNCT(off)                    ISPUNCT_(CH(off))
#define ISUPPER(off)                    ISUPPER_(CH(off))
#define ISLOWER(off)                    ISLOWER_(CH(off))
#define ISALPHA(off)                    ISALPHA_(CH(off))
#define ISDIGIT(off)                    ISDIGIT_(CH(off))
#define ISXDIGIT(off)                   ISXDIGIT_(CH(off))
#define ISALNUM(off)                    ISALNUM_(CH(off))


#if defined MD4C_USE_UTF16
    #define md_strchr wcschr
#else
    #define md_strchr strchr
#endif


/* Case insensitive check of string equality. */
static inline int
md_ascii_case_eq(const CHAR* s1, const CHAR* s2, SZ n)
{
    OFF i;
    for(i = 0; i < n; i++) {
        CHAR ch1 = s1[i];
        CHAR ch2 = s2[i];

        if(ISLOWER_(ch1))
            ch1 += ('A'-'a');
        if(ISLOWER_(ch2))
            ch2 += ('A'-'a');
        if(ch1 != ch2)
            return FALSE;
    }
    return TRUE;
}

static inline int
md_ascii_eq(const CHAR* s1, const CHAR* s2, SZ n)
{
    return memcmp(s1, s2, n * sizeof(CHAR)) == 0;
}

static int
md_text_with_null_replacement(MD_CTX* ctx, MD_TEXTTYPE type, const CHAR* str, SZ size)
{
    OFF off = 0;
    int ret = 0;

    while(1) {
        while(off < size  &&  str[off] != _T('\0'))
            off++;

        if(off > 0) {
            ret = ctx->parser.text(type, str, off, ctx->userdata);
            if(ret != 0)
                return ret;

            str += off;
            size -= off;
            off = 0;
        }

        if(off >= size)
            return 0;

        ret = ctx->parser.text(MD_TEXT_NULLCHAR, _T(""), 1, ctx->userdata);
        if(ret != 0)
            return ret;
        off++;
    }
}


#define MD_CHECK(func)                                                      \
    do {                                                                    \
        ret = (func);                                                       \
        if(ret != 0)                                                        \
            goto abort;                                                     \
    } while(0)


#define MD_TEMP_BUFFER(sz)                                                  \
    do {                                                                    \
        if(sz > ctx->alloc_buffer) {                                        \
            CHAR* new_buffer;                                               \
            SZ new_size = ((sz) + (sz) / 2 + 128) & ~127;                   \
                                                                            \
            new_buffer = (CHAR*) realloc(ctx->buffer, new_size);             \
            if(new_buffer == NULL) {                                        \
                MD_LOG("realloc() failed.");                                \
                ret = -1;                                                   \
                goto abort;                                                 \
            }                                                               \
                                                                            \
            ctx->buffer = new_buffer;                                       \
            ctx->alloc_buffer = new_size;                                   \
        }                                                                   \
    } while(0)


#define MD_ENTER_BLOCK(type, arg)                                           \
    do {                                                                    \
        ret = ctx->parser.enter_block((type), (arg), ctx->userdata);        \
        if(ret != 0) {                                                      \
            MD_LOG("Aborted from enter_block() callback.");                 \
            goto abort;                                                     \
        }                                                                   \
    } while(0)

#define MD_LEAVE_BLOCK(type, arg)                                           \
    do {                                                                    \
        ret = ctx->parser.leave_block((type), (arg), ctx->userdata);        \
        if(ret != 0) {                                                      \
            MD_LOG("Aborted from leave_block() callback.");                 \
            goto abort;                                                     \
        }                                                                   \
    } while(0)

#define MD_ENTER_SPAN(type, arg)                                            \
    do {                                                                    \
        ret = ctx->parser.enter_span((type), (arg), ctx->userdata);         \
        if(ret != 0) {                                                      \
            MD_LOG("Aborted from enter_span() callback.");                  \
            goto abort;                                                     \
        }                                                                   \
    } while(0)

#define MD_LEAVE_SPAN(type, arg)                                            \
    do {                                                                    \
        ret = ctx->parser.leave_span((type), (arg), ctx->userdata);         \
        if(ret != 0) {                                                      \
            MD_LOG("Aborted from leave_span() callback.");                  \
            goto abort;                                                     \
        }                                                                   \
    } while(0)

#define MD_TEXT(type, str, size)                                            \
    do {                                                                    \
        if(size > 0) {                                                      \
            ret = ctx->parser.text((type), (str), (size), ctx->userdata);   \
            if(ret != 0) {                                                  \
                MD_LOG("Aborted from text() callback.");                    \
                goto abort;                                                 \
            }                                                               \
        }                                                                   \
    } while(0)

#define MD_TEXT_INSECURE(type, str, size)                                   \
    do {                                                                    \
        if(size > 0) {                                                      \
            ret = md_text_with_null_replacement(ctx, type, str, size);      \
            if(ret != 0) {                                                  \
                MD_LOG("Aborted from text() callback.");                    \
                goto abort;                                                 \
            }                                                               \
        }                                                                   \
    } while(0)


/* If the offset falls into a gap between line, we return the following
 * line. */
static const MD_LINE*
md_lookup_line(OFF off, const MD_LINE* lines, MD_SIZE n_lines, MD_SIZE* p_line_index)
{
    MD_SIZE lo, hi;
    MD_SIZE pivot;
    const MD_LINE* line;

    lo = 0;
    hi = n_lines - 1;
    while(lo <= hi) {
        pivot = (lo + hi) / 2;
        line = &lines[pivot];

        if(off < line->beg) {
            if(hi == 0  ||  lines[hi-1].end < off) {
                if(p_line_index != NULL)
                    *p_line_index = pivot;
                return line;
            }
            hi = pivot - 1;
        } else if(off > line->end) {
            lo = pivot + 1;
        } else {
            if(p_line_index != NULL)
                *p_line_index = pivot;
            return line;
        }
    }

    return NULL;
}


/*************************
 ***  Unicode Support  ***
 *************************/

typedef struct MD_UNICODE_FOLD_INFO_tag MD_UNICODE_FOLD_INFO;
struct MD_UNICODE_FOLD_INFO_tag {
    unsigned codepoints[3];
    unsigned n_codepoints;
};


#if defined MD4C_USE_UTF16 || defined MD4C_USE_UTF8
    /* Binary search over sorted "map" of codepoints. Consecutive sequences
     * of codepoints may be encoded in the map by just using the
     * (MIN_CODEPOINT | 0x40000000) and (MAX_CODEPOINT | 0x80000000).
     *
     * Returns index of the found record in the map (in the case of ranges,
     * the minimal value is used); or -1 on failure. */
    static int
    md_unicode_bsearch__(unsigned codepoint, const unsigned* map, size_t map_size)
    {
        int beg, end;
        int pivot_beg, pivot_end;

        beg = 0;
        end = (int) map_size-1;
        while(beg <= end) {
            /* Pivot may be a range, not just a single value. */
            pivot_beg = pivot_end = (beg + end) / 2;
            if(map[pivot_end] & 0x40000000)
                pivot_end++;
            if(map[pivot_beg] & 0x80000000)
                pivot_beg--;

            if(codepoint < (map[pivot_beg] & 0x00ffffff))
                end = pivot_beg - 1;
            else if(codepoint > (map[pivot_end] & 0x00ffffff))
                beg = pivot_end + 1;
            else
                return pivot_beg;
        }

        return -1;
    }

    static int
    md_is_unicode_whitespace__(unsigned codepoint)
    {
#define R(cp_min, cp_max)   ((cp_min) | 0x40000000), ((cp_max) | 0x80000000)
#define S(cp)               (cp)
        /* Unicode "Zs" category.
         * (generated by scripts/build_whitespace_map.py) */
        static const unsigned WHITESPACE_MAP[] = {
            S(0x0020), S(0x00a0), S(0x1680), R(0x2000,0x200a), S(0x202f), S(0x205f), S(0x3000)
        };
#undef R
#undef S

        /* The ASCII ones are the most frequently used ones, also CommonMark
         * specification requests few more in this range. */
        if(codepoint <= 0x7f)
            return ISWHITESPACE_(codepoint);

        return (md_unicode_bsearch__(codepoint, WHITESPACE_MAP, SIZEOF_ARRAY(WHITESPACE_MAP)) >= 0);
    }

    static int
    md_is_unicode_punct__(unsigned codepoint)
    {
#define R(cp_min, cp_max)   ((cp_min) | 0x40000000), ((cp_max) | 0x80000000)
#define S(cp)               (cp)
        /* Unicode general "P" and "S" categories.
         * (generated by scripts/build_punct_map.py) */
        static const unsigned PUNCT_MAP[] = {
            R(0x0021,0x002f), R(0x003a,0x0040), R(0x005b,0x0060), R(0x007b,0x007e), R(0x00a1,0x00a9),
            R(0x00ab,0x00ac), R(0x00ae,0x00b1), S(0x00b4), R(0x00b6,0x00b8), S(0x00bb), S(0x00bf), S(0x00d7),
            S(0x00f7), R(0x02c2,0x02c5), R(0x02d2,0x02df), R(0x02e5,0x02eb), S(0x02ed), R(0x02ef,0x02ff), S(0x0375),
            S(0x037e), R(0x0384,0x0385), S(0x0387), S(0x03f6), S(0x0482), R(0x055a,0x055f), R(0x0589,0x058a),
            R(0x058d,0x058f), S(0x05be), S(0x05c0), S(0x05c3), S(0x05c6), R(0x05f3,0x05f4), R(0x0606,0x060f),
            S(0x061b), R(0x061d,0x061f), R(0x066a,0x066d), S(0x06d4), S(0x06de), S(0x06e9), R(0x06fd,0x06fe),
            R(0x0700,0x070d), R(0x07f6,0x07f9), R(0x07fe,0x07ff), R(0x0830,0x083e), S(0x085e), S(0x0888),
            R(0x0964,0x0965), S(0x0970), R(0x09f2,0x09f3), R(0x09fa,0x09fb), S(0x09fd), S(0x0a76), R(0x0af0,0x0af1),
            S(0x0b70), R(0x0bf3,0x0bfa), S(0x0c77), S(0x0c7f), S(0x0c84), S(0x0d4f), S(0x0d79), S(0x0df4), S(0x0e3f),
            S(0x0e4f), R(0x0e5a,0x0e5b), R(0x0f01,0x0f17), R(0x0f1a,0x0f1f), S(0x0f34), S(0x0f36), S(0x0f38),
            R(0x0f3a,0x0f3d), S(0x0f85), R(0x0fbe,0x0fc5), R(0x0fc7,0x0fcc), R(0x0fce,0x0fda), R(0x104a,0x104f),
            R(0x109e,0x109f), S(0x10fb), R(0x1360,0x1368), R(0x1390,0x1399), S(0x1400), R(0x166d,0x166e),
            R(0x169b,0x169c), R(0x16eb,0x16ed), R(0x1735,0x1736), R(0x17d4,0x17d6), R(0x17d8,0x17db),
            R(0x1800,0x180a), S(0x1940), R(0x1944,0x1945), R(0x19de,0x19ff), R(0x1a1e,0x1a1f), R(0x1aa0,0x1aa6),
            R(0x1aa8,0x1aad), R(0x1b4e,0x1b4f), R(0x1b5a,0x1b6a), R(0x1b74,0x1b7f), R(0x1bfc,0x1bff),
            R(0x1c3b,0x1c3f), R(0x1c7e,0x1c7f), R(0x1cc0,0x1cc7), S(0x1cd3), S(0x1fbd), R(0x1fbf,0x1fc1),
            R(0x1fcd,0x1fcf), R(0x1fdd,0x1fdf), R(0x1fed,0x1fef), R(0x1ffd,0x1ffe), R(0x2010,0x2027),
            R(0x2030,0x205e), R(0x207a,0x207e), R(0x208a,0x208e), R(0x20a0,0x20c4), R(0x2100,0x2101),
            R(0x2103,0x2106), R(0x2108,0x2109), S(0x2114), R(0x2116,0x2118), R(0x211e,0x2123), S(0x2125), S(0x2127),
            S(0x2129), S(0x212e), R(0x213a,0x213b), R(0x2140,0x2144), R(0x214a,0x214d), S(0x214f), R(0x218a,0x218b),
            R(0x2190,0x2429), R(0x2440,0x244a), R(0x249c,0x24e9), R(0x2500,0x2775), R(0x2794,0x2b73),
            R(0x2b76,0x2bff), R(0x2ce5,0x2cea), R(0x2cf9,0x2cfc), R(0x2cfe,0x2cff), S(0x2d70), R(0x2e00,0x2e2e),
            R(0x2e30,0x2e5d), R(0x2e60,0x2e63), R(0x2e80,0x2e99), R(0x2e9b,0x2ef3), R(0x2f00,0x2fd5),
            R(0x2ff0,0x2fff), R(0x3001,0x3004), R(0x3008,0x3020), S(0x3030), R(0x3036,0x3037), R(0x303d,0x303f),
            R(0x309b,0x309c), S(0x30a0), S(0x30fb), R(0x3190,0x3191), R(0x3196,0x319f), R(0x31c0,0x31e5), S(0x31ef),
            R(0x3200,0x321e), R(0x322a,0x3247), S(0x3250), R(0x3260,0x327f), R(0x328a,0x32b0), R(0x32c0,0x33ff),
            R(0x4dc0,0x4dff), R(0xa490,0xa4c6), R(0xa4fe,0xa4ff), R(0xa60d,0xa60f), S(0xa673), S(0xa67e),
            R(0xa6f2,0xa6f7), R(0xa700,0xa716), R(0xa720,0xa721), R(0xa789,0xa78a), R(0xa828,0xa82b),
            R(0xa836,0xa839), R(0xa874,0xa877), R(0xa8ce,0xa8cf), R(0xa8f8,0xa8fa), S(0xa8fc), R(0xa92e,0xa92f),
            S(0xa95f), R(0xa9c1,0xa9cd), R(0xa9de,0xa9df), R(0xaa5c,0xaa5f), R(0xaa77,0xaa79), R(0xaade,0xaadf),
            R(0xaaf0,0xaaf1), S(0xab5b), R(0xab6a,0xab6b), S(0xabeb), S(0xfb29), R(0xfbb2,0xfbd2), R(0xfd3e,0xfd4f),
            R(0xfd90,0xfd91), R(0xfdc8,0xfdcf), R(0xfdfc,0xfdff), R(0xfe10,0xfe19), R(0xfe30,0xfe52),
            R(0xfe54,0xfe66), R(0xfe68,0xfe6b), R(0xff01,0xff0f), R(0xff1a,0xff20), R(0xff3b,0xff40),
            R(0xff5b,0xff65), R(0xffe0,0xffe6), R(0xffe8,0xffee), R(0xfffc,0xfffd), R(0x10100,0x10102),
            R(0x10137,0x1013f), R(0x10179,0x10189), R(0x1018c,0x1018e), R(0x10190,0x1019c), S(0x101a0),
            R(0x101d0,0x101fc), S(0x1039f), S(0x103d0), S(0x1056f), S(0x10857), R(0x10877,0x10878), S(0x1091f),
            S(0x1093f), R(0x10a50,0x10a58), S(0x10a7f), S(0x10ac8), R(0x10af0,0x10af6), R(0x10b39,0x10b3f),
            R(0x10b99,0x10b9c), S(0x10d6e), R(0x10d8e,0x10d8f), S(0x10ead), R(0x10ec9,0x10eca), R(0x10ed0,0x10ed8),
            R(0x10f55,0x10f59), R(0x10f86,0x10f89), R(0x11047,0x1104d), R(0x110bb,0x110bc), R(0x110be,0x110c1),
            R(0x11140,0x11143), R(0x11174,0x11175), R(0x111c5,0x111c8), S(0x111cd), S(0x111db), R(0x111dd,0x111df),
            R(0x11238,0x1123d), S(0x112a9), R(0x113d4,0x113d5), R(0x113d7,0x113d8), R(0x1144b,0x1144f),
            R(0x1145a,0x1145b), S(0x1145d), S(0x114c6), R(0x115c1,0x115d7), R(0x11641,0x11643), R(0x11660,0x1166c),
            S(0x116b9), R(0x1173c,0x1173f), S(0x1183b), R(0x11944,0x11946), S(0x119e2), R(0x11a3f,0x11a46),
            R(0x11a9a,0x11a9c), R(0x11a9e,0x11aa2), R(0x11b00,0x11b09), S(0x11be1), R(0x11c41,0x11c45),
            R(0x11c70,0x11c71), R(0x11ef7,0x11ef8), R(0x11f43,0x11f4f), R(0x11fd5,0x11ff1), S(0x11fff),
            R(0x12470,0x12474), R(0x12ff1,0x12ff2), R(0x16a6e,0x16a6f), S(0x16af5), R(0x16b37,0x16b3f),
            R(0x16b44,0x16b45), R(0x16d6d,0x16d6f), R(0x16e97,0x16e9a), S(0x16fe2), S(0x1bc9c), S(0x1bc9f),
            R(0x1cc00,0x1ccef), R(0x1ccfa,0x1ccfc), R(0x1cd00,0x1ceb3), R(0x1ceba,0x1ced0), R(0x1ced2,0x1ced4),
            R(0x1cedd,0x1cefd), R(0x1cf50,0x1cfc3), R(0x1d000,0x1d0f5), R(0x1d100,0x1d126), R(0x1d129,0x1d164),
            R(0x1d16a,0x1d16c), R(0x1d183,0x1d184), R(0x1d18c,0x1d1a9), R(0x1d1ae,0x1d241), S(0x1d245),
            R(0x1d253,0x1d25a), R(0x1d25d,0x1d25e), R(0x1d260,0x1d27f), R(0x1d300,0x1d356), S(0x1d6c1), S(0x1d6db),
            S(0x1d6fb), S(0x1d715), S(0x1d735), S(0x1d74f), S(0x1d76f), S(0x1d789), S(0x1d7a9), S(0x1d7c3),
            R(0x1d800,0x1d9ff), R(0x1da37,0x1da3a), R(0x1da6d,0x1da74), R(0x1da76,0x1da83), R(0x1da85,0x1da8b),
            R(0x1db00,0x1db1c), S(0x1e14f), S(0x1e2ff), S(0x1e5ff), R(0x1e95e,0x1e95f), S(0x1ecac), S(0x1ecb0),
            S(0x1ed2e), R(0x1eef0,0x1eef1), R(0x1f000,0x1f02b), R(0x1f030,0x1f093), R(0x1f0a0,0x1f0ae),
            R(0x1f0b1,0x1f0bf), R(0x1f0c1,0x1f0cf), R(0x1f0d1,0x1f0f5), R(0x1f10d,0x1f1ae), R(0x1f1e6,0x1f202),
            R(0x1f210,0x1f23b), R(0x1f240,0x1f248), R(0x1f250,0x1f251), R(0x1f260,0x1f265), R(0x1f300,0x1f6d9),
            R(0x1f6dc,0x1f6ec), R(0x1f6f0,0x1f6fc), R(0x1f700,0x1f7db), R(0x1f7e0,0x1f7eb), R(0x1f7f0,0x1f80b),
            R(0x1f810,0x1f847), R(0x1f850,0x1f859), R(0x1f860,0x1f887), R(0x1f890,0x1f8ad), R(0x1f8b0,0x1f8bb),
            R(0x1f8c0,0x1f8c1), R(0x1f8d0,0x1f8d8), R(0x1f900,0x1fa57), R(0x1fa60,0x1fa6d), R(0x1fa70,0x1fa7c),
            R(0x1fa80,0x1fac6), S(0x1fac8), R(0x1facc,0x1fadd), R(0x1fadf,0x1faeb), R(0x1faef,0x1fafa),
            R(0x1fb00,0x1fb92), R(0x1fb94,0x1fbef), S(0x1fbfa)
        };
#undef R
#undef S

        /* The ASCII ones are the most frequently used ones, also CommonMark
         * specification requests few more in this range. */
        if(codepoint <= 0x7f)
            return ISPUNCT_(codepoint);

        return (md_unicode_bsearch__(codepoint, PUNCT_MAP, SIZEOF_ARRAY(PUNCT_MAP)) >= 0);
    }

    static void
    md_get_unicode_fold_info(unsigned codepoint, MD_UNICODE_FOLD_INFO* info)
    {
#define R(cp_min, cp_max)   ((cp_min) | 0x40000000), ((cp_max) | 0x80000000)
#define S(cp)               (cp)
        /* Unicode "Pc", "Pd", "Pe", "Pf", "Pi", "Po", "Ps" categories.
         * (generated by scripts/build_folding_map.py) */
        static const unsigned FOLD_MAP_1[] = {
            R(0x0041,0x005a), S(0x00b5), R(0x00c0,0x00d6), R(0x00d8,0x00de), R(0x0100,0x012e), R(0x0132,0x0136),
            R(0x0139,0x0147), R(0x014a,0x0176), S(0x0178), R(0x0179,0x017d), S(0x017f), S(0x0181), S(0x0182),
            S(0x0184), S(0x0186), S(0x0187), S(0x0189), S(0x018a), S(0x018b), S(0x018e), S(0x018f), S(0x0190),
            S(0x0191), S(0x0193), S(0x0194), S(0x0196), S(0x0197), S(0x0198), S(0x019c), S(0x019d), S(0x019f),
            R(0x01a0,0x01a4), S(0x01a6), S(0x01a7), S(0x01a9), S(0x01ac), S(0x01ae), S(0x01af), S(0x01b1), S(0x01b2),
            S(0x01b3), S(0x01b5), S(0x01b7), S(0x01b8), S(0x01bc), S(0x01c4), S(0x01c5), S(0x01c7), S(0x01c8),
            S(0x01ca), R(0x01cb,0x01db), R(0x01de,0x01ee), S(0x01f1), S(0x01f2), S(0x01f4), S(0x01f6), S(0x01f7),
            R(0x01f8,0x021e), S(0x0220), R(0x0222,0x0232), S(0x023a), S(0x023b), S(0x023d), S(0x023e), S(0x0241),
            S(0x0243), S(0x0244), S(0x0245), R(0x0246,0x024e), S(0x0345), S(0x0370), S(0x0372), S(0x0376), S(0x037f),
            S(0x0386), R(0x0388,0x038a), S(0x038c), S(0x038e), S(0x038f), R(0x0391,0x03a1), R(0x03a3,0x03ab),
            S(0x03c2), S(0x03cf), S(0x03d0), S(0x03d1), S(0x03d5), S(0x03d6), R(0x03d8,0x03ee), S(0x03f0), S(0x03f1),
            S(0x03f4), S(0x03f5), S(0x03f7), S(0x03f9), S(0x03fa), R(0x03fd,0x03ff), R(0x0400,0x040f),
            R(0x0410,0x042f), R(0x0460,0x0480), R(0x048a,0x04be), S(0x04c0), R(0x04c1,0x04cd), R(0x04d0,0x052e),
            R(0x0531,0x0556), R(0x10a0,0x10c5), S(0x10c7), S(0x10cd), R(0x13f8,0x13fd), S(0x1c80), S(0x1c81),
            S(0x1c82), S(0x1c83), S(0x1c84), S(0x1c85), S(0x1c86), S(0x1c87), S(0x1c88), S(0x1c89), R(0x1c90,0x1cba),
            R(0x1cbd,0x1cbf), R(0x1e00,0x1e94), S(0x1e9b), R(0x1ea0,0x1efe), R(0x1f08,0x1f0f), R(0x1f18,0x1f1d),
            R(0x1f28,0x1f2f), R(0x1f38,0x1f3f), R(0x1f48,0x1f4d), S(0x1f59), S(0x1f5b), S(0x1f5d), S(0x1f5f),
            R(0x1f68,0x1f6f), S(0x1fb8), S(0x1fb9), S(0x1fba), S(0x1fbb), S(0x1fbe), R(0x1fc8,0x1fcb), S(0x1fd8),
            S(0x1fd9), S(0x1fda), S(0x1fdb), S(0x1fe8), S(0x1fe9), S(0x1fea), S(0x1feb), S(0x1fec), S(0x1ff8),
            S(0x1ff9), S(0x1ffa), S(0x1ffb), S(0x2126), S(0x212a), S(0x212b), S(0x2132), R(0x2160,0x216f), S(0x2183),
            R(0x24b6,0x24cf), R(0x2c00,0x2c2f), S(0x2c60), S(0x2c62), S(0x2c63), S(0x2c64), R(0x2c67,0x2c6b),
            S(0x2c6d), S(0x2c6e), S(0x2c6f), S(0x2c70), S(0x2c72), S(0x2c75), S(0x2c7e), S(0x2c7f), R(0x2c80,0x2ce2),
            S(0x2ceb), S(0x2ced), S(0x2cf2), R(0xa640,0xa66c), R(0xa680,0xa69a), R(0xa722,0xa72e), R(0xa732,0xa76e),
            S(0xa779), S(0xa77b), S(0xa77d), R(0xa77e,0xa786), S(0xa78b), S(0xa78d), S(0xa790), S(0xa792),
            R(0xa796,0xa7a8), S(0xa7aa), S(0xa7ab), S(0xa7ac), S(0xa7ad), S(0xa7ae), S(0xa7b0), S(0xa7b1), S(0xa7b2),
            S(0xa7b3), R(0xa7b4,0xa7c2), S(0xa7c4), S(0xa7c5), S(0xa7c6), S(0xa7c7), S(0xa7c9), S(0xa7cb),
            R(0xa7cc,0xa7da), S(0xa7dc), S(0xa7dd), S(0xa7e2), S(0xa7f5), S(0xab6c), S(0xab6d), R(0xab70,0xabbf),
            R(0xff21,0xff3a), R(0x10400,0x10427), R(0x104b0,0x104d3), R(0x10570,0x1057a), R(0x1057c,0x1058a),
            R(0x1058c,0x10592), S(0x10594), S(0x10595), R(0x10c80,0x10cb2), R(0x10d50,0x10d65), R(0x118a0,0x118bf),
            R(0x16e40,0x16e5f), R(0x16ea0,0x16eb8), S(0x1df40), S(0x1df48), S(0x1df4a), S(0x1df4d), S(0x1df51),
            R(0x1df68,0x1df6e), R(0x1df72,0x1df7e), R(0x1e900,0x1e921)
        };
        static const unsigned FOLD_MAP_1_DATA[] = {
            0x0061, 0x007a, 0x03bc, 0x00e0, 0x00f6, 0x00f8, 0x00fe, 0x0101, 0x012f, 0x0133, 0x0137, 0x013a, 0x0148,
            0x014b, 0x0177, 0x00ff, 0x017a, 0x017e, 0x0073, 0x0253, 0x0183, 0x0185, 0x0254, 0x0188, 0x0256, 0x0257,
            0x018c, 0x01dd, 0x0259, 0x025b, 0x0192, 0x0260, 0x0263, 0x0269, 0x0268, 0x0199, 0x026f, 0x0272, 0x0275,
            0x01a1, 0x01a5, 0x0280, 0x01a8, 0x0283, 0x01ad, 0x0288, 0x01b0, 0x028a, 0x028b, 0x01b4, 0x01b6, 0x0292,
            0x01b9, 0x01bd, 0x01c6, 0x01c6, 0x01c9, 0x01c9, 0x01cc, 0x01cc, 0x01dc, 0x01df, 0x01ef, 0x01f3, 0x01f3,
            0x01f5, 0x0195, 0x01bf, 0x01f9, 0x021f, 0x019e, 0x0223, 0x0233, 0x2c65, 0x023c, 0x019a, 0x2c66, 0x0242,
            0x0180, 0x0289, 0x028c, 0x0247, 0x024f, 0x03b9, 0x0371, 0x0373, 0x0377, 0x03f3, 0x03ac, 0x03ad, 0x03af,
            0x03cc, 0x03cd, 0x03ce, 0x03b1, 0x03c1, 0x03c3, 0x03cb, 0x03c3, 0x03d7, 0x03b2, 0x03b8, 0x03c6, 0x03c0,
            0x03d9, 0x03ef, 0x03ba, 0x03c1, 0x03b8, 0x03b5, 0x03f8, 0x03f2, 0x03fb, 0x037b, 0x037d, 0x0450, 0x045f,
            0x0430, 0x044f, 0x0461, 0x0481, 0x048b, 0x04bf, 0x04cf, 0x04c2, 0x04ce, 0x04d1, 0x052f, 0x0561, 0x0586,
            0x2d00, 0x2d25, 0x2d27, 0x2d2d, 0x13f0, 0x13f5, 0x0432, 0x0434, 0x043e, 0x0441, 0x0442, 0x0442, 0x044a,
            0x0463, 0xa64b, 0x1c8a, 0x10d0, 0x10fa, 0x10fd, 0x10ff, 0x1e01, 0x1e95, 0x1e61, 0x1ea1, 0x1eff, 0x1f00,
            0x1f07, 0x1f10, 0x1f15, 0x1f20, 0x1f27, 0x1f30, 0x1f37, 0x1f40, 0x1f45, 0x1f51, 0x1f53, 0x1f55, 0x1f57,
            0x1f60, 0x1f67, 0x1fb0, 0x1fb1, 0x1f70, 0x1f71, 0x03b9, 0x1f72, 0x1f75, 0x1fd0, 0x1fd1, 0x1f76, 0x1f77,
            0x1fe0, 0x1fe1, 0x1f7a, 0x1f7b, 0x1fe5, 0x1f78, 0x1f79, 0x1f7c, 0x1f7d, 0x03c9, 0x006b, 0x00e5, 0x214e,
            0x2170, 0x217f, 0x2184, 0x24d0, 0x24e9, 0x2c30, 0x2c5f, 0x2c61, 0x026b, 0x1d7d, 0x027d, 0x2c68, 0x2c6c,
            0x0251, 0x0271, 0x0250, 0x0252, 0x2c73, 0x2c76, 0x023f, 0x0240, 0x2c81, 0x2ce3, 0x2cec, 0x2cee, 0x2cf3,
            0xa641, 0xa66d, 0xa681, 0xa69b, 0xa723, 0xa72f, 0xa733, 0xa76f, 0xa77a, 0xa77c, 0x1d79, 0xa77f, 0xa787,
            0xa78c, 0x0265, 0xa791, 0xa793, 0xa797, 0xa7a9, 0x0266, 0x025c, 0x0261, 0x026c, 0x026a, 0x029e, 0x0287,
            0x029d, 0xab53, 0xa7b5, 0xa7c3, 0xa794, 0x0282, 0x1d8e, 0xa7c8, 0xa7ca, 0x0264, 0xa7cd, 0xa7db, 0x019b,
            0x0277, 0x027c, 0xa7f6, 0xab4b, 0xab4c, 0x13a0, 0x13ef, 0xff41, 0xff5a, 0x10428, 0x1044f, 0x104d8,
            0x104fb, 0x10597, 0x105a1, 0x105a3, 0x105b1, 0x105b3, 0x105b9, 0x105bb, 0x105bc, 0x10cc0, 0x10cf2,
            0x10d70, 0x10d85, 0x118c0, 0x118df, 0x16e60, 0x16e7f, 0x16ebb, 0x16ed3, 0x1df41, 0x1df49, 0x1df4b,
            0x1df4e, 0x1df52, 0x1df69, 0x1df6f, 0x1df73, 0x1df7f, 0x1e922, 0x1e943
        };
        static const unsigned FOLD_MAP_2[] = {
            S(0x00df), S(0x0130), S(0x0149), S(0x01f0), S(0x0587), S(0x1e96), S(0x1e97), S(0x1e98), S(0x1e99),
            S(0x1e9a), S(0x1e9e), S(0x1f50), R(0x1f80,0x1f87), R(0x1f88,0x1f8f), R(0x1f90,0x1f97), R(0x1f98,0x1f9f),
            R(0x1fa0,0x1fa7), R(0x1fa8,0x1faf), S(0x1fb2), S(0x1fb3), S(0x1fb4), S(0x1fb6), S(0x1fbc), S(0x1fc2),
            S(0x1fc3), S(0x1fc4), S(0x1fc6), S(0x1fcc), S(0x1fd6), S(0x1fe4), S(0x1fe6), S(0x1ff2), S(0x1ff3),
            S(0x1ff4), S(0x1ff6), S(0x1ffc), S(0xfb00), S(0xfb01), S(0xfb02), S(0xfb05), S(0xfb06), S(0xfb13),
            S(0xfb14), S(0xfb15), S(0xfb16), S(0xfb17), S(0x1df95)
        };
        static const unsigned FOLD_MAP_2_DATA[] = {
            0x0073,0x0073, 0x0069,0x0307, 0x02bc,0x006e, 0x006a,0x030c, 0x0565,0x0582, 0x0068,0x0331, 0x0074,0x0308,
            0x0077,0x030a, 0x0079,0x030a, 0x0061,0x02be, 0x0073,0x0073, 0x03c5,0x0313, 0x1f00,0x03b9, 0x1f07,0x03b9,
            0x1f00,0x03b9, 0x1f07,0x03b9, 0x1f20,0x03b9, 0x1f27,0x03b9, 0x1f20,0x03b9, 0x1f27,0x03b9, 0x1f60,0x03b9,
            0x1f67,0x03b9, 0x1f60,0x03b9, 0x1f67,0x03b9, 0x1f70,0x03b9, 0x03b1,0x03b9, 0x03ac,0x03b9, 0x03b1,0x0342,
            0x03b1,0x03b9, 0x1f74,0x03b9, 0x03b7,0x03b9, 0x03ae,0x03b9, 0x03b7,0x0342, 0x03b7,0x03b9, 0x03b9,0x0342,
            0x03c1,0x0313, 0x03c5,0x0342, 0x1f7c,0x03b9, 0x03c9,0x03b9, 0x03ce,0x03b9, 0x03c9,0x0342, 0x03c9,0x03b9,
            0x0066,0x0066, 0x0066,0x0069, 0x0066,0x006c, 0x0073,0x0074, 0x0073,0x0074, 0x0574,0x0576, 0x0574,0x0565,
            0x0574,0x056b, 0x057e,0x0576, 0x0574,0x056d, 0x0073,0x0073
        };
        static const unsigned FOLD_MAP_3[] = {
            S(0x0390), S(0x03b0), S(0x1f52), S(0x1f54), S(0x1f56), S(0x1fb7), S(0x1fc7), S(0x1fd2), S(0x1fd3),
            S(0x1fd7), S(0x1fe2), S(0x1fe3), S(0x1fe7), S(0x1ff7), S(0xfb03), S(0xfb04)
        };
        static const unsigned FOLD_MAP_3_DATA[] = {
            0x03b9,0x0308,0x0301, 0x03c5,0x0308,0x0301, 0x03c5,0x0313,0x0300, 0x03c5,0x0313,0x0301,
            0x03c5,0x0313,0x0342, 0x03b1,0x0342,0x03b9, 0x03b7,0x0342,0x03b9, 0x03b9,0x0308,0x0300,
            0x03b9,0x0308,0x0301, 0x03b9,0x0308,0x0342, 0x03c5,0x0308,0x0300, 0x03c5,0x0308,0x0301,
            0x03c5,0x0308,0x0342, 0x03c9,0x0342,0x03b9, 0x0066,0x0066,0x0069, 0x0066,0x0066,0x006c
        };
#undef R
#undef S
        static const struct {
            const unsigned* map;
            const unsigned* data;
            size_t map_size;
            unsigned n_codepoints;
        } FOLD_MAP_LIST[] = {
            { FOLD_MAP_1, FOLD_MAP_1_DATA, SIZEOF_ARRAY(FOLD_MAP_1), 1 },
            { FOLD_MAP_2, FOLD_MAP_2_DATA, SIZEOF_ARRAY(FOLD_MAP_2), 2 },
            { FOLD_MAP_3, FOLD_MAP_3_DATA, SIZEOF_ARRAY(FOLD_MAP_3), 3 }
        };

        int i;

        /* Fast path for ASCII characters. */
        if(codepoint <= 0x7f) {
            info->codepoints[0] = codepoint;
            if(ISUPPER_(codepoint))
                info->codepoints[0] += 'a' - 'A';
            info->n_codepoints = 1;
            return;
        }

        /* Try to locate the codepoint in any of the maps. */
        for(i = 0; i < (int) SIZEOF_ARRAY(FOLD_MAP_LIST); i++) {
            int index;

            index = md_unicode_bsearch__(codepoint, FOLD_MAP_LIST[i].map, FOLD_MAP_LIST[i].map_size);
            if(index >= 0) {
                /* Found the mapping. */
                unsigned n_codepoints = FOLD_MAP_LIST[i].n_codepoints;
                const unsigned* map = FOLD_MAP_LIST[i].map;
                const unsigned* codepoints = FOLD_MAP_LIST[i].data + (index * n_codepoints);

                memcpy(info->codepoints, codepoints, sizeof(unsigned) * n_codepoints);
                info->n_codepoints = n_codepoints;

                if(FOLD_MAP_LIST[i].map[index] != codepoint) {
                    /* The found mapping maps whole range of codepoints,
                     * i.e. we have to offset info->codepoints[0] accordingly. */
                    if((map[index] & 0x00ffffff)+1 == codepoints[0]) {
                        /* Alternating type of the range. */
                        info->codepoints[0] = codepoint + ((codepoint & 0x1) == (map[index] & 0x1) ? 1 : 0);
                    } else {
                        /* Range to range kind of mapping. */
                        info->codepoints[0] += (codepoint - (map[index] & 0x00ffffff));
                    }
                }

                return;
            }
        }

        /* No mapping found. Map the codepoint to itself. */
        info->codepoints[0] = codepoint;
        info->n_codepoints = 1;
    }
#endif


#if defined MD4C_USE_UTF16
    #define IS_UTF16_SURROGATE_HI(word)     (((WORD)(word) & 0xfc00) == 0xd800)
    #define IS_UTF16_SURROGATE_LO(word)     (((WORD)(word) & 0xfc00) == 0xdc00)
    #define UTF16_DECODE_SURROGATE(hi, lo)  (0x10000 + ((((unsigned)(hi) & 0x3ff) << 10) | (((unsigned)(lo) & 0x3ff) << 0)))

    static unsigned
    md_decode_utf16le__(const CHAR* str, SZ str_size, SZ* p_size)
    {
        if(IS_UTF16_SURROGATE_HI(str[0])) {
            if(1 < str_size && IS_UTF16_SURROGATE_LO(str[1])) {
                if(p_size != NULL)
                    *p_size = 2;
                return UTF16_DECODE_SURROGATE(str[0], str[1]);
            }
        }

        if(p_size != NULL)
            *p_size = 1;
        return str[0];
    }

    static unsigned
    md_decode_utf16le_before__(MD_CTX* ctx, OFF off)
    {
        if(off > 2 && IS_UTF16_SURROGATE_HI(CH(off-2)) && IS_UTF16_SURROGATE_LO(CH(off-1)))
            return UTF16_DECODE_SURROGATE(CH(off-2), CH(off-1));

        return CH(off-1);
    }

    /* No whitespace uses surrogates, so no decoding needed here. */
    #define ISUNICODEWHITESPACE_(codepoint) md_is_unicode_whitespace__(codepoint)
    #define ISUNICODEWHITESPACE(off)        md_is_unicode_whitespace__(CH(off))
    #define ISUNICODEWHITESPACEBEFORE(off)  md_is_unicode_whitespace__(CH((off)-1))

    #define ISUNICODEPUNCT(off)             md_is_unicode_punct__(md_decode_utf16le__(STR(off), ctx->size - (off), NULL))
    #define ISUNICODEPUNCTBEFORE(off)       md_is_unicode_punct__(md_decode_utf16le_before__(ctx, off))

    static inline int
    md_decode_unicode(const CHAR* str, OFF off, SZ str_size, SZ* p_char_size)
    {
        return md_decode_utf16le__(str+off, str_size-off, p_char_size);
    }
#elif defined MD4C_USE_UTF8
    #define IS_UTF8_LEAD1(byte)     ((unsigned char)(byte) <= 0x7f)
    #define IS_UTF8_LEAD2(byte)     (((unsigned char)(byte) & 0xe0) == 0xc0)
    #define IS_UTF8_LEAD3(byte)     (((unsigned char)(byte) & 0xf0) == 0xe0)
    #define IS_UTF8_LEAD4(byte)     (((unsigned char)(byte) & 0xf8) == 0xf0)
    #define IS_UTF8_TAIL(byte)      (((unsigned char)(byte) & 0xc0) == 0x80)

    static unsigned
    md_decode_utf8__(const CHAR* str, SZ str_size, SZ* p_size)
    {
        if(!IS_UTF8_LEAD1(str[0])) {
            if(IS_UTF8_LEAD2(str[0])) {
                if(1 < str_size && IS_UTF8_TAIL(str[1])) {
                    if(p_size != NULL)
                        *p_size = 2;

                    return (((unsigned int)str[0] & 0x1f) << 6) |
                           (((unsigned int)str[1] & 0x3f) << 0);
                }
            } else if(IS_UTF8_LEAD3(str[0])) {
                if(2 < str_size && IS_UTF8_TAIL(str[1]) && IS_UTF8_TAIL(str[2])) {
                    if(p_size != NULL)
                        *p_size = 3;

                    return (((unsigned int)str[0] & 0x0f) << 12) |
                           (((unsigned int)str[1] & 0x3f) << 6) |
                           (((unsigned int)str[2] & 0x3f) << 0);
                }
            } else if(IS_UTF8_LEAD4(str[0])) {
                if(3 < str_size && IS_UTF8_TAIL(str[1]) && IS_UTF8_TAIL(str[2]) && IS_UTF8_TAIL(str[3])) {
                    if(p_size != NULL)
                        *p_size = 4;

                    return (((unsigned int)str[0] & 0x07) << 18) |
                           (((unsigned int)str[1] & 0x3f) << 12) |
                           (((unsigned int)str[2] & 0x3f) << 6) |
                           (((unsigned int)str[3] & 0x3f) << 0);
                }
            }
        }

        if(p_size != NULL)
            *p_size = 1;
        return (unsigned) str[0];
    }

    static unsigned
    md_decode_utf8_before__(MD_CTX* ctx, OFF off)
    {
        if(!IS_UTF8_LEAD1(CH(off-1))) {
            if(off > 1 && IS_UTF8_LEAD2(CH(off-2)) && IS_UTF8_TAIL(CH(off-1)))
                return (((unsigned int)CH(off-2) & 0x1f) << 6) |
                       (((unsigned int)CH(off-1) & 0x3f) << 0);

            if(off > 2 && IS_UTF8_LEAD3(CH(off-3)) && IS_UTF8_TAIL(CH(off-2)) && IS_UTF8_TAIL(CH(off-1)))
                return (((unsigned int)CH(off-3) & 0x0f) << 12) |
                       (((unsigned int)CH(off-2) & 0x3f) << 6) |
                       (((unsigned int)CH(off-1) & 0x3f) << 0);

            if(off > 3 && IS_UTF8_LEAD4(CH(off-4)) && IS_UTF8_TAIL(CH(off-3)) && IS_UTF8_TAIL(CH(off-2)) && IS_UTF8_TAIL(CH(off-1)))
                return (((unsigned int)CH(off-4) & 0x07) << 18) |
                       (((unsigned int)CH(off-3) & 0x3f) << 12) |
                       (((unsigned int)CH(off-2) & 0x3f) << 6) |
                       (((unsigned int)CH(off-1) & 0x3f) << 0);
        }

        return (unsigned) CH(off-1);
    }

    #define ISUNICODEWHITESPACE_(codepoint) md_is_unicode_whitespace__(codepoint)
    #define ISUNICODEWHITESPACE(off)        md_is_unicode_whitespace__(md_decode_utf8__(STR(off), ctx->size - (off), NULL))
    #define ISUNICODEWHITESPACEBEFORE(off)  md_is_unicode_whitespace__(md_decode_utf8_before__(ctx, off))

    #define ISUNICODEPUNCT(off)             md_is_unicode_punct__(md_decode_utf8__(STR(off), ctx->size - (off), NULL))
    #define ISUNICODEPUNCTBEFORE(off)       md_is_unicode_punct__(md_decode_utf8_before__(ctx, off))

    static inline unsigned
    md_decode_unicode(const CHAR* str, OFF off, SZ str_size, SZ* p_char_size)
    {
        return md_decode_utf8__(str+off, str_size-off, p_char_size);
    }
#else
    #define ISUNICODEWHITESPACE_(codepoint) ISWHITESPACE_(codepoint)
    #define ISUNICODEWHITESPACE(off)        ISWHITESPACE(off)
    #define ISUNICODEWHITESPACEBEFORE(off)  ISWHITESPACE((off)-1)

    #define ISUNICODEPUNCT(off)             ISPUNCT(off)
    #define ISUNICODEPUNCTBEFORE(off)       ISPUNCT((off)-1)

    static inline void
    md_get_unicode_fold_info(unsigned codepoint, MD_UNICODE_FOLD_INFO* info)
    {
        info->codepoints[0] = codepoint;
        if(ISUPPER_(codepoint))
            info->codepoints[0] += 'a' - 'A';
        info->n_codepoints = 1;
    }

    static inline unsigned
    md_decode_unicode(const CHAR* str, OFF off, SZ str_size, SZ* p_size)
    {
        *p_size = 1;
        return (unsigned) str[off];
    }
#endif


/*************************************
 ***  Helper string manipulations  ***
 *************************************/

/* Fill buffer with copy of the string between 'beg' and 'end' but replace any
 * line breaks with given replacement character.
 *
 * NOTE: Caller is responsible to make sure the buffer is large enough.
 * (Given the output is always shorter than input, (end - beg) is good idea
 * what the caller should allocate.)
 */
static void
md_merge_lines(MD_CTX* ctx, OFF beg, OFF end, const MD_LINE* lines, MD_SIZE n_lines,
               CHAR line_break_replacement_char, CHAR* buffer, SZ* p_size)
{
    CHAR* ptr = buffer;
    int line_index = 0;
    OFF off = beg;

    MD_UNUSED(n_lines);

    while(1) {
        const MD_LINE* line = &lines[line_index];
        OFF line_end = line->end;
        if(end < line_end)
            line_end = end;

        while(off < line_end) {
            *ptr = CH(off);
            ptr++;
            off++;
        }

        if(off >= end) {
            *p_size = (MD_SIZE)(ptr - buffer);
            return;
        }

        *ptr = line_break_replacement_char;
        ptr++;

        line_index++;
        off = lines[line_index].beg;
    }
}

/* Wrapper of md_merge_lines() which allocates new buffer for the output string.
 */
static int
md_merge_lines_alloc(MD_CTX* ctx, OFF beg, OFF end, const MD_LINE* lines, MD_SIZE n_lines,
                    CHAR line_break_replacement_char, CHAR** p_str, SZ* p_size)
{
    CHAR* buffer;

    buffer = (CHAR*) malloc(sizeof(CHAR) * (end - beg));
    if(buffer == NULL) {
        MD_LOG("malloc() failed.");
        return -1;
    }

    md_merge_lines(ctx, beg, end, lines, n_lines,
                line_break_replacement_char, buffer, p_size);

    *p_str = buffer;
    return 0;
}

static OFF
md_skip_unicode_whitespace(const CHAR* label, OFF off, SZ size)
{
    SZ char_size;
    unsigned codepoint;

    while(off < size) {
        codepoint = md_decode_unicode(label, off, size, &char_size);
        if(!ISUNICODEWHITESPACE_(codepoint)  &&  !ISNEWLINE_(label[off]))
            break;
        off += char_size;
    }

    return off;
}


/******************************
 ***  Recognizing raw HTML  ***
 ******************************/

/* md_is_html_tag() may be called when processing inlines (inline raw HTML)
 * or when breaking document to blocks (checking for start of HTML block type 7).
 *
 * When breaking document to blocks, we do not yet know line boundaries, but
 * in that case the whole tag has to live on a single line. We distinguish this
 * by n_lines == 0.
 */
static int
md_is_html_tag(MD_CTX* ctx, const MD_LINE* lines, MD_SIZE n_lines, OFF beg, OFF max_end, OFF* p_end)
{
    int attr_state;
    OFF off = beg;
    OFF line_end = (n_lines > 0) ? lines[0].end : ctx->size;
    MD_SIZE line_index = 0;

    MD_ASSERT(CH(beg) == _T('<'));

    if(off + 1 >= line_end)
        return FALSE;
    off++;

    /* For parsing attributes, we need a little state automaton below.
     * State -1: no attributes are allowed.
     * State 0: attribute could follow after some whitespace.
     * State 1: after a whitespace (attribute name may follow).
     * State 2: after attribute name ('=' MAY follow).
     * State 3: after '=' (value specification MUST follow).
     * State 41: in middle of unquoted attribute value.
     * State 42: in middle of single-quoted attribute value.
     * State 43: in middle of double-quoted attribute value.
     */
    attr_state = 0;

    if(CH(off) == _T('/')) {
        /* Closer tag "</ ... >". No attributes may be present. */
        attr_state = -1;
        off++;
    }

    /* Tag name */
    if(off >= line_end  ||  !ISALPHA(off))
        return FALSE;
    off++;
    while(off < line_end  &&  (ISALNUM(off)  ||  CH(off) == _T('-')))
        off++;

    /* (Optional) attributes (if not closer), (optional) '/' (if not closer)
     * and final '>'. */
    while(1) {
        while(off < line_end  &&  !ISNEWLINE(off)) {
            if(attr_state > 40) {
                if(attr_state == 41 && (ISBLANK(off) || ISANYOF(off, _T("\"'=<>`")))) {
                    attr_state = 0;
                    off--;  /* Put the char back for re-inspection in the new state. */
                } else if(attr_state == 42 && CH(off) == _T('\'')) {
                    attr_state = 0;
                } else if(attr_state == 43 && CH(off) == _T('"')) {
                    attr_state = 0;
                }
                off++;
            } else if(ISWHITESPACE(off)) {
                if(attr_state == 0)
                    attr_state = 1;
                off++;
            } else if(attr_state <= 2 && CH(off) == _T('>')) {
                /* End. */
                goto done;
            } else if(attr_state <= 2 && CH(off) == _T('/') && off+1 < line_end && CH(off+1) == _T('>')) {
                /* End with digraph '/>' */
                off++;
                goto done;
            } else if((attr_state == 1 || attr_state == 2) && (ISALPHA(off) || CH(off) == _T('_') || CH(off) == _T(':'))) {
                off++;
                /* Attribute name */
                while(off < line_end && (ISALNUM(off) || ISANYOF(off, _T("_.:-"))))
                    off++;
                attr_state = 2;
            } else if(attr_state == 2 && CH(off) == _T('=')) {
                /* Attribute assignment sign */
                off++;
                attr_state = 3;
            } else if(attr_state == 3) {
                /* Expecting start of attribute value. */
                if(CH(off) == _T('"'))
                    attr_state = 43;
                else if(CH(off) == _T('\''))
                    attr_state = 42;
                else if(!ISANYOF(off, _T("\"'=<>`"))  &&  !ISNEWLINE(off))
                    attr_state = 41;
                else
                    return FALSE;
                off++;
            } else {
                /* Anything unexpected. */
                return FALSE;
            }
        }

        /* We have to be on a single line. See definition of start condition
         * of HTML block, type 7. */
        if(n_lines == 0)
            return FALSE;

        line_index++;
        if(line_index >= n_lines)
            return FALSE;

        off = lines[line_index].beg;
        line_end = lines[line_index].end;

        if(attr_state == 0  ||  attr_state == 41)
            attr_state = 1;

        if(off >= max_end)
            return FALSE;
    }

done:
    if(off >= max_end)
        return FALSE;

    *p_end = off+1;
    return TRUE;
}

static int
md_scan_for_html_closer(MD_CTX* ctx, const MD_CHAR* str, MD_SIZE len,
                        const MD_LINE* lines, MD_SIZE n_lines,
                        OFF beg, OFF max_end, OFF* p_end,
                        OFF* p_scan_horizon)
{
    OFF off = beg;
    MD_SIZE line_index = 0;

    if(off < *p_scan_horizon  &&  *p_scan_horizon >= max_end - len) {
        /* We have already scanned the range up to the max_end so we know
         * there is nothing to see. */
        return FALSE;
    }

    while(TRUE) {
        while(off + len <= lines[line_index].end  &&  off + len <= max_end) {
            if(md_ascii_eq(STR(off), str, len)) {
                /* Success. */
                *p_end = off + len;
                return TRUE;
            }
            off++;
        }

        line_index++;
        if(off >= max_end  ||  line_index >= n_lines) {
            /* Failure. */
            *p_scan_horizon = off;
            return FALSE;
        }

        off = lines[line_index].beg;
    }
}

static int
md_is_html_comment(MD_CTX* ctx, const MD_LINE* lines, MD_SIZE n_lines, OFF beg, OFF max_end, OFF* p_end)
{
    OFF off = beg;

    MD_ASSERT(CH(beg) == _T('<'));

    if(off + 4 >= lines[0].end)
        return FALSE;
    if(CH(off+1) != _T('!')  ||  CH(off+2) != _T('-')  ||  CH(off+3) != _T('-'))
        return FALSE;

    /* Skip only "<!" so that we accept also "<!-->" or "<!--->" */
    off += 2;

    /* Scan for ordinary comment closer "-->". */
    return md_scan_for_html_closer(ctx, _T("-->"), 3,
                lines, n_lines, off, max_end, p_end, &ctx->html_comment_horizon);
}

static int
md_is_html_processing_instruction(MD_CTX* ctx, const MD_LINE* lines, MD_SIZE n_lines, OFF beg, OFF max_end, OFF* p_end)
{
    OFF off = beg;

    if(off + 2 >= lines[0].end)
        return FALSE;
    if(CH(off+1) != _T('?'))
        return FALSE;
    off += 2;

    return md_scan_for_html_closer(ctx, _T("?>"), 2,
                lines, n_lines, off, max_end, p_end, &ctx->html_proc_instr_horizon);
}

static int
md_is_html_declaration(MD_CTX* ctx, const MD_LINE* lines, MD_SIZE n_lines, OFF beg, OFF max_end, OFF* p_end)
{
    OFF off = beg;

    if(off + 2 >= lines[0].end)
        return FALSE;
    if(CH(off+1) != _T('!'))
        return FALSE;
    off += 2;

    /* Declaration name. */
    if(off >= lines[0].end  ||  !ISALPHA(off))
        return FALSE;
    off++;
    while(off < lines[0].end  &&  ISALPHA(off))
        off++;

    return md_scan_for_html_closer(ctx, _T(">"), 1,
                lines, n_lines, off, max_end, p_end, &ctx->html_decl_horizon);
}

static int
md_is_html_cdata(MD_CTX* ctx, const MD_LINE* lines, MD_SIZE n_lines, OFF beg, OFF max_end, OFF* p_end)
{
    static const CHAR open_str[] = _T("<![CDATA[");
    static const SZ open_size = SIZEOF_ARRAY(open_str) - 1;

    OFF off = beg;

    if(off + open_size >= lines[0].end)
        return FALSE;
    if(memcmp(STR(off), open_str, open_size) != 0)
        return FALSE;
    off += open_size;

    return md_scan_for_html_closer(ctx, _T("]]>"), 3,
                lines, n_lines, off, max_end, p_end, &ctx->html_cdata_horizon);
}

static int
md_is_html_any(MD_CTX* ctx, const MD_LINE* lines, MD_SIZE n_lines, OFF beg, OFF max_end, OFF* p_end)
{
    MD_ASSERT(CH(beg) == _T('<'));
    return (md_is_html_tag(ctx, lines, n_lines, beg, max_end, p_end)  ||
            md_is_html_comment(ctx, lines, n_lines, beg, max_end, p_end)  ||
            md_is_html_processing_instruction(ctx, lines, n_lines, beg, max_end, p_end)  ||
            md_is_html_declaration(ctx, lines, n_lines, beg, max_end, p_end)  ||
            md_is_html_cdata(ctx, lines, n_lines, beg, max_end, p_end));
}


/****************************
 ***  Recognizing Entity  ***
 ****************************/

static int
md_is_hex_entity_contents(MD_CTX* ctx, const CHAR* text, OFF beg, OFF max_end, OFF* p_end)
{
    OFF off = beg;
    MD_UNUSED(ctx);

    while(off < max_end  &&  ISXDIGIT_(text[off])  &&  off - beg <= 8)
        off++;

    if(1 <= off - beg  &&  off - beg <= 6) {
        *p_end = off;
        return TRUE;
    } else {
        return FALSE;
    }
}

static int
md_is_dec_entity_contents(MD_CTX* ctx, const CHAR* text, OFF beg, OFF max_end, OFF* p_end)
{
    OFF off = beg;
    MD_UNUSED(ctx);

    while(off < max_end  &&  ISDIGIT_(text[off])  &&  off - beg <= 8)
        off++;

    if(1 <= off - beg  &&  off - beg <= 7) {
        *p_end = off;
        return TRUE;
    } else {
        return FALSE;
    }
}

static int
md_is_named_entity_contents(MD_CTX* ctx, const CHAR* text, OFF beg, OFF max_end, OFF* p_end)
{
    OFF off = beg;
    MD_UNUSED(ctx);

    if(off < max_end  &&  ISALPHA_(text[off]))
        off++;
    else
        return FALSE;

    while(off < max_end  &&  ISALNUM_(text[off])  &&  off - beg <= 48)
        off++;

    if(2 <= off - beg  &&  off - beg <= 48) {
        *p_end = off;
        return TRUE;
    } else {
        return FALSE;
    }
}

static int
md_is_entity_str(MD_CTX* ctx, const CHAR* text, OFF beg, OFF max_end, OFF* p_end)
{
    int is_contents;
    OFF off = beg;

    MD_ASSERT(text[off] == _T('&'));
    off++;

    if(off+2 < max_end  &&  text[off] == _T('#')  &&  (text[off+1] == _T('x') || text[off+1] == _T('X')))
        is_contents = md_is_hex_entity_contents(ctx, text, off+2, max_end, &off);
    else if(off+1 < max_end  &&  text[off] == _T('#'))
        is_contents = md_is_dec_entity_contents(ctx, text, off+1, max_end, &off);
    else
        is_contents = md_is_named_entity_contents(ctx, text, off, max_end, &off);

    if(is_contents  &&  off < max_end  &&  text[off] == _T(';')) {
        *p_end = off+1;
        return TRUE;
    } else {
        return FALSE;
    }
}

static inline int
md_is_entity(MD_CTX* ctx, OFF beg, OFF max_end, OFF* p_end)
{
    return md_is_entity_str(ctx, ctx->text, beg, max_end, p_end);
}


/******************************
 ***  Attribute Management  ***
 ******************************/

typedef struct MD_ATTRIBUTE_BUILD_tag MD_ATTRIBUTE_BUILD;
struct MD_ATTRIBUTE_BUILD_tag {
    CHAR* text;
    MD_TEXTTYPE* substr_types;
    OFF* substr_offsets;
    int substr_count;
    int substr_alloc;
    MD_TEXTTYPE trivial_types[1];
    OFF trivial_offsets[2];
};


#define MD_BUILD_ATTR_NO_ESCAPES    0x0001

static int
md_build_attr_append_substr(MD_CTX* ctx, MD_ATTRIBUTE_BUILD* build,
                            MD_TEXTTYPE type, OFF off)
{
    if(build->substr_count >= build->substr_alloc) {
        MD_TEXTTYPE* new_substr_types;
        OFF* new_substr_offsets;

        build->substr_alloc = (build->substr_alloc > 0
                ? build->substr_alloc + build->substr_alloc / 2
                : 8);
        new_substr_types = (MD_TEXTTYPE*) realloc(build->substr_types,
                                    build->substr_alloc * sizeof(MD_TEXTTYPE));
        if(new_substr_types == NULL) {
            MD_LOG("realloc() failed.");
            return -1;
        }
        /* Note +1 to reserve space for final offset (== raw_size). */
        new_substr_offsets = (OFF*) realloc(build->substr_offsets,
                                    (build->substr_alloc+1) * sizeof(OFF));
        if(new_substr_offsets == NULL) {
            MD_LOG("realloc() failed.");
            free(new_substr_types);
            return -1;
        }

        build->substr_types = new_substr_types;
        build->substr_offsets = new_substr_offsets;
    }

    build->substr_types[build->substr_count] = type;
    build->substr_offsets[build->substr_count] = off;
    build->substr_count++;
    return 0;
}

static void
md_free_attribute(MD_CTX* ctx, MD_ATTRIBUTE_BUILD* build)
{
    MD_UNUSED(ctx);

    if(build->substr_alloc > 0) {
        free(build->text);
        free(build->substr_types);
        free(build->substr_offsets);
    }
}

static int
md_build_attribute(MD_CTX* ctx, const CHAR* raw_text, SZ raw_size,
                   unsigned flags, MD_ATTRIBUTE* attr, MD_ATTRIBUTE_BUILD* build)
{
    OFF raw_off, off;
    int is_trivial;
    int ret = 0;

    memset(build, 0, sizeof(MD_ATTRIBUTE_BUILD));

    /* If there is no backslash and no ampersand, build trivial attribute
     * without any malloc(). */
    is_trivial = TRUE;
    for(raw_off = 0; raw_off < raw_size; raw_off++) {
        if(ISANYOF3_(raw_text[raw_off], _T('\\'), _T('&'), _T('\0'))) {
            is_trivial = FALSE;
            break;
        }
    }

    if(is_trivial) {
        build->text = (CHAR*) (raw_size ? raw_text : NULL);
        build->substr_types = build->trivial_types;
        build->substr_offsets = build->trivial_offsets;
        build->substr_count = 1;
        build->substr_alloc = 0;
        build->trivial_types[0] = MD_TEXT_NORMAL;
        build->trivial_offsets[0] = 0;
        build->trivial_offsets[1] = raw_size;
        off = raw_size;
    } else {
        build->text = (CHAR*) malloc(raw_size * sizeof(CHAR));
        if(build->text == NULL) {
            MD_LOG("malloc() failed.");
            goto abort;
        }

        raw_off = 0;
        off = 0;

        while(raw_off < raw_size) {
            if(raw_text[raw_off] == _T('\0')) {
                MD_CHECK(md_build_attr_append_substr(ctx, build, MD_TEXT_NULLCHAR, off));
                build->text[off] = raw_text[raw_off];
                off++;
                raw_off++;
                continue;
            }

            if(raw_text[raw_off] == _T('&')) {
                OFF ent_end;

                if(md_is_entity_str(ctx, raw_text, raw_off, raw_size, &ent_end)) {
                    MD_CHECK(md_build_attr_append_substr(ctx, build, MD_TEXT_ENTITY, off));
                    memcpy(build->text + off, raw_text + raw_off, (ent_end - raw_off) * sizeof(CHAR));
                    off += ent_end - raw_off;
                    raw_off = ent_end;
                    continue;
                }
            }

            if(build->substr_count == 0  ||  build->substr_types[build->substr_count-1] != MD_TEXT_NORMAL)
                MD_CHECK(md_build_attr_append_substr(ctx, build, MD_TEXT_NORMAL, off));

            if(!(flags & MD_BUILD_ATTR_NO_ESCAPES)  &&
               raw_text[raw_off] == _T('\\')  &&  raw_off+1 < raw_size  &&
               (ISPUNCT_(raw_text[raw_off+1]) || ISNEWLINE_(raw_text[raw_off+1])))
                raw_off++;

            build->text[off++] = raw_text[raw_off++];
        }
        build->substr_offsets[build->substr_count] = off;
    }

    attr->text = build->text;
    attr->size = off;
    attr->substr_offsets = build->substr_offsets;
    attr->substr_types = build->substr_types;
    return 0;

abort:
    md_free_attribute(ctx, build);
    return -1;
}


/*********************************************
 ***  Dictionary of Reference Definitions  ***
 *********************************************/

#define MD_FNV1A_BASE       2166136261U
#define MD_FNV1A_PRIME      16777619U

static inline unsigned
md_fnv1a(unsigned base, const void* data, size_t n)
{
    const unsigned char* buf = (const unsigned char*) data;
    unsigned hash = base;
    size_t i;

    for(i = 0; i < n; i++) {
        hash ^= buf[i];
        hash *= MD_FNV1A_PRIME;
    }

    return hash;
}


struct MD_REF_DEF_tag {
    CHAR* label;
    CHAR* title;
    unsigned hash;
    SZ label_size;
    SZ title_size;
    OFF dest_beg;
    OFF dest_end;
    unsigned char label_needs_free : 1;
    unsigned char title_needs_free : 1;
};

/* Label equivalence is quite complicated with regards to whitespace and case
 * folding. This complicates computing a hash of it as well as direct comparison
 * of two labels. */

static unsigned
md_link_label_hash(const CHAR* label, SZ size)
{
    unsigned hash = MD_FNV1A_BASE;
    OFF off;
    unsigned codepoint;
    int is_whitespace = FALSE;

    off = md_skip_unicode_whitespace(label, 0, size);
    while(off < size) {
        SZ char_size;

        codepoint = md_decode_unicode(label, off, size, &char_size);
        is_whitespace = ISUNICODEWHITESPACE_(codepoint) || ISNEWLINE_(label[off]);

        if(is_whitespace) {
            codepoint = ' ';
            hash = md_fnv1a(hash, &codepoint, sizeof(unsigned));
            off = md_skip_unicode_whitespace(label, off, size);
        } else {
            MD_UNICODE_FOLD_INFO fold_info;

            md_get_unicode_fold_info(codepoint, &fold_info);
            hash = md_fnv1a(hash, fold_info.codepoints, fold_info.n_codepoints * sizeof(unsigned));
            off += char_size;
        }
    }

    return hash;
}

static OFF
md_link_label_cmp_load_fold_info(const CHAR* label, OFF off, SZ size,
                                 MD_UNICODE_FOLD_INFO* fold_info)
{
    unsigned codepoint;
    SZ char_size;

    if(off >= size) {
        /* Treat end of a link label as a whitespace. */
        goto whitespace;
    }

    codepoint = md_decode_unicode(label, off, size, &char_size);
    off += char_size;
    if(ISUNICODEWHITESPACE_(codepoint)) {
        /* Treat all whitespace as equivalent */
        goto whitespace;
    }

    /* Get real folding info. */
    md_get_unicode_fold_info(codepoint, fold_info);
    return off;

whitespace:
    fold_info->codepoints[0] = _T(' ');
    fold_info->n_codepoints = 1;
    return md_skip_unicode_whitespace(label, off, size);
}

static int
md_link_label_cmp(const CHAR* a_label, SZ a_size, const CHAR* b_label, SZ b_size)
{
    OFF a_off;
    OFF b_off;
    MD_UNICODE_FOLD_INFO a_fi = { { 0 }, 0 };
    MD_UNICODE_FOLD_INFO b_fi = { { 0 }, 0 };
    OFF a_fi_off = 0;
    OFF b_fi_off = 0;
    int cmp;

    a_off = md_skip_unicode_whitespace(a_label, 0, a_size);
    b_off = md_skip_unicode_whitespace(b_label, 0, b_size);
    while(a_off < a_size || a_fi_off < a_fi.n_codepoints ||
          b_off < b_size || b_fi_off < b_fi.n_codepoints)
    {
        /* If needed, load fold info for next char. */
        if(a_fi_off >= a_fi.n_codepoints) {
            a_fi_off = 0;
            a_off = md_link_label_cmp_load_fold_info(a_label, a_off, a_size, &a_fi);
        }
        if(b_fi_off >= b_fi.n_codepoints) {
            b_fi_off = 0;
            b_off = md_link_label_cmp_load_fold_info(b_label, b_off, b_size, &b_fi);
        }

        cmp = b_fi.codepoints[b_fi_off] - a_fi.codepoints[a_fi_off];
        if(cmp != 0)
            return cmp;

        a_fi_off++;
        b_fi_off++;
    }

    return 0;
}

typedef struct MD_REF_DEF_LIST_tag MD_REF_DEF_LIST;
struct MD_REF_DEF_LIST_tag {
    int n_ref_defs;
    int alloc_ref_defs;
    MD_REF_DEF* ref_defs[];  /* Valid items always  point into ctx->ref_defs[] */
};

static int
md_ref_def_cmp(const void* a, const void* b)
{
    const MD_REF_DEF* a_ref = *(const MD_REF_DEF**)a;
    const MD_REF_DEF* b_ref = *(const MD_REF_DEF**)b;

    if(a_ref->hash < b_ref->hash)
        return -1;
    else if(a_ref->hash > b_ref->hash)
        return +1;
    else
        return md_link_label_cmp(a_ref->label, a_ref->label_size, b_ref->label, b_ref->label_size);
}

static int
md_ref_def_cmp_for_sort(const void* a, const void* b)
{
    int cmp;

    cmp = md_ref_def_cmp(a, b);

    /* Ensure stability of the sorting. */
    if(cmp == 0) {
        const MD_REF_DEF* a_ref = *(const MD_REF_DEF**)a;
        const MD_REF_DEF* b_ref = *(const MD_REF_DEF**)b;

        if(a_ref < b_ref)
            cmp = -1;
        else if(a_ref > b_ref)
            cmp = +1;
        else
            cmp = 0;
    }

    return cmp;
}

static int
md_build_ref_def_hashtable(MD_CTX* ctx)
{
    int i, j;

    if(ctx->n_ref_defs == 0)
        return 0;

    ctx->ref_def_hashtable_size = (ctx->n_ref_defs * 5) / 4;
    ctx->ref_def_hashtable = (void**) malloc(ctx->ref_def_hashtable_size * sizeof(void*));
    if(ctx->ref_def_hashtable == NULL) {
        MD_LOG("malloc() failed.");
        goto abort;
    }
    memset(ctx->ref_def_hashtable, 0, ctx->ref_def_hashtable_size * sizeof(void*));

    /* Each member of ctx->ref_def_hashtable[] can be:
     *  -- NULL,
     *  -- pointer to the MD_REF_DEF in ctx->ref_defs[], or
     *  -- pointer to a MD_REF_DEF_LIST, which holds multiple pointers to
     *     such MD_REF_DEFs.
     */
    for(i = 0; i < ctx->n_ref_defs; i++) {
        MD_REF_DEF* def = &ctx->ref_defs[i];
        void* bucket;
        MD_REF_DEF_LIST* list;

        def->hash = md_link_label_hash(def->label, def->label_size);
        bucket = ctx->ref_def_hashtable[def->hash % ctx->ref_def_hashtable_size];

        if(bucket == NULL) {
            /* The bucket is empty. Make it just point to the def. */
            ctx->ref_def_hashtable[def->hash % ctx->ref_def_hashtable_size] = def;
            continue;
        }

        if(ctx->ref_defs <= (MD_REF_DEF*) bucket  &&  (MD_REF_DEF*) bucket < ctx->ref_defs + ctx->n_ref_defs) {
            /* The bucket already contains one ref. def. Lets see whether it
             * is the same label (ref. def. duplicate) or different one
             * (hash conflict). */
            MD_REF_DEF* old_def = (MD_REF_DEF*) bucket;

            if(md_link_label_cmp(def->label, def->label_size, old_def->label, old_def->label_size) == 0) {
                /* Duplicate label: Ignore this ref. def. */
                continue;
            }

            /* Make the bucket complex, i.e. able to hold more ref. defs. */
            list = (MD_REF_DEF_LIST*) malloc(sizeof(MD_REF_DEF_LIST) + 2 * sizeof(MD_REF_DEF*));
            if(list == NULL) {
                MD_LOG("malloc() failed.");
                goto abort;
            }
            list->ref_defs[0] = old_def;
            list->ref_defs[1] = def;
            list->n_ref_defs = 2;
            list->alloc_ref_defs = 2;
            ctx->ref_def_hashtable[def->hash % ctx->ref_def_hashtable_size] = list;
            continue;
        }

        /* Append the def to the complex bucket list.
         *
         * Note in this case we ignore potential duplicates to avoid expensive
         * iterating over the complex bucket. Below, we revisit all the complex
         * buckets and handle it more cheaply after the complex bucket contents
         * is sorted. */
        list = (MD_REF_DEF_LIST*) bucket;
        if(list->n_ref_defs >= list->alloc_ref_defs) {
            int alloc_ref_defs = list->alloc_ref_defs + list->alloc_ref_defs / 2;
            MD_REF_DEF_LIST* list_tmp = (MD_REF_DEF_LIST*) realloc(list,
                        sizeof(MD_REF_DEF_LIST) + alloc_ref_defs * sizeof(MD_REF_DEF*));
            if(list_tmp == NULL) {
                MD_LOG("realloc() failed.");
                goto abort;
            }
            list = list_tmp;
            list->alloc_ref_defs = alloc_ref_defs;
            ctx->ref_def_hashtable[def->hash % ctx->ref_def_hashtable_size] = list;
        }

        list->ref_defs[list->n_ref_defs] = def;
        list->n_ref_defs++;
    }

    /* Sort the complex buckets so we can use bsearch() with them. */
    for(i = 0; i < ctx->ref_def_hashtable_size; i++) {
        void* bucket = ctx->ref_def_hashtable[i];
        MD_REF_DEF_LIST* list;

        if(bucket == NULL)
            continue;
        if(ctx->ref_defs <= (MD_REF_DEF*) bucket  &&  (MD_REF_DEF*) bucket < ctx->ref_defs + ctx->n_ref_defs)
            continue;

        list = (MD_REF_DEF_LIST*) bucket;
        qsort(list->ref_defs, list->n_ref_defs, sizeof(MD_REF_DEF*), md_ref_def_cmp_for_sort);

        /* Disable all duplicates in the complex bucket by forcing all such
         * records to point to the 1st such ref. def. I.e. no matter which
         * record is found during the lookup, it will always point to the right
         * ref. def. in ctx->ref_defs[]. */
        for(j = 1; j < list->n_ref_defs; j++) {
            if(md_ref_def_cmp(&list->ref_defs[j-1], &list->ref_defs[j]) == 0)
                list->ref_defs[j] = list->ref_defs[j-1];
        }
    }

    return 0;

abort:
    return -1;
}

static void
md_free_ref_def_hashtable(MD_CTX* ctx)
{
    if(ctx->ref_def_hashtable != NULL) {
        int i;

        for(i = 0; i < ctx->ref_def_hashtable_size; i++) {
            void* bucket = ctx->ref_def_hashtable[i];
            if(bucket == NULL)
                continue;
            if(ctx->ref_defs <= (MD_REF_DEF*) bucket  &&  (MD_REF_DEF*) bucket < ctx->ref_defs + ctx->n_ref_defs)
                continue;
            free(bucket);
        }

        free(ctx->ref_def_hashtable);
    }
}

static const MD_REF_DEF*
md_lookup_ref_def(MD_CTX* ctx, const CHAR* label, SZ label_size)
{
    unsigned hash;
    void* bucket;

    if(ctx->ref_def_hashtable_size == 0)
        return NULL;

    hash = md_link_label_hash(label, label_size);
    bucket = ctx->ref_def_hashtable[hash % ctx->ref_def_hashtable_size];

    if(bucket == NULL) {
        return NULL;
    } else if(ctx->ref_defs <= (MD_REF_DEF*) bucket  &&  (MD_REF_DEF*) bucket < ctx->ref_defs + ctx->n_ref_defs) {
        const MD_REF_DEF* def = (MD_REF_DEF*) bucket;

        if(md_link_label_cmp(def->label, def->label_size, label, label_size) == 0)
            return def;
        else
            return NULL;
    } else {
        MD_REF_DEF_LIST* list = (MD_REF_DEF_LIST*) bucket;
        MD_REF_DEF key_buf;
        const MD_REF_DEF* key = &key_buf;
        const MD_REF_DEF** ret;

        key_buf.label = (CHAR*) label;
        key_buf.label_size = label_size;
        key_buf.hash = md_link_label_hash(key_buf.label, key_buf.label_size);

        ret = (const MD_REF_DEF**) bsearch(&key, list->ref_defs,
                    list->n_ref_defs, sizeof(MD_REF_DEF*), md_ref_def_cmp);
        if(ret != NULL)
            return *ret;
        else
            return NULL;
    }
}


/***************************
 ***  Recognizing Links  ***
 ***************************/

/* Note this code is partially shared between processing inlines and blocks
 * as reference definitions and links share some helper parser functions.
 */

typedef struct MD_LINK_ATTR_tag MD_LINK_ATTR;
struct MD_LINK_ATTR_tag {
    OFF dest_beg;
    OFF dest_end;

    CHAR* title;
    SZ title_size;
    int title_needs_free;
};


static int
md_is_link_label(MD_CTX* ctx, const MD_LINE* lines, MD_SIZE n_lines, OFF beg,
                 OFF* p_end, MD_SIZE* p_beg_line_index, MD_SIZE* p_end_line_index,
                 OFF* p_contents_beg, OFF* p_contents_end)
{
    OFF off = beg;
    OFF contents_beg = 0;
    OFF contents_end = 0;
    MD_SIZE line_index = 0;
    int len = 0;

    *p_beg_line_index = 0;

    if(CH(off) != _T('['))
        return FALSE;
    off++;

    while(1) {
        OFF line_end = lines[line_index].end;

        while(off < line_end) {
            if(CH(off) == _T('\\')  &&  off+1 < ctx->size  &&  (ISPUNCT(off+1) || ISNEWLINE(off+1))) {
                if(contents_end == 0) {
                    contents_beg = off;
                    *p_beg_line_index = line_index;
                }
                contents_end = off + 2;
                off += 2;
            } else if(CH(off) == _T('[')) {
                return FALSE;
            } else if(CH(off) == _T(']')) {
                if(contents_beg < contents_end) {
                    /* Success. */
                    *p_contents_beg = contents_beg;
                    *p_contents_end = contents_end;
                    *p_end = off+1;
                    *p_end_line_index = line_index;
                    return TRUE;
                } else {
                    /* Link label must have some non-whitespace contents. */
                    return FALSE;
                }
            } else {
                unsigned codepoint;
                SZ char_size;

                codepoint = md_decode_unicode(ctx->text, off, ctx->size, &char_size);
                if(!ISUNICODEWHITESPACE_(codepoint)) {
                    if(contents_end == 0) {
                        contents_beg = off;
                        *p_beg_line_index = line_index;
                    }
                    contents_end = off + char_size;
                }

                off += char_size;
            }

            len++;
            if(len > 999)
                return FALSE;
        }

        line_index++;
        len++;
        if(line_index < n_lines)
            off = lines[line_index].beg;
        else
            break;
    }

    return FALSE;
}

static int
md_is_link_destination_A(MD_CTX* ctx, OFF beg, OFF max_end, OFF* p_end,
                         OFF* p_contents_beg, OFF* p_contents_end)
{
    OFF off = beg;

    if(off >= max_end  ||  CH(off) != _T('<'))
        return FALSE;
    off++;

    while(off < max_end) {
        if(CH(off) == _T('\\')  &&  off+1 < max_end  &&  ISPUNCT(off+1)) {
            off += 2;
            continue;
        }

        if(ISNEWLINE(off)  ||  CH(off) == _T('<'))
            return FALSE;

        if(CH(off) == _T('>')) {
            /* Success. */
            *p_contents_beg = beg+1;
            *p_contents_end = off;
            *p_end = off+1;
            return TRUE;
        }

        off++;
    }

    return FALSE;
}

static int
md_is_link_destination_B(MD_CTX* ctx, OFF beg, OFF max_end, OFF* p_end,
                         OFF* p_contents_beg, OFF* p_contents_end)
{
    OFF off = beg;
    int parenthesis_level = 0;

    while(off < max_end) {
        if(CH(off) == _T('\\')  &&  off+1 < max_end  &&  ISPUNCT(off+1)) {
            off += 2;
            continue;
        }

        if(ISWHITESPACE(off) || ISCNTRL(off))
            break;

        /* Link destination may include balanced pairs of unescaped '(' ')'.
         * Note we limit the maximal nesting level by 32 to protect us from
         * https://github.com/jgm/cmark/issues/214 */
        if(CH(off) == _T('(')) {
            parenthesis_level++;
            if(parenthesis_level > 32)
                return FALSE;
        } else if(CH(off) == _T(')')) {
            if(parenthesis_level == 0)
                break;
            parenthesis_level--;
        }

        off++;
    }

    if(parenthesis_level != 0  ||  off == beg)
        return FALSE;

    /* Success. */
    *p_contents_beg = beg;
    *p_contents_end = off;
    *p_end = off;
    return TRUE;
}

static inline int
md_is_link_destination(MD_CTX* ctx, OFF beg, OFF max_end, OFF* p_end,
                       OFF* p_contents_beg, OFF* p_contents_end)
{
    if(CH(beg) == _T('<'))
        return md_is_link_destination_A(ctx, beg, max_end, p_end, p_contents_beg, p_contents_end);
    else
        return md_is_link_destination_B(ctx, beg, max_end, p_end, p_contents_beg, p_contents_end);
}

static int
md_is_link_title(MD_CTX* ctx, const MD_LINE* lines, MD_SIZE n_lines, OFF beg,
                 OFF* p_end, MD_SIZE* p_beg_line_index, MD_SIZE* p_end_line_index,
                 OFF* p_contents_beg, OFF* p_contents_end)
{
    OFF off = beg;
    CHAR closer_char;
    MD_SIZE line_index = 0;

    /* White space with up to one line break. */
    while(off < lines[line_index].end  &&  ISWHITESPACE(off))
        off++;
    if(off >= lines[line_index].end) {
        line_index++;
        if(line_index >= n_lines)
            return FALSE;
        off = lines[line_index].beg;
    }
    if(off == beg)
        return FALSE;

    *p_beg_line_index = line_index;

    /* First char determines how to detect end of it. */
    switch(CH(off)) {
        case _T('"'):   closer_char = _T('"'); break;
        case _T('\''):  closer_char = _T('\''); break;
        case _T('('):   closer_char = _T(')'); break;
        default:        return FALSE;
    }
    off++;

    *p_contents_beg = off;

    while(line_index < n_lines) {
        OFF line_end = lines[line_index].end;

        while(off < line_end) {
            if(CH(off) == _T('\\')  &&  off+1 < ctx->size  &&  (ISPUNCT(off+1) || ISNEWLINE(off+1))) {
                off++;
            } else if(CH(off) == closer_char) {
                /* Success. */
                *p_contents_end = off;
                *p_end = off+1;
                *p_end_line_index = line_index;
                return TRUE;
            } else if(closer_char == _T(')')  &&  CH(off) == _T('(')) {
                /* ()-style title cannot contain (unescaped '(')) */
                return FALSE;
            }

            off++;
        }

        line_index++;
    }

    return FALSE;
}

/* Returns 0 if it is not a reference definition.
 *
 * Returns N > 0 if it is a reference definition. N then corresponds to the
 * number of lines forming it). In this case the definition is stored for
 * resolving any links referring to it.
 *
 * Returns -1 in case of an error (out of memory).
 */
static int
md_is_link_reference_definition(MD_CTX* ctx, const MD_LINE* lines, MD_SIZE n_lines)
{
    OFF label_contents_beg;
    OFF label_contents_end;
    MD_SIZE label_contents_line_index;
    int label_is_multiline = FALSE;
    OFF dest_contents_beg;
    OFF dest_contents_end;
    OFF title_contents_beg;
    OFF title_contents_end;
    MD_SIZE title_contents_line_index;
    int title_is_multiline = FALSE;
    OFF off;
    MD_SIZE line_index = 0;
    MD_SIZE tmp_line_index;
    MD_REF_DEF* def = NULL;
    int ret = 0;

    /* Link label. */
    if(!md_is_link_label(ctx, lines, n_lines, lines[0].beg,
                &off, &label_contents_line_index, &line_index,
                &label_contents_beg, &label_contents_end))
        return FALSE;
    label_is_multiline = (label_contents_line_index != line_index);

    /* Colon. */
    if(off >= lines[line_index].end  ||  CH(off) != _T(':'))
        return FALSE;
    off++;

    /* Optional white space with up to one line break. */
    while(off < lines[line_index].end  &&  ISWHITESPACE(off))
        off++;
    if(off >= lines[line_index].end) {
        line_index++;
        if(line_index >= n_lines)
            return FALSE;
        off = lines[line_index].beg;
    }

    /* Link destination. */
    if(!md_is_link_destination(ctx, off, lines[line_index].end,
                &off, &dest_contents_beg, &dest_contents_end))
        return FALSE;

    /* (Optional) title. Note we interpret it as an title only if nothing
     * more follows on its last line. */
    if(md_is_link_title(ctx, lines + line_index, n_lines - line_index, off,
                &off, &title_contents_line_index, &tmp_line_index,
                &title_contents_beg, &title_contents_end)
        &&  off >= lines[line_index + tmp_line_index].end)
    {
        title_is_multiline = (tmp_line_index != title_contents_line_index);
        title_contents_line_index += line_index;
        line_index += tmp_line_index;
    } else {
        /* Not a title. */
        title_is_multiline = FALSE;
        title_contents_beg = off;
        title_contents_end = off;
        title_contents_line_index = 0;
    }

    /* Nothing more can follow on the last line. */
    if(off < lines[line_index].end)
        return FALSE;

    /* So, it _is_ a reference definition. Remember it. */
    if(ctx->n_ref_defs >= ctx->alloc_ref_defs) {
        MD_REF_DEF* new_defs;

        ctx->alloc_ref_defs = (ctx->alloc_ref_defs > 0
                ? ctx->alloc_ref_defs + ctx->alloc_ref_defs / 2
                : 16);
        new_defs = (MD_REF_DEF*) realloc(ctx->ref_defs, ctx->alloc_ref_defs * sizeof(MD_REF_DEF));
        if(new_defs == NULL) {
            MD_LOG("realloc() failed.");
            goto abort;
        }

        ctx->ref_defs = new_defs;
    }
    def = &ctx->ref_defs[ctx->n_ref_defs];
    memset(def, 0, sizeof(MD_REF_DEF));

    if(label_is_multiline) {
        MD_CHECK(md_merge_lines_alloc(ctx, label_contents_beg, label_contents_end,
                    lines + label_contents_line_index, n_lines - label_contents_line_index,
                    _T(' '), &def->label, &def->label_size));
        def->label_needs_free = TRUE;
    } else {
        def->label = (CHAR*) STR(label_contents_beg);
        def->label_size = label_contents_end - label_contents_beg;
    }

    if(title_is_multiline) {
        MD_CHECK(md_merge_lines_alloc(ctx, title_contents_beg, title_contents_end,
                    lines + title_contents_line_index, n_lines - title_contents_line_index,
                    _T('\n'), &def->title, &def->title_size));
        def->title_needs_free = TRUE;
    } else {
        def->title = (CHAR*) STR(title_contents_beg);
        def->title_size = title_contents_end - title_contents_beg;
    }

    def->dest_beg = dest_contents_beg;
    def->dest_end = dest_contents_end;

    /* Success. */
    ctx->n_ref_defs++;
    return line_index + 1;

abort:
    /* Failure. */
    if(def != NULL  &&  def->label_needs_free)
        free(def->label);
    if(def != NULL  &&  def->title_needs_free)
        free(def->title);
    return ret;
}

static int
md_is_link_reference(MD_CTX* ctx, const MD_LINE* lines, MD_SIZE n_lines,
                     OFF beg, OFF end, MD_LINK_ATTR* attr)
{
    const MD_REF_DEF* def;
    const MD_LINE* beg_line;
    int is_multiline;
    CHAR* label;
    SZ label_size;
    int ret = FALSE;

    MD_ASSERT(CH(beg) == _T('[') || CH(beg) == _T('!'));
    MD_ASSERT(CH(end-1) == _T(']'));

    if(ctx->max_ref_def_output == 0)
        return FALSE;

    beg += (CH(beg) == _T('!') ? 2 : 1);
    end--;

    /* Find lines corresponding to the beg and end positions. */
    beg_line = md_lookup_line(beg, lines, n_lines, NULL);
    is_multiline = (end > beg_line->end);

    if(is_multiline) {
        MD_CHECK(md_merge_lines_alloc(ctx, beg, end, beg_line,
                 (int)(n_lines - (beg_line - lines)), _T(' '), &label, &label_size));
    } else {
        label = (CHAR*) STR(beg);
        label_size = end - beg;
    }

    def = md_lookup_ref_def(ctx, label, label_size);
    if(def != NULL) {
        attr->dest_beg = def->dest_beg;
        attr->dest_end = def->dest_end;
        attr->title = def->title;
        attr->title_size = def->title_size;
        attr->title_needs_free = FALSE;
    }

    if(is_multiline)
        free(label);

    if(def != NULL) {
        /* See https://github.com/mity/md4c/issues/238 */
        MD_SIZE output_size_estimation = def->label_size + def->title_size + def->dest_end - def->dest_beg;
        if(output_size_estimation < ctx->max_ref_def_output) {
            ctx->max_ref_def_output -= output_size_estimation;
            ret = TRUE;
        } else {
            MD_LOG("Too many link reference definition instantiations.");
            ctx->max_ref_def_output = 0;
        }
    }

abort:
    return ret;
}

static int
md_is_inline_link_spec(MD_CTX* ctx, const MD_LINE* lines, MD_SIZE n_lines,
                       OFF beg, OFF* p_end, MD_LINK_ATTR* attr)
{
    MD_SIZE line_index = 0;
    MD_SIZE tmp_line_index;
    OFF title_contents_beg;
    OFF title_contents_end;
    MD_SIZE title_contents_line_index;
    int title_is_multiline;
    OFF off = beg;
    int ret = FALSE;

    md_lookup_line(off, lines, n_lines, &line_index);

    MD_ASSERT(CH(off) == _T('('));
    off++;

    /* Optional white space with up to one line break. */
    while(off < lines[line_index].end  &&  ISWHITESPACE(off))
        off++;
    if(off >= lines[line_index].end  &&  (off >= ctx->size  ||  ISNEWLINE(off))) {
        line_index++;
        if(line_index >= n_lines)
            return FALSE;
        off = lines[line_index].beg;
    }

    /* Link destination may be omitted, but only when not also having a title. */
    if(off < ctx->size  &&  CH(off) == _T(')')) {
        attr->dest_beg = off;
        attr->dest_end = off;
        attr->title = NULL;
        attr->title_size = 0;
        attr->title_needs_free = FALSE;
        off++;
        *p_end = off;
        return TRUE;
    }

    /* Link destination. */
    if(!md_is_link_destination(ctx, off, lines[line_index].end,
                        &off, &attr->dest_beg, &attr->dest_end))
        return FALSE;

    /* (Optional) title. */
    if(md_is_link_title(ctx, lines + line_index, n_lines - line_index, off,
                &off, &title_contents_line_index, &tmp_line_index,
                &title_contents_beg, &title_contents_end))
    {
        title_is_multiline = (tmp_line_index != title_contents_line_index);
        title_contents_line_index += line_index;
        line_index += tmp_line_index;
    } else {
        /* Not a title. */
        title_is_multiline = FALSE;
        title_contents_beg = off;
        title_contents_end = off;
        title_contents_line_index = 0;
    }

    /* Optional whitespace followed with final ')'. */
    while(off < lines[line_index].end  &&  ISWHITESPACE(off))
        off++;
    if(off >= lines[line_index].end) {
        line_index++;
        if(line_index >= n_lines)
            return FALSE;
        off = lines[line_index].beg;
    }
    if(CH(off) != _T(')'))
        goto abort;
    off++;

    if(title_contents_beg >= title_contents_end) {
        attr->title = NULL;
        attr->title_size = 0;
        attr->title_needs_free = FALSE;
    } else if(!title_is_multiline) {
        attr->title = (CHAR*) STR(title_contents_beg);
        attr->title_size = title_contents_end - title_contents_beg;
        attr->title_needs_free = FALSE;
    } else {
        MD_CHECK(md_merge_lines_alloc(ctx, title_contents_beg, title_contents_end,
                    lines + title_contents_line_index, n_lines - title_contents_line_index,
                    _T('\n'), &attr->title, &attr->title_size));
        attr->title_needs_free = TRUE;
    }

    *p_end = off;
    ret = TRUE;

abort:
    return ret;
}

static void
md_free_ref_defs(MD_CTX* ctx)
{
    int i;

    for(i = 0; i < ctx->n_ref_defs; i++) {
        MD_REF_DEF* def = &ctx->ref_defs[i];

        if(def->label_needs_free)
            free(def->label);
        if(def->title_needs_free)
            free(def->title);
    }

    free(ctx->ref_defs);
}


/******************************************
 ***  Processing Inlines (a.k.a Spans)  ***
 ******************************************/

/* We process inlines in few phases:
 *
 * (1) We go through the block text and collect all significant characters
 *     which may start/end a span or some other significant position into
 *     ctx->marks[]. Core of this is what md_collect_marks() does.
 *
 *     We also do some very brief preliminary context-less analysis, whether
 *     it might be opener or closer (e.g. of an emphasis span).
 *
 *     This speeds the other steps as we do not need to re-iterate over all
 *     characters anymore.
 *
 * (2) We analyze each potential mark types, in order by their precedence.
 *
 *     In each md_analyze_XXX() function, we re-iterate list of the marks,
 *     skipping already resolved regions (in preceding precedences) and try to
 *     resolve them.
 *
 * (2.1) For trivial marks, which are single (e.g. HTML entity), we just mark
 *       them as resolved.
 *
 * (2.2) For range-type marks, we analyze whether the mark could be closer
 *       and, if yes, whether there is some preceding opener it could satisfy.
 *
 *       If not we check whether it could be really an opener and if yes, we
 *       remember it so subsequent closers may resolve it.
 *
 * (3) Finally, when all marks were analyzed, we render the block contents
 *     by calling MD_RENDERER::text() callback, interrupting by ::enter_span()
 *     or ::close_span() whenever we reach a resolved mark.
 */


/* The mark structure.
 *
 * '\\': Maybe escape sequence.
 * '\0': NULL char.
 *  '*': Maybe (strong) emphasis start/end.
 *  '_': Maybe (strong) emphasis start/end.
 *  '~': Maybe strikethrough start/end (needs MD_FLAG_STRIKETHROUGH).
 *  '`': Maybe code span start/end.
 *  '&': Maybe start of entity.
 *  ';': Maybe end of entity.
 *  '<': Maybe start of raw HTML or autolink.
 *  '>': Maybe end of raw HTML or autolink.
 *  '[': Maybe start of link label or link text.
 *  '!': Equivalent of '[' for image.
 *  ']': Maybe end of link label or link text.
 *  '@': Maybe permissive e-mail auto-link (needs MD_FLAG_PERMISSIVEEMAILAUTOLINKS).
 *  ':': Maybe permissive URL auto-link (needs MD_FLAG_PERMISSIVEURLAUTOLINKS).
 *  '.': Maybe permissive WWW auto-link (needs MD_FLAG_PERMISSIVEWWWAUTOLINKS).
 *  'D': Dummy mark, it reserves a space for splitting a previous mark
 *       (e.g. emphasis) or to make more space for storing some special data
 *       related to the preceding mark (e.g. link).
 *
 * Note that not all instances of these chars in the text imply creation of the
 * structure. Only those which have (or may have, after we see more context)
 * the special meaning.
 *
 * (Keep this struct as small as possible to fit as much of them into CPU
 * cache line.)
 */
struct MD_MARK_tag {
    union {
        struct {
            OFF beg;
            OFF end;
        };
        void* pointer; // Dummy marks can sometimes store a pointer
    };

    /* For unresolved openers, 'next' may be used to form a stack of
     * unresolved open openers.
     *
     * When resolved with MD_MARK_OPENER/CLOSER flag, next/prev is index of the
     * respective closer/opener.
     */
    int prev;
    int next;
    CHAR ch;
    unsigned char flags;
};

/* Mark flags (these apply to ALL mark types). */
#define MD_MARK_POTENTIAL_OPENER            0x01  /* Maybe opener. */
#define MD_MARK_POTENTIAL_CLOSER            0x02  /* Maybe closer. */
#define MD_MARK_OPENER                      0x04  /* Definitely opener. */
#define MD_MARK_CLOSER                      0x08  /* Definitely closer. */
#define MD_MARK_RESOLVED                    0x10  /* Resolved in any definite way. */

/* Mark flags specific for various mark types (so they can share bits). */
#define MD_MARK_EMPH_OC                     0x20  /* Opener/closer mixed candidate. Helper for the "rule of 3". */
#define MD_MARK_EMPH_MOD3_0                 0x40
#define MD_MARK_EMPH_MOD3_1                 0x80
#define MD_MARK_EMPH_MOD3_2                 (0x40 | 0x80)
#define MD_MARK_EMPH_MOD3_MASK              (0x40 | 0x80)
#define MD_MARK_AUTOLINK                    0x20  /* Distinguisher for '<', '>'. */
#define MD_MARK_AUTOLINK_MISSING_MAILTO     0x40
#define MD_MARK_VALIDPERMISSIVEAUTOLINK     0x20  /* For permissive autolinks. */
#define MD_MARK_HASNESTEDBRACKETS           0x20  /* For '[' to rule out invalid link labels early */

static MD_MARKSTACK*
md_emph_stack(MD_CTX* ctx, MD_CHAR ch, unsigned flags)
{
    MD_MARKSTACK* stack;

    switch(ch) {
        case '*':   stack = &ASTERISK_OPENERS_oo_mod3_0; break;
        case '_':   stack = &UNDERSCORE_OPENERS_oo_mod3_0; break;
        default:    MD_UNREACHABLE();
    }

    if(flags & MD_MARK_EMPH_OC)
        stack += 3;

    switch(flags & MD_MARK_EMPH_MOD3_MASK) {
        case MD_MARK_EMPH_MOD3_0:   stack += 0; break;
        case MD_MARK_EMPH_MOD3_1:   stack += 1; break;
        case MD_MARK_EMPH_MOD3_2:   stack += 2; break;
        default:                    MD_UNREACHABLE();
    }

    return stack;
}

static MD_MARKSTACK*
md_opener_stack(MD_CTX* ctx, int mark_index)
{
    MD_MARK* mark = &ctx->marks[mark_index];

    switch(mark->ch) {
        case _T('*'):
        case _T('_'):   return md_emph_stack(ctx, mark->ch, mark->flags);

        case _T('~'):   return (mark->end - mark->beg == 1) ? &TILDE_OPENERS_1 : &TILDE_OPENERS_2;

        case _T('!'):
        case _T('['):   return &BRACKET_OPENERS;

        default:        MD_UNREACHABLE();
    }
}

static MD_MARK*
md_add_mark(MD_CTX* ctx)
{
    if(ctx->n_marks >= ctx->alloc_marks) {
        MD_MARK* new_marks;

        ctx->alloc_marks = (ctx->alloc_marks > 0
                ? ctx->alloc_marks + ctx->alloc_marks / 2
                : 64);
        new_marks = (MD_MARK*) realloc(ctx->marks, ctx->alloc_marks * sizeof(MD_MARK));
        if(new_marks == NULL) {
            MD_LOG("realloc() failed.");
            return NULL;
        }

        ctx->marks = new_marks;
    }

    return &ctx->marks[ctx->n_marks++];
}

#define ADD_MARK_()                                                     \
        do {                                                            \
            mark = md_add_mark(ctx);                                    \
            if(mark == NULL) {                                          \
                ret = -1;                                               \
                goto abort;                                             \
            }                                                           \
        } while(0)

#define ADD_MARK(ch_, beg_, end_, flags_)                               \
        do {                                                            \
            ADD_MARK_();                                                \
            mark->beg = (beg_);                                         \
            mark->end = (end_);                                         \
            mark->prev = -1;                                            \
            mark->next = -1;                                            \
            mark->ch = (char)(ch_);                                     \
            mark->flags = (flags_);                                     \
        } while(0)


static inline void
md_mark_stack_push(MD_CTX* ctx, MD_MARKSTACK* stack, int mark_index)
{
    ctx->marks[mark_index].next = stack->top;
    stack->top = mark_index;
}

static inline int
md_mark_stack_pop(MD_CTX* ctx, MD_MARKSTACK* stack)
{
    int top = stack->top;
    if(top >= 0)
        stack->top = ctx->marks[top].next;
    return top;
}

/* Sometimes, we need to store a pointer into the mark. It can only happen
 * for dummy marks. */
static inline void
md_mark_store_ptr(MD_CTX* ctx, int mark_index, void* ptr)
{
    MD_ASSERT(ctx->marks[mark_index].ch == 'D');
    ctx->marks[mark_index].pointer = ptr;
}

static inline void*
md_mark_get_ptr(MD_CTX* ctx, int mark_index)
{
    MD_ASSERT(ctx->marks[mark_index].ch == 'D');
    return ctx->marks[mark_index].pointer;
}

static inline void
md_resolve_range(MD_CTX* ctx, int opener_index, int closer_index)
{
    MD_MARK* opener = &ctx->marks[opener_index];
    MD_MARK* closer = &ctx->marks[closer_index];

    /* Interconnect opener and closer and mark both as resolved. */
    opener->next = closer_index;
    closer->prev = opener_index;

    opener->flags |= MD_MARK_OPENER | MD_MARK_RESOLVED;
    closer->flags |= MD_MARK_CLOSER | MD_MARK_RESOLVED;
}

/* Pop all opener records in the activated chains after the given mark.
 * This makes sure, we have no crossing ranges. */
static void
md_pop_openers(MD_CTX* ctx, int opener_index)
{
    int i;

    for(i = 0; i < (int) SIZEOF_ARRAY(ctx->opener_stacks); i++) {
        MD_MARKSTACK* stack = &ctx->opener_stacks[i];
        while(stack->top >= opener_index)
            md_mark_stack_pop(ctx, stack);
    }
}

static void
md_disable_marks(MD_CTX* ctx, int mark_index0, int mark_index1)
{
    int i;

    for(i = mark_index0; i < mark_index1; i++) {
        ctx->marks[i].ch = 'D';
        ctx->marks[i].flags &= ~MD_MARK_RESOLVED;
    }
}

static void
md_build_mark_char_map(MD_CTX* ctx)
{
    memset(ctx->mark_char_map, 0, sizeof(ctx->mark_char_map));

    ctx->mark_char_map['\\'] = 1;
    ctx->mark_char_map['*'] = 1;
    ctx->mark_char_map['_'] = 1;
    ctx->mark_char_map['`'] = 1;
    ctx->mark_char_map['&'] = 1;
    ctx->mark_char_map[';'] = 1;
    ctx->mark_char_map['<'] = 1;
    ctx->mark_char_map['>'] = 1;
    ctx->mark_char_map['['] = 1;
    ctx->mark_char_map['!'] = 1;
    ctx->mark_char_map[']'] = 1;
    ctx->mark_char_map['\0'] = 1;

    if(ctx->parser.flags & MD_FLAG_STRIKETHROUGH)
        ctx->mark_char_map['~'] = 1;

    if(ctx->parser.flags & MD_FLAG_LATEXMATHSPANS)
        ctx->mark_char_map['$'] = 1;

    if(ctx->parser.flags & MD_FLAG_PERMISSIVEEMAILAUTOLINKS)
        ctx->mark_char_map['@'] = 1;

    if(ctx->parser.flags & MD_FLAG_PERMISSIVEURLAUTOLINKS)
        ctx->mark_char_map[':'] = 1;

    if(ctx->parser.flags & MD_FLAG_PERMISSIVEWWWAUTOLINKS)
        ctx->mark_char_map['.'] = 1;

    if((ctx->parser.flags & MD_FLAG_TABLES) || (ctx->parser.flags & MD_FLAG_WIKILINKS))
        ctx->mark_char_map['|'] = 1;

    if(ctx->parser.flags & MD_FLAG_COLLAPSEWHITESPACE) {
        int i;

        for(i = 0; i < (int) sizeof(ctx->mark_char_map); i++) {
            if(ISWHITESPACE_(i))
                ctx->mark_char_map[i] = 1;
        }
    }
}

static int
md_is_code_span(MD_CTX* ctx, const MD_LINE* lines, MD_SIZE n_lines, OFF beg,
                MD_MARK* opener, MD_MARK* closer,
                OFF last_potential_closers[CODESPAN_MARK_MAXLEN],
                int* p_reached_paragraph_end)
{
    OFF opener_beg = beg;
    OFF opener_end;
    OFF closer_beg;
    OFF closer_end;
    SZ mark_len;
    OFF line_end;
    int has_space_after_opener = FALSE;
    int has_eol_after_opener = FALSE;
    int has_space_before_closer = FALSE;
    int has_eol_before_closer = FALSE;
    int has_only_space = TRUE;
    MD_SIZE line_index = 0;

    line_end = lines[0].end;
    opener_end = opener_beg;
    while(opener_end < line_end  &&  CH(opener_end) == _T('`'))
        opener_end++;
    has_space_after_opener = (opener_end < line_end && CH(opener_end) == _T(' '));
    has_eol_after_opener = (opener_end == line_end);

    /* The caller needs to know end of the opening mark even if we fail. */
    opener->end = opener_end;

    mark_len = opener_end - opener_beg;
    if(mark_len > CODESPAN_MARK_MAXLEN)
        return FALSE;

    /* Check whether we already know there is no closer of this length.
     * If so, re-scan does no sense. This fixes issue #59. */
    if(last_potential_closers[mark_len-1] >= lines[n_lines-1].end  ||
       (*p_reached_paragraph_end  &&  last_potential_closers[mark_len-1] < opener_end))
        return FALSE;

    closer_beg = opener_end;
    closer_end = opener_end;

    /* Find closer mark. */
    while(TRUE) {
        while(closer_beg < line_end  &&  CH(closer_beg) != _T('`')) {
            if(CH(closer_beg) != _T(' '))
                has_only_space = FALSE;
            closer_beg++;
        }
        closer_end = closer_beg;
        while(closer_end < line_end  &&  CH(closer_end) == _T('`'))
            closer_end++;

        if(closer_end - closer_beg == mark_len) {
            /* Success. */
            has_space_before_closer = (closer_beg > lines[line_index].beg && CH(closer_beg-1) == _T(' '));
            has_eol_before_closer = (closer_beg == lines[line_index].beg);
            break;
        }

        if(closer_end - closer_beg > 0) {
            /* We have found a back-tick which is not part of the closer. */
            has_only_space = FALSE;

            /* But if we eventually fail, remember it as a potential closer
             * of its own length for future attempts. This mitigates needs for
             * rescans. */
            if(closer_end - closer_beg < CODESPAN_MARK_MAXLEN) {
                if(closer_beg > last_potential_closers[closer_end - closer_beg - 1])
                    last_potential_closers[closer_end - closer_beg - 1] = closer_beg;
            }
        }

        if(closer_end >= line_end) {
            line_index++;
            if(line_index >= n_lines) {
                /* Reached end of the paragraph and still nothing. */
                *p_reached_paragraph_end = TRUE;
                return FALSE;
            }
            /* Try on the next line. */
            line_end = lines[line_index].end;
            closer_beg = lines[line_index].beg;
        } else {
            closer_beg = closer_end;
        }
    }

    /* If there is a space or a new line both after and before the opener
     * (and if the code span is not made of spaces only), consume one initial
     * and one trailing space as part of the marks. */
    if(!has_only_space  &&
       (has_space_after_opener || has_eol_after_opener)  &&
       (has_space_before_closer || has_eol_before_closer))
    {
        if(has_space_after_opener)
            opener_end++;
        else
            opener_end = lines[1].beg;

        if(has_space_before_closer)
            closer_beg--;
        else {
            /* Go back to the end of prev line */
            closer_beg = lines[line_index-1].end;
            /* But restore any trailing whitespace */
            while(closer_beg < ctx->size  &&  ISBLANK(closer_beg))
                closer_beg++;
        }
    }

    opener->ch = _T('`');
    opener->beg = opener_beg;
    opener->end = opener_end;
    opener->flags = MD_MARK_POTENTIAL_OPENER;
    closer->ch = _T('`');
    closer->beg = closer_beg;
    closer->end = closer_end;
    closer->flags = MD_MARK_POTENTIAL_CLOSER;
    return TRUE;
}

static int
md_is_autolink_uri(MD_CTX* ctx, OFF beg, OFF max_end, OFF* p_end)
{
    OFF off = beg+1;

    MD_ASSERT(CH(beg) == _T('<'));

    /* Check for scheme. */
    if(off >= max_end  ||  !ISASCII(off))
        return FALSE;
    off++;
    while(1) {
        if(off >= max_end)
            return FALSE;
        if(off - beg > 32)
            return FALSE;
        if(CH(off) == _T(':')  &&  off - beg >= 3)
            break;
        if(!ISALNUM(off) && CH(off) != _T('+') && CH(off) != _T('-') && CH(off) != _T('.'))
            return FALSE;
        off++;
    }

    /* Check the path after the scheme. */
    while(off < max_end  &&  CH(off) != _T('>')) {
        if(ISWHITESPACE(off) || ISCNTRL(off) || CH(off) == _T('<'))
            return FALSE;
        off++;
    }

    if(off >= max_end)
        return FALSE;

    MD_ASSERT(CH(off) == _T('>'));
    *p_end = off+1;
    return TRUE;
}

static int
md_is_autolink_email(MD_CTX* ctx, OFF beg, OFF max_end, OFF* p_end)
{
    OFF off = beg + 1;
    int label_len;

    MD_ASSERT(CH(beg) == _T('<'));

    /* The code should correspond to this regexp:
            /^[a-zA-Z0-9.!#$%&'*+\/=?^_`{|}~-]+
            @[a-zA-Z0-9](?:[a-zA-Z0-9-]{0,61}[a-zA-Z0-9])?
            (?:\.[a-zA-Z0-9](?:[a-zA-Z0-9-]{0,61}[a-zA-Z0-9])?)*$/
     */

    /* Username (before '@'). */
    while(off < max_end  &&  (ISALNUM(off) || ISANYOF(off, _T(".!#$%&'*+/=?^_`{|}~-"))))
        off++;
    if(off <= beg+1)
        return FALSE;

    /* '@' */
    if(off >= max_end  ||  CH(off) != _T('@'))
        return FALSE;
    off++;

    /* Labels delimited with '.'; each label is sequence of 1 - 63 alnum
     * characters or '-', but '-' is not allowed as first or last char. */
    label_len = 0;
    while(off < max_end) {
        if(ISALNUM(off))
            label_len++;
        else if(CH(off) == _T('-')  &&  label_len > 0)
            label_len++;
        else if(CH(off) == _T('.')  &&  label_len > 0  &&  CH(off-1) != _T('-'))
            label_len = 0;
        else
            break;

        if(label_len > 63)
            return FALSE;

        off++;
    }

    if(label_len <= 0  || off >= max_end  ||  CH(off) != _T('>') ||  CH(off-1) == _T('-'))
        return FALSE;

    *p_end = off+1;
    return TRUE;
}

static int
md_is_autolink(MD_CTX* ctx, OFF beg, OFF max_end, OFF* p_end, int* p_missing_mailto)
{
    if(md_is_autolink_uri(ctx, beg, max_end, p_end)) {
        *p_missing_mailto = FALSE;
        return TRUE;
    }

    if(md_is_autolink_email(ctx, beg, max_end, p_end)) {
        *p_missing_mailto = TRUE;
        return TRUE;
    }

    return FALSE;
}

static int
md_collect_marks(MD_CTX* ctx, const MD_LINE* lines, MD_SIZE n_lines, int table_mode)
{
    MD_SIZE line_index;
    int ret = 0;
    MD_MARK* mark;
    OFF codespan_last_potential_closers[CODESPAN_MARK_MAXLEN] = { 0 };
    int codespan_scanned_till_paragraph_end = FALSE;

    for(line_index = 0; line_index < n_lines; line_index++) {
        const MD_LINE* line = &lines[line_index];
        OFF off = line->beg;

        while(TRUE) {
            CHAR ch;

#ifdef MD4C_USE_UTF16
    /* For UTF-16, mark_char_map[] covers only ASCII. */
    #define IS_MARK_CHAR(off)   ((CH(off) < SIZEOF_ARRAY(ctx->mark_char_map))  &&  \
                                (ctx->mark_char_map[(unsigned char) CH(off)]))
#else
    /* For 8-bit encodings, mark_char_map[] covers all 256 elements. */
    #define IS_MARK_CHAR(off)   (ctx->mark_char_map[(unsigned char) CH(off)])
#endif

            /* Optimization: Use some loop unrolling. */
            while(off + 3 < line->end  &&  !IS_MARK_CHAR(off+0)  &&  !IS_MARK_CHAR(off+1)
                                       &&  !IS_MARK_CHAR(off+2)  &&  !IS_MARK_CHAR(off+3))
                off += 4;
            while(off < line->end  &&  !IS_MARK_CHAR(off+0))
                off++;

            if(off >= line->end)
                break;

            ch = CH(off);

            /* A backslash escape.
             * It can go beyond line->end as it may involve escaped new
             * line to form a hard break. */
            if(ch == _T('\\')  &&  off+1 < ctx->size  &&  (ISPUNCT(off+1) || ISNEWLINE(off+1))) {
                /* Hard-break cannot be on the last line of the block. */
                if(!ISNEWLINE(off+1)  ||  line_index+1 < n_lines)
                    ADD_MARK(ch, off, off+2, MD_MARK_RESOLVED);
                off += 2;
                continue;
            }

            /* A potential (string) emphasis start/end. */
            if(ch == _T('*')  ||  ch == _T('_')) {
                OFF tmp = off+1;
                int left_level;     /* What precedes: 0 = whitespace; 1 = punctuation; 2 = other char. */
                int right_level;    /* What follows: 0 = whitespace; 1 = punctuation; 2 = other char. */

                while(tmp < line->end  &&  CH(tmp) == ch)
                    tmp++;

                if(off == line->beg  ||  ISUNICODEWHITESPACEBEFORE(off))
                    left_level = 0;
                else if(ISUNICODEPUNCTBEFORE(off))
                    left_level = 1;
                else
                    left_level = 2;

                if(tmp == line->end  ||  ISUNICODEWHITESPACE(tmp))
                    right_level = 0;
                else if(ISUNICODEPUNCT(tmp))
                    right_level = 1;
                else
                    right_level = 2;

                /* Intra-word underscore doesn't have special meaning. */
                if(ch == _T('_')  &&  left_level == 2  &&  right_level == 2) {
                    left_level = 0;
                    right_level = 0;
                }

                if(left_level != 0  ||  right_level != 0) {
                    unsigned flags = 0;

                    if(left_level > 0  &&  left_level >= right_level)
                        flags |= MD_MARK_POTENTIAL_CLOSER;
                    if(right_level > 0  &&  right_level >= left_level)
                        flags |= MD_MARK_POTENTIAL_OPENER;
                    if(flags == (MD_MARK_POTENTIAL_OPENER | MD_MARK_POTENTIAL_CLOSER))
                        flags |= MD_MARK_EMPH_OC;

                    /* For "the rule of three" we need to remember the original
                     * size of the mark (modulo three), before we potentially
                     * split the mark when being later resolved partially by some
                     * shorter closer. */
                    switch((tmp - off) % 3) {
                        case 0: flags |= MD_MARK_EMPH_MOD3_0; break;
                        case 1: flags |= MD_MARK_EMPH_MOD3_1; break;
                        case 2: flags |= MD_MARK_EMPH_MOD3_2; break;
                    }

                    ADD_MARK(ch, off, tmp, flags);

                    /* During resolving, multiple asterisks may have to be
                     * split into independent span start/ends. Consider e.g.
                     * "**foo* bar*". Therefore we push also some empty dummy
                     * marks to have enough space for that. */
                    off++;
                    while(off < tmp) {
                        ADD_MARK('D', off, off, 0);
                        off++;
                    }
                    continue;
                }

                off = tmp;
                continue;
            }

            /* A potential code span start/end. */
            if(ch == _T('`')) {
                MD_MARK opener;
                MD_MARK closer;
                int is_code_span;

                is_code_span = md_is_code_span(ctx, line, n_lines - line_index, off,
                            &opener, &closer, codespan_last_potential_closers,
                            &codespan_scanned_till_paragraph_end);
                if(is_code_span) {
                    ADD_MARK(opener.ch, opener.beg, opener.end, opener.flags);
                    ADD_MARK(closer.ch, closer.beg, closer.end, closer.flags);
                    md_resolve_range(ctx, ctx->n_marks-2, ctx->n_marks-1);
                    off = closer.end;

                    /* Advance the current line accordingly. */
                    if(off > line->end)
                        line = md_lookup_line(off, lines, n_lines, &line_index);
                    continue;
                }

                off = opener.end;
                continue;
            }

            /* A potential entity start. */
            if(ch == _T('&')) {
                ADD_MARK(ch, off, off+1, MD_MARK_POTENTIAL_OPENER);
                off++;
                continue;
            }

            /* A potential entity end. */
            if(ch == _T(';')) {
                /* We surely cannot be entity unless the previous mark is '&'. */
                if(ctx->n_marks > 0  &&  ctx->marks[ctx->n_marks-1].ch == _T('&'))
                    ADD_MARK(ch, off, off+1, MD_MARK_POTENTIAL_CLOSER);

                off++;
                continue;
            }

            /* A potential autolink or raw HTML start/end. */
            if(ch == _T('<')) {
                int is_autolink;
                OFF autolink_end;
                int missing_mailto;

                if(!(ctx->parser.flags & MD_FLAG_NOHTMLSPANS)) {
                    int is_html;
                    OFF html_end;

                    /* Given the nature of the raw HTML, we have to recognize
                     * it here. Doing so later in md_analyze_lt_gt() could
                     * open can of worms of quadratic complexity. */
                    is_html = md_is_html_any(ctx, line, n_lines - line_index, off,
                                    lines[n_lines-1].end, &html_end);
                    if(is_html) {
                        ADD_MARK(_T('<'), off, off, MD_MARK_OPENER | MD_MARK_RESOLVED);
                        ADD_MARK(_T('>'), html_end, html_end, MD_MARK_CLOSER | MD_MARK_RESOLVED);
                        ctx->marks[ctx->n_marks-2].next = ctx->n_marks-1;
                        ctx->marks[ctx->n_marks-1].prev = ctx->n_marks-2;
                        off = html_end;

                        /* Advance the current line accordingly. */
                        if(off > line->end)
                            line = md_lookup_line(off, lines, n_lines, &line_index);
                        continue;
                    }
                }

                is_autolink = md_is_autolink(ctx, off, lines[n_lines-1].end,
                                    &autolink_end, &missing_mailto);
                if(is_autolink) {
                    unsigned flags = MD_MARK_RESOLVED | MD_MARK_AUTOLINK;
                    if(missing_mailto)
                        flags |= MD_MARK_AUTOLINK_MISSING_MAILTO;

                    ADD_MARK(_T('<'), off, off+1, MD_MARK_OPENER | flags);
                    ADD_MARK(_T('>'), autolink_end-1, autolink_end, MD_MARK_CLOSER | flags);
                    ctx->marks[ctx->n_marks-2].next = ctx->n_marks-1;
                    ctx->marks[ctx->n_marks-1].prev = ctx->n_marks-2;
                    off = autolink_end;
                    continue;
                }

                off++;
                continue;
            }

            /* A potential link or its part. */
            if(ch == _T('[')  ||  (ch == _T('!') && off+1 < line->end && CH(off+1) == _T('['))) {
                OFF tmp = (ch == _T('[') ? off+1 : off+2);
                ADD_MARK(ch, off, tmp, MD_MARK_POTENTIAL_OPENER);
                off = tmp;
                /* Two dummies to make enough place for data we need if it is
                 * a link. */
                ADD_MARK('D', off, off, 0);
                ADD_MARK('D', off, off, 0);
                continue;
            }
            if(ch == _T(']')) {
                ADD_MARK(ch, off, off+1, MD_MARK_POTENTIAL_CLOSER);
                off++;
                continue;
            }

            /* A potential permissive e-mail autolink. */
            if(ch == _T('@')) {
                if(line->beg + 1 <= off  &&  ISALNUM(off-1)  &&
                    off + 3 < line->end  &&  ISALNUM(off+1))
                {
                    ADD_MARK(ch, off, off+1, MD_MARK_POTENTIAL_OPENER);
                    /* Push a dummy as a reserve for a closer. */
                    ADD_MARK('D', line->beg, line->end, 0);
                }

                off++;
                continue;
            }

            /* A potential permissive URL autolink. */
            if(ch == _T(':')) {
                static const struct {
                    const CHAR* scheme;
                    SZ scheme_size;
                    const CHAR* suffix;
                    SZ suffix_size;
                } scheme_map[] = {
                    /* In the order from the most frequently used, arguably. */
                    { _T("http"), 4,    _T("//"), 2 },
                    { _T("https"), 5,   _T("//"), 2 },
                    { _T("ftp"), 3,     _T("//"), 2 }
                };
                int scheme_index;

                for(scheme_index = 0; scheme_index < (int) SIZEOF_ARRAY(scheme_map); scheme_index++) {
                    const CHAR* scheme = scheme_map[scheme_index].scheme;
                    const SZ scheme_size = scheme_map[scheme_index].scheme_size;
                    const CHAR* suffix = scheme_map[scheme_index].suffix;
                    const SZ suffix_size = scheme_map[scheme_index].suffix_size;

                    if(line->beg + scheme_size <= off  &&  md_ascii_eq(STR(off-scheme_size), scheme, scheme_size)  &&
                        off + 1 + suffix_size < line->end  &&  md_ascii_eq(STR(off+1), suffix, suffix_size))
                    {
                        ADD_MARK(ch, off-scheme_size, off+1+suffix_size, MD_MARK_POTENTIAL_OPENER);
                        /* Push a dummy as a reserve for a closer. */
                        ADD_MARK('D', line->beg, line->end, 0);
                        off += 1 + suffix_size;
                        break;
                    }
                }

                off++;
                continue;
            }

            /* A potential permissive WWW autolink. */
            if(ch == _T('.')) {
                if(line->beg + 3 <= off  &&  md_ascii_eq(STR(off-3), _T("www"), 3)  &&
                   (off-3 == line->beg || ISUNICODEWHITESPACEBEFORE(off-3) || ISUNICODEPUNCTBEFORE(off-3)))
                {
                    ADD_MARK(ch, off-3, off+1, MD_MARK_POTENTIAL_OPENER);
                    /* Push a dummy as a reserve for a closer. */
                    ADD_MARK('D', line->beg, line->end, 0);
                    off++;
                    continue;
                }

                off++;
                continue;
            }

            /* A potential table cell boundary or wiki link label delimiter. */
            if((table_mode || ctx->parser.flags & MD_FLAG_WIKILINKS) && ch == _T('|')) {
                ADD_MARK(ch, off, off+1, 0);
                off++;
                continue;
            }

            /* A potential strikethrough/equation start/end. */
            if(ch == _T('$') || ch == _T('~')) {
                OFF tmp = off+1;

                while(tmp < line->end && CH(tmp) == ch)
                    tmp++;

                if(tmp - off <= 2) {
                    unsigned flags = MD_MARK_POTENTIAL_OPENER | MD_MARK_POTENTIAL_CLOSER;

                    if(off > line->beg  &&  !ISUNICODEWHITESPACEBEFORE(off)  &&  !ISUNICODEPUNCTBEFORE(off))
                        flags &= ~MD_MARK_POTENTIAL_OPENER;
                    if(tmp < line->end  &&  !ISUNICODEWHITESPACE(tmp)  &&  !ISUNICODEPUNCT(tmp))
                        flags &= ~MD_MARK_POTENTIAL_CLOSER;
                    if(flags != 0)
                        ADD_MARK(ch, off, tmp, flags);
                }

                off = tmp;
                continue;
            }

            /* Turn non-trivial whitespace into single space. */
            if(ISWHITESPACE_(ch)) {
                OFF tmp = off+1;

                while(tmp < line->end  &&  ISWHITESPACE(tmp))
                    tmp++;

                if(tmp - off > 1  ||  ch != _T(' '))
                    ADD_MARK(ch, off, tmp, MD_MARK_RESOLVED);

                off = tmp;
                continue;
            }

            /* NULL character. */
            if(ch == _T('\0')) {
                ADD_MARK(ch, off, off+1, MD_MARK_RESOLVED);
                off++;
                continue;
            }

            off++;
        }
    }

    /* Add a dummy mark at the end of the mark vector to simplify
     * process_inlines(). */
    ADD_MARK(127, ctx->size, ctx->size, MD_MARK_RESOLVED);

abort:
    return ret;
}

static void
md_analyze_bracket(MD_CTX* ctx, int mark_index)
{
    /* We cannot really resolve links here as for that we would need
     * more context. E.g. a following pair of brackets (reference link),
     * or enclosing pair of brackets (if the inner is the link, the outer
     * one cannot be.)
     *
     * Therefore we here only construct a list of '[' ']' pairs ordered by
     * position of the closer. This allows us to analyze what is or is not
     * link in the right order, from inside to outside in case of nested
     * brackets.
     *
     * The resolving itself is deferred to md_resolve_links().
     */

    MD_MARK* mark = &ctx->marks[mark_index];

    if(mark->flags & MD_MARK_POTENTIAL_OPENER) {
        if(BRACKET_OPENERS.top >= 0)
            ctx->marks[BRACKET_OPENERS.top].flags |= MD_MARK_HASNESTEDBRACKETS;

        md_mark_stack_push(ctx, &BRACKET_OPENERS, mark_index);
        return;
    }

    if(BRACKET_OPENERS.top >= 0) {
        int opener_index = md_mark_stack_pop(ctx, &BRACKET_OPENERS);
        MD_MARK* opener = &ctx->marks[opener_index];

        /* Interconnect the opener and closer. */
        opener->next = mark_index;
        mark->prev = opener_index;

        /* Add the pair into a list of potential links for md_resolve_links().
         * Note we misuse opener->prev for this as opener->next points to its
         * closer. */
        if(ctx->unresolved_link_tail >= 0)
            ctx->marks[ctx->unresolved_link_tail].prev = opener_index;
        else
            ctx->unresolved_link_head = opener_index;
        ctx->unresolved_link_tail = opener_index;
        opener->prev = -1;
    }
}

/* Forward declaration. */
static void md_analyze_link_contents(MD_CTX* ctx, const MD_LINE* lines, MD_SIZE n_lines,
                                     int mark_beg, int mark_end);

static int
md_resolve_links(MD_CTX* ctx, const MD_LINE* lines, MD_SIZE n_lines)
{
    int opener_index = ctx->unresolved_link_head;
    OFF last_link_beg = 0;
    OFF last_link_end = 0;
    OFF last_img_beg = 0;
    OFF last_img_end = 0;

    while(opener_index >= 0) {
        MD_MARK* opener = &ctx->marks[opener_index];
        int closer_index = opener->next;
        MD_MARK* closer = &ctx->marks[closer_index];
        int next_index = opener->prev;
        MD_MARK* next_opener;
        MD_MARK* next_closer;
        MD_LINK_ATTR attr;
        int is_link = FALSE;

        if(next_index >= 0) {
            next_opener = &ctx->marks[next_index];
            next_closer = &ctx->marks[next_opener->next];
        } else {
            next_opener = NULL;
            next_closer = NULL;
        }

        /* If nested ("[ [ ] ]"), we need to make sure that:
         *   - The outer does not end inside of (...) belonging to the inner.
         *   - The outer cannot be link if the inner is link (i.e. not image).
         *
         * (Note we here analyze from inner to outer as the marks are ordered
         * by closer->beg.)
         */
        if((opener->beg < last_link_beg  &&  closer->end < last_link_end)  ||
           (opener->beg < last_img_beg  &&  closer->end < last_img_end)  ||
           (opener->beg < last_link_end  &&  opener->ch == '['))
        {
            opener_index = next_index;
            continue;
        }

        /* Recognize and resolve wiki links.
         * Wiki-links maybe '[[destination]]' or '[[destination|label]]'.
         */
        if ((ctx->parser.flags & MD_FLAG_WIKILINKS) &&
            (opener->end - opener->beg == 1) &&         /* not image */
            next_opener != NULL &&                      /* double '[' opener */
            next_opener->ch == '[' &&
            (next_opener->beg == opener->beg - 1) &&
            (next_opener->end - next_opener->beg == 1) &&
            next_closer != NULL &&                      /* double ']' closer */
            next_closer->ch == ']' &&
            (next_closer->beg == closer->beg + 1) &&
            (next_closer->end - next_closer->beg == 1))
        {
            MD_MARK* delim = NULL;
            int delim_index;
            OFF dest_beg, dest_end;

            is_link = TRUE;

            /* We don't allow destination to be longer than 100 characters.
             * Lets scan to see whether there is '|'. (If not then the whole
             * wiki-link has to be below the 100 characters.) */
            delim_index = opener_index + 1;
            while(delim_index < closer_index) {
                MD_MARK* m = &ctx->marks[delim_index];
                if(m->ch == '|') {
                    delim = m;
                    break;
                }
                if(m->ch != 'D') {
                    if(m->beg - opener->end > 100)
                        break;
                    if(m->ch != 'D'  &&  (m->flags & MD_MARK_OPENER))
                        delim_index = m->next;
                }
                delim_index++;
            }

            dest_beg = opener->end;
            dest_end = (delim != NULL) ? delim->beg : closer->beg;
            if(dest_end - dest_beg == 0 || dest_end - dest_beg > 100)
                is_link = FALSE;

            /* There may not be any new line in the destination. */
            if(is_link) {
                OFF off;
                for(off = dest_beg; off < dest_end; off++) {
                    if(ISNEWLINE(off)) {
                        is_link = FALSE;
                        break;
                    }
                }
            }

            if(is_link) {
                md_pop_openers(ctx, opener_index);

                if(delim != NULL) {
                    if(delim->end < closer->beg) {
                        md_disable_marks(ctx, delim_index+1, delim_index);
                        delim->flags |= MD_MARK_RESOLVED;
                        opener->end = delim->beg;
                    } else {
                        /* The pipe is just before the closer: [[foo|]] */
                        md_disable_marks(ctx, opener_index+1, closer_index);
                        closer->beg = delim->beg;
                    }
                }

                opener->beg = next_opener->beg;
                opener->next = closer_index;
                opener->flags |= MD_MARK_OPENER | MD_MARK_RESOLVED;

                closer->end = next_closer->end;
                closer->prev = opener_index;
                closer->flags |= MD_MARK_CLOSER | MD_MARK_RESOLVED;

                last_link_beg = opener->beg;
                last_link_end = closer->end;

                if(delim != NULL)
                    md_analyze_link_contents(ctx, lines, n_lines, delim_index+1, closer_index);

                opener_index = next_opener->prev;
                continue;
            }
        }

        if(next_opener != NULL  &&  next_opener->beg == closer->end) {
            if(next_closer->beg > closer->end + 1) {
                /* Might be full reference link. */
                if(!(next_opener->flags & MD_MARK_HASNESTEDBRACKETS))
                    is_link = md_is_link_reference(ctx, lines, n_lines, next_opener->beg, next_closer->end, &attr);
            } else {
                /* Might be shortcut reference link. */
                if(!(opener->flags & MD_MARK_HASNESTEDBRACKETS))
                    is_link = md_is_link_reference(ctx, lines, n_lines, opener->beg, closer->end, &attr);
            }

            if(is_link < 0)
                return -1;

            if(is_link) {
                /* Eat the 2nd "[...]". */
                closer->end = next_closer->end;

                /* Do not analyze the label as a standalone link in the next
                 * iteration. */
                next_index = ctx->marks[next_index].prev;
            }
        } else {
            if(closer->end < ctx->size  &&  CH(closer->end) == _T('(')) {
                /* Might be inline link. */
                OFF inline_link_end = UINT_MAX;
                int following_mark_index = closer_index + 1;

                is_link = md_is_inline_link_spec(ctx, lines, n_lines, closer->end, &inline_link_end, &attr);
                if(is_link < 0)
                    return -1;

                /* Check the closing ')' is not inside an already resolved range
                 * (i.e. a range with a higher priority), e.g. a code span. */
                if(is_link) {
                    while(following_mark_index < ctx->n_marks) {
                        MD_MARK* mark = &ctx->marks[following_mark_index];

                        if(mark->beg >= inline_link_end)
                            break;
                        if((mark->flags & (MD_MARK_OPENER | MD_MARK_RESOLVED)) == (MD_MARK_OPENER | MD_MARK_RESOLVED)) {
                            if(ctx->marks[mark->next].beg >= inline_link_end) {
                                /* Cancel the link status. */
                                if(attr.title_needs_free)
                                    free(attr.title);
                                is_link = FALSE;
                                break;
                            }

                            following_mark_index = mark->next + 1;
                        } else {
                            following_mark_index++;
                        }
                    }
                }

                if(is_link) {
                    /* Eat the "(...)" */
                    closer->end = inline_link_end;
                    md_disable_marks(ctx, closer_index+1, following_mark_index);
                }
            }

            if(!is_link) {
                /* Might be collapsed reference link. */
                if(!(opener->flags & MD_MARK_HASNESTEDBRACKETS))
                    is_link = md_is_link_reference(ctx, lines, n_lines, opener->beg, closer->end, &attr);
                if(is_link < 0)
                    return -1;
            }
        }

        if(is_link) {
            /* Resolve the brackets as a link. */
            opener->flags |= MD_MARK_OPENER | MD_MARK_RESOLVED;
            closer->flags |= MD_MARK_CLOSER | MD_MARK_RESOLVED;

            /* If it is a link, we store the destination and title in the two
             * dummy marks after the opener. */
            MD_ASSERT(ctx->marks[opener_index+1].ch == 'D');
            ctx->marks[opener_index+1].beg = attr.dest_beg;
            ctx->marks[opener_index+1].end = attr.dest_end;

            MD_ASSERT(ctx->marks[opener_index+2].ch == 'D');
            md_mark_store_ptr(ctx, opener_index+2, attr.title);
            /* The title might or might not have been allocated for us. */
            if(attr.title_needs_free)
                md_mark_stack_push(ctx, &ctx->ptr_stack, opener_index+2);
            ctx->marks[opener_index+2].prev = attr.title_size;

            if(opener->ch == '[') {
                last_link_beg = opener->beg;
                last_link_end = closer->end;
            } else {
                last_img_beg = opener->beg;
                last_img_end = closer->end;
            }

            md_analyze_link_contents(ctx, lines, n_lines, opener_index+1, closer_index);

            /* If the link text is formed by nothing but permissive autolink,
             * suppress the autolink.
             * See https://github.com/mity/md4c/issues/152 for more info. */
            if(ctx->parser.flags & MD_FLAG_PERMISSIVEAUTOLINKS) {
                MD_MARK* first_nested;
                MD_MARK* last_nested;

                first_nested = opener + 1;
                while(first_nested->ch == _T('D')  &&  first_nested < closer)
                    first_nested++;

                last_nested = closer - 1;
                while(first_nested->ch == _T('D')  &&  last_nested > opener)
                    last_nested--;

                if((first_nested->flags & MD_MARK_RESOLVED)  &&
                   first_nested->beg == opener->end  &&
                   ISANYOF_(first_nested->ch, _T("@:."))  &&
                   first_nested->next == (last_nested - ctx->marks)  &&
                   last_nested->end == closer->beg)
                {
                    first_nested->ch = _T('D');
                    first_nested->flags &= ~MD_MARK_RESOLVED;
                    last_nested->ch = _T('D');
                    last_nested->flags &= ~MD_MARK_RESOLVED;
                }
            }
        }

        opener_index = next_index;
    }

    return 0;
}

/* Analyze whether the mark '&' starts a HTML entity.
 * If so, update its flags as well as flags of corresponding closer ';'. */
static void
md_analyze_entity(MD_CTX* ctx, int mark_index)
{
    MD_MARK* opener = &ctx->marks[mark_index];
    MD_MARK* closer;
    OFF off;

    /* Cannot be entity if there is no closer as the next mark.
     * (Any other mark between would mean strange character which cannot be
     * part of the entity.
     *
     * So we can do all the work on '&' and do not call this later for the
     * closing mark ';'.
     */
    if(mark_index + 1 >= ctx->n_marks)
        return;
    closer = &ctx->marks[mark_index+1];
    if(closer->ch != ';')
        return;

    if(md_is_entity(ctx, opener->beg, closer->end, &off)) {
        MD_ASSERT(off == closer->end);

        md_resolve_range(ctx, mark_index, mark_index+1);
        opener->end = closer->end;
    }
}

static void
md_analyze_table_cell_boundary(MD_CTX* ctx, int mark_index)
{
    MD_MARK* mark = &ctx->marks[mark_index];
    mark->flags |= MD_MARK_RESOLVED;
    mark->next = -1;

    if(ctx->table_cell_boundaries_head < 0)
        ctx->table_cell_boundaries_head = mark_index;
    else
        ctx->marks[ctx->table_cell_boundaries_tail].next = mark_index;
    ctx->table_cell_boundaries_tail = mark_index;
    ctx->n_table_cell_boundaries++;
}

/* Split a longer mark into two. The new mark takes the given count of
 * characters. May only be called if an adequate number of dummy 'D' marks
 * follows.
 */
static int
md_split_emph_mark(MD_CTX* ctx, int mark_index, SZ n)
{
    MD_MARK* mark = &ctx->marks[mark_index];
    int new_mark_index = mark_index + (mark->end - mark->beg - n);
    MD_MARK* dummy = &ctx->marks[new_mark_index];

    MD_ASSERT(mark->end - mark->beg > n);
    MD_ASSERT(dummy->ch == 'D');

    memcpy(dummy, mark, sizeof(MD_MARK));
    mark->end -= n;
    dummy->beg = mark->end;

    return new_mark_index;
}

static void
md_analyze_emph(MD_CTX* ctx, int mark_index)
{
    MD_MARK* mark = &ctx->marks[mark_index];

    /* If we can be a closer, try to resolve with the preceding opener. */
    if(mark->flags & MD_MARK_POTENTIAL_CLOSER) {
        MD_MARK* opener = NULL;
        int opener_index = 0;
        MD_MARKSTACK* opener_stacks[6];
        int i, n_opener_stacks;
        unsigned flags = mark->flags;

        n_opener_stacks = 0;

        /* Apply the rule of 3 */
        opener_stacks[n_opener_stacks++] = md_emph_stack(ctx, mark->ch, MD_MARK_EMPH_MOD3_0 | MD_MARK_EMPH_OC);
        if((flags & MD_MARK_EMPH_MOD3_MASK) != MD_MARK_EMPH_MOD3_2)
            opener_stacks[n_opener_stacks++] = md_emph_stack(ctx, mark->ch, MD_MARK_EMPH_MOD3_1 | MD_MARK_EMPH_OC);
        if((flags & MD_MARK_EMPH_MOD3_MASK) != MD_MARK_EMPH_MOD3_1)
            opener_stacks[n_opener_stacks++] = md_emph_stack(ctx, mark->ch, MD_MARK_EMPH_MOD3_2 | MD_MARK_EMPH_OC);
        opener_stacks[n_opener_stacks++] = md_emph_stack(ctx, mark->ch, MD_MARK_EMPH_MOD3_0);
        if(!(flags & MD_MARK_EMPH_OC)  ||  (flags & MD_MARK_EMPH_MOD3_MASK) != MD_MARK_EMPH_MOD3_2)
            opener_stacks[n_opener_stacks++] = md_emph_stack(ctx, mark->ch, MD_MARK_EMPH_MOD3_1);
        if(!(flags & MD_MARK_EMPH_OC)  ||  (flags & MD_MARK_EMPH_MOD3_MASK) != MD_MARK_EMPH_MOD3_1)
            opener_stacks[n_opener_stacks++] = md_emph_stack(ctx, mark->ch, MD_MARK_EMPH_MOD3_2);

        /* Opener is the most recent mark from the allowed stacks. */
        for(i = 0; i < n_opener_stacks; i++) {
            if(opener_stacks[i]->top >= 0) {
                int m_index = opener_stacks[i]->top;
                MD_MARK* m = &ctx->marks[m_index];

                if(opener == NULL  ||  m->end > opener->end) {
                    opener_index = m_index;
                    opener = m;
                }
            }
        }

        /* Resolve, if we have found matching opener. */
        if(opener != NULL) {
            SZ opener_size = opener->end - opener->beg;
            SZ closer_size = mark->end - mark->beg;
            MD_MARKSTACK* stack = md_opener_stack(ctx, opener_index);

            if(opener_size > closer_size) {
                opener_index = md_split_emph_mark(ctx, opener_index, closer_size);
                md_mark_stack_push(ctx, stack, opener_index);
            } else if(opener_size < closer_size) {
                md_split_emph_mark(ctx, mark_index, closer_size - opener_size);
            }

            md_pop_openers(ctx, opener_index);
            md_resolve_range(ctx, opener_index, mark_index);
            return;
        }
    }

    /* If we could not resolve as closer, we may be yet be an opener. */
    if(mark->flags & MD_MARK_POTENTIAL_OPENER)
        md_mark_stack_push(ctx, md_emph_stack(ctx, mark->ch, mark->flags), mark_index);
}

static void
md_analyze_tilde(MD_CTX* ctx, int mark_index)
{
    MD_MARK* mark = &ctx->marks[mark_index];
    MD_MARKSTACK* stack = md_opener_stack(ctx, mark_index);

    /* We attempt to be Github Flavored Markdown compatible here. GFM accepts
     * only tildes sequences of length 1 and 2, and the length of the opener
     * and closer has to match. */

    if((mark->flags & MD_MARK_POTENTIAL_CLOSER)  &&  stack->top >= 0) {
        int opener_index = stack->top;

        md_pop_openers(ctx, opener_index);
        md_resolve_range(ctx, opener_index, mark_index);
        return;
    }

    if(mark->flags & MD_MARK_POTENTIAL_OPENER)
        md_mark_stack_push(ctx, stack, mark_index);
}

static void
md_analyze_dollar(MD_CTX* ctx, int mark_index)
{
    MD_MARK* mark = &ctx->marks[mark_index];

    if((mark->flags & MD_MARK_POTENTIAL_CLOSER)  &&  DOLLAR_OPENERS.top >= 0) {
        /* If the potential closer has a non-matching number of $, discard */
        MD_MARK* opener = &ctx->marks[DOLLAR_OPENERS.top];
        int opener_index = DOLLAR_OPENERS.top;
        MD_MARK* closer = mark;
        int closer_index = mark_index;

        if(opener->end - opener->beg == closer->end - closer->beg) {
            /* We are the matching closer */
            md_pop_openers(ctx, opener_index);
            md_disable_marks(ctx, opener_index+1, closer_index);
            md_resolve_range(ctx, opener_index, closer_index);

            /* Discard all pending openers: Latex math span do not allow
             * nesting. */
            DOLLAR_OPENERS.top = -1;
            return;
        }
    }

    if(mark->flags & MD_MARK_POTENTIAL_OPENER)
        md_mark_stack_push(ctx, &DOLLAR_OPENERS, mark_index);
}

static MD_MARK*
md_scan_left_for_resolved_mark(MD_CTX* ctx, MD_MARK* mark_from, OFF off, MD_MARK** p_cursor)
{
    MD_MARK* mark;

    for(mark = mark_from; mark >= ctx->marks; mark--) {
        if(mark->ch == 'D'  ||  mark->beg > off)
            continue;
        if(mark->beg <= off  &&  off < mark->end  &&  (mark->flags & MD_MARK_RESOLVED)) {
            if(p_cursor != NULL)
                *p_cursor = mark;
            return mark;
        }
        if(mark->end <= off)
            break;
    }

    if(p_cursor != NULL)
        *p_cursor = mark;
    return NULL;
}

static MD_MARK*
md_scan_right_for_resolved_mark(MD_CTX* ctx, MD_MARK* mark_from, OFF off, MD_MARK** p_cursor)
{
    MD_MARK* mark;

    for(mark = mark_from; mark < ctx->marks + ctx->n_marks; mark++) {
        if(mark->ch == 'D'  ||  mark->end <= off)
            continue;
        if(mark->beg <= off  &&  off < mark->end  &&  (mark->flags & MD_MARK_RESOLVED)) {
            if(p_cursor != NULL)
                *p_cursor = mark;
            return mark;
        }
        if(mark->beg > off)
            break;
    }

    if(p_cursor != NULL)
        *p_cursor = mark;
    return NULL;
}

static void
md_analyze_permissive_autolink(MD_CTX* ctx, int mark_index)
{
    static const struct {
        const MD_CHAR start_char;
        const MD_CHAR delim_char;
        const MD_CHAR* allowed_nonalnum_chars_inside;
        const MD_CHAR* allowed_nonalnum_chars_anywhere;
        int min_components;
        const MD_CHAR optional_end_char;
    } URL_MAP[] = {
        { _T('\0'), _T('.'),  _T(".-_"),      _T(""),   2, _T('\0') },    /* host, mandatory */
        { _T('/'),  _T('/'),  _T("/._"),      _T("+-"), 0, _T('/') },     /* path */
        { _T('?'),  _T('&'),  _T("&.-+_=()"), _T(""),   1, _T('\0') },    /* query */
        { _T('#'),  _T('\0'), _T(".-+_") ,    _T(""),   1, _T('\0') }     /* fragment */
    };

    MD_MARK* opener = &ctx->marks[mark_index];
    MD_MARK* closer = &ctx->marks[mark_index + 1];  /* The dummy. */
    OFF line_beg = closer->beg;     /* md_collect_mark() set this for us */
    OFF line_end = closer->end;     /* ditto */
    OFF beg = opener->beg;
    OFF end = opener->end;
    MD_MARK* left_cursor = opener;
    int left_boundary_ok = FALSE;
    MD_MARK* right_cursor = opener;
    int right_boundary_ok = FALSE;
    unsigned i;

    MD_ASSERT(closer->ch == 'D');

    if(opener->ch == '@') {
        MD_ASSERT(CH(opener->beg) == _T('@'));

        /* Scan backwards for the user name (before '@'). */
        while(beg > line_beg) {
            if(ISALNUM(beg-1))
                beg--;
            else if(beg >= line_beg+2  &&  ISALNUM(beg-2)  &&
                        ISANYOF(beg-1, _T(".-_+"))  &&
                        md_scan_left_for_resolved_mark(ctx, left_cursor, beg-1, &left_cursor) == NULL  &&
                        ISALNUM(beg))
                beg--;
            else
                break;
        }
        if(beg == opener->beg)      /* empty user name */
            return;
    }

    /* Verify there's line boundary, whitespace, allowed punctuation or
     * resolved emphasis mark just before the suspected autolink. */
    if(beg == line_beg  ||  ISUNICODEWHITESPACEBEFORE(beg)  ||  ISANYOF(beg-1, _T("({["))) {
        left_boundary_ok = TRUE;
    } else if(ISANYOF(beg-1, _T("*_~"))) {
        MD_MARK* left_mark;

        left_mark = md_scan_left_for_resolved_mark(ctx, left_cursor, beg-1, &left_cursor);
        if(left_mark != NULL  &&  (left_mark->flags & MD_MARK_OPENER))
            left_boundary_ok = TRUE;
    }
    if(!left_boundary_ok)
        return;

    for(i = 0; i < SIZEOF_ARRAY(URL_MAP); i++) {
        int n_components = 0;
        int n_open_brackets = 0;
        int component_len = 0;

        if(URL_MAP[i].start_char != _T('\0')) {
            if(end >= line_end  ||  CH(end) != URL_MAP[i].start_char)
                continue;
            if(URL_MAP[i].min_components > 0  &&  (end+1 >= line_end  ||  !ISALNUM(end+1)))
                continue;
            end++;
        }

        while(end < line_end) {
            if(ISALNUM(end)  ||  ISANYOF(end, URL_MAP[i].allowed_nonalnum_chars_anywhere)) {
                if(n_components == 0)
                    n_components++;
                component_len++;
                end++;
            } else if(component_len > 0  &&  CH(end) == URL_MAP[i].delim_char  &&  end+1 < line_end  &&
                      (ISALNUM(end+1)  ||  ISANYOF(end+1, URL_MAP[i].allowed_nonalnum_chars_anywhere))) {
                n_components++;
                component_len = 0;
                end++;
            } else if(ISANYOF(end, URL_MAP[i].allowed_nonalnum_chars_inside)  &&
                      md_scan_right_for_resolved_mark(ctx, right_cursor, end, &right_cursor) == NULL  &&
                      ((end > line_beg && (ISALNUM(end-1) || CH(end-1) == _T(')')))  ||  CH(end) == _T('('))  &&
                      ((end+1 < line_end && (ISALNUM(end+1) || CH(end+1) == _T('(')))  ||  CH(end) == _T(')')))
            {
                /* brackets have to be balanced. */
                if(CH(end) == _T('(')) {
                    n_open_brackets++;
                } else if(CH(end) == _T(')')) {
                    if(n_open_brackets <= 0)
                        break;
                    n_open_brackets--;
                }

                component_len++;
                end++;
            } else {
                break;
            }
        }

        if(end < line_end  &&  URL_MAP[i].optional_end_char != _T('\0')  &&
                CH(end) == URL_MAP[i].optional_end_char)
            end++;

        if(n_components < URL_MAP[i].min_components  ||  n_open_brackets != 0)
            return;

        if(opener->ch == '@')   /* E-mail autolinks wants only the host. */
            break;
    }

    /* Verify there's line boundary, whitespace, allowed punctuation or
     * resolved emphasis mark just after the suspected autolink. */
    if(end == line_end  ||  ISUNICODEWHITESPACE(end)  ||  ISANYOF(end, _T(")}].!?,;"))) {
        right_boundary_ok = TRUE;
    } else {
        MD_MARK* right_mark;

        right_mark = md_scan_right_for_resolved_mark(ctx, right_cursor, end, &right_cursor);
        if(right_mark != NULL  &&  (right_mark->flags & MD_MARK_CLOSER))
            right_boundary_ok = TRUE;
    }
    if(!right_boundary_ok)
        return;

    /* Success, we are an autolink. */
    opener->beg = beg;
    opener->end = beg;
    closer->beg = end;
    closer->end = end;
    closer->ch = opener->ch;
    md_resolve_range(ctx, mark_index, mark_index + 1);
}

#define MD_ANALYZE_NOSKIP_EMPH  0x01

static inline void
md_analyze_marks(MD_CTX* ctx, const MD_LINE* lines, MD_SIZE n_lines,
                 int mark_beg, int mark_end, const CHAR* mark_chars, unsigned flags)
{
    int i = mark_beg;
    OFF last_end = lines[0].beg;

    MD_UNUSED(lines);
    MD_UNUSED(n_lines);

    while(i < mark_end) {
        MD_MARK* mark = &ctx->marks[i];

        /* Skip resolved spans. */
        if(mark->flags & MD_MARK_RESOLVED) {
            if((mark->flags & MD_MARK_OPENER)  &&
               !((flags & MD_ANALYZE_NOSKIP_EMPH) && ISANYOF_(mark->ch, _T("*_~"))))
            {
                MD_ASSERT(i < mark->next);
                i = mark->next + 1;
            } else {
                i++;
            }
            continue;
        }

        /* Skip marks we do not want to deal with. */
        if(!ISANYOF_(mark->ch, mark_chars)) {
            i++;
            continue;
        }

        /* The resolving in previous step could have expanded a mark. */
        if(mark->beg < last_end) {
            i++;
            continue;
        }

        /* Analyze the mark. */
        switch(mark->ch) {
            case '[':   /* Pass through. */
            case '!':   /* Pass through. */
            case ']':   md_analyze_bracket(ctx, i); break;
            case '&':   md_analyze_entity(ctx, i); break;
            case '|':   md_analyze_table_cell_boundary(ctx, i); break;
            case '_':   /* Pass through. */
            case '*':   md_analyze_emph(ctx, i); break;
            case '~':   md_analyze_tilde(ctx, i); break;
            case '$':   md_analyze_dollar(ctx, i); break;
            case '.':   /* Pass through. */
            case ':':   /* Pass through. */
            case '@':   md_analyze_permissive_autolink(ctx, i); break;
        }

        if(mark->flags & MD_MARK_RESOLVED) {
            if(mark->flags & MD_MARK_OPENER)
                last_end = ctx->marks[mark->next].end;
            else
                last_end = mark->end;
        }

        i++;
    }
}

/* Analyze marks (build ctx->marks). */
static int
md_analyze_inlines(MD_CTX* ctx, const MD_LINE* lines, MD_SIZE n_lines, int table_mode)
{
    int ret;

    /* Reset the previously collected stack of marks. */
    ctx->n_marks = 0;

    /* Collect all marks. */
    MD_CHECK(md_collect_marks(ctx, lines, n_lines, table_mode));

    /* (1) Links. */
    md_analyze_marks(ctx, lines, n_lines, 0, ctx->n_marks, _T("[]!"), 0);
    MD_CHECK(md_resolve_links(ctx, lines, n_lines));
    BRACKET_OPENERS.top = -1;
    ctx->unresolved_link_head = -1;
    ctx->unresolved_link_tail = -1;

    if(table_mode) {
        /* (2) Analyze table cell boundaries. */
        MD_ASSERT(n_lines == 1);
        ctx->n_table_cell_boundaries = 0;
        md_analyze_marks(ctx, lines, n_lines, 0, ctx->n_marks, _T("|"), 0);
        return ret;
    }

    /* (3) Emphasis and strong emphasis; permissive autolinks. */
    md_analyze_link_contents(ctx, lines, n_lines, 0, ctx->n_marks);

abort:
    return ret;
}

static void
md_analyze_link_contents(MD_CTX* ctx, const MD_LINE* lines, MD_SIZE n_lines,
                         int mark_beg, int mark_end)
{
    int i;

    md_analyze_marks(ctx, lines, n_lines, mark_beg, mark_end, _T("&"), 0);
    md_analyze_marks(ctx, lines, n_lines, mark_beg, mark_end, _T("*_~$"), 0);

    if((ctx->parser.flags & MD_FLAG_PERMISSIVEAUTOLINKS) != 0) {
        /* These have to be processed last, as they may be greedy and expand
         * from their original mark. Also their implementation must be careful
         * not to cross any (previously) resolved marks when doing so. */
        md_analyze_marks(ctx, lines, n_lines, mark_beg, mark_end, _T("@:."), MD_ANALYZE_NOSKIP_EMPH);
    }

    for(i = 0; i < (int) SIZEOF_ARRAY(ctx->opener_stacks); i++)
        ctx->opener_stacks[i].top = -1;
}

static int
md_enter_leave_span_a(MD_CTX* ctx, int enter, MD_SPANTYPE type,
                      const CHAR* dest, SZ dest_size, int is_autolink,
                      const CHAR* title, SZ title_size)
{
    MD_ATTRIBUTE_BUILD href_build = { 0 };
    MD_ATTRIBUTE_BUILD title_build = { 0 };
    MD_SPAN_A_DETAIL det;
    int ret = 0;

    /* Note we here rely on fact that MD_SPAN_A_DETAIL and
     * MD_SPAN_IMG_DETAIL are binary-compatible. */
    memset(&det, 0, sizeof(MD_SPAN_A_DETAIL));
    MD_CHECK(md_build_attribute(ctx, dest, dest_size,
                    (is_autolink ? MD_BUILD_ATTR_NO_ESCAPES : 0),
                    &det.href, &href_build));
    MD_CHECK(md_build_attribute(ctx, title, title_size, 0, &det.title, &title_build));
    det.is_autolink = is_autolink;
    if(enter)
        MD_ENTER_SPAN(type, &det);
    else
        MD_LEAVE_SPAN(type, &det);

abort:
    md_free_attribute(ctx, &href_build);
    md_free_attribute(ctx, &title_build);
    return ret;
}

static int
md_enter_leave_span_wikilink(MD_CTX* ctx, int enter, const CHAR* target, SZ target_size)
{
    MD_ATTRIBUTE_BUILD target_build = { 0 };
    MD_SPAN_WIKILINK_DETAIL det;
    int ret = 0;

    memset(&det, 0, sizeof(MD_SPAN_WIKILINK_DETAIL));
    MD_CHECK(md_build_attribute(ctx, target, target_size, 0, &det.target, &target_build));

    if (enter)
        MD_ENTER_SPAN(MD_SPAN_WIKILINK, &det);
    else
        MD_LEAVE_SPAN(MD_SPAN_WIKILINK, &det);

abort:
    md_free_attribute(ctx, &target_build);
    return ret;
}


/* Render the output, accordingly to the analyzed ctx->marks. */
static int
md_process_inlines(MD_CTX* ctx, const MD_LINE* lines, MD_SIZE n_lines)
{
    MD_TEXTTYPE text_type;
    const MD_LINE* line = lines;
    MD_MARK* prev_mark = NULL;
    MD_MARK* mark;
    OFF off = lines[0].beg;
    OFF end = lines[n_lines-1].end;
    OFF tmp;
    int enforce_hardbreak = 0;
    int ret = 0;

    /* Find first resolved mark. Note there is always at least one resolved
     * mark,  the dummy last one after the end of the latest line we actually
     * never really reach. This saves us of a lot of special checks and cases
     * in this function. */
    mark = ctx->marks;
    while(!(mark->flags & MD_MARK_RESOLVED))
        mark++;

    text_type = MD_TEXT_NORMAL;

    while(1) {
        /* Process the text up to the next mark or end-of-line. */
        tmp = (line->end < mark->beg ? line->end : mark->beg);
        if(tmp > off) {
            MD_TEXT(text_type, STR(off), tmp - off);
            off = tmp;
        }

        /* If reached the mark, process it and move to next one. */
        if(off >= mark->beg) {
            switch(mark->ch) {
                case '\\':      /* Backslash escape. */
                    if(ISNEWLINE(mark->beg+1))
                        enforce_hardbreak = 1;
                    else
                        MD_TEXT(text_type, STR(mark->beg+1), 1);
                    break;

                case ' ':       /* Non-trivial space. */
                    MD_TEXT(text_type, _T(" "), 1);
                    break;

                case '`':       /* Code span. */
                    if(mark->flags & MD_MARK_OPENER) {
                        MD_ENTER_SPAN(MD_SPAN_CODE, NULL);
                        text_type = MD_TEXT_CODE;
                    } else {
                        MD_LEAVE_SPAN(MD_SPAN_CODE, NULL);
                        text_type = MD_TEXT_NORMAL;
                    }
                    break;

                case '_':       /* Underline (or emphasis if we fall through). */
                    if(ctx->parser.flags & MD_FLAG_UNDERLINE) {
                        if(mark->flags & MD_MARK_OPENER) {
                            while(off < mark->end) {
                                MD_ENTER_SPAN(MD_SPAN_U, NULL);
                                off++;
                            }
                        } else {
                            while(off < mark->end) {
                                MD_LEAVE_SPAN(MD_SPAN_U, NULL);
                                off++;
                            }
                        }
                        break;
                    }
                    MD_FALLTHROUGH();

                case '*':       /* Emphasis, strong emphasis. */
                    if(mark->flags & MD_MARK_OPENER) {
                        if((mark->end - off) % 2) {
                            MD_ENTER_SPAN(MD_SPAN_EM, NULL);
                            off++;
                        }
                        while(off + 1 < mark->end) {
                            MD_ENTER_SPAN(MD_SPAN_STRONG, NULL);
                            off += 2;
                        }
                    } else {
                        while(off + 1 < mark->end) {
                            MD_LEAVE_SPAN(MD_SPAN_STRONG, NULL);
                            off += 2;
                        }
                        if((mark->end - off) % 2) {
                            MD_LEAVE_SPAN(MD_SPAN_EM, NULL);
                            off++;
                        }
                    }
                    break;

                case '~':
                    if(mark->flags & MD_MARK_OPENER)
                        MD_ENTER_SPAN(MD_SPAN_DEL, NULL);
                    else
                        MD_LEAVE_SPAN(MD_SPAN_DEL, NULL);
                    break;

                case '$':
                    if(mark->flags & MD_MARK_OPENER) {
                        MD_ENTER_SPAN((mark->end - off) % 2 ? MD_SPAN_LATEXMATH : MD_SPAN_LATEXMATH_DISPLAY, NULL);
                        text_type = MD_TEXT_LATEXMATH;
                    } else {
                        MD_LEAVE_SPAN((mark->end - off) % 2 ? MD_SPAN_LATEXMATH : MD_SPAN_LATEXMATH_DISPLAY, NULL);
                        text_type = MD_TEXT_NORMAL;
                    }
                    break;

                case '[':       /* Link, wiki link, image. */
                case '!':
                case ']':
                {
                    const MD_MARK* opener = (mark->ch != ']' ? mark : &ctx->marks[mark->prev]);
                    const MD_MARK* closer = &ctx->marks[opener->next];
                    const MD_MARK* dest_mark;
                    const MD_MARK* title_mark;

                    if ((opener->ch == '[' && closer->ch == ']') &&
                        opener->end - opener->beg >= 2 &&
                        closer->end - closer->beg >= 2)
                    {
                        int has_label = (opener->end - opener->beg > 2);
                        SZ target_sz;

                        if(has_label)
                            target_sz = opener->end - (opener->beg+2);
                        else
                            target_sz = closer->beg - opener->end;

                        MD_CHECK(md_enter_leave_span_wikilink(ctx, (mark->ch != ']'),
                                 has_label ? STR(opener->beg+2) : STR(opener->end),
                                 target_sz));

                        break;
                    }

                    dest_mark = opener+1;
                    MD_ASSERT(dest_mark->ch == 'D');
                    title_mark = opener+2;
                    MD_ASSERT(title_mark->ch == 'D');

                    MD_CHECK(md_enter_leave_span_a(ctx, (mark->ch != ']'),
                                (opener->ch == '!' ? MD_SPAN_IMG : MD_SPAN_A),
                                STR(dest_mark->beg), dest_mark->end - dest_mark->beg, FALSE,
                                (const CHAR*) md_mark_get_ptr(ctx, (int)(title_mark - ctx->marks)),
								title_mark->prev));

                    /* link/image closer may span multiple lines. */
                    if(mark->ch == ']') {
                        while(mark->end > line->end)
                            line++;
                    }

                    break;
                }

                case '<':
                case '>':       /* Autolink or raw HTML. */
                    if(!(mark->flags & MD_MARK_AUTOLINK)) {
                        /* Raw HTML. */
                        if(mark->flags & MD_MARK_OPENER)
                            text_type = MD_TEXT_HTML;
                        else
                            text_type = MD_TEXT_NORMAL;
                        break;
                    }
                    /* Pass through, if auto-link. */
                    MD_FALLTHROUGH();

                case '@':       /* Permissive e-mail autolink. */
                case ':':       /* Permissive URL autolink. */
                case '.':       /* Permissive WWW autolink. */
                {
                    MD_MARK* opener = ((mark->flags & MD_MARK_OPENER) ? mark : &ctx->marks[mark->prev]);
                    MD_MARK* closer = &ctx->marks[opener->next];
                    const CHAR* dest = STR(opener->end);
                    SZ dest_size = closer->beg - opener->end;

                    /* For permissive auto-links we do not know closer mark
                     * position at the time of md_collect_marks(), therefore
                     * it can be out-of-order in ctx->marks[].
                     *
                     * With this flag, we make sure that we output the closer
                     * only if we processed the opener. */
                    if(mark->flags & MD_MARK_OPENER)
                        closer->flags |= MD_MARK_VALIDPERMISSIVEAUTOLINK;

                    if(opener->ch == '@' || opener->ch == '.' ||
                        (opener->ch == '<' && (opener->flags & MD_MARK_AUTOLINK_MISSING_MAILTO)))
                    {
                        dest_size += 7;
                        MD_TEMP_BUFFER(dest_size * sizeof(CHAR));
                        memcpy(ctx->buffer,
                                (opener->ch == '.' ? _T("http://") : _T("mailto:")),
                                7 * sizeof(CHAR));
                        memcpy(ctx->buffer + 7, dest, (dest_size-7) * sizeof(CHAR));
                        dest = ctx->buffer;
                    }

                    if(closer->flags & MD_MARK_VALIDPERMISSIVEAUTOLINK)
                        MD_CHECK(md_enter_leave_span_a(ctx, (mark->flags & MD_MARK_OPENER),
                                    MD_SPAN_A, dest, dest_size, TRUE, NULL, 0));
                    break;
                }

                case '&':       /* Entity. */
                    MD_TEXT(MD_TEXT_ENTITY, STR(mark->beg), mark->end - mark->beg);
                    break;

                case '\0':
                    MD_TEXT(MD_TEXT_NULLCHAR, _T(""), 1);
                    break;

                case 127:
                    goto abort;
            }

            off = mark->end;

            /* Move to next resolved mark. */
            prev_mark = mark;
            mark++;
            while(!(mark->flags & MD_MARK_RESOLVED)  ||  mark->beg < off)
                mark++;
        }

        /* If reached end of line, move to next one. */
        if(off >= line->end) {
            /* If it is the last line, we are done. */
            if(off >= end)
                break;

            if(text_type == MD_TEXT_CODE || text_type == MD_TEXT_LATEXMATH) {
                MD_ASSERT(prev_mark != NULL);
                MD_ASSERT(ISANYOF2_(prev_mark->ch, '`', '$')  &&  (prev_mark->flags & MD_MARK_OPENER));
                MD_ASSERT(ISANYOF2_(mark->ch, '`', '$')  &&  (mark->flags & MD_MARK_CLOSER));

                /* Inside a code span, trailing line whitespace has to be
                 * outputted. */
                tmp = off;
                while(off < ctx->size  &&  ISBLANK(off))
                    off++;
                if(off > tmp)
                    MD_TEXT(text_type, STR(tmp), off-tmp);

                /* and new lines are transformed into single spaces. */
                if(off == line->end)
                    MD_TEXT(text_type, _T(" "), 1);
            } else if(text_type == MD_TEXT_HTML) {
                /* Inside raw HTML, we output the new line verbatim, including
                 * any trailing spaces. */
                tmp = off;
                while(tmp < end  &&  ISBLANK(tmp))
                    tmp++;
                if(tmp > off)
                    MD_TEXT(MD_TEXT_HTML, STR(off), tmp - off);
                MD_TEXT(MD_TEXT_HTML, _T("\n"), 1);
            } else {
                /* Output soft or hard line break. */
                MD_TEXTTYPE break_type = MD_TEXT_SOFTBR;

                if(text_type == MD_TEXT_NORMAL) {
                    if(enforce_hardbreak  ||  (ctx->parser.flags & MD_FLAG_HARD_SOFT_BREAKS)) {
                        break_type = MD_TEXT_BR;
                    } else {
                        while(off < ctx->size  &&  ISBLANK(off))
                            off++;
                        if(off >= line->end + 2  &&  CH(off-2) == _T(' ')  &&  CH(off-1) == _T(' ')  &&  ISNEWLINE(off))
                            break_type = MD_TEXT_BR;
                    }
                }

                MD_TEXT(break_type, _T("\n"), 1);
            }

            /* Move to the next line. */
            line++;
            off = MAX(off, line->beg);

            enforce_hardbreak = 0;
        }
    }

abort:
    return ret;
}


/***************************
 ***  Processing Tables  ***
 ***************************/

static void
md_analyze_table_alignment(MD_CTX* ctx, OFF beg, OFF end, MD_ALIGN* align, int n_align)
{
    static const MD_ALIGN align_map[] = { MD_ALIGN_DEFAULT, MD_ALIGN_LEFT, MD_ALIGN_RIGHT, MD_ALIGN_CENTER };
    OFF off = beg;

    while(n_align > 0) {
        int index = 0;  /* index into align_map[] */

        while(CH(off) != _T('-'))
            off++;
        if(off > beg  &&  CH(off-1) == _T(':'))
            index |= 1;
        while(off < end  &&  CH(off) == _T('-'))
            off++;
        if(off < end  &&  CH(off) == _T(':'))
            index |= 2;

        *align = align_map[index];
        align++;
        n_align--;
    }

}

/* Forward declaration. */
static int md_process_normal_block_contents(MD_CTX* ctx, const MD_LINE* lines, MD_SIZE n_lines);

static int
md_process_table_cell(MD_CTX* ctx, MD_BLOCKTYPE cell_type, MD_ALIGN align, OFF beg, OFF end)
{
    MD_LINE line;
    MD_BLOCK_TD_DETAIL det;
    int ret = 0;

    while(beg < end  &&  ISWHITESPACE(beg))
        beg++;
    while(end > beg  &&  ISWHITESPACE(end-1))
        end--;

    det.align = align;
    line.beg = beg;
    line.end = end;

    MD_ENTER_BLOCK(cell_type, &det);
    MD_CHECK(md_process_normal_block_contents(ctx, &line, 1));
    MD_LEAVE_BLOCK(cell_type, &det);

abort:
    return ret;
}

static int
md_process_table_row(MD_CTX* ctx, MD_BLOCKTYPE cell_type, OFF beg, OFF end,
                     const MD_ALIGN* align, int col_count)
{
    MD_LINE line;
    OFF* pipe_offs = NULL;
    int i, j, k, n;
    int ret = 0;

    line.beg = beg;
    line.end = end;

    /* Break the line into table cells by identifying pipe characters who
     * form the cell boundary. */
    MD_CHECK(md_analyze_inlines(ctx, &line, 1, TRUE));

    /* We have to remember the cell boundaries in local buffer because
     * ctx->marks[] shall be reused during cell contents processing. */
    n = ctx->n_table_cell_boundaries + 2;
    pipe_offs = (OFF*) malloc(n * sizeof(OFF));
    if(pipe_offs == NULL) {
        MD_LOG("malloc() failed.");
        ret = -1;
        goto abort;
    }
    j = 0;
    pipe_offs[j++] = beg;
    for(i = ctx->table_cell_boundaries_head; i >= 0; i = ctx->marks[i].next) {
        MD_MARK* mark = &ctx->marks[i];
        pipe_offs[j++] = mark->end;
    }
    pipe_offs[j++] = end+1;

    /* Process cells. */
    MD_ENTER_BLOCK(MD_BLOCK_TR, NULL);
    k = 0;
    for(i = 0; i < j-1  &&  k < col_count; i++) {
        if(pipe_offs[i] < pipe_offs[i+1]-1)
            MD_CHECK(md_process_table_cell(ctx, cell_type, align[k++], pipe_offs[i], pipe_offs[i+1]-1));
    }
    /* Make sure we call enough table cells even if the current table contains
     * too few of them. */
    while(k < col_count)
        MD_CHECK(md_process_table_cell(ctx, cell_type, align[k++], 0, 0));
    MD_LEAVE_BLOCK(MD_BLOCK_TR, NULL);

abort:
    free(pipe_offs);

    ctx->table_cell_boundaries_head = -1;
    ctx->table_cell_boundaries_tail = -1;

    return ret;
}

static int
md_process_table_block_contents(MD_CTX* ctx, int col_count, const MD_LINE* lines, MD_SIZE n_lines)
{
    MD_ALIGN* align;
    MD_SIZE line_index;
    int ret = 0;

    /* At least two lines have to be present: The column headers and the line
     * with the underlines. */
    MD_ASSERT(n_lines >= 2);

    align = (MD_ALIGN*) malloc(col_count * sizeof(MD_ALIGN));
    if(align == NULL) {
        MD_LOG("malloc() failed.");
        ret = -1;
        goto abort;
    }

    md_analyze_table_alignment(ctx, lines[1].beg, lines[1].end, align, col_count);

    MD_ENTER_BLOCK(MD_BLOCK_THEAD, NULL);
    MD_CHECK(md_process_table_row(ctx, MD_BLOCK_TH,
                        lines[0].beg, lines[0].end, align, col_count));
    MD_LEAVE_BLOCK(MD_BLOCK_THEAD, NULL);

    if(n_lines > 2) {
        MD_ENTER_BLOCK(MD_BLOCK_TBODY, NULL);
        for(line_index = 2; line_index < n_lines; line_index++) {
            MD_CHECK(md_process_table_row(ctx, MD_BLOCK_TD,
                     lines[line_index].beg, lines[line_index].end, align, col_count));
        }
        MD_LEAVE_BLOCK(MD_BLOCK_TBODY, NULL);
    }

abort:
    free(align);
    return ret;
}


/**************************
 ***  Processing Block  ***
 **************************/

#define MD_BLOCK_CONTAINER_OPENER   0x01
#define MD_BLOCK_CONTAINER_CLOSER   0x02
#define MD_BLOCK_CONTAINER          (MD_BLOCK_CONTAINER_OPENER | MD_BLOCK_CONTAINER_CLOSER)
#define MD_BLOCK_LOOSE_LIST         0x04
#define MD_BLOCK_SETEXT_HEADER      0x08

struct MD_BLOCK_tag {
    MD_BLOCKTYPE type  :  8;
    unsigned flags     :  8;

    /* MD_BLOCK_H:      Header level (1 - 6)
     * MD_BLOCK_CODE:   Non-zero if fenced, zero if indented.
     * MD_BLOCK_LI:     Task mark character (0 if not task list item, 'x', 'X' or ' ').
     * MD_BLOCK_TABLE:  Column count (as determined by the table underline).
     */
    unsigned data      : 16;

    /* Leaf blocks:     Count of lines (MD_LINE or MD_VERBATIMLINE) on the block.
     * MD_BLOCK_LI:     Task mark offset in the input doc.
     * MD_BLOCK_OL:     Start item number.
     */
    MD_SIZE n_lines;
};

struct MD_CONTAINER_tag {
    CHAR ch;
    unsigned is_loose    : 8;
    unsigned is_task     : 8;
    unsigned start;
    unsigned mark_indent;
    unsigned contents_indent;
    OFF block_byte_off;
    OFF task_mark_off;
};


static int
md_process_normal_block_contents(MD_CTX* ctx, const MD_LINE* lines, MD_SIZE n_lines)
{
    int i;
    int ret;

    MD_CHECK(md_analyze_inlines(ctx, lines, n_lines, FALSE));
    MD_CHECK(md_process_inlines(ctx, lines, n_lines));

abort:
    /* Free any temporary memory blocks stored within some dummy marks. */
    for(i = ctx->ptr_stack.top; i >= 0; i = ctx->marks[i].next)
        free(md_mark_get_ptr(ctx, i));
    ctx->ptr_stack.top = -1;

    return ret;
}

static int
md_process_verbatim_block_contents(MD_CTX* ctx, MD_TEXTTYPE text_type, const MD_VERBATIMLINE* lines, MD_SIZE n_lines)
{
    static const CHAR indent_chunk_str[] = _T("                ");
    static const SZ indent_chunk_size = SIZEOF_ARRAY(indent_chunk_str) - 1;

    MD_SIZE line_index;
    int ret = 0;

    for(line_index = 0; line_index < n_lines; line_index++) {
        const MD_VERBATIMLINE* line = &lines[line_index];
        int indent = line->indent;

        MD_ASSERT(indent >= 0);

        /* Output code indentation. */
        while(indent > (int) indent_chunk_size) {
            MD_TEXT(text_type, indent_chunk_str, indent_chunk_size);
            indent -= indent_chunk_size;
        }
        if(indent > 0)
            MD_TEXT(text_type, indent_chunk_str, indent);

        /* Output the code line itself. */
        MD_TEXT_INSECURE(text_type, STR(line->beg), line->end - line->beg);

        /* Enforce end-of-line. */
        MD_TEXT(text_type, _T("\n"), 1);
    }

abort:
    return ret;
}

static int
md_process_code_block_contents(MD_CTX* ctx, int is_fenced, const MD_VERBATIMLINE* lines, MD_SIZE n_lines)
{
    if(is_fenced) {
        /* Skip the first line in case of fenced code: It is the fence.
         * (Only the starting fence is present due to logic in md_analyze_line().) */
        lines++;
        n_lines--;
    } else {
        /* Ignore blank lines at start/end of indented code block. */
        while(n_lines > 0  &&  lines[0].beg == lines[0].end) {
            lines++;
            n_lines--;
        }
        while(n_lines > 0  &&  lines[n_lines-1].beg == lines[n_lines-1].end) {
            n_lines--;
        }
    }

    if(n_lines == 0)
        return 0;

    return md_process_verbatim_block_contents(ctx, MD_TEXT_CODE, lines, n_lines);
}

static int
md_setup_fenced_code_detail(MD_CTX* ctx, const MD_BLOCK* block, MD_BLOCK_CODE_DETAIL* det,
                            MD_ATTRIBUTE_BUILD* info_build, MD_ATTRIBUTE_BUILD* lang_build)
{
    const MD_VERBATIMLINE* fence_line = (const MD_VERBATIMLINE*)(block + 1);
    OFF beg = fence_line->beg;
    OFF end = fence_line->end;
    OFF lang_end;
    CHAR fence_ch = CH(fence_line->beg);
    int ret = 0;

    /* Skip the fence itself. */
    while(beg < ctx->size  &&  CH(beg) == fence_ch)
        beg++;
    /* Trim initial spaces. */
    while(beg < ctx->size  &&  CH(beg) == _T(' '))
        beg++;

    /* Trim trailing spaces. */
    while(end > beg  &&  CH(end-1) == _T(' '))
        end--;

    /* Build info string attribute. */
    MD_CHECK(md_build_attribute(ctx, STR(beg), end - beg, 0, &det->info, info_build));

    /* Build info string attribute. */
    lang_end = beg;
    while(lang_end < end  &&  !ISWHITESPACE(lang_end))
        lang_end++;
    MD_CHECK(md_build_attribute(ctx, STR(beg), lang_end - beg, 0, &det->lang, lang_build));

    det->fence_char = fence_ch;

abort:
    return ret;
}

static int
md_process_leaf_block(MD_CTX* ctx, const MD_BLOCK* block)
{
    union {
        MD_BLOCK_H_DETAIL header;
        MD_BLOCK_CODE_DETAIL code;
        MD_BLOCK_TABLE_DETAIL table;
    } det;
    MD_ATTRIBUTE_BUILD info_build = { 0 };
    MD_ATTRIBUTE_BUILD lang_build = { 0 };
    int is_in_tight_list;
    int clean_fence_code_detail = FALSE;
    int ret = 0;

    memset(&det, 0, sizeof(det));

    if(ctx->n_containers == 0)
        is_in_tight_list = FALSE;
    else
        is_in_tight_list = !ctx->containers[ctx->n_containers-1].is_loose;

    switch(block->type) {
        case MD_BLOCK_H:
            det.header.level = block->data;
            break;

        case MD_BLOCK_CODE:
            /* For fenced code block, we may need to set the info string. */
            if(block->data != 0) {
                memset(&det.code, 0, sizeof(MD_BLOCK_CODE_DETAIL));
                clean_fence_code_detail = TRUE;
                MD_CHECK(md_setup_fenced_code_detail(ctx, block, &det.code, &info_build, &lang_build));
            }
            break;

        case MD_BLOCK_TABLE:
            det.table.col_count = block->data;
            det.table.head_row_count = 1;
            det.table.body_row_count = block->n_lines - 2;
            break;

        default:
            /* Noop. */
            break;
    }

    if(!is_in_tight_list  ||  block->type != MD_BLOCK_P)
        MD_ENTER_BLOCK(block->type, (void*) &det);

    /* Process the block contents accordingly to is type. */
    switch(block->type) {
        case MD_BLOCK_HR:
            /* noop */
            break;

        case MD_BLOCK_CODE:
            MD_CHECK(md_process_code_block_contents(ctx, (block->data != 0),
                            (const MD_VERBATIMLINE*)(block + 1), block->n_lines));
            break;

        case MD_BLOCK_HTML:
            MD_CHECK(md_process_verbatim_block_contents(ctx, MD_TEXT_HTML,
                            (const MD_VERBATIMLINE*)(block + 1), block->n_lines));
            break;

        case MD_BLOCK_TABLE:
            MD_CHECK(md_process_table_block_contents(ctx, block->data,
                            (const MD_LINE*)(block + 1), block->n_lines));
            break;

        default:
            MD_CHECK(md_process_normal_block_contents(ctx,
                            (const MD_LINE*)(block + 1), block->n_lines));
            break;
    }

    if(!is_in_tight_list  ||  block->type != MD_BLOCK_P)
        MD_LEAVE_BLOCK(block->type, (void*) &det);

abort:
    if(clean_fence_code_detail) {
        md_free_attribute(ctx, &info_build);
        md_free_attribute(ctx, &lang_build);
    }
    return ret;
}

static int
md_process_all_blocks(MD_CTX* ctx)
{
    int byte_off = 0;
    int ret = 0;

    /* ctx->containers now is not needed for detection of lists and list items
     * so we reuse it for tracking what lists are loose or tight. We rely
     * on the fact the vector is large enough to hold the deepest nesting
     * level of lists. */
    ctx->n_containers = 0;

    while(byte_off < ctx->n_block_bytes) {
        MD_BLOCK* block = (MD_BLOCK*)((char*)ctx->block_bytes + byte_off);
        union {
            MD_BLOCK_UL_DETAIL ul;
            MD_BLOCK_OL_DETAIL ol;
            MD_BLOCK_LI_DETAIL li;
        } det;

        switch(block->type) {
            case MD_BLOCK_UL:
                det.ul.is_tight = (block->flags & MD_BLOCK_LOOSE_LIST) ? FALSE : TRUE;
                det.ul.mark = (CHAR) block->data;
                break;

            case MD_BLOCK_OL:
                det.ol.start = block->n_lines;
                det.ol.is_tight =  (block->flags & MD_BLOCK_LOOSE_LIST) ? FALSE : TRUE;
                det.ol.mark_delimiter = (CHAR) block->data;
                break;

            case MD_BLOCK_LI:
                det.li.is_task = (block->data != 0);
                det.li.task_mark = (CHAR) block->data;
                det.li.task_mark_offset = (OFF) block->n_lines;
                break;

            default:
                /* noop */
                break;
        }

        if(block->flags & MD_BLOCK_CONTAINER) {
            if(block->flags & MD_BLOCK_CONTAINER_CLOSER) {
                MD_LEAVE_BLOCK(block->type, &det);

                if(block->type == MD_BLOCK_UL || block->type == MD_BLOCK_OL || block->type == MD_BLOCK_QUOTE)
                    ctx->n_containers--;
            }

            if(block->flags & MD_BLOCK_CONTAINER_OPENER) {
                MD_ENTER_BLOCK(block->type, &det);

                if(block->type == MD_BLOCK_UL || block->type == MD_BLOCK_OL) {
                    ctx->containers[ctx->n_containers].is_loose = (block->flags & MD_BLOCK_LOOSE_LIST);
                    ctx->n_containers++;
                } else if(block->type == MD_BLOCK_QUOTE) {
                    /* This causes that any text in a block quote, even if
                     * nested inside a tight list item, is wrapped with
                     * <p>...</p>. */
                    ctx->containers[ctx->n_containers].is_loose = TRUE;
                    ctx->n_containers++;
                }
            }
        } else {
            MD_CHECK(md_process_leaf_block(ctx, block));

            if(block->type == MD_BLOCK_CODE || block->type == MD_BLOCK_HTML)
                byte_off += block->n_lines * sizeof(MD_VERBATIMLINE);
            else
                byte_off += block->n_lines * sizeof(MD_LINE);
        }

        byte_off += sizeof(MD_BLOCK);
    }

    ctx->n_block_bytes = 0;

abort:
    return ret;
}


/************************************
 ***  Grouping Lines into Blocks  ***
 ************************************/

static void*
md_push_block_bytes(MD_CTX* ctx, int n_bytes)
{
    void* ptr;

    if(ctx->n_block_bytes + n_bytes > ctx->alloc_block_bytes) {
        void* new_block_bytes;

        ctx->alloc_block_bytes = (ctx->alloc_block_bytes > 0
                ? ctx->alloc_block_bytes + ctx->alloc_block_bytes / 2
                : 512);
        new_block_bytes = realloc(ctx->block_bytes, ctx->alloc_block_bytes);
        if(new_block_bytes == NULL) {
            MD_LOG("realloc() failed.");
            return NULL;
        }

        /* Fix the ->current_block after the reallocation. */
        if(ctx->current_block != NULL) {
            OFF off_current_block = (OFF) ((char*) ctx->current_block - (char*) ctx->block_bytes);
            ctx->current_block = (MD_BLOCK*) ((char*) new_block_bytes + off_current_block);
        }

        ctx->block_bytes = new_block_bytes;
    }

    ptr = (char*)ctx->block_bytes + ctx->n_block_bytes;
    ctx->n_block_bytes += n_bytes;
    return ptr;
}

static int
md_start_new_block(MD_CTX* ctx, const MD_LINE_ANALYSIS* line)
{
    MD_BLOCK* block;

    MD_ASSERT(ctx->current_block == NULL);

    block = (MD_BLOCK*) md_push_block_bytes(ctx, sizeof(MD_BLOCK));
    if(block == NULL)
        return -1;

    switch(line->type) {
        case MD_LINE_HR:
            block->type = MD_BLOCK_HR;
            break;

        case MD_LINE_ATXHEADER:
        case MD_LINE_SETEXTHEADER:
            block->type = MD_BLOCK_H;
            break;

        case MD_LINE_FENCEDCODE:
        case MD_LINE_INDENTEDCODE:
            block->type = MD_BLOCK_CODE;
            break;

        case MD_LINE_TEXT:
            block->type = MD_BLOCK_P;
            break;

        case MD_LINE_HTML:
            block->type = MD_BLOCK_HTML;
            break;

        case MD_LINE_BLANK:
        case MD_LINE_SETEXTUNDERLINE:
        case MD_LINE_TABLEUNDERLINE:
        default:
            MD_UNREACHABLE();
            break;
    }

    block->flags = 0;
    block->data = line->data;
    block->n_lines = 0;

    ctx->current_block = block;
    return 0;
}

/* Eat from start of current (textual) block any reference definitions and
 * remember them so we can resolve any links referring to them.
 *
 * (Reference definitions can only be at start of it as they cannot break
 * a paragraph.)
 */
static int
md_consume_link_reference_definitions(MD_CTX* ctx)
{
    MD_LINE* lines = (MD_LINE*) (ctx->current_block + 1);
    MD_SIZE n_lines = ctx->current_block->n_lines;
    MD_SIZE n = 0;

    /* Compute how many lines at the start of the block form one or more
     * reference definitions. */
    while(n < n_lines) {
        int n_link_ref_lines;

        n_link_ref_lines = md_is_link_reference_definition(ctx,
                                    lines + n, n_lines - n);
        /* Not a reference definition? */
        if(n_link_ref_lines == 0)
            break;

        /* We fail if it is the ref. def. but it could not be stored due
         * a memory allocation error. */
        if(n_link_ref_lines < 0)
            return -1;

        n += n_link_ref_lines;
    }

    /* If there was at least one reference definition, we need to remove
     * its lines from the block, or perhaps even the whole block. */
    if(n > 0) {
        if(n == n_lines) {
            /* Remove complete block. */
            ctx->n_block_bytes -= n * sizeof(MD_LINE);
            ctx->n_block_bytes -= sizeof(MD_BLOCK);
            ctx->current_block = NULL;
        } else {
            /* Remove just some initial lines from the block. */
            memmove(lines, lines + n, (n_lines - n) * sizeof(MD_LINE));
            ctx->current_block->n_lines -= n;
            ctx->n_block_bytes -= n * sizeof(MD_LINE);
        }
    }

    return 0;
}

static int
md_end_current_block(MD_CTX* ctx)
{
    int ret = 0;

    if(ctx->current_block == NULL)
        return ret;

    /* Check whether there is a reference definition. (We do this here instead
     * of in md_analyze_line() because reference definition can take multiple
     * lines.) */
    if(ctx->current_block->type == MD_BLOCK_P  ||
       (ctx->current_block->type == MD_BLOCK_H  &&  (ctx->current_block->flags & MD_BLOCK_SETEXT_HEADER)))
    {
        MD_LINE* lines = (MD_LINE*) (ctx->current_block + 1);
        if(lines[0].beg < ctx->size  &&  CH(lines[0].beg) == _T('[')) {
            MD_CHECK(md_consume_link_reference_definitions(ctx));
            if(ctx->current_block == NULL)
                return ret;
        }
    }

    if(ctx->current_block->type == MD_BLOCK_H  &&  (ctx->current_block->flags & MD_BLOCK_SETEXT_HEADER)) {
        MD_SIZE n_lines = ctx->current_block->n_lines;

        if(n_lines > 1) {
            /* Get rid of the underline. */
            ctx->current_block->n_lines--;
            ctx->n_block_bytes -= sizeof(MD_LINE);
        } else {
            /* Only the underline has left after eating the ref. defs.
             * Keep the line as beginning of a new ordinary paragraph. */
            ctx->current_block->type = MD_BLOCK_P;
            return 0;
        }
    }

    /* Mark we are not building any block anymore. */
    ctx->current_block = NULL;

abort:
    return ret;
}

static int
md_add_line_into_current_block(MD_CTX* ctx, const MD_LINE_ANALYSIS* analysis)
{
    MD_ASSERT(ctx->current_block != NULL);

    if(ctx->current_block->type == MD_BLOCK_CODE || ctx->current_block->type == MD_BLOCK_HTML) {
        MD_VERBATIMLINE* line;

        line = (MD_VERBATIMLINE*) md_push_block_bytes(ctx, sizeof(MD_VERBATIMLINE));
        if(line == NULL)
            return -1;

        line->indent = analysis->indent;
        line->beg = analysis->beg;
        line->end = analysis->end;
    } else {
        MD_LINE* line;

        line = (MD_LINE*) md_push_block_bytes(ctx, sizeof(MD_LINE));
        if(line == NULL)
            return -1;

        line->beg = analysis->beg;
        line->end = analysis->end;
    }
    ctx->current_block->n_lines++;

    return 0;
}

static int
md_push_container_bytes(MD_CTX* ctx, MD_BLOCKTYPE type, unsigned start,
                        unsigned data, unsigned flags)
{
    MD_BLOCK* block;
    int ret = 0;

    MD_CHECK(md_end_current_block(ctx));

    block = (MD_BLOCK*) md_push_block_bytes(ctx, sizeof(MD_BLOCK));
    if(block == NULL)
        return -1;

    block->type = type;
    block->flags = flags;
    block->data = data;
    block->n_lines = start;

abort:
    return ret;
}



/***********************
 ***  Line Analysis  ***
 ***********************/

static int
md_is_hr_line(MD_CTX* ctx, OFF beg, OFF* p_end, OFF* p_killer)
{
    OFF off = beg + 1;
    int n = 1;

    while(off < ctx->size  &&  (CH(off) == CH(beg) || CH(off) == _T(' ') || CH(off) == _T('\t'))) {
        if(CH(off) == CH(beg))
            n++;
        off++;
    }

    if(n < 3) {
        *p_killer = off;
        return FALSE;
    }

    /* Nothing else can be present on the line. */
    if(off < ctx->size  &&  !ISNEWLINE(off)) {
        *p_killer = off;
        return FALSE;
    }

    *p_end = off;
    return TRUE;
}

static int
md_is_atxheader_line(MD_CTX* ctx, OFF beg, OFF* p_beg, OFF* p_end, unsigned* p_level)
{
    int n;
    OFF off = beg + 1;

    while(off < ctx->size  &&  CH(off) == _T('#')  &&  off - beg < 7)
        off++;
    n = off - beg;

    if(n > 6)
        return FALSE;
    *p_level = n;

    if(!(ctx->parser.flags & MD_FLAG_PERMISSIVEATXHEADERS)  &&  off < ctx->size  &&
       !ISBLANK(off)  &&  !ISNEWLINE(off))
        return FALSE;

    while(off < ctx->size  &&  ISBLANK(off))
        off++;
    *p_beg = off;
    *p_end = off;
    return TRUE;
}

static int
md_is_setext_underline(MD_CTX* ctx, OFF beg, OFF* p_end, unsigned* p_level)
{
    OFF off = beg + 1;

    while(off < ctx->size  &&  CH(off) == CH(beg))
        off++;

    /* Optionally, space(s) or tabs can follow. */
    while(off < ctx->size  &&  ISBLANK(off))
        off++;

    /* But nothing more is allowed on the line. */
    if(off < ctx->size  &&  !ISNEWLINE(off))
        return FALSE;

    *p_level = (CH(beg) == _T('=') ? 1 : 2);
    *p_end = off;
    return TRUE;
}

static int
md_is_table_underline(MD_CTX* ctx, OFF beg, OFF* p_end, unsigned* p_col_count)
{
    OFF off = beg;
    int found_pipe = FALSE;
    unsigned col_count = 0;

    if(off < ctx->size  &&  CH(off) == _T('|')) {
        found_pipe = TRUE;
        off++;
        while(off < ctx->size  &&  ISWHITESPACE(off))
            off++;
    }

    while(1) {
        int delimited = FALSE;

        /* Cell underline ("-----", ":----", "----:" or ":----:") */
        if(off < ctx->size  &&  CH(off) == _T(':'))
            off++;
        if(off >= ctx->size  ||  CH(off) != _T('-'))
            return FALSE;
        while(off < ctx->size  &&  CH(off) == _T('-'))
            off++;
        if(off < ctx->size  &&  CH(off) == _T(':'))
            off++;

        col_count++;
        if(col_count > TABLE_MAXCOLCOUNT) {
            MD_LOG("Suppressing table (column_count >" STRINGIZE(TABLE_MAXCOLCOUNT) ")");
            return FALSE;
        }

        /* Pipe delimiter (optional at the end of line). */
        while(off < ctx->size  &&  ISWHITESPACE(off))
            off++;
        if(off < ctx->size  &&  CH(off) == _T('|')) {
            delimited = TRUE;
            found_pipe =  TRUE;
            off++;
            while(off < ctx->size  &&  ISWHITESPACE(off))
                off++;
        }

        /* Success, if we reach end of line. */
        if(off >= ctx->size  ||  ISNEWLINE(off))
            break;

        if(!delimited)
            return FALSE;
    }

    if(!found_pipe)
        return FALSE;

    *p_end = off;
    *p_col_count = col_count;
    return TRUE;
}

static int
md_is_opening_code_fence(MD_CTX* ctx, OFF beg, OFF* p_end)
{
    OFF off = beg;

    while(off < ctx->size && CH(off) == CH(beg))
        off++;

    /* Fence must have at least three characters. */
    if(off - beg < 3)
        return FALSE;

    ctx->code_fence_length = off - beg;

    /* Optionally, space(s) can follow. */
    while(off < ctx->size  &&  CH(off) == _T(' '))
        off++;

    /* Optionally, an info string can follow. */
    while(off < ctx->size  &&  !ISNEWLINE(off)) {
        /* Backtick-based fence must not contain '`' in the info string. */
        if(CH(beg) == _T('`')  &&  CH(off) == _T('`'))
            return FALSE;
        off++;
    }

    *p_end = off;
    return TRUE;
}

static int
md_is_closing_code_fence(MD_CTX* ctx, CHAR ch, OFF beg, OFF* p_end)
{
    OFF off = beg;
    int ret = FALSE;

    /* Closing fence must have at least the same length and use same char as
     * opening one. */
    while(off < ctx->size  &&  CH(off) == ch)
        off++;
    if(off - beg < ctx->code_fence_length)
        goto out;

    /* Optionally, space(s) can follow */
    while(off < ctx->size  &&  ISANYOF2(off, _T(' '), _T('\t')))
        off++;

    /* But nothing more is allowed on the line. */
    if(off < ctx->size  &&  !ISNEWLINE(off))
        goto out;

    ret = TRUE;

out:
    /* Note we set *p_end even on failure: If we are not closing fence, caller
     * would eat the line anyway without any parsing. */
    *p_end = off;
    return ret;
}


/* Helper data for md_is_html_block_start_condition() and
 * md_is_html_block_end_condition() */
typedef struct TAG_tag TAG;
struct TAG_tag {
    const CHAR* name;
    unsigned len    : 8;
};

#ifdef X
    #undef X
#endif
#define X(name)     { _T(name), (sizeof(name)-1) / sizeof(CHAR) }
#define Xend        { NULL, 0 }

static const TAG t1[] = { X("pre"), X("script"), X("style"), X("textarea"), Xend };

static const TAG a6[] = { X("address"), X("article"), X("aside"), Xend };
static const TAG b6[] = { X("base"), X("basefont"), X("blockquote"), X("body"), Xend };
static const TAG c6[] = { X("caption"), X("center"), X("col"), X("colgroup"), Xend };
static const TAG d6[] = { X("dd"), X("details"), X("dialog"), X("dir"),
                          X("div"), X("dl"), X("dt"), Xend };
static const TAG f6[] = { X("fieldset"), X("figcaption"), X("figure"), X("footer"),
                          X("form"), X("frame"), X("frameset"), Xend };
static const TAG h6[] = { X("h1"), X("h2"), X("h3"), X("h4"), X("h5"), X("h6"),
                          X("head"), X("header"), X("hr"), X("html"), Xend };
static const TAG i6[] = { X("iframe"), Xend };
static const TAG l6[] = { X("legend"), X("li"), X("link"), Xend };
static const TAG m6[] = { X("main"), X("menu"), X("menuitem"), Xend };
static const TAG n6[] = { X("nav"), X("noframes"), Xend };
static const TAG o6[] = { X("ol"), X("optgroup"), X("option"), Xend };
static const TAG p6[] = { X("p"), X("param"), Xend };
static const TAG s6[] = { X("search"), X("section"), X("summary"), Xend };
static const TAG t6[] = { X("table"), X("tbody"), X("td"), X("tfoot"), X("th"),
                          X("thead"), X("title"), X("tr"), X("track"), Xend };
static const TAG u6[] = { X("ul"), Xend };
static const TAG xx[] = { Xend };

#undef X
#undef Xend

/* Returns type of the raw HTML block, or FALSE if it is not HTML block.
 * (Refer to CommonMark specification for details about the types.)
 */
static int
md_is_html_block_start_condition(MD_CTX* ctx, OFF beg)
{
    /* Type 6 is started by a long list of allowed tags. We use two-level
     * tree to speed-up the search. */
    static const TAG* map6[26] = {
        a6, b6, c6, d6, xx, f6, xx, h6, i6, xx, xx, l6, m6,
        n6, o6, p6, xx, xx, s6, t6, u6, xx, xx, xx, xx, xx
    };
    OFF off = beg + 1;
    int i;

    /* Check for type 1: <script, <pre, or <style */
    for(i = 0; t1[i].name != NULL; i++) {
        if(off + t1[i].len <= ctx->size) {
            if(md_ascii_case_eq(STR(off), t1[i].name, t1[i].len))
                return 1;
        }
    }

    /* Check for type 2: <!-- */
    if(off + 3 < ctx->size  &&  CH(off) == _T('!')  &&  CH(off+1) == _T('-')  &&  CH(off+2) == _T('-'))
        return 2;

    /* Check for type 3: <? */
    if(off < ctx->size  &&  CH(off) == _T('?'))
        return 3;

    /* Check for type 4 or 5: <! */
    if(off < ctx->size  &&  CH(off) == _T('!')) {
        /* Check for type 4: <! followed by uppercase letter. */
        if(off + 1 < ctx->size  &&  ISASCII(off+1))
            return 4;

        /* Check for type 5: <![CDATA[ */
        if(off + 8 < ctx->size) {
            if(md_ascii_eq(STR(off), _T("![CDATA["), 8))
                return 5;
        }
    }

    /* Check for type 6: Many possible starting tags listed above. */
    if(off + 1 < ctx->size  &&  (ISALPHA(off) || (CH(off) == _T('/') && ISALPHA(off+1)))) {
        int slot;
        const TAG* tags;

        if(CH(off) == _T('/'))
            off++;

        slot = (ISUPPER(off) ? CH(off) - 'A' : CH(off) - 'a');
        tags = map6[slot];

        for(i = 0; tags[i].name != NULL; i++) {
            if(off + tags[i].len <= ctx->size) {
                if(md_ascii_case_eq(STR(off), tags[i].name, tags[i].len)) {
                    OFF tmp = off + tags[i].len;
                    if(tmp >= ctx->size)
                        return 6;
                    if(ISBLANK(tmp) || ISNEWLINE(tmp) || CH(tmp) == _T('>'))
                        return 6;
                    if(tmp+1 < ctx->size && CH(tmp) == _T('/') && CH(tmp+1) == _T('>'))
                        return 6;
                    break;
                }
            }
        }
    }

    /* Check for type 7: any COMPLETE other opening or closing tag. */
    if(off + 1 < ctx->size) {
        OFF end;

        if(md_is_html_tag(ctx, NULL, 0, beg, ctx->size, &end)) {
            /* Only optional whitespace and new line may follow. */
            while(end < ctx->size  &&  ISWHITESPACE(end))
                end++;
            if(end >= ctx->size  ||  ISNEWLINE(end))
                return 7;
        }
    }

    return FALSE;
}

/* Case sensitive check whether there is a substring 'what' between 'beg'
 * and end of line. */
static int
md_line_contains(MD_CTX* ctx, OFF beg, const CHAR* what, SZ what_len, OFF* p_end)
{
    OFF i;
    for(i = beg; i + what_len < ctx->size; i++) {
        if(ISNEWLINE(i))
            break;
        if(memcmp(STR(i), what, what_len * sizeof(CHAR)) == 0) {
            *p_end = i + what_len;
            return TRUE;
        }
    }

    *p_end = i;
    return FALSE;
}

/* Returns type of HTML block end condition or FALSE if not an end condition.
 *
 * Note it fills p_end even when it is not end condition as the caller
 * does not need to analyze contents of a raw HTML block.
 */
static int
md_is_html_block_end_condition(MD_CTX* ctx, OFF beg, OFF* p_end)
{
    switch(ctx->html_block_type) {
        case 1:
        {
            OFF off = beg;
            int i;

            while(off+1 < ctx->size  &&  !ISNEWLINE(off)) {
                if(CH(off) == _T('<')  &&  CH(off+1) == _T('/')) {
                    for(i = 0; t1[i].name != NULL; i++) {
                        if(off + 2 + t1[i].len < ctx->size) {
                            if(md_ascii_case_eq(STR(off+2), t1[i].name, t1[i].len)  &&
                               CH(off+2+t1[i].len) == _T('>'))
                            {
                                *p_end = off+2+t1[i].len+1;
                                return TRUE;
                            }
                        }
                    }
                }
                off++;
            }
            *p_end = off;
            return FALSE;
        }

        case 2:
            return (md_line_contains(ctx, beg, _T("-->"), 3, p_end) ? 2 : FALSE);

        case 3:
            return (md_line_contains(ctx, beg, _T("?>"), 2, p_end) ? 3 : FALSE);

        case 4:
            return (md_line_contains(ctx, beg, _T(">"), 1, p_end) ? 4 : FALSE);

        case 5:
            return (md_line_contains(ctx, beg, _T("]]>"), 3, p_end) ? 5 : FALSE);

        case 6:     /* Pass through */
        case 7:
            if(beg >= ctx->size  ||  ISNEWLINE(beg)) {
                /* Blank line ends types 6 and 7. */
                *p_end = beg;
                return ctx->html_block_type;
            }
            return FALSE;

        default:
            MD_UNREACHABLE();
    }
    return FALSE;
}


static int
md_is_container_compatible(const MD_CONTAINER* pivot, const MD_CONTAINER* container)
{
    /* Block quote has no "items" like lists. */
    if(container->ch == _T('>'))
        return FALSE;

    if(container->ch != pivot->ch)
        return FALSE;
    if(container->mark_indent > pivot->contents_indent)
        return FALSE;

    return TRUE;
}

static int
md_push_container(MD_CTX* ctx, const MD_CONTAINER* container)
{
    if(ctx->n_containers >= ctx->alloc_containers) {
        MD_CONTAINER* new_containers;

        ctx->alloc_containers = (ctx->alloc_containers > 0
                ? ctx->alloc_containers + ctx->alloc_containers / 2
                : 16);
        new_containers = (MD_CONTAINER*) realloc(ctx->containers, ctx->alloc_containers * sizeof(MD_CONTAINER));
        if(new_containers == NULL) {
            MD_LOG("realloc() failed.");
            return -1;
        }

        ctx->containers = new_containers;
    }

    memcpy(&ctx->containers[ctx->n_containers++], container, sizeof(MD_CONTAINER));
    return 0;
}

static int
md_enter_child_containers(MD_CTX* ctx, int n_children)
{
    int i;
    int ret = 0;

    for(i = ctx->n_containers - n_children; i < ctx->n_containers; i++) {
        MD_CONTAINER* c = &ctx->containers[i];
        int is_ordered_list = FALSE;

        switch(c->ch) {
            case _T(')'):
            case _T('.'):
                is_ordered_list = TRUE;
                MD_FALLTHROUGH();

            case _T('-'):
            case _T('+'):
            case _T('*'):
                /* Remember offset in ctx->block_bytes so we can revisit the
                 * block if we detect it is a loose list. */
                md_end_current_block(ctx);
                c->block_byte_off = ctx->n_block_bytes;

                MD_CHECK(md_push_container_bytes(ctx,
                                (is_ordered_list ? MD_BLOCK_OL : MD_BLOCK_UL),
                                c->start, c->ch, MD_BLOCK_CONTAINER_OPENER));
                MD_CHECK(md_push_container_bytes(ctx, MD_BLOCK_LI,
                                c->task_mark_off,
                                (c->is_task ? CH(c->task_mark_off) : 0),
                                MD_BLOCK_CONTAINER_OPENER));
                break;

            case _T('>'):
                MD_CHECK(md_push_container_bytes(ctx, MD_BLOCK_QUOTE, 0, 0, MD_BLOCK_CONTAINER_OPENER));
                break;

            default:
                MD_UNREACHABLE();
                break;
        }
    }

abort:
    return ret;
}

static int
md_leave_child_containers(MD_CTX* ctx, int n_keep)
{
    int ret = 0;

    while(ctx->n_containers > n_keep) {
        MD_CONTAINER* c = &ctx->containers[ctx->n_containers-1];
        int is_ordered_list = FALSE;

        switch(c->ch) {
            case _T(')'):
            case _T('.'):
                is_ordered_list = TRUE;
                MD_FALLTHROUGH();

            case _T('-'):
            case _T('+'):
            case _T('*'):
                MD_CHECK(md_push_container_bytes(ctx, MD_BLOCK_LI,
                                c->task_mark_off, (c->is_task ? CH(c->task_mark_off) : 0),
                                MD_BLOCK_CONTAINER_CLOSER));
                MD_CHECK(md_push_container_bytes(ctx,
                                (is_ordered_list ? MD_BLOCK_OL : MD_BLOCK_UL), 0,
                                c->ch, MD_BLOCK_CONTAINER_CLOSER));
                break;

            case _T('>'):
                MD_CHECK(md_push_container_bytes(ctx, MD_BLOCK_QUOTE, 0,
                                0, MD_BLOCK_CONTAINER_CLOSER));
                break;

            default:
                MD_UNREACHABLE();
                break;
        }

        ctx->n_containers--;
    }

abort:
    return ret;
}

static int
md_is_container_mark(MD_CTX* ctx, unsigned indent, OFF beg, OFF* p_end, MD_CONTAINER* p_container)
{
    OFF off = beg;
    OFF max_end;

    if(off >= ctx->size  ||  indent >= ctx->code_indent_offset)
        return FALSE;

    /* Check for block quote mark. */
    if(CH(off) == _T('>')) {
        off++;
        p_container->ch = _T('>');
        p_container->is_loose = FALSE;
        p_container->is_task = FALSE;
        p_container->mark_indent = indent;
        p_container->contents_indent = indent + 1;
        *p_end = off;
        return TRUE;
    }

    /* Check for list item bullet mark. */
    if(ISANYOF(off, _T("-+*"))  &&  (off+1 >= ctx->size || ISBLANK(off+1) || ISNEWLINE(off+1))) {
        p_container->ch = CH(off);
        p_container->is_loose = FALSE;
        p_container->is_task = FALSE;
        p_container->mark_indent = indent;
        p_container->contents_indent = indent + 1;
        *p_end = off+1;
        return TRUE;
    }

    /* Check for ordered list item marks. */
    max_end = off + 9;
    if(max_end > ctx->size)
        max_end = ctx->size;
    p_container->start = 0;
    while(off < max_end  &&  ISDIGIT(off)) {
        p_container->start = p_container->start * 10 + CH(off) - _T('0');
        off++;
    }
    if(off > beg  &&
       off < ctx->size  &&
       (CH(off) == _T('.') || CH(off) == _T(')'))  &&
       (off+1 >= ctx->size || ISBLANK(off+1) || ISNEWLINE(off+1)))
    {
        p_container->ch = CH(off);
        p_container->is_loose = FALSE;
        p_container->is_task = FALSE;
        p_container->mark_indent = indent;
        p_container->contents_indent = indent + off - beg + 1;
        *p_end = off+1;
        return TRUE;
    }

    return FALSE;
}

static unsigned
md_line_indentation(MD_CTX* ctx, unsigned total_indent, OFF beg, OFF* p_end)
{
    OFF off = beg;
    unsigned indent = total_indent;

    while(off < ctx->size  &&  ISBLANK(off)) {
        if(CH(off) == _T('\t'))
            indent = (indent + 4) & ~3;
        else
            indent++;
        off++;
    }

    *p_end = off;
    return indent - total_indent;
}

static const MD_LINE_ANALYSIS md_dummy_blank_line = { MD_LINE_BLANK, 0, 0, 0, 0, 0 };

/* Analyze type of the line and find some its properties. This serves as a
 * main input for determining type and boundaries of a block. */
static int
md_analyze_line(MD_CTX* ctx, OFF beg, OFF* p_end,
                const MD_LINE_ANALYSIS* pivot_line, MD_LINE_ANALYSIS* line)
{
    unsigned total_indent = 0;
    int n_parents = 0;
    int n_brothers = 0;
    int n_children = 0;
    MD_CONTAINER container = { 0 };
    int prev_line_has_list_loosening_effect = ctx->last_line_has_list_loosening_effect;
    OFF off = beg;
    OFF hr_killer = 0;
    int ret = 0;

    line->indent = md_line_indentation(ctx, total_indent, off, &off);
    total_indent += line->indent;
    line->beg = off;
    line->enforce_new_block = FALSE;

    /* Given the indentation and block quote marks '>', determine how many of
     * the current containers are our parents. */
    while(n_parents < ctx->n_containers) {
        MD_CONTAINER* c = &ctx->containers[n_parents];

        if(c->ch == _T('>')  &&  line->indent < ctx->code_indent_offset  &&
            off < ctx->size  &&  CH(off) == _T('>'))
        {
            /* Block quote mark. */
            off++;
            total_indent++;
            line->indent = md_line_indentation(ctx, total_indent, off, &off);
            total_indent += line->indent;

            /* The optional 1st space after '>' is part of the block quote mark. */
            if(line->indent > 0)
                line->indent--;

            line->beg = off;

        } else if(c->ch != _T('>')  &&  line->indent >= c->contents_indent) {
            /* List. */
            line->indent -= c->contents_indent;
        } else {
            break;
        }

        n_parents++;
    }

    if(off >= ctx->size  ||  ISNEWLINE(off)) {
        /* Blank line does not need any real indentation to be nested inside
         * a list. */
        if(n_brothers + n_children == 0) {
            while(n_parents < ctx->n_containers  &&  ctx->containers[n_parents].ch != _T('>'))
                n_parents++;
        }
    }

    while(TRUE) {
        /* Check whether we are fenced code continuation. */
        if(pivot_line->type == MD_LINE_FENCEDCODE) {
            line->beg = off;

            /* We are another MD_LINE_FENCEDCODE unless we are closing fence
             * which we transform into MD_LINE_BLANK. */
            if(line->indent < ctx->code_indent_offset) {
                if(md_is_closing_code_fence(ctx, CH(pivot_line->beg), off, &off)) {
                    line->type = MD_LINE_BLANK;
                    ctx->last_line_has_list_loosening_effect = FALSE;
                    break;
                }
            }

            /* Change indentation accordingly to the initial code fence. */
            if(n_parents == ctx->n_containers) {
                if(line->indent > pivot_line->indent)
                    line->indent -= pivot_line->indent;
                else
                    line->indent = 0;

                line->type = MD_LINE_FENCEDCODE;
                break;
            }
        }

        /* Check whether we are HTML block continuation. */
        if(pivot_line->type == MD_LINE_HTML  &&  ctx->html_block_type > 0) {
            if(n_parents < ctx->n_containers) {
                /* HTML block is implicitly ended if the enclosing container
                 * block ends. */
                ctx->html_block_type = 0;
            } else {
                int html_block_type;

                html_block_type = md_is_html_block_end_condition(ctx, off, &off);
                if(html_block_type > 0) {
                    MD_ASSERT(html_block_type == ctx->html_block_type);

                    /* Make sure this is the last line of the block. */
                    ctx->html_block_type = 0;

                    /* Some end conditions serve as blank lines at the same time. */
                    if(html_block_type == 6 || html_block_type == 7) {
                        line->type = MD_LINE_BLANK;
                        line->indent = 0;
                        break;
                    }
                }

                line->type = MD_LINE_HTML;
                n_parents = ctx->n_containers;
                break;
            }
        }

        /* Check for blank line. */
        if(off >= ctx->size  ||  ISNEWLINE(off)) {
            if(pivot_line->type == MD_LINE_INDENTEDCODE  &&  n_parents == ctx->n_containers) {
                line->type = MD_LINE_INDENTEDCODE;
                if(line->indent > ctx->code_indent_offset)
                    line->indent -= ctx->code_indent_offset;
                else
                    line->indent = 0;
                ctx->last_line_has_list_loosening_effect = FALSE;
            } else {
                line->type = MD_LINE_BLANK;
                ctx->last_line_has_list_loosening_effect = (n_parents > 0  &&
                        n_brothers + n_children == 0  &&
                        ctx->containers[n_parents-1].ch != _T('>'));

    #if 1
                /* See https://github.com/mity/md4c/issues/6
                 *
                 * This ugly checking tests we are in (yet empty) list item but
                 * not its very first line (i.e. not the line with the list
                 * item mark).
                 *
                 * If we are such a blank line, then any following non-blank
                 * line which would be part of the list item actually has to
                 * end the list because according to the specification, "a list
                 * item can begin with at most one blank line."
                 */
                if(n_parents > 0  &&  ctx->containers[n_parents-1].ch != _T('>')  &&
                   n_brothers + n_children == 0  &&  ctx->current_block == NULL  &&
                   ctx->n_block_bytes > (int) sizeof(MD_BLOCK))
                {
                    MD_BLOCK* top_block = (MD_BLOCK*) ((char*)ctx->block_bytes + ctx->n_block_bytes - sizeof(MD_BLOCK));
                    if(top_block->type == MD_BLOCK_LI)
                        ctx->last_list_item_starts_with_two_blank_lines = TRUE;
                }
    #endif
            }
            break;
        } else {
    #if 1
            /* This is the 2nd half of the hack. If the flag is set (i.e. there
             * was a 2nd blank line at the beginning of the list item) and if
             * we would otherwise still belong to the list item, we enforce
             * the end of the list. */
            if(ctx->last_list_item_starts_with_two_blank_lines) {
                if(n_parents > 0  &&  n_parents == ctx->n_containers  &&
                   ctx->containers[n_parents-1].ch != _T('>')  &&
                   n_brothers + n_children == 0  &&  ctx->current_block == NULL  &&
                   ctx->n_block_bytes > (int) sizeof(MD_BLOCK))
                {
                    MD_BLOCK* top_block = (MD_BLOCK*) ((char*)ctx->block_bytes + ctx->n_block_bytes - sizeof(MD_BLOCK));
                    if(top_block->type == MD_BLOCK_LI) {
                        n_parents--;

                        line->indent = total_indent;
                        if(n_parents > 0)
                            line->indent -= MIN(line->indent, ctx->containers[n_parents-1].contents_indent);
                    }
                }

                ctx->last_list_item_starts_with_two_blank_lines = FALSE;
            }
    #endif
            ctx->last_line_has_list_loosening_effect = FALSE;
        }

        /* Check whether we are Setext underline. */
        if(line->indent < ctx->code_indent_offset  &&  pivot_line->type == MD_LINE_TEXT
            &&  off < ctx->size  &&  ISANYOF2(off, _T('='), _T('-'))
            &&  (n_parents == ctx->n_containers))
        {
            unsigned level;

            if(md_is_setext_underline(ctx, off, &off, &level)) {
                line->type = MD_LINE_SETEXTUNDERLINE;
                line->data = level;
                break;
            }
        }

        /* Check for thematic break line. */
        if(line->indent < ctx->code_indent_offset
            &&  off < ctx->size  &&  off >= hr_killer
            &&  ISANYOF(off, _T("-_*")))
        {
            if(md_is_hr_line(ctx, off, &off, &hr_killer)) {
                line->type = MD_LINE_HR;
                break;
            }
        }

        /* Check for "brother" container. I.e. whether we are another list item
         * in already started list. */
        if(n_parents < ctx->n_containers  &&  n_brothers + n_children == 0) {
            OFF tmp;

            if(md_is_container_mark(ctx, line->indent, off, &tmp, &container)  &&
               md_is_container_compatible(&ctx->containers[n_parents], &container))
            {
                pivot_line = &md_dummy_blank_line;

                off = tmp;

                total_indent += container.contents_indent - container.mark_indent;
                line->indent = md_line_indentation(ctx, total_indent, off, &off);
                total_indent += line->indent;
                line->beg = off;

                /* Some of the following whitespace actually still belongs to the mark. */
                if(off >= ctx->size || ISNEWLINE(off)) {
                    container.contents_indent++;
                } else if(line->indent <= ctx->code_indent_offset) {
                    container.contents_indent += line->indent;
                    line->indent = 0;
                } else {
                    container.contents_indent += 1;
                    line->indent--;
                }

                ctx->containers[n_parents].mark_indent = container.mark_indent;
                ctx->containers[n_parents].contents_indent = container.contents_indent;

                n_brothers++;
                continue;
            }
        }

        /* Check for indented code.
         * Note indented code block cannot interrupt a paragraph. */
        if(line->indent >= ctx->code_indent_offset  &&  (pivot_line->type != MD_LINE_TEXT)) {
            line->type = MD_LINE_INDENTEDCODE;
            line->indent -= ctx->code_indent_offset;
            line->data = 0;
            break;
        }

        /* Check for start of a new container block. */
        if(line->indent < ctx->code_indent_offset  &&
           md_is_container_mark(ctx, line->indent, off, &off, &container))
        {
            if(pivot_line->type == MD_LINE_TEXT  &&  n_parents == ctx->n_containers  &&
                        (off >= ctx->size || ISNEWLINE(off))  &&  container.ch != _T('>'))
            {
                /* Noop. List mark followed by a blank line cannot interrupt a paragraph. */
            } else if(pivot_line->type == MD_LINE_TEXT  &&  n_parents == ctx->n_containers  &&
                        ISANYOF2_(container.ch, _T('.'), _T(')'))  &&  container.start != 1)
            {
                /* Noop. Ordered list cannot interrupt a paragraph unless the start index is 1. */
            } else {
                total_indent += container.contents_indent - container.mark_indent;
                line->indent = md_line_indentation(ctx, total_indent, off, &off);
                total_indent += line->indent;

                line->beg = off;
                line->data = container.ch;

                /* Some of the following whitespace actually still belongs to the mark. */
                if(off >= ctx->size || ISNEWLINE(off)) {
                    container.contents_indent++;
                } else if(line->indent <= ctx->code_indent_offset) {
                    container.contents_indent += line->indent;
                    line->indent = 0;
                } else {
                    container.contents_indent += 1;
                    line->indent--;
                }

                if(n_brothers + n_children == 0)
                    pivot_line = &md_dummy_blank_line;

                if(n_children == 0)
                    MD_CHECK(md_leave_child_containers(ctx, n_parents + n_brothers));

                n_children++;
                MD_CHECK(md_push_container(ctx, &container));
                continue;
            }
        }

        /* Check whether we are table continuation. */
        if(pivot_line->type == MD_LINE_TABLE  &&  n_parents == ctx->n_containers) {
            line->type = MD_LINE_TABLE;
            break;
        }

        /* Check for ATX header. */
        if(line->indent < ctx->code_indent_offset  &&
                off < ctx->size  &&  CH(off) == _T('#'))
        {
            unsigned level;

            if(md_is_atxheader_line(ctx, off, &line->beg, &off, &level)) {
                line->type = MD_LINE_ATXHEADER;
                line->data = level;
                break;
            }
        }

        /* Check whether we are starting code fence. */
        if(line->indent < ctx->code_indent_offset  &&
                off < ctx->size  &&  ISANYOF2(off, _T('`'), _T('~')))
        {
            if(md_is_opening_code_fence(ctx, off, &off)) {
                line->type = MD_LINE_FENCEDCODE;
                line->data = 1;
                line->enforce_new_block = TRUE;
                break;
            }
        }

        /* Check for start of raw HTML block. */
        if(off < ctx->size  &&  CH(off) == _T('<')
            &&  !(ctx->parser.flags & MD_FLAG_NOHTMLBLOCKS))
        {
            ctx->html_block_type = md_is_html_block_start_condition(ctx, off);

            /* HTML block type 7 cannot interrupt paragraph. */
            if(ctx->html_block_type == 7  &&  pivot_line->type == MD_LINE_TEXT)
                ctx->html_block_type = 0;

            if(ctx->html_block_type > 0) {
                /* The line itself also may immediately close the block. */
                if(md_is_html_block_end_condition(ctx, off, &off) == ctx->html_block_type) {
                    /* Make sure this is the last line of the block. */
                    ctx->html_block_type = 0;
                }

                line->enforce_new_block = TRUE;
                line->type = MD_LINE_HTML;
                break;
            }
        }

        /* Check for table underline. */
        if((ctx->parser.flags & MD_FLAG_TABLES)  &&  pivot_line->type == MD_LINE_TEXT
            &&  off < ctx->size  &&  ISANYOF3(off, _T('|'), _T('-'), _T(':'))
            &&  n_parents == ctx->n_containers)
        {
            unsigned col_count;

            if(ctx->current_block != NULL  &&  ctx->current_block->n_lines == 1  &&
                md_is_table_underline(ctx, off, &off, &col_count))
            {
                line->data = col_count;
                line->type = MD_LINE_TABLEUNDERLINE;
                break;
            }
        }

        /* By default, we are normal text line. */
        line->type = MD_LINE_TEXT;
        if(pivot_line->type == MD_LINE_TEXT  &&  n_brothers + n_children == 0) {
            /* Lazy continuation. */
            n_parents = ctx->n_containers;
        }

        /* Check for task mark. */
        if((ctx->parser.flags & MD_FLAG_TASKLISTS)  &&  n_brothers + n_children > 0  &&
           ISANYOF_(ctx->containers[ctx->n_containers-1].ch, _T("-+*.)")))
        {
            OFF tmp = off;

            while(tmp < ctx->size  &&  tmp < off + 3  &&  ISBLANK(tmp))
                tmp++;
            if(tmp + 2 < ctx->size  &&  CH(tmp) == _T('[')  &&
               ISANYOF(tmp+1, _T("xX "))  &&  CH(tmp+2) == _T(']')  &&
               (tmp + 3 == ctx->size  ||  ISBLANK(tmp+3)  ||  ISNEWLINE(tmp+3)))
            {
                MD_CONTAINER* task_container = (n_children > 0 ? &ctx->containers[ctx->n_containers-1] : &container);
                task_container->is_task = TRUE;
                task_container->task_mark_off = tmp + 1;
                off = tmp + 3;
                while(off < ctx->size  &&  ISWHITESPACE(off))
                    off++;
                line->beg = off;
            }
        }

        break;
    }

    /* Scan for end of the line. */
    /* Optimization: Use some loop unrolling. */
    while(off + 3 < ctx->size  &&  !ISNEWLINE(off+0)  &&  !ISNEWLINE(off+1)
                               &&  !ISNEWLINE(off+2)  &&  !ISNEWLINE(off+3))
        off += 4;
    while(off < ctx->size  &&  !ISNEWLINE(off))
        off++;

    /* Set end of the line. */
    line->end = off;

    /* But for ATX header, we should exclude the optional trailing mark. */
    if(line->type == MD_LINE_ATXHEADER) {
        OFF tmp = line->end;
        while(tmp > line->beg && ISBLANK(tmp-1))
            tmp--;
        while(tmp > line->beg && CH(tmp-1) == _T('#'))
            tmp--;
        if(tmp == line->beg || ISBLANK(tmp-1) || (ctx->parser.flags & MD_FLAG_PERMISSIVEATXHEADERS))
            line->end = tmp;
    }

    /* Trim trailing spaces. */
    if(line->type != MD_LINE_INDENTEDCODE  &&  line->type != MD_LINE_FENCEDCODE  && line->type != MD_LINE_HTML) {
        while(line->end > line->beg && ISBLANK(line->end-1))
            line->end--;
    }

    /* Eat also the new line. */
    if(off < ctx->size && CH(off) == _T('\r'))
        off++;
    if(off < ctx->size && CH(off) == _T('\n'))
        off++;

    *p_end = off;

    /* If we belong to a list after seeing a blank line, the list is loose. */
    if(prev_line_has_list_loosening_effect  &&  line->type != MD_LINE_BLANK  &&  n_parents + n_brothers > 0) {
        MD_CONTAINER* c = &ctx->containers[n_parents + n_brothers - 1];
        if(c->ch != _T('>')) {
            MD_BLOCK* block = (MD_BLOCK*) (((char*)ctx->block_bytes) + c->block_byte_off);
            block->flags |= MD_BLOCK_LOOSE_LIST;
        }
    }

    /* Leave any containers we are not part of anymore. */
    if(n_children == 0  &&  n_parents + n_brothers < ctx->n_containers)
        MD_CHECK(md_leave_child_containers(ctx, n_parents + n_brothers));

    /* Enter any container we found a mark for. */
    if(n_brothers > 0) {
        MD_ASSERT(n_brothers == 1);
        MD_CHECK(md_push_container_bytes(ctx, MD_BLOCK_LI,
                    ctx->containers[n_parents].task_mark_off,
                    (ctx->containers[n_parents].is_task ? CH(ctx->containers[n_parents].task_mark_off) : 0),
                    MD_BLOCK_CONTAINER_CLOSER));
        MD_CHECK(md_push_container_bytes(ctx, MD_BLOCK_LI,
                    container.task_mark_off,
                    (container.is_task ? CH(container.task_mark_off) : 0),
                    MD_BLOCK_CONTAINER_OPENER));
        ctx->containers[n_parents].is_task = container.is_task;
        ctx->containers[n_parents].task_mark_off = container.task_mark_off;
    }

    if(n_children > 0)
        MD_CHECK(md_enter_child_containers(ctx, n_children));

abort:
    return ret;
}

static int
md_process_line(MD_CTX* ctx, const MD_LINE_ANALYSIS** p_pivot_line, MD_LINE_ANALYSIS* line)
{
    const MD_LINE_ANALYSIS* pivot_line = *p_pivot_line;
    int ret = 0;

    /* Blank line ends current leaf block. */
    if(line->type == MD_LINE_BLANK) {
        MD_CHECK(md_end_current_block(ctx));
        *p_pivot_line = &md_dummy_blank_line;
        return 0;
    }

    if(line->enforce_new_block)
        MD_CHECK(md_end_current_block(ctx));

    /* Some line types form block on their own. */
    if(line->type == MD_LINE_HR || line->type == MD_LINE_ATXHEADER) {
        MD_CHECK(md_end_current_block(ctx));

        /* Add our single-line block. */
        MD_CHECK(md_start_new_block(ctx, line));
        MD_CHECK(md_add_line_into_current_block(ctx, line));
        MD_CHECK(md_end_current_block(ctx));
        *p_pivot_line = &md_dummy_blank_line;
        return 0;
    }

    /* MD_LINE_SETEXTUNDERLINE changes meaning of the current block and ends it. */
    if(line->type == MD_LINE_SETEXTUNDERLINE) {
        MD_ASSERT(ctx->current_block != NULL);
        ctx->current_block->type = MD_BLOCK_H;
        ctx->current_block->data = line->data;
        ctx->current_block->flags |= MD_BLOCK_SETEXT_HEADER;
        MD_CHECK(md_add_line_into_current_block(ctx, line));
        MD_CHECK(md_end_current_block(ctx));
        if(ctx->current_block == NULL) {
            *p_pivot_line = &md_dummy_blank_line;
        } else {
            /* This happens if we have consumed all the body as link ref. defs.
             * and downgraded the underline into start of a new paragraph block. */
            line->type = MD_LINE_TEXT;
            *p_pivot_line = line;
        }
        return 0;
    }

    /* MD_LINE_TABLEUNDERLINE changes meaning of the current block. */
    if(line->type == MD_LINE_TABLEUNDERLINE) {
        MD_ASSERT(ctx->current_block != NULL);
        MD_ASSERT(ctx->current_block->n_lines == 1);
        ctx->current_block->type = MD_BLOCK_TABLE;
        ctx->current_block->data = line->data;
        MD_ASSERT(pivot_line != &md_dummy_blank_line);
        ((MD_LINE_ANALYSIS*)pivot_line)->type = MD_LINE_TABLE;
        MD_CHECK(md_add_line_into_current_block(ctx, line));
        return 0;
    }

    /* The current block also ends if the line has different type. */
    if(line->type != pivot_line->type)
        MD_CHECK(md_end_current_block(ctx));

    /* The current line may start a new block. */
    if(ctx->current_block == NULL) {
        MD_CHECK(md_start_new_block(ctx, line));
        *p_pivot_line = line;
    }

    /* In all other cases the line is just a continuation of the current block. */
    MD_CHECK(md_add_line_into_current_block(ctx, line));

abort:
    return ret;
}

static int
md_process_doc(MD_CTX *ctx)
{
    const MD_LINE_ANALYSIS* pivot_line = &md_dummy_blank_line;
    MD_LINE_ANALYSIS line_buf[2];
    MD_LINE_ANALYSIS* line = &line_buf[0];
    OFF off = 0;
    int ret = 0;

    MD_ENTER_BLOCK(MD_BLOCK_DOC, NULL);

    while(off < ctx->size) {
        if(line == pivot_line)
            line = (line == &line_buf[0] ? &line_buf[1] : &line_buf[0]);

        MD_CHECK(md_analyze_line(ctx, off, &off, pivot_line, line));
        MD_CHECK(md_process_line(ctx, &pivot_line, line));
    }

    md_end_current_block(ctx);

    MD_CHECK(md_build_ref_def_hashtable(ctx));

    /* Process all blocks. */
    MD_CHECK(md_leave_child_containers(ctx, 0));
    MD_CHECK(md_process_all_blocks(ctx));

    MD_LEAVE_BLOCK(MD_BLOCK_DOC, NULL);

abort:

#if 0
    /* Output some memory consumption statistics. */
    {
        char buffer[256];
        sprintf(buffer, "Alloced %u bytes for block buffer.",
                    (unsigned)(ctx->alloc_block_bytes));
        MD_LOG(buffer);

        sprintf(buffer, "Alloced %u bytes for containers buffer.",
                    (unsigned)(ctx->alloc_containers * sizeof(MD_CONTAINER)));
        MD_LOG(buffer);

        sprintf(buffer, "Alloced %u bytes for marks buffer.",
                    (unsigned)(ctx->alloc_marks * sizeof(MD_MARK)));
        MD_LOG(buffer);

        sprintf(buffer, "Alloced %u bytes for aux. buffer.",
                    (unsigned)(ctx->alloc_buffer * sizeof(MD_CHAR)));
        MD_LOG(buffer);
    }
#endif

    return ret;
}


/********************
 ***  Public API  ***
 ********************/

int
md_parse(const MD_CHAR* text, MD_SIZE size, const MD_PARSER* parser, void* userdata)
{
    MD_CTX ctx;
    int i;
    int ret;

    if(parser->abi_version != 0) {
        if(parser->debug_log != NULL)
            parser->debug_log("Unsupported abi_version.", userdata);
        return -1;
    }

    /* Setup context structure. */
    memset(&ctx, 0, sizeof(MD_CTX));
    ctx.text = text;
    ctx.size = size;
    memcpy(&ctx.parser, parser, sizeof(MD_PARSER));
    ctx.userdata = userdata;
    ctx.code_indent_offset = (ctx.parser.flags & MD_FLAG_NOINDENTEDCODEBLOCKS) ? (OFF)(-1) : 4;
    md_build_mark_char_map(&ctx);
    ctx.doc_ends_with_newline = (size > 0  &&  ISNEWLINE_(text[size-1]));
    ctx.max_ref_def_output = 16 * MIN(size, (MD_SIZE)(1024 * 1024 / 16));

    /* Reset all mark stacks and lists. */
    for(i = 0; i < (int) SIZEOF_ARRAY(ctx.opener_stacks); i++)
        ctx.opener_stacks[i].top = -1;
    ctx.ptr_stack.top = -1;
    ctx.unresolved_link_head = -1;
    ctx.unresolved_link_tail = -1;
    ctx.table_cell_boundaries_head = -1;
    ctx.table_cell_boundaries_tail = -1;

    /* All the work. */
    ret = md_process_doc(&ctx);

    /* Clean-up. */
    md_free_ref_defs(&ctx);
    md_free_ref_def_hashtable(&ctx);
    free(ctx.buffer);
    free(ctx.marks);
    free(ctx.block_bytes);
    free(ctx.containers);

    return ret;
}
#line 20 "preview/renderer.cpp"

// Keep the vendored parser's implementation macros local to this include.
#undef ADD_MARK
#undef ADD_MARK_
#undef ASTERISK_OPENERS_oc_mod3_0
#undef ASTERISK_OPENERS_oc_mod3_1
#undef ASTERISK_OPENERS_oc_mod3_2
#undef ASTERISK_OPENERS_oo_mod3_0
#undef ASTERISK_OPENERS_oo_mod3_1
#undef ASTERISK_OPENERS_oo_mod3_2
#undef BRACKET_OPENERS
#undef CH
#undef CHAR
#undef CODESPAN_MARK_MAXLEN
#undef DOLLAR_OPENERS
#undef IS_MARK_CHAR
#undef IS_UTF16_SURROGATE_HI
#undef IS_UTF16_SURROGATE_LO
#undef ISALNUM
#undef ISALNUM_
#undef ISALPHA
#undef ISALPHA_
#undef ISANYOF
#undef ISANYOF_
#undef ISANYOF2
#undef ISANYOF2_
#undef ISANYOF3
#undef ISANYOF3_
#undef ISASCII
#undef ISASCII_
#undef ISBLANK
#undef ISBLANK_
#undef ISCNTRL
#undef ISCNTRL_
#undef ISDIGIT
#undef ISDIGIT_
#undef ISIN_
#undef ISLOWER
#undef ISLOWER_
#undef ISNEWLINE
#undef ISNEWLINE_
#undef ISPUNCT
#undef ISPUNCT_
#undef ISUNICODEPUNCT
#undef ISUNICODEPUNCTBEFORE
#undef ISUNICODEWHITESPACE
#undef ISUNICODEWHITESPACE_
#undef ISUNICODEWHITESPACEBEFORE
#undef ISUPPER
#undef ISUPPER_
#undef ISWHITESPACE
#undef ISWHITESPACE_
#undef ISXDIGIT
#undef ISXDIGIT_
#undef MD_ANALYZE_NOSKIP_EMPH
#undef MD_ASSERT
#undef MD_BLOCK_CONTAINER
#undef MD_BLOCK_CONTAINER_CLOSER
#undef MD_BLOCK_CONTAINER_OPENER
#undef MD_BLOCK_LOOSE_LIST
#undef MD_BLOCK_SETEXT_HEADER
#undef MD_BUILD_ATTR_NO_ESCAPES
#undef MD_CHECK
#undef MD_ENTER_BLOCK
#undef MD_ENTER_SPAN
#undef MD_FALLTHROUGH
#undef MD_FNV1A_BASE
#undef MD_FNV1A_PRIME
#undef MD_LEAVE_BLOCK
#undef MD_LEAVE_SPAN
#undef MD_LOG
#undef MD_MARK_AUTOLINK
#undef MD_MARK_AUTOLINK_MISSING_MAILTO
#undef MD_MARK_CLOSER
#undef MD_MARK_EMPH_MOD3_0
#undef MD_MARK_EMPH_MOD3_1
#undef MD_MARK_EMPH_MOD3_2
#undef MD_MARK_EMPH_MOD3_MASK
#undef MD_MARK_EMPH_OC
#undef MD_MARK_HASNESTEDBRACKETS
#undef MD_MARK_OPENER
#undef MD_MARK_POTENTIAL_CLOSER
#undef MD_MARK_POTENTIAL_OPENER
#undef MD_MARK_RESOLVED
#undef MD_MARK_VALIDPERMISSIVEAUTOLINK
#undef MD_TEMP_BUFFER
#undef MD_TEXT
#undef MD_TEXT_INSECURE
#undef MD_UNREACHABLE
#undef MD_UNUSED
#undef md_strchr
#undef OFF
#undef SIZEOF_ARRAY
#undef STR
#undef STRINGIZE
#undef STRINGIZE_
#undef SZ
#undef TABLE_MAXCOLCOUNT
#undef TILDE_OPENERS_1
#undef TILDE_OPENERS_2
#undef UNDERSCORE_OPENERS_oc_mod3_0
#undef UNDERSCORE_OPENERS_oc_mod3_1
#undef UNDERSCORE_OPENERS_oc_mod3_2
#undef UNDERSCORE_OPENERS_oo_mod3_0
#undef UNDERSCORE_OPENERS_oo_mod3_1
#undef UNDERSCORE_OPENERS_oo_mod3_2
#undef UTF16_DECODE_SURROGATE
#pragma pop_macro("MIN")
#pragma pop_macro("MAX")
#pragma pop_macro("_T")
#pragma pop_macro("MD4C_USE_UTF16")
#line 1297 "notepad4-embedded-sidebar.wh.cpp"
