#include "file_copy.hpp"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <memory>
#include <system_error>
#include <vector>

#include <unistd.h>

namespace vjjjj::app::detail {

CopyResult copy_with_progress(const std::filesystem::path& src, const std::filesystem::path& dest, const std::atomic<bool>& cancel,
                              std::atomic<std::uint64_t>& bytes_done, std::uint64_t base) {
    std::filesystem::path part = dest;
    part += ".part";
    auto fail = [&](CopyOutcome o, std::string why) {
        std::error_code ec;
        std::filesystem::remove(part, ec);
        return CopyResult{o, std::move(why)};
    };
    std::unique_ptr<std::FILE, int (*)(std::FILE*)> in(std::fopen(src.c_str(), "rb"), &std::fclose);
    if (!in) return CopyResult{CopyOutcome::Failed, std::strerror(errno)};
    std::unique_ptr<std::FILE, int (*)(std::FILE*)> out(std::fopen(part.c_str(), "wb"), &std::fclose);
    if (!out) return CopyResult{CopyOutcome::Failed, std::strerror(errno)};
    std::vector<char> buf(1 << 20);
    std::uint64_t done = 0;
    for (;;) {
        if (cancel.load(std::memory_order_relaxed)) {
            out.reset();
            return fail(CopyOutcome::Cancelled, {});
        }
        const std::size_t n = std::fread(buf.data(), 1, buf.size(), in.get());
        if (n > 0 && std::fwrite(buf.data(), 1, n, out.get()) != n) {
            const std::string why = std::strerror(errno);
            out.reset();
            return fail(CopyOutcome::Failed, why);
        }
        done += n;
        bytes_done.store(base + done, std::memory_order_relaxed);
        if (n < buf.size()) {
            if (std::ferror(in.get())) {
                out.reset();
                return fail(CopyOutcome::Failed, "read error");
            }
            break;
        }
    }
    // Write through (like MOVEFILE_WRITE_THROUGH on Windows) before the rename makes it visible.
    if (std::fflush(out.get()) != 0 || ::fsync(::fileno(out.get())) != 0) {
        const std::string why = std::strerror(errno);
        out.reset();
        return fail(CopyOutcome::Failed, why);
    }
    out.reset();
    std::error_code ec;
    std::filesystem::rename(part, dest, ec);
    if (ec) return fail(CopyOutcome::Failed, ec.message());
    return CopyResult{CopyOutcome::Ok, {}};
}

} // namespace vjjjj::app::detail
