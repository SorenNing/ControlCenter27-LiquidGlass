import UIKit
import QuartzCore

@MainActor
@objc(C27LGSurfaceBridge)
final class C27LGSurfaceBridge: NSObject {
    @objc(configureClearDefault)
    static func configureClearDefault() {
        LUI27Config.shared.defaultMaterialMode = 1 // Clear
        LUI27Config.shared.defaultAppearanceMode = 0 // Auto
    }

    @objc(createSurfaceWithOnPresent:)
    static func createSurface(onPresent: @escaping () -> Void) -> UIView {
        configureClearDefault()
        let surface = LGGlassSurface(frame: .zero)
        surface.featureModule = .controls
        surface.autoLiveBackdrop = true
        surface.allowZeroAlphaPrewarm = true
        surface.paddingPt = 15.0
        surface.cornerRadiusValue = -1.0
        surface.onPresent = onPresent
        return surface
    }

    @objc(updateSurface:bounds:cornerRadius:suspended:forceRender:)
    static func updateSurface(_ view: UIView,
                              bounds: CGRect,
                              cornerRadius: CGFloat,
                              suspended: Bool,
                              forceRender: Bool) {
        guard let surface = view as? LGGlassSurface else { return }
        let halfShort = min(bounds.width, bounds.height) * 0.5
        let effectiveRadius: CGFloat
        if !cornerRadius.isFinite || cornerRadius >= CGFloat.greatestFiniteMagnitude * 0.5 ||
            (halfShort > 0 && cornerRadius >= halfShort - 0.5) {
            effectiveRadius = -1.0
        } else {
            effectiveRadius = max(0.0, cornerRadius)
        }
        surface.cornerRadiusValue = effectiveRadius
        surface.nativeBackdropSuspended = suspended
        if surface.frame != bounds {
            CATransaction.begin()
            CATransaction.setDisableActions(true)
            surface.frame = bounds
            CATransaction.commit()
        }
        if !suspended && surface.window != nil && bounds.width >= 2.0 && bounds.height >= 2.0 {
            surface.renderFrame(forceCapture: forceRender)
        }
    }

    @objc(setSuspended:forSurface:)
    static func setSuspended(_ suspended: Bool, forSurface view: UIView) {
        guard let surface = view as? LGGlassSurface else { return }
        // This is called from visibility sync on nearly every refresh.
        // Re-rendering (and re-touching the backdrop layer) when nothing
        // changed is exactly the churn that flashes during expand/collapse;
        // only a suspended -> active transition needs a fresh frame.
        let wasSuspended = surface.nativeBackdropSuspended
        surface.nativeBackdropSuspended = suspended
        if wasSuspended && !suspended && surface.window != nil && !surface.bounds.isEmpty {
            surface.renderFrame(forceCapture: false)
        }
    }

    @objc(backdropLayersForSurface:)
    static func backdropLayers(forSurface view: UIView) -> [CALayer] {
        guard let surface = view as? LGGlassSurface else { return [] }
        return surface.nativeBackdropLayers
    }

    @objc(backdropPadPtForSurface:)
    static func backdropPadPt(forSurface view: UIView) -> CGFloat {
        guard let surface = view as? LGGlassSurface else { return 15.0 }
        return surface.nativePadPt
    }

    @objc(pauseSurface:)
    static func pauseSurface(_ view: UIView) {
        guard let surface = view as? LGGlassSurface else { return }
        surface.pauseRendering()
    }

    @objc(trimMemoryCaches)
    static func trimMemoryCaches() {
        LGWindowBackdropPool.shared.clearAll()
    }
}
