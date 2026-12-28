#import <Foundation/Foundation.h>
#import <CoreFoundation/CoreFoundation.h>
#import <Metal/Metal.h>
#import <os/lock.h>
#import <dispatch/dispatch.h>

#include "CC27LGBackboardIPC.h"
#include "GFBackboardResolver.h"
#include "CC27LGBackboardRouteTable.h"
#include "LGBackboardClearRenderer.h"
#include "CC27EmbeddedMetallib.h"

#include <atomic>
#include <dlfcn.h>
#include <fcntl.h>
#include <notify.h>
#include <stdio.h>
#include <string.h>
#include <sys/sysctl.h>
#include <time.h>
#include <unistd.h>

namespace {

struct SurfaceRect {
    uint64_t x;
    uint64_t y;
    uint64_t width;
    uint64_t height;
};

struct Route {
    uint32_t slot;
    bool isDark;
};

struct RenderLayout {
    ptrdiff_t filterAtomOffset;
    ptrdiff_t sourceTextureOffset;
    ptrdiff_t destinationTextureOffset;
    ptrdiff_t contextDestinationOffset;
    ptrdiff_t commandBufferOffset;
};

using IdentityFn = uintptr_t (*)(void *, void *);
using HookFn = void (*)(void *, void *, void **);
using Render13Fn = void (*)(void *, void *, uintptr_t, void *, float, void *, float,
                            uintptr_t, uintptr_t, uintptr_t, uintptr_t);
using Render14Fn = void (*)(void *, void *, uintptr_t, void *, float, void *, float,
                            double, uintptr_t, uintptr_t, uintptr_t);

struct RenderCall {
    void *self;
    void *filter;
    uintptr_t opaque2;
    void *context;
    float opacity;
    void *surface;
    float scale;
    uintptr_t flags;
    uintptr_t tail0;
    uintptr_t tail1;
    uintptr_t tail2;
    bool legacy;
    double opaqueD2;
};

static GFBackboardResolvedSymbols gSymbols{};
static CC27LGBackboardRouteTable gRoutes;
static RenderLayout gLayout{-1, -1, -1, -1, -1};
static unsigned gOsMajor = 0;
static unsigned gAttempts = 0;
static std::atomic<IdentityFn> gOriginalIdentity{nullptr};
static std::atomic<Render13Fn> gOriginal13{nullptr};
static std::atomic<Render14Fn> gOriginal14{nullptr};
static std::atomic<bool> gActive{false};
static bool gIdentityHooked = false;
static int gReadyToken = -1;

static std::atomic<ptrdiff_t> gSurfaceBoundsOffset{-1};
static os_unfair_lock gBoundsProbeLock = OS_UNFAIR_LOCK_INIT;
static uint32_t gSurfaceCandidateMask = 0u;
static bool gSurfaceCandidatesInitialized = false;

template <typename T>
static T ReadField(const void *base, ptrdiff_t offset) {
    T value{};
    if (base && offset >= 0) memcpy(&value, (const char *)base + offset, sizeof(T));
    return value;
}

static id ReadObjCField(const void *base, ptrdiff_t offset) {
    if (!base || offset < 0) return nil;
    uintptr_t raw = ReadField<uintptr_t>(base, offset);
    if (raw < 0x10000u) return nil;
    return (__bridge id)(void *)raw;
}

static bool MatchesSurfaceBoundsAt(const void *surface, ptrdiff_t offset,
                                   NSUInteger texW, NSUInteger texH,
                                   SurfaceRect *outRect,
                                   int32_t *outWorldX = nullptr,
                                   int32_t *outWorldY = nullptr) {
    if (!surface || offset < 0x08 || texW == 0 || texH == 0 ||
        texW > 8192u || texH > 8192u) return false;
    int32_t f[6] = {};
    memcpy(f, (const char *)surface + offset, sizeof(f));
    if (f[0] != (int32_t)texW || f[1] != (int32_t)texH) return false;
    if (f[2] < -32768 || f[2] > 32768 || f[3] < -32768 || f[3] > 32768) return false;
    if (f[4] <= 0 || f[5] <= 0) return false;
    if (f[4] > (int32_t)texW || f[5] > (int32_t)texH) return false;
    // f[2]/f[3] are the rect's WORLD/screen position (hence outWorldX/Y
    // and the src-vs-dst pair check allowing a <=512px difference), NOT
    // an in-texture slice origin. 2.1.8 reinterpreted them as a clip
    // offset behind a plausibility gate (f[2] > 0 && f[2] + f[4] <= texW):
    // at rest the world position usually failed the gate, so the origin
    // fell back to 0 and the page looked aligned, but while scrolling or
    // expanding the world position crossed the gate boundary frame by
    // frame, toggling clipOffset AND the Metal viewport origin between 0
    // and the world coordinate. Every plate whose position entered the
    // gate range jumped, i.e. the whole page flickered. The rect origin
    // in texture space is always zero; never derive geometry from
    // f[2]/f[3].
    if (outRect) *outRect = {0ULL, 0ULL, (uint64_t)f[4], (uint64_t)f[5]};
    if (outWorldX) *outWorldX = f[2];
    if (outWorldY) *outWorldY = f[3];
    return true;
}

static bool MatchesSurfaceBoundsPairAt(const void *srcSurface, NSUInteger srcTexW, NSUInteger srcTexH,
                                       const void *dstSurface, NSUInteger dstTexW, NSUInteger dstTexH,
                                       ptrdiff_t offset,
                                       SurfaceRect *outSrc, SurfaceRect *outDst,
                                       int32_t *outWorldX = nullptr,
                                       int32_t *outWorldY = nullptr) {
    SurfaceRect s{}, d{};
    int32_t sx = 0, sy = 0, dx = 0, dy = 0;
    if (!MatchesSurfaceBoundsAt(srcSurface, offset, srcTexW, srcTexH, &s, &sx, &sy) ||
        !MatchesSurfaceBoundsAt(dstSurface, offset, dstTexW, dstTexH, &d, &dx, &dy)) {
        return false;
    }
    int64_t diffX = (int64_t)sx - (int64_t)dx;
    int64_t diffY = (int64_t)sy - (int64_t)dy;
    if (diffX < -512 || diffX > 512 || diffY < -512 || diffY > 512) return false;
    if (outSrc) *outSrc = s;
    if (outDst) *outDst = d;
    if (outWorldX) *outWorldX = dx;
    if (outWorldY) *outWorldY = dy;
    return true;
}

static ptrdiff_t ResolveSurfaceBoundsPair(const void *srcSurface, NSUInteger srcTexW, NSUInteger srcTexH,
                                          const void *dstSurface, NSUInteger dstTexW, NSUInteger dstTexH,
                                          ptrdiff_t maxTextureOffset,
                                          SurfaceRect *outSrc, SurfaceRect *outDst,
                                          int32_t *outWorldX = nullptr,
                                          int32_t *outWorldY = nullptr) {
    *outSrc = {0, 0, (uint64_t)srcTexW, (uint64_t)srcTexH};
    *outDst = {0, 0, (uint64_t)dstTexW, (uint64_t)dstTexH};
    const ptrdiff_t maxOffset = maxTextureOffset - 24;
    if (!srcSurface || !dstSurface || maxOffset < 0x08) return -1;

    ptrdiff_t locked = gSurfaceBoundsOffset.load(std::memory_order_acquire);
    if (locked >= 0) {
        SurfaceRect s{}, d{};
        if (locked <= maxOffset &&
            MatchesSurfaceBoundsPairAt(srcSurface, srcTexW, srcTexH,
                                       dstSurface, dstTexW, dstTexH,
                                       locked, &s, &d, outWorldX, outWorldY)) {
            *outSrc = s;
            *outDst = d;
            return locked;
        }
        return -1;
    }

    uint32_t frameMask = 0u;
    uint32_t validSlots = 0u;
    for (ptrdiff_t off = 0x08; off <= maxOffset && validSlots < 31u; off += 4, ++validSlots) {
        if (MatchesSurfaceBoundsPairAt(srcSurface, srcTexW, srcTexH,
                                       dstSurface, dstTexW, dstTexH,
                                       off, nullptr, nullptr)) {
            frameMask |= (1u << validSlots);
        }
    }
    if (!frameMask) return -1;

    ptrdiff_t chosen = -1;
    os_unfair_lock_lock(&gBoundsProbeLock);
    ptrdiff_t again = gSurfaceBoundsOffset.load(std::memory_order_relaxed);
    if (again >= 0) {
        chosen = again;
    } else {
        if (!gSurfaceCandidatesInitialized) {
            gSurfaceCandidateMask = frameMask;
            gSurfaceCandidatesInitialized = true;
        } else {
            uint32_t narrowed = gSurfaceCandidateMask & frameMask;
            if (narrowed) gSurfaceCandidateMask = narrowed;
        }
        uint32_t mask = gSurfaceCandidateMask;
        if (mask && (mask & (mask - 1u)) == 0u) {
            unsigned bit = (unsigned)__builtin_ctz(mask);
            chosen = 0x08 + (ptrdiff_t)bit * 4;
            gSurfaceBoundsOffset.store(chosen, std::memory_order_release);
        } else if (mask & (1u << ((0x30 - 0x08) / 4))) {
            chosen = 0x30;
        }
    }
    os_unfair_lock_unlock(&gBoundsProbeLock);

    if (chosen >= 0 && chosen <= maxOffset) {
        SurfaceRect s{}, d{};
        if (MatchesSurfaceBoundsPairAt(srcSurface, srcTexW, srcTexH,
                                       dstSurface, dstTexW, dstTexH,
                                       chosen, &s, &d, outWorldX, outWorldY)) {
            *outSrc = s;
            *outDst = d;
            return chosen;
        }
    }
    return -1;
}

static void RunStockPass(const RenderCall &a) {
    if (a.legacy) {
        if (auto next = gOriginal14.load(std::memory_order_acquire)) {
            next(a.self, a.filter, a.opaque2, a.context, a.opacity,
                 a.surface, 0.0f, a.opaqueD2, a.tail0, a.tail1, a.tail2);
        }
    } else {
        if (auto next = gOriginal13.load(std::memory_order_acquire)) {
            next(a.self, a.filter, a.opaque2, a.context, a.opacity,
                 a.surface, 0.0f, a.flags, a.tail0, a.tail1, a.tail2);
        }
    }
}


// DIAGNOSTIC (2.1.11): throttled render-geometry log. Records when the
// resolved rect/texture geometry tuple changes, at most ~20 lines/sec,
// capped file. Remove once the flicker/separation evidence is in.
// 2.1.11: /var/mobile/Documents is NOT writable from backboardd (2.1.10
// produced zero BB lines while SB lines landed). The guard/probe files
// prove /var/mobile/Library/Accessibility is writable from this process.
static void C27LGDiagLogLine(const char *line) {
    FILE *fp = fopen("/var/mobile/Library/Accessibility/c27lg-diag-bb.log", "a");
    if (!fp) return;
    fputs(line, fp);
    fclose(fp);
}
static void C27LGDiagLogRender(ptrdiff_t boundsOff, const SurfaceRect &dstRect,
                               const SurfaceRect &srcRect, int32_t worldX, int32_t worldY,
                               NSUInteger dstW, NSUInteger dstH,
                               NSUInteger srcW, NSUInteger srcH, bool coversFull) {
    static uint64_t lastKey = 0; static double lastWrite = 0; static long lines = 0;
    uint64_t rectW = dstRect.width, rectH = dstRect.height;
    uint64_t key = rectW*1000003ULL ^ rectH*1000033ULL ^ (uint64_t)dstW*1000037ULL ^
                   (uint64_t)dstH*1000039ULL ^ (uint64_t)(boundsOff+2)*1000081ULL ^ (coversFull?7ULL:0ULL) ^
                   (uint64_t)(uint32_t)worldX*1000093ULL ^ (uint64_t)(uint32_t)worldY*1000099ULL;
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    double now = ts.tv_sec + ts.tv_nsec/1e9;
    if (key == lastKey && now - lastWrite < 1.0) return;
    if (now - lastWrite < 0.05) return;
    lastKey = key; lastWrite = now;
    if (++lines > 20000) return;
    char buf[256];
    snprintf(buf, sizeof(buf),
             "BB t=%.3f off=%ld rect=%llux%llu srcRect=%llux%llu world=%d,%d "
             "dstTex=%lux%lu srcTex=%lux%lu coversFull=%d\n",
            now, (long)boundsOff, (unsigned long long)rectW, (unsigned long long)rectH,
            (unsigned long long)srcRect.width, (unsigned long long)srcRect.height,
            worldX, worldY,
            (unsigned long)dstW, (unsigned long)dstH,
            (unsigned long)srcW, (unsigned long)srcH, coversFull?1:0);
    C27LGDiagLogLine(buf);
}

static void ExecuteRender(const RenderCall &a, Route route) {
    if (gLayout.commandBufferOffset < 0 || gLayout.sourceTextureOffset < 0 ||
        gLayout.destinationTextureOffset < 0 || gLayout.contextDestinationOffset < 0) {
        RunStockPass(a);
        return;
    }

    RunStockPass(a);

    id<MTLTexture> source = ReadObjCField(a.surface, gLayout.sourceTextureOffset);
    void *destSurface = ReadField<void *>(a.context, gLayout.contextDestinationOffset);
    id<MTLTexture> destination = (uintptr_t)destSurface >= 0x10000u
        ? ReadObjCField(destSurface, gLayout.destinationTextureOffset) : nil;
    id<MTLCommandBuffer> command = ReadObjCField(a.context, gLayout.commandBufferOffset);

    if ((uintptr_t)destSurface < 0x10000u || !destination || !command || !source) return;
    id<MTLDevice> device = source.device;
    if (!device || destination.device != device || command.device != device) return;

    const NSUInteger srcW = source.width, srcH = source.height;
    const NSUInteger dstW = destination.width, dstH = destination.height;
    const ptrdiff_t minTexOff = gLayout.sourceTextureOffset < gLayout.destinationTextureOffset
        ? gLayout.sourceTextureOffset : gLayout.destinationTextureOffset;
    SurfaceRect srcRect{}, dstRect{};
    int32_t diagWorldX = 0, diagWorldY = 0;
    ptrdiff_t diagBoundsOff = ResolveSurfaceBoundsPair(a.surface, srcW, srcH,
                                   destSurface, dstW, dstH,
                                   minTexOff, &srcRect, &dstRect,
                                   &diagWorldX, &diagWorldY);

    C27LGDiagLogRender(diagBoundsOff, dstRect, srcRect, diagWorldX, diagWorldY,
                       dstW, dstH, srcW, srcH,
                       dstRect.x == 0 && dstRect.y == 0 &&
                       dstRect.width == dstW && dstRect.height == dstH);
    const MTLTextureUsage srcUsage = source.usage;
    if (srcUsage != MTLTextureUsageUnknown && !(srcUsage & MTLTextureUsageShaderRead)) return;
    const MTLTextureUsage dstUsage = destination.usage;
    if (dstUsage != MTLTextureUsageUnknown && !(dstUsage & MTLTextureUsageRenderTarget)) return;
    if (!gSymbols.stopEncoders) return;

    gSymbols.stopEncoders(a.context);
    command = ReadObjCField(a.context, gLayout.commandBufferOffset);
    if (!command || command.device != device) return;
    const MTLCommandBufferStatus cmdStatus = command.status;
    if (cmdStatus != MTLCommandBufferStatusNotEnqueued &&
        cmdStatus != MTLCommandBufferStatusEnqueued) return;

    LGBackboardRenderRequest req{};
    req.widthPx = (float)dstRect.width;
    req.heightPx = (float)dstRect.height;
    // Glass geometry derives ONLY from the surface rect (f[4]/f[5]), the
    // one size QuartzCore reports consistently for this plate. Using the
    // destination TEXTURE size as the full plate geometry was tried in
    // 2.1.6 and reverted in 2.1.7, and again in 2.1.8 (with a clip offset
    // taken from the world position, see MatchesSurfaceBoundsAt): both
    // made the device behaviour worse, 2.1.8 with whole-page flicker,
    // because texture allocation size is not a stable stand-in for plate
    // size across frames. Rect-only geometry is frame-stable: the same
    // plate yields the same SDF every frame, so nothing toggles between
    // two geometries while scrolling or expanding.
    req.fullWidthPx = req.widthPx;
    req.fullHeightPx = req.heightPx;
    req.clipOffsetX = 0.0f;
    req.clipOffsetY = 0.0f;
    req.cornerRadiusPt = CC27LGSlotRadius(route.slot);
    req.insetPt = CC27LG_UI_GLASS_PAD_PT;
    req.pixelsPerPoint = CC27LGSlotScale(route.slot);
    req.srcCropX = srcRect.x;
    req.srcCropY = srcRect.y;
    req.srcCropW = srcRect.width;
    req.srcCropH = srcRect.height;
    req.dstX = dstRect.x;
    req.dstY = dstRect.y;
    req.coversFullDestination = (dstRect.x == 0 && dstRect.y == 0 &&
                                 dstRect.width == dstW && dstRect.height == dstH);
    req.isDark = route.isDark;
    req.isRegular = CC27LGSlotIsRegular(route.slot);

    (void)LGBackboardRenderGlass(device, nil,
                                 kCC27EmbeddedMetallib, kCC27EmbeddedMetallibSize,
                                 command, source, destination, &req);
}

static void publishReady(uint64_t state) {
    if (gReadyToken < 0) {
        int token = -1;
        if (notify_register_check(CC27LG_UI_READY_STATE, &token) == NOTIFY_STATUS_OK) gReadyToken = token;
    }
    if (gReadyToken >= 0) {
        notify_set_state(gReadyToken, state);
        notify_post(CC27LG_UI_READY_STATE);
    }
}

struct Guard {
    uint32_t magic, version;
    int64_t boot;
    uint64_t last;
    uint32_t starts, disabled;
};
static_assert(sizeof(Guard) == 32);
constexpr uint32_t kGuardMagic = 0x43323747u;

static bool readGuard(Guard &guard) {
    int fd = open(CC27LG_GUARD_PATH, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    auto count = read(fd, &guard, sizeof(guard));
    close(fd);
    return count == sizeof(guard) && guard.magic == kGuardMagic && guard.version == 1;
}

static bool writeGuard(const Guard &guard) {
    char path[sizeof(CC27LG_GUARD_PATH) + 32];
    snprintf(path, sizeof(path), "%s.%d.tmp", CC27LG_GUARD_PATH, getpid());
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return false;
    bool ok = write(fd, &guard, sizeof(guard)) == sizeof(guard) && fsync(fd) == 0;
    close(fd);
    if (ok && rename(path, CC27LG_GUARD_PATH) == 0) return true;
    unlink(path);
    return false;
}

static bool allowStartup() {
    timeval boot{};
    size_t size = sizeof(boot);
    int mib[] = {CTL_KERN, KERN_BOOTTIME};
    timespec now{};
    if (sysctl(mib, 2, &boot, &size, nullptr, 0) != 0 || !boot.tv_sec ||
        clock_gettime(CLOCK_MONOTONIC, &now) != 0) return false;
    auto millis = uint64_t(now.tv_sec) * 1000 + uint64_t(now.tv_nsec) / 1000000;
    Guard guard{};
    if (!readGuard(guard) || guard.boot != boot.tv_sec) guard = {kGuardMagic, 1, boot.tv_sec, 0, 0, 0};
    if (guard.disabled) return false;
    guard.starts = !guard.last || millis < guard.last || millis - guard.last > 60000 ? 1 : guard.starts + 1;
    guard.last = millis;
    guard.disabled = guard.starts > 2;
    if (!writeGuard(guard) || guard.disabled) return false;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 45 * NSEC_PER_SEC),
                   dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        Guard latest{};
        if (readGuard(latest) && latest.boot == boot.tv_sec && !latest.disabled) {
            latest.starts = 0;
            latest.last = 0;
            writeGuard(latest);
        }
    });
    return true;
}

static HookFn findHook() {
    if (auto hook = reinterpret_cast<HookFn>(dlsym(RTLD_DEFAULT, "MSHookFunction"))) return hook;
    const char *paths[] = {"/usr/lib/libellekit.dylib", "/usr/lib/libsubstrate.dylib",
        "/Library/Frameworks/CydiaSubstrate.framework/CydiaSubstrate", "/var/jb/usr/lib/libellekit.dylib",
        "/var/jb/usr/lib/libsubstrate.dylib", "libellekit.dylib", "libsubstrate.dylib"};
    auto root = reinterpret_cast<const char *(*)(const char *)>(dlsym(RTLD_DEFAULT, "jbroot"));
    for (auto path : paths) {
        if (root && path[0] == '/') path = root(path);
        if (!path) continue;
        if (auto lib = dlopen(path, RTLD_NOW | RTLD_GLOBAL)) {
            if (auto hook = reinterpret_cast<HookFn>(dlsym(lib, "MSHookFunction"))) return hook;
        }
    }
    return nullptr;
}

static bool isGlassFilter(void *filter, Route *route = nullptr) {
    if (!filter || !gActive.load(std::memory_order_acquire)) return false;
    uint32_t atom = 0;
    memcpy(&atom, static_cast<const char *>(filter) + (gOsMajor < 15 ? 0x14 : 0x18), sizeof(atom));
    return gRoutes.lookup(atom, route ? &route->slot : nullptr, route ? &route->isDark : nullptr);
}

static uintptr_t identityHook(void *self, void *filter) {
    if (isGlassFilter(filter)) return 0;
    auto next = gOriginalIdentity.load(std::memory_order_acquire);
    return next ? next(self, filter) : 0;
}

static void render13Hook(void *s, void *f, uintptr_t o, void *c, float a, void *surf,
                         float scale, uintptr_t flags, uintptr_t x, uintptr_t y, uintptr_t z) {
    Route route{};
    if (isGlassFilter(f, &route)) {
        @autoreleasepool {
            ExecuteRender({s, f, o, c, a, surf, scale, flags, x, y, z, false, 0.0}, route);
        }
        return;
    }
    if (auto next = gOriginal13.load(std::memory_order_acquire)) next(s, f, o, c, a, surf, scale, flags, x, y, z);
}

static void render14Hook(void *s, void *f, uintptr_t o, void *c, float a, void *surf,
                         float scale, double d, uintptr_t x, uintptr_t y, uintptr_t z) {
    Route route{};
    if (isGlassFilter(f, &route)) {
        @autoreleasepool {
            ExecuteRender({s, f, o, c, a, surf, scale, 0, x, y, z, true, d}, route);
        }
        return;
    }
    if (auto next = gOriginal14.load(std::memory_order_acquire)) next(s, f, o, c, a, surf, scale, d, x, y, z);
}

static void *attachHook(HookFn hook, uintptr_t address, uintptr_t replacement) {
    auto target = GFBackboardStripCode(address);
    auto replacementPC = GFBackboardStripCode(replacement);
    if (!target || !replacementPC || target == replacementPC) return nullptr;
    void *previous = nullptr;
    hook(reinterpret_cast<void *>(target), reinterpret_cast<void *>(replacementPC), &previous);
    auto predecessor = GFBackboardStripCode(reinterpret_cast<uintptr_t>(previous));
    if (!predecessor || predecessor == replacementPC || predecessor == target) return nullptr;
    return GFBackboardMakeCallable(reinterpret_cast<uintptr_t>(previous));
}

static bool installHooks() {
    static bool attempted = false;
    if (attempted) return false;
    attempted = true;
    auto hook = findHook();
    if (!hook) return false;
    auto render = gSymbols.gaussianVtable[gSymbols.renderSlot];
    if (gOsMajor < 15) {
        gOriginal14.store(reinterpret_cast<Render14Fn>(attachHook(hook, render, uintptr_t(&render14Hook))),
                          std::memory_order_release);
        if (!gOriginal14.load()) return false;
    } else {
        gOriginal13.store(reinterpret_cast<Render13Fn>(attachHook(hook, render, uintptr_t(&render13Hook))),
                          std::memory_order_release);
        if (!gOriginal13.load()) return false;
    }
    if (access(CC27LG_IDENTITY_PROBE_PATH, F_OK) == 0) return true;
    int fd = open(CC27LG_IDENTITY_PROBE_PATH, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if (fd < 0) return true;
    bool recorded = fsync(fd) == 0;
    close(fd);
    if (!recorded) return true;
    auto next = reinterpret_cast<IdentityFn>(attachHook(hook, gSymbols.gaussianVtable[0], uintptr_t(&identityHook)));
    gOriginalIdentity.store(next, std::memory_order_release);
    gIdentityHooked = next != nullptr;
    if (gIdentityHooked) unlink(CC27LG_IDENTITY_PROBE_PATH);
    return true;
}

static bool registerFilters() {
    gLayout.filterAtomOffset = gOsMajor < 15 ? 0x14 : 0x18;
    gLayout.sourceTextureOffset = gOsMajor < 17 ? 0x58 : 0x60;
    gLayout.destinationTextureOffset = gLayout.sourceTextureOffset;
    gLayout.contextDestinationOffset = gOsMajor == 16 ? 0x110 : ((gOsMajor >= 18 || gOsMajor == 15) ? 0x108 : 0xf8);
    gLayout.commandBufferOffset = gSymbols.commandBufferOffset;

    constexpr unsigned kMaxAtoms = 2 * 2 * 2 * CC27LG_UI_RADIUS_COUNT;
    uint32_t atoms[kMaxAtoms];
    unsigned index = 0;

    for (unsigned reg = 0; reg < 2; ++reg) {
        for (unsigned dark = 0; dark < 2; ++dark) {
            for (unsigned sc = 0; sc < 2; ++sc) {
                const bool is3x = (sc == 1);
                for (uint32_t rIdx = 0; rIdx < CC27LG_UI_RADIUS_COUNT; ++rIdx) {
                    char name[128];
                    snprintf(name, sizeof(name), CC27LG_UI_FILTER_PREFIX "%c.%c.%u.%u",
                             reg ? 'r' : 'c',
                             dark ? 'd' : 'l',
                             is3x ? 3u : 2u,
                             rIdx);
                    auto atom = gSymbols.internAtom(name);
                    bool fresh = false;
                    const uint32_t packed = CC27LGPackSlot(reg != 0, is3x, rIdx);
                    if (!gRoutes.insert(atom, packed, dark != 0, &fresh) || !fresh) return false;
                    atoms[index++] = atom;
                }
            }
        }
    }

    for (unsigned i = 0; i < index; ++i) gSymbols.addFilter(atoms[i], gSymbols.gaussianDescriptor);
    gActive.store(true, std::memory_order_release);
    return true;
}

static void registerWhenReady() {
    if (!*gSymbols.filterTableSlot) {
        if (++gAttempts >= 40) { publishReady(CC27LG_READY_OFF); return; }
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 250 * NSEC_PER_MSEC),
                       dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{ registerWhenReady(); });
        return;
    }
    static std::atomic<bool> started{false};
    if (started.exchange(true, std::memory_order_acq_rel)) return;
    if (gSymbols.renderSlot <= 0 || gSymbols.renderSlot >= 22 ||
        !gSymbols.gaussianVtable[0] || !gSymbols.gaussianVtable[gSymbols.renderSlot] ||
        !installHooks()) {
        publishReady(CC27LG_READY_OFF);
        return;
    }
    const uint64_t readyMode = gIdentityHooked ? CC27LG_READY_IDENTITY_HOOKED : CC27LG_READY_PROBE_FALLBACK;
    const bool ok = registerFilters();
    publishReady(ok ? readyMode : CC27LG_READY_OFF);
}

} // namespace

__attribute__((constructor)) static void C27LiquidBackboardInit() {
    @autoreleasepool {
        if (![NSProcessInfo.processInfo.processName isEqualToString:@"backboardd"] &&
            ![NSBundle.mainBundle.bundleIdentifier isEqualToString:@"com.apple.backboardd"]) return;
        gOsMajor = static_cast<unsigned>(NSProcessInfo.processInfo.operatingSystemVersion.majorVersion);
        { char buf[128]; snprintf(buf, sizeof(buf), "BB start pid=%d os=%u\n", getpid(), gOsMajor);
          C27LGDiagLogLine(buf); }
        if (gOsMajor < 15) return;
        if (!allowStartup()) { publishReady(CC27LG_READY_OFF); return; }
        if (!GFBackboardResolveSymbols(&gSymbols, gOsMajor) || !gSymbols.filterTableSlot ||
            !gSymbols.gaussianVtable || !gSymbols.gaussianDescriptor ||
            !gSymbols.internAtom || !gSymbols.addFilter) {
            publishReady(CC27LG_READY_OFF);
            return;
        }
        registerWhenReady();
    }
}
