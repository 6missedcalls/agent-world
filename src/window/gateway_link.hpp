#pragma once

#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace agent_world::viewer {

struct GatewayRow {
    std::string id, title, agent, text;
};

struct GatewayEvent {
    std::string type, status, text, request, op, id, title, agent, run, model, severity;
    double expires = 0;
    bool steer = false, allow = false, deny = false, accepted = false, more = false;
    bool opened = false, browsing = false, clipped = false;
    bool multiple = false, queued = false, older = false, saved = false;
    std::vector<GatewayRow> agents, sessions, messages, rows, details;
};

struct GatewayAccess {
    std::string url = "ws://127.0.0.1:18789", gateway_id = "local", token, passphrase;
    bool chats = false, approvals = false, manage = false;
};

// Each instance owns a private child and its pipes. Only the UI thread may
// submit commands. Credentials never appear in process arguments or events.
class GatewayLink {
public:
    GatewayLink(const std::filesystem::path& state, bool manage) : state_(state), manage_(manage) {}
    ~GatewayLink();
    bool connect(const GatewayAccess& access);
    bool send(const std::string& op, const std::string& id = {}, const std::string& text = {},
              const std::string& run = {}, const std::string& title = {});
    std::vector<GatewayEvent> poll();
    bool busy() const { return busy_; }
private:
    bool submit(std::string line);
    void worker();
    void publish(GatewayEvent event);
    std::filesystem::path state_;
    bool manage_, busy_ = false;
    std::thread worker_;
    std::atomic<bool> stop_{false}, exited_{false};
    std::mutex lock_;
    std::string command_;
    std::vector<GatewayEvent> events_;
};

} // namespace agent_world::viewer
