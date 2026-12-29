#pragma once

#include "provider_io.hpp"
#include <chrono>

namespace agent_world::provider {

using Canceled = std::function<bool()>;
using NextInput = std::function<CharacterInput(bool)>;

struct Catalog {
    Provider source;
    ProcessChannel channel;
    std::vector<CharacterModel> models;

    explicit Catalog(Provider provider) : source(provider) {}
    void add(std::string id, std::string label, std::string resolved, bool recommended);
    ModelDiscovery finish(const ProcessResult& process, const Canceled& canceled);
};

ModelDiscovery codex_models(const Canceled& canceled);
ModelDiscovery claude_models(const Canceled& canceled);

// One invocation owns one stream. Only the common queue, progress and
// delivery rules live here. Each adapter owns all of its protocol state.
struct Session {
    const Character& character;
    const CharacterInput& prompt;
    const Canceled& canceled;
    const NextInput& next_input;
    const CharacterUpdate& update;

    CharacterResult result;
    ProcessChannel channel;
    CharacterInput pending;
    std::string partial;
    std::chrono::steady_clock::time_point last_update{};

    Session(const Character& character, const CharacterInput& prompt, const Canceled& canceled,
            const NextInput& next_input, const CharacterUpdate& update);
    CharacterResult run_codex();
    CharacterResult run_claude();

    void fail(std::string why);
    void publish_progress(const std::string& message);
    void acknowledge();
    CharacterResult finish(const ProcessResult& process, bool finished, bool unconfirmed);
};

void append(std::string& dest, std::string value);

}  // namespace agent_world::provider
