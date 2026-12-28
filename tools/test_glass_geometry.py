#!/usr/bin/env python3
"""Glass geometry source contracts; not UIKit/device proof.

Locks the fixes for two on-device defects:
  1. Expand double-frame: glass jumped to final model geometry around
     still-animating content. For anchors that do not fill their container,
     Bind copies presentation geometry while an ancestor animation is in
     flight -- but ONLY for the expanding/collapsing module; applying it
     page-wide made the whole page's glass vanish/reappear around a collapse.
  2. Paging separation: the glass is ATTACHED to the module container
     ONCE and forever (sibling directly above the anchor, frame ==
     anchor.frame, flexible width/height autoresizing, no eligibility
     guard, never reparented/detached/re-bound by refresh, layout, scroll
     or expand/collapse), so paging scroll, ancestor springs, expanded-
     container reparenting and page clipping carry it with the module
     through the view hierarchy. The backdrop also respects scroll
     full-plate backboard geometry. No per-frame geometry copying
     and no hiding glass while paging -- both were tried and rejected.
Plus the ported flash guards: backdrop `enabled` written only on change,
deferred readiness, reparent grace, hidden/alpha never toggling backdrop.

Run: python3 tools/test_glass_geometry.py
"""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
HOST = (ROOT / 'C27GlassHost.m').read_text()
VIEW_M = (ROOT / 'C27GlassView.m').read_text()
VIEW_H = (ROOT / 'C27GlassView.h').read_text()
SURFACE = (ROOT / 'LiquidGlassUI/LGGlassSurface.swift').read_text()
BRIDGE = (ROOT / 'LiquidGlassUI/C27LGSurfaceBridge.swift').read_text()


def section(source, start, end):
    return source.split(start, 1)[1].split(end, 1)[0]


class Attachment(unittest.TestCase):
    def test_no_hiding_anywhere(self):
        # Hiding glass to solve paging separation was rejected on device.
        for src in (HOST, VIEW_M, VIEW_H):
            self.assertNotIn('glassScrollHidden', src)
            self.assertNotIn('ScrollHidden', src)
        suspension = section(HOST, 'static void C27GlassUpdateBackdropSuspension(id shell) {',
                             'void C27GlassRefreshModules')
        self.assertNotIn('desiredHidden', suspension)
        # Backdrop prefetch margin is unchanged.
        self.assertIn('-24.0, -120.0', suspension)

    def test_no_per_frame_follower(self):
        # Attachment is structural; no display-link geometry copying.
        self.assertNotIn('C27GlassFollowTick', HOST)
        self.assertNotIn('viewportMask', HOST)
        scroll = section(HOST, 'static void C27GlassScrollDidScroll',
                         'static void C27GlassScrollDidEndDecel')
        self.assertNotIn('CopyPresentationGeometry', scroll)
        # Backdrop suspension stays throttled on scroll events.
        self.assertIn('>= 40.0', scroll)

    def test_container_attachment_mount(self):
        bind = section(HOST, 'static void C27GlassBind(',
                       'static BOOL C27GlassSliderMaterial')
        # Unconditional attachment: no eligibility guard may reject a module
        # plate back to refresh-time geometry copying (the v3 failure).
        self.assertIn('b.containerAttached=!inside && !sliderTrack && !b.sliderOwner;', bind)
        self.assertNotIn('C27GlassAnchorFillsContainer', HOST)
        self.assertIn('UIViewAutoresizingFlexibleWidth|UIViewAutoresizingFlexibleHeight', bind)
        self.assertIn('b.glass.bounds=anchor.bounds', bind)
        self.assertIn('b.glass.layer.position=anchor.layer.position', bind)
        # Sibling of the anchor, never inside it (blank mask must not clip).
        self.assertIn('[parent insertSubview:b.glass aboveSubview:anchor]', bind)
        # Non-attached plates must not keep autoresizing from a prior state.
        self.assertIn('b.glass.autoresizingMask=UIViewAutoresizingNone', bind)

    def test_forever_attached_never_remounted(self):
        bind = section(HOST, 'static void C27GlassBind(',
                       'static BOOL C27GlassSliderMaterial')
        # Once mounted, Bind early-returns: no reparent, no frame rewrite.
        self.assertIn('if (b.containerAttached && b.glass.superview) {', bind)
        # First mount only when the glass has no superview yet.
        self.assertIn('} else if (!b.glass.superview) {', bind)
        # Refresh must not detach attached bindings it did not walk.
        refresh = section(HOST, 'void C27GlassRefreshModules',
                          'void C27GlassEndPresentation')
        self.assertIn('if (b.containerAttached && b.glass.superview) {', refresh)
        # Dismissal must not mass-detach; glass survives across presentations.
        end = section(HOST, 'void C27GlassEndPresentation',
                      'static void C27GlassQueueRefresh')
        self.assertNotIn('C27GlassDetach(b)', end)
        # Media sampling tick must not reparent the glass.
        tick = section(HOST, '@implementation C27MediaFrameObserver',
                       'static void C27MediaStartSampling')
        self.assertNotIn('insertSubview:binding.glass', tick)
        # No window-loss teardown revoking readiness in the glass view.
        self.assertNotIn('pauseSurface:strongSelf', VIEW_M)
        self.assertNotIn('strongSelf->_hasPresented = NO', VIEW_M)

    def test_unclip_never_page_container(self):
        bind = section(HOST, 'static void C27GlassBind(',
                       'static BOOL C27GlassSliderMaterial')
        self.assertIn('![p.superview isKindOfClass:UIScrollView.class]', bind)

    def test_media_clock_does_not_double_drive_attached(self):
        attach = section(HOST, 'static void C27MediaClockAttach(UIView *media) {',
                         '// The native animator changes')
        self.assertIn('binding.containerAttached', attach)
        sampling = section(HOST, 'static void C27MediaStartSampling',
                           'static void C27GlassCollapse')
        self.assertIn('mediaBinding.containerAttached', sampling)


class ExpandGeometry(unittest.TestCase):
    def test_bind_copies_presentation_while_in_flight(self):
        bind = section(HOST, 'static void C27GlassBind(',
                       'static BOOL C27GlassSliderMaterial')
        self.assertIn('C27GlassChainInFlight(anchor)', bind)
        self.assertIn('!C27MediaClockIsActive(b)', bind)
        # Presentation following is narrowed to the transition module; a
        # root animation must not put the whole page in transition mode.
        self.assertIn('C27GlassBindingInTransitionModule(b,anchor,module)', bind)
        self.assertIn('C27GlassCopyPresentationGeometry(b,fallback)', bind)
        self.assertIn('C27GlassQueuePresentationSettleRefresh()', bind)
        # Settled model sync leaves transition-sprite mode.
        self.assertIn('b.presentationFollowing=NO;', bind)
        self.assertIn('[b.glass endTransitionGeometry];', bind)

    def test_transition_module_detection(self):
        helper = section(HOST, 'static BOOL C27GlassBindingInTransitionModule',
                         'static void C27GlassEndStuckPresentation')
        self.assertIn('"_expandedModule"', helper)
        self.assertIn('c27ClosingModule', helper)
        self.assertIn('sel_registerName("contentView")', helper)
        self.assertIn('[anchor isDescendantOfView:content]', helper)
        self.assertIn('module==m || b.module==m', helper)

    def test_stuck_presentation_cleared_on_early_returns(self):
        helper = section(HOST, 'static void C27GlassEndStuckPresentation',
                         'static void C27GlassBind(')
        self.assertIn('b.presentationFollowing && !C27GlassChainInFlight(anchor)', helper)
        self.assertIn('b.presentationFollowing=NO;', helper)
        self.assertIn('[b.glass endTransitionGeometry];', helper)
        bind = section(HOST, 'static void C27GlassBind(',
                       'static BOOL C27GlassSliderMaterial')
        # Both the media-align and slider-track early returns clean up.
        self.assertGreaterEqual(bind.count('C27GlassEndStuckPresentation(b,anchor);'), 2)

    def test_presentation_copy_is_defensive(self):
        helper = section(HOST, 'static BOOL C27GlassCopyPresentationGeometry',
                         'static BOOL C27GlassVisibleInModule')
        for guard in ('b.inside', 'b.glass.superview!=b.anchor.superview',
                      'C27GlassFiniteRect(native.bounds)',
                      'isfinite(native.cornerRadius)',
                      'CATransform3DIsAffine(native.transform)',
                      'followTransitionBounds:native.bounds'):
            self.assertIn(guard, helper)

    def test_expand_starts_media_sampling_like_collapse(self):
        expand = section(HOST, 'static void C27GlassExpand',
                         '// Native CAAnimation clock coupling')
        self.assertIn('C27MediaStartSampling(expContent,YES)', expand)
        collapse = section(HOST, 'static void C27GlassCollapse',
                           'static void C27GlassFinish')
        self.assertIn('C27MediaStartSampling(media,NO)', collapse)

    def test_expand_settle_requires_seen_motion(self):
        tick = section(HOST, '@implementation C27MediaFrameObserver',
                       'static void C27MediaStartSampling')
        self.assertIn('C27MediaSawMotion=YES', tick)
        self.assertIn('C27MediaExpanding && C27MediaSawMotion', tick)
        # The tick must never reparent the glass (forever attached).
        self.assertNotIn('insertSubview:binding.glass', tick)

    def test_media_stop_resets_direction_state(self):
        stop = section(HOST, 'static void C27MediaStop(void)',
                       '@interface C27MediaFrameObserver')
        self.assertIn('C27MediaExpanding=NO; C27MediaSawMotion=NO;', stop)
        self.assertIn('[binding.glass endTransitionGeometry];', stop)


class FlashGuards(unittest.TestCase):
    def test_ignores_screen_clip_true_full_plate_capture(self):
        # Capture the full padded plate; hierarchy clips the output. The
        # separated slab must not be 'fixed' by deriving backboard geometry
        # from world coordinates or texture size (2.1.8 flicker regression).
        self.assertIn('"ignoresScreenClip", "setIgnoresScreenClip:", '
                      'NSNumber(value: true)', SURFACE)
        self.assertNotIn('"ignoresScreenClip", "setIgnoresScreenClip:", '
                         'NSNumber(value: false)', SURFACE)

    def test_backboard_geometry_from_rect_only_no_world_offset(self):
        # 2.1.8 took clipOffset/viewport origin from f[2]/f[3], which are
        # WORLD/screen coordinates, behind a plausibility gate. At rest the
        # gate failed (origin 0, aligned); scrolling crossed the gate and
        # toggled geometry frame by frame -> whole page flickered. Geometry
        # must come only from the rect size; origin/clipOffset stay zero and
        # texture size must not stand in for plate size (2.1.6 tried that
        # and 2.1.7 reverted it).
        main = (ROOT / 'LiquidGlassBackboard/CC27LGBackboardMain.mm').read_text()
        self.assertIn('req.fullWidthPx = req.widthPx;', main)
        self.assertIn('req.fullHeightPx = req.heightPx;', main)
        self.assertIn('req.clipOffsetX = 0.0f;', main)
        self.assertIn('req.clipOffsetY = 0.0f;', main)
        self.assertIn('*outRect = {0ULL, 0ULL, (uint64_t)f[4], (uint64_t)f[5]}', main)
        self.assertNotIn('req.fullWidthPx = (float)dstW;', main)
        self.assertNotIn('req.clipOffsetX = (float)dstRect.x;', main)
        self.assertNotIn('originX = (uint64_t)f[2]', main)
        self.assertNotIn('originY = (uint64_t)f[3]', main)

    def test_enabled_written_only_on_change(self):
        self.assertIn('var lastEnabled: Bool = true', SURFACE)
        self.assertIn('nativeUnits[i].lastEnabled != enabled', SURFACE)
        self.assertIn('setNativeBackdropEnabled(!nativeBackdropSuspended, '
                      'unitIndex: i)', SURFACE)
        # No remaining unconditional enabled writes in the surface.
        self.assertEqual(SURFACE.count('forKey: "enabled")'), 1)

    def test_bridge_rerenders_only_on_resume(self):
        self.assertIn('let wasSuspended = surface.nativeBackdropSuspended', BRIDGE)
        self.assertIn('if wasSuspended && !suspended', BRIDGE)

    def test_deferred_readiness_and_reparent_grace(self):
        self.assertIn('_detachGeneration', VIEW_M)
        self.assertIn('dispatch_async(dispatch_get_main_queue()', VIEW_M)

    def test_hidden_alpha_do_not_toggle_backdrop(self):
        self.assertIn('BOOL effectiveSuspended = _glassBackdropSuspended;', VIEW_M)
        self.assertNotIn('_glassBackdropSuspended || self.hidden', VIEW_M)


if __name__ == '__main__':
    unittest.main(verbosity=2)
