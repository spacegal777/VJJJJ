// macOS window-thread services: NSOpenPanel / NSSavePanel, NSWorkspace, NSScreen, Trash, and the
// queued small-file writes. All of these run on the main thread (main_mac.mm dispatches them).
#include "shell_services.hpp"

#include "vjjjj/core/log.hpp"
#include "vjjjj/core/platform.hpp"

#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include <cstdio>
#include <filesystem>
#include <string>

namespace vjjjj::shell {

namespace {

NSString* ns(const std::wstring& w) {
    const std::filesystem::path p(w); // wchar_t is UTF-32 here; path converts to UTF-8
    const std::string u8 = p.string();
    return [NSString stringWithUTF8String:u8.c_str()];
}

std::string utf8(NSURL* url) { return url.fileSystemRepresentation ? std::string(url.fileSystemRepresentation) : std::string(); }

std::string narrow(const std::filesystem::path& p) {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}

// "*.mp4;*.mov" -> content types for the panel (unknown extensions are skipped).
NSArray<UTType*>* types_for(const std::wstring& spec) {
    NSMutableArray<UTType*>* out = [NSMutableArray array];
    for (NSString* part in [ns(spec) componentsSeparatedByString:@";"]) {
        NSString* ext = [part stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
        if ([ext hasPrefix:@"*."]) ext = [ext substringFromIndex:2];
        if (ext.length == 0 || [ext isEqualToString:@"*"]) continue;
        if (UTType* t = [UTType typeWithFilenameExtension:ext]) [out addObject:t];
    }
    return out;
}

} // namespace

void run_dialog(ShellServices& s) {
    if (!s.busy.load(std::memory_order_acquire)) return;
    const ShellServices::Request r = s.request;
    std::string result;
    @autoreleasepool {
        if (r.kind == ShellServices::Dialog::OpenExternal) {
            NSString* target = ns(r.initial);
            NSURL* url = [target containsString:@"://"] ? [NSURL URLWithString:target] : [NSURL fileURLWithPath:target];
            if (url) [[NSWorkspace sharedWorkspace] openURL:url];
        } else if (r.kind == ShellServices::Dialog::SaveFile) {
            NSSavePanel* panel = [NSSavePanel savePanel];
            panel.title = ns(r.title);
            NSArray<UTType*>* types = types_for(r.filter_spec);
            if (types.count) panel.allowedContentTypes = types;
            panel.allowsOtherFileTypes = YES;
            if (!r.initial.empty()) panel.nameFieldStringValue = ns(r.initial);
            if ([panel runModal] == NSModalResponseOK) result = utf8(panel.URL);
        } else {
            NSOpenPanel* panel = [NSOpenPanel openPanel];
            panel.title = ns(r.title);
            panel.message = ns(r.filter_name);
            panel.canChooseFiles = YES;
            panel.canChooseDirectories = NO;
            panel.allowsMultipleSelection = r.kind == ShellServices::Dialog::OpenFiles;
            NSArray<UTType*>* types = types_for(r.filter_spec);
            if (types.count) panel.allowedContentTypes = types;
            if ([panel runModal] == NSModalResponseOK) {
                for (NSURL* url in panel.URLs) {
                    if (!result.empty()) result += '\n';
                    result += utf8(url);
                }
            }
        }
        // The modal loop took key focus from the Metal view; give it back.
        if (NSWindow* w = (__bridge NSWindow*)s.hwnd) [w makeKeyAndOrderFront:nil];
    }
    s.result = std::move(result);
    s.result_purpose = r.purpose;
    s.done.store(true, std::memory_order_release);
}

std::vector<MonitorInfo> list_monitors() {
    std::vector<MonitorInfo> out;
    @autoreleasepool {
        NSArray<NSScreen*>* screens = [NSScreen screens];
        if (screens.count == 0) return out;
        // Cocoa's origin is the bottom-left of the primary screen; Rect is top-left based, in pixels.
        const CGFloat primary_h = screens[0].frame.size.height;
        for (NSScreen* sc in screens) {
            const NSRect f = sc.frame;
            const CGFloat k = sc.backingScaleFactor;
            MonitorInfo m;
            m.rect.left = static_cast<long>(f.origin.x * k);
            m.rect.top = static_cast<long>((primary_h - f.origin.y - f.size.height) * k);
            m.rect.right = m.rect.left + static_cast<long>(f.size.width * k);
            m.rect.bottom = m.rect.top + static_cast<long>(f.size.height * k);
            m.primary = sc == screens[0];
            m.name = sc.localizedName.UTF8String ? sc.localizedName.UTF8String : "Display";
            m.refresh_hz = static_cast<int>(sc.maximumFramesPerSecond);
            out.push_back(std::move(m));
        }
    }
    return out;
}

void ShellServices::flush_writes() {
    std::vector<FileWrite> writes;
    {
        std::scoped_lock lock(write_mutex);
        writes.swap(file_writes);
    }
    for (const FileWrite& w : writes) {
        std::error_code ec;
        const std::filesystem::path p(w.path);
        if (w.op == FileOp::Copy) {
            std::filesystem::create_directories(p.parent_path(), ec);
            std::filesystem::copy_file(w.other, p, std::filesystem::copy_options::overwrite_existing, ec);
            if (ec) VJ_LOG_WARN("could not copy {} to {}", narrow(w.other), narrow(p));
            continue;
        }
        if (w.op == FileOp::Rename) {
            std::filesystem::rename(p, w.other, ec);
            if (ec) VJ_LOG_WARN("could not rename {}", narrow(p));
            continue;
        }
        if (w.op == FileOp::Recycle) {
            @autoreleasepool {
                NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:narrow(p).c_str()]];
                NSError* err = nil;
                if (![[NSFileManager defaultManager] trashItemAtURL:url resultingItemURL:nil error:&err])
                    VJ_LOG_WARN("could not move {} to the Trash", narrow(p));
            }
            continue;
        }
        if (w.remove) {
            std::filesystem::remove(p, ec);
            continue;
        }
        std::filesystem::create_directories(p.parent_path(), ec);
        std::filesystem::path tmp = p;
        tmp += ".tmp";
        if (std::FILE* f = core::platform::open_shared_write(tmp)) {
            const bool ok = std::fwrite(w.text.data(), 1, w.text.size(), f) == w.text.size();
            std::fclose(f);
            if (ok) std::filesystem::rename(tmp, p, ec);
            if (!ok || ec) VJ_LOG_WARN("could not write {}", narrow(p));
        }
    }
}

} // namespace vjjjj::shell
