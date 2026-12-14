# Sidebar — Windows 内嵌侧栏与多窗格

一组面向 Windows 11 x64 的 Windhawk Mod，为原生应用扩展界面。各 Mod 独立安装、更新和启停，无需修改宿主可执行文件或另行启动替代应用。

## Mod 概览

| Mod | 功能 | 源码 | 使用说明 |
| --- | --- | --- | --- |
| Notepad4 内嵌侧栏 | 左侧多文档标签、右侧 Markdown 实时预览 | [源码](notepad4-embedded-sidebar.wh.cpp) | [说明](docs/notepad4-embedded-sidebar.md) |
| 资源管理器多窗格 | 原生 Explorer 双窗格、四窗格、Listary Quick Switch 联动 | [源码](explorer-multipane.wh.cpp) | [说明](docs/explorer-multipane.md) |
| mpv.net 播放列表侧栏 | 右侧播放列表、搜索、递归添加文件夹、已播放条目总时长 | [源码](mpvnet-sidebar.wh.cpp) | [说明](docs/mpvnet-sidebar.md) |

## 安装与更新

1. 安装或运行 [Windhawk](https://windhawk.net/)（安装版或便携版）。
2. 在 Windhawk 中选择「新建 Mod」，粘贴对应单文件源码，按实际环境核对 `@include` 和 `@architecture`。
3. 编译并启用；如果全局进程排除列表为 `*`，在全局包含列表中加入对应宿主进程。

更新时替换对应 Mod 的源码并重新编译，保留实际需要的宿主路径设置。版本以源码顶部的 `@version` 为准；详细功能、设置及兼容性见各 Mod 说明。

### 一键更新便携版

首次安装后，在仓库的 `master` 分支用 64 位 PowerShell 7.3 或更高版本运行 [更新脚本](Update-Sidebar.ps1)。

```powershell
.\Update-Sidebar.ps1
```

脚本自动定位正在运行的 Windhawk 便携版，快进到 `origin/master`，默认检查仓库内全部 Mod。只重新编译有变化的本地 Mod（`local@`），旧版源码、配置和 DLL 备份至 Windhawk 的 `AppData\Backups`。更新保留启停状态、宿主路径和设置。热重载可能重置临时分栏，请先保存需要的工作区。

只更新一个 Mod 时加 `-Mod explorer-multipane`。Windhawk 未运行时可用 `-WindhawkPath 'D:\Windhawk-Portable'` 指定便携版目录。

## 仓库维护

每个 Mod 对应一个根目录单文件源码和一份 `docs/` 下的说明文档。维护规则见 [AGENTS.md](AGENTS.md)。
