import 'dart:math' as math;
import 'dart:ui' show ImageFilter, TileMode;

import 'package:flutter/physics.dart';
import 'package:flutter/rendering.dart';
import 'package:flutter/widgets.dart';

import 'prism_motion.dart';

/// Snapshot of one frame of a prism_ui popup unfold.
@immutable
class PrismPopupMorphFrame {
  const PrismPopupMorphFrame({
    required this.rect,
    required this.radius,
    required this.progress,
    required this.settled,
    required this.contentScale,
    required this.contentOpacity,
    required this.contentBlur,
    required this.opacity,
    required this.closing,
    this.closingScale = 1.0,
  });

  /// Current popup platter rectangle in local panel coordinates.
  final Rect rect;

  /// Animated continuous-rounded-superellipse corner radius for the platter.
  final double radius;

  /// Raw spring progress (may overshoot 1 during the open spring, exactly like
  /// prism_ui's `_open.x(time)`).
  final double progress;

  /// Clamped 0..1 progress used for content reveal.
  final double settled;

  /// Uniform scale applied to the full-size content inside the platter.
  final double contentScale;

  /// Content reveal opacity (fades in as the platter opens).
  final double contentOpacity;

  /// Content reveal blur sigma (prism_ui popup's frosted-in blur).
  final double contentBlur;

  /// Whole-popup visibility (glass + content).
  final double opacity;

  /// Whole-platter shrink scale during prism_ui's 200 ms dismiss (1 -> 0.8).
  final double closingScale;

  final bool closing;
}

typedef PrismPopupSurfaceBuilder = Widget Function(PrismPopupMorphFrame frame);

/// Continuous rounded-superellipse (Flutter `RSuperellipse` / SwiftUI
/// `.continuous`, the shape prism_ui uses for FlClash menu cards):
/// `RoundedSuperellipseBorder(borderRadius: circular(radius)).getOuterPath`.
Path prismPopupCardPath(Rect rect, double radius) {
  if (rect.width <= 0 || rect.height <= 0) {
    return Path();
  }
  final r = radius
      .clamp(0.0, math.min(rect.width, rect.height) * 0.5)
      .toDouble();
  if (r <= 0.01) {
    return Path()..addRect(rect);
  }
  return RoundedSuperellipseBorder(borderRadius: BorderRadius.circular(r))
      .getOuterPath(rect);
}

/// Prism UI popup unfold, ported from `prism_ui/popup.dart`'s
/// `_RenderPopupMorph` + `AnchoredPopupRoute` — the exact motion FlClash uses
/// for its menu cards:
///
/// 1. A tiny glass dot (0.41 × the anchor control's shortest side) appears
///    centered on the real anchor rect (Start icon, menu button or cursor).
/// 2. One spring (`stiffness: 400, ratio: 0.754`, linear 450 ms clock) drives
///    every part: scale/width/height/center all interpolate with the raw
///    spring value (so the card slightly overshoots then settles). The height
///    starts as `card.width` (a circle at progress 0) and becomes the card
///    height; anchor aspect beyond-square is preserved via `_beyondRound`.
/// 3. A delayed corner spring (`stiffness: 324, ratio: 0.75`, 70 ms delay,
///    reach 0.48 × card width) starts at capsule/circle radius, stretches past
///    the settled radius and eases into the card's 24px superellipse corners.
/// 4. Content is clipped to the morphing superellipse, uniformly scaled to
///    `platter.width / card.width`, fades in with raw progress and blurs with
///    `sqrt((4*(1-p))² + (1.9*riseAndFall(t, .069, 2.1))²)`.
/// 5. Dismiss (no source snapshot): the card freezes, scales 1 → 0.8 around
///    the anchor point over 200 ms with `easeOut`, and fades out.
class PrismPopupUnfold extends StatefulWidget {
  const PrismPopupUnfold({
    super.key,
    required this.width,
    required this.height,
    required this.radius,
    required this.child,
    this.visible = true,
    this.anchorX,
    this.anchorPoint,
    this.anchorRect,
    this.anchorWidth = 40.0,
    this.anchorHeight = 40.0,
    this.jelly = true,
    this.scaleContent = true,
    this.liquidSelection = false,
    this.anchorRadius = 18.0,
    this.surfaceBuilder,
    this.onFrame,
    this.onDismissed,
    this.openDuration = PrismMotion.popupOpenDuration,
    this.closeDuration = PrismMotion.popupCloseDuration,
  });

  final double width;
  final double height;
  final double radius;
  final Widget child;

  final bool visible;

  /// Local x coordinate of the anchor control (defaults to panel center).
  /// The default anchor rect is a bottom-anchored control centered on this x.
  final double? anchorX;

  /// 2D local origin point (may sit outside the panel box, e.g. the taskbar
  /// Start icon or the mouse cursor). The glass dot starts centered here and
  /// spreads outward into the full card.
  final Offset? anchorPoint;

  /// Explicit local anchor control rect. Overrides [anchorX] when provided.
  final Rect? anchorRect;

  /// Anchor control size used with [anchorPoint] (or the default bottom
  /// anchor). Pass 0×0 for a bare cursor/point anchor like FlClash's
  /// right-click `ContextMenuRegion` (`point & Size.zero`).
  final double anchorWidth;
  final double anchorHeight;

  /// Whether the rounded-corner jelly spring unfold is enabled. When false,
  /// the popup uses a calm fade + 1.5% scale without anchor dot, corner
  /// spring or content blur.
  final bool jelly;

  /// Whether the full-size content zooms with the platter (`prism_ui` default).
  /// Large fixed-layout panels such as the Start Menu disable this so their
  /// content stays pinned in place and is merely revealed by the expanding
  /// glass platter instead of folding/sliding in from the anchor dot.
  final bool scaleContent;

  /// Start-Menu style entrance: instead of prism_ui's tiny dot and giant
  /// corner overshoot, the platter starts as the exact selection box around
  /// the anchor control (matching the taskbar's liquid selection lens) and
  /// unfolds from there toward the upper-right into the full panel, with the
  /// corner radius easing smoothly from [anchorRadius] to [radius].
  final bool liquidSelection;

  /// Initial selection-box corner radius for [liquidSelection].
  final double anchorRadius;

  /// Optional background/surface builder (e.g. `LiquidPopupGlassPlate`) that
  /// is laid out at the morphing platter rect with its animated corner radius.
  final PrismPopupSurfaceBuilder? surfaceBuilder;

  /// Legacy taskbar-preview callback: dy, sx, sy, opacity.
  final void Function(double dy, double sx, double sy, double opacity)? onFrame;

  final VoidCallback? onDismissed;
  final Duration openDuration;
  final Duration closeDuration;

  @override
  State<PrismPopupUnfold> createState() => _PrismPopupUnfoldState();
}

class _PrismPopupUnfoldState extends State<PrismPopupUnfold>
    with SingleTickerProviderStateMixin {
  late final AnimationController _clock;
  SpringSimulation? _openSim;
  final _cornerSim = SpringSimulation(PrismMotion.popupCornerSpring, 1, 0, 0);

  bool _closing = false;
  bool _openFinished = false;
  bool _overshotOpen = false;
  bool _dismissed = false;
  bool _hasOpened = false;
  bool _simpleMode = false;
  double _closingFrom = 1.0;
  PrismPopupMorphFrame? _closingFrame;

  @override
  void initState() {
    super.initState();
    _clock = AnimationController(vsync: this, duration: widget.openDuration)
      ..addListener(_handleTick);
    _clock.addStatusListener(_handleStatus);
    if (widget.visible) {
      _hasOpened = true;
      _beginOpen(from: 0.0);
    }
    WidgetsBinding.instance.addPostFrameCallback((_) {
      if (!mounted) return;
      if (!widget.visible && !_hasOpened && !_closing) {
        _notifyDismissed();
      }
      _emitFrame();
    });
  }

  @override
  void didUpdateWidget(covariant PrismPopupUnfold oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (widget.visible == oldWidget.visible) return;
    if (widget.visible) {
      final current = _closing
          ? (_closingFrame?.settled ?? 0.0)
          : _computeFrame().settled.clamp(0.0, 1.0);
      _dismissed = false;
      _closing = false;
      _closingFrame = null;
      _openFinished = false;
      _hasOpened = true;
      _clock.stop();
      _beginOpen(from: current);
    } else {
      _startClose();
    }
  }

  void _beginOpen({required double from}) {
    _openFinished = false;
    _overshotOpen = false;
    _closingFrame = null;
    _simpleMode = !widget.jelly;
    if (_simpleMode) {
      _openSim = null;
      _clock.duration = const Duration(milliseconds: 170);
      _clock.forward(from: 0.0);
      return;
    }
    _openSim = SpringSimulation(PrismMotion.popupOpenSpring, from, 1.0, 0);
    _clock.duration = widget.openDuration;
    _clock.forward(from: 0.0);
  }

  void _startClose() {
    final currentFrame = _computeFrame();
    final currentProgress = currentFrame.settled.clamp(0.0, 1.0);
    if (_simpleMode) {
      final current = currentProgress;
      if (current <= 0.005) {
        _completeImmediateClose();
        return;
      }
      _dismissed = false;
      _closing = true;
      _closingFrom = current;
      _openFinished = false;
      _clock.stop();
      _clock.duration = const Duration(milliseconds: 140);
      _clock.forward(from: 0.0);
      return;
    }
    // prism_ui: a popup with no source-control snapshot returns by scaling
    // its frozen frame 1 -> 0.8 toward the anchor and fading over 200 ms.
    if (currentProgress <= 0.005 && !_openFinished) {
      _completeImmediateClose();
      return;
    }
    _dismissed = false;
    _closing = true;
    _closingFrom = 1.0;
    _closingFrame = currentFrame;
    _openFinished = false;
    _clock.stop();
    _clock.duration = widget.closeDuration;
    _clock.forward(from: 0.0);
  }

  void _completeImmediateClose() {
    _closing = true;
    _closingFrom = 0.0;
    _closingFrame = null;
    _openFinished = false;
    _clock.stop();
    WidgetsBinding.instance.addPostFrameCallback((_) {
      if (!mounted) return;
      _emitFrame();
      _notifyDismissed();
    });
  }

  void _handleStatus(AnimationStatus status) {
    if (status != AnimationStatus.completed) return;
    if (_closing) {
      _notifyDismissed();
    } else if ((_openSim != null || _simpleMode) && !_openFinished) {
      _openFinished = true;
      _emitFrame();
      if (mounted) setState(() {});
    }
  }

  void _notifyDismissed() {
    if (_dismissed) return;
    _dismissed = true;
    widget.onDismissed?.call();
  }

  void _handleTick() {
    _emitFrame();
  }

  void _emitFrame() {
    final cb = widget.onFrame;
    if (cb == null) return;
    final frame = _computeFrame();
    final w = widget.width <= 0 ? 1.0 : widget.width;
    final h = widget.height <= 0 ? 1.0 : widget.height;
    cb(
      0.0, // bottom-anchored: vertical translation stays 0
      (frame.rect.width / w).clamp(0.0, 1.0),
      (frame.rect.height / h).clamp(0.0, 1.0),
      (frame.opacity * frame.contentOpacity).clamp(0.0, 1.0),
    );
  }

  /// The real source control rect in panel coordinates, mirroring prism_ui's
  /// `anchor` rect. Cursor-anchored menus pass a 0×0 rect like FlClash's
  /// `ContextMenuRegion` (`point & Size.zero`).
  Rect _anchorRect() {
    final w = widget.width;
    final h = widget.height;
    final point = widget.anchorPoint;
    if (point != null) {
      return Rect.fromCenter(
        center: point,
        width: widget.anchorWidth,
        height: widget.anchorHeight,
      );
    }

    final explicit = widget.anchorRect;
    if (explicit != null) {
      return explicit;
    }

    final aw = math.min(widget.anchorWidth, math.max(0.0, w));
    final ah = math.min(widget.anchorHeight, math.max(0.0, h));
    final anchorX = widget.anchorX ?? (w * 0.5);
    final double left = (anchorX - aw * 0.5)
        .clamp(0.0, math.max(0.0, w - aw))
        .toDouble();
    return Rect.fromLTWH(left, h - ah, aw, ah);
  }

  PrismPopupMorphFrame _settledFrame() {
    return PrismPopupMorphFrame(
      rect: Rect.fromLTWH(0, 0, widget.width, widget.height),
      radius: widget.radius,
      progress: 1,
      settled: 1,
      contentScale: 1,
      contentOpacity: 1,
      contentBlur: 0,
      opacity: 1,
      closing: false,
    );
  }

  /// Exact prism_ui `_RenderPopupMorph._openingOf` + content reveal formula.
  PrismPopupMorphFrame _openingFrame(
    double time,
    double raw,
    Rect target,
    Rect anchor,
  ) {
    final w = widget.width;
    final h = widget.height;
    final settled = raw.clamp(0.0, 1.0);
    if (widget.liquidSelection) {
      // Start at the liquid selection box around the Start button, then unfold
      // toward the upper-right into the menu card. The selection box is
      // positioned just above the dock inside the panel box (the taskbar's own
      // liquid lens stays visible on the button below), so the morph never
      // paints over the taskbar or gets clipped square at the panel edge.
      Rect start = anchor;
      if (start.bottom > h) {
        start = start.shift(Offset(0, h - start.bottom));
      }
      if (start.top < 0) {
        start = start.shift(Offset(0, -start.top));
      }
      if (start.right > w) {
        start = start.shift(Offset(w - start.right, 0));
      }
      if (start.left < 0) {
        start = start.shift(Offset(-start.left, 0));
      }
      Rect rect = Rect.lerp(start, target, raw)!;
      // Clamp the open spring's slight overshoot to the panel box so the
      // superellipse corners are never sliced into square corners.
      if (raw > 1.0) {
        final left = rect.left.clamp(0.0, w).toDouble();
        final top = rect.top.clamp(0.0, h).toDouble();
        final right = rect.right.clamp(0.0, w).toDouble();
        final bottom = rect.bottom.clamp(0.0, h).toDouble();
        rect = Rect.fromLTRB(
          left,
          top,
          math.max(left, right),
          math.max(top, bottom),
        );
      }
      final shortest = math.max(0.001, math.min(rect.width, rect.height));
      final startShortest = math.max(
        0.001,
        math.min(start.width, start.height),
      );
      final targetShortest = math.max(
        0.001,
        math.min(target.width, target.height),
      );
      final startRadius = widget.anchorRadius
          .clamp(0.0, startShortest * 0.5)
          .toDouble();
      final startRatio = startRadius / startShortest;
      final endRatio =
          widget.radius.clamp(0.0, targetShortest * 0.5) / targetShortest;
      // Keep the corner radius proportionally round ("liquid") through most
      // of the unfold, then ease down to the card's 24px radius near the end.
      // The ratio never drops below the settled card ratio, so the corners
      // never flatten to square mid-flight and pop back to round.
      final cornerT = ((raw - 0.4) / 0.6).clamp(0.0, 1.0);
      final cornerBlend = cornerT * cornerT * (3.0 - 2.0 * cornerT);
      final ratio = startRatio + (endRatio - startRatio) * cornerBlend;
      final radius = (shortest * ratio).clamp(0.0, shortest * 0.5).toDouble();
      final blur = widget.scaleContent
          ? math.sqrt(
              math.pow(PrismMotion.popupContentBlur * (1.0 - settled), 2) +
                  math.pow(
                    PrismMotion.popupContentBlurBump *
                        PrismMotion.popupBlurBump(time),
                    2,
                  ),
            )
          : 0.0;
      return PrismPopupMorphFrame(
        rect: rect,
        radius: radius,
        progress: raw,
        settled: settled,
        contentScale: widget.scaleContent ? rect.width / w : 1.0,
        // Start Menu / Search reveal fixed content purely through the growing
        // liquid clip. No per-frame blur filter or opacity layer is applied to
        // the content: those offscreen layers shifted raster pixels sub-pixel
        // while expanding and snapped back when the layer disappeared at the
        // end of the animation.
        contentOpacity: widget.scaleContent ? settled : 1.0,
        contentBlur: blur,
        opacity: 1.0,
        closing: false,
      );
    }

    final shortestAnchor = anchor.shortestSide;
    final startScale = shortestAnchor <= 0.0
        ? 0.0
        : PrismMotion.popupPlatterInControl * shortestAnchor / w;
    final scale = startScale + (1.0 - startScale) * raw;
    // prism_ui starts the platter's height at `card.width` (a circle/dot) and
    // interpolates to the card height with the raw open spring.
    final heightUnit = w + (h - w) * raw;
    final hideBeyond = (1.0 - raw).clamp(0.0, 1.0);
    final beyondW = math.max(0.0, anchor.width - anchor.height) * hideBeyond;
    final beyondH = math.max(0.0, anchor.height - anchor.width) * hideBeyond;
    final center = Offset.lerp(anchor.center, target.center, raw)!;
    Rect rect = Rect.fromCenter(
      center: center,
      width: math.max(0.0, w * scale + beyondW),
      height: math.max(0.0, heightUnit * scale + beyondH),
    );
    // Bottom-anchored panels (taskbar context menus, Win+X, Control Center,
    // hover previews…) keep the morphing platter inside their panel box so
    // the animation happens entirely above the dock and never overlaps it.
    if (widget.anchorPoint == null && widget.anchorRect == null) {
      final left = rect.left.clamp(0.0, w).toDouble();
      final top = rect.top.clamp(0.0, h).toDouble();
      final right = rect.right.clamp(0.0, w).toDouble();
      final bottom = rect.bottom.clamp(0.0, h).toDouble();
      rect = Rect.fromLTRB(
        left,
        top,
        math.max(left, right),
        math.max(top, bottom),
      );
    }

    final cornerTime = math.max(
      0.0,
      time - PrismMotion.popupCornerDelaySeconds,
    );
    // Clamp the corner spring's negative half-cycle to zero: on wide panels
    // (Start Menu 668px+) prism_ui's raw `card.width * 0.48 * corners` would
    // otherwise dip the radius well below the final card radius mid-flight,
    // making the corners appear to go square before popping back to round.
    final cornerLift = math.max(0.0, _cornerSim.x(cornerTime));
    final corners =
        widget.radius + w * PrismMotion.popupCornerReachPerWidth * cornerLift;
    final radius = math.max(0.0, math.min(heightUnit * 0.5, corners) * scale);

    final blur = math.sqrt(
      math.pow(PrismMotion.popupContentBlur * (1.0 - settled), 2) +
          math.pow(
            PrismMotion.popupContentBlurBump * PrismMotion.popupBlurBump(time),
            2,
          ),
    );

    return PrismPopupMorphFrame(
      rect: rect,
      radius: radius,
      progress: raw,
      settled: settled,
      contentScale: widget.scaleContent ? rect.width / w : 1.0,
      contentOpacity: settled,
      contentBlur: blur,
      opacity: 1.0,
      closing: false,
    );
  }

  PrismPopupMorphFrame _computeFrame() {
    final w = widget.width;
    final h = widget.height;
    final target = Rect.fromLTWH(0, 0, w, h);
    if (w <= 0 || h <= 0) {
      return _settledFrame();
    }

    if (_simpleMode) {
      final fullFrame = PrismPopupMorphFrame(
        rect: target,
        radius: widget.radius,
        progress: _closing ? 0 : 1,
        settled: 1,
        contentScale: 1,
        contentOpacity: 1,
        contentBlur: 0,
        opacity: 1,
        closing: false,
      );
      if (_closing) {
        final d = _clock.value.clamp(0.0, 1.0);
        final opacity = ((1.0 - d) * _closingFrom.clamp(0.0, 1.0)).clamp(
          0.0,
          1.0,
        );
        final shrink = PrismMotion.decelerate.transform(d);
        return PrismPopupMorphFrame(
          rect: target,
          radius: widget.radius,
          progress: 0,
          settled: 0,
          contentScale: (1.0 - 0.015 * shrink).clamp(0.0, 1.0),
          contentOpacity: 1.0,
          contentBlur: 0.0,
          opacity: opacity,
          closing: true,
        );
      }
      if (_openFinished) return fullFrame;
      final t = _clock.value.clamp(0.0, 1.0);
      final eased = PrismMotion.decelerate.transform(t);
      return PrismPopupMorphFrame(
        rect: target,
        radius: widget.radius,
        progress: eased,
        settled: eased,
        contentScale: (0.985 + 0.015 * eased).clamp(0.0, 1.0),
        contentOpacity: eased,
        contentBlur: 0.0,
        opacity: eased,
        closing: false,
      );
    }

    if (_closing) {
      final frozen = _closingFrame ?? _settledFrame();
      final d = _clock.value.clamp(0.0, 1.0);
      final shrink = Curves.easeOut.transform(d);
      final scale = 1.0 + (PrismMotion.popupDismissScale - 1.0) * shrink;
      return PrismPopupMorphFrame(
        rect: frozen.rect,
        radius: frozen.radius,
        progress: frozen.progress,
        settled: frozen.settled,
        contentScale: frozen.contentScale,
        contentOpacity: frozen.contentOpacity,
        contentBlur: frozen.contentBlur,
        opacity: (1.0 - shrink).clamp(0.0, 1.0),
        closing: true,
        closingScale: scale,
      );
    }

    if (_openFinished) {
      return _settledFrame();
    }

    final anchor = _anchorRect();
    final sim = _openSim;
    if (sim == null) {
      return _openingFrame(0.0, 0.0, target, anchor);
    }
    final openSeconds =
        widget.openDuration.inMicroseconds / Duration.microsecondsPerSecond;
    final t = _clock.value * openSeconds;
    final raw = sim.x(t);
    if (raw >= 1.0) {
      _overshotOpen = true;
    }
    var progress = raw;
    if (_overshotOpen) {
      // After the single open overshoot never let the underdamped tail dip
      // back below the target (that reversal made the glass border shimmer
      // right after expansion). Snap to the exact settled geometry once the
      // remaining overshoot is sub-pixel so the rim is rock-stable.
      progress = math.max(raw, 1.0);
      if (progress < 1.001) {
        progress = 1.0;
      }
    }
    return _openingFrame(t, progress, target, anchor);
  }

  Offset _closingPivot() {
    final anchor = _anchorRect().center;
    return Offset(
      anchor.dx.clamp(0.0, widget.width),
      anchor.dy.clamp(0.0, widget.height),
    );
  }

  @override
  void dispose() {
    _clock.removeListener(_handleTick);
    _clock.removeStatusListener(_handleStatus);
    _clock.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    return SizedBox(
      width: widget.width,
      height: widget.height,
      child: AnimatedBuilder(
        animation: _clock,
        child: widget.child,
        builder: (BuildContext context, Widget? child) {
          final frame = _computeFrame();
          final hasSurfaceSize =
              frame.rect.width > 0.05 && frame.rect.height > 0.05;
          final surface = hasSurfaceSize
              ? widget.surfaceBuilder?.call(frame)
              : null;

          Widget content = _PrismPopupVisual(
            frame: frame,
            cardWidth: widget.width,
            cardHeight: widget.height,
            contentFixed: !widget.scaleContent,
            child: child ?? const SizedBox.shrink(),
          );

          Widget stack = Stack(
            clipBehavior: Clip.none,
            children: <Widget>[
              if (widget.surfaceBuilder != null)
                Positioned.fromRect(
                  rect: hasSurfaceSize
                      ? frame.rect
                      : const Rect.fromLTWH(0, 0, 0.01, 0.01),
                  child: RepaintBoundary(
                    child: surface ?? const SizedBox.shrink(),
                  ),
                ),
              Positioned.fill(child: content),
            ],
          );

          if (frame.closingScale != 1.0) {
            final pivot = _closingPivot();
            stack = Transform(
              transform: Matrix4.translationValues(pivot.dx, pivot.dy, 0)
                ..multiply(
                  Matrix4.diagonal3Values(
                    frame.closingScale,
                    frame.closingScale,
                    1,
                  ),
                )
                ..multiply(Matrix4.translationValues(-pivot.dx, -pivot.dy, 0)),
              child: stack,
            );
          }

          return Opacity(opacity: frame.opacity.clamp(0.0, 1.0), child: stack);
        },
      ),
    );
  }
}

class _PrismPopupVisual extends SingleChildRenderObjectWidget {
  const _PrismPopupVisual({
    required this.frame,
    required this.cardWidth,
    required this.cardHeight,
    required this.contentFixed,
    super.child,
  });

  final PrismPopupMorphFrame frame;
  final double cardWidth;
  final double cardHeight;
  final bool contentFixed;

  @override
  RenderObject createRenderObject(BuildContext context) {
    return _RenderPrismPopupVisual(frame, cardWidth, cardHeight, contentFixed);
  }

  @override
  void updateRenderObject(
    BuildContext context,
    covariant _RenderPrismPopupVisual renderObject,
  ) {
    renderObject
      ..frame = frame
      ..cardWidth = cardWidth
      ..cardHeight = cardHeight
      ..contentFixed = contentFixed;
  }
}

/// Paints the morphing superellipse platter + scaled/blurred/faded content
/// exactly like prism_ui's `_RenderPopupMorph`, while keeping the full panel
/// box hit-testable (prism's RenderProxyBox does not clip hit tests to the
/// morphing platter, so popup content is interactive from the first frame).
class _RenderPrismPopupVisual extends RenderProxyBox {
  _RenderPrismPopupVisual(
    this._frame,
    this._cardWidth,
    this._cardHeight,
    this._contentFixed,
  );

  PrismPopupMorphFrame _frame;
  double _cardWidth;
  double _cardHeight;
  bool _contentFixed;

  set frame(PrismPopupMorphFrame value) {
    _frame = value;
    markNeedsPaint();
  }

  set cardWidth(double value) {
    if (value == _cardWidth) return;
    _cardWidth = value;
    markNeedsPaint();
  }

  set cardHeight(double value) {
    if (value == _cardHeight) return;
    _cardHeight = value;
    markNeedsPaint();
  }

  set contentFixed(bool value) {
    if (value == _contentFixed) return;
    _contentFixed = value;
    markNeedsPaint();
  }

  @override
  bool get alwaysNeedsCompositing => child != null;

  Matrix4 _contentMatrix() {
    if (_contentFixed) {
      return Matrix4.identity();
    }
    final s = _frame.contentScale;
    return Matrix4.translationValues(
        _frame.rect.center.dx,
        _frame.rect.center.dy,
        0,
      )
      ..multiply(Matrix4.diagonal3Values(s, s, 1))
      ..multiply(
        Matrix4.translationValues(-_cardWidth * 0.5, -_cardHeight * 0.5, 0),
      );
  }

  @override
  void paint(PaintingContext context, Offset offset) {
    final child = this.child;
    if (child == null) return;
    final rect = _frame.rect;
    final reveal = _frame.contentOpacity.clamp(0.0, 1.0);
    if (rect.width <= 0.05 || rect.height <= 0.05 || reveal <= 0.001) {
      return;
    }
    final clip = prismPopupCardPath(rect, _frame.radius);
    if (clip.getBounds().isEmpty) return;
    final alpha = Color.getAlphaFromOpacity(reveal);
    final sigma = _frame.contentBlur.clamp(0.0, 12.0);

    void paintChild(PaintingContext ctx, Offset off) {
      if (_contentFixed) {
        // Fixed panels (Start Menu / Search) are painted directly at their
        // final panel origin so their pixels never move during the clip
        // unfold, and no extra compositing transform layer is inserted.
        ctx.paintChild(child, off);
        return;
      }
      ctx.pushTransform(
        needsCompositing,
        off,
        _contentMatrix(),
        (PaintingContext ctx, Offset off) => ctx.paintChild(child, off),
      );
    }

    void paintBlurred(PaintingContext ctx, Offset off) {
      if (sigma < 0.1) {
        paintChild(ctx, off);
        return;
      }
      ctx.pushLayer(
        ImageFilterLayer(
          imageFilter: ImageFilter.blur(
            sigmaX: sigma,
            sigmaY: sigma,
            tileMode: TileMode.decal,
          ),
        ),
        paintChild,
        off,
      );
    }

    context.pushClipPath(needsCompositing, offset, Offset.zero & size, clip, (
      PaintingContext ctx,
      Offset off,
    ) {
      if (alpha == 255) {
        paintBlurred(ctx, off);
      } else if (alpha > 0) {
        ctx.pushOpacity(off, alpha, paintBlurred);
      }
    });
  }
}

/// Small spring scale/fade pop for centered dialogs that do not have a fixed
/// height to unfold from (e.g. the Start Menu folder rename dialog).
class PrismPopupScaleIn extends StatelessWidget {
  const PrismPopupScaleIn({
    super.key,
    required this.child,
    this.duration = PrismMotion.common,
    this.alignment = Alignment.center,
    this.enabled = true,
  });

  final Widget child;
  final Duration duration;
  final AlignmentGeometry alignment;
  final bool enabled;

  @override
  Widget build(BuildContext context) {
    if (!enabled) {
      return child;
    }
    return TweenAnimationBuilder<double>(
      tween: Tween<double>(begin: 0.0, end: 1.0),
      duration: duration,
      curve: Curves.linear,
      builder: (BuildContext context, double t, Widget? child) {
        final curved = PrismMotion.popCurve.transform(t.clamp(0.0, 1.0));
        final scale = (0.82 + 0.18 * curved).clamp(0.80, 1.06);
        return Opacity(
          opacity: t.clamp(0.0, 1.0),
          child: Transform.scale(
            scale: scale,
            alignment: alignment,
            child: child,
          ),
        );
      },
      child: child,
    );
  }
}
