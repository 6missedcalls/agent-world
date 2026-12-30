#import <Foundation/Foundation.h>

#include "provider_io.hpp"
#include "provider_path.hpp"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <string_view>

namespace agent_world::provider {
namespace {

NSString* ns(const std::string& text) {
    NSString* value = [[NSString alloc] initWithBytes:text.data() length:text.size() encoding:NSUTF8StringEncoding];
    return value ? value : @"";
}

std::string utf8(id value) {
    if (![value isKindOfClass:NSString.class]) return {};
    const char* result = [value UTF8String];
    if (!result) return {};
    std::string text(result);
    if (text.size() != [value lengthOfBytesUsingEncoding:NSUTF8StringEncoding]) return {};
    return text;
}

NSDictionary* object(id value) {
    return [value isKindOfClass:NSDictionary.class] ? value : nil;
}

NSDictionary* dictionary(Record record) {
    return (__bridge NSDictionary*)record.object;
}

}  // namespace

bool parse_json(const std::string& bytes, const std::function<void(Record)>& visit) {
    @autoreleasepool {
        NSData* data = [NSData dataWithBytes:bytes.data() length:bytes.size()];
        auto root = object([NSJSONSerialization JSONObjectWithData:data options:0 error:nil]);
        if (!root) return false;
        visit({(__bridge const void*)root});
        return true;
    }
}

std::vector<std::string> Record::keys() const {
    std::vector<std::string> result;
    for (NSString* key in dictionary(*this)) result.push_back(utf8(key));
    return result;
}

Record Record::child(const char* key) const {
    return {(__bridge const void*)provider::object(dictionary(*this)[ns(key)])};
}

std::string Record::text(const char* key) const { return utf8(dictionary(*this)[ns(key)]); }
std::vector<std::string> Record::strings(const char* key) const {
    id items = dictionary(*this)[ns(key)];
    std::vector<std::string> result;
    if ([items isKindOfClass:NSArray.class]) {
        for (id item in items) {
            if ([item isKindOfClass:NSString.class]) result.push_back(utf8(item));
        }
    }
    return result;
}
bool Record::flag(const char* key) const {
    return dictionary(*this)[ns(key)] == (__bridge NSNumber*)kCFBooleanTrue;
}
bool Record::matches(int request) const { return [dictionary(*this)[@"id"] isEqual:@(request)]; }
bool Record::rows(const char* key, const std::function<void(Record)>& visit) const {
    id items = dictionary(*this)[ns(key)];
    if (![items isKindOfClass:NSArray.class]) return false;
    for (id item in items) {
        if (auto row = provider::object(item)) visit({(__bridge const void*)row});
    }
    return true;
}

std::string quote(const std::string& value) {
    NSData* json = [NSJSONSerialization dataWithJSONObject:ns(value) options:NSJSONWritingFragmentsAllowed error:nil];
    return {static_cast<const char*>(json.bytes), json.length};
}

std::string page_request(int request, const std::string& cursor) {
    NSMutableDictionary* params = [@{@"limit":@100, @"includeHidden":@NO} mutableCopy];
    if (!cursor.empty()) params[@"cursor"] = ns(cursor);
    NSDictionary* message = @{@"id":@(request), @"method":@"model/list", @"params":params};
    NSData* bytes = [NSJSONSerialization dataWithJSONObject:message options:0 error:nil];
    return {static_cast<const char*>(bytes.bytes), bytes.length};
}

static ProcessResult launch(const ProviderPath& provider_path, const std::string& project,
                          const std::vector<std::string>& arguments,
                          const std::function<bool()>& canceled,
                          const std::function<void(Record)>& event,
                          ProcessChannel* channel = nullptr) {
    if (provider_path.executable.empty()) return {false, "Install the provider CLI and sign in before running a character."};
    NSTask* task = [NSTask new];
    task.executableURL = [NSURL fileURLWithPath:ns(provider_path.executable.string())];
    if (channel && !channel->environment.empty()) {
        NSMutableDictionary* isolated = [NSMutableDictionary dictionary];
        for (const auto& item : channel->environment) isolated[ns(item.first)] = ns(item.second);
        task.environment = isolated;
    } else {
        NSMutableDictionary* environment = [NSProcessInfo.processInfo.environment mutableCopy];
        environment[@"PATH"] = ns(provider_path.path);
        if (channel && !channel->profile.first.empty())
            environment[ns(channel->profile.first)] = ns(channel->profile.second);
        task.environment = environment;
    }
    task.currentDirectoryURL = [NSURL fileURLWithPath:ns(project) isDirectory:YES];
    NSMutableArray* args = [NSMutableArray array];
    for (const auto& argument : arguments) [args addObject:ns(argument)];
    task.arguments = args;
    NSPipe* requests = channel ? [NSPipe pipe] : nil;
    if (channel) task.standardInput = requests;
    else task.standardInput = NSFileHandle.fileHandleWithNullDevice;
    NSPipe* output = [NSPipe pipe];
    NSPipe* diagnostics = [NSPipe pipe];
    task.standardOutput = output;
    task.standardError = diagnostics;
    NSError* error = nil;
    if (![task launchAndReturnError:&error]) return {false, utf8(error.localizedDescription)};

    const auto output_fd = output.fileHandleForReading.fileDescriptor;
    const auto errors_fd = diagnostics.fileHandleForReading.fileDescriptor;
    fcntl(output_fd, F_SETFL, O_NONBLOCK);
    fcntl(errors_fd, F_SETFL, O_NONBLOCK);
    pollfd streams[] = {{output_fd, POLLIN, 0}, {errors_fd, POLLIN, 0}};
    ResponseLines buffered;
    bool oversized = false;
    std::string errors;
    const auto end = std::chrono::steady_clock::now() +
                     (channel && !channel->poll ? std::chrono::seconds(6) : std::chrono::minutes(30));
    if (channel) {
        const int fd = requests.fileHandleForWriting.fileDescriptor;
        fcntl(fd, F_SETNOSIGPIPE, 1);
        fcntl(fd, F_SETFL, O_NONBLOCK);
    }
    bool stopped = false;
    auto stop_time = end;
    auto drain_until = end;
    while (task.running || streams[0].fd != -1 || streams[1].fd != -1) {
        @autoreleasepool {
            const auto now = std::chrono::steady_clock::now();
            if (channel && requests && !oversized) {
                if (!channel->done && channel->poll && channel->pending.empty()) channel->poll();
                if (channel->done) {
                    [requests.fileHandleForWriting closeFile];
                    requests = nil;
                } else if (!channel->pending.empty()) {
                    const auto& data = channel->pending;
                    const auto n = write(requests.fileHandleForWriting.fileDescriptor, data.data(), data.size());
                    if (n > 0) {
                        channel->pending.erase(0, static_cast<std::size_t>(n));
                        if (channel->output && channel->pending.empty()) {
                            [requests.fileHandleForWriting closeFile];
                            requests = nil;
                        }
                    } else if (n < 0 && errno != EINTR && errno != EAGAIN) {
                        [requests.fileHandleForWriting closeFile];
                        requests = nil;
                    }
                }
            }
            if (!stopped && (oversized || canceled() || (now >= end && !(channel && channel->persistent)))) {
                stopped = true;
                stop_time = now;
                if (task.running) [task terminate];
            }
            if (stopped && now > stop_time + std::chrono::seconds(2)) {
                if (task.running) kill(task.processIdentifier, SIGKILL);
                break;
            }
            if (!task.running) {
                drain_until = std::min(drain_until, now + std::chrono::seconds(2));
                if (now >= drain_until || (streams[0].fd < 0 && streams[1].fd < 0)) break;
            }
            poll(streams, 2, channel && channel->output ? 10 : 100);
            for (int i = 0; i < 2; ++i) {
                if (streams[i].fd < 0 || streams[i].revents == 0) continue;
                char bytes[8192];
                const auto count = read(streams[i].fd, bytes, sizeof(bytes));
                if (count == 0) {
                    streams[i].fd = -1;
                } else if (count > 0 && i == 1) {
                    append_diagnostic(errors, bytes, static_cast<std::size_t>(count));
                } else if (count > 0 && channel && channel->output && !oversized) {
                    oversized = !channel->capture(bytes, static_cast<std::size_t>(count));
                } else if (count > 0 && !oversized) {
                    oversized = !buffered.feed({bytes, static_cast<std::size_t>(count)},
                        [&](const std::string& line) { parse_json(line, event); });
                }
            }
        }
    }
    [task waitUntilExit];
    if (oversized) return {false, response_limit_error};
    if (stopped) return {false, canceled() ? "Canceled." : "Provider turn timed out."};
    return {task.terminationStatus == 0, diagnostic_text(errors)};
}

ProcessResult run_process(const char* tool, const std::string& project,
                          const std::vector<std::string>& arguments,
                          const std::function<bool()>& canceled, const std::function<void(Record)>& event,
                          ProcessChannel* channel) {
    @autoreleasepool {
        return launch(ProviderPath(tool), channel && !channel->poll ? utf8(NSTemporaryDirectory()) : project,
                      arguments, canceled, event, channel);
    }
}

}  // namespace agent_world::provider
