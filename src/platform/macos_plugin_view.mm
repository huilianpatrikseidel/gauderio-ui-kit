#if defined(__APPLE__)

#include "embedded_host_platform.hpp"
#include "guik/core/application.hpp"
#include "guik/core/events.hpp"
#include "guik/platform/plugin_view.hpp"

#import <Cocoa/Cocoa.h>
#include <SDL3/SDL_scancode.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>

#if __has_feature(objc_arc)
#define GUIK_OBJC_RETAIN(obj) (obj)
#define GUIK_OBJC_RELEASE(obj) do { (obj) = nil; } while (0)
#define GUIK_OBJC_BRIDGE(type, ptr) ((__bridge type)(ptr))
#define GUIK_OBJC_BRIDGE_VOID(obj) ((__bridge void*)(obj))
#else
#define GUIK_OBJC_RETAIN(obj) [(obj) retain]
#define GUIK_OBJC_RELEASE(obj) do { [(obj) release]; (obj) = nil; } while (0)
#define GUIK_OBJC_BRIDGE(type, ptr) ((type)(ptr))
#define GUIK_OBJC_BRIDGE_VOID(obj) ((void*)(obj))
#endif

namespace gauderio::ui::detail {

namespace {

float queryCocoaDpiScale(NSView* view) noexcept {
    if (view && view.window && view.window.backingScaleFactor > 0.0) {
        return static_cast<float>(view.window.backingScaleFactor);
    }
    if ([NSScreen mainScreen] && [NSScreen mainScreen].backingScaleFactor > 0.0) {
        return static_cast<float>([NSScreen mainScreen].backingScaleFactor);
    }
    return 1.0f;
}

KeyMod queryCocoaKeyMods(NSEventModifierFlags flags) noexcept {
    KeyMod mods = KeyMod::None;
    if ((flags & NSEventModifierFlagShift) != 0) mods = mods | KeyMod::Shift;
    if ((flags & NSEventModifierFlagControl) != 0) mods = mods | KeyMod::Ctrl;
    if ((flags & NSEventModifierFlagOption) != 0) mods = mods | KeyMod::Alt;
    if ((flags & NSEventModifierFlagCommand) != 0) mods = mods | KeyMod::Super;
    return mods;
}

uint32_t cocoaKeyToSdlScancode(unsigned short macKeyCode, NSString* charsIgnoringMods) noexcept {
    switch (macKeyCode) {
        case 0x24: return SDL_SCANCODE_RETURN;
        case 0x4C: return SDL_SCANCODE_RETURN; // Keypad Enter
        case 0x30: return SDL_SCANCODE_TAB;
        case 0x31: return SDL_SCANCODE_SPACE;
        case 0x33: return SDL_SCANCODE_BACKSPACE;
        case 0x35: return SDL_SCANCODE_ESCAPE;
        case 0x73: return SDL_SCANCODE_HOME;
        case 0x74: return SDL_SCANCODE_PAGEUP;
        case 0x75: return SDL_SCANCODE_DELETE;
        case 0x77: return SDL_SCANCODE_END;
        case 0x79: return SDL_SCANCODE_PAGEDOWN;
        case 0x7B: return SDL_SCANCODE_LEFT;
        case 0x7C: return SDL_SCANCODE_RIGHT;
        case 0x7D: return SDL_SCANCODE_DOWN;
        case 0x7E: return SDL_SCANCODE_UP;
        case 0x7A: return SDL_SCANCODE_F1;
        case 0x78: return SDL_SCANCODE_F2;
        case 0x63: return SDL_SCANCODE_F3;
        case 0x76: return SDL_SCANCODE_F4;
        case 0x60: return SDL_SCANCODE_F5;
        case 0x61: return SDL_SCANCODE_F6;
        case 0x62: return SDL_SCANCODE_F7;
        case 0x64: return SDL_SCANCODE_F8;
        case 0x65: return SDL_SCANCODE_F9;
        case 0x6D: return SDL_SCANCODE_F10;
        case 0x67: return SDL_SCANCODE_F11;
        case 0x6F: return SDL_SCANCODE_F12;
        default: break;
    }
    if (charsIgnoringMods && charsIgnoringMods.length > 0) {
        const unichar ch = [charsIgnoringMods characterAtIndex:0];
        if (ch >= 'a' && ch <= 'z') return static_cast<uint32_t>(SDL_SCANCODE_A + (ch - 'a'));
        if (ch >= 'A' && ch <= 'Z') return static_cast<uint32_t>(SDL_SCANCODE_A + (ch - 'A'));
        if (ch >= '1' && ch <= '9') return static_cast<uint32_t>(SDL_SCANCODE_1 + (ch - '1'));
        if (ch == '0') return SDL_SCANCODE_0;
    }
    return 0;
}

struct MacCocoaState;

} // namespace
} // namespace gauderio::ui::detail

@interface GuikEmbeddedHostNSView : NSView {
@public
    void* statePtr;
    NSTrackingArea* trackingArea;
}
- (instancetype)initWithFrame:(NSRect)frame state:(void*)state;
@end

namespace gauderio::ui::detail {
namespace {

struct MacCocoaState {
    EmbeddedPluginHostBridge* owner{nullptr};
    ApplicationContext* ctx{nullptr};
    GuikEmbeddedHostNSView* child_view{nil};
    NSTimer* host_timer{nil};
    float dpi_scale{1.0f};
    bool has_last_pos{false};
    Vec2F last_pos{};
    std::chrono::steady_clock::time_point last_tick{};
    bool has_tick_time{false};

    void renderNowIfDirty() const {
        if (owner && owner->embeddedWindow() && owner->embeddedWindow()->needsRepaint() && ctx) {
            ctx->pumpOnce(0.0f);
        }
    }

    void onHostTimer() {
        if (!owner) return;
        const auto now = std::chrono::steady_clock::now();
        float dt_ms = 16.0f;
        if (has_tick_time) {
            dt_ms = std::clamp(
                std::chrono::duration<float, std::milli>(now - last_tick).count(),
                0.0f, 50.0f);
        }
        last_tick = now;
        has_tick_time = true;
        owner->tickFromHostTimer(dt_ms);
    }

    void dispatchPointer(PointerEventKind kind, PointerButton btn, NSEvent* ev) {
        Window* win = owner ? owner->embeddedWindow() : nullptr;
        if (!win || !child_view) return;

        if (kind == PointerEventKind::Leave) {
            has_last_pos = false;
            PointerEvent pe{};
            pe.kind = PointerEventKind::Leave;
            pe.pos = {-10000.0f, -10000.0f};
            win->eventRouter().dispatchPointer(win->rootWidget(), pe);
            win->requestRepaint();
            renderNowIfDirty();
            return;
        }

        const NSPoint pt = [child_view convertPoint:[ev locationInWindow] fromView:nil];
        const Vec2F pos{static_cast<float>(pt.x), static_cast<float>(pt.y)};
        PointerEvent pe{};
        pe.kind = kind;
        pe.button = btn;
        pe.click_count = (kind == PointerEventKind::Down)
                             ? static_cast<uint8_t>(std::max<NSInteger>(1, [ev clickCount]))
                             : 1;
        pe.pos = pos;
        if (has_last_pos && kind == PointerEventKind::Move) {
            pe.delta = {pos.x - last_pos.x, pos.y - last_pos.y};
        }
        last_pos = pos;
        has_last_pos = true;
        pe.mods = queryCocoaKeyMods([ev modifierFlags]);
        win->eventRouter().dispatchPointer(win->rootWidget(), pe);
        win->requestRepaint();
        renderNowIfDirty();
    }
};

} // namespace
} // namespace gauderio::ui::detail

@implementation GuikEmbeddedHostNSView

- (instancetype)initWithFrame:(NSRect)frame state:(void*)state {
    self = [super initWithFrame:frame];
    if (self) {
        self->statePtr = state;
        self->trackingArea = nil;
        self.wantsLayer = YES;
        self.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    }
    return self;
}

- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)wantsUpdateLayer { return YES; }

- (void)dealloc {
    if (self->trackingArea) {
        [self removeTrackingArea:self->trackingArea];
        GUIK_OBJC_RELEASE(self->trackingArea);
    }
#if !__has_feature(objc_arc)
    [super dealloc];
#endif
}

- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    if (self->trackingArea) {
        [self removeTrackingArea:self->trackingArea];
        GUIK_OBJC_RELEASE(self->trackingArea);
    }
    self->trackingArea = [[NSTrackingArea alloc]
        initWithRect:self.bounds
             options:(NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited |
                      NSTrackingActiveAlways | NSTrackingInVisibleRect)
               owner:self
            userInfo:nil];
    [self addTrackingArea:self->trackingArea];
}

- (void)syncResizeAndBackingScale {
    auto* st = static_cast<gauderio::ui::detail::MacCocoaState*>(self->statePtr);
    if (!st || !st->owner || !st->owner->embeddedWindow()) return;
    const float newDpi = gauderio::ui::detail::queryCocoaDpiScale(self);
    st->dpi_scale = newDpi;
    const NSSize sz = self.bounds.size;
    const int32_t logW = std::max<int32_t>(1, static_cast<int32_t>(std::lround(sz.width)));
    const int32_t logH = std::max<int32_t>(1, static_cast<int32_t>(std::lround(sz.height)));
    st->owner->embeddedWindow()->handleResize(logW, logH, newDpi);
    st->renderNowIfDirty();
}

- (void)setFrameSize:(NSSize)newSize {
    [super setFrameSize:newSize];
    [self syncResizeAndBackingScale];
}

- (void)viewDidChangeBackingProperties {
    [super viewDidChangeBackingProperties];
    [self syncResizeAndBackingScale];
}

- (void)mouseMoved:(NSEvent*)ev {
    if (auto* st = static_cast<gauderio::ui::detail::MacCocoaState*>(self->statePtr))
        st->dispatchPointer(gauderio::ui::PointerEventKind::Move, gauderio::ui::PointerButton::None, ev);
}
- (void)mouseDragged:(NSEvent*)ev {
    if (auto* st = static_cast<gauderio::ui::detail::MacCocoaState*>(self->statePtr))
        st->dispatchPointer(gauderio::ui::PointerEventKind::Move, gauderio::ui::PointerButton::Left, ev);
}
- (void)rightMouseDragged:(NSEvent*)ev {
    if (auto* st = static_cast<gauderio::ui::detail::MacCocoaState*>(self->statePtr))
        st->dispatchPointer(gauderio::ui::PointerEventKind::Move, gauderio::ui::PointerButton::Right, ev);
}
- (void)otherMouseDragged:(NSEvent*)ev {
    if (auto* st = static_cast<gauderio::ui::detail::MacCocoaState*>(self->statePtr))
        st->dispatchPointer(gauderio::ui::PointerEventKind::Move, gauderio::ui::PointerButton::Middle, ev);
}
- (void)mouseExited:(NSEvent*)ev {
    if (auto* st = static_cast<gauderio::ui::detail::MacCocoaState*>(self->statePtr))
        st->dispatchPointer(gauderio::ui::PointerEventKind::Leave, gauderio::ui::PointerButton::None, ev);
}
- (void)mouseDown:(NSEvent*)ev {
    [self.window makeFirstResponder:self];
    if (auto* st = static_cast<gauderio::ui::detail::MacCocoaState*>(self->statePtr))
        st->dispatchPointer(gauderio::ui::PointerEventKind::Down, gauderio::ui::PointerButton::Left, ev);
}
- (void)rightMouseDown:(NSEvent*)ev {
    [self.window makeFirstResponder:self];
    if (auto* st = static_cast<gauderio::ui::detail::MacCocoaState*>(self->statePtr))
        st->dispatchPointer(gauderio::ui::PointerEventKind::Down, gauderio::ui::PointerButton::Right, ev);
}
- (void)otherMouseDown:(NSEvent*)ev {
    [self.window makeFirstResponder:self];
    if (auto* st = static_cast<gauderio::ui::detail::MacCocoaState*>(self->statePtr))
        st->dispatchPointer(gauderio::ui::PointerEventKind::Down, gauderio::ui::PointerButton::Middle, ev);
}
- (void)mouseUp:(NSEvent*)ev {
    if (auto* st = static_cast<gauderio::ui::detail::MacCocoaState*>(self->statePtr))
        st->dispatchPointer(gauderio::ui::PointerEventKind::Up, gauderio::ui::PointerButton::Left, ev);
}
- (void)rightMouseUp:(NSEvent*)ev {
    if (auto* st = static_cast<gauderio::ui::detail::MacCocoaState*>(self->statePtr))
        st->dispatchPointer(gauderio::ui::PointerEventKind::Up, gauderio::ui::PointerButton::Right, ev);
}
- (void)otherMouseUp:(NSEvent*)ev {
    if (auto* st = static_cast<gauderio::ui::detail::MacCocoaState*>(self->statePtr))
        st->dispatchPointer(gauderio::ui::PointerEventKind::Up, gauderio::ui::PointerButton::Middle, ev);
}

- (void)scrollWheel:(NSEvent*)ev {
    auto* st = static_cast<gauderio::ui::detail::MacCocoaState*>(self->statePtr);
    gauderio::ui::Window* win = (st && st->owner) ? st->owner->embeddedWindow() : nullptr;
    if (!win) return;
    const NSPoint pt = [self convertPoint:[ev locationInWindow] fromView:nil];
    const float scale = [ev hasPreciseScrollingDeltas] ? 0.1f : 1.0f;
    gauderio::ui::WheelEvent we{};
    we.pos = {static_cast<float>(pt.x), static_cast<float>(pt.y)};
    we.scroll_delta = {static_cast<float>([ev scrollingDeltaX]) * scale,
                       static_cast<float>([ev scrollingDeltaY]) * scale};
    we.mods = gauderio::ui::detail::queryCocoaKeyMods([ev modifierFlags]);
    win->eventRouter().dispatchWheel(win->rootWidget(), we);
    win->requestRepaint();
    st->renderNowIfDirty();
}

- (void)dispatchCocoaKey:(NSEvent*)ev pressed:(BOOL)pressed {
    auto* st = static_cast<gauderio::ui::detail::MacCocoaState*>(self->statePtr);
    gauderio::ui::Window* win = (st && st->owner) ? st->owner->embeddedWindow() : nullptr;
    if (!win) return;

    NSString* chars = [ev characters];
    NSString* noModChars = [ev charactersIgnoringModifiers];
    const uint32_t sc = gauderio::ui::detail::cocoaKeyToSdlScancode([ev keyCode], noModChars);
    const gauderio::ui::KeyMod mods = gauderio::ui::detail::queryCocoaKeyMods([ev modifierFlags]);
    if (pressed && sc == SDL_SCANCODE_TAB) {
        win->focusManager().moveFocus(win->rootWidget(), gauderio::ui::hasMod(mods, gauderio::ui::KeyMod::Shift));
        win->requestRepaint();
        st->renderNowIfDirty();
        return;
    }

    gauderio::ui::KeyEvent ke{};
    ke.pressed = (pressed == YES);
    ke.repeat = (pressed == YES) && ([ev isARepeat] == YES);
    ke.scancode = sc;
    ke.keycode = [ev keyCode];
    ke.mods = mods;
    win->eventRouter().dispatchKey(win->rootWidget(), ke);

    if (pressed && chars && chars.length > 0) {
        const char* utf8 = [chars UTF8String];
        if (utf8 && static_cast<unsigned char>(utf8[0]) >= 0x20 && static_cast<unsigned char>(utf8[0]) != 0x7F) {
            gauderio::ui::TextInputEvent te{};
            te.utf8_text = utf8;
            win->eventRouter().dispatchTextInput(te);
        }
    }
    win->requestRepaint();
    st->renderNowIfDirty();
}

- (void)keyDown:(NSEvent*)ev { [self dispatchCocoaKey:ev pressed:YES]; }
- (void)keyUp:(NSEvent*)ev { [self dispatchCocoaKey:ev pressed:NO]; }

- (BOOL)becomeFirstResponder {
    if (auto* st = static_cast<gauderio::ui::detail::MacCocoaState*>(self->statePtr)) {
        if (auto* win = st->owner ? st->owner->embeddedWindow() : nullptr) {
            win->handleFocus(true);
            st->renderNowIfDirty();
        }
    }
    return [super becomeFirstResponder];
}

- (BOOL)resignFirstResponder {
    if (auto* st = static_cast<gauderio::ui::detail::MacCocoaState*>(self->statePtr)) {
        if (auto* win = st->owner ? st->owner->embeddedWindow() : nullptr) {
            win->handleFocus(false);
            st->renderNowIfDirty();
        }
    }
    return [super resignFirstResponder];
}

@end

namespace gauderio::ui::detail {

void* createEmbeddedPlatformChild(void* parentHandle,
                                  int32_t logicalW,
                                  int32_t logicalH,
                                  float& ioDpiScale,
                                  EmbeddedPluginHostBridge* owner,
                                  ApplicationContext* ctx,
                                  void** outPlatformState) {
    *outPlatformState = nullptr;
    if (!parentHandle) return nullptr;

    @autoreleasepool {
        NSObject* rawObj = GUIK_OBJC_BRIDGE(NSObject*, parentHandle);
        NSView* parentView = [rawObj isKindOfClass:[NSWindow class]]
                                 ? [(NSWindow*)rawObj contentView]
                                 : ([rawObj isKindOfClass:[NSView class]] ? (NSView*)rawObj : nil);
        if (!parentView) return nullptr;

        if (ioDpiScale <= 0.0f) {
            ioDpiScale = queryCocoaDpiScale(parentView);
        }

        auto* state = new MacCocoaState{};
        state->owner = owner;
        state->ctx = ctx;
        state->dpi_scale = ioDpiScale;

        const CGFloat logW = std::max<CGFloat>(1.0, static_cast<CGFloat>(logicalW));
        const CGFloat logH = std::max<CGFloat>(1.0, static_cast<CGFloat>(logicalH));
        GuikEmbeddedHostNSView* child = [[GuikEmbeddedHostNSView alloc]
            initWithFrame:NSMakeRect(0, 0, logW, logH) state:state];
        [parentView addSubview:child];
        state->child_view = child;

        NSTimer* timer = [NSTimer scheduledTimerWithTimeInterval:(1.0 / 60.0)
                                                         repeats:YES
                                                           block:^(NSTimer* /*t*/) {
                                                               state->onHostTimer();
                                                           }];
        [[NSRunLoop currentRunLoop] addTimer:timer forMode:NSRunLoopCommonModes];
        state->host_timer = GUIK_OBJC_RETAIN(timer);

        *outPlatformState = state;
        return GUIK_OBJC_BRIDGE_VOID(child);
    }
}

void resizeEmbeddedPlatformChild(void* platformState, int32_t logicalW, int32_t logicalH, float dpiScale) {
    auto* state = static_cast<MacCocoaState*>(platformState);
    if (!state || !state->child_view) return;
    @autoreleasepool {
        state->dpi_scale = (dpiScale > 0.0f) ? dpiScale : queryCocoaDpiScale(state->child_view);
        const CGFloat logW = std::max<CGFloat>(1.0, static_cast<CGFloat>(logicalW));
        const CGFloat logH = std::max<CGFloat>(1.0, static_cast<CGFloat>(logicalH));
        [state->child_view setFrame:NSMakeRect(0, 0, logW, logH)];
    }
}

void pumpEmbeddedPlatformEvents(void* /*platformState*/) {
    // AppKit NSRunLoop dispatches NSView mouse/key/timer events natively on macOS.
}

int getEmbeddedPlatformEventFd(const void* /*platformState*/) noexcept {
    return -1;
}

void destroyEmbeddedPlatformChild(void* platformState) {
    auto* state = static_cast<MacCocoaState*>(platformState);
    if (!state) return;
    @autoreleasepool {
        if (state->host_timer) {
            [state->host_timer invalidate];
            GUIK_OBJC_RELEASE(state->host_timer);
        }
        if (state->child_view) {
            state->child_view->statePtr = nullptr;
            [state->child_view removeFromSuperview];
            GUIK_OBJC_RELEASE(state->child_view);
        }
    }
    delete state;
}

void* getEmbeddedPlatformChildHandle(const void* platformState) noexcept {
    const auto* state = static_cast<const MacCocoaState*>(platformState);
    if (!state || !state->child_view) return nullptr;
    return GUIK_OBJC_BRIDGE_VOID(state->child_view);
}

} // namespace gauderio::ui::detail

#endif // defined(__APPLE__)
