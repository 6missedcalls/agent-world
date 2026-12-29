#include "chat_files.hpp"
#include "path_utf8.hpp"
#include "raylib.h"

#include <charconv>
#include <fstream>

namespace agent_world::portable_chat {
namespace fs = std::filesystem;

ProjectFile project_file(const std::string& project, std::string target) {
    if (project.empty() || target.empty() || target.size() > 4096) return {};
    if (target.compare(0,7,"file://") == 0) {
        target.erase(0,7);
        if (target.empty() || target[0] != '/') return {};
#ifdef _WIN32
        target.erase(0,1);
#endif
    }
    for (auto i = target.find('%'); i != target.npos; i = target.find('%',i+1)) {
        if (i+3 > target.size()) return {};
        unsigned byte = 0;
        const auto hex = target.data()+i+1;
        const auto converted = std::from_chars(hex,hex+2,byte,16);
        if (converted.ec != std::errc{} || converted.ptr != hex+2) return {};
        target.replace(i,3,1,static_cast<char>(byte));
    }
    if (target.empty() || target.compare(0,2,"//") == 0 || target.front() == '\\') return {};
    for (unsigned char c : target) if (c < 32 || c == 127) return {};
    unsigned line = 0;
    const auto anchor = target.rfind("#L");
    auto suffix = anchor == target.npos ? target.rfind(':') : anchor;
    if (suffix != target.npos && suffix > 1) {
        const auto begin = target.data()+suffix+(anchor == target.npos ? 1 : 2);
        const auto result = std::from_chars(begin,target.data()+target.size(),line);
        if (result.ec != std::errc{} || !line || line > 99999999 ||
            (result.ptr != target.data()+target.size() && *result.ptr != '-' && *result.ptr != ':')) return {};
        target.resize(suffix);
    }
#ifdef _WIN32
    if (target.find(':',2) != target.npos) return {};
#else
    if (target.find(':') != target.npos) return {};
#endif
    try {
        std::error_code ec;
        const auto root = path_from_utf8(project).lexically_normal();
        if (!root.is_absolute() || root == root.root_path()) return {};
        const auto requested = (root / path_from_utf8(target)).lexically_normal();
        const auto relative = requested.lexically_relative(root);
        if (relative.empty() || *relative.begin() == "..") return {};
        const auto base = fs::canonical(root,ec);
        if (ec || base == base.root_path()) return {};
        const auto file = fs::canonical(requested,ec);
        if (ec) return {};
        const auto resolved = file.lexically_relative(base);
        if (resolved.empty() || *resolved.begin() == ".." || !fs::is_regular_file(file,ec)) return {};
        return {file,line};
    } catch (const fs::filesystem_error&) {
        return {};
    }
}

std::string ProjectFile::read() const {
    constexpr auto unavailable = "No text preview available for this project file.";
    std::error_code error;
    const auto size = fs::file_size(path,error);
    if (error || size > 256*1024) return unavailable;
    std::ifstream input(path,std::ios::binary);
    std::string bytes(static_cast<std::size_t>(size),'\0');
    if (!input.read(bytes.data(),static_cast<std::streamsize>(size)) || bytes.find('\0') != bytes.npos)
        return unavailable;
    for (std::size_t i = 0; i < bytes.size();) {
        int count = 0;
        if (GetCodepointNext(bytes.c_str()+i,&count) == '?' && bytes[i] != '?') return unavailable;
        if (count <= 0 || i+count > bytes.size()) return unavailable;
        i += count;
    }
    std::string text;
    text.reserve(bytes.size());
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        if (bytes[i] == '\r' && i+1 < bytes.size() && bytes[i+1] == '\n') continue;
        text += bytes[i];
    }
    return text;
}
}  // namespace agent_world::portable_chat
