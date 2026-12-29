#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace agent_world {

// Provider payloads, SQLite and the UI exchange UTF-8 in std::string. Keep the
// native filesystem encoding at this boundary, including wide paths on Windows.
inline std::filesystem::path path_from_utf8(std::string_view text) {
#if defined(__cpp_lib_char8_t)
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
#else
    return std::filesystem::u8path(text.begin(), text.end());
#endif
}

namespace path_detail {
inline std::string bytes(std::string text) { return text; }
#if defined(__cpp_lib_char8_t)
inline std::string bytes(const std::u8string& text) {
    return {reinterpret_cast<const char*>(text.data()), text.size()};
}
#endif
}  // namespace path_detail

inline std::string path_utf8(const std::filesystem::path& path) {
    return path_detail::bytes(path.u8string());
}

inline std::string generic_path_utf8(const std::filesystem::path& path) {
    return path_detail::bytes(path.generic_u8string());
}

}  // namespace agent_world
