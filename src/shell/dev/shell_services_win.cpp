#include "shell_services.hpp"

#include <windows.h>

#include "vjjjj/core/log.hpp"

#include <cstdio>
#include <filesystem>
#include <share.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <wrl/client.h>

namespace vjjjj::shell {

using Microsoft::WRL::ComPtr;

namespace {
std::string narrow(const wchar_t* w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(n > 0 ? n - 1 : 0), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}
} // namespace

void run_dialog(ShellServices& s) {
    if (!s.busy.load(std::memory_order_acquire)) return;
    const ShellServices::Request r = s.request;
    std::string result;

    if (r.kind == ShellServices::Dialog::OpenExternal) {
        ShellExecuteW(static_cast<HWND>(s.hwnd), L"open", r.initial.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    } else {
        ComPtr<IFileDialog> dlg;
        const bool open = r.kind == ShellServices::Dialog::OpenFile || r.kind == ShellServices::Dialog::OpenFiles;
        const CLSID clsid = open ? CLSID_FileOpenDialog : CLSID_FileSaveDialog;
        if (SUCCEEDED(CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) {
            COMDLG_FILTERSPEC specs[2] = {{r.filter_name.c_str(), r.filter_spec.c_str()}, {L"All files", L"*.*"}};
            dlg->SetFileTypes(2, specs);
            dlg->SetTitle(r.title.c_str());
            if (!r.default_ext.empty()) dlg->SetDefaultExtension(r.default_ext.c_str());
            if (!r.initial.empty()) dlg->SetFileName(r.initial.c_str());
            if (r.kind == ShellServices::Dialog::OpenFiles) {
                FILEOPENDIALOGOPTIONS opts = 0;
                dlg->GetOptions(&opts);
                dlg->SetOptions(opts | FOS_ALLOWMULTISELECT);
            }
            ComPtr<IFileOpenDialog> multi;
            if (r.kind == ShellServices::Dialog::OpenFiles && SUCCEEDED(dlg.As(&multi)) && SUCCEEDED(dlg->Show(static_cast<HWND>(s.hwnd)))) {
                ComPtr<IShellItemArray> items;
                DWORD count = 0;
                if (SUCCEEDED(multi->GetResults(&items)) && SUCCEEDED(items->GetCount(&count))) {
                    for (DWORD i = 0; i < count; ++i) {
                        ComPtr<IShellItem> item;
                        PWSTR path = nullptr;
                        if (SUCCEEDED(items->GetItemAt(i, &item)) && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                            if (!result.empty()) result += '\n';
                            result += narrow(path);
                            CoTaskMemFree(path);
                        }
                    }
                }
            } else if (r.kind != ShellServices::Dialog::OpenFiles && SUCCEEDED(dlg->Show(static_cast<HWND>(s.hwnd)))) {
                ComPtr<IShellItem> item;
                PWSTR path = nullptr;
                if (SUCCEEDED(dlg->GetResult(&item)) && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                    result = narrow(path);
                    CoTaskMemFree(path);
                }
            }
        }
    }
    s.result = std::move(result);
    s.result_purpose = r.purpose;
    s.done.store(true, std::memory_order_release);
}

} // namespace vjjjj::shell

namespace vjjjj::shell {

std::vector<MonitorInfo> list_monitors() {
    std::vector<MonitorInfo> out;
    EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR m, HDC, LPRECT, LPARAM user) -> BOOL {
            auto& list = *reinterpret_cast<std::vector<MonitorInfo>*>(user);
            MONITORINFOEXW mi{};
            mi.cbSize = sizeof(mi);
            if (!GetMonitorInfoW(m, &mi)) return TRUE;
            MonitorInfo info;
            info.rect = {mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right, mi.rcMonitor.bottom};
            info.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
            info.name = narrow(mi.szDevice);
            DEVMODEW dm{};
            dm.dmSize = sizeof(dm);
            if (EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm)) info.refresh_hz = static_cast<int>(dm.dmDisplayFrequency);
            list.push_back(std::move(info));
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&out));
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
            if (ec) VJ_LOG_WARN("could not copy {} to {}", narrow(w.other.c_str()), narrow(p.c_str()));
            continue;
        }
        if (w.op == FileOp::Rename) {
            std::filesystem::rename(p, w.other, ec);
            if (ec) VJ_LOG_WARN("could not rename {}", narrow(p.c_str()));
            continue;
        }
        if (w.op == FileOp::Recycle) {
            std::wstring from = w.path;
            from.push_back(L'\0'); // double-NUL terminated list
            SHFILEOPSTRUCTW op{};
            op.hwnd = static_cast<HWND>(hwnd);
            op.wFunc = FO_DELETE;
            op.pFrom = from.c_str();
            op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
            if (SHFileOperationW(&op) != 0 || op.fAnyOperationsAborted) VJ_LOG_WARN("could not move {} to the recycle bin", narrow(p.c_str()));
            continue;
        }
        if (w.remove) {
            std::filesystem::remove(p, ec);
            continue;
        }
        std::filesystem::create_directories(p.parent_path(), ec);
        const std::filesystem::path tmp = p.wstring() + L".tmp";
        if (FILE* f = _wfsopen(tmp.c_str(), L"wb", _SH_DENYWR)) {
            const bool ok = std::fwrite(w.text.data(), 1, w.text.size(), f) == w.text.size();
            std::fclose(f);
            if (ok) std::filesystem::rename(tmp, p, ec);
            if (!ok || ec) VJ_LOG_WARN("could not write {}", narrow(p.c_str()));
        }
    }
}

} // namespace vjjjj::shell
