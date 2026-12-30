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

// One post-material source per active transition; no global group.
static CALayer *c27Input;
static NSMapTable<CALayer *,NSString *> *c27OriginalGroups;
static NSString *c27InputGroup;
static CGRect c27Coverage;
static void C27EndInput(void) {
    for (CALayer *dst in c27OriginalGroups.keyEnumerator.allObjects) {
        if ([[dst valueForKey:@"groupName"] isEqual:c27InputGroup])
            [dst setValue:[c27OriginalGroups objectForKey:dst] forKey:@"groupName"];
    }
    [c27OriginalGroups removeAllObjects];
    [c27Input removeFromSuperlayer]; c27Input=nil; c27InputGroup=nil;
    c27Coverage=CGRectNull;
}
static void C27RouteInput(NSArray<C27GlassBinding *> *front) {
    UIView *bg=c27BackdropVerifiedView;
    CALayer *parent=bg.layer.superlayer;
    if (!front.count || !bg.window || !parent || bg.hidden || bg.alpha<0.999 ||
        ![C27BackdropRecipeName(bg) isEqualToString:c27BackdropVerifiedTarget]) {
        C27EndInput(); return;
    }
    if (c27Input.superlayer!=parent) C27EndInput();
    NSMutableSet<CALayer *> *targets=[NSMutableSet set];
    CGRect area=c27Coverage;
    for (C27GlassBinding *b in front) {
        if (b.glass.window!=bg.window) continue;
        for (CALayer *dst in [b.glass c27SamplingLayers]) {
            if (![dst respondsToSelector:NSSelectorFromString(@"groupName")] ||
                ![dst respondsToSelector:NSSelectorFromString(@"setGroupName:")] ||
                ![dst respondsToSelector:NSSelectorFromString(@"groupNamespace")] ||
                ![[dst valueForKey:@"groupNamespace"] isEqual:@"com.ning.cc27lg.glass"] ||
                ![[dst valueForKey:@"groupName"] length]) continue;
            CALayer *branch=dst;
            while (branch && branch.superlayer!=parent) branch=branch.superlayer;
            if (!branch || branch==bg.layer || branch.zPosition<bg.layer.zPosition ||
                (branch.zPosition==bg.layer.zPosition && [parent.sublayers indexOfObjectIdenticalTo:branch]<=[parent.sublayers indexOfObjectIdenticalTo:bg.layer])) continue;
            CGRect r=[dst convertRect:dst.bounds toLayer:parent];
            if (!C27GlassFiniteRect(r)) continue;
            CALayer *live=dst.presentationLayer,*root=parent.presentationLayer;
            if (live && root) {
                CGRect shown=[live convertRect:live.bounds toLayer:root];
                if (C27GlassFiniteRect(shown)) r=CGRectUnion(r,shown);
            }
            area=CGRectUnion(area,CGRectInset(r,-12,-12));
            [targets addObject:dst];
        }
    }
    area=CGRectIntersection(area,CGRectIntersection(parent.bounds,bg.layer.frame));
    if (!targets.count || !C27GlassFiniteRect(area)) return;
    if (!c27Input) {
        CALayer *tap=[NSClassFromString(@"CABackdropLayer") layer];
        for (NSString *sel in @[@"setCaptureOnly:",@"captureOnly",@"setGroupName:",@"setGroupNamespace:",@"setScale:",@"setWindowServerAware:"])
            if (![tap respondsToSelector:NSSelectorFromString(sel)]) return;
        [tap setValue:@YES forKey:@"captureOnly"];
        if (![[tap valueForKey:@"captureOnly"] boolValue]) return;
        [tap setValue:@NO forKey:@"windowServerAware"];
        [tap setValue:@1 forKey:@"scale"];
        tap.contentsScale=bg.window.screen.scale;
        c27InputGroup=NSUUID.UUID.UUIDString;
        [tap setValue:@"com.ning.cc27lg.glass" forKey:@"groupNamespace"];
        [tap setValue:c27InputGroup forKey:@"groupName"];
        c27Input=tap;
        c27OriginalGroups=[NSMapTable weakToStrongObjectsMapTable];
    }
    c27Coverage=area;
    c27Input.frame=area;
    c27Input.zPosition=bg.layer.zPosition;
    NSArray *siblings=parent.sublayers;
    if (c27Input.superlayer!=parent || [siblings indexOfObjectIdenticalTo:c27Input]!=[siblings indexOfObjectIdenticalTo:bg.layer]+1)
        [parent insertSublayer:c27Input above:bg.layer];
    for (CALayer *dst in c27OriginalGroups.keyEnumerator.allObjects) {
        if ([targets containsObject:dst]) continue;
        [dst setValue:[c27OriginalGroups objectForKey:dst] forKey:@"groupName"];
        [c27OriginalGroups removeObjectForKey:dst];
    }
    for (CALayer *dst in targets) {
        if (![c27OriginalGroups objectForKey:dst]) [c27OriginalGroups setObject:[dst valueForKey:@"groupName"] forKey:dst];
        if (![[dst valueForKey:@"groupName"] isEqual:c27InputGroup]) [dst setValue:c27InputGroup forKey:@"groupName"];
    }
}
