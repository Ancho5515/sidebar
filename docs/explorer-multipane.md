# 资源管理器多窗格

Windows 11 文件资源管理器的 Windhawk 模组。分栏时，左侧使用共享的原生导航树，右侧每格有独立的文件列表、地址栏和状态栏。主窗格保留原生 Explorer 文件列表，附加窗格使用 Windows Shell 浏览器视图。源码可直接交给 Windhawk 编译。

## 安装

1. 在 Windhawk 选择「新建 Mod」，将 [单文件源码](../explorer-multipane.wh.cpp) 全文粘贴到编辑器。
2. 选择「编译 Mod」并启用。模组目标是 `explorer.exe`，编译架构为 `amd64`。
3. 如果 Windhawk 的全局排除规则为 `*`，检查全局包含列表是否允许 `%SystemRoot%\explorer.exe`。便携版与安装版均可使用同一源码。

## 使用

- 默认打开原生单窗格。在 Explorer 窗口中按 `Alt+空格`，从「多窗格」选择左右双窗格、上下双窗格或四窗格。分栏后可用文件列表区上方的四枚布局图标即时切换。选中布局以高亮图标显示。
- 拖动窗格间的竖线或横线调整比例。窗口较窄或较矮时，文件区会临时显示主窗格，窗口恢复空间后分栏重新显示。
- 每格顶部都有同样的无边框导航图标和地址栏。输入路径后按 `Enter` 或点击转到图标。蓝色细线标出当前文件区。鼠标悬停在图标上可查看名称。
- 选中一个文件窗格后，普通左键点击共享导航树中的文件夹图标或名称，当前窗格会打开该目录。点击展开箭头可展开树节点。
- 每格底部显示项目数及选中数，并提供剪切、复制、粘贴和视图切换。文件操作交给 Windows Shell。详细信息与大缩略图可通过最右边的图标切换。主窗格在「此电脑」与普通目录之间切换时，其他窗格保留各自的位置、目录和浏览历史。
- 使用 Listary 的自动快速切换时，先点选要使用的窗格，再返回选目录对话框。Listary 从蓝色细线标记的活动窗格读取当前文件系统目录。
- Explorer 窗口顶部的原生地址栏、搜索、命令栏和预览对应主窗格。附加窗格底部的「在主窗格打开」图标可把该窗格的当前目录送到原生地址栏，也可用来尝试依赖原生路径的外部软件。
- 选择单窗格图标会关闭附加视图，并把空间还给原生文件列表。停用模组也会执行恢复。如果 Explorer 的 UI 线程无法响应卸载，等文件操作结束后重启 Explorer 以完成清理。

## 设置

| 设置 | 行为 |
| --- | --- |
| 初始布局 | 默认为「原生单窗格」。也可主动选择初始分栏，或选择「恢复主目录对应的工作区」。 |
| 保存目录工作区 | 默认关闭。开启后，保存开始分栏时主目录对应的布局、横纵比例及附加窗格目录。将初始布局设为「恢复主目录对应的工作区」可自动读取已保存记录。 |
| 日志 | 在 Windhawk 的模组高级选项启用日志可读取初始化、导航和卸载信息。日常使用保持关闭。 |

同一个窗口的不同原生标签各自保有当前布局与目录。开启持久化后，以开始分栏时的主目录作为工作区键。若两个窗口用相同主目录打开，运行时状态各自独立，最后写入的工作区供下次恢复。Windows 自己负责主窗格和原生标签的会话恢复。

## 兼容性

本机实测环境为 Windows 11 专业版 x64 `26300.10248`、Windhawk `1.7.3`。源码只编译原生 x64，并在运行时检查 Windows 11 客户端 Build 22621 及以上，以及当前窗口的标签和文件视图结构。其他 Build 需要独立验收。文件视图无法识别时使用原生单窗格。导航树联动依赖当前标签提供 `INameSpaceTreeControl`，服务或控件结构不可用时由 Explorer 处理树点击。

新增窗格使用 Shell 提供的菜单、缩略图、选择和文件操作。不同文件夹提供程序及 Shell 扩展的能力可能不同。快速切换对接 Listary 6.3.6.99 的 Explorer 集成。

原生 OLE 拖放、完整右键菜单与各类 Shell 扩展、跨显示器 DPI 及长期运行等场景尚未全面验证。Listary 兼容处理不代表其他第三方软件也能直接识别附加窗格。模组默认单窗格，按需创建附加 Shell 视图，无后台线程或定时轮询。

## 许可声明

MIT License

Copyright (c) 2026 Ancho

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
