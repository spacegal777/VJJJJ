// VJJJJ development shell, macOS entry point (AppKit window with a CAMetalLayer, main run loop).
// The shared parts (options, report, verification overlays) are in main_common.cpp.
//
// Threads as on Windows: the main thread owns the windows, input and modal panels; the render loop
// (vjjjj.render) runs the engine and the ImGui GUI; the session (vjjjj.control) owns the Document.
// Input goes to the render thread through the InputQueue; requests from the GUI come back through
// ShellServices::post_message, which runs them on the main queue.

#include "gui.hpp"
#include "input_events.hpp"
#include "main_common.hpp"
#include "shell_services.hpp"

#include "vjjjj/app/app.hpp"
#include "vjjjj/core/log.hpp"
#include "vjjjj/core/platform.hpp"
#include "vjjjj/realtime/render_loop.hpp"
#include "vjjjj/rhi/device.hpp"
#include "vjjjj/rhi/swapchain.hpp"

#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h> // kVK_* key codes (header constants only)
#import <QuartzCore/CAMetalLayer.h>

#include <imgui.h>
#include <mach-o/dyld.h>

#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <string>

using namespace vjjjj;
namespace fs = std::filesystem;

namespace {

struct ShellState {
    shell::InputQueue input;
    shell::ShellServices services;
    realtime::RenderLoop* loop = nullptr;
    NSWindow* window = nil;
    NSWindow* output_window = nil;
    CAMetalLayer* output_layer = nil;
    NSInteger clipboard_count = -1;
};
ShellState* g_shell = nullptr;

void push_input(const shell::InputEvent& ev) {
    if (g_shell) g_shell->input.try_push(ev); // drop on overflow: GUI input is not critical
}

ImGuiKey key_to_imgui(unsigned short code) {
    switch (code) {
    case kVK_ANSI_A: return ImGuiKey_A; case kVK_ANSI_B: return ImGuiKey_B; case kVK_ANSI_C: return ImGuiKey_C;
    case kVK_ANSI_D: return ImGuiKey_D; case kVK_ANSI_E: return ImGuiKey_E; case kVK_ANSI_F: return ImGuiKey_F;
    case kVK_ANSI_G: return ImGuiKey_G; case kVK_ANSI_H: return ImGuiKey_H; case kVK_ANSI_I: return ImGuiKey_I;
    case kVK_ANSI_J: return ImGuiKey_J; case kVK_ANSI_K: return ImGuiKey_K; case kVK_ANSI_L: return ImGuiKey_L;
    case kVK_ANSI_M: return ImGuiKey_M; case kVK_ANSI_N: return ImGuiKey_N; case kVK_ANSI_O: return ImGuiKey_O;
    case kVK_ANSI_P: return ImGuiKey_P; case kVK_ANSI_Q: return ImGuiKey_Q; case kVK_ANSI_R: return ImGuiKey_R;
    case kVK_ANSI_S: return ImGuiKey_S; case kVK_ANSI_T: return ImGuiKey_T; case kVK_ANSI_U: return ImGuiKey_U;
    case kVK_ANSI_V: return ImGuiKey_V; case kVK_ANSI_W: return ImGuiKey_W; case kVK_ANSI_X: return ImGuiKey_X;
    case kVK_ANSI_Y: return ImGuiKey_Y; case kVK_ANSI_Z: return ImGuiKey_Z;
    case kVK_ANSI_0: return ImGuiKey_0; case kVK_ANSI_1: return ImGuiKey_1; case kVK_ANSI_2: return ImGuiKey_2;
    case kVK_ANSI_3: return ImGuiKey_3; case kVK_ANSI_4: return ImGuiKey_4; case kVK_ANSI_5: return ImGuiKey_5;
    case kVK_ANSI_6: return ImGuiKey_6; case kVK_ANSI_7: return ImGuiKey_7; case kVK_ANSI_8: return ImGuiKey_8;
    case kVK_ANSI_9: return ImGuiKey_9;
    case kVK_F1: return ImGuiKey_F1; case kVK_F2: return ImGuiKey_F2; case kVK_F3: return ImGuiKey_F3;
    case kVK_F4: return ImGuiKey_F4; case kVK_F5: return ImGuiKey_F5; case kVK_F6: return ImGuiKey_F6;
    case kVK_F7: return ImGuiKey_F7; case kVK_F8: return ImGuiKey_F8; case kVK_F9: return ImGuiKey_F9;
    case kVK_F10: return ImGuiKey_F10; case kVK_F11: return ImGuiKey_F11; case kVK_F12: return ImGuiKey_F12;
    case kVK_Tab: return ImGuiKey_Tab;
    case kVK_LeftArrow: return ImGuiKey_LeftArrow;
    case kVK_RightArrow: return ImGuiKey_RightArrow;
    case kVK_UpArrow: return ImGuiKey_UpArrow;
    case kVK_DownArrow: return ImGuiKey_DownArrow;
    case kVK_PageUp: return ImGuiKey_PageUp;
    case kVK_PageDown: return ImGuiKey_PageDown;
    case kVK_Home: return ImGuiKey_Home;
    case kVK_End: return ImGuiKey_End;
    case kVK_Help: return ImGuiKey_Insert;
    case kVK_ForwardDelete: return ImGuiKey_Delete;
    case kVK_Delete: return ImGuiKey_Backspace;
    case kVK_Space: return ImGuiKey_Space;
    case kVK_Return: return ImGuiKey_Enter;
    case kVK_ANSI_KeypadEnter: return ImGuiKey_Enter;
    case kVK_Escape: return ImGuiKey_Escape;
    case kVK_ANSI_Period: return ImGuiKey_Period;
    case kVK_ANSI_Comma: return ImGuiKey_Comma;
    case kVK_ANSI_Minus: return ImGuiKey_Minus;
    default: return ImGuiKey_None;
    }
}

// Command and Control both act as the GUI's Ctrl (Cmd+Z, Cmd+S... are what Mac users expect).
void push_modifiers(NSEventModifierFlags f) {
    using T = shell::InputEvent::Type;
    push_input({T::Key, ImGuiMod_Ctrl, (f & (NSEventModifierFlagCommand | NSEventModifierFlagControl)) != 0});
    push_input({T::Key, ImGuiMod_Shift, (f & NSEventModifierFlagShift) != 0});
    push_input({T::Key, ImGuiMod_Alt, (f & NSEventModifierFlagOption) != 0});
}

void push_key(NSEvent* e, bool down) {
    push_modifiers(e.modifierFlags);
    if (const ImGuiKey key = key_to_imgui(e.keyCode); key != ImGuiKey_None) push_input({shell::InputEvent::Type::Key, key, down});
}

std::string ns_utf8(NSString* s) { return s.UTF8String ? std::string(s.UTF8String) : std::string(); }

void read_clipboard(shell::ShellServices& s) {
    NSPasteboard* pb = [NSPasteboard generalPasteboard];
    if (g_shell->clipboard_count == pb.changeCount) return;
    g_shell->clipboard_count = pb.changeCount;
    std::string text = ns_utf8([pb stringForType:NSPasteboardTypeString]);
    std::scoped_lock lock(s.clip_mutex);
    s.clip_text = std::move(text);
}

void write_clipboard(shell::ShellServices& s) {
    std::string text;
    {
        std::scoped_lock lock(s.clip_mutex);
        text = s.clip_out;
    }
    NSPasteboard* pb = [NSPasteboard generalPasteboard];
    [pb clearContents];
    [pb setString:[NSString stringWithUTF8String:text.c_str()] forType:NSPasteboardTypeString];
    g_shell->clipboard_count = pb.changeCount; // our own text is already in clip_text
}

} // namespace

// The Metal view: owns the CAMetalLayer, forwards mouse/keyboard/text to the render thread, takes
// file drops, and places the IME candidate window at ImGui's text cursor.
@interface VJView : NSView <NSTextInputClient>
@property(nonatomic) BOOL projector; // the output window's view: keys only, no cursor
@end

@implementation VJView

- (instancetype)initWithFrame:(NSRect)frame {
    if ((self = [super initWithFrame:frame])) {
        self.wantsLayer = YES;
        [self registerForDraggedTypes:@[ NSPasteboardTypeFileURL ]];
        NSTrackingArea* area = [[NSTrackingArea alloc]
            initWithRect:NSZeroRect
                 options:NSTrackingMouseMoved | NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect | NSTrackingCursorUpdate
                   owner:self
                userInfo:nil];
        [self addTrackingArea:area];
    }
    return self;
}
- (CALayer*)makeBackingLayer {
    CAMetalLayer* layer = [CAMetalLayer layer];
    layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    layer.framebufferOnly = YES;
    layer.opaque = YES;
    return layer;
}
- (BOOL)wantsUpdateLayer { return YES; }
- (BOOL)isFlipped { return YES; } // top-left origin, like ImGui
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)e { return YES; }
- (CAMetalLayer*)metalLayer { return (CAMetalLayer*)self.layer; }
- (CGFloat)scale { return self.window ? self.window.backingScaleFactor : 1.0; }

- (void)viewDidChangeBackingProperties {
    [super viewDidChangeBackingProperties];
    self.layer.contentsScale = [self scale];
    [self sizeChanged];
}
- (void)setFrameSize:(NSSize)size {
    [super setFrameSize:size];
    [self sizeChanged];
}
- (void)sizeChanged {
    if (self.projector || !g_shell || !g_shell->loop) return;
    const CGFloat k = [self scale];
    const auto w = static_cast<std::uint32_t>(self.bounds.size.width * k), h = static_cast<std::uint32_t>(self.bounds.size.height * k);
    if (w && h) g_shell->loop->request_resize(w, h); // the render thread resizes the drawables
}
- (void)cursorUpdate:(NSEvent*)e {
    if (self.projector) [NSCursor hide];
    else [[NSCursor arrowCursor] set];
}

// Mouse: positions in drawable pixels.
- (void)mouse:(NSEvent*)e {
    if (self.projector) return;
    const NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    const CGFloat k = [self scale];
    push_input({shell::InputEvent::Type::MousePos, static_cast<std::int32_t>(p.x * k), static_cast<std::int32_t>(p.y * k)});
}
- (void)button:(int)b down:(bool)down event:(NSEvent*)e {
    if (self.projector) return;
    [self mouse:e];
    push_modifiers(e.modifierFlags);
    push_input({shell::InputEvent::Type::MouseButton, b, down ? 1 : 0});
}
- (void)mouseMoved:(NSEvent*)e { [self mouse:e]; }
- (void)mouseDragged:(NSEvent*)e { [self mouse:e]; }
- (void)rightMouseDragged:(NSEvent*)e { [self mouse:e]; }
- (void)otherMouseDragged:(NSEvent*)e { [self mouse:e]; }
- (void)mouseDown:(NSEvent*)e { [self button:0 down:true event:e]; }
- (void)mouseUp:(NSEvent*)e { [self button:0 down:false event:e]; }
- (void)rightMouseDown:(NSEvent*)e { [self button:1 down:true event:e]; }
- (void)rightMouseUp:(NSEvent*)e { [self button:1 down:false event:e]; }
- (void)otherMouseDown:(NSEvent*)e { [self button:2 down:true event:e]; }
- (void)otherMouseUp:(NSEvent*)e { [self button:2 down:false event:e]; }
- (void)scrollWheel:(NSEvent*)e {
    if (self.projector) return;
    // Trackpads report pixels; wheels report lines (one notch = 1, like WHEEL_DELTA on Windows).
    const double dy = e.hasPreciseScrollingDeltas ? e.scrollingDeltaY / 30.0 : e.scrollingDeltaY;
    if (dy != 0.0) push_input({shell::InputEvent::Type::MouseWheel, 0, 0, static_cast<float>(dy)});
}

// Keyboard: key events for shortcuts; text goes through the input method (Japanese IME).
- (void)keyDown:(NSEvent*)e {
    push_key(e, true);
    const bool command = (e.modifierFlags & NSEventModifierFlagCommand) != 0;
    const bool ime = g_shell && g_shell->services.ime_visible.load();
    if (!self.projector && !command && ime) [self interpretKeyEvents:@[ e ]];
}
- (void)keyUp:(NSEvent*)e { push_key(e, false); }
- (void)flagsChanged:(NSEvent*)e { push_modifiers(e.modifierFlags); }
- (BOOL)performKeyEquivalent:(NSEvent*)e {
    // Cmd+letter shortcuts belong to the GUI (Cmd+Z, Cmd+S...), except the menu's Cmd+Q.
    if ((e.modifierFlags & NSEventModifierFlagCommand) && e.keyCode != kVK_ANSI_Q && self.window.firstResponder == self) {
        push_key(e, true);
        push_key(e, false);
        return YES;
    }
    return [super performKeyEquivalent:e];
}

// NSTextInputClient: committed text is sent as UTF-16 code units (like WM_CHAR); the composition
// itself is shown by the input method's own window.
- (void)insertText:(id)string replacementRange:(NSRange)range {
    NSString* s = [string isKindOfClass:[NSAttributedString class]] ? [string string] : string;
    for (NSUInteger i = 0; i < s.length; ++i) {
        const unichar c = [s characterAtIndex:i];
        if (c >= 0x20 && c != 0x7f) push_input({shell::InputEvent::Type::Char, static_cast<std::int32_t>(c)});
    }
}
- (void)doCommandBySelector:(SEL)selector {} // keys are already forwarded as key events
- (void)setMarkedText:(id)string selectedRange:(NSRange)sel replacementRange:(NSRange)rep {}
- (void)unmarkText {}
- (NSRange)selectedRange { return NSMakeRange(NSNotFound, 0); }
- (NSRange)markedRange { return NSMakeRange(NSNotFound, 0); }
- (BOOL)hasMarkedText { return NO; }
- (NSAttributedString*)attributedSubstringForProposedRange:(NSRange)r actualRange:(NSRangePointer)a { return nil; }
- (NSArray<NSAttributedStringKey>*)validAttributesForMarkedText { return @[]; }
- (NSUInteger)characterIndexForPoint:(NSPoint)p { return NSNotFound; }
- (NSRect)firstRectForCharacterRange:(NSRange)r actualRange:(NSRangePointer)a {
    if (!g_shell) return NSZeroRect;
    const CGFloat k = [self scale];
    const shell::ShellServices& s = g_shell->services;
    const NSRect local = NSMakeRect(s.ime_x.load() / k, s.ime_y.load() / k, 1, s.ime_line_height.load() / k);
    return [self.window convertRectToScreen:[self convertRect:local toView:nil]];
}

// Files dropped from Finder.
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)info { return self.projector ? NSDragOperationNone : NSDragOperationCopy; }
- (BOOL)performDragOperation:(id<NSDraggingInfo>)info {
    if (!g_shell || self.projector) return NO;
    NSArray<NSURL*>* urls = [info.draggingPasteboard readObjectsForClasses:@[ [NSURL class] ]
                                                                    options:@{NSPasteboardURLReadingFileURLsOnlyKey : @YES}];
    std::vector<std::string> files;
    for (NSURL* u in urls)
        if (u.fileSystemRepresentation) files.emplace_back(u.fileSystemRepresentation);
    const NSPoint p = [self convertPoint:info.draggingLocation fromView:nil];
    const CGFloat k = [self scale];
    auto& s = g_shell->services;
    std::scoped_lock lock(s.drop_mutex);
    s.dropped.insert(s.dropped.end(), files.begin(), files.end());
    s.drop_point = {static_cast<long>(p.x * k), static_cast<long>(p.y * k)};
    s.drop_ready.store(true, std::memory_order_release);
    return YES;
}
@end

@interface VJWindowDelegate : NSObject <NSWindowDelegate>
@end
@implementation VJWindowDelegate
- (BOOL)windowShouldClose:(NSWindow*)w {
    if (!g_shell) return YES;
    if (w == g_shell->output_window) { // the projector: the render thread closes it at a frame boundary
        if (g_shell->loop) g_shell->loop->request_output_close();
        return NO;
    }
    if (g_shell->loop) g_shell->loop->request_stop(); // the run loop ends once the render loop stops
    return NO;
}
- (void)windowDidBecomeKey:(NSNotification*)n { push_input({shell::InputEvent::Type::Focus, 1}); }
- (void)windowDidResignKey:(NSNotification*)n { push_input({shell::InputEvent::Type::Focus, 0}); }
@end

@interface VJAppDelegate : NSObject <NSApplicationDelegate>
@end
@implementation VJAppDelegate
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication*)app {
    // Cmd+Q: stop like closing the window, so the session is saved and the report written.
    if (g_shell && g_shell->loop) g_shell->loop->request_stop();
    return NSTerminateCancel;
}
@end

namespace {

void open_output_window() {
    ShellState& s = *g_shell;
    if (s.output_window || !s.loop) return;
    const shell::Rect r = s.services.output_rect;
    // Find the screen whose pixel rectangle (list_monitors) matches.
    NSScreen* target = nil;
    for (const shell::MonitorInfo& m : shell::list_monitors()) {
        if (m.rect.left == r.left && m.rect.top == r.top) {
            for (NSScreen* sc in [NSScreen screens])
                if (sc.localizedName.UTF8String && m.name == sc.localizedName.UTF8String) target = sc;
        }
    }
    if (!target) target = [NSScreen mainScreen];
    NSWindow* w = [[NSWindow alloc] initWithContentRect:target.frame styleMask:NSWindowStyleMaskBorderless
                                                backing:NSBackingStoreBuffered defer:NO screen:target];
    w.level = NSNormalWindowLevel;
    w.backgroundColor = NSColor.blackColor;
    w.releasedWhenClosed = NO;
    w.collectionBehavior = NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorCanJoinAllSpaces;
    w.delegate = (id<NSWindowDelegate>)s.window.delegate;
    VJView* view = [[VJView alloc] initWithFrame:NSMakeRect(0, 0, target.frame.size.width, target.frame.size.height)];
    view.projector = YES;
    w.contentView = view;
    [w setFrame:target.frame display:YES];
    [w orderFront:nil];
    view.layer.contentsScale = target.backingScaleFactor;
    s.output_window = w;
    s.output_layer = [view metalLayer];
    s.services.output_open.store(true);
    const CGFloat k = target.backingScaleFactor;
    s.loop->request_output((__bridge void*)s.output_layer, static_cast<std::uint32_t>(target.frame.size.width * k),
                           static_cast<std::uint32_t>(target.frame.size.height * k));
}

void close_output_window(void* closed) {
    ShellState& s = *g_shell;
    if (!s.output_window || closed != (__bridge void*)s.output_layer) return;
    [s.output_window orderOut:nil];
    s.output_window.delegate = nil;
    s.output_window = nil;
    s.output_layer = nil;
    s.services.output_open.store(false);
}

void handle_message(unsigned msg, std::uintptr_t wparam) {
    if (!g_shell) return;
    ShellState& s = *g_shell;
    switch (msg) {
    case shell::WM_VJ_CLOSE:
        if (s.loop) s.loop->request_stop();
        break;
    case shell::WM_VJ_DIALOG: shell::run_dialog(s.services); break;
    case shell::WM_VJ_FULLSCREEN: [s.window toggleFullScreen:nil]; break;
    case shell::WM_VJ_OUTPUT:
        if (s.loop) {
            if (wparam == 1) open_output_window(); // ignored while one is open: the GUI closes it first
            else s.loop->request_output_close();
        }
        break;
    case shell::WM_VJ_OUTPUT_CLOSED: close_output_window(reinterpret_cast<void*>(wparam)); break;
    case shell::WM_VJ_IME:
        // The input method asks firstRectForCharacterRange for the position; nothing to push.
        if (!s.services.ime_visible.load()) [[NSTextInputContext currentInputContext] discardMarkedText];
        break;
    case shell::WM_VJ_CLIPBOARD: write_clipboard(s.services); break;
    case shell::WM_VJ_WRITE_FILES: s.services.flush_writes(); break;
    default: break;
    }
}

fs::path executable_dir() {
    char buf[4096];
    std::uint32_t size = sizeof(buf);
    if (_NSGetExecutablePath(buf, &size) != 0) return {};
    std::error_code ec;
    const fs::path p = fs::canonical(fs::path(buf), ec);
    return (ec ? fs::path(buf) : p).parent_path();
}

fs::path find_shader_dir(const shell::Options& o) {
    if (!o.shaders.empty()) return fs::path(std::u8string(o.shaders.begin(), o.shaders.end()));
#ifdef VJJJJ_SOURCE_SHADER_DIR
    // Development builds edit the shaders in the source tree, so hot reload changes the real files.
    if (fs::exists(fs::path(VJJJJ_SOURCE_SHADER_DIR) / "builtin")) return fs::path(VJJJJ_SOURCE_SHADER_DIR);
#endif
    const fs::path exe = executable_dir();
    if (fs::exists(exe / "shaders" / "builtin")) return exe / "shaders";
    return exe.parent_path() / "Resources" / "shaders"; // VJJJJ.app/Contents/MacOS -> Contents/Resources
}

// A start-up failure must be visible even without a terminal. Timed verification runs
// (--run-seconds) never block on a dialog.
bool g_interactive = true;
int fail(const std::string& message) {
    VJ_LOG_ERROR("{}", message);
    if (g_interactive) {
        @autoreleasepool {
            NSAlert* alert = [[NSAlert alloc] init];
            alert.alertStyle = NSAlertStyleCritical;
            alert.messageText = @"VJJJJ";
            std::string text = message;
            if (const fs::path log = core::log_file_path(); !log.empty()) text += "\n\nLog: " + log.string();
            alert.informativeText = [NSString stringWithUTF8String:text.c_str()];
            [alert runModal];
        }
    }
    return 1;
}

void build_menu() {
    NSMenu* bar = [[NSMenu alloc] init];
    NSMenuItem* app_item = [[NSMenuItem alloc] init];
    [bar addItem:app_item];
    NSMenu* app_menu = [[NSMenu alloc] init];
    [app_menu addItemWithTitle:@"Hide VJJJJ" action:@selector(hide:) keyEquivalent:@"h"];
    [app_menu addItem:[NSMenuItem separatorItem]];
    [app_menu addItemWithTitle:@"Quit VJJJJ" action:@selector(terminate:) keyEquivalent:@"q"];
    app_item.submenu = app_menu;
    NSApp.mainMenu = bar;
}

} // namespace

int main(int argc, char** argv) {
    @autoreleasepool {
        if (const fs::path base = core::platform::user_data_dir(); !base.empty()) core::set_log_file(base / "vjjjj.log");
        shell::Options opt;
        std::vector<std::string> args;
        for (int i = 1; i < argc; ++i) {
            const std::string a = argv[i];
            if (a.starts_with("-psn_")) continue; // added by Finder on older macOS
            args.push_back(a);
        }
        [NSApplication sharedApplication];
        NSApp.activationPolicy = NSApplicationActivationPolicyRegular;
        if (!shell::parse_args(args, opt)) return fail("Invalid command line. See the log for the unknown argument.");
        g_interactive = opt.run_seconds <= 0.0;

        auto shell_state = std::make_unique<ShellState>();
        g_shell = shell_state.get();

        const fs::path shader_dir = find_shader_dir(opt);
        fs::path shader_cache;
        if (opt.shader_cache) {
            shader_cache = core::platform::env_path("VJJJJ_SHADER_CACHE_DIR");
            if (shader_cache.empty()) {
                if (const fs::path base = core::platform::user_cache_dir(); !base.empty()) shader_cache = base / "shader-cache";
            }
        }
        // Last session (ADR-042). Timed verification runs only use it when VJJJJ_WORKSPACE_DIR points
        // them at a scratch folder, so they never replace the owner's.
        fs::path session_dir;
        if (opt.session) {
            if (const fs::path ws = core::platform::env_path("VJJJJ_WORKSPACE_DIR"); !ws.empty()) session_dir = ws / "session";
            else if (opt.run_seconds <= 0.0) {
                if (const fs::path base = core::platform::user_data_dir(); !base.empty()) session_dir = base / "session";
            }
        }
        app::App application({shader_dir, opt.project, opt.audio, opt.midi, shader_cache, session_dir});
        std::string err;
        if (!application.init(err)) return fail(err);
        VJ_LOG_INFO("shaders: {}", shader_dir.string());

        build_menu();
        VJAppDelegate* app_delegate = [[VJAppDelegate alloc] init];
        NSApp.delegate = app_delegate;
        VJWindowDelegate* delegate = [[VJWindowDelegate alloc] init];
        NSWindow* window = [[NSWindow alloc]
            initWithContentRect:NSMakeRect(0, 0, 1600, 900)
                      styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable |
                                NSWindowStyleMaskResizable
                        backing:NSBackingStoreBuffered
                          defer:NO];
        window.title = @"VJJJJ";
        window.releasedWhenClosed = NO;
        window.delegate = delegate;
        window.collectionBehavior = NSWindowCollectionBehaviorFullScreenPrimary;
        window.acceptsMouseMovedEvents = YES;
        VJView* view = [[VJView alloc] initWithFrame:NSMakeRect(0, 0, 1600, 900)];
        window.contentView = view;
        [window center];
        [window makeFirstResponder:view];
        [window makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];
        view.layer.contentsScale = window.backingScaleFactor;
        shell_state->window = window;
        shell_state->services.hwnd = (__bridge void*)window;
        shell_state->services.post_message = [](void*, unsigned m, std::uintptr_t w) {
            dispatch_async(dispatch_get_main_queue(), ^{ handle_message(m, w); });
        };
        read_clipboard(shell_state->services);

        const CGFloat k = window.backingScaleFactor;
        const auto width = static_cast<std::uint32_t>(view.bounds.size.width * k);
        const auto height = static_cast<std::uint32_t>(view.bounds.size.height * k);

        auto device = rhi::Device::create({.debug_layer = opt.debug_layer, .gpu_validation = opt.gpu_validation, .use_warp = opt.warp});
        if (!device) return fail("Could not start Metal: " + device.error());
        auto swapchain = rhi::Swapchain::create(**device, {.layer = (__bridge void*)[view metalLayer],
                                                           .width = width,
                                                           .height = height,
                                                           .buffer_count = 3,
                                                           .max_frame_latency = opt.frames_in_flight});
        if (!swapchain) return fail("Could not create the swap chain: " + swapchain.error());

        shell::Gui gui(shell_state->input, shell_state->services, opt.vsync, !opt.hide_gui);
        shell::AutoRecord auto_record(gui, opt.record);
        app::Overlay* overlay = opt.record.empty() ? static_cast<app::Overlay*>(&gui) : &auto_record;
        shell::EditStorm storm(*overlay);
        if (opt.edit_storm) overlay = &storm;
        application.set_overlay(overlay);
        application.transport.playing = opt.play; // render thread not started yet
        realtime::RenderLoop loop(**device, **swapchain, application,
                                  {.frames_in_flight = opt.frames_in_flight, .vsync = opt.vsync, .run_seconds = opt.run_seconds});
        shell_state->loop = &loop;
        loop.on_output_closed = [](realtime::OutputHandle closed) {
            dispatch_async(dispatch_get_main_queue(), ^{ handle_message(shell::WM_VJ_OUTPUT_CLOSED, reinterpret_cast<std::uintptr_t>(closed)); });
        };
        loop.start();
        if (opt.output_monitor >= 0) {
            const auto monitors = shell::list_monitors();
            if (opt.output_monitor < static_cast<int>(monitors.size())) {
                shell_state->services.open_output(monitors[static_cast<std::size_t>(opt.output_monitor)].rect);
            } else {
                VJ_LOG_WARN("--output {}: only {} monitor(s)", opt.output_monitor, monitors.size());
            }
        }

        // The run loop ends once the render loop has stopped (window closed, Cmd+Q, --run-seconds).
        // The timer also keeps the clipboard cache current (there is no change notification).
        realtime::RenderLoop* const loop_ptr = &loop; // blocks copy what they capture
        NSTimer* watch = [NSTimer scheduledTimerWithTimeInterval:0.1
                                                         repeats:YES
                                                           block:^(NSTimer*) {
                                                             if (g_shell) read_clipboard(g_shell->services);
                                                             if (!loop_ptr->running()) {
                                                                 [NSApp stop:nil];
                                                                 NSEvent* wake = [NSEvent otherEventWithType:NSEventTypeApplicationDefined
                                                                                                    location:NSZeroPoint
                                                                                               modifierFlags:0
                                                                                                   timestamp:0
                                                                                                windowNumber:0
                                                                                                     context:nil
                                                                                                     subtype:0
                                                                                                       data1:0
                                                                                                       data2:0];
                                                                 [NSApp postEvent:wake atStart:YES];
                                                             }
                                                           }];
        [NSApp run];
        [watch invalidate];

        loop.request_stop();
        loop.join();
        shell_state->loop = nullptr;
        // Messages already queued for the main thread (dialogs, file writes) run no more; the GUI
        // flushed its writes in on_stop.
        if (shell_state->output_window) [shell_state->output_window orderOut:nil];
        [window orderOut:nil];

        std::string report = shell::build_report(opt, **device, loop, (*swapchain)->width(), (*swapchain)->height());
        if (opt.edit_storm) report.insert(report.size() - 3, std::format(",\n  \"edits\": {}", storm.edits));
        std::fputs(report.c_str(), stdout);
        std::fflush(stdout);
        if (!opt.stats_out.empty()) std::ofstream(opt.stats_out, std::ios::binary) << report;

        const bool loop_error = loop.exit_reason() == realtime::LoopExit::Error;
        const bool validation_error = (*device)->validation_errors() > 0;
        g_shell = nullptr;
        if (loop_error) return 2;
        if (validation_error) return 3;
        return 0;
    }
}
