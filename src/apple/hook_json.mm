#import <Foundation/Foundation.h>

#include "hook_json.hpp"
#include <stdexcept>

namespace agent_world {
namespace aw = agent_world;
namespace {

std::string value(NSDictionary* input, NSString* key, std::size_t max_bytes) {
    id field = input[key];
    if (![field isKindOfClass:[NSString class]]) return {};
    NSData* bytes = [field dataUsingEncoding:NSUTF8StringEncoding];
    if (bytes.length == 0 || bytes.length > max_bytes) return {};
    const std::string text(static_cast<const char*>(bytes.bytes), bytes.length);
    if (text.find('\0') != text.npos) return {};
    return text;
}

NSString* json_string(const std::string& value) {
    NSString* text = [[NSString alloc] initWithBytes:value.data() length:value.size()
                                           encoding:NSUTF8StringEncoding];
    return text ? text : @"";
}

}  // namespace

HookFields decode_hook(const std::string& input) {
    @autoreleasepool {
        NSData* data = [NSData dataWithBytes:input.data() length:input.size()];
        id json = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
        if (![json isKindOfClass:[NSDictionary class]]) return {};
        HookFields fields{value(json, @"hook_event_name", 64), value(json, @"session_id", 256),
                          value(json, @"cwd", 4096), value(json, @"agent_id", 256), value(json, @"model", 128)};
        id agent = json[@"agent_id"];
        fields.invalid_agent = agent && agent != NSNull.null && fields.agent.empty() && ![agent isEqual:@""];
        return fields;
    }
}

std::string encode_snapshot(const Snapshot& snapshot) {
    @autoreleasepool {
        NSMutableArray* projects = [NSMutableArray array];
        for (const auto& project : snapshot.projects) {
            [projects addObject:@{
                @"root": json_string(project.root),
                @"first_seen_ms": @(project.first_seen_ms), @"last_seen_ms": @(project.last_seen_ms)
            }];
        }
        NSMutableArray* agents = [NSMutableArray array];
        for (const auto& agent : snapshot.agents) {
            [agents addObject:@{
                @"provider": json_string(aw::name(agent.provider)),
                @"session_id": json_string(agent.session_id),
                @"agent_id": agent.agent_id.empty() ? NSNull.null : json_string(agent.agent_id),
                @"model": json_string(agent.model),
                @"project": json_string(agent.project), @"cwd": json_string(agent.cwd),
                @"status": json_string(aw::name(agent.status)),
                @"last_event": json_string(aw::name(agent.last_event)),
                @"last_event_ms": @(agent.last_event_ms)
            }];
        }
        NSData* json = [NSJSONSerialization dataWithJSONObject:@{
            @"revision": @(snapshot.revision), @"projects": projects, @"agents": agents
        } options:NSJSONWritingSortedKeys error:nil];
        if (!json) throw std::runtime_error("Could not encode world snapshot");
        return {static_cast<const char*>(json.bytes), json.length};
    }
}
}  // namespace agent_world
