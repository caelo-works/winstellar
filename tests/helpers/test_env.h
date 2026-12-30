#pragma once

// The few OS services the tests need, so the test files themselves stay
// portable. Temp locations come from std::filesystem::temp_directory_path().

#include <cstdlib>
#include <filesystem>
#include <string>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace wst {

inline int process_id() {
#ifdef _WIN32
    return ::_getpid();
#else
    return static_cast<int>(::getpid());
#endif
}

// Point an environment variable at a path. An empty path clears it.
inline void set_env_path(const char* name, const std::filesystem::path& value) {
#ifdef _WIN32
    const std::wstring wide_name(name, name + std::char_traits<char>::length(name));
    ::_wputenv_s(wide_name.c_str(), value.c_str());
#else
    if (value.empty()) ::unsetenv(name);
    else               ::setenv(name, value.c_str(), 1);
#endif
}

}  // namespace wst
