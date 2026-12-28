#!/usr/bin/env python3
"""Glass geometry source contracts; not UIKit/device proof.

Locks the fixes for two on-device defects:
  1. Expand double-frame: glass jumped to final model geometry around
     still-animating content. Bind must copy presentation geometry while an
     ancestor animation is in flight -- but ONLY for the expanding/
     collapsing module; applying it page-wide made the whole page's glass
     vanish/reappear around a collapse. Now Playing expand must run the
     same presentation-sampling display link as collapse.
  2. Paging separation: refresh is suppressed while scrolling, so scroll
     events must reparent/sync glass themselves, and glass whose anchor is
     not fully inside the scroll visible rect must be hidden (the padded,
     unclipped plate otherwise shows ahead of its clipped module). Hiding
     may only be set during an active paging scroll with no transition in
     progress, and is cleared on expand/collapse/finish/scroll-end.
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


class ScrollSync(unittest.TestCase):
    def test_scroll_event_syncs_geometry(self):
        scroll = section(HOST, 'static void C27GlassScrollDidScroll',
                         'static void C27GlassScrollDidEndDecel')
        self.assertIn('C27GlassScrollSyncGeometry(shell,scrollView)', scroll)
        # Backdrop suspension stays throttled; geometry sync does not.
        self.assertIn('>= 40.0', scroll)

    def test_scroll_sync_reparents_and_copies_presentation(self):
        sync = section(HOST, 'static void C27GlassScrollSyncGeometry',
                       '// Suspend CABackdropLayer')
        self.assertIn('insertSubview:g aboveSubview:a', sync)
        self.assertIn('C27GlassCopyPresentationGeometry(b,fallback)', sync)
        # Geometry syncs on every scroll event, not only when model
        # bounds/position happen to differ (anchorPoint/transform included
        # via the copy helper).
        self.assertNotIn('CGRectEqualToRect(g.bounds,a.bounds)', sync)
        self.assertNotIn('CGPointEqualToPoint(g.layer.position', sync)
        # Slider geometry keeps its single writer; inside plates ride anchor.
        self.assertIn('b.inside || b.sliderOwner', sync)
        self.assertIn('C27MediaClockIsActive(b)', sync)

    def test_hiding_until_anchor_fully_inside_exact_visible_rect(self):
        helper = section(HOST, 'C27GlassAnchorNotFullyInScrollVisibleRect',
                         'static void C27GlassSetScrollHidden')
        # Partially-entered anchors hide too, not just fully-offscreen ones.
        self.assertIn('CGRectContainsRect(CGRectInset(visExact,-0.5,-0.5)', helper)
        # The 120pt prefetch is for backdrop suspension only, never hiding.
        self.assertNotIn('120', helper)
        sync = section(HOST, 'static void C27GlassScrollSyncGeometry',
                       '// Suspend CABackdropLayer')
        self.assertIn('C27GlassAnchorNotFullyInScrollVisibleRect(a,scrollView,visExact)', sync)
        # panelHost / inside / sliderOwner plates are never scroll-hidden.
        self.assertIn('b.panelHost', sync)
        self.assertIn('mayHide && !b.inside && !b.sliderOwner', sync)

    def test_suspension_update_never_sets_scroll_hidden(self):
        suspension = section(HOST, 'static void C27GlassUpdateBackdropSuspension(id shell) {',
                             'void C27GlassRefreshModules')
        # No hiding decision here at all: only clearing, and not mid-scroll.
        self.assertNotIn('NotFullyInScrollVisibleRect', suspension)
        self.assertNotIn('visExact', suspension)
        self.assertIn('clearScrollHidden', suspension)
        self.assertIn('if (clearScrollHidden) C27GlassSetScrollHidden(b,NO);', suspension)
        self.assertIn('c27CollapsingExpanded', suspension)
        self.assertIn('c27SuspendBackgroundDuringExpand', suspension)
        # Backdrop prefetch margin is unchanged.
        self.assertIn('-24.0, -120.0', suspension)

    def test_scroll_hidden_folded_into_visibility_all_paths(self):
        self.assertIn('glassScrollHidden', VIEW_H)
        vis = section(HOST, 'static void C27GlassApplyVisibility',
                      '@implementation C27GlassBinding')
        # inside, connectivity, sliderTrack and normal paths all consult it.
        self.assertGreaterEqual(vis.count('glassScrollHidden'), 4)

    def test_hiding_only_during_active_scroll_without_transition(self):
        sync = section(HOST, 'static void C27GlassScrollSyncGeometry',
                       '// Suspend CABackdropLayer')
        self.assertIn('scrollView.dragging || scrollView.decelerating || scrollView.tracking', sync)
        self.assertIn('BOOL mayHide=activelyScrolling && !hasExpanded &&', sync)
        self.assertIn('!c27CollapsingExpanded && !c27SuspendBackgroundDuringExpand', sync)

    def test_scroll_hidden_cleared_at_transition_and_scroll_end(self):
        expand = section(HOST, 'static void C27GlassExpand',
                         '// Native CAAnimation clock coupling')
        self.assertIn('C27GlassClearAllScrollHidden();', expand)
        collapse = section(HOST, 'static void C27GlassCollapse',
                           'static void C27GlassFinish')
        self.assertIn('C27GlassClearAllScrollHidden();', collapse)
        finish = section(HOST, 'static void C27GlassFinish',
                         'static void C27GlassEditing')
        self.assertIn('C27GlassClearAllScrollHidden();', finish)
        end_decel = section(HOST, 'static void C27GlassScrollDidEndDecel',
                            'static void C27GlassScrollDidEndDrag')
        self.assertIn('C27GlassClearAllScrollHidden();', end_decel)
        end_drag = section(HOST, 'static void C27GlassScrollDidEndDrag',
                           'static void C27GlassModuleSize')
        self.assertIn('if (!decelerate)', end_drag)
        self.assertIn('C27GlassClearAllScrollHidden();', end_drag)
        # Clearing goes through ApplyVisibility so hidden state re-derives.
        clear = section(HOST, 'static void C27GlassClearAllScrollHidden',
                        '// Cheap per-scroll-event')
        self.assertIn('C27GlassSetScrollHidden(b,NO)', clear)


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
        # Mid-animation reparent keeps glass beside the material.
        self.assertIn('insertSubview:binding.glass aboveSubview:anchor', tick)

    def test_media_stop_resets_direction_state(self):
        stop = section(HOST, 'static void C27MediaStop(void)',
                       '@interface C27MediaFrameObserver')
        self.assertIn('C27MediaExpanding=NO; C27MediaSawMotion=NO;', stop)
        self.assertIn('[binding.glass endTransitionGeometry];', stop)


class FlashGuards(unittest.TestCase):
    def test_ignores_screen_clip_true(self):
        # Restored to the 2.1.7 value: false coincided with whole-page glass
        # vanishing around collapse.
        self.assertIn('"ignoresScreenClip", "setIgnoresScreenClip:", '
                      'NSNumber(value: true)', SURFACE)
        self.assertNotIn('"ignoresScreenClip", "setIgnoresScreenClip:", '
                         'NSNumber(value: false)', SURFACE)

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
