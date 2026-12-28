#import "C27GlassView.h"
#import "C27SliderAnimation.h"
#import <QuartzCore/QuartzCore.h>
#import <math.h>

@interface C27LGSurfaceBridge : NSObject
+ (void)configureClearDefault;
+ (UIView *)createSurfaceWithOnPresent:(void (^)(void))onPresent;
+ (void)updateSurface:(UIView *)view
               bounds:(CGRect)bounds
         cornerRadius:(CGFloat)cornerRadius
            suspended:(BOOL)suspended
          forceRender:(BOOL)forceRender;
+ (void)setSuspended:(BOOL)suspended forSurface:(UIView *)view;
+ (NSArray<CALayer *> *)backdropLayersForSurface:(UIView *)view;
+ (CGFloat)backdropPadPtForSurface:(UIView *)view;
+ (void)pauseSurface:(UIView *)view;
+ (void)trimMemoryCaches;
@end

static NSString *C27NativeClockKey(NSString *key, NSString *part) {
    return [@"c27.slider.clock." stringByAppendingString:
        [NSString stringWithFormat:@"%@.%@", part, key]];
}

@interface C27GlassView () {
    UIView *_surface;
    CGFloat _glassCornerRadius;
    BOOL _glassContinuousCorners;
    NSString *_glassBackdropGroupName;
    BOOL _glassBackdropSuspended;
    BOOL _ready;
    BOOL _hasPresented;
    BOOL _inTransition;
    CGFloat _transitionRadius;
    NSUInteger _detachGeneration;
}
@end

@implementation C27GlassView

@synthesize glassCornerRadius = _glassCornerRadius;
@synthesize glassContinuousCorners = _glassContinuousCorners;
@synthesize glassBackdropGroupName = _glassBackdropGroupName;
@synthesize glassBackdropSuspended = _glassBackdropSuspended;
@synthesize ready = _ready;
@synthesize readinessChanged = _readinessChanged;

- (instancetype)initWithFrame:(CGRect)frame {
    self = [super initWithFrame:frame];
    if (!self) return nil;
    _glassCornerRadius = CGFLOAT_MAX;
    _glassContinuousCorners = YES;
    _ready = NO;
    _hasPresented = NO;
    _inTransition = NO;
    _transitionRadius = CGFLOAT_MAX;
    self.userInteractionEnabled = NO;
    self.opaque = NO;
    self.clipsToBounds = NO;
    self.backgroundColor = UIColor.clearColor;
    self.layer.allowsGroupOpacity = NO;

    __weak C27GlassView *weakSelf = self;
    _surface = [C27LGSurfaceBridge createSurfaceWithOnPresent:^{
        // The surface reports "presented" synchronously after configuring
        // its CABackdropLayer, but backboard capture of that first frame is
        // asynchronous. Becoming ready in the same turn makes the host mask
        // the native material and unhide glass whose backdrop has not been
        // captured yet: one transparent/bright frame, i.e. the expand/
        // collapse flash. Defer readiness one main-queue turn so the
        // backdrop captures while the native material is still showing,
        // then hand off. _hasPresented is set even if momentarily detached
        // (reparent); ready itself still requires a window, and a real
        // detach queued after this block clears it again.
        dispatch_async(dispatch_get_main_queue(), ^{
            C27GlassView *strongSelf = weakSelf;
            if (!strongSelf) return;
            strongSelf->_hasPresented = YES;
            [strongSelf c27UpdateReadyState];
        });
    }];
    if (_surface) {
        _surface.userInteractionEnabled = NO;
        [self addSubview:_surface];
    }
    return self;
}

- (void)c27SetReady:(BOOL)ready {
    if (_ready == ready) return;
    [self willChangeValueForKey:@"ready"];
    _ready = ready;
    [self didChangeValueForKey:@"ready"];
    if (_readinessChanged) {
        _readinessChanged(self);
    }
}

- (void)c27UpdateReadyState {
    CGRect b = self.bounds;
    BOOL valid = (self.window != nil) &&
                 isfinite(b.size.width) && isfinite(b.size.height) &&
                 b.size.width >= 2.0 && b.size.height >= 2.0;
    [self c27SetReady:(valid && _hasPresented)];
}

- (CGFloat)c27EffectiveCornerRadius {
    CGFloat r = _inTransition ? _transitionRadius : _glassCornerRadius;
    if (!isfinite(r)) return CGFLOAT_MAX;
    if (r < 0.0) return 0.0;
    return r;
}

- (void)c27SyncSurfaceForce:(BOOL)forceRender {
    if (!_surface) return;
    CGRect b = self.bounds;
    BOOL valid = isfinite(b.size.width) && isfinite(b.size.height) &&
                 b.size.width >= 2.0 && b.size.height >= 2.0;
    if (!self.window) {
        // Transient detach (reparent during expand/collapse): didMoveToWindow
        // defers the ready reset one turn; do not revoke readiness here or
        // the host unmasks the native material for a frame.
        return;
    }
    if (!valid) {
        [self c27SetReady:NO];
        return;
    }
    // Only the host's explicit off-screen/occluded suspension may disable
    // the backdrop. hidden/alpha transients during expand/collapse must
    // not toggle CABackdropLayer.enabled: re-enabling it cold-starts
    // capture and flashes. A hidden layer is skipped by the compositor
    // anyway, so keeping it enabled costs no visible frame.
    BOOL effectiveSuspended = _glassBackdropSuspended;
    // During initial prewarm, C27GlassHost keeps b.glass.hidden = YES until ready == YES.
    // Never suspend before first presentation so the surface can present and fire readinessChanged.
    if (!_hasPresented) {
        effectiveSuspended = NO;
    }
    [C27LGSurfaceBridge updateSurface:_surface
                               bounds:b
                         cornerRadius:[self c27EffectiveCornerRadius]
                            suspended:effectiveSuspended
                          forceRender:forceRender];
    [self c27UpdateReadyState];
}

- (void)setGlassCornerRadius:(CGFloat)glassCornerRadius {
    CGFloat normalized = isfinite(glassCornerRadius) ? fmax(0.0, glassCornerRadius) : CGFLOAT_MAX;
    if (normalized == _glassCornerRadius) return;
    _glassCornerRadius = normalized;
    if (!_inTransition) {
        [self c27SyncSurfaceForce:NO];
    }
}

- (void)setGlassContinuousCorners:(BOOL)glassContinuousCorners {
    _glassContinuousCorners = glassContinuousCorners;
}

- (void)setGlassBackdropGroupName:(NSString *)glassBackdropGroupName {
    _glassBackdropGroupName = [glassBackdropGroupName copy];
}

- (void)setGlassBackdropSuspended:(BOOL)glassBackdropSuspended {
    if (_glassBackdropSuspended == glassBackdropSuspended) return;
    _glassBackdropSuspended = glassBackdropSuspended;
    [self c27SyncBackdropActive];
}

- (void)setHidden:(BOOL)hidden {
    BOOL changed = (self.hidden != hidden);
    [super setHidden:hidden];
    if (changed) {
        [self c27SyncBackdropActive];
    }
}

- (void)setAlpha:(CGFloat)alpha {
    CGFloat prev = self.alpha;
    [super setAlpha:alpha];
    if ((prev <= 0.005) != (alpha <= 0.005)) {
        [self c27SyncBackdropActive];
    }
}

- (void)c27SyncBackdropActive {
    if (!_surface) return;
    // See c27SyncSurfaceForce: hidden/alpha must not toggle the backdrop.
    BOOL effectiveSuspended = _glassBackdropSuspended;
    if (!_hasPresented && self.window && self.bounds.size.width >= 2.0 && self.bounds.size.height >= 2.0) {
        effectiveSuspended = NO;
    }
    [C27LGSurfaceBridge setSuspended:effectiveSuspended forSurface:_surface];
}

- (void)didMoveToWindow {
    [super didMoveToWindow];
    if (self.window) {
        _detachGeneration++;
        [self c27SyncSurfaceForce:YES];
    } else {
        // Expand/collapse reparents the glass synchronously (remove +
        // insert in the same turn). Pausing and revoking readiness on the
        // nil half of that move makes the host restore the native material
        // and hide the glass, then swap back on insert: a one-frame flash.
        // Defer the teardown one turn and cancel it if we are back in a
        // window by then; a real detach is invisible in the meantime.
        NSUInteger generation = ++_detachGeneration;
        __weak C27GlassView *weakSelf = self;
        dispatch_async(dispatch_get_main_queue(), ^{
            C27GlassView *strongSelf = weakSelf;
            if (!strongSelf || strongSelf->_detachGeneration != generation ||
                strongSelf.window) return;
            if (strongSelf->_surface)
                [C27LGSurfaceBridge pauseSurface:strongSelf->_surface];
            strongSelf->_hasPresented = NO;
            [strongSelf c27SetReady:NO];
        });
    }
}

- (void)layoutSubviews {
    [super layoutSubviews];
    [self c27SyncSurfaceForce:NO];
}

- (void)followTransitionBounds:(CGRect)bounds radius:(CGFloat)radius {
    if (!isfinite(bounds.size.width) || !isfinite(bounds.size.height) ||
        bounds.size.width < 2.0 || bounds.size.height < 2.0) {
        return;
    }
    _inTransition = YES;
    _transitionRadius = isfinite(radius) ? fmax(0.0, radius) : CGFLOAT_MAX;
    if (!CGRectEqualToRect(self.bounds, bounds)) {
        self.bounds = bounds;
    }
    [self c27SyncSurfaceForce:NO];
}

- (void)endTransitionGeometry {
    _inTransition = NO;
    _transitionRadius = CGFLOAT_MAX;
    [self c27SyncSurfaceForce:NO];
}

- (BOOL)prepareNativeClockBounds:(CGRect)bounds radius:(CGFloat)radius {
    if (!self.window || !isfinite(radius) || radius < 0.0) return NO;
    __block BOOL ok = NO;
    [UIView performWithoutAnimation:^{
        [self followTransitionBounds:bounds radius:radius];
        if (self.ready && CGRectEqualToRect(self.bounds, bounds)) {
            ok = YES;
        }
    }];
    return ok;
}

- (BOOL)copyNativeClockAnimation:(CAAnimation *)animation forKey:(NSString *)key
                       fromLayer:(CALayer *)source inside:(BOOL)inside {
    return [self copyNativeClockAnimation:animation forKey:key fromLayer:source inside:inside capsuleRadius:NO];
}

- (BOOL)copyNativeClockAnimation:(CAAnimation *)animation forKey:(NSString *)key
                       fromLayer:(CALayer *)source inside:(BOOL)inside
                   capsuleRadius:(BOOL)capsuleRadius {
    if (!key.length || !source || !self.ready || !_surface) return NO;
    if (capsuleRadius && [animation isKindOfClass:CAPropertyAnimation.class] &&
        [((CAPropertyAnimation *)animation).keyPath isEqual:@"cornerRadius"]) {
        return YES;
    }
    NSMutableArray<CALayer *> *layers = [NSMutableArray array];
    NSMutableArray<CAAnimation *> *animations = [NSMutableArray array];
    NSMutableArray<NSString *> *keys = [NSMutableArray array];
    BOOL supported = YES;

    CAAnimation *root = C27SliderMapAnimation(animation,
        inside ? C27SliderAnimationBounds : C27SliderAnimationRoot, 0, 0, source, &supported);
    if (!supported) return NO;
    if (root) {
        [layers addObject:self.layer];
        [animations addObject:root];
        [keys addObject:C27NativeClockKey(key, @"root")];
    }
    if (inside) {
        CAAnimation *center = C27SliderMapAnimation(animation, C27SliderAnimationCenter, 0, 0, source, &supported);
        if (!supported) return NO;
        if (center) {
            [layers addObject:self.layer];
            [animations addObject:center];
            [keys addObject:C27NativeClockKey(key, @"rootCenter")];
        }
    }

    // Mirror bounds & center onto _surface.layer and its native CABackdropLayer(s)
    CAAnimation *surfSize = C27SliderMapAnimation(animation, C27SliderAnimationBounds, 0, 0, source, &supported);
    if (!supported) return NO;
    CAAnimation *surfCenter = C27SliderMapAnimation(animation,
        inside ? C27SliderAnimationZeroCenter : C27SliderAnimationCenter, 0, 0, source, &supported);
    if (!supported) return NO;
    if (surfSize) {
        [layers addObject:_surface.layer];
        [animations addObject:surfSize];
        [keys addObject:C27NativeClockKey(key, @"surfSize")];
    }
    if (surfCenter) {
        [layers addObject:_surface.layer];
        [animations addObject:surfCenter];
        [keys addObject:C27NativeClockKey(key, @"surfCenter")];
    }

    NSArray<CALayer *> *backdrops = [C27LGSurfaceBridge backdropLayersForSurface:_surface];
    CGFloat pad = [C27LGSurfaceBridge backdropPadPtForSurface:_surface];
    for (NSUInteger i = 0; i < backdrops.count; ++i) {
        CALayer *bd = backdrops[i];
        CAAnimation *bdSize = C27SliderMapAnimation(animation, C27SliderAnimationBounds, pad, 0, source, &supported);
        if (!supported) return NO;
        CAAnimation *bdCenter = C27SliderMapAnimation(animation,
            inside ? C27SliderAnimationZeroCenter : C27SliderAnimationCenter, 0, 0, source, &supported);
        if (!supported) return NO;
        CAAnimation *bdRadius = C27SliderMapAnimation(animation,
            capsuleRadius ? C27SliderAnimationCapsuleRadius : C27SliderAnimationRadius,
            0, 0, source, &supported);
        if (!supported) return NO;
        NSString *idxTag = [NSString stringWithFormat:@"bd%lu", (unsigned long)i];
        if (bdSize) {
            [layers addObject:bd];
            [animations addObject:bdSize];
            [keys addObject:C27NativeClockKey(key, [idxTag stringByAppendingString:@"Size"])];
        }
        if (bdCenter) {
            [layers addObject:bd];
            [animations addObject:bdCenter];
            [keys addObject:C27NativeClockKey(key, [idxTag stringByAppendingString:@"Center"])];
        }
        if (bdRadius) {
            [layers addObject:bd];
            [animations addObject:bdRadius];
            [keys addObject:C27NativeClockKey(key, [idxTag stringByAppendingString:@"Radius"])];
        }
    }

    for (NSUInteger i = 0; i < layers.count; ++i) {
        [layers[i] addAnimation:animations[i] forKey:keys[i]];
    }
    return YES;
}

- (void)removeNativeClockAnimationForKey:(NSString *)key {
    if (!key.length) return;
    NSString *suffix = [@"." stringByAppendingString:key];
    NSMutableArray<CALayer *> *targets = [NSMutableArray arrayWithObject:self.layer];
    if (_surface) {
        [targets addObject:_surface.layer];
        [targets addObjectsFromArray:[C27LGSurfaceBridge backdropLayersForSurface:_surface]];
    }
    for (CALayer *layer in targets) {
        for (NSString *k in [layer.animationKeys copy]) {
            if ([k hasPrefix:@"c27.slider.clock."] && [k hasSuffix:suffix]) {
                [layer removeAnimationForKey:k];
            }
        }
    }
}

- (void)removeAllNativeClockAnimations {
    NSMutableArray<CALayer *> *targets = [NSMutableArray arrayWithObject:self.layer];
    if (_surface) {
        [targets addObject:_surface.layer];
        [targets addObjectsFromArray:[C27LGSurfaceBridge backdropLayersForSurface:_surface]];
    }
    for (CALayer *layer in targets) {
        for (NSString *k in [layer.animationKeys copy]) {
            if ([k hasPrefix:@"c27.slider.clock."]) {
                [layer removeAnimationForKey:k];
            }
        }
    }
}

- (void)reconcileNativeClockWithSource:(CALayer *)source {
    if (!source) {
        [self removeAllNativeClockAnimations];
        return;
    }
    NSSet<NSString *> *active = [NSSet setWithArray:source.animationKeys ?: @[]];
    NSMutableArray<CALayer *> *targets = [NSMutableArray arrayWithObject:self.layer];
    if (_surface) {
        [targets addObject:_surface.layer];
        [targets addObjectsFromArray:[C27LGSurfaceBridge backdropLayersForSurface:_surface]];
    }
    for (CALayer *layer in targets) {
        for (NSString *k in [layer.animationKeys copy]) {
            if (![k hasPrefix:@"c27.slider.clock."]) continue;
            NSRange dot = [k rangeOfString:@"." options:0 range:NSMakeRange(17, k.length - 17)];
            NSString *srcKey = (dot.location != NSNotFound) ? [k substringFromIndex:dot.location + 1] : @"";
            if (![active containsObject:srcKey]) {
                [layer removeAnimationForKey:k];
            }
        }
    }
}

- (void)settleTransitionRimEarly {
    // liquid-glass-base renders live at 120Hz via Metal/backboardd with no transition sprite swap.
}

+ (void)trimMemoryCaches {
    [C27LGSurfaceBridge trimMemoryCaches];
}

@end
