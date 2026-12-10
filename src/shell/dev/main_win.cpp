// VJJJJ development shell, Windows entry point (Win32 window, message loop, DXGI swap chain).
// The shared parts (options, report, verification overlays) are in main_common.cpp.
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
#include "main_common.hpp"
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
using shell::Options;
namespace fs = std::filesystem;

namespace {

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
    const shell::Rect r = s.services.output_rect;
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
            s.drop_point = {pt.x, pt.y};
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
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) args.push_back(to_utf8(argv[i]));
    if (!shell::parse_args(args, opt)) return fail("Invalid command line. See the log for the unknown argument.");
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
    shell_state->services.post_message = [](void* h, unsigned m, std::uintptr_t w) { PostMessageW(static_cast<HWND>(h), m, w, 0); };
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
    shell::AutoRecord auto_record(gui, opt.record);
    app::Overlay* overlay = opt.record.empty() ? static_cast<app::Overlay*>(&gui) : &auto_record;
    shell::EditStorm storm(*overlay);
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

    std::string report = shell::build_report(opt, **device, loop, (*swapchain)->width(), (*swapchain)->height());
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
