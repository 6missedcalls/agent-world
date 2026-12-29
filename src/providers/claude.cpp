#include "providers/session.hpp"
#include "character_data.hpp"

#include <algorithm>
#include <optional>
#include <unordered_map>
#include <unordered_set>

namespace agent_world::provider {
namespace {

// Receipt of a command and receipt of its answer are different events. Keep
// the origins until the answer arrives, including for out-of-order results.
struct ClaudeReplies {
    struct Input {
        std::string uuid;
        ReplyOrigin origin;
    };
    std::vector<Input> inputs;
    std::unordered_map<std::string, std::string> workers;
    std::string parent;
    std::string failure;
    bool awaiting_tagged = false;

    void start(Record task) {
        if (parent.empty() && !inputs.empty()) parent = inputs.front().uuid;
        workers[task.text("task_id")] = task.text("run_id");
    }

    bool finish(Record task) {
        auto found = workers.find(task.text("task_id"));
        if (found == workers.end() || found->second != task.text("run_id")) return false;
        workers.erase(found);
        const auto status = task.text("status");
        if (status != "completed")
            failure = status == "stopped" ? "Claude Code background work stopped." :
                                           "Claude Code background work failed.";
        return true;
    }

    std::optional<ReplyOrigin> answered(const std::vector<std::string>& ids) {
        // Older streams lack response UUIDs. Match those in submission order.
        // One merged answer has exactly one destination, with a primary task
        // taking precedence over a steer, then a report-only review.
        const bool ordered = std::none_of(ids.begin(), ids.end(), [](const auto& id) { return !id.empty(); });
        std::optional<ReplyOrigin> origin;
        for (auto it = inputs.begin(); it != inputs.end();) {
            if (!ordered && std::find(ids.begin(), ids.end(), it->uuid) == ids.end()) {
                ++it;
                continue;
            }
            if (it->uuid == parent) {
                // A pre-notification result is provisional. Even the last
                // notification is not an answer from the parent agent.
                if (!workers.empty() || !failure.empty()) return ReplyOrigin::progress;
                parent.clear();
            }
            if (!origin || it->origin == ReplyOrigin::initial || origin == ReplyOrigin::review)
                origin = it->origin;
            it = inputs.erase(it);
            if (ordered) break;
        }
        // A tagged result covers only its named inputs. In particular, a
        // fast steer can finish while the original task is still running.
        // A legacy untagged reply may instead combine all accepted inputs.
        if (origin) awaiting_tagged = !ordered && !inputs.empty();
        return origin;
    }
};

}  // namespace

ModelDiscovery claude_models(const Canceled& canceled) {
    Catalog catalog(Provider::claude);
    auto& channel = catalog.channel;
    const std::vector<std::string> args{
        "--safe-mode", "--print", "--input-format", "stream-json", "--output-format", "stream-json",
        "--verbose", "--no-session-persistence", "--strict-mcp-config", "--setting-sources", "user",
        "--settings", R"({"disableAllHooks":true})", "--tools", ""};
    channel.pending =
        R"({"type":"control_request","request_id":"aw-models","request":{"subtype":"initialize"}})";
    channel.pending += '\n';
    const auto process = run_process("claude", {}, args, canceled, [&](Record entry) {
        if (channel.done) return;
        auto response = entry.child("response");
        if (entry.text("type") != "control_response" || response.text("request_id") != "aw-models") return;
        auto payload = response.child("response");
        payload.rows("models", [&](Record row) {
            if (row.flag("disabled") || row.flag("hidden")) return;
            const auto value = row.text("value");
            catalog.add(value, row.text("displayName"), row.text("resolvedModel"), value == "default");
        });
        channel.done = true;
    }, &channel);
    return catalog.finish(process, canceled);
}

CharacterResult Session::run_claude() {
    std::string initial_uuid, pending_uuid;
    std::unordered_set<std::string> accepted_commands;
    ClaudeReplies claude;
    bool native_receipts = false;
    bool ready = false, completed = false, initial_replay = true;
    const auto claude_input = [](const CharacterInput& input, const std::string& uuid) {
        // Claude parses the final text block for a slash command. A separate
        // instruction block keeps $ARGUMENTS and positional arguments intact,
        // even in a template that uses only $0 and discards extra arguments.
        auto content = quote(input.text);
        if (!input.claude_preface.empty())
            content = R"([{"type":"text","text":)" + quote(input.claude_preface) +
                R"(},{"type":"text","text":)" + content + "}]";
        return R"({"type":"user","uuid":)" + quote(uuid) + R"(,"message":{"role":"user","content":)" + content + "}}\n";
    };
    const auto claude_finished = [&] {
        // Keep stdin open while the parent prepares its final answer. Closing
        // on the last task notification can cancel that turn in the CLI.
        return pending.text.empty() && accepted_commands.empty() && claude.workers.empty() &&
               (!claude.failure.empty() || (completed && claude.parent.empty() && !claude.awaiting_tagged));
    };
    std::vector<std::string> args = {"--print", "--input-format", "stream-json", "--output-format", "stream-json", "--verbose",
            "--include-partial-messages", "--replay-user-messages", "--permission-mode", "default"};
    if (character.model != "default") args.insert(args.end(), {"--model", character.model});
    if (!character.session.empty()) args.insert(args.end(), {"--resume", character.session});
    initial_uuid = roster::new_id();
    claude.inputs.push_back({initial_uuid, result.origin});
    channel.pending = claude_input(prompt, initial_uuid);
    channel.poll = [&] {
        if (!ready || claude_finished() || !pending.text.empty()) return;
        pending = next_input(false);
        if (pending.text.empty()) return;
        pending_uuid = roster::new_id();
        channel.pending = claude_input(pending, pending_uuid);
        update(result, pending.worker_report ? "Sending worker report" : "Sending follow-up");
    };
    const auto accept = [&] {
        claude.inputs.push_back({pending_uuid, pending.worker_report ? ReplyOrigin::review : ReplyOrigin::followup});
        completed = false;
        pending_uuid.clear();
        acknowledge();
    };
    const auto publish_answer = [&](const char* progress) {
        if (result.answer.empty()) return;
        result.intermediate = true;
        update(result, progress);
        result.intermediate = false;
        result.answer.clear();
    };
    const auto worker_progress = [&]() -> std::string {
        const auto count = claude.workers.size();
        if (count) {
            result.activity = Activity::waiting;
            return "Waiting for " + std::to_string(count) + (count == 1 ? " background agent" : " background agents");
        }
        result.activity = Activity::ordinary;
        return claude.failure.empty() ? "Preparing final answer" : claude.failure;
    };
    const auto process = run_process("claude", character.project, args, canceled, [&](Record entry) {
        if (channel.done && !result.error.empty()) return;
        std::string progress;
        const auto type = entry.text("type");
        if (!entry.text("parent_tool_use_id").empty()) return;
        const auto subtype = entry.text("subtype");
        if (type == "command_lifecycle") {
            const auto id = entry.text("command_uuid"), state = entry.text("state");
            if (id.empty()) return;
            if (id == initial_uuid || id == pending_uuid) native_receipts = true;
            if (id == pending_uuid && (state == "queued" || state == "started" || state == "completed")) {
                accepted_commands.insert(id);
                accept();
            }
            if (state == "completed") {
                accepted_commands.erase(id);
                if (claude_finished()) channel.done = true;
            }
        } else if (type == "system" && subtype == "init") {
            const auto session = entry.text("session_id");
            if (session.empty() || (!result.session.empty() && session != result.session))
                return fail("Claude Code returned an unexpected session.");
            result.session = session;
            result.model = entry.text("model");
            ready = true;
            progress = pending.text.empty() ? "Claude Code is working" : "Sending follow-up";
        } else if (type == "system" && subtype == "task_started" &&
                   entry.text("session_id") == result.session && entry.text("task_type") == "local_agent" &&
                   entry.flag("is_backgrounded") && !entry.flag("ambient") && !entry.text("task_id").empty()) {
            claude.start(entry);
            progress = worker_progress();
        } else if (type == "system" && subtype == "task_notification" && entry.text("session_id") == result.session) {
            if (!claude.finish(entry)) return;
            progress = worker_progress();
            if (claude_finished()) channel.done = true;
        } else if (type == "user" && entry.flag("isReplay") && !native_receipts) {
            const auto id = entry.text("uuid");
            if (!pending_uuid.empty() && id == pending_uuid) accept();
            else if (initial_replay) initial_replay = false;
            else if (!pending.text.empty()) {
                const auto message = entry.child("message");
                std::string replay = message.text("content");
                if (replay.empty()) message.rows("content", [&](Record block) {
                    if (block.text("type") == "text") replay += block.text("text");
                });
                if (replay == pending.text || replay == pending.claude_preface + pending.text) accept();
            }
        } else if (type == "stream_event") {
            auto item = entry.child("event");
            if (item.text("type") == "content_block_start" && item.child("content_block").text("type") == "tool_use") {
                result.activity = Activity::tool;
                progress = "Using a project tool";
            }
            if (item.text("type") == "content_block_delta" && !item.child("delta").text("text").empty()) {
                result.activity = Activity::writing;
                append(partial, item.child("delta").text("text"));
            }
        } else if (type == "result") {
            const auto session = entry.text("session_id");
            if (!session.empty() && !result.session.empty() && session != result.session)
                return fail("Claude Code returned an unexpected session.");
            // A single Claude reply can cover multiple accepted inputs.
            auto answered = entry.strings("user_message_uuids");
            answered.push_back(entry.text("user_message_uuid"));
            for (const auto& id : answered) {
                if (id.empty()) continue;
                if (id == pending_uuid) accept();
                accepted_commands.erase(id);
            }
            // Ignore stale and duplicate results before they can finish
            // this turn, earn credit, or supersede a valid assignment plan.
            const auto origin = claude.answered(answered);
            if (!origin) return;
            // After stdin closes Claude can still emit results for inputs it
            // acknowledged earlier. Drain the stream and retain every reply.
            publish_answer("Receiving reply");
            if (entry.flag("is_error") || subtype != "success") return fail(entry.text("result"));
            result.origin = *origin;
            append(result.answer, entry.text("result"));
            partial.clear();
            // Claude may finish the preceding request before replaying the
            // next user message. Keep stdin open for the pending reply.
            if (pending.text.empty()) {
                completed = true;
                channel.done = claude_finished();
                progress = result.answer;
            } else {
                completed = false;
                publish_answer("Sending follow-up");
            }
        }
        publish_progress(progress);
    }, &channel);
    if (result.error.empty() && !claude.failure.empty())
        result.error = claude.failure + " Check the session before retrying.";
    if (result.error.empty() && (!claude.workers.empty() || !claude.parent.empty()) && process.ok)
        result.error = "Claude Code disconnected with unfinished background work. Check the session before retrying.";
    if (result.error.empty() && claude.awaiting_tagged && process.ok) {
        publish_answer("Receiving reply");
        result.error = "Claude Code did not answer every accepted request. Check the session before retrying.";
    }
    return finish(process, claude_finished(), !pending.text.empty());
}

}  // namespace agent_world::provider
