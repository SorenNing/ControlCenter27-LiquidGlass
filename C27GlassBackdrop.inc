// Redirect CC27's fullscreen backdrop recipe from @"modulesBackground" (which
// collides with iOS CoreMaterial.framework's built-in global cache) to separate
// light/dark unique recipes inside CC27's Materials.bundle:
// - Light mode: @"c27LightBackdrop" (blurRadius 8, colorMatrix 0.44x)
// - Dark mode:  @"c27DarkBackdrop"  (blurRadius 8, colorMatrix 0.26x + 0.14)
// Clear samples this composited material; its own sample radius is separate.
// Zero overlay/tint view; uses native MTMaterialView weighting and live switches
// on light/dark appearance changes without respring.
static NSString *const kC27LightBackdropRecipe = @"c27LightBackdrop";
static NSString *const kC27DarkBackdropRecipe = @"c27DarkBackdrop";
static IMP c27MaterialRecipeOriginal;
static char c27BackdropFailedTargetKey;
static __weak UIView *c27BackdropVerifiedView;
static NSString *c27BackdropVerifiedTarget;

static NSString *C27BackdropRecipeName(UIView *bg) {
    if (!bg) return nil;
    SEL sel = sel_registerName("recipeName");
    id name = C27FiveObject(bg, sel);
    if ([name isKindOfClass:NSString.class]) return name;
    name = C27FiveObject(bg.layer, sel);
    if ([name isKindOfClass:NSString.class]) return name;
    name = C27GlassIvar(bg, "_recipeName");
    if ([name isKindOfClass:NSString.class]) return name;
    name = C27GlassIvar(bg.layer, "_recipeName");
    return [name isKindOfClass:NSString.class] ? name : nil;
}

static NSString *C27GlassTargetBackdropRecipe(UIView *view) {
    UIUserInterfaceStyle style = view ? view.traitCollection.userInterfaceStyle : UIUserInterfaceStyleUnspecified;
    if (style == UIUserInterfaceStyleUnspecified)
        style = UITraitCollection.currentTraitCollection.userInterfaceStyle;
    if (style == UIUserInterfaceStyleUnspecified)
        style = UIScreen.mainScreen.traitCollection.userInterfaceStyle;
    return style == UIUserInterfaceStyleDark ? kC27DarkBackdropRecipe : kC27LightBackdropRecipe;
}

static id C27BackdropMaterialFactoryHook(id self, SEL cmd, NSString *recipe, NSBundle *bundle,
                                         NSUInteger options, CGFloat weighting, id scaleAdjustment) {
    NSString *effective = recipe;
    if ([recipe isKindOfClass:NSString.class] && [recipe isEqualToString:@"modulesBackground"] &&
        [bundle isKindOfClass:NSBundle.class] &&
        [bundle.bundlePath hasSuffix:@"/ControlCenter27/Materials.bundle"]) {
        NSString *target = C27GlassTargetBackdropRecipe(nil);
        if ([bundle pathForResource:target ofType:@"materialrecipe"].length) effective = target;
    }
    if (!c27MaterialRecipeOriginal) return nil;
    return ((id(*)(id, SEL, id, id, NSUInteger, CGFloat, id))c27MaterialRecipeOriginal)(
        self, cmd, effective, bundle, options, weighting, scaleAdjustment);
}

static void C27GlassInstallBackdropRecipe(void) {
    static BOOL installed;
    if (installed) return;
    Class cls = objc_getClass("MTMaterialView");
    Class meta = cls ? object_getClass(cls) : Nil;
    SEL sel = sel_registerName("materialViewWithRecipeNamed:inBundle:options:initialWeighting:scaleAdjustment:");
    if (meta && (C27HookCanInstall(meta, sel, "@", @[@"@", @"@", @"Q", @"d", @"@?"]) ||
                 C27HookCanInstall(meta, sel, "@", @[@"@", @"@", @"Q", @"d", @"@"]))) {
        installed = YES;
        MSHookMessageEx(meta, sel, (IMP)C27BackdropMaterialFactoryHook, &c27MaterialRecipeOriginal);
    }
}

// Keep C27Shell._background matched to the live Light/Dark appearance (both on
// initial attach if pre-created before our hook, and on live Dark Mode toggles).
static void C27GlassEnsureShellBackdrop(id shell) {
    if (!NSThread.isMainThread || !shell) return;
    Ivar bgIvar = class_getInstanceVariable(object_getClass(shell), "_background");
    const char *bgType = bgIvar ? ivar_getTypeEncoding(bgIvar) : NULL;
    if (!bgIvar || !bgType || bgType[0] != '@' || bgType[1] == '?') return;
    UIView *bg = object_getIvar(shell, bgIvar);
    if (!bg || !C27GlassIsMaterial(bg)) return;
    UIView *root = C27GlassIvar(shell, "_root");
    NSString *target = C27GlassTargetBackdropRecipe(root ?: bg);

    if (bg == c27BackdropVerifiedView && [target isEqualToString:c27BackdropVerifiedTarget]) return;

    NSString *curName = C27BackdropRecipeName(bg);
    if ([curName isEqualToString:target]) {
        c27BackdropVerifiedView = bg;
        c27BackdropVerifiedTarget = target;
        return;
    }

    NSString *failed = objc_getAssociatedObject(bg, &c27BackdropFailedTargetKey);
    if ([failed isEqualToString:target]) return;

    UIView *superview = bg.superview;
    if (!superview) return;

    UIView *fresh = C27FiveNativeMaterial(target);
    if (!fresh || !C27GlassIsMaterial(fresh)) {
        objc_setAssociatedObject(bg, &c27BackdropFailedTargetKey, target, OBJC_ASSOCIATION_COPY_NONATOMIC);
        return;
    }
    NSString *freshName = C27BackdropRecipeName(fresh);
    if (![freshName isEqualToString:target]) {
        objc_setAssociatedObject(bg, &c27BackdropFailedTargetKey, target, OBJC_ASSOCIATION_COPY_NONATOMIC);
        return;
    }

    fresh.frame = bg.frame;
    fresh.autoresizingMask = bg.autoresizingMask;
    fresh.hidden = bg.hidden;
    fresh.alpha = bg.alpha;
    fresh.userInteractionEnabled = bg.userInteractionEnabled;

    id groupBase = C27FiveObject(bg, sel_registerName("groupNameBase"));
    SEL setGroup = sel_registerName("setGroupNameBase:");
    if ([groupBase isKindOfClass:NSString.class] &&
        C27HookCanInstall(object_getClass(fresh), setGroup, "v", @[@"@"])) {
        ((void(*)(id, SEL, id))objc_msgSend)(fresh, setGroup, groupBase);
    }

    SEL getZoom = sel_registerName("isZoomEnabled");
    SEL setZoom = sel_registerName("setZoomEnabled:");
    if (C27HookCanInstall(object_getClass(bg), getZoom, "B", @[]) &&
        C27HookCanInstall(object_getClass(fresh), setZoom, "v", @[@"B"])) {
        BOOL z = ((BOOL(*)(id, SEL))objc_msgSend)(bg, getZoom);
        ((void(*)(id, SEL, BOOL))objc_msgSend)(fresh, setZoom, z);
    }

    SEL getWeight = sel_registerName("weighting");
    SEL setWeight = sel_registerName("setWeighting:");
    if (C27HookCanInstall(object_getClass(bg), getWeight, "d", @[]) &&
        C27HookCanInstall(object_getClass(fresh), setWeight, "v", @[@"d"])) {
        CGFloat w = ((CGFloat(*)(id, SEL))objc_msgSend)(bg, getWeight);
        ((void(*)(id, SEL, CGFloat))objc_msgSend)(fresh, setWeight, w);
    }

    [superview insertSubview:fresh aboveSubview:bg];
    [bg removeFromSuperview];
    object_setIvarWithStrongDefault(shell, bgIvar, fresh);
    c27BackdropVerifiedView = fresh;
    c27BackdropVerifiedTarget = target;
}

// Only armed shell transitions may replace a plate. The native plate stays
// attached as the geometry clock and is restored in the same transaction.
static CFTimeInterval c27PlaneStart;
@interface C27PlateFollower : NSObject
@property(nonatomic,weak) C27GlassBinding *binding;
- (void)advance:(CADisplayLink *)link;
@end

static void C27ReleasePlane(C27GlassBinding *b) {
    if (b.planeTarget) b.planeTarget.hidden=NO;
    b.planeTarget=nil;
    [b.frontPortal removeFromSuperlayer];
    b.frontPortal=nil;
    [b.localSample removeFromSuperlayer];
    b.localSample=nil;
}

static BOOL C27PlaceLocalSample(C27GlassBinding *b, UIView *bg) {
    if (!bg.window || bg.window!=b.glass.window || bg.hidden || bg.alpha<0.999 ||
        bg!=C27GlassIvar(C27FiveLiveShell(),"_background") ||
        ![C27BackdropRecipeName(bg) isEqualToString:c27BackdropVerifiedTarget]) return NO;
    CALayer *parent=bg.layer.superlayer;
    NSArray<CALayer *> *targets=[b.glass c27SamplingLayers];
    if (!parent || targets.count!=1) return NO;
    CALayer *dst=targets.firstObject, *branch=dst;
    if (b.planeTarget && b.planeTarget!=dst) C27ReleasePlane(b);
    if ((dst.hidden && !b.planeTarget) || !dst.filters.count || dst.sublayers.count ||
        ![dst isKindOfClass:NSClassFromString(@"CABackdropLayer")]) return NO;
    BOOL moving=NO;
    while (branch && branch!=parent) {
        if (C27GlassLayerInFlight(branch)) moving=YES;
        if (branch.superlayer==parent) break;
        branch=branch.superlayer;
    }
    if (!branch || branch==parent || branch==bg.layer || branch.zPosition<bg.layer.zPosition ||
        (branch.zPosition==bg.layer.zPosition && [parent.sublayers indexOfObjectIdenticalTo:branch]<=
         [parent.sublayers indexOfObjectIdenticalTo:bg.layer])) return NO;
    if (!moving && (!b.planeTarget || b.quietFrames>=3)) return NO;
    if (moving) b.quietFrames=0;
    CALayer *live=dst.presentationLayer, *root=parent.presentationLayer;
    if (!live || !root || !C27GlassFiniteRect(live.bounds)) return NO;
    CGRect area=[live convertRect:live.bounds toLayer:root];
    if (!C27GlassFiniteRect(area) || !CGRectContainsRect(CGRectInset(bg.layer.frame,-16,-16),area) ||
        CGRectContainsRect(area,parent.bounds)) return NO;
    CGFloat sx=area.size.width/live.bounds.size.width, sy=area.size.height/live.bounds.size.height;
    CGPoint origin=[live convertPoint:live.bounds.origin toLayer:root];
    if (fabs(origin.x-area.origin.x)>0.1 || fabs(origin.y-area.origin.y)>0.1 || fabs(sx-sy)>0.01) return NO;

    CALayer *tap=b.localSample, *portal=b.frontPortal;
    if (!tap) {
        portal=[NSClassFromString(@"CAPortalLayer") layer];
        tap=[NSClassFromString(@"CABackdropLayer") layer];
        for (NSString *key in @[@"sourceLayer",@"setSourceLayer:",@"hidesSourceLayer",@"setHidesSourceLayer:",
                                 @"setMatchesPosition:",@"setMatchesTransform:"]) {
            if (![portal respondsToSelector:NSSelectorFromString(key)]) return NO;
        }
        for (NSString *key in @[@"setGroupName:",@"setScale:",@"setWindowServerAware:",@"setIgnoresScreenClip:",@"setAllowsInPlaceFiltering:"]) {
            if (![tap respondsToSelector:NSSelectorFromString(key)]) return NO;
        }
        [tap setValue:NSUUID.UUID.UUIDString forKey:@"groupName"];
        [tap setValue:@NO forKey:@"windowServerAware"];
        [tap setValue:@YES forKey:@"ignoresScreenClip"];
        [tap setValue:@NO forKey:@"allowsInPlaceFiltering"];
        [tap setValue:@1 forKey:@"scale"];
        tap.contentsScale=dst.contentsScale;
        tap.masksToBounds=YES;
        tap.cornerCurve=dst.cornerCurve;
        tap.allowsEdgeAntialiasing=dst.allowsEdgeAntialiasing;
        [portal setValue:@NO forKey:@"matchesPosition"];
        [portal setValue:@NO forKey:@"matchesTransform"];
        [portal setValue:@YES forKey:@"hidesSourceLayer"];
        [portal setValue:tap forKey:@"sourceLayer"];
        b.localSample=tap;
        b.frontPortal=portal;
    }
    if ([portal valueForKey:@"sourceLayer"]!=tap || ![[portal valueForKey:@"hidesSourceLayer"] boolValue]) return NO;
    if (![tap.filters isEqual:dst.filters]) tap.filters=dst.filters;
    tap.frame=area;
    tap.cornerRadius=live.cornerRadius*sx;
    tap.zPosition=bg.layer.zPosition;
    if (tap.superlayer!=parent || [parent.sublayers indexOfObjectIdenticalTo:tap]!=[parent.sublayers indexOfObjectIdenticalTo:bg.layer]+1)
        [parent insertSublayer:tap above:bg.layer];
    portal.bounds=tap.bounds;
    portal.position=live.position;
    portal.anchorPoint=live.anchorPoint;
    portal.transform=CATransform3DMakeScale(1/sx,1/sy,1);
    if (portal.superlayer!=dst.superlayer) [dst.superlayer insertSublayer:portal above:dst];
    if (portal.superlayer!=dst.superlayer || tap.superlayer!=parent) return NO;
    if (!tap.filters.count || !portal.bounds.size.width) return NO;
    b.planeTarget=dst;
    dst.hidden=YES;
    return YES;
}

static void C27SyncLocalSample(C27GlassBinding *b, UIView *bg) {
    CFTimeInterval age=CACurrentMediaTime()-c27PlaneStart;
    if (b.planeEpoch!=c27ExpandSuspendEpoch) {
        b.planeEpoch=c27ExpandSuspendEpoch;
        b.quietFrames=0;
    }
    BOOL active=bg && b.anchor && b.glass.window && age>=0 && age<3 &&
        (age<0.25 || b.quietFrames<3);
    [CATransaction begin]; [CATransaction setDisableActions:YES];
    @try {
        if (!active || !C27PlaceLocalSample(b,bg)) C27ReleasePlane(b);
    } @catch (NSException *exception) {
        C27ReleasePlane(b);
        active=NO;
    } @finally { [CATransaction commit]; }
    if (!active) {
        [b.planeLink invalidate];
        b.planeLink=nil;
    } else if (!b.planeLink) {
        C27PlateFollower *observer=[C27PlateFollower new];
        observer.binding=b;
        b.planeLink=[CADisplayLink displayLinkWithTarget:observer selector:@selector(advance:)];
        b.planeLink.preferredFramesPerSecond=bg.window.screen.maximumFramesPerSecond;
        [b.planeLink addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
    }
}
@implementation C27PlateFollower
- (void)advance:(CADisplayLink *)link {
    C27GlassBinding *b=self.binding;
    if (!b || link!=b.planeLink) { [link invalidate]; return; }
    b.quietFrames++;
    C27SyncLocalSample(b,b.planeEpoch==c27ExpandSuspendEpoch ? c27BackdropVerifiedView : nil);
}
@end
