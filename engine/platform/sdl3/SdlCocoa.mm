// macOS-specific parts of the SDL3 platform backend: integrated title bar
// (content under a transparent title bar with repositioned window buttons)
// and the native menu bar. Compiled with ARC.

#include "SdlCocoa.h"

#include "ayana/core/Log.h"

#include <SDL3/SDL.h>

#import <AppKit/AppKit.h>
#import <objc/runtime.h>

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

using ayana::platform::AppMenuInfo;
using ayana::platform::MenuItem;
using ayana::platform::RectF;

namespace {

NSWindow* nsWindow(SDL_Window* window) {
    SDL_PropertiesID props = SDL_GetWindowProperties(window);
    return (__bridge NSWindow*)SDL_GetPointerProperty(props, SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr);
}

// --- Integrated title bar ------------------------------------------------------------

struct TitleBarState {
    CGFloat height = 52.0;
    CGFloat buttonsLeft = 13.0;   // x of the close button (its center at 20 pt, mockup "Compact top bar" A)
    CGFloat buttonSpacing = 20.0; // distance between button origins
    RectF drag;
    std::vector<RectF> interactive;
    std::vector<id> observers;
};

std::unordered_map<void*, TitleBarState>& titleBars() {
    static std::unordered_map<void*, TitleBarState> map;
    return map;
}

TitleBarState* stateFor(NSWindow* w) {
    auto it = titleBars().find((__bridge void*)w);
    return it == titleBars().end() ? nullptr : &it->second;
}

bool isFullscreen(NSWindow* w) { return (w.styleMask & NSWindowStyleMaskFullScreen) != 0; }

// Centers the traffic-light buttons vertically in our title row (the same
// technique Electron uses for `trafficLightPosition`).
void layoutWindowButtons(NSWindow* w) {
    TitleBarState* st = stateFor(w);
    if (!st || isFullscreen(w)) return;
    NSButton* close = [w standardWindowButton:NSWindowCloseButton];
    NSButton* mini = [w standardWindowButton:NSWindowMiniaturizeButton];
    NSButton* zoom = [w standardWindowButton:NSWindowZoomButton];
    if (!close || !mini || !zoom) return;
    NSView* container = close.superview.superview; // NSTitlebarContainerView
    if (!container) return;
    NSRect cf = container.frame;
    cf.size.height = st->height;
    cf.origin.y = w.frame.size.height - st->height;
    container.frame = cf;
    NSArray<NSButton*>* buttons = @[ close, mini, zoom ];
    for (NSUInteger i = 0; i < buttons.count; ++i) {
        NSButton* b = buttons[i];
        NSPoint origin;
        origin.x = st->buttonsLeft + static_cast<CGFloat>(i) * st->buttonSpacing;
        origin.y = (st->height - b.frame.size.height) * 0.5;
        [b setFrameOrigin:origin];
    }
}

void applyTitleBarStyle(NSWindow* w) {
    w.styleMask |= NSWindowStyleMaskFullSizeContentView;
    w.titlebarAppearsTransparent = YES;
    w.titleVisibility = NSWindowTitleHidden;
}

bool contains(const RectF& r, CGFloat x, CGFloat y) {
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

bool overWindowButtons(NSWindow* w, NSPoint locInWindow) {
    for (NSWindowButton kind : {NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton}) {
        NSButton* b = [w standardWindowButton:kind];
        if (!b || b.hidden) continue;
        const NSRect r = [b convertRect:b.bounds toView:nil]; // window coords
        if (NSPointInRect(locInWindow, NSInsetRect(r, -4.0, -4.0))) return true;
    }
    return false;
}

void titleBarDoubleClick(NSWindow* w) {
    NSString* action = [[NSUserDefaults standardUserDefaults] stringForKey:@"AppleActionOnDoubleClick"];
    if ([action isEqualToString:@"Minimize"]) [w performMiniaturize:nil];
    else if (![action isEqualToString:@"None"]) [w performZoom:nil];
}

// AppKit consumes mouse events in the title-bar band of a full-size-content
// window before they reach the content view. For our title row, route them
// ourselves: controls get the events, empty space drags/zooms the window,
// and the traffic-light buttons keep their native behavior.
void installTitleBarEventRouting(NSWindow* window) {
    static bool installed = false;
    if (installed) return;
    installed = true;
    Class cls = object_getClass(window);
    Method m = class_getInstanceMethod(cls, @selector(sendEvent:));
    using SendEventFn = void (*)(id, SEL, NSEvent*);
    auto original = reinterpret_cast<SendEventFn>(method_getImplementation(m));
    static bool routingToContent = false; // a press inside a control is in progress
    IMP imp = imp_implementationWithBlock(^(NSWindow* self, NSEvent* event) {
      TitleBarState* st = stateFor(self);
      const NSEventType type = event.type;
      const bool isMouse = type == NSEventTypeLeftMouseDown || type == NSEventTypeLeftMouseUp ||
                           type == NSEventTypeLeftMouseDragged || type == NSEventTypeRightMouseDown ||
                           type == NSEventTypeRightMouseUp || type == NSEventTypeMouseMoved;
      if (!st || !isMouse || isFullscreen(self) || event.window != self) {
          original(self, @selector(sendEvent:), event);
          return;
      }
      NSView* content = self.contentView;
      const NSPoint loc = event.locationInWindow;
      const CGFloat x = loc.x;
      const CGFloat y = content.bounds.size.height - loc.y; // top-left origin
      const bool inRow = y >= 0 && y < st->height;
      const bool overButtons = overWindowButtons(self, loc);

      // Finish a press that started on one of our controls, wherever it ends.
      if (routingToContent && (type == NSEventTypeLeftMouseDragged || type == NSEventTypeLeftMouseUp)) {
          if (type == NSEventTypeLeftMouseUp) {
              routingToContent = false;
              [content mouseUp:event];
          } else {
              [content mouseDragged:event];
          }
          return;
      }
      if (!inRow || overButtons) {
          original(self, @selector(sendEvent:), event);
          return;
      }
      bool interactive = false;
      for (const RectF& r : st->interactive)
          if (contains(r, x, y)) interactive = true;
      const bool draggable = contains(st->drag, x, y) && !interactive;

      switch (type) {
      case NSEventTypeLeftMouseDown:
          if (draggable) {
              if (event.clickCount == 2) titleBarDoubleClick(self);
              else [self performWindowDragWithEvent:event];
          } else {
              routingToContent = true;
              [content mouseDown:event];
          }
          return;
      case NSEventTypeRightMouseDown: [content rightMouseDown:event]; return;
      case NSEventTypeRightMouseUp: [content rightMouseUp:event]; return;
      case NSEventTypeMouseMoved: [content mouseMoved:event]; return;
      default: original(self, @selector(sendEvent:), event); return;
      }
    });
    class_replaceMethod(cls, @selector(sendEvent:), imp, method_getTypeEncoding(m));
}

// --- Menus -------------------------------------------------------------------------------

std::vector<std::unique_ptr<MenuItem>>& menuStorage() {
    static std::vector<std::unique_ptr<MenuItem>> items;
    return items;
}

} // namespace

@interface AyanaMenuTarget : NSObject <NSMenuItemValidation>
@end

@implementation AyanaMenuTarget
- (MenuItem*)itemFor:(NSMenuItem*)menuItem {
    const auto index = static_cast<std::size_t>(menuItem.tag);
    auto& store = menuStorage();
    return index < store.size() ? store[index].get() : nullptr;
}
- (void)invoke:(NSMenuItem*)sender {
    if (MenuItem* item = [self itemFor:sender]; item && item->action) item->action();
}
- (BOOL)validateMenuItem:(NSMenuItem*)menuItem {
    MenuItem* item = [self itemFor:menuItem];
    if (!item) return NO;
    menuItem.state = item->isChecked() ? NSControlStateValueOn : NSControlStateValueOff;
    return item->isEnabled() ? YES : NO;
}
@end

namespace {

AyanaMenuTarget* menuTarget() {
    static AyanaMenuTarget* target = [[AyanaMenuTarget alloc] init];
    return target;
}

NSString* ns(const std::string& s) { return [NSString stringWithUTF8String:s.c_str()]; }

// Parses "Mod+Shift+N" into an AppKit key equivalent and modifier mask.
void applyShortcut(NSMenuItem* item, const std::string& shortcut) {
    if (shortcut.empty()) return;
    NSEventModifierFlags mods = 0;
    std::string key;
    std::size_t start = 0;
    while (start <= shortcut.size()) {
        const std::size_t plus = shortcut.find('+', start + 1); // allow "+" as a key at the end
        const std::string tok = shortcut.substr(start, plus == std::string::npos ? std::string::npos : plus - start);
        if (plus == std::string::npos) {
            key = tok;
            break;
        }
        if (tok == "Mod" || tok == "Cmd") mods |= NSEventModifierFlagCommand;
        else if (tok == "Ctrl") mods |= NSEventModifierFlagControl;
        else if (tok == "Alt") mods |= NSEventModifierFlagOption;
        else if (tok == "Shift") mods |= NSEventModifierFlagShift;
        start = plus + 1;
    }
    NSString* equivalent = nil;
    if (key.size() == 1) {
        equivalent = [ns(key) lowercaseString];
    } else if (key == "Del") {
        unichar c = NSDeleteCharacter;
        equivalent = [NSString stringWithCharacters:&c length:1];
    } else if (key == "Enter") {
        equivalent = @"\r";
    } else if (key == "Space") {
        equivalent = @" ";
    } else if (const unichar arrow = key == "Up"         ? NSUpArrowFunctionKey
                                     : key == "Down"     ? NSDownArrowFunctionKey
                                     : key == "Left"     ? NSLeftArrowFunctionKey
                                     : key == "Right"    ? NSRightArrowFunctionKey
                                     : key == "Home"     ? NSHomeFunctionKey
                                     : key == "End"      ? NSEndFunctionKey
                                     : key == "PageUp"   ? NSPageUpFunctionKey
                                     : key == "PageDown" ? NSPageDownFunctionKey
                                                         : 0) {
        equivalent = [NSString stringWithCharacters:&arrow length:1];
    } else if (key.size() >= 2 && key[0] == 'F') {
        const int n = std::atoi(key.c_str() + 1);
        if (n >= 1 && n <= 12) {
            unichar c = static_cast<unichar>(NSF1FunctionKey + (n - 1));
            equivalent = [NSString stringWithCharacters:&c length:1];
        }
    }
    if (!equivalent) return;
    item.keyEquivalent = equivalent;
    item.keyEquivalentModifierMask = mods;
}

NSMenu* buildMenu(const std::string& title, const std::vector<MenuItem>& items) {
    NSMenu* menu = [[NSMenu alloc] initWithTitle:ns(title)];
    menu.autoenablesItems = YES; // validateMenuItem: drives enabled/checked
    for (const MenuItem& src : items) {
        if (src.separator) {
            [menu addItem:[NSMenuItem separatorItem]];
            continue;
        }
        auto& store = menuStorage();
        store.push_back(std::make_unique<MenuItem>(src));
        const auto index = static_cast<NSInteger>(store.size() - 1);
        NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:ns(src.label) action:@selector(invoke:) keyEquivalent:@""];
        item.target = menuTarget();
        item.tag = index;
        applyShortcut(item, src.shortcut);
        if (!src.children.empty()) item.submenu = buildMenu(src.label, src.children);
        [menu addItem:item];
    }
    return menu;
}

NSMenuItem* standardItem(NSString* title, SEL action, NSString* key, NSEventModifierFlags mods) {
    NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:title action:action keyEquivalent:key];
    item.keyEquivalentModifierMask = mods;
    return item; // target nil: first responder / NSApp
}

} // namespace

namespace ayana::platform::cocoa {

bool enableIntegratedTitleBar(SDL_Window* window, float height) {
    NSWindow* w = nsWindow(window);
    if (!w) return false;
    TitleBarState& st = titleBars()[(__bridge void*)w];
    st.height = height;
    applyTitleBarStyle(w);
    installTitleBarEventRouting(w);
    layoutWindowButtons(w);

    // AppKit re-lays out the title bar on resize and fullscreen changes; SDL
    // may also reset the style mask when leaving fullscreen.
    NSNotificationCenter* nc = [NSNotificationCenter defaultCenter];
    for (NSNotificationName name in @[
             NSWindowDidResizeNotification, NSWindowDidEndLiveResizeNotification,
             NSWindowDidExitFullScreenNotification, NSWindowDidBecomeKeyNotification
         ]) {
        id obs = [nc addObserverForName:name
                                 object:w
                                  queue:nil
                             usingBlock:^(NSNotification*) {
                               if (!isFullscreen(w)) applyTitleBarStyle(w);
                               layoutWindowButtons(w);
                             }];
        st.observers.push_back(obs);
    }
    return true;
}

void disableIntegratedTitleBar(SDL_Window* window) {
    NSWindow* w = nsWindow(window);
    if (!w) return;
    if (TitleBarState* st = stateFor(w)) {
        for (id obs : st->observers) [[NSNotificationCenter defaultCenter] removeObserver:obs];
        titleBars().erase((__bridge void*)w);
    }
}

float titleBarLeftInset(SDL_Window* window) {
    NSWindow* w = nsWindow(window);
    TitleBarState* st = w ? stateFor(w) : nullptr;
    if (!st || isFullscreen(w)) return 0.0f;
    // 30 points after the last button shown (the zoom button is hidden in a window that can't be resized).
    NSButton* zoom = [w standardWindowButton:NSWindowZoomButton];
    const bool zoomShown = zoom && !zoom.isHidden;
    const CGFloat lastRight = st->buttonsLeft + (zoomShown ? 2.0 : 1.0) * st->buttonSpacing + (zoom ? zoom.frame.size.width : 14.0);
    return static_cast<float>(lastRight + 30.0);
}

void setDragRegion(SDL_Window* window, const RectF& drag, const std::vector<RectF>& interactive) {
    NSWindow* w = nsWindow(window);
    if (TitleBarState* st = w ? stateFor(w) : nullptr) {
        st->drag = drag;
        st->interactive = interactive;
        // Layout can be reset by AppKit at any time (e.g. appearance changes).
        layoutWindowButtons(w);
    }
}

bool snapshotChrome(SDL_Window* window, const std::string& path) {
    @autoreleasepool {
        NSWindow* w = nsWindow(window);
        NSView* frameView = w.contentView.superview;
        if (!frameView) return false;
        NSBitmapImageRep* rep = [frameView bitmapImageRepForCachingDisplayInRect:frameView.bounds];
        [frameView cacheDisplayInRect:frameView.bounds toBitmapImageRep:rep];
        NSData* png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        return [png writeToFile:ns(path) atomically:YES];
    }
}

void joinFullscreen(SDL_Window* window) {
    if (NSWindow* w = nsWindow(window)) w.collectionBehavior |= NSWindowCollectionBehaviorFullScreenAuxiliary;
}

bool reduceMotion() { return [[NSWorkspace sharedWorkspace] accessibilityDisplayShouldReduceMotion]; }

// AppKit has no public query for it: a titled window's corners are 16 pt from macOS 26 on (measured), 10 pt before.
float windowCornerRadius(SDL_Window* window) {
    NSWindow* w = nsWindow(window);
    if (!w || (w.styleMask & NSWindowStyleMaskFullScreen) != 0) return 0.0f;
    return [[NSProcessInfo processInfo] isOperatingSystemAtLeastVersion:{26, 0, 0}] ? 16.0f : 10.0f;
}

// The green zoom button does nothing in a window that can't be resized (the Project Hub), so it's hidden there.
static void syncZoomButton(NSWindow* w) {
    NSButton* close = [w standardWindowButton:NSWindowCloseButton];
    if (NSButton* zoom = [w standardWindowButton:NSWindowZoomButton])
        zoom.hidden = (close && close.hidden) || (w.styleMask & NSWindowStyleMaskResizable) == 0;
}

void setWindowButtonsHidden(SDL_Window* window, bool hidden) {
    NSWindow* w = nsWindow(window);
    if (!w) return;
    for (NSWindowButton kind : {NSWindowCloseButton, NSWindowMiniaturizeButton})
        if (NSButton* b = [w standardWindowButton:kind]) b.hidden = hidden;
    syncZoomButton(w);
}

void syncZoomButton(SDL_Window* window) {
    if (NSWindow* w = nsWindow(window)) syncZoomButton(w);
}

static TrackpadScroll g_scroll;

static void noteScroll(NSEvent* e) {
    // A wheel has no phases; a movement that goes on after the fingers has one of its own.
    g_scroll.trackpad = e.hasPreciseScrollingDeltas && (e.phase != NSEventPhaseNone || e.momentumPhase != NSEventPhaseNone);
    if (g_scroll.trackpad && (e.phase & (NSEventPhaseBegan | NSEventPhaseMayBegin))) g_scroll.began = true;
}

void watchScrolling() {
    static id monitor = nil;
    if (monitor) return;
    monitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskScrollWheel
                                                    handler:^NSEvent*(NSEvent* e) {
                                                      noteScroll(e);
                                                      return e;
                                                    }];
}

TrackpadScroll takeScroll() {
    const TrackpadScroll s = g_scroll;
    g_scroll.began = false;
    return s;
}

void postTrackpadScroll(SDL_Window* window, float dx, float dy) {
    NSWindow* w = nsWindow(window);
    if (!w) return;
    CGEventRef made = CGEventCreateScrollWheelEvent(nullptr, kCGScrollEventUnitPixel, 2, static_cast<int32_t>(dy), static_cast<int32_t>(dx));
    if (!made) return;
    CGEventSetIntegerValueField(made, kCGScrollWheelEventIsContinuous, 1);
    CGEventSetIntegerValueField(made, kCGScrollWheelEventScrollPhase, kCGScrollPhaseBegan);
    if (NSEvent* e = [NSEvent eventWithCGEvent:made]) { // posted to the app it would have no window, and reach nobody
        noteScroll(e);
        [w.contentView scrollWheel:e];
    }
    CFRelease(made);
}

void postMouse(SDL_Window* window, int phase, float x, float y) {
    NSWindow* w = nsWindow(window);
    if (!w) return;
    static const NSEventType types[] = {NSEventTypeMouseMoved, NSEventTypeLeftMouseDown, NSEventTypeLeftMouseDragged,
                                        NSEventTypeLeftMouseUp};
    const NSEventType type = types[phase & 3];
    const NSPoint loc = NSMakePoint(x, w.contentView.bounds.size.height - y);
    NSEvent* e = [NSEvent mouseEventWithType:type
                                    location:loc
                               modifierFlags:0
                                   timestamp:[NSProcessInfo processInfo].systemUptime
                                windowNumber:w.windowNumber
                                     context:nil
                                 eventNumber:0
                                  clickCount:1
                                    pressure:(type == NSEventTypeLeftMouseDown || type == NSEventTypeLeftMouseDragged) ? 1.0f : 0.0f];
    [NSApp postEvent:e atStart:NO];
}

bool revealInFinder(const std::string& path) {
    @autoreleasepool {
        NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path.c_str()]];
        if (!url) return false;
        [[NSWorkspace sharedWorkspace] activateFileViewerSelectingURLs:@[ url ]];
        return true;
    }
}

bool moveToTrash(const std::string& path) {
    @autoreleasepool {
        NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path.c_str()]];
        NSError* error = nil;
        return url && [[NSFileManager defaultManager] trashItemAtURL:url resultingItemURL:nil error:&error];
    }
}

bool setMenuBar(const std::vector<MenuItem>& menus, const AppMenuInfo& app) {
    @autoreleasepool {
        menuStorage().clear();
        NSMenu* bar = [[NSMenu alloc] initWithTitle:@"MainMenu"];
        NSString* appName = ns(app.appName);

        // Application menu (its title is replaced by the bundle name in the bar).
        std::vector<MenuItem> appItems;
        if (app.about) {
            MenuItem about;
            about.label = "About " + app.appName;
            about.action = app.about;
            appItems.push_back(about);
            appItems.push_back(MenuItem::separatorItem());
        }
        if (app.preferences) {
            MenuItem prefs;
            prefs.label = "Settings...";
            prefs.shortcut = "Mod+,";
            prefs.action = app.preferences;
            appItems.push_back(prefs);
            appItems.push_back(MenuItem::separatorItem());
        }
        NSMenu* appMenu = buildMenu(app.appName, appItems);
        NSMenuItem* services = [[NSMenuItem alloc] initWithTitle:@"Services" action:nil keyEquivalent:@""];
        services.submenu = [[NSMenu alloc] initWithTitle:@"Services"];
        NSApp.servicesMenu = services.submenu;
        [appMenu addItem:services];
        [appMenu addItem:[NSMenuItem separatorItem]];
        [appMenu addItem:standardItem([@"Hide " stringByAppendingString:appName], @selector(hide:), @"h",
                                      NSEventModifierFlagCommand)];
        [appMenu addItem:standardItem(@"Hide Others", @selector(hideOtherApplications:), @"h",
                                      NSEventModifierFlagCommand | NSEventModifierFlagOption)];
        [appMenu addItem:standardItem(@"Show All", @selector(unhideAllApplications:), @"", 0)];
        [appMenu addItem:[NSMenuItem separatorItem]];
        [appMenu addItem:standardItem([@"Quit " stringByAppendingString:appName], @selector(terminate:), @"q",
                                      NSEventModifierFlagCommand)];
        NSMenuItem* appItem = [[NSMenuItem alloc] initWithTitle:appName action:nil keyEquivalent:@""];
        appItem.submenu = appMenu;
        [bar addItem:appItem];

        for (const MenuItem& top : menus) {
            NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:ns(top.label) action:nil keyEquivalent:@""];
            NSMenu* sub = buildMenu(top.label, top.children);
            if (top.label == "Window") {
                // Standard window commands first; AppKit appends the window list.
                [sub insertItem:[NSMenuItem separatorItem] atIndex:0];
                [sub insertItem:standardItem(@"Zoom", @selector(performZoom:), @"", 0) atIndex:0];
                [sub insertItem:standardItem(@"Minimize", @selector(performMiniaturize:), @"m",
                                             NSEventModifierFlagCommand)
                        atIndex:0];
                NSApp.windowsMenu = sub;
            }
            if (top.label == "Help") NSApp.helpMenu = sub;
            item.submenu = sub;
            [bar addItem:item];
        }
        NSApp.mainMenu = bar;

        // Log the structure once (handy when checking menus without a screen recorder).
        std::string summary;
        for (NSMenuItem* top in bar.itemArray) {
            summary += std::string(top.title.UTF8String) + "(" + std::to_string(top.submenu.numberOfItems) + ") ";
        }
        ayana::log::debug("Native menu bar: {}", summary);
        return true;
    }
}

} // namespace ayana::platform::cocoa
