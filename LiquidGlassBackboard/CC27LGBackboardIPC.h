#pragma once
#include <stdbool.h>
#include <stdint.h>

#define CC27LG_UI_FILTER_PREFIX      "com.ning.cc27lg."
#define CC27LG_UI_READY_STATE        "com.ning.cc27lg.backboard.ready"
#define CC27LG_UI_GROUP_NAMESPACE    @"com.ning.cc27lg.glass"
#define CC27LG_UI_RADIUS_COUNT       17U
#define CC27LG_UI_GLASS_PAD_PT       15.0f

#define CC27LG_GUARD_PATH            "/var/mobile/Library/Accessibility/cc27lg-backboard-guard.bin"
#define CC27LG_IDENTITY_PROBE_PATH   "/var/mobile/Library/Accessibility/cc27lg-identity-probe.bin"

#define CC27LG_READY_OFF             0ULL
#define CC27LG_READY_IDENTITY_HOOKED 1ULL
#define CC27LG_READY_PROBE_FALLBACK  3ULL

static inline float CC27LGRadiusForIndex(uint32_t idx) {
    static const float kRadii[CC27LG_UI_RADIUS_COUNT] = {
        -1.0f,  // 0: capsule (min(w, h) * 0.5)
        0.0f,   // 1
        6.0f,   // 2
        8.0f,   // 3
        10.0f,  // 4
        12.0f,  // 5
        14.0f,  // 6
        16.0f,  // 7
        18.0f,  // 8
        20.0f,  // 9
        22.0f,  // 10
        24.0f,  // 11
        26.0f,  // 12
        28.0f,  // 13
        30.0f,  // 14
        34.0f,  // 15
        40.0f   // 16
    };
    return idx < CC27LG_UI_RADIUS_COUNT ? kRadii[idx] : -1.0f;
}

static inline uint32_t CC27LGPackSlot(bool isRegular, bool is3x, uint32_t radiusIdx) {
    return (radiusIdx & 0x3FU) | (is3x ? 0x40U : 0U) | (isRegular ? 0x80U : 0U);
}

static inline bool CC27LGSlotIsRegular(uint32_t slot) {
    return (slot & 0x80U) != 0U;
}

static inline float CC27LGSlotScale(uint32_t slot) {
    return (slot & 0x40U) ? 3.0f : 2.0f;
}

static inline float CC27LGSlotRadius(uint32_t slot) {
    return CC27LGRadiusForIndex(slot & 0x3FU);
}
