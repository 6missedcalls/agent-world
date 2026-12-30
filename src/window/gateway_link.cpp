#include "window/gateway_link.hpp"
#include "desktop.hpp"
#include "path_utf8.hpp"
#include "provider_io.hpp"

#include <cstdlib>
#include <cmath>
#include <utility>

namespace agent_world::viewer {
using provider::quote;
using provider::Record;

GatewayLink::~GatewayLink() {
    stop_ = true;
    if (worker_.joinable()) worker_.join();
}

bool GatewayLink::connect(const GatewayAccess& a) {
    return submit("{\"op\":\"connect\",\"url\":" + quote(a.url) + ",\"gatewayId\":" + quote(a.gateway_id)
        + ",\"token\":" + quote(a.token) + ",\"pass\":" + quote(a.passphrase)
        + ",\"chat\":" + (a.chats ? "true" : "false")
        + ",\"approvals\":" + (a.approvals ? "true" : "false") + "}");
}

bool GatewayLink::send(const std::string& op, const std::string& id, const std::string& text,
                       const std::string& run, const std::string& title) {
    return submit("{\"op\":" + quote(op) + ",\"id\":" + quote(id) + ",\"text\":" + quote(text)
        + ",\"run\":" + quote(run) + ",\"title\":" + quote(title) + "}");
}

bool GatewayLink::submit(std::string line) {
    if (busy_) return false;
    if (worker_.joinable() && exited_) worker_.join();
    {
        std::lock_guard<std::mutex> guard(lock_);
        command_ = std::move(line) + "\n";
    }
    busy_ = true;
    if (!worker_.joinable()) {
        exited_ = false;
        worker_ = std::thread(&GatewayLink::worker, this);
    }
    return true;
}

std::vector<GatewayEvent> GatewayLink::poll() {
    std::vector<GatewayEvent> out;
    std::lock_guard<std::mutex> guard(lock_);
    out.swap(events_);
    for (const auto& event : out) {
        if (event.type == "done" || event.status == "exited") busy_ = false;
    }
    return out;
}

void GatewayLink::publish(GatewayEvent event) {
    std::lock_guard<std::mutex> guard(lock_);
    // A minimized window needs only the most recent passive snapshots.
    if (event.type == "roster" || event.type == "history" || event.type == "partial" || event.type == "pending") {
        for (auto i=events_.rbegin(); i!=events_.rend(); ++i) {
            if (i->type == "state" || i->type == "done" || (event.type=="partial" && i->type=="history")) break;
            if (i->type == event.type) { *i = std::move(event); return; }
        }
    }
    if (events_.size() < 64 || event.type == "done" || event.type == "state")
        events_.push_back(std::move(event));
}

void GatewayLink::worker() {
    try {
        const auto folder = desktop::title_font().parent_path() / "integrations" / "openclaw-client";
        const auto script = folder / "bridge.mjs";
        if (!folder.is_absolute() || !std::filesystem::is_regular_file(script))
            throw std::runtime_error("Missing client");
        provider::ProcessChannel channel;
        channel.persistent = true;
        // Ignore Node startup hooks and any inherited model or Gateway keys.
        channel.environment.emplace_back("NODE_NO_WARNINGS","1");
        for (const auto* name : {"SYSTEMROOT", "WINDIR", "TMPDIR", "TEMP", "TMP", "LANG", "NODE_EXTRA_CA_CERTS"}) {
            if (const auto* value = std::getenv(name)) channel.environment.emplace_back(name, value);
        }
        channel.poll = [&] {
            std::lock_guard<std::mutex> guard(lock_);
            channel.pending.swap(command_);
        };
        const auto receive = [&](Record r) {
            GatewayEvent e;
            e.type = r.text("type");
            e.status = r.text("status");
            e.text = r.text("text");
            e.op = r.text("op");
            e.request = r.text("request");
            e.id = r.text("id");
            e.agent = r.text("agentId");
            e.title = r.text("title");
            e.run = r.text("run");
            e.model = r.text("model");
            e.severity = r.text("severity");
            e.expires = std::strtod(r.text("expires").c_str(),nullptr);
            e.opened = r.flag("opened");
            e.browsing = r.flag("browsing");
            e.clipped = r.flag("clipped");
            e.steer = r.flag("steer");
            e.accepted = r.flag("accepted");
            e.saved = r.flag("saved");
            e.deny = r.flag("deny");
            e.allow = r.flag("allow");
            e.more = r.flag("more");
            e.multiple = r.flag("multiple");
            e.queued = r.flag("queued");
            e.older = r.flag("older");
            const auto read = [&](const char* key, std::vector<GatewayRow>& rows) {
                r.rows(key,[&](Record item) {
                    rows.push_back({item.text("id"),item.text("title"),item.text("agentId"),item.text("text")});
                });
            };
            read("agents",e.agents);
            read("sessions",e.sessions);
            read("messages",e.messages);
            read("rows",e.rows);
            read("details",e.details);
            publish(std::move(e));
        };
        provider::run_process("node", path_utf8(folder),
            {path_utf8(script),manage_ ? "manage" : "play",path_utf8(state_)},
            [&]{return stop_.load();}, receive, &channel);
    } catch (...) {
        // Child errors may contain credentials. Report only a local diagnosis.
    }
    exited_ = true;
    GatewayEvent event;
    event.type = "state";
    event.status = "exited";
    event.text = "Helper stopped. Check the installation and Node.js 24.24 or later.";
    publish(std::move(event));
}

} // namespace agent_world::viewer
