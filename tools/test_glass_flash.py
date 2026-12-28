#!/usr/bin/env python3
"""Source guards for the expand/collapse glass flash fix.

The flash came from backdrop state being toggled in plain sight while
backboard capture is asynchronous: background tiles suspended at a fixed
280ms whether or not they had faded out, CABackdropLayer.enabled rewritten
on every layout, readiness revoked on the nil half of a synchronous
reparent, new surfaces becoming ready before their first captured frame,
and mid-transition refreshes detaching live bindings. These checks lock
the invariants that prevent each of those; they are source inspection,
not device rendering proof.
"""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
host = (root / "C27GlassHost.m").read_text()
view = (root / "C27GlassView.m").read_text()
surface = (root / "LiquidGlassUI/LGGlassSurface.swift").read_text()
bridge = (root / "LiquidGlassUI/C27LGSurfaceBridge.swift").read_text()

# 1. Background suspension only once a tile has actually faded out, with
#    retries instead of one fixed 280ms guess.
assert "C27GlassEffectiveOpacity(a) <= 0.01" in host
assert "presentationLayer ?: v.layer" in host
assert "suspendDelaysMs[3] = {280, 450, 650}" in host

# 2. Mid-transition refreshes retain still-attached bindings instead of
#    detaching them; finish/end-presentation clear the guard.
assert "CACurrentMediaTime() < c27ShellTransitionUntil" in host
assert host.count("c27ShellTransitionUntil = CACurrentMediaTime() + 0.8") == 2
assert "c27ShellTransitionUntil = 0" in host
assert "c27ShellTransitionUntil=0" in host

# 3. hidden/alpha transients never toggle the backdrop; only the host's
#    explicit suspension does.
assert "_glassBackdropSuspended || self.hidden" not in view
assert view.count("BOOL effectiveSuspended = _glassBackdropSuspended;") == 2

# 4. Reparent grace: detach teardown is deferred and cancellable, and a
#    transient window loss does not revoke readiness in layout sync.
assert "_detachGeneration" in view
assert "strongSelf->_detachGeneration != generation" in view

# 5. A new surface becomes ready one turn after configuring its backdrop,
#    so the native material covers the first captured frame.
present = view.split("createSurfaceWithOnPresent:", 1)[1].split("if (_surface)", 1)[0]
assert "dispatch_async(dispatch_get_main_queue()" in present
assert present.index("dispatch_async") < present.index("_hasPresented = YES")

# 6. CABackdropLayer.enabled is written only on an actual change, and the
#    bridge only re-renders on a suspended -> active transition.
assert "var lastEnabled: Bool = true" in surface
assert "nativeUnits[i].lastEnabled != enabled" in surface
assert surface.count('setValue(NSNumber(value: enabled), forKey: "enabled")') == 1
assert "wasSuspended && !suspended" in bridge

print("GLASS_FLASH_GUARDS_OK (source inspection; not iOS visual proof)")
