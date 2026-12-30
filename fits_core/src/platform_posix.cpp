#include "platform.h"

#include <fcntl.h>
#include <sys/types.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <system_error>

namespace fs = std::filesystem;

namespace fitsx::platform {

std::FILE* open_read(const fs::path& path) { return std::fopen(path.c_str(), "rb"); }

long long file_size(std::FILE* f) {
    if (::fseeko(f, 0, SEEK_END) != 0) return -1;
    const off_t size = ::ftello(f);
    if (::fseeko(f, 0, SEEK_SET) != 0) return -1;
    return static_cast<long long>(size);
}

bool seek_to(std::FILE* f, unsigned long long offset) {
    return ::fseeko(f, static_cast<off_t>(offset), SEEK_SET) == 0;
}

void expect_scattered_reads(std::FILE* f) {
    (void)::posix_fadvise(::fileno(f), 0, 0, POSIX_FADV_RANDOM);
}

void prefetch(std::FILE* f, unsigned long long offset, unsigned long long size) {
    (void)::posix_fadvise(::fileno(f), static_cast<off_t>(offset), static_cast<off_t>(size),
                          POSIX_FADV_WILLNEED);
}

std::string to_utf8(const fs::path& path) { return path.native(); }

bool cfitsio_path(const fs::path& path, std::string& out) {
    out = path.native();
    return !out.empty();
}

fs::path cache_db_path() {
    if (const char* override_ = std::getenv("WINSTELLAR_CACHE_DB"); override_ && *override_) {
        return override_;
    }
    // XDG base directory spec: a relative XDG_CACHE_HOME must be ignored.
    fs::path base;
    if (const char* xdg = std::getenv("XDG_CACHE_HOME"); xdg && *xdg == '/') {
        base = xdg;
    } else if (const char* home = std::getenv("HOME"); home && *home) {
        base = fs::path(home) / ".cache";
    } else {
        return {};
    }
    const fs::path dir = base / "nuxstellar";
    std::error_code ec;
    fs::create_directories(dir, ec);   // a failure surfaces when SQLite opens it
    return dir / "analysis_cache.db";
}

fs::path temp_sibling(const fs::path& dest) {
    const auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
    fs::path out = dest;
    out += ".winstellar-tmp-" + std::to_string(::getpid()) + "-" + std::to_string(ticks);
    return out;
}

bool file_exists(const fs::path& path) {
    std::error_code ec;
    return fs::exists(path, ec);
}

bool write_all(const fs::path& path, const void* data, size_t size) {
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const bool wrote = std::fwrite(data, 1, size, f) == size;
    // fclose flushes: a full disk is often only reported here.
    return (std::fclose(f) == 0) && wrote;
}

bool copy_to_new(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    return fs::copy_file(from, to, fs::copy_options::none, ec) && !ec;
}

bool move_replace(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    fs::rename(from, to, ec);
    return !ec;
}

void remove_file(const fs::path& path) {
    std::error_code ec;
    fs::remove(path, ec);
}

}  // namespace fitsx::platform
