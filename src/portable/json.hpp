#pragma once

#include <boost/json.hpp>
#include <string>

namespace agent_world::data {
namespace json = boost::json;

inline json::value decode(const std::string& bytes) {
    boost::system::error_code error;
    return json::parse(bytes, error);
}

inline const json::value& field(const json::value& row, const char* key) {
    static const json::value missing;
    if (row.is_object()) {
        if (auto item = row.as_object().if_contains(key)) return *item;
    }
    return missing;
}

inline std::string text(const json::value& row, const char* key) {
    const auto& item = field(row, key);
    if (!item.is_string() || item.as_string().find('\0') != json::string::npos) return {};
    return std::string(item.as_string().data(), item.as_string().size());
}

inline bool flag(const json::value& row, const char* key) {
    const auto& item = field(row, key);
    return item.is_bool() && item.as_bool();
}

inline std::int64_t number(const json::value& row, const char* key, std::int64_t fallback = 0) {
    const auto& item = field(row, key);
    return item.is_int64() ? item.as_int64() : fallback;
}
}  // namespace agent_world::data
