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
#import <notify.h>
#import <objc/message.h>
static CALayer *c27Input;
static void C27InputEpoch(BOOL active) {
    static int token;
    static BOOL registered;
    const char *name="com.ning.cc27lg.surface.191";
    if (!registered) registered=notify_register_check(name,&token)==NOTIFY_STATUS_OK;
    if (!registered) return;
    uint64_t epoch=((uint64_t)(CACurrentMediaTime()*1000000.0)<<1) | (active?1:0);
    if (!notify_set_state(token,epoch)) notify_post(name);
}
static void C27EndInput(void) {
    if (c27Input) C27InputEpoch(NO);
    [c27Input removeFromSuperlayer]; c27Input=nil;
}
// One normalized visible rectangle per route; layer names never select a backdrop group.
static void C27PublishCrop(CALayer *dst, CALayer *parent, CGRect area) {
    NSString *prefix=@"com.ning.cc27lg.surface.";
    if (![dst.name hasPrefix:prefix]) return;
    NSInteger i=[[dst.name substringFromIndex:prefix.length] integerValue];
    if (i<0 || i>=191) return;
    CALayer *live=dst.presentationLayer,*root=parent.presentationLayer;
    CGRect r=(live && root) ? [live convertRect:live.bounds toLayer:root] : [dst convertRect:dst.bounds toLayer:parent];
    r=CGRectIntersection(r,area);
    if (!C27GlassFiniteRect(r)) return;
    CGFloat w=area.size.width/65535.,h=area.size.height/65535.;
    uint64_t x=llround((CGRectGetMinX(r)-area.origin.x)/w),y=llround((CGRectGetMinY(r)-area.origin.y)/h);
    uint64_t v=x|(y<<16)|((uint64_t)llround(r.size.width/w)<<32)|((uint64_t)llround(r.size.height/h)<<48);
    static int tokens[191]; static uint64_t last[191];
    if (v==last[i]) return;
    if (!last[i] && notify_register_check([@"com.ning.cc27lg.crop." stringByAppendingFormat:@"%ld",(long)i].UTF8String,&tokens[i])) return;
    if (!notify_set_state(tokens[i],v)) last[i]=v;
}
static void C27RouteInput(NSArray<C27GlassBinding *> *front) {
    UIView *bg=c27BackdropVerifiedView;
    CALayer *parent=bg.layer.superlayer;
    CGRect area=CGRectIntersection(parent.bounds,bg.layer.frame);
    if (!front.count || !bg.window || !parent || bg.hidden || bg.alpha<0.999 || !C27GlassFiniteRect(area) ||
        ![C27BackdropRecipeName(bg) isEqualToString:c27BackdropVerifiedTarget]) {
        C27EndInput(); return;
    }
    if (!c27Input) {
        CALayer *tap=[NSClassFromString(@"CABackdropLayer") layer];
        SEL make=NSSelectorFromString(@"filterWithType:");
        Class cls=NSClassFromString(@"CAFilter");
        if (![cls respondsToSelector:make] || ![tap respondsToSelector:NSSelectorFromString(@"setScale:")]) return;
        id filter=((id(*)(id,SEL,id))objc_msgSend)(cls,make,@"com.ning.cc27lg.surface.191");
        if (!filter) return;
        [filter setValue:@0.01 forKey:@"inputRadius"];
        [tap setValue:@1 forKey:@"scale"];
        tap.contentsScale=bg.window.screen.scale;
        tap.filters=@[filter];
        c27Input=tap;
    }
    [CATransaction begin]; [CATransaction setDisableActions:YES];
    if (c27Input.superlayer!=parent || !CGSizeEqualToSize(c27Input.bounds.size,area.size))
        C27InputEpoch(YES);
    c27Input.frame=area;
    c27Input.zPosition=bg.layer.zPosition;
    NSArray *siblings=parent.sublayers;
    if (c27Input.superlayer!=parent || [siblings indexOfObjectIdenticalTo:c27Input]!=[siblings indexOfObjectIdenticalTo:bg.layer]+1)
        [parent insertSublayer:c27Input above:bg.layer];
    [CATransaction commit];
    for (C27GlassBinding *b in front) if (b.glass.window==bg.window)
        for (CALayer *dst in [b.glass c27SamplingLayers]) C27PublishCrop(dst,parent,area);
}
