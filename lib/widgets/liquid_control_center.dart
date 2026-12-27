import 'package:flutter/gestures.dart';
import 'package:liquid_glass_widgets/liquid_glass_widgets.dart';
import 'package:material_ui/material_ui.dart';

import '../models/taskbar_models.dart';
import '../motion/prism_motion.dart';
import '../motion/prism_popup_unfold.dart';
import 'liquid_bubble_lens.dart';
import 'liquid_popup_surface.dart';

/// Compact iPadOS / macOS-inspired Liquid Glass Control Center replacing
/// Windows 11's native Quick Settings (`Win+A`) flyout:
/// - Top-Left: Wired Ethernet connection status
/// - Top-Right: Direct Bluetooth radio ON/OFF toggle
/// - Bottom-Left: Direct Wi-Fi radio ON/OFF toggle
/// - Bottom-Right: Clash Verge Rev proxy mode segmented bubble (规则 / 全局 / 直连)
/// - Bottom Card: Volume slider + inline audio output device picker
class LiquidControlCenter extends StatefulWidget {
  const LiquidControlCenter({
    required this.isDarkGlass,
    required this.status,
    required this.controlState,
    required this.volume,
    required this.onVolumeChanged,
    required this.onToggleMute,
    required this.onSelectAudioDevice,
    required this.onDisconnectWifi,
    required this.onRunAction,
    this.onToggleWifi,
    this.onToggleBluetooth,
    this.onSelectClashMode,
    this.clashPanelState = const ClashPanelState(),
    this.onRequestClashPanelState,
    this.onSelectClashNode,
    this.onGetClashControllerConfig,
    this.onSaveClashController,
    this.onClearClashController,
    this.pinnedClashGroups = const <String>[],
    this.onPinnedClashGroupsChanged,
    this.pinnedClashNodes = const <String, List<String>>{},
    this.onPinnedClashNodesChanged,
    this.clashDualColumnNodes = false,
    this.onClashDualColumnNodesChanged,
    this.onRequestOverlayFocus,
    this.glassSettings,
    this.targetWidth,
    this.targetHeight,
    this.targetRadius,
    this.contextMenuRadius = 24.0,
    this.enablePopupJellyAnimation = true,
    super.key,
  });

  static const double panelWidth = 352.0;
  static const double panelHeight = 242.0;
  static const double panelRadius = 24.0;

  final bool isDarkGlass;
  final LiquidGlassSettings? glassSettings;
  final double? targetWidth;
  final double? targetHeight;
  final double? targetRadius;
  final double contextMenuRadius;
  final bool enablePopupJellyAnimation;
  final SystemStatus status;
  final ControlCenterState controlState;
  final double volume;
  final ValueChanged<double> onVolumeChanged;
  final VoidCallback onToggleMute;
  final ValueChanged<String> onSelectAudioDevice;
  final VoidCallback onDisconnectWifi;
  final ValueChanged<String> onRunAction;
  final ValueChanged<bool>? onToggleWifi;
  final ValueChanged<bool>? onToggleBluetooth;
  final ValueChanged<String>? onSelectClashMode;
  final ClashPanelState clashPanelState;
  final Future<void> Function()? onRequestClashPanelState;
  final Future<void> Function(String group, String node)? onSelectClashNode;

  /// Loads the saved manual Clash external-controller address/secret.
  final Future<ClashControllerConfig> Function()? onGetClashControllerConfig;

  /// Persists the manual controller address/secret and probes the controller.
  final Future<ClashControllerResult> Function(
    String controller,
    String secret,
  )?
  onSaveClashController;

  /// Clears the manual controller override (back to auto-detection).
  final Future<void> Function()? onClearClashController;

  /// User-pinned proxy group order (most recently pinned first). Null keeps the
  /// native FlClash config order untouched.
  final List<String> pinnedClashGroups;
  final ValueChanged<List<String>>? onPinnedClashGroupsChanged;

  /// Per-group pinned node names (most recently pinned first).
  final Map<String, List<String>> pinnedClashNodes;
  final ValueChanged<Map<String, List<String>>>? onPinnedClashNodesChanged;

  /// When true the proxy node list renders as a two-column grid.
  final bool clashDualColumnNodes;
  final ValueChanged<bool>? onClashDualColumnNodesChanged;

  /// Requests native overlay keyboard focus (`true`) while editing text fields
  /// inside the non-activating Control Center, and releases it afterwards.
  final ValueChanged<bool>? onRequestOverlayFocus;

  @override
  State<LiquidControlCenter> createState() => _LiquidControlCenterState();
}

class _LiquidControlCenterState extends State<LiquidControlCenter> {
  final LiquidBubbleController _tilesBubbleCtrl = LiquidBubbleController();
  final LiquidBubbleController _audioBubbleCtrl = LiquidBubbleController();
  final LiquidBubbleController _clashNodeBubbleCtrl = LiquidBubbleController();
  bool _showAudioDevices = false;
  bool _showClashPanel = false;
  bool _showClashControllerSettings = false;
  bool _clashLoading = false;
  bool _clashSettingsLoading = false;
  bool _clashSaving = false;
  bool _clashObscureSecret = true;
  ClashControllerConfig? _clashControllerConfig;
  ClashControllerResult? _clashControllerResult;
  final TextEditingController _clashControllerCtrl = TextEditingController();
  final TextEditingController _clashSecretCtrl = TextEditingController();
  final FocusNode _clashControllerFocus = FocusNode();
  final ScrollController _clashNodeScroll = ScrollController();
  String? _selectedClashGroup;
  String? _pendingClashNode;
  final GlobalKey _clashPanelRootKey = GlobalKey();
  String? _clashMenuKind;
  String? _clashMenuGroup;
  String? _clashMenuNode;
  Offset? _clashMenuLocal;
  Offset _clashMenuAnchor = Offset.zero;

  List<ClashProxyGroup> _orderedClashGroups(List<ClashProxyGroup> groups) {
    final pins = widget.pinnedClashGroups;
    if (pins.isEmpty || groups.length < 2) return groups;
    final byName = <String, ClashProxyGroup>{
      for (final group in groups) group.name: group,
    };
    final ordered = <ClashProxyGroup>[];
    final seen = <String>{};
    for (final name in pins) {
      final group = byName[name];
      if (group != null && seen.add(name)) ordered.add(group);
    }
    for (final group in groups) {
      if (seen.add(group.name)) ordered.add(group);
    }
    return ordered;
  }

  List<ClashProxyNode> _orderedClashNodes(
    String groupName,
    List<ClashProxyNode> nodes,
  ) {
    final pins = widget.pinnedClashNodes[groupName];
    if (pins == null || pins.isEmpty || nodes.length < 2) return nodes;
    final byName = <String, ClashProxyNode>{
      for (final node in nodes) node.name: node,
    };
    final ordered = <ClashProxyNode>[];
    final seen = <String>{};
    for (final name in pins) {
      final node = byName[name];
      if (node != null && seen.add(name)) ordered.add(node);
    }
    for (final node in nodes) {
      if (seen.add(node.name)) ordered.add(node);
    }
    return ordered;
  }

  Offset _clashPanelLocalPosition(Offset globalPosition) {
    final box = _clashPanelRootKey.currentContext?.findRenderObject();
    if (box is RenderBox && box.hasSize) {
      return box.globalToLocal(globalPosition);
    }
    return globalPosition;
  }

  Offset _clampClashMenuPosition(Offset local) {
    final box = _clashPanelRootKey.currentContext?.findRenderObject();
    final size = box is RenderBox && box.hasSize
        ? box.size
        : const Size(
            LiquidControlCenter.panelWidth,
            LiquidControlCenter.panelHeight,
          );
    final maxX = (size.width - 126.0).clamp(4.0, 9999.0).toDouble();
    final maxY = (size.height - 40.0).clamp(4.0, 9999.0).toDouble();
    return Offset(
      local.dx.clamp(4.0, maxX).toDouble(),
      local.dy.clamp(4.0, maxY).toDouble(),
    );
  }

  void _openClashGroupMenu(ClashProxyGroup group, Offset globalPosition) {
    final cursor = _clashPanelLocalPosition(globalPosition);
    final local = _clampClashMenuPosition(cursor);
    setState(() {
      _clashMenuKind = 'group';
      _clashMenuGroup = group.name;
      _clashMenuNode = null;
      _clashMenuLocal = local;
      _clashMenuAnchor = cursor - local;
    });
  }

  void _openClashNodeMenu(
    String groupName,
    String nodeName,
    Offset globalPosition,
  ) {
    final cursor = _clashPanelLocalPosition(globalPosition);
    final local = _clampClashMenuPosition(cursor);
    setState(() {
      _clashMenuKind = 'node';
      _clashMenuGroup = groupName;
      _clashMenuNode = nodeName;
      _clashMenuLocal = local;
      _clashMenuAnchor = cursor - local;
    });
  }

  void _closeClashMenu() {
    if (_clashMenuKind == null) return;
    setState(() {
      _clashMenuKind = null;
      _clashMenuGroup = null;
      _clashMenuNode = null;
      _clashMenuLocal = null;
    });
  }

  void _togglePinnedClashGroup(String name) {
    final next = <String>[
      for (final pinned in widget.pinnedClashGroups)
        if (pinned != name) pinned,
    ];
    if (!widget.pinnedClashGroups.contains(name)) {
      next.insert(0, name);
    }
    widget.onPinnedClashGroupsChanged?.call(next);
    _closeClashMenu();
  }

  void _togglePinnedClashNode(String groupName, String nodeName) {
    final current = widget.pinnedClashNodes[groupName] ?? const <String>[];
    final nextForGroup = <String>[
      for (final pinned in current)
        if (pinned != nodeName) pinned,
    ];
    if (!current.contains(nodeName)) {
      nextForGroup.insert(0, nodeName);
    }
    final next = <String, List<String>>{
      for (final entry in widget.pinnedClashNodes.entries)
        if (entry.key != groupName) entry.key: entry.value,
      if (nextForGroup.isNotEmpty) groupName: nextForGroup,
    };
    widget.onPinnedClashNodesChanged?.call(next);
    _closeClashMenu();
  }

  void _scrollClashNodesBy(double delta) {
    if (!_clashNodeScroll.hasClients) return;
    final position = _clashNodeScroll.position;
    final target = (position.pixels + delta)
        .clamp(position.minScrollExtent, position.maxScrollExtent)
        .toDouble();
    if ((target - position.pixels).abs() > 0.5) {
      _clashNodeScroll.jumpTo(target);
    }
  }

  @override
  void dispose() {
    _tilesBubbleCtrl.dispose();
    _audioBubbleCtrl.dispose();
    _clashNodeBubbleCtrl.dispose();
    _clashControllerCtrl.dispose();
    _clashSecretCtrl.dispose();
    _clashControllerFocus.dispose();
    _clashNodeScroll.dispose();
    super.dispose();
  }

  @override
  void didUpdateWidget(covariant LiquidControlCenter oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (_showClashPanel) {
      final groups = widget.clashPanelState.groups;
      if (groups.isEmpty) {
        _selectedClashGroup = null;
      } else if (_selectedClashGroup == null ||
          !groups.any((g) => g.name == _selectedClashGroup)) {
        final fallback = widget.clashPanelState.groupByName(
          _selectedClashGroup,
        );
        _selectedClashGroup = fallback?.name ?? groups.first.name;
      }
    }
  }

  Future<void> _openClashPanel() async {
    final initial = widget.clashPanelState.groupByName(_selectedClashGroup);
    setState(() {
      _showAudioDevices = false;
      _showClashPanel = true;
      _clashLoading = true;
      _selectedClashGroup = initial?.name;
      _pendingClashNode = null;
    });
    final request = widget.onRequestClashPanelState;
    if (request != null) {
      try {
        await request();
      } catch (_) {}
    }
    if (!mounted) return;
    setState(() {
      _clashLoading = false;
      final group = widget.clashPanelState.groupByName(_selectedClashGroup);
      _selectedClashGroup = group?.name;
    });
  }

  Future<void> _refreshClashPanel() async {
    if (_clashLoading) return;
    setState(() => _clashLoading = true);
    try {
      await widget.onRequestClashPanelState?.call();
    } catch (_) {}
    if (!mounted) return;
    setState(() {
      _clashLoading = false;
      final group = widget.clashPanelState.groupByName(_selectedClashGroup);
      _selectedClashGroup = group?.name;
    });
  }

  Future<void> _selectClashNode(String group, String node) async {
    if (_pendingClashNode != null) return;
    final key = '$group::$node';
    setState(() => _pendingClashNode = key);
    try {
      await widget.onSelectClashNode?.call(group, node);
    } catch (_) {}
    if (!mounted) return;
    setState(() => _pendingClashNode = null);
  }

  Future<void> _openClashControllerSettings() async {
    // The Control Center overlay is a non-activating window; grant keyboard
    // focus so the controller address / secret fields can receive typing.
    widget.onRequestOverlayFocus?.call(true);
    setState(() {
      _showClashControllerSettings = true;
      _clashSettingsLoading = true;
      _clashControllerResult = null;
    });
    ClashControllerConfig cfg = const ClashControllerConfig();
    try {
      cfg =
          await widget.onGetClashControllerConfig?.call() ??
          const ClashControllerConfig();
    } catch (_) {}
    if (!mounted) return;
    // Prefer the auto-detected controller address when the saved manual
    // override is empty or differs (e.g. FlClash's mixed port 7890 was
    // entered instead of the external controller 9090), so the field always
    // shows the working controller and "保存并连接" writes it back.
    final autoAddr = cfg.autoDetectedController;
    final savedAddr = cfg.controller;
    final preferAuto =
        autoAddr.isNotEmpty &&
        (!cfg.overrideSet || savedAddr.isEmpty || savedAddr != autoAddr);
    if (preferAuto) {
      _clashControllerCtrl.text = autoAddr;
    } else if (cfg.overrideSet) {
      _clashControllerCtrl.text = savedAddr;
    } else if (cfg.effectiveController.isNotEmpty) {
      _clashControllerCtrl.text = cfg.effectiveController;
    } else {
      _clashControllerCtrl.text = autoAddr;
    }
    _clashSecretCtrl.text = cfg.secret;
    setState(() {
      _clashControllerConfig = cfg;
      _clashSettingsLoading = false;
    });
    WidgetsBinding.instance.addPostFrameCallback((_) {
      if (mounted && _showClashControllerSettings) {
        _clashControllerFocus.requestFocus();
      }
    });
  }

  void _closeClashControllerSettings() {
    widget.onRequestOverlayFocus?.call(false);
    setState(() {
      _showClashControllerSettings = false;
      _clashControllerResult = null;
    });
  }

  Future<void> _saveClashControllerSettings() async {
    if (_clashSaving) return;
    final controller = _clashControllerCtrl.text.trim();
    final secret = _clashSecretCtrl.text.trim();
    setState(() {
      _clashSaving = true;
      _clashControllerResult = null;
    });
    ClashControllerResult result;
    try {
      result =
          await widget.onSaveClashController?.call(controller, secret) ??
          const ClashControllerResult(message: 'bridge_unavailable');
    } catch (_) {
      result = const ClashControllerResult(message: 'bridge_unavailable');
    }
    ClashControllerConfig cfg = ClashControllerConfig(
      controller: controller,
      secret: secret,
      overrideSet: result.saved,
    );
    if (result.saved) {
      try {
        cfg = await widget.onGetClashControllerConfig?.call() ?? cfg;
      } catch (_) {}
    }
    if (!mounted) return;
    setState(() {
      _clashSaving = false;
      _clashControllerResult = result;
      _clashControllerConfig = cfg;
    });
    if (result.saved && result.reachable) {
      try {
        await widget.onRequestClashPanelState?.call();
      } catch (_) {}
    }
  }

  Future<void> _clearClashControllerSettings() async {
    if (_clashSaving) return;
    setState(() {
      _clashSaving = true;
      _clashControllerResult = null;
    });
    try {
      await widget.onClearClashController?.call();
    } catch (_) {}
    if (!mounted) return;
    _clashControllerCtrl.text = '';
    _clashSecretCtrl.text = '';
    setState(() {
      _clashSaving = false;
      _clashControllerConfig = const ClashControllerConfig();
      _clashControllerResult = const ClashControllerResult(
        saved: true,
        message: 'cleared',
      );
    });
  }

  String _clashProbeMessage(ClashControllerResult result) {
    if (!result.saved) {
      switch (result.message) {
        case 'invalid_address':
          return '地址无效：仅支持本机 127.0.0.1 或 localhost 地址';
        case 'bridge_unavailable':
          return '当前环境不支持原生连接';
        case 'write_failed':
          return '保存失败：无法写入本地配置文件';
        default:
          return result.message.isNotEmpty ? result.message : '保存失败，请重试';
      }
    }
    switch (result.message) {
      case 'ok':
        return result.version.isNotEmpty
            ? '连接成功 · 控制器版本 ${result.version}'
            : '连接成功，外部控制器已接管节点切换';
      case 'unauthorized':
        return '控制密钥不正确（HTTP 401），请检查密钥后重试';
      case 'unreachable':
        return '无法连接控制器，请确认已开启外部控制器并检查地址与端口';
      case 'cleared':
        return '已清除手动配置，恢复自动检测';
      default:
        if (result.message.startsWith('http_')) {
          return '控制器返回异常状态（HTTP ${result.message.substring(5)}）';
        }
        return result.message.isNotEmpty ? result.message : '未知结果';
    }
  }

  @override
  Widget build(BuildContext context) {
    final isDark = widget.isDarkGlass;
    final fg = isDark
        ? Colors.white.withValues(alpha: 0.96)
        : const Color(0xFF0D1117);
    final subFg = isDark
        ? Colors.white.withValues(alpha: 0.72)
        : const Color(0xFF0D1117).withValues(alpha: 0.70);
    // Recessed translucent glass wells (cool smoked-slate in light glass, deep
    // obsidian well in dark glass) so the sliding liquid glass bubble's bright
    // specular rim, Fresnel sheen, and prismatic refraction pop crisply instead
    // of washing out against milky white cards.
    final cardBg = isDark
        ? const Color(0xFF070A10).withValues(alpha: 0.26)
        : const Color(0xFF0F172A).withValues(alpha: 0.075);
    final cardBorder = isDark
        ? Colors.white.withValues(alpha: 0.10)
        : const Color(0xFF0F172A).withValues(alpha: 0.09);
    const accent = Color(0xFF0A84FF);
    final layerSettings = widget.glassSettings ?? const LiquidGlassSettings();

    // 1. Wired Ethernet state (Top-Left)
    final ethernetConnected =
        widget.controlState.ethernetConnected ||
        (widget.status.networkConnected &&
            widget.status.networkType == 'ethernet');
    final ethernetSub = ethernetConnected ? '已连接' : '未连接';

    // 2. Wi-Fi direct toggle state (Bottom-Left)
    final wifiOn =
        widget.controlState.wifiRadioOn || widget.controlState.wifiConnected;
    final wifiTitle =
        widget.controlState.wifiConnected &&
            widget.controlState.wifiSsid.isNotEmpty
        ? widget.controlState.wifiSsid
        : 'Wi-Fi';
    final wifiSub = !wifiOn
        ? '已关闭'
        : (widget.controlState.wifiConnected
              ? '信号 ${widget.controlState.wifiSignal}%'
              : '已开启 · 未连接');

    // 3. Bluetooth direct toggle state (Top-Right)
    final btOn = widget.controlState.bluetoothOn;
    final btSub = btOn ? '已开启' : '已关闭';

    // 4. Volume & Audio Devices
    final displayedVol = widget.volume.clamp(0.0, 1.0);
    final isMuted = widget.status.muted || displayedVol <= 0.005;
    final volIcon = isMuted
        ? Icons.volume_off_rounded
        : (displayedVol < 0.45
              ? Icons.volume_down_rounded
              : Icons.volume_up_rounded);

    final activeDeviceName = widget.controlState.audioDevices
        .where((d) => d.isDefault)
        .map((d) => d.name)
        .firstOrNull;

    final resolvedWidth = widget.targetWidth ?? LiquidControlCenter.panelWidth;
    final resolvedHeight =
        widget.targetHeight ?? LiquidControlCenter.panelHeight;
    final resolvedRadius =
        widget.targetRadius ?? LiquidControlCenter.panelRadius;
    final needsScale =
        (resolvedWidth - LiquidControlCenter.panelWidth).abs() > 0.5 ||
        (resolvedHeight - LiquidControlCenter.panelHeight).abs() > 0.5;

    final pageKey = _showClashPanel
        ? (_showClashControllerSettings
              ? 'control_center_clash_controller'
              : 'control_center_clash_proxy')
        : _showAudioDevices
        ? 'control_center_audio_devices'
        : 'control_center_home';
    final panelBody = SizedBox(
      width: LiquidControlCenter.panelWidth,
      height: LiquidControlCenter.panelHeight,
      child: Padding(
        padding: const EdgeInsets.all(13),
        child: PrismFadeThroughSwitcher(
          duration: PrismMotion.common,
          child: KeyedSubtree(
            key: ValueKey<String>(pageKey),
            child: _showClashPanel
                ? (_showClashControllerSettings
                      ? _buildClashControllerSettings(
                          isDark: isDark,
                          fg: fg,
                          subFg: subFg,
                          cardBg: cardBg,
                          cardBorder: cardBorder,
                          accent: accent,
                        )
                      : _buildClashPanel(
                          isDark: isDark,
                          fg: fg,
                          subFg: subFg,
                          cardBg: cardBg,
                          cardBorder: cardBorder,
                          accent: accent,
                        ))
                : _showAudioDevices
                ? _buildAudioDevicePicker(
                    isDark: isDark,
                    fg: fg,
                    subFg: subFg,
                    cardBg: cardBg,
                    cardBorder: cardBorder,
                    accent: accent,
                  )
                : Column(
                    crossAxisAlignment: CrossAxisAlignment.stretch,
                    children: [
                      // 2×2 Quick Tiles with shared 2D liquid glass bubble glide
                      LiquidBubbleSurface(
                        controller: _tilesBubbleCtrl,
                        isDarkGlass: isDark,
                        preset: LiquidBubblePreset.cardTile,
                        child: Column(
                          mainAxisSize: MainAxisSize.min,
                          children: [
                            Row(
                              children: [
                                Expanded(
                                  child: _QuickTile(
                                    id: 'ethernet',
                                    icon: Icons.settings_ethernet_rounded,
                                    title: '有线以太网',
                                    subtitle: ethernetSub,
                                    active: ethernetConnected,
                                    isDark: isDark,
                                    fg: fg,
                                    subFg: subFg,
                                    cardBg: cardBg,
                                    cardBorder: cardBorder,
                                    accent: accent,
                                    onTap: () =>
                                        widget.onRunAction('networkSettings'),
                                  ),
                                ),
                                const SizedBox(width: 8),
                                Expanded(
                                  child: _QuickTile(
                                    id: 'bluetooth',
                                    icon: btOn
                                        ? Icons.bluetooth_rounded
                                        : Icons.bluetooth_disabled_rounded,
                                    title: '蓝牙',
                                    subtitle: btSub,
                                    active: btOn,
                                    isDark: isDark,
                                    fg: fg,
                                    subFg: subFg,
                                    cardBg: cardBg,
                                    cardBorder: cardBorder,
                                    accent: accent,
                                    onTap: () {
                                      if (widget.onToggleBluetooth != null) {
                                        widget.onToggleBluetooth!(!btOn);
                                      } else {
                                        widget.onRunAction('bluetooth');
                                      }
                                    },
                                    onSecondaryTap: () =>
                                        widget.onRunAction('bluetooth'),
                                  ),
                                ),
                              ],
                            ),
                            const SizedBox(height: 8),
                            Row(
                              children: [
                                Expanded(
                                  child: _QuickTile(
                                    id: 'wifi',
                                    icon: wifiOn
                                        ? Icons.wifi_rounded
                                        : Icons.wifi_off_rounded,
                                    title: wifiTitle,
                                    subtitle: wifiSub,
                                    active: wifiOn,
                                    isDark: isDark,
                                    fg: fg,
                                    subFg: subFg,
                                    cardBg: cardBg,
                                    cardBorder: cardBorder,
                                    accent: accent,
                                    onTap: () {
                                      if (widget.onToggleWifi != null) {
                                        widget.onToggleWifi!(!wifiOn);
                                      } else {
                                        widget.onRunAction('wifiSettings');
                                      }
                                    },
                                    onSecondaryTap: () =>
                                        widget.onRunAction('wifiSettings'),
                                  ),
                                ),
                                const SizedBox(width: 8),
                                Expanded(
                                  child: _ClashProxyModeTile(
                                    connected:
                                        widget.controlState.clashConnected,
                                    mode: widget.controlState.clashMode,
                                    isDark: isDark,
                                    fg: fg,
                                    subFg: subFg,
                                    cardBg: cardBg,
                                    cardBorder: cardBorder,
                                    accent: accent,
                                    onSelectMode: widget.onSelectClashMode,
                                    onExpand: _openClashPanel,
                                  ),
                                ),
                              ],
                            ),
                          ],
                        ),
                      ),
                      const SizedBox(height: 10),

                      // Volume Control Card
                      Expanded(
                        child: Container(
                          padding: const EdgeInsets.fromLTRB(12, 10, 12, 6),
                          decoration: BoxDecoration(
                            color: cardBg,
                            borderRadius: BorderRadius.circular(16),
                            border: Border.all(color: cardBorder, width: 0.75),
                          ),
                          child: Column(
                            mainAxisAlignment: MainAxisAlignment.center,
                            crossAxisAlignment: CrossAxisAlignment.start,
                            children: [
                              Row(
                                children: [
                                  GestureDetector(
                                    onTap: widget.onToggleMute,
                                    child: MouseRegion(
                                      cursor: SystemMouseCursors.click,
                                      child: Icon(
                                        volIcon,
                                        size: 16,
                                        color: isMuted
                                            ? const Color(0xFFFF453A)
                                            : fg,
                                      ),
                                    ),
                                  ),
                                  const SizedBox(width: 8),
                                  Expanded(
                                    child: Text(
                                      activeDeviceName ?? '系统声音',
                                      maxLines: 1,
                                      overflow: TextOverflow.ellipsis,
                                      style: TextStyle(
                                        color: fg,
                                        fontSize: 12,
                                        fontWeight: FontWeight.w600,
                                      ),
                                    ),
                                  ),
                                  Text(
                                    '${(displayedVol * 100).round()}%',
                                    style: TextStyle(
                                      color: subFg,
                                      fontSize: 11.5,
                                      fontWeight: FontWeight.w600,
                                      fontFeatures: const [
                                        FontFeature.tabularFigures(),
                                      ],
                                    ),
                                  ),
                                  if (widget.controlState.audioDevices.length >
                                      1) ...[
                                    const SizedBox(width: 6),
                                    _AudioPickerIconButton(
                                      accent: accent,
                                      isDark: isDark,
                                      onTap: () => setState(
                                        () => _showAudioDevices = true,
                                      ),
                                    ),
                                  ],
                                ],
                              ),
                              const SizedBox(height: 2),
                              GlassSlider(
                                value: displayedVol,
                                trackHeight: 5.5,
                                thumbRadius: 9.0,
                                activeColor: accent,
                                inactiveColor: isDark
                                    ? Colors.white.withValues(alpha: 0.18)
                                    : const Color(0xFF0F172A)
                                          .withValues(alpha: 0.16),
                                thumbColor: Colors.white,
                                thumbShadow: const [],
                                useOwnLayer: false,
                                quality: GlassQuality.standard,
                                onChanged: widget.onVolumeChanged,
                              ),
                            ],
                          ),
                        ),
                      ),
                    ],
                  ),
          ),
        ),
      ),
    );

    return LiquidPopupShell(
      motion: LiquidPopupMotion.bouncyPop,
      width: resolvedWidth,
      height: resolvedHeight,
      radius: resolvedRadius,
      isDarkGlass: isDark,
      glassSettings: layerSettings,
      alignment: Alignment.bottomRight,
      surfaceTint: isDark
          ? const Color(0xFF121620).withValues(alpha: 0.20)
          : Colors.white.withValues(alpha: 0.06),
      rimAlphaLight: 0.46,
      child: needsScale
          ? FittedBox(fit: BoxFit.contain, child: panelBody)
          : panelBody,
    );
  }

  Widget _buildAudioDevicePicker({
    required bool isDark,
    required Color fg,
    required Color subFg,
    required Color cardBg,
    required Color cardBorder,
    required Color accent,
  }) {
    final devices = widget.controlState.audioDevices;
    return Container(
      padding: const EdgeInsets.fromLTRB(0, 10, 0, 4),
      decoration: BoxDecoration(
        color: cardBg,
        borderRadius: BorderRadius.circular(16),
        border: Border.all(color: cardBorder, width: 0.75),
      ),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: [
          Padding(
            padding: const EdgeInsets.symmetric(horizontal: 10),
            child: Row(
              children: [
                GestureDetector(
                  onTap: () => setState(() => _showAudioDevices = false),
                  child: MouseRegion(
                    cursor: SystemMouseCursors.click,
                    child: Row(
                      mainAxisSize: MainAxisSize.min,
                      children: [
                        Icon(
                          Icons.chevron_left_rounded,
                          size: 17,
                          color: accent,
                        ),
                        Text(
                          '返回',
                          style: TextStyle(
                            color: accent,
                            fontSize: 12,
                            fontWeight: FontWeight.w600,
                          ),
                        ),
                      ],
                    ),
                  ),
                ),
                const SizedBox(width: 10),
                Text(
                  '声音输出设备',
                  style: TextStyle(
                    color: fg,
                    fontSize: 12.5,
                    fontWeight: FontWeight.w600,
                  ),
                ),
              ],
            ),
          ),
          const SizedBox(height: 4),
          Expanded(
            child: ClipRect(
              child: LiquidBubbleSurface(
                controller: _audioBubbleCtrl,
                isDarkGlass: isDark,
                preset: LiquidBubblePreset.textRow,
                clampToSurface: false,
                child: ListView.separated(
                  padding: const EdgeInsets.fromLTRB(10, 4, 10, 12),
                  itemCount: devices.length,
                  separatorBuilder: (_, _) => const SizedBox(height: 4),
                  itemBuilder: (context, index) {
                    final dev = devices[index];
                    return LiquidBubbleItem(
                      id: dev.id,
                      borderRadius: 11.0,
                      tintColor: dev.isDefault
                          ? accent.withValues(alpha: 0.22)
                          : (isDark
                                ? Colors.white.withValues(alpha: 0.08)
                                : Colors.white.withValues(alpha: 0.20)),
                      onTap: () {
                        widget.onSelectAudioDevice(dev.id);
                        setState(() => _showAudioDevices = false);
                      },
                      child: Container(
                        padding: const EdgeInsets.symmetric(
                          horizontal: 10,
                          vertical: 9,
                        ),
                        decoration: BoxDecoration(
                          color: dev.isDefault
                              ? accent.withValues(alpha: 0.16)
                              : Colors.transparent,
                          borderRadius: BorderRadius.circular(11),
                        ),
                        child: Row(
                          children: [
                            Icon(
                              dev.isDefault
                                  ? Icons.check_circle_rounded
                                  : Icons.speaker_rounded,
                              size: 15,
                              color: dev.isDefault ? accent : subFg,
                            ),
                            const SizedBox(width: 8),
                            Expanded(
                              child: Text(
                                dev.name,
                                maxLines: 1,
                                overflow: TextOverflow.ellipsis,
                                style: TextStyle(
                                  color: fg,
                                  fontSize: 12,
                                  fontWeight: dev.isDefault
                                      ? FontWeight.w600
                                      : FontWeight.w400,
                                ),
                              ),
                            ),
                          ],
                        ),
                      ),
                    );
                  },
                ),
              ),
            ),
          ),
        ],
      ),
    );
  }

  String _formatClashBytes(int bytes) {
    if (bytes <= 0) return '0 B';
    const units = <String>['B', 'KB', 'MB', 'GB', 'TB'];
    var value = bytes.toDouble();
    var unit = 0;
    while (value >= 1024 && unit < units.length - 1) {
      value /= 1024;
      unit++;
    }
    final digits = value >= 100 ? 0 : (value >= 10 ? 1 : 2);
    return '${value.toStringAsFixed(digits)} ${units[unit]}';
  }

  String _formatClashDate(int epochSec) {
    if (epochSec <= 0) return '';
    final d = DateTime.fromMillisecondsSinceEpoch(epochSec * 1000);
    String two(int v) => v.toString().padLeft(2, '0');
    return '${d.year}-${two(d.month)}-${two(d.day)}';
  }

  Widget _buildClashPanel({
    required bool isDark,
    required Color fg,
    required Color subFg,
    required Color cardBg,
    required Color cardBorder,
    required Color accent,
  }) {
    final state = widget.clashPanelState;
    final groups = _orderedClashGroups(state.groups);
    ClashProxyGroup? group;
    for (final g in groups) {
      if (g.name == _selectedClashGroup) {
        group = g;
        break;
      }
    }
    group ??= state.groupByName(_selectedClashGroup);

    final header = Row(
      children: <Widget>[
        _ClashBackButton(
          accent: accent,
          onTap: () => setState(() {
            _showClashPanel = false;
            _showClashControllerSettings = false;
            _pendingClashNode = null;
          }),
        ),
        const SizedBox(width: 8),
        Expanded(
          child: Text(
            state.clientName.isNotEmpty ? '代理 · ${state.clientName}' : '代理模式',
            maxLines: 1,
            overflow: TextOverflow.ellipsis,
            style: TextStyle(
              color: fg,
              fontSize: 12.5,
              fontWeight: FontWeight.w700,
            ),
          ),
        ),
        if (widget.onSelectClashMode != null)
          _ClashMiniModePills(
            mode: widget.controlState.clashMode,
            enabled: widget.onSelectClashMode != null,
            isDark: isDark,
            fg: fg,
            accent: accent,
            onSelect: widget.onSelectClashMode!,
          ),
        const SizedBox(width: 5),
        if (widget.onClashDualColumnNodesChanged != null)
          _ClashLayoutToggleChip(
            dual: widget.clashDualColumnNodes,
            isDark: isDark,
            fg: fg,
            subFg: subFg,
            accent: accent,
            onTap: () => widget.onClashDualColumnNodesChanged!(
              !widget.clashDualColumnNodes,
            ),
          ),
        const SizedBox(width: 4),
        _ClashIconButton(
          icon: Icons.key_rounded,
          fg: state.controllerAvailable
              ? const Color(0xFF22C55E)
              : (state.controllerConfigured ? accent : subFg),
          onTap: _openClashControllerSettings,
        ),
        const SizedBox(width: 2),
        _ClashIconButton(
          icon: Icons.refresh_rounded,
          fg: subFg,
          spinning: _clashLoading,
          onTap: _refreshClashPanel,
        ),
      ],
    );

    Widget body;
    if (_clashLoading && groups.isEmpty) {
      body = Center(
        child: Row(
          mainAxisSize: MainAxisSize.min,
          children: <Widget>[
            SizedBox(
              width: 14,
              height: 14,
              child: CircularProgressIndicator(strokeWidth: 1.8, color: accent),
            ),
            const SizedBox(width: 8),
            Text('正在读取代理节点…', style: TextStyle(color: subFg, fontSize: 12)),
          ],
        ),
      );
    } else if (groups.isEmpty) {
      final title = state.statusMessage.isNotEmpty
          ? state.statusMessage
          : (state.connected ? '未读取到代理组' : '未检测到运行中的 Clash 客户端');
      body = Center(
        child: Padding(
          padding: const EdgeInsets.symmetric(horizontal: 16),
          child: Column(
            mainAxisSize: MainAxisSize.min,
            children: <Widget>[
              Icon(
                state.connected ? Icons.tune_rounded : Icons.shield_outlined,
                size: 24,
                color: subFg.withValues(alpha: 0.75),
              ),
              const SizedBox(height: 6),
              Text(
                title,
                textAlign: TextAlign.center,
                style: TextStyle(
                  color: fg,
                  fontSize: 12,
                  fontWeight: FontWeight.w600,
                ),
              ),
              const SizedBox(height: 3),
              Text(
                state.connected
                    ? '支持 Clash Verge Rev / FlClash'
                    : '请先启动 Clash Verge Rev 或 FlClash，然后点击刷新',
                textAlign: TextAlign.center,
                style: TextStyle(color: subFg, fontSize: 10.5),
              ),
              const SizedBox(height: 8),
              _ClashTextButton(
                label: '填写控制密钥',
                accent: accent,
                onTap: _openClashControllerSettings,
              ),
            ],
          ),
        ),
      );
    } else {
      final g = group!;
      final selectedGroup = g.effectiveSelected;
      final expire = _formatClashDate(state.expireSec);
      final trafficCard = Listener(
        behavior: HitTestBehavior.opaque,
        onPointerSignal: (event) {
          // Let the mouse wheel anywhere over the upper summary area page
          // through the proxy node / rule list below.
          if (event is PointerScrollEvent) {
            _scrollClashNodesBy(event.scrollDelta.dy);
          }
        },
        child: Container(
          padding: const EdgeInsets.fromLTRB(10, 7, 10, 7),
          decoration: BoxDecoration(
            color: cardBg,
            borderRadius: BorderRadius.circular(12),
            border: Border.all(color: cardBorder, width: 0.75),
          ),
          child: Column(
            mainAxisSize: MainAxisSize.min,
            crossAxisAlignment: CrossAxisAlignment.stretch,
            children: <Widget>[
              Row(
                crossAxisAlignment: CrossAxisAlignment.end,
                children: <Widget>[
                  Icon(Icons.data_usage_rounded, size: 14, color: accent),
                  const SizedBox(width: 6),
                  if (state.hasTraffic) ...[
                    Expanded(
                      child: Column(
                        mainAxisSize: MainAxisSize.min,
                        crossAxisAlignment: CrossAxisAlignment.start,
                        children: <Widget>[
                          Text(
                            '剩余流量',
                            style: TextStyle(
                              color: subFg,
                              fontSize: 9.8,
                              height: 1.05,
                            ),
                          ),
                          Text(
                            _formatClashBytes(state.remainingBytes),
                            style: TextStyle(
                              color: fg,
                              fontSize: 14.5,
                              fontWeight: FontWeight.w800,
                              height: 1.15,
                            ),
                          ),
                        ],
                      ),
                    ),
                    Column(
                      mainAxisSize: MainAxisSize.min,
                      crossAxisAlignment: CrossAxisAlignment.end,
                      children: <Widget>[
                        Text(
                          '已用 ${_formatClashBytes(state.usedBytes)} / 共 ${_formatClashBytes(state.totalBytes)}',
                          style: TextStyle(
                            color: subFg,
                            fontSize: 9.8,
                            height: 1.1,
                          ),
                        ),
                        if (expire.isNotEmpty) ...<Widget>[
                          const SizedBox(height: 2),
                          Text(
                            '到期 $expire',
                            style: TextStyle(
                              color: subFg,
                              fontSize: 9.8,
                              height: 1.1,
                            ),
                          ),
                        ],
                      ],
                    ),
                  ] else
                    Expanded(
                      child: Text(
                        '流量信息 · 未获取到订阅用量',
                        style: TextStyle(
                          color: subFg,
                          fontSize: 11,
                          fontWeight: FontWeight.w600,
                        ),
                      ),
                    ),
                ],
              ),
              if (state.hasTraffic) ...<Widget>[
                const SizedBox(height: 6),
                ClipRRect(
                  borderRadius: BorderRadius.circular(999),
                  child: SizedBox(
                    height: 4,
                    child: Stack(
                      children: <Widget>[
                        FractionallySizedBox(
                          widthFactor: 1.0,
                          child: ColoredBox(
                            color: isDark
                                ? Colors.white.withValues(alpha: 0.12)
                                : const Color(0xFF0F172A)
                                      .withValues(alpha: 0.10),
                          ),
                        ),
                        FractionallySizedBox(
                          widthFactor: (state.remainingBytes / state.totalBytes)
                              .clamp(0.0, 1.0)
                              .toDouble(),
                          child: const DecoratedBox(
                            decoration: BoxDecoration(
                              gradient: LinearGradient(
                                colors: <Color>[
                                  Color(0xFF0A84FF),
                                  Color(0xFF22C55E),
                                ],
                              ),
                            ),
                          ),
                        ),
                      ],
                    ),
                  ),
                ),
              ],
            ],
          ),
        ),
      );

      final groupChips = groups.length > 1
          ? _ClashGroupChipBar(
              groups: groups,
              selectedGroup: g.name,
              pinnedGroups: widget.pinnedClashGroups,
              isDark: isDark,
              fg: fg,
              subFg: subFg,
              accent: accent,
              onSelect: (name) {
                if (name == g.name) return;
                setState(() => _selectedClashGroup = name);
                if (_clashNodeScroll.hasClients) {
                  _clashNodeScroll.jumpTo(
                    _clashNodeScroll.position.minScrollExtent,
                  );
                }
              },
              onGroupSecondaryTapUp: _openClashGroupMenu,
            )
          : null;

      final orderedNodes = _orderedClashNodes(g.name, g.nodes);
      final pinnedNodes = widget.pinnedClashNodes[g.name] ?? const <String>[];
      final dualColumn = widget.clashDualColumnNodes;

      Widget buildNodeTile(ClashProxyNode node, int idx) {
        final selected = node.name == selectedGroup || node.selected;
        final pending = _pendingClashNode == '${g.name}::${node.name}';
        final enabled = state.canSwitchNodes && _pendingClashNode == null;
        final pinned = pinnedNodes.contains(node.name);
        return LiquidBubbleItem(
          id: 'clash_node_${g.name}_$idx',
          borderRadius: 9.0,
          enabled: enabled,
          tintColor: selected ? accent.withValues(alpha: 0.18) : null,
          onTap: enabled ? () => _selectClashNode(g.name, node.name) : null,
          onSecondaryTapUp: (d) =>
              _openClashNodeMenu(g.name, node.name, d.globalPosition),
          child: Container(
            height: 28,
            padding: const EdgeInsets.symmetric(horizontal: 8),
            decoration: BoxDecoration(
              color: selected
                  ? accent.withValues(alpha: isDark ? 0.18 : 0.11)
                  : Colors.transparent,
              borderRadius: BorderRadius.circular(9),
            ),
            child: Row(
              children: <Widget>[
                Icon(
                  selected ? Icons.check_circle_rounded : Icons.circle_outlined,
                  size: 13,
                  color: selected ? accent : subFg.withValues(alpha: 0.5),
                ),
                const SizedBox(width: 6),
                Expanded(
                  child: Text(
                    node.name,
                    maxLines: 1,
                    overflow: TextOverflow.ellipsis,
                    style: TextStyle(
                      color: fg,
                      fontSize: dualColumn ? 11.2 : 11.8,
                      fontWeight: selected ? FontWeight.w600 : FontWeight.w400,
                    ),
                  ),
                ),
                if (pinned) ...<Widget>[
                  const SizedBox(width: 3),
                  Icon(
                    Icons.push_pin_rounded,
                    size: 10,
                    color: accent.withValues(alpha: 0.85),
                  ),
                ],
                if (pending) ...<Widget>[
                  const SizedBox(width: 6),
                  SizedBox(
                    width: 12,
                    height: 12,
                    child: CircularProgressIndicator(
                      strokeWidth: 1.6,
                      color: accent,
                    ),
                  ),
                ],
              ],
            ),
          ),
        );
      }

      final nodeList = ClipRect(
        child: LiquidBubbleSurface(
          controller: _clashNodeBubbleCtrl,
          isDarkGlass: isDark,
          preset: LiquidBubblePreset.textRow,
          clampToSurface: false,
          child: ScrollConfiguration(
            behavior: const _ClashPointerScrollBehavior(),
            child: RawScrollbar(
              controller: _clashNodeScroll,
              thumbVisibility: true,
              trackVisibility: false,
              thickness: 2.8,
              radius: const Radius.circular(2),
              crossAxisMargin: 0.5,
              mainAxisMargin: 4,
              thumbColor: subFg.withValues(alpha: isDark ? 0.42 : 0.32),
              child: ListView.builder(
                controller: _clashNodeScroll,
                physics: const ClampingScrollPhysics(),
                padding: const EdgeInsets.fromLTRB(2, 3, 8, 8),
                itemCount: dualColumn
                    ? (orderedNodes.length + 1) ~/ 2
                    : orderedNodes.length,
                itemBuilder: (context, idx) {
                  if (!dualColumn) {
                    return Padding(
                      padding: const EdgeInsets.only(bottom: 2),
                      child: buildNodeTile(orderedNodes[idx], idx),
                    );
                  }
                  final leftIdx = idx * 2;
                  final rightIdx = leftIdx + 1;
                  return Padding(
                    padding: const EdgeInsets.only(bottom: 2),
                    child: Row(
                      children: <Widget>[
                        Expanded(
                          child: buildNodeTile(orderedNodes[leftIdx], leftIdx),
                        ),
                        const SizedBox(width: 5),
                        Expanded(
                          child: rightIdx < orderedNodes.length
                              ? buildNodeTile(orderedNodes[rightIdx], rightIdx)
                              : const SizedBox.shrink(),
                        ),
                      ],
                    ),
                  );
                },
              ),
            ),
          ),
        ),
      );

      body = Column(
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: <Widget>[
          trafficCard,
          const SizedBox(height: 6),
          if (groupChips != null) ...<Widget>[
            groupChips,
            const SizedBox(height: 4),
          ],
          Expanded(child: nodeList),
          if (state.connected &&
              !state.controllerAvailable &&
              state.statusMessage == 'file')
            Padding(
              padding: const EdgeInsets.only(top: 2),
              child: Row(
                children: <Widget>[
                  Expanded(
                    child: Text(
                      state.controllerConfigured
                          ? '控制器未连接 · 切换将写入配置并在下次加载配置后生效'
                          : 'FlClash 未开启外部控制 · 选择将在下次加载配置后生效',
                      maxLines: 1,
                      overflow: TextOverflow.ellipsis,
                      style: TextStyle(
                        color: subFg.withValues(alpha: 0.85),
                        fontSize: 9.5,
                      ),
                    ),
                  ),
                  const SizedBox(width: 4),
                  GestureDetector(
                    behavior: HitTestBehavior.opaque,
                    onTap: _openClashControllerSettings,
                    child: Text(
                      '填写密钥',
                      style: TextStyle(
                        color: accent,
                        fontSize: 9.8,
                        fontWeight: FontWeight.w700,
                      ),
                    ),
                  ),
                ],
              ),
            ),
        ],
      );
    }

    final content = Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: <Widget>[
        header,
        const SizedBox(height: 6),
        Expanded(child: body),
      ],
    );
    return Stack(
      key: _clashPanelRootKey,
      fit: StackFit.expand,
      children: <Widget>[
        content,
        if (_clashMenuKind != null && _clashMenuLocal != null) ...[
          Positioned.fill(
            child: GestureDetector(
              behavior: HitTestBehavior.translucent,
              onTap: _closeClashMenu,
              onSecondaryTap: _closeClashMenu,
            ),
          ),
          Positioned(
            left: _clashMenuLocal!.dx,
            top: _clashMenuLocal!.dy,
            width: 122,
            height: 36,
            child: PrismPopupUnfold(
              key: ValueKey<String>(
                'clash_ctx_${_clashMenuKind ?? ''}_${_clashMenuGroup ?? ''}_${_clashMenuNode ?? ''}',
              ),
              width: 122,
              height: 36,
              radius: widget.contextMenuRadius.clamp(4.0, 18.0).toDouble(),
              jelly: widget.enablePopupJellyAnimation,
              anchorPoint: _clashMenuAnchor,
              anchorWidth: 0,
              anchorHeight: 0,
              child: _buildClashContextMenu(
                isDark: isDark,
                fg: fg,
                subFg: subFg,
                accent: accent,
              ),
            ),
          ),
        ],
      ],
    );
  }

  Widget _buildClashContextMenu({
    required bool isDark,
    required Color fg,
    required Color subFg,
    required Color accent,
  }) {
    final isGroup = _clashMenuKind == 'group';
    final groupName = _clashMenuGroup ?? '';
    final nodeName = _clashMenuNode ?? '';
    final pinned = isGroup
        ? widget.pinnedClashGroups.contains(groupName)
        : (widget.pinnedClashNodes[groupName] ?? const <String>[]).contains(
            nodeName,
          );
    final label = pinned ? '取消置顶' : (isGroup ? '置顶分组' : '置顶节点');
    final menuRadius = widget.contextMenuRadius.clamp(4.0, 18.0).toDouble();
    return Container(
      width: 122,
      padding: const EdgeInsets.all(4),
      decoration: BoxDecoration(
        color: isDark
            ? const Color(0xFF1B212C).withValues(alpha: 0.96)
            : Colors.white.withValues(alpha: 0.96),
        borderRadius: BorderRadius.circular(menuRadius),
        border: Border.all(
          color: isDark
              ? Colors.white.withValues(alpha: 0.16)
              : const Color(0xFF0F172A).withValues(alpha: 0.12),
          width: 0.8,
        ),
        boxShadow: <BoxShadow>[
          BoxShadow(
            color: Colors.black.withValues(alpha: isDark ? 0.36 : 0.18),
            blurRadius: 16,
            offset: const Offset(0, 6),
          ),
        ],
      ),
      child: MouseRegion(
        cursor: SystemMouseCursors.click,
        child: GestureDetector(
          behavior: HitTestBehavior.opaque,
          onTap: () {
            if (isGroup) {
              _togglePinnedClashGroup(groupName);
            } else {
              _togglePinnedClashNode(groupName, nodeName);
            }
          },
          child: Container(
            height: 28,
            padding: const EdgeInsets.symmetric(horizontal: 7),
            decoration: BoxDecoration(
              color: accent.withValues(alpha: isDark ? 0.14 : 0.09),
              borderRadius: BorderRadius.circular(7.5),
            ),
            child: Row(
              children: <Widget>[
                Icon(
                  pinned
                      ? Icons.push_pin_outlined
                      : Icons.vertical_align_top_rounded,
                  size: 13,
                  color: accent,
                ),
                const SizedBox(width: 6),
                Expanded(
                  child: Text(
                    label,
                    maxLines: 1,
                    overflow: TextOverflow.ellipsis,
                    style: TextStyle(
                      color: fg,
                      fontSize: 11.2,
                      fontWeight: FontWeight.w600,
                    ),
                  ),
                ),
              ],
            ),
          ),
        ),
      ),
    );
  }

  Widget _buildClashControllerSettings({
    required bool isDark,
    required Color fg,
    required Color subFg,
    required Color cardBg,
    required Color cardBorder,
    required Color accent,
  }) {
    final cfg = _clashControllerConfig;
    final result = _clashControllerResult;
    final overrideSet = cfg?.overrideSet ?? false;
    final fieldBg = isDark
        ? Colors.white.withValues(alpha: 0.07)
        : const Color(0xFF0F172A).withValues(alpha: 0.05);

    final header = Row(
      children: <Widget>[
        _ClashBackButton(accent: accent, onTap: _closeClashControllerSettings),
        const SizedBox(width: 8),
        Expanded(
          child: Text(
            '控制器连接',
            maxLines: 1,
            overflow: TextOverflow.ellipsis,
            style: TextStyle(
              color: fg,
              fontSize: 12.5,
              fontWeight: FontWeight.w700,
            ),
          ),
        ),
        Container(
          padding: const EdgeInsets.symmetric(horizontal: 7, vertical: 2),
          decoration: BoxDecoration(
            color:
                (widget.clashPanelState.controllerAvailable
                        ? const Color(0xFF22C55E)
                        : subFg)
                    .withValues(alpha: 0.16),
            borderRadius: BorderRadius.circular(999),
          ),
          child: Text(
            widget.clashPanelState.controllerAvailable
                ? '已连接控制器'
                : (overrideSet ? '手动配置' : '自动检测'),
            style: TextStyle(
              color: widget.clashPanelState.controllerAvailable
                  ? const Color(0xFF22C55E)
                  : subFg,
              fontSize: 9.2,
              fontWeight: FontWeight.w600,
            ),
          ),
        ),
      ],
    );

    InputDecoration decoration(String hint) => InputDecoration(
      hintText: hint,
      hintStyle: TextStyle(
        color: subFg.withValues(alpha: 0.55),
        fontSize: 10.6,
      ),
      border: InputBorder.none,
      isDense: true,
      contentPadding: EdgeInsets.zero,
    );

    final addressField = Container(
      height: 30,
      padding: const EdgeInsets.symmetric(horizontal: 8),
      decoration: BoxDecoration(
        color: fieldBg,
        borderRadius: BorderRadius.circular(8),
        border: Border.all(color: cardBorder, width: 0.8),
      ),
      child: Row(
        children: <Widget>[
          Icon(Icons.lan_outlined, size: 13, color: subFg),
          const SizedBox(width: 6),
          Expanded(
            child: TextField(
              key: const ValueKey('clash_controller_address_field'),
              controller: _clashControllerCtrl,
              focusNode: _clashControllerFocus,
              style: TextStyle(color: fg, fontSize: 11.2, height: 1.1),
              cursorColor: accent,
              decoration: decoration('控制器地址（默认 127.0.0.1:9090）'),
            ),
          ),
        ],
      ),
    );

    final secretField = Container(
      height: 30,
      padding: const EdgeInsets.only(left: 8, right: 4),
      decoration: BoxDecoration(
        color: fieldBg,
        borderRadius: BorderRadius.circular(8),
        border: Border.all(color: cardBorder, width: 0.8),
      ),
      child: Row(
        children: <Widget>[
          Icon(Icons.key_rounded, size: 13, color: subFg),
          const SizedBox(width: 6),
          Expanded(
            child: TextField(
              key: const ValueKey('clash_controller_secret_field'),
              controller: _clashSecretCtrl,
              obscureText: _clashObscureSecret,
              style: TextStyle(color: fg, fontSize: 11.2, height: 1.1),
              cursorColor: accent,
              decoration: decoration('控制密钥（FlClash 外部控制器密钥）'),
            ),
          ),
          GestureDetector(
            behavior: HitTestBehavior.opaque,
            onTap: () =>
                setState(() => _clashObscureSecret = !_clashObscureSecret),
            child: Padding(
              padding: const EdgeInsets.all(4),
              child: Icon(
                _clashObscureSecret
                    ? Icons.visibility_off_outlined
                    : Icons.visibility_outlined,
                size: 14,
                color: subFg,
              ),
            ),
          ),
        ],
      ),
    );

    final statusText = result != null ? _clashProbeMessage(result) : null;
    final statusOk =
        result != null &&
        result.saved &&
        (result.reachable || result.message == 'cleared');
    final statusColor = result == null
        ? subFg
        : (statusOk ? const Color(0xFF22C55E) : const Color(0xFFFF9F0A));

    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: <Widget>[
        header,
        const SizedBox(height: 7),
        if (_clashSettingsLoading)
          Expanded(
            child: Center(
              child: SizedBox(
                width: 14,
                height: 14,
                child: CircularProgressIndicator(
                  strokeWidth: 1.8,
                  color: accent,
                ),
              ),
            ),
          )
        else ...<Widget>[
          addressField,
          const SizedBox(height: 5),
          secretField,
          const SizedBox(height: 4),
          Text(
            'FlClash：设置 → 外部控制，开启并复制端口与密钥；Clash Verge Rev：设置 → Clash 设置 → 外部控制器。填写后节点切换将通过外部控制器实时生效。',
            maxLines: 2,
            overflow: TextOverflow.ellipsis,
            style: TextStyle(
              color: subFg.withValues(alpha: 0.82),
              fontSize: 9.1,
              height: 1.22,
            ),
          ),
          const SizedBox(height: 5),
          Row(
            children: <Widget>[
              _ClashSettingsButton(
                key: const ValueKey('clash_controller_save_button'),
                label: _clashSaving ? '连接中…' : '保存并连接',
                primary: true,
                accent: accent,
                fg: fg,
                subFg: subFg,
                isDark: isDark,
                onTap: _clashSaving ? null : _saveClashControllerSettings,
              ),
              if (overrideSet) ...<Widget>[
                const SizedBox(width: 6),
                _ClashSettingsButton(
                  key: const ValueKey('clash_controller_clear_button'),
                  label: '清除',
                  primary: false,
                  accent: accent,
                  fg: fg,
                  subFg: subFg,
                  isDark: isDark,
                  onTap: _clashSaving ? null : _clearClashControllerSettings,
                ),
              ],
            ],
          ),
          if (statusText != null) ...<Widget>[
            const SizedBox(height: 5),
            Text(
              statusText,
              maxLines: 2,
              overflow: TextOverflow.ellipsis,
              style: TextStyle(
                color: statusColor,
                fontSize: 9.6,
                fontWeight: FontWeight.w600,
                height: 1.2,
              ),
            ),
          ],
        ],
      ],
    );
  }
}

class _ClashTextButton extends StatefulWidget {
  const _ClashTextButton({
    required this.label,
    required this.accent,
    required this.onTap,
  });

  final String label;
  final Color accent;
  final VoidCallback onTap;

  @override
  State<_ClashTextButton> createState() => _ClashTextButtonState();
}

class _ClashTextButtonState extends State<_ClashTextButton> {
  bool _hovered = false;

  @override
  Widget build(BuildContext context) {
    return MouseRegion(
      cursor: SystemMouseCursors.click,
      onEnter: (_) => setState(() => _hovered = true),
      onExit: (_) => setState(() => _hovered = false),
      child: GestureDetector(
        behavior: HitTestBehavior.opaque,
        onTap: widget.onTap,
        child: Container(
          padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 5),
          decoration: BoxDecoration(
            color: widget.accent.withValues(alpha: _hovered ? 0.22 : 0.13),
            borderRadius: BorderRadius.circular(999),
          ),
          child: Row(
            mainAxisSize: MainAxisSize.min,
            children: <Widget>[
              Icon(Icons.key_rounded, size: 12, color: widget.accent),
              const SizedBox(width: 4),
              Text(
                widget.label,
                style: TextStyle(
                  color: widget.accent,
                  fontSize: 10.5,
                  fontWeight: FontWeight.w600,
                ),
              ),
            ],
          ),
        ),
      ),
    );
  }
}

class _ClashSettingsButton extends StatefulWidget {
  const _ClashSettingsButton({
    super.key,
    required this.label,
    required this.primary,
    required this.accent,
    required this.fg,
    required this.subFg,
    required this.isDark,
    required this.onTap,
  });

  final String label;
  final bool primary;
  final Color accent;
  final Color fg;
  final Color subFg;
  final bool isDark;
  final VoidCallback? onTap;

  @override
  State<_ClashSettingsButton> createState() => _ClashSettingsButtonState();
}

class _ClashSettingsButtonState extends State<_ClashSettingsButton> {
  bool _hovered = false;

  @override
  Widget build(BuildContext context) {
    final enabled = widget.onTap != null;
    final bg = widget.primary
        ? widget.accent.withValues(alpha: _hovered ? 0.95 : 0.86)
        : (widget.isDark ? Colors.white : const Color(0xFF0F172A)).withValues(
            alpha: _hovered ? 0.16 : 0.08,
          );
    final fg = widget.primary ? Colors.white : widget.fg;
    return MouseRegion(
      cursor: enabled ? SystemMouseCursors.click : SystemMouseCursors.basic,
      onEnter: (_) => setState(() => _hovered = true),
      onExit: (_) => setState(() => _hovered = false),
      child: GestureDetector(
        behavior: HitTestBehavior.opaque,
        onTap: widget.onTap,
        child: AnimatedContainer(
          duration: const Duration(milliseconds: 110),
          height: 26,
          padding: const EdgeInsets.symmetric(horizontal: 11),
          alignment: Alignment.center,
          decoration: BoxDecoration(
            color: bg,
            borderRadius: BorderRadius.circular(8),
          ),
          child: Text(
            widget.label,
            style: TextStyle(
              color: fg,
              fontSize: 10.8,
              fontWeight: FontWeight.w700,
            ),
          ),
        ),
      ),
    );
  }
}

class _AudioPickerIconButton extends StatefulWidget {
  const _AudioPickerIconButton({
    required this.accent,
    required this.isDark,
    required this.onTap,
  });

  final Color accent;
  final bool isDark;
  final VoidCallback onTap;

  @override
  State<_AudioPickerIconButton> createState() => _AudioPickerIconButtonState();
}

class _AudioPickerIconButtonState extends State<_AudioPickerIconButton> {
  bool _hovered = false;

  @override
  Widget build(BuildContext context) {
    return MouseRegion(
      cursor: SystemMouseCursors.click,
      onEnter: (_) => setState(() => _hovered = true),
      onExit: (_) => setState(() => _hovered = false),
      child: GestureDetector(
        behavior: HitTestBehavior.opaque,
        onTap: widget.onTap,
        child: AnimatedContainer(
          duration: const Duration(milliseconds: 130),
          width: 22,
          height: 22,
          alignment: Alignment.center,
          decoration: BoxDecoration(
            color: widget.accent.withValues(alpha: _hovered ? 0.26 : 0.15),
            borderRadius: BorderRadius.circular(999),
          ),
          child: Icon(
            Icons.chevron_right_rounded,
            size: 15,
            color: widget.accent,
          ),
        ),
      ),
    );
  }
}

class _ClashProxyModeTile extends StatefulWidget {
  const _ClashProxyModeTile({
    required this.connected,
    required this.mode,
    required this.isDark,
    required this.fg,
    required this.subFg,
    required this.cardBg,
    required this.cardBorder,
    required this.accent,
    required this.onSelectMode,
    this.onExpand,
  });

  final bool connected;
  final String mode;
  final bool isDark;
  final Color fg;
  final Color subFg;
  final Color cardBg;
  final Color cardBorder;
  final Color accent;
  final ValueChanged<String>? onSelectMode;
  final VoidCallback? onExpand;

  @override
  State<_ClashProxyModeTile> createState() => _ClashProxyModeTileState();
}

class _ClashProxyModeTileState extends State<_ClashProxyModeTile> {
  static const List<(String id, String label)> _modes = [
    ('rule', '规则'),
    ('global', '全局'),
    ('direct', '直连'),
  ];

  final LiquidBubbleController _segCtrl = LiquidBubbleController();
  final Map<String, GlobalKey> _pillKeys = {
    'rule': GlobalKey(),
    'global': GlobalKey(),
    'direct': GlobalKey(),
  };

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addPostFrameCallback((_) => _syncRestingPill());
  }

  @override
  void didUpdateWidget(covariant _ClashProxyModeTile oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.mode != widget.mode ||
        oldWidget.onSelectMode != widget.onSelectMode) {
      WidgetsBinding.instance.addPostFrameCallback((_) => _syncRestingPill());
    }
  }

  void _syncRestingPill() {
    if (!mounted) return;
    final enabled = widget.onSelectMode != null;
    final normalized = widget.mode.toLowerCase();
    if (!enabled || !_pillKeys.containsKey(normalized)) {
      _segCtrl.setRestingTarget(null);
      return;
    }
    final ctx = _pillKeys[normalized]?.currentContext;
    if (ctx == null) return;
    final rect = _segCtrl.resolveRectForContext(ctx);
    if (rect == null || rect.isEmpty) return;
    _segCtrl.setRestingTarget(
      LiquidBubbleTarget(
        rect: rect,
        borderRadius: 7.5,
        tintColor: widget.accent,
        restingOnly: true,
      ),
    );
  }

  @override
  void dispose() {
    _segCtrl.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final enabled = widget.onSelectMode != null;
    final normalized = widget.mode.toLowerCase();
    final isActive = enabled && widget.connected && normalized.isNotEmpty;
    final bg = isActive
        ? widget.accent.withValues(alpha: widget.isDark ? 0.20 : 0.13)
        : widget.cardBg;
    final border = isActive
        ? widget.accent.withValues(alpha: widget.isDark ? 0.36 : 0.26)
        : widget.cardBorder;

    return Opacity(
      opacity: enabled ? 1.0 : 0.52,
      child: GestureDetector(
        behavior: HitTestBehavior.opaque,
        onTap: widget.onExpand,
        child: Container(
          height: 58,
          padding: const EdgeInsets.fromLTRB(9, 6, 9, 6),
          decoration: BoxDecoration(
            color: bg,
            borderRadius: BorderRadius.circular(15),
            border: Border.all(color: border, width: 0.75),
          ),
          child: Column(
            mainAxisAlignment: MainAxisAlignment.spaceBetween,
            crossAxisAlignment: CrossAxisAlignment.stretch,
            children: [
              Row(
                children: [
                  Icon(
                    Icons.shield_outlined,
                    size: 13.5,
                    color: isActive ? widget.accent : widget.subFg,
                  ),
                  const SizedBox(width: 5),
                  Expanded(
                    child: Text(
                      !enabled
                          ? '代理 · 已停用'
                          : (widget.connected ? '代理模式' : '代理 · 未连接'),
                      maxLines: 1,
                      overflow: TextOverflow.ellipsis,
                      style: TextStyle(
                        color: widget.fg,
                        fontSize: 11.4,
                        fontWeight: FontWeight.w600,
                        height: 1.0,
                      ),
                    ),
                  ),
                  if (widget.onExpand != null && enabled) ...[
                    Icon(
                      Icons.open_in_full_rounded,
                      size: 10.5,
                      color: widget.subFg.withValues(alpha: 0.85),
                    ),
                    const SizedBox(width: 4),
                  ],
                  Container(
                    width: 6,
                    height: 6,
                    decoration: BoxDecoration(
                      shape: BoxShape.circle,
                      color: (enabled && widget.connected)
                          ? const Color(0xFF22C55E)
                          : widget.subFg.withValues(alpha: 0.45),
                    ),
                  ),
                ],
              ),
              Container(
                height: 22,
                decoration: BoxDecoration(
                  color:
                      (widget.isDark ? Colors.black : const Color(0xFF0F172A))
                          .withValues(alpha: widget.isDark ? 0.22 : 0.075),
                  borderRadius: BorderRadius.circular(7.5),
                ),
                child: LiquidBubbleSurface(
                  controller: _segCtrl,
                  isDarkGlass: widget.isDark,
                  preset: LiquidBubblePreset.segmentedPill,
                  child: Row(
                    children: [
                      for (var i = 0; i < _modes.length; i++) ...[
                        if (i > 0) const SizedBox(width: 3),
                        Expanded(
                          child: LiquidBubbleItem(
                            key: _pillKeys[_modes[i].$1],
                            id: _modes[i].$1,
                            enabled: enabled,
                            borderRadius: 7.5,
                            tintColor: normalized == _modes[i].$1
                                ? widget.accent
                                : null,
                            onTap: enabled
                                ? () => widget.onSelectMode!(_modes[i].$1)
                                : null,
                            child: SizedBox(
                              height: 22,
                              child: Center(
                                child: Text(
                                  _modes[i].$2,
                                  style: TextStyle(
                                    color:
                                        (enabled && normalized == _modes[i].$1)
                                        ? Colors.white
                                        : widget.fg.withValues(alpha: 0.85),
                                    fontSize: 10.6,
                                    fontWeight:
                                        (enabled && normalized == _modes[i].$1)
                                        ? FontWeight.w700
                                        : FontWeight.w500,
                                    height: 1.0,
                                  ),
                                ),
                              ),
                            ),
                          ),
                        ),
                      ],
                    ],
                  ),
                ),
              ),
            ],
          ),
        ),
      ),
    );
  }
}

class _QuickTile extends StatelessWidget {
  const _QuickTile({
    required this.id,
    required this.icon,
    required this.title,
    required this.subtitle,
    required this.active,
    required this.isDark,
    required this.fg,
    required this.subFg,
    required this.cardBg,
    required this.cardBorder,
    required this.accent,
    required this.onTap,
    this.onSecondaryTap,
  });

  final String id;
  final IconData icon;
  final String title;
  final String subtitle;
  final bool active;
  final bool isDark;
  final Color fg;
  final Color subFg;
  final Color cardBg;
  final Color cardBorder;
  final Color accent;
  final VoidCallback onTap;
  final VoidCallback? onSecondaryTap;

  @override
  Widget build(BuildContext context) {
    final bg = active ? accent.withValues(alpha: isDark ? 0.22 : 0.14) : cardBg;
    final border = active
        ? accent.withValues(alpha: isDark ? 0.38 : 0.28)
        : cardBorder;

    return LiquidBubbleItem(
      id: id,
      borderRadius: 15.0,
      tintColor: active
          ? accent.withValues(alpha: isDark ? 0.24 : 0.18)
          : (isDark
                ? Colors.white.withValues(alpha: 0.09)
                : Colors.white.withValues(alpha: 0.22)),
      onTap: onTap,
      onSecondaryTap: onSecondaryTap,
      child: Container(
        height: 58,
        padding: const EdgeInsets.symmetric(horizontal: 10),
        decoration: BoxDecoration(
          color: bg,
          borderRadius: BorderRadius.circular(15),
          border: Border.all(color: border, width: 0.75),
        ),
        child: Row(
          children: [
            Container(
              width: 30,
              height: 30,
              decoration: BoxDecoration(
                shape: BoxShape.circle,
                color: active
                    ? accent
                    : (isDark
                          ? Colors.white.withValues(alpha: 0.11)
                          : const Color(0xFF0F172A).withValues(alpha: 0.10)),
              ),
              child: Icon(icon, size: 16, color: active ? Colors.white : fg),
            ),
            const SizedBox(width: 9),
            Expanded(
              child: Column(
                mainAxisAlignment: MainAxisAlignment.center,
                crossAxisAlignment: CrossAxisAlignment.start,
                children: [
                  Text(
                    title,
                    maxLines: 1,
                    overflow: TextOverflow.ellipsis,
                    style: TextStyle(
                      color: fg,
                      fontSize: 12.2,
                      fontWeight: FontWeight.w600,
                      height: 1.15,
                    ),
                  ),
                  Text(
                    subtitle,
                    maxLines: 1,
                    overflow: TextOverflow.ellipsis,
                    style: TextStyle(color: subFg, fontSize: 10.5, height: 1.2),
                  ),
                ],
              ),
            ),
          ],
        ),
      ),
    );
  }
}

class _ClashBackButton extends StatefulWidget {
  const _ClashBackButton({required this.accent, required this.onTap});

  final Color accent;
  final VoidCallback onTap;

  @override
  State<_ClashBackButton> createState() => _ClashBackButtonState();
}

class _ClashBackButtonState extends State<_ClashBackButton> {
  bool _hovered = false;

  @override
  Widget build(BuildContext context) {
    return MouseRegion(
      cursor: SystemMouseCursors.click,
      onEnter: (_) => setState(() => _hovered = true),
      onExit: (_) => setState(() => _hovered = false),
      child: GestureDetector(
        behavior: HitTestBehavior.opaque,
        onTap: widget.onTap,
        child: AnimatedContainer(
          duration: const Duration(milliseconds: 110),
          padding: const EdgeInsets.fromLTRB(2, 4, 8, 4),
          decoration: BoxDecoration(
            color: widget.accent.withValues(alpha: _hovered ? 0.22 : 0.12),
            borderRadius: BorderRadius.circular(999),
          ),
          child: Row(
            mainAxisSize: MainAxisSize.min,
            children: <Widget>[
              Icon(Icons.chevron_left_rounded, size: 16, color: widget.accent),
              Text(
                '返回',
                style: TextStyle(
                  color: widget.accent,
                  fontSize: 11.5,
                  fontWeight: FontWeight.w600,
                ),
              ),
            ],
          ),
        ),
      ),
    );
  }
}

class _ClashIconButton extends StatefulWidget {
  const _ClashIconButton({
    required this.icon,
    required this.fg,
    required this.onTap,
    this.spinning = false,
  });

  final IconData icon;
  final Color fg;
  final VoidCallback onTap;
  final bool spinning;

  @override
  State<_ClashIconButton> createState() => _ClashIconButtonState();
}

class _ClashIconButtonState extends State<_ClashIconButton> {
  bool _hovered = false;

  @override
  Widget build(BuildContext context) {
    return MouseRegion(
      cursor: SystemMouseCursors.click,
      onEnter: (_) => setState(() => _hovered = true),
      onExit: (_) => setState(() => _hovered = false),
      child: GestureDetector(
        behavior: HitTestBehavior.opaque,
        onTap: widget.onTap,
        child: AnimatedContainer(
          duration: const Duration(milliseconds: 110),
          width: 22,
          height: 22,
          alignment: Alignment.center,
          decoration: BoxDecoration(
            color: widget.fg.withValues(alpha: _hovered ? 0.16 : 0.07),
            borderRadius: BorderRadius.circular(999),
          ),
          child: widget.spinning
              ? SizedBox(
                  width: 11,
                  height: 11,
                  child: CircularProgressIndicator(
                    strokeWidth: 1.6,
                    color: widget.fg,
                  ),
                )
              : Icon(widget.icon, size: 14, color: widget.fg),
        ),
      ),
    );
  }
}

class _ClashLayoutToggleChip extends StatelessWidget {
  const _ClashLayoutToggleChip({
    required this.dual,
    required this.isDark,
    required this.fg,
    required this.subFg,
    required this.accent,
    required this.onTap,
  });

  final bool dual;
  final bool isDark;
  final Color fg;
  final Color subFg;
  final Color accent;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    return MouseRegion(
      cursor: SystemMouseCursors.click,
      child: GestureDetector(
        behavior: HitTestBehavior.opaque,
        onTap: onTap,
        child: AnimatedContainer(
          duration: const Duration(milliseconds: 120),
          height: 22,
          padding: const EdgeInsets.symmetric(horizontal: 6),
          decoration: BoxDecoration(
            color: dual
                ? accent.withValues(alpha: isDark ? 0.30 : 0.17)
                : (isDark
                      ? Colors.white.withValues(alpha: 0.08)
                      : const Color(0xFF0F172A).withValues(alpha: 0.06)),
            borderRadius: BorderRadius.circular(999),
            border: Border.all(
              color: dual ? accent.withValues(alpha: 0.55) : Colors.transparent,
              width: 0.7,
            ),
          ),
          child: Row(
            mainAxisSize: MainAxisSize.min,
            children: <Widget>[
              Icon(
                dual ? Icons.grid_view_rounded : Icons.view_list_rounded,
                size: 11.5,
                color: dual ? accent : subFg,
              ),
              const SizedBox(width: 3),
              Text(
                dual ? '双列' : '单列',
                style: TextStyle(
                  color: dual ? fg : subFg,
                  fontSize: 9.8,
                  fontWeight: dual ? FontWeight.w700 : FontWeight.w500,
                  height: 1.0,
                ),
              ),
            ],
          ),
        ),
      ),
    );
  }
}

class _ClashMiniModePills extends StatelessWidget {
  const _ClashMiniModePills({
    required this.mode,
    required this.enabled,
    required this.isDark,
    required this.fg,
    required this.accent,
    required this.onSelect,
  });

  static const List<(String id, String label)> _modes = [
    ('rule', '规则'),
    ('global', '全局'),
    ('direct', '直连'),
  ];

  final String mode;
  final bool enabled;
  final bool isDark;
  final Color fg;
  final Color accent;
  final ValueChanged<String> onSelect;

  @override
  Widget build(BuildContext context) {
    final normalized = mode.toLowerCase();
    return Container(
      height: 22,
      padding: const EdgeInsets.all(1.5),
      decoration: BoxDecoration(
        color: (isDark ? Colors.black : const Color(0xFF0F172A)).withValues(
          alpha: isDark ? 0.24 : 0.075,
        ),
        borderRadius: BorderRadius.circular(7.5),
      ),
      child: Row(
        mainAxisSize: MainAxisSize.min,
        children: <Widget>[
          for (final item in _modes)
            GestureDetector(
              behavior: HitTestBehavior.opaque,
              onTap: enabled ? () => onSelect(item.$1) : null,
              child: AnimatedContainer(
                duration: const Duration(milliseconds: 140),
                width: 34,
                alignment: Alignment.center,
                decoration: BoxDecoration(
                  color: enabled && normalized == item.$1
                      ? accent
                      : Colors.transparent,
                  borderRadius: BorderRadius.circular(6),
                ),
                child: Text(
                  item.$2,
                  style: TextStyle(
                    color: enabled && normalized == item.$1
                        ? Colors.white
                        : fg.withValues(alpha: 0.85),
                    fontSize: 10.2,
                    fontWeight: enabled && normalized == item.$1
                        ? FontWeight.w700
                        : FontWeight.w500,
                    height: 1.0,
                  ),
                ),
              ),
            ),
        ],
      ),
    );
  }
}

class _ClashGroupChip extends StatelessWidget {
  const _ClashGroupChip({
    required this.label,
    required this.active,
    required this.pinned,
    required this.isDark,
    required this.fg,
    required this.subFg,
    required this.accent,
    required this.onTap,
    this.onSecondaryTapUp,
  });

  final String label;
  final bool active;
  final bool pinned;
  final bool isDark;
  final Color fg;
  final Color subFg;
  final Color accent;
  final VoidCallback onTap;
  final GestureTapUpCallback? onSecondaryTapUp;

  @override
  Widget build(BuildContext context) {
    return MouseRegion(
      cursor: SystemMouseCursors.click,
      child: GestureDetector(
        behavior: HitTestBehavior.opaque,
        onTap: onTap,
        onSecondaryTapUp: onSecondaryTapUp,
        child: AnimatedContainer(
          duration: const Duration(milliseconds: 140),
          padding: const EdgeInsets.symmetric(horizontal: 9, vertical: 4),
          alignment: Alignment.center,
          decoration: BoxDecoration(
            color: active
                ? accent.withValues(alpha: isDark ? 0.32 : 0.18)
                : (isDark
                      ? Colors.white.withValues(alpha: 0.06)
                      : const Color(0xFF0F172A).withValues(alpha: 0.05)),
            borderRadius: BorderRadius.circular(999),
            border: Border.all(
              color: active
                  ? accent.withValues(alpha: 0.55)
                  : (isDark
                        ? Colors.white.withValues(alpha: 0.10)
                        : const Color(0xFF0F172A).withValues(alpha: 0.08)),
              width: 0.7,
            ),
          ),
          child: Row(
            mainAxisSize: MainAxisSize.min,
            children: <Widget>[
              if (pinned) ...<Widget>[
                Icon(
                  Icons.push_pin_rounded,
                  size: 9.5,
                  color: active ? accent : subFg,
                ),
                const SizedBox(width: 3),
              ],
              Text(
                label,
                maxLines: 1,
                style: TextStyle(
                  color: active ? fg : subFg,
                  fontSize: 10.6,
                  fontWeight: active ? FontWeight.w700 : FontWeight.w500,
                  height: 1.1,
                ),
              ),
            ],
          ),
        ),
      ),
    );
  }
}

/// Desktop-friendly scroll behavior for the Clash proxy panel: mouse drags,
/// wheel and precision touchpads all scroll the list (Flutter desktop omits
/// the mouse from dragDevices by default).
class _ClashPointerScrollBehavior extends MaterialScrollBehavior {
  const _ClashPointerScrollBehavior();

  @override
  Set<PointerDeviceKind> get dragDevices => const <PointerDeviceKind>{
    PointerDeviceKind.touch,
    PointerDeviceKind.mouse,
    PointerDeviceKind.trackpad,
    PointerDeviceKind.stylus,
  };
}

/// Horizontally paged proxy-group selector: mouse wheel / trackpad scrolls the
/// chips sideways, dragging works with the mouse, and subtle edge chevrons
/// page left/right whenever more groups are available off-screen.
class _ClashGroupChipBar extends StatefulWidget {
  const _ClashGroupChipBar({
    required this.groups,
    required this.selectedGroup,
    this.pinnedGroups = const <String>[],
    required this.isDark,
    required this.fg,
    required this.subFg,
    required this.accent,
    required this.onSelect,
    this.onGroupSecondaryTapUp,
  });

  final List<ClashProxyGroup> groups;
  final String selectedGroup;
  final List<String> pinnedGroups;
  final bool isDark;
  final Color fg;
  final Color subFg;
  final Color accent;
  final ValueChanged<String> onSelect;
  final void Function(ClashProxyGroup group, Offset globalPosition)?
  onGroupSecondaryTapUp;

  @override
  State<_ClashGroupChipBar> createState() => _ClashGroupChipBarState();
}

class _ClashGroupChipBarState extends State<_ClashGroupChipBar> {
  final ScrollController _ctrl = ScrollController();
  bool _canLeft = false;
  bool _canRight = false;
  bool _updateScheduled = false;

  @override
  void initState() {
    super.initState();
    _ctrl.addListener(_scheduleUpdate);
    _scheduleUpdate();
  }

  @override
  void didUpdateWidget(covariant _ClashGroupChipBar oldWidget) {
    super.didUpdateWidget(oldWidget);
    _scheduleUpdate();
  }

  @override
  void dispose() {
    _ctrl.removeListener(_scheduleUpdate);
    _ctrl.dispose();
    super.dispose();
  }

  void _scheduleUpdate() {
    if (_updateScheduled) return;
    _updateScheduled = true;
    WidgetsBinding.instance.addPostFrameCallback((_) {
      _updateScheduled = false;
      if (!mounted) return;
      _updateArrows();
    });
  }

  void _updateArrows() {
    if (!_ctrl.hasClients) return;
    final position = _ctrl.position;
    if (!position.hasContentDimensions || !position.hasViewportDimension) {
      return;
    }
    final canLeft = position.pixels > position.minScrollExtent + 0.5;
    final canRight = position.pixels < position.maxScrollExtent - 0.5;
    if (canLeft != _canLeft || canRight != _canRight) {
      setState(() {
        _canLeft = canLeft;
        _canRight = canRight;
      });
    }
  }

  void _scrollBy(double delta) {
    if (!_ctrl.hasClients) return;
    final position = _ctrl.position;
    if (!position.hasContentDimensions) return;
    final target = (position.pixels + delta).clamp(
      position.minScrollExtent,
      position.maxScrollExtent,
    );
    if ((target - position.pixels).abs() > 0.5) {
      _ctrl.animateTo(
        target.toDouble(),
        duration: const Duration(milliseconds: 200),
        curve: PrismMotion.decelerate,
      );
    }
  }

  void _handleSignal(PointerSignalEvent event) {
    if (event is! PointerScrollEvent) return;
    final raw = event.scrollDelta.dy != 0
        ? event.scrollDelta.dy
        : event.scrollDelta.dx;
    if (raw == 0) return;
    _scrollBy(raw.sign * 96.0);
  }

  Widget _arrow({
    required IconData icon,
    required bool visible,
    required bool pointsLeft,
  }) {
    final size = visible ? 17.0 : 0.0;
    return AnimatedContainer(
      duration: const Duration(milliseconds: 140),
      width: size,
      height: 22,
      alignment: Alignment.center,
      child: visible
          ? GlassGlow(
              clipper: ShapeBorderClipper(
                shape: LiquidRoundedSuperellipse(borderRadius: 11),
              ),
              glowColor: widget.accent.withValues(alpha: 0.20),
              glowRadius: 0.9,
              glowOnTapOnly: true,
              child: MouseRegion(
                cursor: SystemMouseCursors.click,
                child: GestureDetector(
                  key: ValueKey<String>(
                    pointsLeft ? 'clash_groups_prev' : 'clash_groups_next',
                  ),
                  behavior: HitTestBehavior.opaque,
                  onTap: () => _scrollBy(pointsLeft ? -104.0 : 104.0),
                  child: SizedBox(
                    width: 17,
                    height: 22,
                    child: Icon(icon, size: 15, color: widget.subFg),
                  ),
                ),
              ),
            )
          : const SizedBox.shrink(),
    );
  }

  @override
  Widget build(BuildContext context) {
    return SizedBox(
      height: 22,
      child: Row(
        children: <Widget>[
          _arrow(
            icon: Icons.chevron_left_rounded,
            visible: _canLeft,
            pointsLeft: true,
          ),
          Expanded(
            child: Listener(
              behavior: HitTestBehavior.translucent,
              onPointerSignal: _handleSignal,
              child: NotificationListener<ScrollMetricsNotification>(
                onNotification: (_) {
                  _scheduleUpdate();
                  return false;
                },
                child: ScrollConfiguration(
                  behavior: const _ClashPointerScrollBehavior(),
                  child: ListView.separated(
                    controller: _ctrl,
                    scrollDirection: Axis.horizontal,
                    physics: const ClampingScrollPhysics(),
                    itemCount: widget.groups.length,
                    separatorBuilder: (_, _) => const SizedBox(width: 5),
                    itemBuilder: (context, idx) {
                      final grp = widget.groups[idx];
                      final active = grp.name == widget.selectedGroup;
                      return _ClashGroupChip(
                        label: grp.name,
                        active: active,
                        pinned: widget.pinnedGroups.contains(grp.name),
                        isDark: widget.isDark,
                        fg: widget.fg,
                        subFg: widget.subFg,
                        accent: widget.accent,
                        onTap: () => widget.onSelect(grp.name),
                        onSecondaryTapUp: widget.onGroupSecondaryTapUp == null
                            ? null
                            : (d) => widget.onGroupSecondaryTapUp!(
                                grp,
                                d.globalPosition,
                              ),
                      );
                    },
                  ),
                ),
              ),
            ),
          ),
          _arrow(
            icon: Icons.chevron_right_rounded,
            visible: _canRight,
            pointsLeft: false,
          ),
        ],
      ),
    );
  }
}
