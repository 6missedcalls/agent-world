#include "character_data.hpp"
#include "path_utf8.hpp"
#include "json.hpp"
#include "utf8.hpp"

#include <stdexcept>

namespace agent_world::roster {
using namespace data;

Tasks decode_tasks(const std::string& bytes) {
    const auto root = decode(bytes);
    const auto& tasks = field(root, "tasks");
    if (!tasks.is_array()) return {};
    Tasks result;
    for (const auto& task : tasks.as_array())
        result.emplace_back(text(task, "character"), text(task, "prompt"));
    return result;
}

std::string encode_roster(const CharacterState& state) {
    json::array projects, characters;
    for (const auto& p : state.projects)
        projects.emplace_back(json::object{{"root", p.root}, {"created", p.first_seen_ms}});
    for (const auto& c : state.characters) {
        json::array messages;
        for (const auto& message : c.messages)
            messages.emplace_back(json::object{{"from", message.from}, {"text", message.text},
                                               {"reply", message.reply}});
        const auto& a = c.appearance;
        json::object appearance{{"hat", a.hat}, {"shell", a.shell}, {"trim", a.trim},
                                {"face", a.face}, {"outfit", a.outfit},
                                {"walk", a.walk}, {"idle", a.idle}, {"finish", a.finish}};
        characters.emplace_back(json::object{
            {"id", c.id}, {"name", c.name}, {"provider", name(c.provider)}, {"appearance", std::move(appearance)},
            {"model", c.model}, {"reported_model", c.reported_model}, {"project", c.project}, {"session", c.session},
            {"reports_to", c.reports_to}, {"orchestrator", c.orchestrator}, {"created", c.created_ms},
            {"placed", c.placed_ms}, {"placementRevision", c.placement_revision}, {"turn", c.turn_ms},
            {"completed_replies", c.completed_replies}, {"pending", c.running || c.queued}, {"messages", std::move(messages)}});
    }
    auto bytes = json::serialize(json::object{{"worker_limit", state.worker_limit},
        {"projects", std::move(projects)}, {"characters", std::move(characters)}});
    // Boost.JSON can serialize malformed bytes that it will reject at the next launch.
    if (!valid_utf8(bytes)) return {};
    return bytes;
}

CharacterState decode_roster(const std::string& bytes) {
    const auto root = decode(bytes);
    const auto& projects = field(root, "projects");
    const auto& characters = field(root, "characters");
    if (!projects.is_array() || !characters.is_array())
        throw std::runtime_error("Could not read saved Agent World characters.");
    CharacterState state;
    state.worker_limit = static_cast<unsigned>(number(root, "worker_limit"));
    for (const auto& row : projects.as_array()) {
        auto path = text(row, "root");
        const auto created = number(row, "created");
        if (path_from_utf8(path).is_absolute())
            state.projects.push_back({std::move(path), created, created});
    }
    for (const auto& row : characters.as_array()) {
        Character c;
        c.id = text(row, "id");
        c.name = text(row, "name");
        if (c.id.empty() || c.name.empty()) continue;
        const auto& look = field(row, "appearance");
        const auto part = [&](const char* key, int fallback = -1) {
            const auto n = number(look, key, fallback);
            return n >= 0 && n < 256 ? static_cast<int>(n) : -1;
        };
        c.appearance = {part("hat"), part("shell"), part("trim"), part("face"), part("outfit"),
                        part("walk", 0), part("idle", 0), part("finish", 0)};
        if (!c.appearance.valid()) c.appearance = generated_look(c.id);
        c.provider = text(row, "provider") == "claude" ? Provider::claude : Provider::codex;
        c.model = text(row, "model");
        c.reported_model = text(row, "reported_model");
        c.project = text(row, "project");
        c.session = text(row, "session");
        c.reports_to = text(row, "reports_to");
        c.orchestrator = flag(row, "orchestrator");
        c.created_ms = number(row, "created");
        c.placed_ms = number(row, "placed");
        c.placement_revision = number(row, "placementRevision");
        c.turn_ms = number(row, "turn");
        c.queued = flag(row, "pending");
        const auto& messages = field(row, "messages");
        if (messages.is_array()) {
            for (const auto& message : messages.as_array()) {
                if (!message.is_object()) continue;
                auto from = text(message, "from");
                const bool reply = field(message, "reply").is_bool() ? flag(message, "reply") :
                    from == c.name && from != "You" && from != "Agent World";
                tell(c, std::move(from), text(message, "text"), reply);
            }
        }
        const auto saved = number(row, "completed_replies");
        if (saved > 0 && static_cast<std::size_t>(saved) > c.completed_replies)
            c.completed_replies = static_cast<std::size_t>(saved);
        state.characters.push_back(std::move(c));
    }
    return state;
}

}  // namespace agent_world::roster
