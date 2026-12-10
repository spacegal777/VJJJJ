// VJJJJ development shell.
//
// Threads: this (UI) thread owns the window, its message loop and modal dialogs; the render loop
// (vjjjj.render) runs the engine and the ImGui GUI; the session (vjjjj.control) owns the Document.
// The UI thread never waits on the render thread except at shutdown.
//
// Usage: vjjjj_dev [project.vjjjj] [--shaders DIR] [--no-shader-cache] [--warp] [--debug-layer | --no-debug-layer] [--gpu-validation]
//                  [--no-vsync] [--no-audio] [--no-midi] [--frames-in-flight N]
//                  [--run-seconds S] [--stats-out file.json] [--record file.mp4] [--edit-storm]
//                  [--output MONITOR_INDEX] [--play] [--hide-gui]

#include "gui.hpp"
#include "input_events.hpp"
#include "shell_services.hpp"

#include "vjjjj/app/app.hpp"
#include "vjjjj/core/log.hpp"
#include "vjjjj/realtime/render_loop.hpp"
#include "vjjjj/rhi/device.hpp"
#include "vjjjj/rhi/swapchain.hpp"

#include <imgui.h>
#include <objbase.h>
#include <windows.h>
#include <imm.h>
#include <shellapi.h>
#include <shlobj.h>
#include <windowsx.h>

#include <charconv>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>

using namespace vjjjj;
namespace fs = std::filesystem;

namespace {

struct Options {
    bool warp = false;
    bool shader_cache = true;
#ifdef NDEBUG
    bool debug_layer = false; // release builds (and the distributed app): opt in with --debug-layer
#else
    bool debug_layer = true;
#endif
    bool gpu_validation = false;
    bool vsync = true;
    bool audio = true;
    bool session = true; // --no-session: neither restore nor autosave the last session
    bool midi = true;
    std::uint32_t frames_in_flight = 2;
    double run_seconds = 0.0;
    std::string stats_out;
    std::string project;
    std::string shaders;
    std::string record;
    bool edit_storm = false;
    int output_monitor = -1;
    bool play = false;
    bool hide_gui = false;
};

struct ShellState {
    shell::InputQueue input;
    shell::ShellServices services;
    realtime::RenderLoop* loop = nullptr;
    bool fullscreen = false;
    HWND output_hwnd = nullptr;
    WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};
    LONG_PTR style = 0;
};
ShellState* g_shell = nullptr;

ImGuiKey vk_to_imgui_key(WPARAM vk) {
    if (vk >= '0' && vk <= '9') return static_cast<ImGuiKey>(ImGuiKey_0 + (vk - '0'));
    if (vk >= 'A' && vk <= 'Z') return static_cast<ImGuiKey>(ImGuiKey_A + (vk - 'A'));
    if (vk >= VK_F1 && vk <= VK_F12) return static_cast<ImGuiKey>(ImGuiKey_F1 + (vk - VK_F1));
    switch (vk) {
    case VK_TAB: return ImGuiKey_Tab;
    case VK_LEFT: return ImGuiKey_LeftArrow;
    case VK_RIGHT: return ImGuiKey_RightArrow;
    case VK_UP: return ImGuiKey_UpArrow;
    case VK_DOWN: return ImGuiKey_DownArrow;
    case VK_PRIOR: return ImGuiKey_PageUp;
    case VK_NEXT: return ImGuiKey_PageDown;
    case VK_HOME: return ImGuiKey_Home;
    case VK_END: return ImGuiKey_End;
    case VK_INSERT: return ImGuiKey_Insert;
    case VK_DELETE: return ImGuiKey_Delete;
    case VK_BACK: return ImGuiKey_Backspace;
    case VK_SPACE: return ImGuiKey_Space;
    case VK_RETURN: return ImGuiKey_Enter;
    case VK_ESCAPE: return ImGuiKey_Escape;
    case VK_CONTROL: return ImGuiKey_LeftCtrl;
    case VK_SHIFT: return ImGuiKey_LeftShift;
    case VK_MENU: return ImGuiKey_LeftAlt;
    case VK_OEM_PERIOD: return ImGuiKey_Period;
    case VK_OEM_COMMA: return ImGuiKey_Comma;
    case VK_OEM_MINUS: return ImGuiKey_Minus;
    default: return ImGuiKey_None;
    }
}

void push_input(const shell::InputEvent& ev) {
    if (g_shell) g_shell->input.try_push(ev); // drop on overflow: GUI input is not critical
}

void push_key(WPARAM vk, bool down) {
    using T = shell::InputEvent::Type;
    // Modifier state is sampled here, on the window's thread, where GetKeyState is valid.
    push_input({T::Key, ImGuiMod_Ctrl, (GetKeyState(VK_CONTROL) & 0x8000) != 0});
    push_input({T::Key, ImGuiMod_Shift, (GetKeyState(VK_SHIFT) & 0x8000) != 0});
    push_input({T::Key, ImGuiMod_Alt, (GetKeyState(VK_MENU) & 0x8000) != 0});
    if (const ImGuiKey key = vk_to_imgui_key(vk); key != ImGuiKey_None) push_input({T::Key, key, down});
}

void toggle_fullscreen(HWND hwnd) {
    ShellState& s = *g_shell;
    if (!s.fullscreen) {
        s.style = GetWindowLongPtrW(hwnd, GWL_STYLE);
        GetWindowPlacement(hwnd, &s.placement);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi);
        SetWindowLongPtrW(hwnd, GWL_STYLE, (s.style & ~WS_OVERLAPPEDWINDOW) | WS_POPUP);
        SetWindowPos(hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
    } else {
        SetWindowLongPtrW(hwnd, GWL_STYLE, s.style);
        SetWindowPlacement(hwnd, &s.placement);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }
    s.fullscreen = !s.fullscreen;
}

// Projector window: borderless, covers one monitor, shows only the program output. Keys pressed
// while it has focus are forwarded so shortcuts (Tab, F11, Ctrl+Z) keep working.
LRESULT CALLBACK output_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_KEYDOWN:
    case WM_KEYUP:
        push_key(wp, msg == WM_KEYDOWN);
        return 0;
    case WM_CLOSE:
        if (g_shell && g_shell->loop) g_shell->loop->request_output_close();
        return 0;
    case WM_SETCURSOR:
        SetCursor(nullptr); // no mouse cursor on the projector
        return TRUE;
    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

void open_output_window(HWND owner) {
    ShellState& s = *g_shell;
    if (s.output_hwnd || !s.loop) return;
    const RECT r = s.services.output_rect;
    s.output_hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, L"VJJJJ.Output", L"VJJJJ Output", WS_POPUP | WS_VISIBLE, r.left, r.top,
                                    r.right - r.left, r.bottom - r.top, owner, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!s.output_hwnd) return;
    s.services.output_open.store(true);
    s.loop->request_output(s.output_hwnd, static_cast<std::uint32_t>(r.right - r.left), static_cast<std::uint32_t>(r.bottom - r.top));
}

// Enables the IME only while an ImGui text field is active (so typing shortcuts in Japanese input
// mode still works) and keeps its composition/candidate windows at the text cursor.
void update_ime(HWND hwnd, shell::ShellServices& s) {
    const bool visible = s.ime_visible.load();
    ImmAssociateContextEx(hwnd, nullptr, visible ? IACE_DEFAULT : 0);
    if (!visible) return;
    if (HIMC imc = ImmGetContext(hwnd)) {
        const POINT pos{s.ime_x.load(), s.ime_y.load()};
        COMPOSITIONFORM cf{};
        cf.dwStyle = CFS_FORCE_POSITION;
        cf.ptCurrentPos = pos;
        ImmSetCompositionWindow(imc, &cf);
        CANDIDATEFORM cand{};
        cand.dwStyle = CFS_CANDIDATEPOS;
        cand.ptCurrentPos = {pos.x, pos.y + s.ime_line_height.load()};
        ImmSetCandidateWindow(imc, &cand);
        ImmReleaseContext(hwnd, imc);
    }
}

// Clipboard (window thread): cache the text whenever it changes; publish text from the GUI.
void read_clipboard(HWND hwnd, shell::ShellServices& s) {
    for (int attempt = 0; attempt < 5; ++attempt) {
        if (OpenClipboard(hwnd)) break;
        if (attempt == 4) return; // another program keeps it open; the next change retries
        Sleep(10);
    }
    std::string text;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (const auto* w = static_cast<const wchar_t*>(GlobalLock(h))) {
            const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
            if (n > 1) {
                text.resize(static_cast<std::size_t>(n - 1));
                WideCharToMultiByte(CP_UTF8, 0, w, -1, text.data(), n, nullptr, nullptr);
            }
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    std::scoped_lock lock(s.clip_mutex);
    s.clip_text = std::move(text);
}

void write_clipboard(HWND hwnd, shell::ShellServices& s) {
    std::string text;
    {
        std::scoped_lock lock(s.clip_mutex);
        text = s.clip_out;
    }
    const int n = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, static_cast<SIZE_T>(n) * sizeof(wchar_t));
    if (!mem) return;
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, static_cast<wchar_t*>(GlobalLock(mem)), n);
    GlobalUnlock(mem);
    if (!OpenClipboard(hwnd)) {
        GlobalFree(mem);
        return;
    }
    EmptyClipboard();
    if (!SetClipboardData(CF_UNICODETEXT, mem)) GlobalFree(mem); // on success the system owns it
    CloseClipboard();
}

std::string to_utf8(const wchar_t* w);

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    using T = shell::InputEvent::Type;
    switch (msg) {
    case WM_SIZE:
        if (g_shell && g_shell->loop) g_shell->loop->request_resize(LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_MOUSEMOVE: push_input({T::MousePos, GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}); return 0;
    case WM_LBUTTONDOWN: SetCapture(hwnd); push_input({T::MouseButton, 0, 1}); return 0;
    case WM_LBUTTONUP: ReleaseCapture(); push_input({T::MouseButton, 0, 0}); return 0;
    case WM_RBUTTONDOWN: push_input({T::MouseButton, 1, 1}); return 0;
    case WM_RBUTTONUP: push_input({T::MouseButton, 1, 0}); return 0;
    case WM_MBUTTONDOWN: push_input({T::MouseButton, 2, 1}); return 0;
    case WM_MBUTTONUP: push_input({T::MouseButton, 2, 0}); return 0;
    case WM_MOUSEWHEEL:
        push_input({T::MouseWheel, 0, 0, static_cast<float>(GET_WHEEL_DELTA_WPARAM(wp)) / WHEEL_DELTA});
        return 0;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        push_key(wp, true);
        if (msg == WM_SYSKEYDOWN) break; // let Alt+F4 through
        return 0;
    case WM_KEYUP:
    case WM_SYSKEYUP:
        push_key(wp, false);
        if (msg == WM_SYSKEYUP) break;
        return 0;
    case WM_CHAR: // UTF-16 code units; IME results arrive here too (DefWindowProc: WM_IME_CHAR -> WM_CHAR)
        if (wp > 0 && wp < 0x10000) push_input({T::Char, static_cast<std::int32_t>(wp)});
        return 0;
    case WM_DROPFILES:
        if (g_shell) {
            auto* drop = reinterpret_cast<HDROP>(wp);
            std::vector<std::string> files;
            const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
            for (UINT i = 0; i < count; ++i) {
                wchar_t buf[MAX_PATH * 4];
                if (DragQueryFileW(drop, i, buf, static_cast<UINT>(std::size(buf)))) files.push_back(to_utf8(buf));
            }
            POINT pt{};
            DragQueryPoint(drop, &pt);
            DragFinish(drop);
            std::scoped_lock lock(g_shell->services.drop_mutex);
            auto& s = g_shell->services;
            s.dropped.insert(s.dropped.end(), files.begin(), files.end());
            s.drop_point = pt;
            s.drop_ready.store(true, std::memory_order_release);
        }
        return 0;
    case WM_CLIPBOARDUPDATE:
        if (g_shell) read_clipboard(hwnd, g_shell->services);
        return 0;
    case shell::WM_VJ_WRITE_FILES:
        if (g_shell) g_shell->services.flush_writes();
        return 0;
    case shell::WM_VJ_CLIPBOARD:
        if (g_shell) write_clipboard(hwnd, g_shell->services);
        return 0;
    case shell::WM_VJ_IME:
        if (g_shell) update_ime(hwnd, g_shell->services);
        return 0;
    case WM_SETFOCUS: push_input({T::Focus, 1}); return 0;
    case WM_KILLFOCUS: push_input({T::Focus, 0}); return 0;
    case shell::WM_VJ_DIALOG:
        if (g_shell) shell::run_dialog(g_shell->services);
        return 0;
    case shell::WM_VJ_FULLSCREEN:
        if (g_shell) toggle_fullscreen(hwnd);
        return 0;
    case shell::WM_VJ_OUTPUT:
        if (g_shell && g_shell->loop) {
            if (wp == 1) {
                open_output_window(hwnd); // ignored while one is open: the GUI closes it first
            } else {
                g_shell->loop->request_output_close();
            }
        }
        return 0;
    case shell::WM_VJ_OUTPUT_CLOSED:
        if (g_shell && reinterpret_cast<HWND>(wp) == g_shell->output_hwnd) {
            DestroyWindow(g_shell->output_hwnd);
            g_shell->output_hwnd = nullptr;
            g_shell->services.output_open.store(false);
        }
        return 0;
    case WM_CLOSE:
        if (g_shell && g_shell->loop) g_shell->loop->request_stop();
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

std::string to_utf8(const wchar_t* w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(n > 0 ? n - 1 : 0), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

bool parse_args(int argc, wchar_t** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = to_utf8(argv[i]);
        auto next = [&]() -> std::string { return i + 1 < argc ? to_utf8(argv[++i]) : std::string(); };
        if (arg == "--warp") o.warp = true;
        else if (arg == "--no-debug-layer") o.debug_layer = false;
        else if (arg == "--debug-layer") o.debug_layer = true;
        else if (arg == "--gpu-validation") o.gpu_validation = true;
        else if (arg == "--no-vsync") o.vsync = false;
        else if (arg == "--no-audio") o.audio = false;
        else if (arg == "--no-session") o.session = false;
        else if (arg == "--no-midi") o.midi = false;
        else if (arg == "--no-shader-cache") o.shader_cache = false;
        else if (arg == "--frames-in-flight") {
            const std::string v = next();
            std::from_chars(v.data(), v.data() + v.size(), o.frames_in_flight);
        } else if (arg == "--run-seconds") {
            const std::string v = next();
            std::from_chars(v.data(), v.data() + v.size(), o.run_seconds);
        } else if (arg == "--stats-out") o.stats_out = next();
        else if (arg == "--shaders") o.shaders = next();
        else if (arg == "--record") o.record = next();
        else if (arg == "--edit-storm") o.edit_storm = true;
        else if (arg == "--play") o.play = true;
        else if (arg == "--hide-gui") o.hide_gui = true;
        else if (arg == "--output") {
            const std::string v = next();
            std::from_chars(v.data(), v.data() + v.size(), o.output_monitor);
        }
        else if (!arg.starts_with("--") && o.project.empty()) o.project = arg;
        else {
            VJ_LOG_ERROR("unknown argument: {}", arg);
            return false;
        }
    }
    return true;
}

fs::path find_shader_dir(const Options& o) {
    if (!o.shaders.empty()) return fs::path(std::u8string(o.shaders.begin(), o.shaders.end()));
#ifdef VJJJJ_SOURCE_SHADER_DIR
    // Development builds edit the shaders in the source tree, so hot reload changes the real files.
    if (fs::exists(fs::path(VJJJJ_SOURCE_SHADER_DIR) / "builtin")) return fs::path(VJJJJ_SOURCE_SHADER_DIR);
#endif
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    return fs::path(exe).parent_path() / "shaders";
}

const char* exit_name(realtime::LoopExit e) {
    switch (e) {
    case realtime::LoopExit::Running: return "running";
    case realtime::LoopExit::Requested: return "requested";
    case realtime::LoopExit::TimeElapsed: return "time_elapsed";
    case realtime::LoopExit::Error: return "error";
    }
    return "?";
}

std::string json_escape(std::string_view s) {
    std::string out;
    for (char c : s) {
        if (c == '"' || c == '\\') out.push_back('\\');
        if (static_cast<unsigned char>(c) >= 0x20) out.push_back(c);
    }
    return out;
}

std::string build_report(const Options& o, rhi::Device& dev, realtime::RenderLoop& loop, std::uint32_t w, std::uint32_t h) {
    realtime::FrameStats& st = loop.stats();
    const realtime::IntervalSummary s = st.run_summary();
    std::string slow = "[";
    const std::size_t logged = std::min<std::size_t>(st.slow_intervals(), realtime::FrameStats::kSlowLog);
    for (std::size_t i = 0; i < logged; ++i) {
        slow += std::format("{}{{\"frame\": {}, \"ms\": {:.3f}}}", i ? ", " : "", st.slow_log()[i].frame, st.slow_log()[i].interval_ms);
    }
    slow += "]";
    return std::format(
        "{{\n"
        "  \"adapter\": \"{}\",\n"
        "  \"output\": [{}, {}],\n"
        "  \"vsync\": {},\n"
        "  \"frames_in_flight\": {},\n"
        "  \"exit\": \"{}\",\n"
        "  \"frames\": {},\n"
        "  \"refresh_period_ms\": {:.4f},\n"
        "  \"interval_ms\": {{ \"p50\": {:.4f}, \"p95\": {:.4f}, \"p99\": {:.4f}, \"p999\": {:.4f}, \"max\": {:.4f} }},\n"
        "  \"interval_log_truncated\": {},\n"
        "  \"missed_refreshes_dxgi\": {},\n"
        "  \"slow_intervals\": {},\n"
        "  \"slow_interval_log\": {},\n"
        "  \"cpu_ms_max\": {:.4f},\n"
        "  \"gpu_ms_max\": {:.4f},\n"
        "  \"validation_active\": {},\n"
        "  \"validation_errors\": {},\n"
        "  \"validation_warnings\": {}\n"
        "}}\n",
        json_escape(dev.adapter_name()), w, h, o.vsync, o.frames_in_flight, exit_name(loop.exit_reason()), st.frames(),
        st.refresh_period_ms(), s.p50, s.p95, s.p99, s.p999, s.max, st.run_log_truncated(), st.missed_refreshes(),
        st.slow_intervals(), slow, st.cpu_ms_max(), st.gpu_ms_max(), dev.validation_active(), dev.validation_errors(),
        dev.validation_warnings());
}

// Starts recording a few frames after start-up (verification runs: --record).
class AutoRecord final : public app::Overlay {
public:
    AutoRecord(app::Overlay& inner, std::string path) : inner_(inner), path_(std::move(path)) {}
    bool on_start(app::App& a, const realtime::RendererInit& init) override { return inner_.on_start(a, init); }
    void draw(app::App& a, realtime::FrameContext& ctx) override {
        if (!started_ && ctx.engine_time > 1.0) {
            const doc::Settings& s = a.doc().settings;
            a.recorder().start(path_, s.width, s.height, static_cast<int>(s.fps), a.engine_time());
            started_ = true;
        }
        inner_.draw(a, ctx);
    }
    void on_stop() override { inner_.on_stop(); }

private:
    app::Overlay& inner_;
    std::string path_;
    bool started_ = false;
};

// --edit-storm: performs a structural or parameter edit every 100 ms while the output runs
// (ROADMAP.md M1 acceptance: live edits must not drop frames). Uses only public commands.
class EditStorm final : public app::Overlay {
public:
    explicit EditStorm(app::Overlay& inner) : inner_(inner) {}
    bool on_start(app::App& a, const realtime::RendererInit& init) override { return inner_.on_start(a, init); }
    void on_stop() override { inner_.on_stop(); }
    void draw(app::App& a, realtime::FrameContext& ctx) override {
        if (ctx.engine_time - last_ >= 0.1 && ctx.engine_time > 1.0) {
            last_ = ctx.engine_time;
            step(a);
        }
        inner_.draw(a, ctx);
    }
    int edits = 0;

private:
    void step(app::App& a) {
        const doc::Document& d = a.doc();
        const doc::Node* blend = nullptr;
        for (const doc::Node& n : d.nodes)
            if (n.type == "vjjjj.mix.blend") blend = &n;
        if (!blend) return;
        auto& s = a.session();
        switch (edits % 5) {
        case 0: // add a generator and wire it into the blend's second input
            extra_ = doc::ObjectId::generate();
            s.submit(doc::add_node(extra_, (edits / 5) % 2 ? "vjjjj.gen.plasma" : "vjjjj.gen.shape", 0, 400));
            s.submit(doc::connect(extra_, blend->id, "b"));
            break;
        case 1: s.submit(doc::set_param(blend->id, "mode", doc::Value::number(static_cast<float>((edits / 5) % 8)))); break;
        case 2: s.submit(doc::set_bypass(blend->id, true)); break;
        case 3: s.submit(doc::set_bypass(blend->id, false)); break;
        case 4: // remove it again (the blend input falls back to unconnected)
            if (extra_.valid()) s.submit(doc::remove_node(extra_));
            break;
        }
        ++edits;
    }
    app::Overlay& inner_;
    double last_ = 0.0;
    doc::ObjectId extra_;
};

// The executable uses the Windows subsystem, so no console window appears when it is started from
// Explorer. If the parent redirected stderr (pipe/file) the CRT already writes there; if it was
// started from a terminal, attach to that terminal's console so logs and the report still appear.
bool connect_console() {
    const HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
    if (h && h != INVALID_HANDLE_VALUE) {
        const DWORD type = GetFileType(h);
        if (type == FILE_TYPE_DISK || type == FILE_TYPE_PIPE) return true;
    }
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) return false;
    FILE* f = nullptr;
    freopen_s(&f, "CONOUT$", "w", stdout);
    freopen_s(&f, "CONOUT$", "w", stderr);
    return true;
}

fs::path default_log_path() {
    PWSTR base = nullptr;
    fs::path p;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) p = fs::path(base) / L"VJJJJ" / L"vjjjj.log";
    CoTaskMemFree(base);
    return p;
}

// A start-up failure must be visible even without a console. Timed verification runs
// (--run-seconds) never block on a dialog.
bool g_interactive = true;
int fail(const std::string& message) {
    VJ_LOG_ERROR("{}", message);
    if (g_interactive) {
        const int n = MultiByteToWideChar(CP_UTF8, 0, message.c_str(), -1, nullptr, 0);
        std::wstring w(static_cast<std::size_t>(n), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, message.c_str(), -1, w.data(), n);
        const fs::path log = core::log_file_path();
        if (!log.empty()) w = w.c_str() + (L"\n\nLog: " + log.wstring());
        MessageBoxW(nullptr, w.c_str(), L"VJJJJ", MB_OK | MB_ICONERROR);
    }
    return 1;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    connect_console();
    if (const fs::path log = default_log_path(); !log.empty()) core::set_log_file(log);
    Options opt;
    if (!parse_args(argc, argv, opt)) return fail("Invalid command line. See the log for the unknown argument.");
    g_interactive = opt.run_seconds <= 0.0;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE); // file dialogs

    auto shell_state = std::make_unique<ShellState>();
    g_shell = shell_state.get();

    const fs::path shader_dir = find_shader_dir(opt);
    // Compiled shaders are cached per user (VJJJJ_SHADER_CACHE_DIR overrides the folder).
    fs::path shader_cache;
    if (opt.shader_cache) {
        wchar_t* v = nullptr;
        std::size_t len = 0;
        if (_wdupenv_s(&v, &len, L"VJJJJ_SHADER_CACHE_DIR") == 0 && v) shader_cache = v;
        else if (std::free(v), v = nullptr; _wdupenv_s(&v, &len, L"LOCALAPPDATA") == 0 && v) shader_cache = fs::path(v) / L"VJJJJ" / L"shader-cache";
        std::free(v);
    }
    // Last session (ADR-042): %LOCALAPPDATA%\VJJJJ\session. Timed verification runs only use it
    // when VJJJJ_WORKSPACE_DIR points them at a scratch folder, so they never replace the owner's.
    fs::path session_dir;
    if (opt.session) {
        wchar_t* v = nullptr;
        std::size_t len = 0;
        if (_wdupenv_s(&v, &len, L"VJJJJ_WORKSPACE_DIR") == 0 && v) session_dir = fs::path(v) / L"session";
        else if (std::free(v), v = nullptr; opt.run_seconds <= 0.0 && _wdupenv_s(&v, &len, L"LOCALAPPDATA") == 0 && v)
            session_dir = fs::path(v) / L"VJJJJ" / L"session";
        std::free(v);
    }
    app::App application({shader_dir, opt.project, opt.audio, opt.midi, shader_cache, session_dir});
    std::string err;
    if (!application.init(err)) return fail(err);
    VJ_LOG_INFO("shaders: {}", shader_dir.string());

    const HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{sizeof(wc)};
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    // The small (title bar / taskbar) icon from its own 16 px image, not a scaled-down 256 px one.
    wc.hIconSm = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                               GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    if (!wc.hIconSm) wc.hIconSm = wc.hIcon;
    wc.lpszClassName = L"VJJJJ.Dev";
    RegisterClassExW(&wc);
    WNDCLASSEXW oc{sizeof(oc)};
    oc.lpfnWndProc = output_proc;
    oc.hInstance = inst;
    oc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    oc.lpszClassName = L"VJJJJ.Output";
    RegisterClassExW(&oc);

    RECT rc{0, 0, 1600, 900};
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"VJJJJ", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                                rc.right - rc.left, rc.bottom - rc.top, nullptr, nullptr, inst, nullptr);
    if (!hwnd) return fail("Could not create the main window.");
    shell_state->services.hwnd = hwnd;
    AddClipboardFormatListener(hwnd);
    DragAcceptFiles(hwnd, TRUE);
    read_clipboard(hwnd, shell_state->services);
    ShowWindow(hwnd, SW_SHOW);
    RECT client{};
    GetClientRect(hwnd, &client);

    auto device = rhi::Device::create({.debug_layer = opt.debug_layer, .gpu_validation = opt.gpu_validation, .use_warp = opt.warp});
    if (!device) return fail("Could not start Direct3D 12: " + device.error());
    auto swapchain = rhi::Swapchain::create(**device, {.hwnd = hwnd,
                                                       .width = static_cast<std::uint32_t>(client.right),
                                                       .height = static_cast<std::uint32_t>(client.bottom),
                                                       .buffer_count = 3,
                                                       .max_frame_latency = opt.frames_in_flight});
    if (!swapchain) return fail("Could not create the swap chain: " + swapchain.error());

    shell::Gui gui(shell_state->input, shell_state->services, opt.vsync, !opt.hide_gui);
    AutoRecord auto_record(gui, opt.record);
    app::Overlay* overlay = opt.record.empty() ? static_cast<app::Overlay*>(&gui) : &auto_record;
    EditStorm storm(*overlay);
    if (opt.edit_storm) overlay = &storm;
    application.set_overlay(overlay);
    application.transport.playing = opt.play; // render thread not started yet
    realtime::RenderLoop loop(**device, **swapchain, application,
                              {.frames_in_flight = opt.frames_in_flight, .vsync = opt.vsync, .run_seconds = opt.run_seconds});
    shell_state->loop = &loop;
    loop.on_output_closed = [hwnd](HWND closed) { PostMessageW(hwnd, shell::WM_VJ_OUTPUT_CLOSED, reinterpret_cast<WPARAM>(closed), 0); };
    loop.start();
    if (opt.output_monitor >= 0) {
        const auto monitors = shell::list_monitors();
        if (opt.output_monitor < static_cast<int>(monitors.size())) {
            shell_state->services.open_output(monitors[static_cast<std::size_t>(opt.output_monitor)].rect);
        } else {
            VJ_LOG_WARN("--output {}: only {} monitor(s)", opt.output_monitor, monitors.size());
        }
    }

    MSG msg{};
    bool quit = false;
    while (!quit) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                quit = true;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (quit) break;
        if (!loop.running()) {
            DestroyWindow(hwnd);
            continue;
        }
        MsgWaitForMultipleObjectsEx(0, nullptr, 100, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }

    loop.request_stop();
    loop.join();
    shell_state->loop = nullptr;

    std::string report = build_report(opt, **device, loop, (*swapchain)->width(), (*swapchain)->height());
    if (opt.edit_storm) report.insert(report.size() - 3, std::format(",\n  \"edits\": {}", storm.edits));
    std::fputs(report.c_str(), stdout);
    if (!opt.stats_out.empty()) std::ofstream(opt.stats_out, std::ios::binary) << report;

    const bool loop_error = loop.exit_reason() == realtime::LoopExit::Error;
    const bool validation_error = (*device)->validation_errors() > 0;
    g_shell = nullptr;
    CoUninitialize();
    if (loop_error) return 2;
    if (validation_error) return 3;
    return 0;
}
