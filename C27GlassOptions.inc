// Local loaded-controller plates only; never discover views through a window.
static char c27OptionColorKey, c27OptionRegistryKey;
@interface C27OptionColorLease : NSObject
@property(nonatomic,weak) UIView *surface;
@property(nonatomic,weak) UIView *owner;
@property(nonatomic,weak) UIView *root;
@property(nonatomic,weak) UIView *scope;
@property(nonatomic,weak) C27GlassBinding *binding;
@property(nonatomic,strong) UIColor *saved;
@property(nonatomic) BOOL material;
@property(nonatomic) BOOL expanded;
@property(nonatomic,weak) UIControl *roundOwner;
- (void)restore;
@end
@implementation C27OptionColorLease
- (void)restore {
    if (_saved && [_surface.backgroundColor isEqual:UIColor.clearColor])
        _surface.backgroundColor=_saved;
    _saved=nil;
}
- (void)dealloc { [self restore]; }
@end
static BOOL C27OptionRound(UIView *v) {
    if (!C27GlassFiniteRect(v.bounds) || !isfinite(v.layer.cornerRadius)) return NO;
    CGFloat w=v.bounds.size.width,h=v.bounds.size.height;
    if (fabs(w-h)>2 || w<28 || w>110) return NO;
    if (v.layer.cornerRadius>=MIN(w,h)*0.45-1) return YES;
    UIView *p=v.superview;
    return p && C27GlassIs(p,"CCUIRoundButton") &&
        (p.clipsToBounds || p.layer.masksToBounds || p.layer.cornerRadius>=MIN(w,h)*0.45-1);
}
static BOOL C27OptionCapsuleSlider(UIView *v) {
    if (!C27GlassFiniteRect(v.bounds) || !isfinite(v.layer.cornerRadius)) return NO;
    CGFloat w=v.bounds.size.width,h=v.bounds.size.height;
    return w>=36 && w<=140 && h>=80 && h>w*1.4 &&
        (v.layer.cornerRadius>=w*0.35 || v.clipsToBounds || v.layer.masksToBounds);
}
static BOOL C27ExpandedTextSize(UIView *module) {
    NSString *name=C27FiveObject(module,sel_registerName("identifier"));
    return [name isKindOfClass:NSString.class] &&
        ([name localizedCaseInsensitiveContainsString:@"TextSize"] ||
         [name localizedCaseInsensitiveContainsString:@"Text-Size"]);
}
static __weak UIViewController *c27RecordingMenu;
static BOOL C27RecordingModule(id module) {
    NSString *name=C27FiveObject(module,sel_registerName("identifier"));
    return [name isKindOfClass:NSString.class] && ([name hasSuffix:@"ScreenRecordingModule"] ||
            [name hasSuffix:@"ReplayKitModule"] || [name hasSuffix:@"RPControlCenterModule"]);
}
static BOOL C27RecordingController(id vc) {
    if (!vc) return NO;
    if (vc==c27RecordingMenu || C27GlassIs(vc,"RPControlCenterMenuModuleViewController")) return YES;
    NSString *cls=NSStringFromClass([vc class]);
    return [cls containsString:@"RPControlCenterMenuModule"] || [cls containsString:@"ScreenRecording"] ||
           [cls containsString:@"ReplayKit"] || [cls containsString:@"RecordingModule"];
}
static BOOL C27MicLabel(UIView *label) {
    if (!C27GlassIs(label,"CCUILabeledRoundButton")) return NO;
    NSString *title=C27FiveObject(label,sel_registerName("title"));
    return [title isKindOfClass:NSString.class] && ([title containsString:@"麦克风"] ||
           [title containsString:@"麥克風"] || [title localizedCaseInsensitiveContainsString:@"Microphone"]);
}
// Use the already visited option subtree, not a second scan of the shell.
static BOOL C27ExpandedOption(UIView *owner,UIView *v) {
    if (c27CollapsingExpanded || !owner || !v) return NO;
    id shell=C27FiveLiveShell();
    UIView *exp=C27GlassIvar(shell,"_expandedModule");
    if (exp && (owner==exp || owner==C27FiveObject(exp,sel_registerName("contentView")))) {
        if (C27GlassIs(owner,"C27BrightnessView")) return YES;
        if (C27ExpandedTextSize(exp) || C27RecordingModule(exp) ||
            C27RecordingController(C27GlassIvar(owner,"_vc"))) return YES;
    }
    UIView *menu=C27GlassIvar(shell,"_menuContainer");
    id vc=C27GlassIvar(shell,"_menuController");
    if (C27MicLabel(owner) && [v isDescendantOfView:owner] &&
        (C27RecordingController(vc) || C27RecordingModule(exp) || (vc && menu))) {
        UIView *shellRoot=C27GlassIvar(shell,"_root");
        return shellRoot && [owner isDescendantOfView:shellRoot];
    }
    if (!menu || ![v isDescendantOfView:menu]) return NO;
    return C27RecordingController(vc) || [NSStringFromClass([vc class]) localizedCaseInsensitiveContainsString:@"TextSize"];
}
static BOOL C27ExpandedOptionShape(UIView *v) {
    if (!C27GlassFiniteRect(v.bounds)) return NO;
    CGFloat w=v.bounds.size.width,h=v.bounds.size.height;
    if (fabs(w-h)<=2 && w>=28 && w<=100 && C27GlassIs(v,"CCUIRoundButton")) return YES;
    return w>=110 && w<=360 && h>=32 && h<=74 && w>=h*2.2 &&
        (v.layer.cornerRadius>=h*0.38 || v.clipsToBounds || v.layer.masksToBounds);
}
static BOOL C27OptionInsideHearing(UIView *v) {
    for (UIView *p=v;p;p=p.superview) {
        if (C27GlassIs(p,"HACCStackView") || C27GlassIs(p,"HACCStatusView")) return YES;
        id next=p.nextResponder;
        if (C27GlassIs(next,"HACCShortcutViewController") || C27GlassIs(next,"HACCContentViewController")) return YES;
    }
    return NO;
}
static BOOL C27OptionRootAttached(UIView *root,UIView *owner) {
    if (!root || !owner) return NO;
    if ([root isDescendantOfView:owner]) return YES;
    UIView *shellRoot=C27GlassIvar(C27FiveLiveShell(),"_root");
    return shellRoot && [root isDescendantOfView:shellRoot] && !root.hidden && root.alpha>0.01;
}
static BOOL C27OptionAvailable(UIView *v,UIView *root,UIView *scope) {
    if (!root || !scope || ![v isDescendantOfView:root] ||
        !C27GlassVisibleInModule(root,scope) || !C27GlassVisibleInModule(v,scope)) return NO;
    for (UIView *p=v;p;p=p.superview) {
        if (p.hidden || p.alpha<=0.01 || ([p isKindOfClass:UIControl.class] && ((UIControl *)p).selected)) return NO;
        if (p==scope) return YES;
    }
    return NO;
}
static BOOL C27OptionEligible(C27OptionColorLease *lease) {
    UIView *v=lease.surface;
    BOOL expanded=lease.expanded && C27ExpandedOption(lease.owner,v);
    if (lease.expanded && !expanded) return NO;
    if (lease.roundOwner) {
        // CCUI gives the normal state a dedicated paint slot. The glyph, label,
        // selected background and press animations are siblings, not this slot.
        UIControl *button=lease.roundOwner;
        C27GlassBinding *b=lease.binding;
        return expanded && button==v.superview && !button.selected &&
            C27FiveObject(button,sel_registerName("normalStateBackgroundView"))==v &&
            C27OptionRootAttached(lease.root,lease.owner) && C27OptionAvailable(v,lease.root,lease.scope) &&
            (!v.layer.mask || (b.ownsMask && v.layer.mask==b.blank));
    }
    BOOL isRound=C27OptionRound(v), isCapsule=!isRound && C27OptionCapsuleSlider(v);
    if (expanded && C27ExpandedOptionShape(v)) isCapsule=YES;
    if (!lease.owner || !C27OptionRootAttached(lease.root,lease.owner) ||
        !C27OptionAvailable(v,lease.root,lease.scope) || (!isRound && !isCapsule) ||
        C27OptionInsideHearing(v)) return NO;
    if (lease.material) {
        C27GlassBinding *b=lease.binding;
        return C27GlassDedicatedMaterial(v) && (!v.layer.mask ||
            (b.ownsMask && v.layer.mask==b.blank));
    }
    // An explicit background child must remain paint-only. A control or
    // custom capsule slider may keep its native glyphs, labels, fill and gestures intact.
    if (![v isKindOfClass:UIControl.class] && !isCapsule) {
        if ((v.class!=UIView.class && !C27GlassIs(v,"MTMaterialView")) ||
            v.gestureRecognizers.count || v.interactions.count || v.isAccessibilityElement) return NO;
        for (UIView *child in v.subviews) {
            if (child==lease.binding.glass) continue;
            if (![child isKindOfClass:UIImageView.class]) return NO;
        }
    }
    BOOL owned=lease.saved && [v.backgroundColor isEqual:UIColor.clearColor];
    BOOL clearBase=expanded && (!v.backgroundColor || CGColorGetAlpha(v.backgroundColor.CGColor)<=0.01) &&
        (C27GlassIs(v,"CCUIRoundButton") || (isRound && [v isKindOfClass:UIControl.class]) ||
         (C27OptionCapsuleSlider(v) && [v isKindOfClass:UIControl.class]));
    // An inside plate inherits the button's native circle and never writes its mask.
    BOOL maskedButton=expanded && C27GlassIs(v,"CCUIRoundButton") && !lease.material;
    return (C27SliderDarkBase(v) || owned || clearBase) && (!v.layer.mask || maskedButton) &&
        !v.layer.contents && !v.layer.filters.count && !v.layer.compositingFilter;
}
static void C27OptionRelease(C27OptionColorLease *lease) {
    if (!lease) return;
    [lease restore];
    C27GlassBinding *b=lease.binding;
    // A native/generic/slider binding may have replaced ours since last visit.
    if (b && objc_getAssociatedObject(lease.surface,&bindingKey)==b &&
        objc_getAssociatedObject(b,&c27OptionColorKey)==lease) C27GlassDetach(b);
    if (lease.surface && objc_getAssociatedObject(lease.surface,&c27OptionColorKey)==lease)
        objc_setAssociatedObject(lease.surface,&c27OptionColorKey,nil,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}
// The owner may disappear while native controllers/views survive elsewhere.
// Weak anchors avoid retaining native UI; destruction releases only orphaned leases.
@interface C27OptionRegistry : NSObject
@property(nonatomic,strong) NSHashTable<UIView *> *anchors;
@end
@implementation C27OptionRegistry
- (void)dealloc {
    for (UIView *v in _anchors.allObjects) {
        C27OptionColorLease *lease=objc_getAssociatedObject(v,&c27OptionColorKey);
        if (!lease.owner) C27OptionRelease(lease);
    }
}
@end
static void C27OptionPlate(UIView *v,UIView *owner,UIView *root,UIView *scope,BOOL material,
                           NSMutableSet<UIView *> *seen,NSMutableSet<UIView *> *current) {
    C27OptionColorLease *lease=objc_getAssociatedObject(v,&c27OptionColorKey);
    C27GlassBinding *old=objc_getAssociatedObject(v,&bindingKey);
    // Never take over another visitor's binding or overwrite its callbacks.
    if (old && (!lease || lease.binding!=old ||
        objc_getAssociatedObject(old,&c27OptionColorKey)!=lease)) {
        C27OptionRelease(lease); return;
    }
    if (!lease) { lease=[C27OptionColorLease new]; lease.surface=v; }
    lease.owner=owner; lease.root=root; lease.scope=scope; lease.material=material;
    lease.expanded=C27ExpandedOption(owner,v);
    lease.roundOwner=(material && lease.expanded && C27GlassIs(v.superview,"CCUIRoundButton") &&
        C27FiveObject(v.superview,sel_registerName("normalStateBackgroundView"))==v) ? (UIControl *)v.superview : nil;
    if (!C27OptionEligible(lease)) {
        C27OptionRelease(lease);
        // The generic walker must not immediately re-mask a selected material.
        if (material) [seen addObject:v];
        return;
    }
    CGFloat radius=v.layer.cornerRadius;
    if (lease.expanded || (radius<=0 && (C27OptionRound(v) || C27OptionCapsuleSlider(v))))
        radius=MIN(v.bounds.size.width,v.bounds.size.height)*0.5;
    C27GlassBind(v,scope,material,!material,radius,seen);
    C27GlassBinding *b=objc_getAssociatedObject(v,&bindingKey);
    if (!b || ![seen containsObject:v]) { C27OptionRelease(lease); return; }
    lease.binding=b;
    b.expandedOptionOwner=lease.expanded ? owner : nil;
    if (lease.expanded && b.glass.glassBackdropSuspended) b.glass.glassBackdropSuspended=NO;
    objc_setAssociatedObject(v,&c27OptionColorKey,lease,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    [current addObject:v];
    // Install once per binding, not once per refresh. The lease holds only weak
    // references to views/binding, so dismiss/deallocation cannot form a cycle.
    if (!objc_getAssociatedObject(b,&c27OptionColorKey)) {
        objc_setAssociatedObject(b,&c27OptionColorKey,lease,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        b.restoreOwnedAppearance=^{ [lease restore]; };
        void (^previous)(C27GlassView *)=b.glass.readinessChanged;
        b.glass.readinessChanged=^(C27GlassView *g) {
            // Async readiness is another mutation point: selection, ownership,
            // controller attachment and geometry must be checked again first.
            if (objc_getAssociatedObject(lease.surface,&bindingKey)!=lease.binding ||
                !C27OptionEligible(lease)) { C27OptionRelease(lease); return; }
            if (previous) previous(g);
            if (!g.ready) [lease restore];
            else if (!lease.material && C27SliderDarkBase(lease.surface)) {
                lease.saved=lease.surface.backgroundColor;
                lease.surface.backgroundColor=UIColor.clearColor;
            }
        };
    }
    if (!material) {
        if (b.glass.ready && C27SliderDarkBase(v)) {
            lease.saved=v.backgroundColor; v.backgroundColor=UIColor.clearColor;
        }
        if (v.subviews.firstObject!=b.glass) [v sendSubviewToBack:b.glass];
    }
}
// Bind the actual button, never the wider button+label container. Prefer the
// normal paint slot so the native black disc cannot cover a clear child.
static BOOL C27BindExpandedRound(UIView *node,UIView *owner,UIView *root,UIView *scope,
                                 NSMutableSet<UIView *> *seen,NSMutableSet<UIView *> *current) {
    UIView *button=C27GlassIs(node,"CCUILabeledRoundButton") ? C27FiveObject(node,sel_registerName("buttonView")) : node;
    if (!C27GlassIs(button,"CCUIRoundButton") || !C27SliderWithin(button,root) ||
        !C27ExpandedOption(owner,button) || !C27ExpandedOptionShape(button)) return NO;
    UIView *bg=C27FiveObject(button,sel_registerName("normalStateBackgroundView"));
    BOOL slot=[bg isKindOfClass:UIView.class] && bg.superview==button && !bg.hidden && bg.alpha>0.01 &&
        ![bg isKindOfClass:UIControl.class] && ![bg isKindOfClass:UILabel.class] &&
        !bg.gestureRecognizers.count && !bg.isAccessibilityElement && C27GlassFiniteRect(bg.bounds) &&
        fabs(bg.bounds.size.width-bg.bounds.size.height)<=2 && fabs(bg.bounds.size.width-button.bounds.size.width)<=4;
    UIView *target=slot ? bg : button;
    UIView *unused=slot ? button : bg;
    if ([unused isKindOfClass:UIView.class]) {
        C27OptionColorLease *old=objc_getAssociatedObject(unused,&c27OptionColorKey);
        if (old && old.owner==owner) C27OptionRelease(old);
    }
    if (![seen containsObject:target]) C27OptionPlate(target,owner,root,scope,slot,seen,current);
    else if (objc_getAssociatedObject(target,&c27OptionColorKey)) [current addObject:target];
    [seen addObject:button];
    return YES;
}
static void C27GlassWalkOptions(UIView *root,UIView *owner,UIView *scope,NSMutableSet<UIView *> *seen,
                                NSMutableSet<UIView *> *current) {
    if (!C27GlassVisibleInModule(root,scope)) return;
    NSMutableArray<UIView *> *todo=[NSMutableArray arrayWithObject:root];
    NSUInteger budget=1024;
    while (todo.count && budget--) {
        UIView *v=todo.lastObject;[todo removeLastObject];
        if (!C27GlassVisibleInModule(v,scope) || [v isKindOfClass:C27GlassView.class] ||
            [v isKindOfClass:UILabel.class] || [v isKindOfClass:UIImageView.class]) continue;
        if ([seen containsObject:v]) {
            C27OptionColorLease *known=objc_getAssociatedObject(v,&c27OptionColorKey);
            if (known.owner==owner) [current addObject:v];
            continue;
        }
        if ((C27GlassIs(v,"CCUILabeledRoundButton") || C27GlassIs(v,"CCUIRoundButton")) &&
            C27BindExpandedRound(v,owner,root,scope,seen,current)) continue;
        if (C27GlassSliderView(v) || C27GlassIs(v,"MRUContinuousSliderView")) {
            if (C27GlassIs(owner,"C27BrightnessView") && v!=C27GlassIvar(owner,"_slider") &&
                C27ExpandedOption(owner,v)) {
                C27SliderTrack(v,scope,seen);
                C27SliderSelection *s=objc_getAssociatedObject(v,&c27SliderSelectionKey);
                C27GlassBinding *track=s.binding;
                if (track && track.sliderOwner==v) {
                    track.expandedOptionOwner=owner;
                    track.glass.glassBackdropSuspended=NO;
                } else if (C27OptionCapsuleSlider(v)) {
                    C27OptionPlate(v,owner,root,scope,NO,seen,current);
                }
                continue;
            }
            C27SliderTrack(v,scope,seen); continue; // never walk fill/glyphs
        }
        C27OptionColorLease *lease=objc_getAssociatedObject(v,&c27OptionColorKey);
        BOOL extraShape=C27ExpandedOptionShape(v) && C27ExpandedOption(owner,v);
        if (C27GlassIsMaterial(v)) {
            if (lease || extraShape || C27OptionRound(v) || C27OptionCapsuleSlider(v)) {
                C27OptionPlate(v,owner,root,scope,YES,seen,current);
                if ([current containsObject:v]) continue;
            }
        } else if ((C27OptionCapsuleSlider(v) || extraShape) && (C27SliderDarkBase(v) || (lease && lease.saved))) {
            C27OptionPlate(v,owner,root,scope,NO,seen,current);
            if ([current containsObject:v]) continue;
        } else if ([v isKindOfClass:UIControl.class]) {
            C27OptionPlate(v,owner,root,scope,NO,seen,current);
            if ([current containsObject:v]) continue;
            const char *bgNames[]={
                "_backgroundView", "_normalStateBackgroundView",
                "_normalBackground", "_backgroundMaterialView"
            };
            SEL bgSels[]={
                sel_registerName("backgroundView"),
                sel_registerName("normalStateBackgroundView")
            };
            BOOL boundChild=NO;
            for (NSUInteger i=0;i<2 && !boundChild;i++) {
                id bg=C27FiveObject(v,bgSels[i]);
                if ([bg isKindOfClass:UIView.class] && [bg isDescendantOfView:v]) {
                    C27OptionPlate(bg,owner,root,scope,C27GlassIsMaterial(bg),seen,current);
                    boundChild=[current containsObject:bg];
                }
            }
            for (NSUInteger i=0;i<4 && !boundChild;i++) {
                id bg=C27GlassIvar(v,bgNames[i]);
                if ([bg isKindOfClass:UIView.class] && [bg isDescendantOfView:v]) {
                    C27OptionPlate(bg,owner,root,scope,C27GlassIsMaterial(bg),seen,current);
                    boundChild=[current containsObject:bg];
                }
            }
            if (boundChild) continue;
        }
        NSArray<UIView *> *subs=v.subviews;
        if (subs.count) for (UIView *child in [subs copy]) [todo addObject:child];
    }
}
static void C27GlassVisitBrightnessOptions(UIView *owner,UIView *scope,NSMutableSet<UIView *> *seen) {
    if (!C27GlassIs(owner,"C27BrightnessView") && !C27GlassIs(owner,"C27VolumeView") &&
        !C27GlassIs(owner,"C27ButtonModuleView")) return;
    C27OptionRegistry *registry=objc_getAssociatedObject(owner,&c27OptionRegistryKey);
    NSHashTable<UIView *> *previous=registry.anchors;
    // viewIfLoaded must not create controllers, trigger privacy prompts or start recording.
    // _C27SetSliderBackgroundShown attaches _holder / _background.view directly under
    // shellRoot (owner.superview.superview) while expanded, so accept both owner and shellRoot.
    UIView *shellRoot=C27GlassIvar(C27FiveLiveShell(),"_root");
    const char *names[]={"_background","_vc"};
    UIView *loadedContents[2]={nil,nil};
    for (NSUInteger i=0;i<2;i++) {
        UIViewController *vc=C27GlassIvar(owner,names[i]);
        if (![vc isKindOfClass:UIViewController.class]) continue;
        UIView *content=vc.viewIfLoaded;
        if (content && ([content isDescendantOfView:owner] ||
            (shellRoot && [content isDescendantOfView:shellRoot] && !content.hidden && content.alpha>0.01)))
            loadedContents[i]=content;
    }
    UIView *holder=C27GlassIvar(owner,"_holder");
    BOOL hasHolder=C27GlassIs(holder,"C27BackgroundHolder") &&
        ([holder isDescendantOfView:owner] ||
         (shellRoot && [holder isDescendantOfView:shellRoot] && !holder.hidden && holder.alpha>0.01));
    BOOL brightness=C27GlassIs(owner,"C27BrightnessView");
    if (!brightness && !previous.count && !loadedContents[0] && !loadedContents[1] && !hasHolder) return;
    NSMutableSet<UIView *> *current=[NSMutableSet set];
    if (brightness && loadedContents[0] && C27ExpandedOption(owner,loadedContents[0])) {
        // DisplayModule is already loaded; take the named buttons before any
        // optional siblings. Do not ask a controller to load its view.
        id background=C27GlassIvar(owner,"_background");
        const char *names[]={"styleModeButton","nightShiftButton","trueToneButton"};
        for (NSUInteger i=0;i<3;i++) {
            UIViewController *vc=C27FiveObject(background,sel_registerName(names[i]));
            if (![vc isKindOfClass:UIViewController.class] || !vc.viewIfLoaded) continue;
            UIView *node=C27FiveObject(vc,sel_registerName("buttonContainer"));
            if (C27SliderWithin(node,loadedContents[0]))
                C27BindExpandedRound(node,owner,loadedContents[0],loadedContents[0],seen,current);
        }
    }
    // The holder may contain the controller, and both may be direct siblings
    // of the primary rail. Walk only the outermost of these *local* roots once.
    UIView *roots[]={loadedContents[0],loadedContents[1],hasHolder ? holder : nil};
    for (NSUInteger i=0;i<3;i++) {
        UIView *content=roots[i];
        if (!content) continue;
        BOOL nested=NO;
        for (NSUInteger k=0;k<3;k++) {
            if (k==i || !roots[k]) continue;
            if (content==roots[k] ? k<i : [content isDescendantOfView:roots[k]]) { nested=YES; break; }
        }
        if (nested) continue;
        UIView *effScope=[content isDescendantOfView:scope] ? scope : content;
        C27GlassWalkOptions(content,owner,effScope,seen,current);
    }
    if (brightness) {
        UIView *primary=C27GlassIvar(owner,"_slider");
        for (UIView *sub in [owner.subviews copy]) {
            if (sub==primary || [sub isKindOfClass:C27GlassView.class] || [seen containsObject:sub]) continue;
            if (sub==roots[0] || sub==roots[1] || sub==roots[2]) continue;
            C27GlassWalkOptions(sub,owner,[sub isDescendantOfView:scope] ? scope : owner,seen,current);
        }
    }
    // The host intentionally retains unseen attached bindings during reparenting.
    // Reconcile OUR previous local anchors explicitly, including replaced/unloaded
    // controllers, removed background children and budget/pruning exclusions.
    for (UIView *v in previous.allObjects) if (![current containsObject:v]) {
        C27OptionColorLease *lease=objc_getAssociatedObject(v,&c27OptionColorKey);
        if (!lease || lease.owner!=owner) continue;
        BOOL material=lease.material;
        C27OptionRelease(lease);
        if (material) [seen addObject:v];
    }
    if (!registry) {
        registry=[C27OptionRegistry new];
        objc_setAssociatedObject(owner,&c27OptionRegistryKey,registry,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    registry.anchors=[NSHashTable weakObjectsHashTable];
    for (UIView *v in current) [registry.anchors addObject:v];
}
