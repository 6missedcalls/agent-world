#include "provider_io.hpp"
#include "path_utf8.hpp"
#include "json.hpp"

#include <uv.h>

#include <array>
#include <chrono>
#include <cstdlib>
#include <sstream>
#include <thread>
#ifndef _WIN32
#include "provider_path.hpp"
#endif

namespace agent_world::provider {
using namespace std::chrono_literals;
namespace fs = std::filesystem;
namespace json = boost::json;
namespace {
const json::value& value(Record record) {
    static const json::value empty;
    return record ? *static_cast<const json::value*>(record.object) : empty;
}

#ifdef _WIN32
// Resolve absolute executables before changing cwd. Don't invoke cmd.exe, a
// shell, or a project-local .cmd shim with model IDs or messages as arguments.
std::vector<std::string> command(const std::string& name) {
    if (path_from_utf8(name).is_absolute()) return {name};
    const auto path = _wgetenv(L"PATH");
    std::wistringstream dirs(path ? path : L"");
    std::wstring item;
    constexpr auto separator = L';';
    std::vector<fs::path> locations;
    while (std::getline(dirs, item, separator)) {
        if (item.size() >= 2 && item.front() == '"' && item.back() == '"') item = item.substr(1, item.size()-2);
        if (fs::path(item).is_absolute()) locations.emplace_back(item);
    }
    if (auto home = home_directory(); !home.empty()) locations.push_back(home / ".local/bin");
    for (const auto& dir : locations) {
        std::error_code ec;
        const auto exe = dir / (name + ".exe");
        if (fs::is_regular_file(exe, ec)) return {path_utf8(exe)};
        if (name == "node") continue;
        const auto script = dir / "node_modules" /
            (name == "codex" ? "@openai/codex/bin/codex.js" : "@anthropic-ai/claude-code/cli.js");
        if (fs::is_regular_file(script, ec)) {
            auto node = command("node");
            if (!node.empty()) return {node.front(), path_utf8(script)};
        }
    }
    return {};
}

#else
// uv_spawn reads the array synchronously. Keep both the inherited values and
// the new PATH alive until it returns, without changing other worker threads.
struct ChildEnvironment {
    uv_env_item_t* entries = nullptr;
    int count = 0;
    std::vector<std::string> values;
    std::vector<char*> pointers;

    bool prepare(const std::string& path) {
        if (uv_os_environ(&entries, &count)) return false;
        for (int i = 0; i < count; ++i) {
            if (std::string_view(entries[i].name) != "PATH")
                values.push_back(std::string(entries[i].name) + '=' + entries[i].value);
        }
        values.push_back("PATH=" + path);
        for (auto& value : values) pointers.push_back(value.data());
        pointers.push_back(nullptr);
        return true;
    }
    ~ChildEnvironment() { if (entries) uv_os_free_environ(entries, count); }
};
#endif

// One loop per background provider task. Neither stream IO nor process waits
// participate in the window loop. Buffers survive until their write callbacks.
struct Process {
    uv_loop_t loop{};
    uv_process_t child{};
    uv_pipe_t pipes[3]{};
    uv_write_t write{};
    std::array<char, 8192> buffer{};
    std::string outgoing, errors;
    ProcessChannel* capture = nullptr;
    ResponseLines lines;
    bool oversized = false;
    bool writing = false, exited = false, ok = false, failed = false;
    int readers = 0;
    const std::function<void(Record)>& event;

    explicit Process(const std::function<void(Record)>& callback) : event(callback) {
        if (uv_loop_init(&loop)) throw std::runtime_error("Could not start a provider worker.");
    }
    ~Process() {
        uv_walk(&loop, [](uv_handle_t* handle, void*) {
            if (!uv_is_closing(handle)) uv_close(handle, nullptr);
        }, nullptr);
        uv_run(&loop, UV_RUN_DEFAULT);
        uv_loop_close(&loop);
    }

    void receive(bool diagnostic, const char* bytes, std::size_t size) {
        if (failed) return;
        if (diagnostic) {
            append_diagnostic(errors, bytes, size);
            return;
        }
        if (capture) {
            if (!capture->capture(bytes, size)) failed = oversized = true;
            return;
        }
        if (!lines.feed({bytes, size}, [&](const std::string& line) { parse_json(line, event); })) {
            oversized = true;
            failed = true;
        }
    }

    static void read(uv_stream_t* stream, ssize_t count, const uv_buf_t* buf) {
        auto& p = *static_cast<Process*>(stream->data);
        if (count < 0) {
            --p.readers;
            uv_close(reinterpret_cast<uv_handle_t*>(stream), nullptr);
        } else if (count > 0) {
            try {
                p.receive(stream == reinterpret_cast<uv_stream_t*>(&p.pipes[2]), buf->base,
                          static_cast<std::size_t>(count));
            } catch (...) { p.failed = true; }
        }
    }

    void send(std::string& pending, bool finish) {
        auto handle = reinterpret_cast<uv_handle_t*>(&pipes[0]);
        if (writing || uv_is_closing(handle)) return;
        if (pending.empty()) {
            if (finish) uv_close(handle, nullptr);
            return;
        }
        outgoing = std::move(pending);
        pending.clear();
        auto bytes = uv_buf_init(outgoing.data(), static_cast<unsigned>(outgoing.size()));
        write.data = this;
        writing = true;
        if (uv_write(&write, reinterpret_cast<uv_stream_t*>(&pipes[0]), &bytes, 1,
            [](uv_write_t* req, int status) {
                auto& p = *static_cast<Process*>(req->data);
                p.writing = false;
                if (status < 0) p.failed = true;
                auto* input = reinterpret_cast<uv_handle_t*>(&p.pipes[0]);
                if (p.capture && !uv_is_closing(input)) uv_close(input, nullptr);
            }) < 0) failed = true;
    }
};
}  // namespace

bool parse_json(const std::string& bytes, const std::function<void(Record)>& visit) {
    const auto root = data::decode(bytes);
    if (!root.is_object()) return false;
    visit({&root});
    return true;
}

std::vector<std::string> Record::keys() const {
    std::vector<std::string> result;
    if (const auto& item = value(*this); item.is_object()) {
        for (const auto& field : item.as_object()) {
            const auto key = field.key();
            if (key.find('\0') == key.npos) result.emplace_back(key.data(),key.size());
        }
    }
    return result;
}

Record Record::child(const char* key) const {
    const auto& item = data::field(value(*this), key);
    return {item.is_object() ? &item : nullptr};
}
std::string Record::text(const char* key) const { return data::text(value(*this), key); }
std::vector<std::string> Record::strings(const char* key) const {
    const auto& items = data::field(value(*this), key);
    std::vector<std::string> result;
    if (items.is_array()) {
        for (const auto& item : items.as_array()) {
            if (item.is_string()) result.emplace_back(item.as_string().data(), item.as_string().size());
        }
    }
    return result;
}
bool Record::flag(const char* key) const { return data::flag(value(*this), key); }
bool Record::matches(int request) const { return data::number(value(*this), "id") == request; }
bool Record::rows(const char* key, const std::function<void(Record)>& visit) const {
    const auto& items = data::field(value(*this), key);
    if (!items.is_array()) return false;
    for (const auto& row : items.as_array()) if (row.is_object()) visit({&row});
    return true;
}

std::string quote(const std::string& value) { return json::serialize(json::value(value)); }

std::string page_request(int request, const std::string& cursor) {
    json::object params{{"limit", 100}, {"includeHidden", false}};
    if (!cursor.empty()) params["cursor"] = cursor;
    return json::serialize(json::object{{"id", request}, {"method", "model/list"}, {"params", std::move(params)}});
}

ProcessResult run_process(const char* tool, const std::string& project,
                          const std::vector<std::string>& arguments,
                          const std::function<bool()>& canceled, const std::function<void(Record)>& event,
                          ProcessChannel* channel) {
#ifdef _WIN32
    auto args = command(tool);
#else
    const ProviderPath resolved(tool);
    std::vector<std::string> args;
    if (!resolved.executable.empty()) args.push_back(resolved.executable.string());
#endif
    if (args.empty()) return {false, "Install the provider CLI on PATH and sign in first."};
    args.insert(args.end(), arguments.begin(), arguments.end());
    std::vector<char*> argv;
    for (auto& arg : args) argv.push_back(arg.data());
    argv.push_back(nullptr);
    const auto cwd = channel && !channel->poll ? path_utf8(fs::temp_directory_path()) : project;

    Process p(event);
    if (channel && channel->output) p.capture = channel;
    uv_stdio_container_t io[3]{};
    for (int i = 0; i < 3; ++i) {
        if (uv_pipe_init(&p.loop, &p.pipes[i], 0)) return {false, "Could not create provider pipes."};
        p.pipes[i].data = &p;
        io[i].flags = static_cast<uv_stdio_flags>(UV_CREATE_PIPE | (i ? UV_WRITABLE_PIPE : UV_READABLE_PIPE));
        io[i].data.stream = reinterpret_cast<uv_stream_t*>(&p.pipes[i]);
    }
    uv_process_options_t options{};
    std::vector<std::string> isolated;
    std::vector<char*> variables;
    if (channel && !channel->environment.empty()) {
        for (const auto& item : channel->environment) isolated.push_back(item.first + "=" + item.second);
        for (auto& item : isolated) variables.push_back(item.data());
        variables.push_back(nullptr);
        options.env = variables.data();
    }
#ifndef _WIN32
    ChildEnvironment environment;
    if (!options.env) {
        if (!environment.prepare(resolved.path)) return {false, "Could not prepare the CLI environment."};
        options.env = environment.pointers.data();
    }
#endif
    options.file = argv.front();
    options.args = argv.data();
    options.cwd = cwd.c_str();
    options.stdio_count = 3;
    options.stdio = io;
    options.flags = UV_PROCESS_WINDOWS_HIDE;
    options.exit_cb = [](uv_process_t* child, std::int64_t status, int signal) {
        auto& p = *static_cast<Process*>(child->data);
        p.exited = true;
        p.ok = !status && !signal;
        uv_close(reinterpret_cast<uv_handle_t*>(child), nullptr);
    };
    p.child.data = &p;
    if (const int rc = uv_spawn(&p.loop, &p.child, &options)) return {false, uv_strerror(rc)};
    if (!channel) uv_close(reinterpret_cast<uv_handle_t*>(&p.pipes[0]), nullptr);
    for (int i : {1, 2}) {
        if (uv_read_start(io[i].data.stream, [](uv_handle_t* handle, std::size_t, uv_buf_t* buf) {
            auto& buffer = static_cast<Process*>(handle->data)->buffer;
            *buf = uv_buf_init(buffer.data(), static_cast<unsigned>(buffer.size()));
        }, Process::read)) p.failed = true;
        else ++p.readers;
    }

    using Clock = std::chrono::steady_clock;
    const auto end = Clock::now() + (channel && !channel->poll ? 6s : 30min);
    auto drain = Clock::time_point::max();
    bool stopped = false;
    while (!p.exited || p.readers) {
        uv_run(&p.loop, UV_RUN_NOWAIT);
        const auto now = Clock::now();
        if (p.exited) {
            if (drain == Clock::time_point::max()) drain = now + 2s;
            if (!p.readers || now >= drain) break;
        } else if (!stopped && (canceled() || now >= end || p.failed)) {
            stopped = true;
            uv_process_kill(&p.child, SIGKILL);
        } else if (!stopped) {
            if (channel && !channel->done && channel->poll && channel->pending.empty() && !p.writing)
                channel->poll();
            if (channel) p.send(channel->pending, channel->done);
        }
        std::this_thread::sleep_for(10ms);
    }
    if (p.oversized) return {false, response_limit_error};
    if (p.failed) return {false, "Provider stream failed. Review the conversation before retrying."};
    if (stopped) return {false, canceled() ? "Canceled." : "Provider turn timed out."};
    return {p.ok, diagnostic_text(p.errors)};
}

}  // namespace agent_world::provider
