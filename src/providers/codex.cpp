#include "providers/session.hpp"
#include "references/codex_skills.hpp"
#include "references/references.hpp"

#include <unordered_map>
#include <unordered_set>

namespace agent_world::provider {
namespace {

// Use the connected app-server as the authority for paths and enabled state.
// Never derive attachment paths from the prompt or from a worker's output.
struct CodexSkills {
    static constexpr int list_id = 1000000;
    bool checked = false;
    bool waiting = false;
    std::chrono::steady_clock::time_point deadline{};
    std::unordered_map<std::string,std::string> paths;
    std::vector<std::string> names;

    bool lookup(const CharacterInput& input) {
        names.clear();
        if (!input.user_authored || input.worker_report || input.text.find('$') == std::string::npos) return false;
        std::unordered_set<std::string> seen;
        std::size_t offset = 0, delimiter = 0;
        for (const auto& span : references::scan(input.text)) {
            if (span.kind != references::Kind::skill || input.text[span.begin] != '$') continue;
            // The scanner skips fences. Inline examples such as `echo $name`
            // may still be styled, but should not request a skill attachment.
            while (offset < span.begin) {
                const auto begin = offset++;
                if (input.text[begin] == '\n') delimiter = 0;
                if (input.text[begin] != '`') continue;
                while (offset < span.begin && input.text[offset] == '`') ++offset;
                if (!delimiter) delimiter = offset-begin;
                else if (delimiter == offset-begin) delimiter = 0;
            }
            if (!delimiter && seen.insert(span.target).second) names.push_back(span.target);
        }
        if (names.empty() || checked) return false;
        checked = waiting = true;
        deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        return true;
    }

    void load(Record reply, const std::string& project) {
        enabled_codex_skills(reply,project,[&](Record skill, const std::string& name, const std::string& path) {
            if (skill.text("scope") == "repo") paths[name] = path;
            else paths.emplace(name,path);
        });
    }

    std::string attachments() const {
        std::string out;
        for (const auto& name : names) {
            const auto it = paths.find(name);
            if (it != paths.end())
                out += ",{\"type\":\"skill\",\"name\":" + quote(name) + ",\"path\":" + quote(it->second) + "}";
        }
        return out;
    }
};

}  // namespace

ModelDiscovery codex_models(const Canceled& canceled) {
    Catalog catalog(Provider::codex);
    auto& channel = catalog.channel;
    channel.pending = codex_initialize;
    channel.pending += '\n';
    int request = 1;
    const auto next_page = [&](const std::string& cursor) {
        channel.pending += page_request(++request, cursor) + "\n";
    };
    const auto process = run_process("codex", {}, {"app-server", "--listen", "stdio://"}, canceled, [&](Record entry) {
        if (channel.done) return;
        if (!entry.matches(request)) return;
        auto result = entry.child("result");
        if (!result) { channel.done = true; catalog.models.clear(); return; }
        if (request == 1) {
            channel.pending = "{\"method\":\"initialized\"}\n";
            next_page({});
            return;
        }
        if (!result.rows("data", [&](Record row) {
            if (!row.flag("hidden") && !row.flag("disabled"))
                catalog.add(row.text("model"), row.text("displayName"), {}, row.flag("isDefault"));
        })) { channel.done = true; catalog.models.clear(); return; }
        const auto cursor = result.text("nextCursor");
        if (!cursor.empty() && cursor.size() <= 2048 && request < 16) {
            next_page(cursor);
            return;
        }
        channel.done = true;
    }, &channel);
    return catalog.finish(process, canceled);
}

CharacterResult Session::run_codex() {
    std::string turn;
    bool ready = false, completed = false, rejected = false;
    int request = 3;
    CodexSkills skills;
    const auto turn_input = [&](const CharacterInput& input, bool active) {
        // A tool output joins an active regular turn, or starts a new one if
        // the old turn just ended. Preserve the sender's authority in history.
        const bool steer = active && !input.worker_report;
        const auto payload = input.worker_report
            ? ",\"input\":[],\"toolOutput\":{\"namespace\":\"agent_world\",\"name\":\"worker_report\",\"output\":" +
                quote(input.text) + ",\"retain\":true}"
            : ",\"input\":[{\"type\":\"text\",\"text\":" + quote(input.text) + "}" + skills.attachments() + "]";
        return "{\"id\":" + std::to_string(request) + ",\"method\":" +
            (steer ? "\"turn/steer\"" : "\"turn/start\"") +
            ",\"params\":{\"threadId\":" + quote(result.session) +
            (steer ? ",\"expectedTurnId\":" + quote(turn) : "") +
            payload + "}}\n";
    };
    const auto submit = [&](const CharacterInput& input, bool active) {
        if (skills.lookup(input)) {
            channel.pending = codex_list_skills(CodexSkills::list_id,character.project);
        } else channel.pending = turn_input(input,active);
    };
    const auto finish_lookup = [&] {
        skills.waiting = false;
        channel.pending = turn_input(ready ? pending : prompt,ready);
    };
    const std::vector<std::string> args = {"app-server", "--listen", "stdio://"};
    channel.pending = codex_initialize;
    channel.pending += '\n';
    channel.poll = [&] {
        if (skills.waiting) {
            // Older servers may ignore skills/list. The original text must
            // still reach the turn exactly once, even if a reply arrives late.
            if (std::chrono::steady_clock::now() >= skills.deadline) finish_lookup();
            return;
        }
        if (!ready || completed || rejected || !pending.text.empty()) return;
        pending = next_input(false);
        if (pending.text.empty()) return;
        ++request;
        submit(pending,true);
        update(result, pending.worker_report ? "Sending worker report" : "Sending follow-up");
    };
    const auto process = run_process("codex", character.project, args, canceled, [&](Record entry) {
        if (channel.done) return;
        std::string progress;
        const auto method = entry.text("method");
        const auto params = entry.child("params");
        const auto reply = entry.child("result");
        if (!method.empty() && !params.text("threadId").empty() && params.text("threadId") != result.session) return;
        if (method.empty() && entry.matches(CodexSkills::list_id)) {
            if (skills.waiting) {
                if (reply) skills.load(reply,character.project);
                finish_lookup();
            }
            return;
        }
        if (method.empty() && entry.matches(request) && request > 3 && !pending.text.empty()) {
            const auto admitted = pending.worker_report ? reply.child("turn").text("id") : reply.text("turnId");
            if (entry.child("error")) {
                rejected = true; // The normal dispatcher resumes the undelivered input.
            } else if (admitted.empty() || (!pending.worker_report && admitted != turn)) {
                return fail("Provider returned an unexpected delivery acknowledgement.");
            } else {
                if (admitted != turn) {
                    // The report reached Codex between turns. Follow the new
                    // turn on this connection rather than submitting it again.
                    if (!result.answer.empty()) {
                        result.intermediate = true;
                        update(result, "Receiving worker report");
                        result.intermediate = false;
                    }
                    result.answer.clear();
                    result.origin = ReplyOrigin::review;
                    partial.clear();
                    turn = admitted;
                    completed = false;
                }
                if (!pending.worker_report && result.origin == ReplyOrigin::review)
                    result.origin = ReplyOrigin::followup;
                acknowledge();
            }
            channel.done = completed;
            return;
        }
        if (method.empty() && entry.child("error")) return fail(entry.child("error").text("message"));
        if (method.empty() && entry.matches(1)) {
            const bool resume = !character.session.empty();
            channel.pending = "{\"method\":\"initialized\"}\n{\"id\":2,\"method\":" +
                std::string(resume ? "\"thread/resume\"" : "\"thread/start\"") +
                ",\"params\":{\"model\":" + quote(character.model) + ",\"cwd\":" + quote(character.project) +
                ",\"sandbox\":\"workspace-write\",\"approvalPolicy\":\"never\"" +
                (resume ? ",\"threadId\":" + quote(character.session) : "") + "}}\n";
        } else if (method.empty() && entry.matches(2)) {
            // Failed turns retain the session for retry. Never publish or
            // persist an unverified resume target, even on the error path.
            const auto session = reply.child("thread").text("id");
            if (session.empty() || (!result.session.empty() && session != result.session))
                return fail("Codex returned an unexpected thread.");
            result.session = session;
            result.model = reply.text("model");
            submit(prompt,false);
            progress = "Codex session started";
        } else if (method.empty() && entry.matches(3)) {
            turn = reply.child("turn").text("id");
            if (turn.empty()) return fail("Codex did not start the turn.");
            ready = true;
            progress = "Codex is working";
        } else if (!ready || params.text("threadId") != result.session) return;
        else if (method == "turn/completed" && params.child("turn").text("id") == turn) {
            if (params.child("turn").text("status") != "completed")
                return fail(params.child("turn").child("error").text("message"));
            completed = true;
            // The turn ended during discovery. No steer was sent, so
            // leave the queued input for normal dispatch on the next run.
            channel.done = pending.text.empty() || rejected || skills.waiting;
        } else if (params.text("turnId") != turn) return;
        else if (method == "item/started") {
            const auto kind = params.child("item").text("type");
            if (kind == "agentMessage") partial.clear();
            else if (kind == "commandExecution" || kind == "fileChange" || kind == "mcpToolCall" ||
                     kind == "collabAgentToolCall") {
                result.activity = Activity::tool;
                if (kind == "collabAgentToolCall") progress = "Coordinating subagents";
                else if (kind == "commandExecution") progress = "Running a command";
                else if (kind == "fileChange") progress = "Editing project files";
                else progress = "Using an MCP tool";
            }
        } else if (method == "item/agentMessage/delta") {
            result.activity = Activity::writing;
            append(partial, params.text("delta"));
        } else if (method == "item/completed" && params.child("item").text("type") == "agentMessage") {
            result.activity = Activity::writing;
            result.answer.clear();
            append(result.answer, params.child("item").text("text"));
            progress = result.answer;
            partial.clear();
        }
        publish_progress(progress);
    }, &channel);
    return finish(process, completed, !pending.text.empty() && !rejected && !skills.waiting);
}

}  // namespace agent_world::provider

namespace agent_world {
using namespace provider;

ReportDelivery deliver_codex_report(const std::string& thread, const std::string& project,
                                    const std::string& message, const std::function<bool()>& canceled) {
    using Status = ReportDelivery::Status;
    const auto result = run_process("codex", project,
                                    {"queue", "--thread", thread, "--message", message, "--resume"}, canceled,
                                    [](Record) {});
    if (!result.ok) {
        auto error = diagnostic_text(result.errors);
        if (error.empty()) error = "Could not queue the report to the linked Codex chat.";
        return {Status::failed, std::move(error)};
    }
    if (result.errors.find("could not resume thread") != std::string::npos)
        return {Status::queued_without_resume,
                "Codex queued the report and could not resume the chat. Open the linked chat to check for it."};
    return {Status::queued, "Report queued for the linked Codex chat."};
}

}  // namespace agent_world
