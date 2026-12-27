import 'dart:ui' as ui;

import 'package:liquid_glass_widgets/liquid_glass_widgets.dart';
import 'package:material_ui/material_ui.dart';

import '../models/taskbar_models.dart';
import '../motion/prism_popup_unfold.dart';

/// Purpose-matched popup entrance presets.
enum LiquidPopupMotion {
  /// Lively elastic spring bloom (`GlassSpring.bouncy`) — unified across all popups.
  bouncyPop,

  /// Crisp, agile spring lift (`GlassSpring.snappy`).
  snappyPop,

  /// Calm iOS 26 glass materialization.
  materializeCalm,

  /// Deliberate, architectural iOS 26 materialization + gentle rise.
  materializeGrand,
}

/// Coordinates smooth open & close spring transitions and 1:1 frozen desktop
/// backdrop geometry for any [LiquidPopupShell] without requiring every menu
/// widget to thread visibility or backdrop boilerplate.
class LiquidPopupTransitionScope extends InheritedWidget {
  const LiquidPopupTransitionScope({
    required this.visible,
    required super.child,
    this.onDismissed,
    this.backdrop,
    this.popupLeft,
    this.popupTop,
    this.anchorX,
    this.anchorPoint,
    this.anchorWidth = 40.0,
    this.anchorHeight = 40.0,
    this.jelly = true,
    this.scaleContent = true,
    this.liquidSelection = false,
    this.anchorRadius = 18.0,
    super.key,
  });

  final bool visible;
  final VoidCallback? onDismissed;
  final BackdropInfo? backdrop;
  final double? popupLeft;
  final double? popupTop;

  /// Local x coordinate (inside the popup panel box) of the taskbar icon or
  /// cursor control the popup springs out of. Null falls back to center.
  final double? anchorX;

  /// Local 2D origin in the popup panel's coordinate space (may be below the
  /// panel box for the Start icon or near the edge for a mouse cursor).
  final Offset? anchorPoint;

  /// Size of the real anchor control (Start icon/menu button = 40×40; bare
  /// cursor point = 0×0, matching FlClash's `point & Size.zero` context menu).
  final double anchorWidth;
  final double anchorHeight;

  /// Whether popup rounded-corner jelly unfold animation is enabled.
  final bool jelly;

  /// Whether popup content zooms with the platter (false keeps large Start
  /// Menu content pinned so it does not fold in from the anchor dot).
  final bool scaleContent;

  /// Start-Menu entrance: start from the full liquid selection box around the
  /// Start button and unfold toward the upper-right.
  final bool liquidSelection;
  final double anchorRadius;

  static LiquidPopupTransitionScope? maybeOf(BuildContext context) =>
      context.dependOnInheritedWidgetOfExactType<LiquidPopupTransitionScope>();

  @override
  bool updateShouldNotify(LiquidPopupTransitionScope oldWidget) =>
      visible != oldWidget.visible ||
      onDismissed != oldWidget.onDismissed ||
      backdrop != oldWidget.backdrop ||
      popupLeft != oldWidget.popupLeft ||
      popupTop != oldWidget.popupTop ||
      anchorX != oldWidget.anchorX ||
      anchorPoint != oldWidget.anchorPoint ||
      anchorWidth != oldWidget.anchorWidth ||
      anchorHeight != oldWidget.anchorHeight ||
      jelly != oldWidget.jelly ||
      scaleContent != oldWidget.scaleContent ||
      liquidSelection != oldWidget.liquidSelection ||
      anchorRadius != oldWidget.anchorRadius;
}

/// Converts bar glass settings into popup-safe optical settings, folding
/// iOS 27 alternating-row [LiquidGlassSettings.frost] into a clean continuous
/// Gaussian blur sigma for zero-lag popup rendering.
LiquidGlassSettings resolveAnimatedPopupGlassSettings(
  LiquidGlassSettings base,
) {
  final combinedBlur = (base.blur + base.frost * base.frostOpacity * 1.15)
      .clamp(0.0, 14.0);
  return base.copyWith(
    blur: combinedBlur,
    frost: 0.0,
    frostOpacity: 0.0,
    frostClamp: 0.0,
    frostWeight: 1.0,
  );
}

/// Self-contained, zero-`BackdropFilter`, zero-`toImageSync` Liquid Glass plate
/// rendered directly from the popup's 1:1 cropped desktop capture texture via a
/// single-pass Impeller analytic refraction + chromatic dispersion + specular
/// rim shader (`shaders/popup_liquid_glass.frag`).
///
/// Because this plate uses forward `ImageFiltered` passes over the cropped
/// desktop texture instead of a full-window `BackdropFilterLayer`:
/// - Zero per-frame `picture.toImageSync` SDF rasterization stalls on the UI thread.
/// - Zero 1-frame `GeometryTransformTrackingLayer` refraction lag during spring motion.
/// - Zero full-window blur overdraw (only blurs the popup's exact bounding box).
/// - 100% composable inside hardware `Opacity` + `Transform.translate` + `Transform.scale`
///   for locked 60–144+ FPS entrance and exit animations with zero frame-0 flash.
class LiquidPopupGlassPlate extends StatefulWidget {
  const LiquidPopupGlassPlate({
    required this.width,
    required this.height,
    required this.radius,
    required this.isDarkGlass,
    required this.glassSettings,
    this.backdrop,
    this.popupLeft,
    this.popupTop,
    this.surfaceTint,
    this.rimAlphaLight = 0.46,
    this.rimAlphaDark = 0.18,
    this.rimWidth = 0.9,
    super.key,
  });

  static const String _shaderAssetPath = 'shaders/popup_liquid_glass.frag';
  static ui.FragmentProgram? _cachedProgram;
  static Future<void>? _warmUpFuture;

  /// Pre-compiles `shaders/popup_liquid_glass.frag` at app startup so the very
  /// first menu open renders with zero shader-compilation hitch.
  static Future<void> preWarm() {
    if (_cachedProgram != null) return Future<void>.value();
    return _warmUpFuture ??= _loadProgram();
  }

  static Future<void> _loadProgram() async {
    if (!ui.ImageFilter.isShaderFilterSupported) return;
    try {
      _cachedProgram = await ui.FragmentProgram.fromAsset(_shaderAssetPath);
    } catch (_) {
      // Falls back cleanly to standard frosted surface in tests/non-Impeller.
    }
  }

  final double width;
  final double height;
  final double radius;
  final bool isDarkGlass;
  final LiquidGlassSettings glassSettings;
  final BackdropInfo? backdrop;
  final double? popupLeft;
  final double? popupTop;
  final Color? surfaceTint;
  final double rimAlphaLight;
  final double rimAlphaDark;
  final double rimWidth;

  @override
  State<LiquidPopupGlassPlate> createState() => _LiquidPopupGlassPlateState();
}

class _LiquidPopupGlassPlateState extends State<LiquidPopupGlassPlate> {
  ui.FragmentShader? _shader;

  @override
  void initState() {
    super.initState();
    _initShaderIfReady();
  }

  void _initShaderIfReady() {
    if (!ui.ImageFilter.isShaderFilterSupported) return;
    final cached = LiquidPopupGlassPlate._cachedProgram;
    if (cached != null) {
      _shader = cached.fragmentShader();
      return;
    }
    LiquidPopupGlassPlate.preWarm().then((_) {
      if (!mounted) return;
      final loaded = LiquidPopupGlassPlate._cachedProgram;
      if (loaded != null && _shader == null) {
        setState(() {
          _shader = loaded.fragmentShader();
        });
      }
    });
  }

  @override
  void dispose() {
    _shader?.dispose();
    _shader = null;
    super.dispose();
  }

  Widget _buildCroppedBackdrop(double dpr) {
    final backdrop = widget.backdrop;
    final popupLeft = widget.popupLeft;
    final popupTop = widget.popupTop;
    final hasValidOverlayTexture =
        backdrop != null &&
        popupLeft != null &&
        popupTop != null &&
        backdrop.overlayTextureId >= 0 &&
        backdrop.overlayWidth > 0 &&
        backdrop.overlayHeight > 0;

    if (!hasValidOverlayTexture) {
      return DecoratedBox(
        decoration: BoxDecoration(
          gradient: LinearGradient(
            begin: Alignment.topLeft,
            end: Alignment.bottomRight,
            colors: widget.isDarkGlass
                ? const [
                    Color(0xD81D2230),
                    Color(0xD8282E3E),
                    Color(0xD81A1E28),
                  ]
                : const [
                    Color(0xDCEBD9C5),
                    Color(0xDCD6B99B),
                    Color(0xDCF0E1D0),
                  ],
          ),
        ),
        child: const SizedBox.expand(),
      );
    }

    return ClipRect(
      child: Stack(
        fit: StackFit.expand,
        children: [
          Positioned(
            left: backdrop.overlayOriginX / dpr - popupLeft,
            top: backdrop.overlayOriginY / dpr - popupTop,
            width: backdrop.overlayWidth / dpr,
            height: backdrop.overlayHeight / dpr,
            child: Texture(
              textureId: backdrop.overlayTextureId,
              filterQuality: FilterQuality.medium,
            ),
          ),
        ],
      ),
    );
  }

  @override
  Widget build(BuildContext context) {
    final dpr = MediaQuery.devicePixelRatioOf(context);
    final settings = resolveAnimatedPopupGlassSettings(widget.glassSettings);
    final blurSigma = settings.blur.clamp(0.0, 14.0);

    Widget backdropContent = _buildCroppedBackdrop(dpr);

    if (blurSigma > 0.05) {
      backdropContent = ClipRect(
        child: ImageFiltered(
          imageFilter: ui.ImageFilter.blur(
            sigmaX: blurSigma,
            sigmaY: blurSigma,
            tileMode: ui.TileMode.clamp,
          ),
          child: backdropContent,
        ),
      );
    }

    final shader = _shader;
    if (ui.ImageFilter.isShaderFilterSupported && shader != null) {
      final gc = settings.glassColor;
      final st = widget.surfaceTint ?? const Color(0x00000000);
      shader
        // Slots 0-1: uSize (overwritten by Impeller to exact physical input size)
        ..setFloat(0, (widget.width * dpr).clamp(1.0, 16384.0))
        ..setFloat(1, (widget.height * dpr).clamp(1.0, 16384.0))
        // Slots 2-5: uGeom (logicalWidth, logicalHeight, cornerRadius, thickness)
        ..setFloat(2, widget.width)
        ..setFloat(3, widget.height)
        ..setFloat(4, widget.radius)
        ..setFloat(5, settings.thickness)
        // Slots 6-9: uOptics (refractiveIndex, chromaticAberration, saturation, lightIntensity)
        ..setFloat(6, settings.refractiveIndex)
        ..setFloat(7, settings.chromaticAberration)
        ..setFloat(8, settings.saturation)
        ..setFloat(9, settings.lightIntensity)
        // Slots 10-13: uGlassColor RGBA
        ..setFloat(10, gc.r)
        ..setFloat(11, gc.g)
        ..setFloat(12, gc.b)
        ..setFloat(13, gc.a)
        // Slots 14-17: uRim (rimLight, rimShade, fresnelStrength, isDark)
        ..setFloat(14, settings.rimLight)
        ..setFloat(15, settings.rimShade)
        ..setFloat(16, settings.fresnelStrength)
        ..setFloat(17, widget.isDarkGlass ? 1.0 : 0.0)
        // Slots 18-21: uSurfaceTint RGBA
        ..setFloat(18, st.r)
        ..setFloat(19, st.g)
        ..setFloat(20, st.b)
        ..setFloat(21, st.a);

      return ImageFiltered(
        imageFilter: ui.ImageFilter.shader(shader),
        child: backdropContent,
      );
    }

    // Clean non-Impeller / test fallback with matching rounded superellipse rim.
    final rimColor = Colors.white.withValues(
      alpha: widget.isDarkGlass ? widget.rimAlphaDark : widget.rimAlphaLight,
    );
    final baseTint =
        widget.surfaceTint ??
        (widget.isDarkGlass
            ? const Color(0xFF181C26).withValues(alpha: 0.45)
            : Colors.white.withValues(alpha: 0.34));

    return ClipPath(
      clipper: ShapeBorderClipper(
        shape: RoundedSuperellipseBorder(
          borderRadius: BorderRadius.circular(widget.radius),
        ),
      ),
      child: Stack(
        fit: StackFit.expand,
        children: [
          backdropContent,
          DecoratedBox(
            decoration: ShapeDecoration(
              color: baseTint,
              shape: RoundedSuperellipseBorder(
                borderRadius: BorderRadius.circular(widget.radius),
                side: BorderSide(color: rimColor, width: widget.rimWidth),
              ),
            ),
            child: const SizedBox.expand(),
          ),
        ],
      ),
    );
  }
}

/// Paints the native desktop snapshot captured for the active overlay, aligned
/// 1:1 with the real screen pixels behind [popupLeft]/[popupTop]. Falls back to
/// a soft desktop-like gradient when no valid capture texture exists.
Widget buildOverlayDesktopBackdropLayer({
  required double dpr,
  required BackdropInfo? backdrop,
  required double? popupLeft,
  required double? popupTop,
  required bool isDarkGlass,
}) {
  final b = backdrop;
  final left = popupLeft;
  final top = popupTop;
  final hasCaptured =
      b != null &&
      left != null &&
      top != null &&
      b.overlayTextureId >= 0 &&
      b.overlayWidth > 0 &&
      b.overlayHeight > 0;
  if (!hasCaptured) {
    return DecoratedBox(
      decoration: BoxDecoration(
        gradient: LinearGradient(
          begin: Alignment.topLeft,
          end: Alignment.bottomRight,
          colors: isDarkGlass
              ? const [Color(0xFF3A4A78), Color(0xFF1B2438), Color(0xFF0B0F1B)]
              : const [Color(0xFFF7FAFF), Color(0xFFDCE7FF), Color(0xFFC9D8F6)],
        ),
      ),
      child: const SizedBox.expand(),
    );
  }
  return ClipRect(
    child: Stack(
      fit: StackFit.expand,
      children: [
        Positioned(
          left: b.overlayOriginX / dpr - left,
          top: b.overlayOriginY / dpr - top,
          width: b.overlayWidth / dpr,
          height: b.overlayHeight / dpr,
          child: Texture(
            textureId: b.overlayTextureId,
            filterQuality: FilterQuality.medium,
          ),
        ),
      ],
    ),
  );
}

/// Frosted Liquid Glass surface for standalone overlay popups (notably the
/// taskbar / pinned-icon right-click menu): draws the captured desktop
/// snapshot underneath, then a real [BackdropFilter] Gaussian blur with a
/// translucent tint gradient, bright specular rim, top highlight bar, sheen
/// and elevation shadow. Unlike a plain dark tint, this stays visibly glassy
/// over flat bright backgrounds (white web pages / light windows).
class LiquidFrostedGlassSurface extends StatelessWidget {
  const LiquidFrostedGlassSurface({
    required this.width,
    required this.height,
    required this.radius,
    required this.isDarkGlass,
    this.blurSigma = 16.0,
    this.backdrop,
    this.popupLeft,
    this.popupTop,
    this.child,
    super.key,
  });

  final double width;
  final double height;
  final double radius;
  final bool isDarkGlass;
  final double blurSigma;
  final BackdropInfo? backdrop;
  final double? popupLeft;
  final double? popupTop;
  final Widget? child;

  Widget _buildBackdrop(double dpr) => buildOverlayDesktopBackdropLayer(
    dpr: dpr,
    backdrop: backdrop,
    popupLeft: popupLeft,
    popupTop: popupTop,
    isDarkGlass: isDarkGlass,
  );

  @override
  Widget build(BuildContext context) {
    final dpr = MediaQuery.devicePixelRatioOf(context).clamp(1.0, 4.0);
    final shape = RoundedSuperellipseBorder(
      borderRadius: BorderRadius.circular(radius),
    );
    final topColor = isDarkGlass
        ? const Color(0xFF5370CC).withValues(alpha: 0.62)
        : Colors.white.withValues(alpha: 0.80);
    final midColor = isDarkGlass
        ? const Color(0xFF212D4D).withValues(alpha: 0.52)
        : const Color(0xFFF2F6FF).withValues(alpha: 0.60);
    final bottomColor = isDarkGlass
        ? const Color(0xFF0B1020).withValues(alpha: 0.56)
        : const Color(0xFFD8E4FF).withValues(alpha: 0.64);
    final rimColor = Colors.white.withValues(alpha: isDarkGlass ? 0.52 : 0.94);

    final glass = ClipPath(
      clipper: ShapeBorderClipper(shape: shape),
      child: BackdropFilter(
        filter: ui.ImageFilter.blur(
          sigmaX: blurSigma,
          sigmaY: blurSigma,
          tileMode: ui.TileMode.clamp,
        ),
        child: DecoratedBox(
          decoration: ShapeDecoration(
            gradient: LinearGradient(
              begin: Alignment.topLeft,
              end: Alignment.bottomRight,
              stops: const <double>[0.0, 0.48, 1.0],
              colors: <Color>[topColor, midColor, bottomColor],
            ),
            shape: RoundedSuperellipseBorder(
              borderRadius: BorderRadius.circular(radius),
              side: BorderSide(color: rimColor, width: 1.15),
            ),
          ),
          child: Stack(
            fit: StackFit.expand,
            children: <Widget>[
              DecoratedBox(
                decoration: BoxDecoration(
                  gradient: LinearGradient(
                    begin: const Alignment(-0.9, -1.0),
                    end: const Alignment(0.9, 0.4),
                    colors: <Color>[
                      Colors.white.withValues(alpha: isDarkGlass ? 0.14 : 0.32),
                      Colors.white.withValues(alpha: 0.0),
                      Colors.white.withValues(alpha: isDarkGlass ? 0.05 : 0.14),
                    ],
                  ),
                ),
              ),
              Positioned(
                left: radius * 0.72,
                right: radius * 0.72,
                top: 0.8,
                height: 1.15,
                child: DecoratedBox(
                  decoration: BoxDecoration(
                    borderRadius: BorderRadius.circular(2),
                    gradient: LinearGradient(
                      colors: <Color>[
                        Colors.white.withValues(alpha: 0.0),
                        Colors.white.withValues(
                          alpha: isDarkGlass ? 0.72 : 0.96,
                        ),
                        Colors.white.withValues(alpha: 0.0),
                      ],
                    ),
                  ),
                ),
              ),
              Positioned(
                left: radius * 0.95,
                right: radius * 0.95,
                bottom: 0.9,
                height: 0.9,
                child: DecoratedBox(
                  decoration: BoxDecoration(
                    borderRadius: BorderRadius.circular(2),
                    gradient: LinearGradient(
                      colors: <Color>[
                        Colors.white.withValues(alpha: 0.0),
                        Colors.white.withValues(
                          alpha: isDarkGlass ? 0.20 : 0.34,
                        ),
                        Colors.white.withValues(alpha: 0.0),
                      ],
                    ),
                  ),
                ),
              ),
              ?child,
            ],
          ),
        ),
      ),
    );

    return DecoratedBox(
      decoration: BoxDecoration(
        borderRadius: BorderRadius.circular(radius),
        boxShadow: <BoxShadow>[
          BoxShadow(
            color: Colors.black.withValues(alpha: isDarkGlass ? 0.46 : 0.22),
            blurRadius: radius * 1.9,
            spreadRadius: 0.5,
            offset: Offset(0, radius * 0.52),
          ),
        ],
      ),
      child: Stack(
        fit: StackFit.expand,
        children: <Widget>[_buildBackdrop(dpr), glass],
      ),
    );
  }
}

/// Shared zero-flash, locked-high-FPS Liquid Glass popup shell powered by
/// [GlassSpring] elastic physics and [LiquidPopupGlassPlate].
class LiquidPopupShell extends StatefulWidget {
  const LiquidPopupShell({
    required this.motion,
    required this.width,
    required this.height,
    required this.radius,
    required this.isDarkGlass,
    required this.glassSettings,
    required this.child,
    this.alignment = Alignment.bottomCenter,
    this.surfaceTint,
    this.rimAlphaLight = 0.46,
    this.rimAlphaDark = 0.18,
    this.rimWidth = 0.9,
    this.frostedGlass = false,
    this.onMotionFrame,
    super.key,
  });

  final LiquidPopupMotion motion;
  final double width;
  final double height;
  final double radius;
  final bool isDarkGlass;
  final LiquidGlassSettings glassSettings;
  final Alignment alignment;
  final Color? surfaceTint;
  final double rimAlphaLight;
  final double rimAlphaDark;
  final double rimWidth;

  /// When true the shell paints [LiquidFrostedGlassSurface] (real backdrop
  /// blur + bright rim + highlight) instead of the captured-texture shader
  /// plate, so the popup shows unmistakable frosted glass over any wallpaper.
  final bool frostedGlass;
  final void Function(double dy, double sx, double sy, double opacity)?
  onMotionFrame;
  final Widget child;

  @override
  State<LiquidPopupShell> createState() => _LiquidPopupShellState();
}

class _LiquidPopupShellState extends State<LiquidPopupShell> {
  @override
  Widget build(BuildContext context) {
    final scope = LiquidPopupTransitionScope.maybeOf(context);
    final visible = scope?.visible ?? true;
    final backdrop = scope?.backdrop;
    final popupLeft = scope?.popupLeft;
    final popupTop = scope?.popupTop;
    final anchorX = scope?.anchorX;
    final anchorPoint = scope?.anchorPoint;
    final anchorWidth = scope?.anchorWidth ?? 40.0;
    final anchorHeight = scope?.anchorHeight ?? 40.0;
    final jelly = scope?.jelly ?? true;
    final scaleContent = scope?.scaleContent ?? true;
    final liquidSelection = scope?.liquidSelection ?? false;
    final anchorRadius = scope?.anchorRadius ?? 18.0;

    // The morphing superellipse clip is painted by PrismPopupUnfold's custom
    // render object using the animated frame radius. Do not pre-clip the content
    // to the settled radius here: doing so makes content corners stay square-ish
    // at the final 24px radius while the glass platter is still morphing with a
    // larger liquid radius.
    final contentTree = RepaintBoundary(child: widget.child);

    return PrismPopupUnfold(
      width: widget.width,
      height: widget.height,
      radius: widget.radius,
      visible: visible,
      anchorX: anchorX ?? widget.width * 0.5,
      anchorPoint: anchorPoint,
      anchorWidth: anchorWidth,
      anchorHeight: anchorHeight,
      jelly: jelly,
      scaleContent: scaleContent,
      liquidSelection: liquidSelection,
      anchorRadius: anchorRadius,
      onFrame: widget.onMotionFrame,
      onDismissed: scope?.onDismissed,
      surfaceBuilder: (PrismPopupMorphFrame frame) {
        final curWidth = frame.rect.width;
        final curHeight = frame.rect.height;
        final backdropLeft = popupLeft == null
            ? null
            : popupLeft + frame.rect.left;
        final backdropTop = popupTop == null ? null : popupTop + frame.rect.top;
        if (widget.frostedGlass) {
          return LiquidFrostedGlassSurface(
            width: curWidth,
            height: curHeight,
            radius: frame.radius,
            isDarkGlass: widget.isDarkGlass,
            blurSigma: resolveAnimatedPopupGlassSettings(widget.glassSettings)
                .blur
                .clamp(10.0, 24.0),
            backdrop: backdrop,
            popupLeft: backdropLeft,
            popupTop: backdropTop,
          );
        }
        return LiquidPopupGlassPlate(
          width: curWidth,
          height: curHeight,
          radius: frame.radius,
          isDarkGlass: widget.isDarkGlass,
          glassSettings: widget.glassSettings,
          backdrop: backdrop,
          popupLeft: backdropLeft,
          popupTop: backdropTop,
          surfaceTint: widget.surfaceTint,
          rimAlphaLight: widget.rimAlphaLight,
          rimAlphaDark: widget.rimAlphaDark,
          rimWidth: widget.rimWidth,
        );
      },
      child: contentTree,
    );
  }
}
