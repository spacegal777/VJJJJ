#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace vjjjj::shell {

// Messages to the window thread. The values are Win32 window messages (WM_APP = 0x8000, WM_CLOSE =
// 0x0010) so main_win.cpp posts them unchanged; main_mac.mm dispatches them to the main queue.
inline constexpr unsigned WM_VJ_CLOSE = 0x0010;          // close the main window (File > Quit)
inline constexpr unsigned WM_VJ_DIALOG = 0x8000 + 1;
inline constexpr unsigned WM_VJ_FULLSCREEN = 0x8000 + 2;
inline constexpr unsigned WM_VJ_OUTPUT = 0x8000 + 3;        // open (wParam 1, rect in output_rect) / close (0)
inline constexpr unsigned WM_VJ_OUTPUT_CLOSED = 0x8000 + 4; // wParam = native window to destroy
inline constexpr unsigned WM_VJ_IME = 0x8000 + 5;           // IME state in ime_* changed
inline constexpr unsigned WM_VJ_CLIPBOARD = 0x8000 + 6;     // put clip_out on the system clipboard
inline constexpr unsigned WM_VJ_WRITE_FILES = 0x8000 + 7;   // write / delete the files queued in file_writes

// Rectangle / point in virtual-desktop pixels (Win32 RECT / POINT layout).
struct Rect {
    long left = 0, top = 0, right = 0, bottom = 0;
};
struct Point {
    long x = 0, y = 0;
};

// Requests from the GUI (render thread) to the window thread, which owns modal dialogs and the
// window style. Single outstanding request, hand-shaked through atomics: no locks on either side.
struct ShellServices {
    enum class Dialog { OpenFile, OpenFiles, SaveFile, OpenExternal }; // OpenFiles: result is paths joined by '\n'
    struct Request {
        Dialog kind = Dialog::OpenFile;
        std::wstring title;
        std::wstring filter_name;
        std::wstring filter_spec; // e.g. L"*.mp4;*.mov"
        std::wstring default_ext;
        std::wstring initial;     // file name or path to open externally
        int purpose = 0;          // caller-defined
    };

    void* hwnd = nullptr; // native main window (HWND / NSWindow*)
    // Posts a message to the window thread (PostMessageW on Windows, the main queue on macOS).
    void (*post_message)(void* hwnd, unsigned msg, std::uintptr_t wparam) = nullptr;
    void notify(unsigned msg, std::uintptr_t wparam = 0) {
        if (post_message) post_message(hwnd, msg, wparam);
    }
    Request request;              // written by GUI while !busy
    std::string result;           // UTF-8 path, written by window thread before done
    int result_purpose = 0;
    std::atomic<bool> busy{false};
    std::atomic<bool> done{false};

    bool post(Request r) {
        if (busy.load(std::memory_order_acquire)) return false;
        request = std::move(r);
        busy.store(true, std::memory_order_release);
        notify(WM_VJ_DIALOG, 0);
        return true;
    }
    void toggle_fullscreen() { notify(WM_VJ_FULLSCREEN, 0); }
    void request_close() { notify(WM_VJ_CLOSE, 0); }

    // Projector output window on a monitor (rect in virtual-desktop pixels).
    Rect output_rect{};
    std::atomic<bool> output_open{false}; // as seen by the window thread
    void open_output(Rect r) {
        output_rect = r;
        notify(WM_VJ_OUTPUT, 1);
    }
    void close_output() { notify(WM_VJ_OUTPUT, 0); }

    // Clipboard. The window thread caches the system clipboard text (UTF-8) on every change; the GUI
    // reads the cache without blocking and hands new text to the window thread to publish.
    std::mutex clip_mutex;
    std::string clip_text; // cached system clipboard
    std::string clip_out;  // pending text to publish
    void set_clipboard(std::string text) {
        {
            std::scoped_lock lock(clip_mutex);
            clip_out = text;
            clip_text = std::move(text);
        }
        notify(WM_VJ_CLIPBOARD, 0);
    }
    bool try_get_clipboard(std::string& out) {
        std::unique_lock lock(clip_mutex, std::try_to_lock);
        if (!lock.owns_lock()) return false;
        out = clip_text;
        return true;
    }

    // Small text files written by the window thread, so the render thread never does disk IO
    // (workspace layouts). An empty `delete_file` entry content with remove = true deletes it.
    // Other operations (theme packs): Copy `other` to `path`, Rename `path` to `other`, Recycle
    // moves `path` (file or folder) to the recycle bin. Run in order with the writes.
    enum class FileOp { Write, Copy, Rename, Recycle };
    struct FileWrite {
        std::wstring path;
        std::string text;
        bool remove = false;
        FileOp op = FileOp::Write;
        std::wstring other;
    };
    std::mutex write_mutex;
    std::vector<FileWrite> file_writes;
    void write_file(std::wstring path, std::string text, bool remove = false) {
        {
            std::scoped_lock lock(write_mutex);
            std::erase_if(file_writes, [&](const FileWrite& w) { return w.op == FileOp::Write && w.path == path; }); // newest wins
            file_writes.push_back({std::move(path), std::move(text), remove});
        }
        notify(WM_VJ_WRITE_FILES, 0);
    }
    void file_op(FileOp op, std::wstring path, std::wstring other = {}) {
        {
            std::scoped_lock lock(write_mutex);
            file_writes.push_back({std::move(path), {}, false, op, std::move(other)});
        }
        notify(WM_VJ_WRITE_FILES, 0);
    }
    void flush_writes(); // window thread (and at shutdown)

    // Files dropped from Explorer (window thread -> GUI). Client-area point of the drop.
    std::mutex drop_mutex;
    std::vector<std::string> dropped;
    Point drop_point{};
    std::atomic<bool> drop_ready{false};
    bool take_drop(std::vector<std::string>& files, Point& at) {
        if (!drop_ready.load(std::memory_order_acquire)) return false;
        std::unique_lock lock(drop_mutex, std::try_to_lock);
        if (!lock.owns_lock()) return false;
        files = std::move(dropped);
        dropped.clear();
        at = drop_point;
        drop_ready.store(false, std::memory_order_release);
        return true;
    }

    // IME (Japanese input): the GUI reports where the text cursor is; the window thread enables
    // the IME only while a text field is active and places its composition window there.
    std::atomic<bool> ime_visible{false};
    std::atomic<int> ime_x{0}, ime_y{0}, ime_line_height{16};
    void set_ime(bool visible, int x, int y, int line_height) {
        ime_x.store(x);
        ime_y.store(y);
        ime_line_height.store(line_height);
        ime_visible.store(visible);
        notify(WM_VJ_IME, 0);
    }
};

struct MonitorInfo {
    Rect rect{};
    std::string name;
    bool primary = false;
    int refresh_hz = 0;
};
std::vector<MonitorInfo> list_monitors();

// Window thread: runs the requested dialog and completes the handshake.
void run_dialog(ShellServices& s);

} // namespace vjjjj::shell
