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
- **开始菜单拼音搜索**：新增 `lib/utils/pinyin_search.dart`（基于 `lpinyin`，缓存索引），支持全拼（`geilijiasuqi`）与首字母（`gljsq`）、多关键词，按匹配度分级（完全匹配 > 前缀 > 包含）并与原生文本匹配结果合并排序；兼容中文输入法组词状态（如微软拼音带撇号分隔的 `g'l'j's'q`），组词过程中即实时筛选无需等待候选上屏，搜索框提示为「搜索」。

### 7. 第三轮打磨（弹窗底边 / 右键玻璃 / 代理滚动 / 设置入口 / 显示桌面）
- **彻底消除弹窗下方残留抖动**：`LiquidPopupShell` 的玻璃底板改为按物理像素对齐、底部锚定的布局式生长（不再对玻璃底板应用亚像素 `Transform.scale` 或纵向位移），尺寸每帧取整到物理像素；前景内容仍走 GPU-only 缩放与透明度淡入。开始菜单、控制中心等弹窗的上下边缘逐帧稳定，顶边单调缓入、底边像素零抖动。
- **任务栏 / 固定图标右键菜单液态玻璃**：新增 `LiquidFrostedGlassSurface`，在捕获的桌面底层之上叠加真正的 `BackdropFilter` 高斯模糊、蓝紫半透明渐变、高光描边、顶部镜面高光、底部内反光与悬浮阴影；任务栏右键菜单与图标（含固定图标）右键菜单均启用该磨砂玻璃表面，在纯白或浅色窗口上也呈现明显的液态玻璃质感。
- **代理面板可滚动查看全部分组与节点**：代理组标签行支持鼠标滚轮横向翻页、鼠标按住拖动，并在两侧溢出时显示左右箭头；节点列表支持滚轮/鼠标拖动并带细滚动条；在流量卡片等上半区域滚动滚轮也会联动下方节点列表，不再出现「滑不动、看不到更多规则/节点」的情况。
- **设置侧栏独立「开始菜单尺寸」入口**：将多档位尺寸切换从「胶囊与图标」页移出，放到设置侧栏「布局与交互」分组下新增的「开始菜单尺寸」页面，包含紧凑 / 标准 / 大 / 特大四档预览卡片与当前规格摘要（面板尺寸、圆角、图标缩放、网格/文件夹/字母索引列数）。
- **任务栏「显示桌面」按钮**：在任务栏最右侧（含其他软件最大化/分屏、开启自动平铺的停靠模式下）新增与原生 Windows 一致的细条「显示桌面」按钮，悬停变宽高亮并显示提示；点击一次最小化全部窗口（调用 Explorer `IShellDispatch4::ToggleDesktop`，兼容最大化、分屏与无边框全屏窗口，并带进程内枚举回退），再点一次恢复全部窗口。

### 8. 第四轮升级（显示桌面开关 / 代理排序与双列 / 模式切换 / 最近安装隐藏 / 开始菜单大尺寸适配）
- **显示桌面按钮开关**：设置 → 胶囊与图标中，在「锁定任务栏」上方新增「显示桌面按钮」启用开关（`showDesktopButton`，默认开启并持久化到 `config.json`）；关闭后任务栏最右侧不再显示显示桌面按钮。
- **代理面板分组顺序对齐 FlClash**：原生 `QueryClashPanelSnapshot` 读取 FlClash 活动配置 `config.yaml` 的 `proxy-groups` 顺序重排 `/proxies` 返回的分组，使二级页面分组标签顺序与 FlClash 保持一致（`GLOBAL` 保持在末尾）。
- **规则/分组右键置顶**：代理面板内右键任意分组标签可「置顶分组 / 取消置顶」，右键任意节点可「置顶节点 / 取消置顶」，置顶项显示图钉标记并排在前面（会话内生效）。
- **节点双列显示**：代理面板标题栏新增「单列 / 双列」布局切换按钮，双列模式将节点以两列网格排布，便于快速浏览大量节点。
- **修复规则 / 全局 / 直连切换**：原生 `setClashMode` 改为在平台线程同步调用外部控制器 `PATCH /configs {"mode": ...}`（与节点切换一致的同步路径），返回真实结果并在切换后回读实时模式刷新界面，不再只做本地乐观更新。
- **最近安装右键隐藏**：开始菜单「最近安装」区域右键菜单新增「隐藏」，隐藏后的应用立即从最近安装区域移除（本次运行期间保持隐藏）。
- **开始菜单大尺寸布局适配**：四档尺寸不再只等比放大：紧凑 5 列、标准 6 列、大 7 列、特大 8 列；图标/字号缩放收敛为 1.00 / 1.10 / 1.20 / 1.30，同时增大文件夹列数（4/5/6/7）、字母索引列数（7/8/10/12）与「最近安装」列数（2/2/4/4，大/特大显示两行最多 8 个最近应用），使更大面板显示更多应用而不是单纯放大旧布局。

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
- 控制中心代理模式切换优先通过外部控制器 REST 接口（`GET/PATCH /configs`）完成「规则 / 全局 / 直连」切换并读取真实模式；手动覆盖地址不可用时会自动回退到自动检测到的控制器（FlClash 外部控制器默认 `127.0.0.1:9090`，`7890` 是混合代理端口而非控制器端口），控制器连接页也会优先填入可用地址并在保存时自动纠正。代理模式子面板通过本地 REST 实时读取流量、分组与节点并切换节点；未开启时对 FlClash 回退读取本地配置与数据库（仅本机回环访问，不联网）。
- 任务栏图标右键菜单、开始菜单固定项右键菜单与控制中心 / 任务栏胶囊统一使用 `LiquidPopupGlassPlate` + 任务栏 `toBarSettings()` 液态玻璃材质；开始菜单打开期间任务栏选中透镜固定在 Windows 开始图标上，只有鼠标指向其他图标时才移动，移开后回到开始图标。
- 本地固定布局与配置存放于 `%LOCALAPPDATA%\LiquidGlassTaskbar`：`pinned_apps.json`（任务栏固定）、`start_pinned_apps.json`（开始菜单固定与文件夹布局）、`config.json`、`clash_controller.json`（可选：手动配置的 Clash 外部控制器地址与密钥，删除或清除后回退自动检测）。
