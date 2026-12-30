#pragma once

// Everything in fits_core that depends on the operating system.
//
// The rest of the library is portable C++17 and must stay that way: paths cross
// the public API as std::filesystem::path (UTF-16 on Windows, bytes on Linux),
// and any system call goes through one of these functions, implemented once in
// platform_win.cpp and once in platform_posix.cpp.

#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <string>

namespace fitsx::platform {

// Product name stamped into exported files (PROGRAM / HISTORY).
#ifdef _WIN32
inline constexpr const char* kProductName = "WinStellar";
#else
inline constexpr const char* kProductName = "NuxStellar";
#endif

// Open for binary reading. Null on failure.
[[nodiscard]] std::FILE* open_read(const std::filesystem::path& path);

// Size of an open file, leaving it positioned at the start. Negative on error.
// 64-bit on purpose: stacked masters routinely exceed 2 GB.
[[nodiscard]] long long file_size(std::FILE* f);

// 64-bit absolute seek.
[[nodiscard]] bool seek_to(std::FILE* f, unsigned long long offset);

// Hint that only small, spread-out parts of the file will be read, so the
// system does not fetch what lies between them. Never fails.
void expect_scattered_reads(std::FILE* f);

// Ask the system to start reading this range in the background. Never fails.
void prefetch(std::FILE* f, unsigned long long offset, unsigned long long size);

// UTF-8 form of a path, for SQLite.
[[nodiscard]] std::string to_utf8(const std::filesystem::path& path);

// Path in the encoding CFITSIO's fopen expects. False when the path cannot be
// expressed that way, which only happens on Windows (ANSI code page).
[[nodiscard]] bool cfitsio_path(const std::filesystem::path& path, std::string& out);

// Location of the shared analysis cache, creating its directory if needed.
// Empty when the environment gives nowhere to put it. WINSTELLAR_CACHE_DB
// overrides it on every platform so tests never touch the user's own cache.
[[nodiscard]] std::filesystem::path cache_db_path();

// Temp name next to `dest`, so the final rename stays on one volume and is
// therefore atomic. Unique per process and per call time.
[[nodiscard]] std::filesystem::path temp_sibling(const std::filesystem::path& dest);

[[nodiscard]] bool file_exists(const std::filesystem::path& path);

// Create or truncate `path` and write the whole buffer.
[[nodiscard]] bool write_all(const std::filesystem::path& path, const void* data, size_t size);

// Copy to a destination that must not exist yet.
[[nodiscard]] bool copy_to_new(const std::filesystem::path& from, const std::filesystem::path& to);

// Rename over `to`, replacing it if present.
[[nodiscard]] bool move_replace(const std::filesystem::path& from, const std::filesystem::path& to);

// Best-effort delete.
void remove_file(const std::filesystem::path& path);

}  // namespace fitsx::platform
