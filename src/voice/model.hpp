#pragma once

#include <atomic>
#include <filesystem>
#include <vector>

namespace agent_world::voice {

using Bytes = std::vector<unsigned char>;
using Fetch = Bytes (*)(const std::atomic_bool& stopped);

// Cache only a complete, verified model. The digest and transport are injectable
// so the real cache path can be exercised offline with small fixtures.
Bytes cached_model(const std::filesystem::path& path, const char* digest,
                   const std::atomic_bool& stopped, Fetch fetch);
Bytes load_model(const std::atomic_bool& stopped);

}  // namespace agent_world::voice
