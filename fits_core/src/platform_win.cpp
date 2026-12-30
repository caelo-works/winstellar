#include "platform.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <utility>

namespace fitsx::platform {

std::FILE* open_read(const std::filesystem::path& path) {
    std::FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0) return nullptr;
    return f;
}

long long file_size(std::FILE* f) {
    // std::ftell returns a 32-bit long on Windows, so a file >= 2 GB would wrap
    // negative. Use the 64-bit variants.
    if (_fseeki64(f, 0, SEEK_END) != 0) return -1;
    const long long size = _ftelli64(f);
    if (_fseeki64(f, 0, SEEK_SET) != 0) return -1;
    return size;
}

bool seek_to(std::FILE* f, unsigned long long offset) {
    return _fseeki64(f, static_cast<long long>(offset), SEEK_SET) == 0;
}

void expect_scattered_reads(std::FILE*) {}   // only settable when opening

void prefetch(std::FILE*, unsigned long long, unsigned long long) {}

std::string to_utf8(const std::filesystem::path& path) {
    const std::wstring& w = path.native();
    if (w.empty()) return {};
    const int n = ::WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()),
                                        nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<size_t>(n), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()),
                          out.data(), n, nullptr, nullptr);
    return out;
}

// CFITSIO opens files with fopen and a narrow path, so a wide path has to
// survive a round trip through the ANSI code page or it cannot be used at all.
// Returns false when any character would be substituted.
bool cfitsio_path(const std::filesystem::path& path, std::string& out) {
    const std::wstring& w = path.native();
    if (w.empty()) return false;
    BOOL used_default = FALSE;
    const int n = ::WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS,
                                        w.c_str(), static_cast<int>(w.size()),
                                        nullptr, 0, nullptr, &used_default);
    if (n <= 0 || used_default) return false;
    std::string narrow(static_cast<size_t>(n), '\0');
    ::WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS,
                          w.c_str(), static_cast<int>(w.size()),
                          narrow.data(), n, nullptr, &used_default);
    if (used_default) return false;

    // Round-trip: a code page can map two different wide chars onto one byte
    // without setting used_default.
    const int back = ::MultiByteToWideChar(CP_ACP, 0, narrow.data(), n, nullptr, 0);
    if (back <= 0) return false;
    std::wstring wide_again(static_cast<size_t>(back), L'\0');
    ::MultiByteToWideChar(CP_ACP, 0, narrow.data(), n, wide_again.data(), back);
    if (wide_again != w) return false;

    out = std::move(narrow);
    return true;
}

std::filesystem::path cache_db_path() {
    if (const wchar_t* override_ = _wgetenv(L"WINSTELLAR_CACHE_DB"); override_ && *override_) {
        return override_;
    }
    const wchar_t* la = _wgetenv(L"LOCALAPPDATA");
    if (!la || !*la) return {};
    const std::wstring dir = std::wstring(la) + L"\\WinStellar";
    ::CreateDirectoryW(dir.c_str(), nullptr);  // OK if it already exists
    return dir + L"\\analysis_cache.db";
}

std::filesystem::path temp_sibling(const std::filesystem::path& dest) {
    wchar_t suffix[64];
    ::swprintf_s(suffix, L".winstellar-tmp-%lu-%llu",
                 static_cast<unsigned long>(::GetCurrentProcessId()),
                 static_cast<unsigned long long>(::GetTickCount64()));
    return dest.native() + suffix;
}

bool file_exists(const std::filesystem::path& path) {
    return ::GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

bool write_all(const std::filesystem::path& path, const void* data, size_t size) {
    HANDLE h = ::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                             CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    const auto* p = static_cast<const uint8_t*>(data);
    size_t left = size;
    bool ok = true;
    while (left > 0) {
        const DWORD chunk = static_cast<DWORD>(std::min<size_t>(left, 4u << 20));
        DWORD wrote = 0;
        if (!::WriteFile(h, p, chunk, &wrote, nullptr) || wrote != chunk) { ok = false; break; }
        p += wrote;
        left -= wrote;
    }
    ::CloseHandle(h);
    return ok;
}

bool copy_to_new(const std::filesystem::path& from, const std::filesystem::path& to) {
    return ::CopyFileW(from.c_str(), to.c_str(), TRUE) != 0;
}

bool move_replace(const std::filesystem::path& from, const std::filesystem::path& to) {
    return ::MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

void remove_file(const std::filesystem::path& path) { ::DeleteFileW(path.c_str()); }

}  // namespace fitsx::platform
