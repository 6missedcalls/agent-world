#include "character_wire.hpp"
#include "character_data.hpp"
#include <stdexcept>

namespace agent_world {
namespace fs = std::filesystem;
using roster::tell;
namespace wire {

NSString* ns(const std::string& str) {
    NSString* result = [[NSString alloc] initWithBytes:str.data() length:str.size()
                                               encoding:NSUTF8StringEncoding];
    return result ? result : @"";
}

std::string value(id item) {
    if (![item isKindOfClass:NSString.class]) return {};
    const char* result = [item UTF8String];
    return result ? result : "";
}

NSDictionary* appearance(Appearance look) {
    return @{@"hat":@(look.hat), @"shell":@(look.shell), @"trim":@(look.trim),
             @"face":@(look.face), @"outfit":@(look.outfit),
             @"walk":@(look.walk), @"idle":@(look.idle), @"finish":@(look.finish)};
}

Appearance appearance(NSDictionary* fields) {
    if (![fields isKindOfClass:NSDictionary.class]) return {-1};
    for (NSString* key in @[@"hat", @"shell", @"trim", @"face", @"outfit"]) {
        id part = fields[key];
        if (![part isKindOfClass:NSNumber.class] || [part doubleValue] != [part intValue]) return {-1};
    }
    for (NSString* key in @[@"walk", @"idle", @"finish"]) {
        id part = fields[key];
        if (part && (![part isKindOfClass:NSNumber.class] || [part doubleValue] != [part intValue])) return {-1};
    }
    return {[fields[@"hat"] intValue], [fields[@"shell"] intValue], [fields[@"trim"] intValue],
            [fields[@"face"] intValue], [fields[@"outfit"] intValue],
            [fields[@"walk"] intValue], [fields[@"idle"] intValue], [fields[@"finish"] intValue]};
}

CharacterState decode(NSDictionary* root, bool live) {
    if (![root isKindOfClass:NSDictionary.class] || ![root[@"characters"] isKindOfClass:NSArray.class] ||
        ![root[@"projects"] isKindOfClass:NSArray.class]) {
        throw std::runtime_error("Could not read saved Agent World characters.");
    }
    CharacterState result;
    if ([root[@"worker_limit"] isKindOfClass:NSNumber.class])
        result.worker_limit = [root[@"worker_limit"] unsignedIntValue];
    if (live) {
        result.storage_error = value(root[@"error"]);
        for (NSDictionary* e in root[@"exchanges"]) {
            result.exchanges.push_back({value(e[@"id"]), value(e[@"from"]), value(e[@"to"]),
                                        static_cast<bool>([e[@"report"] boolValue])});
        }
    }
    for (id row in root[@"projects"]) {
        if (![row isKindOfClass:NSDictionary.class]) continue;
        auto path = value(row[@"root"]);
        if (fs::path(path).is_absolute()) {
            const auto created = [row[@"created"] longLongValue];
            result.projects.push_back({std::move(path), created, created});
        }
    }
    for (id row in root[@"characters"]) {
        if (![row isKindOfClass:NSDictionary.class]) continue;
        Character c;
        c.id = value(row[@"id"]);
        c.name = value(row[@"name"]);
        c.appearance = appearance((NSDictionary*)row[@"appearance"]);
        if (!c.appearance.valid()) c.appearance = generated_look(c.id);
        if (c.id.empty() || c.name.empty()) continue;
        c.provider = value(row[@"provider"]) == "claude" ? Provider::claude : Provider::codex;
        c.model = value(row[@"model"]);
        c.reported_model = value(row[@"reported_model"]);
        c.project = value(row[@"project"]);
        c.session = value(row[@"session"]);
        c.reports_to = value(row[@"reports_to"]);
        c.orchestrator = [row[@"orchestrator"] boolValue];
        c.created_ms = [row[@"created"] longLongValue];
        c.placed_ms = [row[@"placed"] longLongValue];
        if ([row[@"placementRevision"] isKindOfClass:NSNumber.class])
            c.placement_revision = [row[@"placementRevision"] longLongValue];
        c.turn_ms = [row[@"turn"] longLongValue];
        if ([row[@"messages"] isKindOfClass:NSArray.class]) {
            for (id message in row[@"messages"]) {
                if (![message isKindOfClass:NSDictionary.class]) continue;
                const auto from = value(message[@"from"]);
                id reply = message[@"reply"];
                const bool is_reply = [reply isKindOfClass:NSNumber.class] ? [reply boolValue] :
                    from == c.name && from != "You" && from != "Agent World";
                tell(c, from, value(message[@"text"]), is_reply);
            }
        }
        // Older rosters get credit for every reply still in their transcript.
        if ([row[@"completed_replies"] isKindOfClass:NSNumber.class]) {
            const auto saved = [row[@"completed_replies"] longLongValue];
            if (saved > 0 && static_cast<std::size_t>(saved) > c.completed_replies)
                c.completed_replies = static_cast<std::size_t>(saved);
        }
        if (live) {
            c.running = [row[@"running"] boolValue];
            c.activity = static_cast<Activity>([row[@"activity"] intValue]);
            c.latest = static_cast<EventKind>([row[@"latest"] intValue]);
            c.queued = [row[@"queued"] boolValue];
            c.progress = value(row[@"progress"]);
            c.transcript_revision = [row[@"revision"] unsignedLongLongValue];
        } else {
            c.queued = [row[@"pending"] boolValue];
        }
        result.characters.push_back(std::move(c));
    }
    return result;
}

NSDictionary* encode(const CharacterState& state, bool live, const std::string& history_id) {
    NSMutableArray* projects = [NSMutableArray array];
    for (const auto& project : state.projects) {
        [projects addObject:@{@"root":ns(project.root), @"created":@(project.first_seen_ms)}];
    }
    NSMutableArray* characters = [NSMutableArray array];
    for (const auto& c : state.characters) {
        NSMutableArray* messages = [NSMutableArray array];
        if (!live || c.id == history_id) {
            for (const auto& message : c.messages) {
                [messages addObject:@{@"from":ns(message.from), @"text":ns(message.text), @"reply":@(message.reply)}];
            }
        }
        NSMutableDictionary* row = [@{@"id":ns(c.id), @"name":ns(c.name), @"provider":ns(name(c.provider)),
            @"appearance":appearance(c.appearance),
            @"model":ns(c.model), @"reported_model":ns(c.reported_model), @"project":ns(c.project),
            @"session":ns(c.session), @"reports_to":ns(c.reports_to), @"orchestrator":@(c.orchestrator),
            @"placed":@(c.placed_ms), @"placementRevision":@(c.placement_revision), @"turn":@(c.turn_ms),
            @"completed_replies":@(c.completed_replies), @"created":@(c.created_ms), @"pending":@(c.running || c.queued), @"messages":messages} mutableCopy];
        if (live) {
            row[@"running"] = @(c.running);
            row[@"activity"] = @(static_cast<int>(c.activity));
            row[@"latest"] = @(static_cast<int>(c.latest));
            row[@"queued"] = @(c.queued);
            row[@"progress"] = ns(c.progress);
            row[@"revision"] = @(c.transcript_revision);
        }
        [characters addObject:row];
    }
    NSMutableDictionary* root = [@{@"worker_limit":@(state.worker_limit), @"projects":projects, @"characters":characters} mutableCopy];
    if (live) {
        root[@"error"] = ns(state.storage_error);
        NSMutableArray* exchanges = [NSMutableArray array];
        for (const auto& e : state.exchanges) {
            [exchanges addObject:@{@"id":ns(e.id), @"from":ns(e.from), @"to":ns(e.to), @"report":@(e.report)}];
        }
        root[@"exchanges"] = exchanges;
    }
    return root;
}

}  // namespace wire

namespace roster {

std::string encode_roster(const CharacterState& state) {
    @autoreleasepool {
        NSData* json = [NSJSONSerialization dataWithJSONObject:wire::encode(state, false) options:0 error:nil];
        if (!json) return {};
        return {static_cast<const char*>(json.bytes), json.length};
    }
}

CharacterState decode_roster(const std::string& json) {
    @autoreleasepool {
        NSData* bytes = [NSData dataWithBytes:json.data() length:json.size()];
        return wire::decode([NSJSONSerialization JSONObjectWithData:bytes options:0 error:nil], false);
    }
}

Tasks decode_tasks(const std::string& json) {
    @autoreleasepool {
        NSData* bytes = [NSData dataWithBytes:json.data() length:json.size()];
        id plan = [NSJSONSerialization JSONObjectWithData:bytes options:0 error:nil];
        if (![plan isKindOfClass:NSDictionary.class] || ![plan[@"tasks"] isKindOfClass:NSArray.class]) return {};
        Tasks result;
        for (id task in plan[@"tasks"]) {
            if (![task isKindOfClass:NSDictionary.class]) return {};
            result.emplace_back(wire::value(task[@"character"]), wire::value(task[@"prompt"]));
        }
        return result;
    }
}

}  // namespace roster
}  // namespace agent_world
