#include "file_copy.hpp"

#include <windows.h>

namespace vjjjj::app::detail {
namespace {

struct CopyProgress {
    const std::atomic<bool>* cancel;
    std::atomic<std::uint64_t>* bytes_done;
    std::uint64_t base; // bytes of the files finished before this one
};

DWORD CALLBACK on_progress(LARGE_INTEGER, LARGE_INTEGER transferred, LARGE_INTEGER, LARGE_INTEGER, DWORD, DWORD, HANDLE,
                           HANDLE, LPVOID data) {
    auto* p = static_cast<CopyProgress*>(data);
    p->bytes_done->store(p->base + static_cast<std::uint64_t>(transferred.QuadPart), std::memory_order_relaxed);
    return p->cancel->load(std::memory_order_relaxed) ? PROGRESS_CANCEL : PROGRESS_CONTINUE;
}

} // namespace

CopyResult copy_with_progress(const std::filesystem::path& src, const std::filesystem::path& dest, const std::atomic<bool>& cancel,
                              std::atomic<std::uint64_t>& bytes_done, std::uint64_t base) {
    std::filesystem::path part = dest;
    part += L".part";
    CopyProgress progress{&cancel, &bytes_done, base};
    BOOL no_cancel = FALSE;
    const bool copied = CopyFileExW(src.c_str(), part.c_str(), on_progress, &progress, &no_cancel, 0) != 0;
    const DWORD err = copied ? 0 : GetLastError();
    const bool moved = copied && MoveFileExW(part.c_str(), dest.c_str(), MOVEFILE_WRITE_THROUGH) != 0;
    if (moved) return {CopyOutcome::Ok, {}};
    const DWORD e = copied ? GetLastError() : err;
    DeleteFileW(part.c_str());
    if (e == ERROR_REQUEST_ABORTED) return {CopyOutcome::Cancelled, {}};
    return {CopyOutcome::Failed, "error " + std::to_string(e)};
}

} // namespace vjjjj::app::detail
