# Liquid Glass Taskbar（液态玻璃任务栏）

<div align="center">

**基于 Flutter + Windows 原生 Win32 / Shader 构建的液态玻璃风格 Windows 桌面任务栏。**

[![Platform: Windows](https://img.shields.io/badge/Windows-10%2F11%20x64-0078D4.svg)](#环境要求)
[![Flutter](https://img.shields.io/badge/Flutter-Windows-02569B.svg)](#从源码构建)

</div>

---

## 核心特性

### 1. 实时液态玻璃渲染与光学调节
- 基于 `liquid_glass_widgets` 与自定义 GLSL Fragment Shaders（`shaders/popup_liquid_glass.frag`、`shaders/taskbar_indicator_lens.frag`）实现折射、磨砂、色散与高光边缘效果。
- 内置 4 套光学预设：
  - **iOS 27**（默认）
  - **Crystal**（通透水晶）
  - **Frosted**（柔雾磨砂）
  - **Obsidian**（暗色黑曜石）
- 支持实时调节模糊、磨砂与不透明度、厚度、折射率、色散、光照强度、饱和度、染色透明度及深/浅玻璃外观。

### 2. 胶囊任务栏与透镜果冻交互
- 可自定义胶囊宽度（含自动宽度）、高度、圆角半径、底部边距、图标大小与间距、弹窗缩放。
- 图标悬停放大与透镜捏合效应（`hoverMagnification` / `lensPinchStrength`）以及 **2D 果冻物理弹性动画**（`enableJellyPhysics`）。
- 支持应用窗口分组、多实例子窗口预览（`liquid_window_preview.dart`）、悬停提示（`taskbar_tooltip.cpp`）与固定应用管理。

### 3. 全套液态玻璃桌面弹窗与系统集成
- **开始菜单**（`liquid_start_menu.dart`）
- **Everything 全盘搜索框**（`liquid_everything_search.dart`、`everything_search.cpp`）：零外置 DLL 直连 Everything IPC2，支持任务栏搜索图标与 `Win+S` 全局呼出、分类筛选、排序切换及本地应用混排
- **控制中心**（`liquid_control_center.dart`）
- **音量弹窗与音频输出设备切换**（`liquid_volume_popup.dart`）
- **系统托盘与溢出面板代理**（`system_tray_area.dart`、`liquid_tray_overflow.dart`、`tray_proxy.cpp`）
- **Win+X 快捷菜单与右键菜单**（`liquid_winx_menu.dart`、`liquid_context_menu.dart`）
- 支持隐藏原生任务栏（`hideNativeTaskbar`）、对齐系统浮窗（`alignSystemFlyouts`）、从截图采集排除（`excludeFromCapture`），以及通过全局快捷键联动 Clash Verge Rev 代理模式切换。

### 4. 独立设置面板与自解压安装器
- 内置独立液态玻璃设置界面（`lib/settings/liquid_glass_settings_app.dart`）。
- `installer/` 目录提供基于 C++ 的自解压安装器打包源码（`sfx_bootstrapper.cpp`、`pack_installer.cpp`）与安装界面（`lib/installer/liquid_glass_installer_app.dart`）。

### 5. 桌面体验增强（开始菜单 / 固定项 / Clash 面板）
- **开始菜单系统头像与用户名**：通过原生 `GetUserNameExW(NameDisplay)`（回退到登录界面显示名 / SAM 账户名）读取真实显示名，并按当前用户 SID 从 `HKLM\...\AccountPicture\Users` 注册表与 `C:\Users\Public\AccountPictures` 读取系统头像；开始菜单底部显示真实头像与完整用户名（如 `HKX BPL`），头像不可用时回退首字母渐变徽标。
- **任务栏固定与开始菜单固定相互独立**：任务栏右键菜单与开始菜单右键菜单分别提供「固定/取消固定到任务栏」「固定/取消固定到开始菜单」，开始菜单固定项保存在独立的 `start_pinned_apps.json`（旧版任务栏固定项首次启动时自动迁移为开始菜单固定项）；右键菜单还支持「打开」「打开文件位置」「固定/取消固定到任务栏」「从开始菜单取消固定」等操作，应用列表、搜索结果与最近应用同样支持右键。
- **修复固定快捷方式快捷角标**：固定图标改用 `IShellItemImageFactory(SIIGBF_ICONONLY)` / `ExtractIconEx` 直接取源图标，不再对 `.lnk` 走 `SHGetFileInfoW`，任务栏固定项与开始菜单固定项均不再出现小箭头角标。
- **开始菜单自由拖动排序与 Android 式 APP 文件夹**：已固定项支持按住拖动重排（带插入位置指示线与 2D 果冻拖拽浮层）；把应用拖到另一个应用上即可合并为文件夹，拖入文件夹即加入其中；点击文件夹以缩放+淡入动画展开子面板，支持「返回 / 重命名 / 解散」、右键「移出文件夹」，仅剩 1 个应用时自动解散并回到网格；布局持久化到 `start_pinned_apps.json` 的 `{type:'app'}` / `{type:'folder', apps:[...]}` 结构。
- **Clash「代理模式」全屏子面板**：在控制中心点击「代理模式」卡片，代理面板铺满整个控制中心，左上角提供「返回」按钮；面板内可查看订阅流量（剩余流量 / 已用 / 总量 / 到期时间与进度条）、切换代理分组并点击切换节点，亦可在标题栏快捷切换规则 / 全局 / 直连。优先通过 Clash 外部控制器 REST（`GET/PUT /proxies`，支持 FlClash / Clash Verge Rev 等）实时切换；当 FlClash 未开启外部控制器时，自动回退读取其 `config.yaml` 节点组与 `database.sqlite` 订阅读量，并将所选节点写回 `profiles.selected_map`（提示「下次加载配置后生效」）。

### 6. 细节打磨（右键菜单玻璃 / 控制器密钥 / 动画 / 尺寸 / 拼音搜索）
- **右键菜单液态玻璃与模糊**：开始菜单与重命名对话框的右键菜单改用 `ClipPath(RoundedSuperellipseBorder)` + `BackdropFilter(ImageFilter.blur)` + 半透明渐变、高光描边与投影的玻璃面板，选项悬停为液态玻璃气泡；任务栏 / 图标右键菜单与控制中心弹层同样接入弹窗玻璃模糊参数（`toPopoverSettings`）。
- **代理面板控制器连接入口（控制密钥）**：代理子面板标题栏新增钥匙图标按钮（已连接为绿色 / 手动配置为蓝色 / 未配置为灰色），文件回退模式底部提供「填写密钥」、空状态提供「填写控制密钥」。点击进入铺满面板的「控制器连接」页：可填写外部控制器地址（如 `127.0.0.1:9090`）与控制密钥（默认密文，可点击眼睛显示），「保存并连接」会持久化到 `%LOCALAPPDATA%\LiquidGlassTaskbar\clash_controller.json` 并立即探活（成功显示控制器版本，密钥错误提示「控制密钥不正确（HTTP 401）」）；「清除」可恢复自动检测；页面内附 FlClash（设置 → 外部控制）与 Clash Verge Rev（设置 → Clash 设置 → 外部控制器）的开启路径说明。非激活面板通过原生 `setOverlayFocus` 临时获取键盘焦点以便输入，离开页面后自动释放。
- **修复弹窗打开抖动**：`LiquidPopupShell` 的入场 / 退场动画由欠阻尼弹簧（会围绕 1.0 振荡回摆）改为单调有界的 `easeOutCubic`（300ms）/ `easeInCubic`（190ms），位移与缩放值都做上限钳制，开始菜单、控制中心等弹窗出现后一次到位，不再抖动。
- **开始菜单多档尺寸**：新增「紧凑 / 标准 / 大 / 特大」四档预设（`StartMenuSize` + `StartMenuLayoutSpec`），分别定义面板宽高、圆角、图标缩放、网格列数、文件夹列数、字母跳转列数与宽高比；设置页「布局」中「开始菜单尺寸」可直接切换（带迷你列数预览与规格摘要），持久化到 `config.json` 的 `startMenuSize` 字段。
- **开始菜单拼音搜索**：新增 `lib/utils/pinyin_search.dart`（基于 `lpinyin`，缓存索引），支持全拼（`geilijiasuqi`）与首字母（`gljsq`）、多关键词，按匹配度分级（完全匹配 > 前缀 > 包含）并与原生文本匹配结果合并排序；兼容中文输入法组词状态（如微软拼音带撇号分隔的 `g'l'j's'q`），组词过程中即实时筛选无需等待候选上屏，搜索框提示更新为「搜索应用 / 拼音」。

---

## 环境要求

- **操作系统**：Windows 10 / 11（`x64`）
- **开发环境**（从源码构建）：
  - Flutter SDK（Dart SDK `^3.13.0`，见 [pubspec.yaml](pubspec.yaml)）
  - Visual Studio（含「使用 C++ 的桌面开发」工作负载）

---

## 从源码构建与运行

```powershell
# 获取依赖
flutter pub get

# 运行静态检查与测试
flutter analyze
flutter test

# 构建 Windows Release 版本
flutter build windows --release

# 启动已构建的 Release 程序
.\run_taskbar.ps1
```

---

## 目录结构

```text
lib/
  main.dart                             程序入口
  models/taskbar_models.dart            窗口、托盘、控制中心与光学参数模型
  services/native_bridge.dart           Dart ↔ Windows 原生桥接通信
  widgets/                              任务栏、透镜指示器、开始菜单、控制中心、托盘与弹窗组件
  settings/                             液态玻璃设置中心界面
  installer/                            安装向导界面
shaders/
  popup_liquid_glass.frag               弹窗液态玻璃着色器
  taskbar_indicator_lens.frag           任务栏指示器透镜着色器
windows/runner/
  desktop_capture.*                     桌面背景采集
  everything_search.*                   Everything IPC2 后台全盘搜索与搜索图标图集
  taskbar_shell.*                       任务栏壳与窗口枚举管理
  shell_panels.*                        系统面板协同与对齐
  tray_proxy.*                          系统托盘代理
  taskbar_tooltip.*                     原生悬停提示
  installer_backend.*                   安装/卸载后端逻辑
installer/                              自解压安装器（SFX）打包工具与引导源码
assets/                                 图片与图标资源
```

---

## 仓库说明

- 编译产物（`/build/`、`/dist/`）与本地开发缓存已在 [.gitignore](.gitignore) 中忽略。
- 控制中心代理模式切换支持全局快捷键触发 Clash Verge Rev，同时提供代理模式子面板：开启外部控制器（`external-controller` + `secret`）时通过本地 REST 接口实时读取节点、流量并切换节点；未开启时对 FlClash 回退读取本地配置与数据库（仅本机回环访问，不联网）。
- 本地固定布局与配置存放于 `%LOCALAPPDATA%\LiquidGlassTaskbar`：`pinned_apps.json`（任务栏固定）、`start_pinned_apps.json`（开始菜单固定与文件夹布局）、`config.json`、`clash_controller.json`（可选：手动配置的 Clash 外部控制器地址与密钥，删除或清除后回退自动检测）。
