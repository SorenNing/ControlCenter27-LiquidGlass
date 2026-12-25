import Foundation

/// Identifies a logical surface group so host apps or tweaks can override
/// material / appearance per surface group if desired.
public enum LGFeatureModule: String, CaseIterable {
    case surface
    case controls
    case tabBar
    case systemGlass
    case glass3D
    case popupGlass
    case editMenu
    case notification
    case desktop
}

/// Standalone runtime configuration for `liquid-glass-base`.
/// Zero external preferences / libSandy dependencies — hosts can bind this to
/// UserDefaults, CFPreferences, or in-memory state.
public final class LUI27Config {
    public static let shared = LUI27Config()

    /// Global material mode: `0` = Regular, `1` = Clear.
    public var defaultMaterialMode: Int = 1
    /// Global appearance mode: `0` = Auto, `1` = Light, `2` = Dark.
    public var defaultAppearanceMode: Int = 0
    /// Enable fingertip specular glow on interactive surfaces.
    public var fingerGlowEnabled: Bool = true

    /// Optional per-module overrides (keyed by `LGFeatureModule`).
    public var moduleMaterialModes: [LGFeatureModule: Int] = [:]
    public var moduleAppearanceModes: [LGFeatureModule: Int] = [:]

    private init() {}

    public func materialMode(for module: LGFeatureModule) -> Int {
        moduleMaterialModes[module] ?? defaultMaterialMode
    }

    public func appearanceMode(for module: LGFeatureModule) -> Int {
        moduleAppearanceModes[module] ?? defaultAppearanceMode
    }
}
