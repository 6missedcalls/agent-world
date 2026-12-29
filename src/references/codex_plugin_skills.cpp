#include "plugin_skills.hpp"
#include "path_utf8.hpp"
#include "codex_skills.hpp"

#include <utility>

namespace agent_world::references {

std::vector<Entry> codex_plugin_skills(const std::string& project, const std::function<bool()>& canceled) {
    if (canceled() || !path_from_utf8(project).is_absolute()) return {};
    using namespace provider;
    std::vector<Entry> entries;
    // A catalog channel runs in a neutral directory with a short deadline.
    // Request project metadata only, without opening a thread or sending a turn.
    ProcessChannel channel;
    channel.pending = codex_initialize;
    channel.pending += '\n';
    int request = 1;
    const auto process = run_process("codex", {}, {"app-server", "--listen", "stdio://"}, canceled,
                                    [&](Record message) {
        if (channel.done || !message.matches(request) || !message.text("method").empty()) return;
        const auto reply = message.child("result");
        if (reply && request == 1) {
            channel.pending = "{\"method\":\"initialized\"}\n" + codex_list_skills(++request,project);
            return;
        }
        channel.done = true;
        if (!reply) return;
        enabled_codex_skills(reply,project,[&](Record skill, const std::string& name, const std::string&) {
            // Codex supplies the qualified name, including the plugin namespace.
            // A directory in the plugin cache alone says nothing about enablement.
            if (skill.text("pluginId").empty()) return;
            auto detail = skill.child("interface").text("shortDescription");
            if (detail.empty()) detail = skill.text("shortDescription");
            if (detail.empty()) detail = skill.text("description");
            entries.push_back({name,std::move(detail)});
        });
    }, &channel);
    if (!process.ok || !channel.done || canceled()) return {};
    return entries;
}

}  // namespace agent_world::references
