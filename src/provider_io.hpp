#pragma once

#include "character_provider.hpp"
#include "utf8.hpp"

#include <utility>

namespace agent_world::provider {

inline constexpr std::size_t diagnostic_limit = 2048;

// Stderr is arbitrary bytes. A scalar may straddle reads, so sanitize only
// once the last read has arrived. Keep just the tail while the process runs.
inline void append_diagnostic(std::string& tail, const char* bytes, std::size_t count) {
    tail.append(bytes, count);
    if (tail.size() <= diagnostic_limit) return;
    auto cut = tail.size() - diagnostic_limit;
    while (cut < tail.size() && (tail[cut] & 0xc0) == 0x80) ++cut;
    tail.erase(0, cut);
}

inline std::string diagnostic_text(std::string_view bytes) {
    std::string text;
    while (!bytes.empty()) {
        const auto width = bytes.front() == '\0' ? 0 : utf8_width(bytes);
        const auto scalar = width ? bytes.substr(0, width) : std::string_view("\xef\xbf\xbd");
        if (text.size() + scalar.size() > diagnostic_limit) break;
        text.append(scalar);
        bytes.remove_prefix(width ? width : 1);
    }
    return text;
}

inline constexpr auto response_limit_error =
    "Provider response exceeded the 2 MiB line limit. Check the session before retrying.";

// Both transports must reject a long line even when its newline and the
// offending byte arrive together. Never skip a record and await a lost reply.
class ResponseLines {
public:
    template <typename Visit>
    bool feed(std::string_view chunk, Visit visit) {
        constexpr std::size_t limit = 2 * 1024 * 1024;
        while (!chunk.empty()) {
            const auto end = chunk.find('\n');
            const auto fragment = chunk.substr(0, end);
            if (fragment.size() > limit - line_.size()) return false;
            line_.append(fragment);
            if (end == chunk.npos) break;
            visit(line_);
            line_.clear();
            chunk.remove_prefix(end + 1);
        }
        return true;
    }

private:
    std::string line_;
};

// Non-owning view into a JSON object, valid only during its callback.
// Foundation and Boost.JSON keep their native objects local to the transport.
struct Record {
    const void* object;
    explicit operator bool() const { return object != nullptr; }
    Record child(const char* key) const;
    std::vector<std::string> keys() const;
    std::string text(const char* key) const;
    bool flag(const char* key) const;
    bool matches(int request) const;
    bool rows(const char* key, const std::function<void(Record)>& visit) const;
    std::vector<std::string> strings(const char* key) const;
};

bool parse_json(const std::string& bytes, const std::function<void(Record)>& visit);

struct ProcessChannel {
    std::string pending;
    bool done = false;
    // The Gateway helper is tied to the viewer lifetime, not a provider turn.
    bool persistent = false;
    std::function<void()> poll;
    // Short setup probes produce plain text, sometimes without a newline.
    // The caller owns this buffer for the lifetime of the synchronous call.
    std::string* output = nullptr;
    // Nonempty only for the disposable relay check. Replace the child
    // environment without mutating the GUI or concurrent provider sessions.
    std::vector<std::pair<std::string, std::string>> environment;
    // Only setup probes can select a user profile for this child.
    std::pair<std::string, std::string> profile;
    bool capture(const char* data, std::size_t size) {
        if (output->size() + size > 64 * 1024) return false;
        output->append(data, size);
        return true;
    }
};

struct ProcessResult {
    bool ok;
    std::string errors;
};

std::string quote(const std::string& value);
std::string page_request(int request, const std::string& cursor);
ProcessResult run_process(const char* tool, const std::string& project,
                          const std::vector<std::string>& arguments,
                          const std::function<bool()>& canceled, const std::function<void(Record)>& event,
                          ProcessChannel* channel = nullptr);

}  // namespace agent_world::provider
