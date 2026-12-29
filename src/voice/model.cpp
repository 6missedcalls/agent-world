#include "model.hpp"

#include <curl/curl.h>
#include <openssl/evp.h>

#include <cstdlib>
#include <fstream>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>

namespace agent_world::voice {
namespace fs = std::filesystem;
namespace {
// https://huggingface.co/ggerganov/whisper.cpp/blob/main/ggml-tiny.bin
constexpr auto url = "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-tiny.bin";
constexpr auto sha256 = "be07e048e1e599ad46341c8d2a135645097a538221678b7acdd1b1919c6e1b21";
constexpr std::size_t max_tiny = 80 * 1024 * 1024;

#ifdef _WIN32
fs::path environment(const wchar_t* name) {
    auto* value = _wgetenv(name);
    return value ? fs::path(value) : fs::path{};
}
#else
fs::path environment(const char* name) {
    auto* value = std::getenv(name);
    return value ? fs::path(value) : fs::path{};
}
#endif

fs::path cache_path() {
#ifdef _WIN32
    auto dir = environment(L"LOCALAPPDATA");
#else
    auto dir = environment("XDG_CACHE_HOME");
    if (!dir.is_absolute()) dir = environment("HOME") / ".cache";
#endif
    if (!dir.is_absolute()) throw std::runtime_error("Set AGENT_WORLD_WHISPER_MODEL to a local model file.");
    return dir / "agent-world" / "voice" / "ggml-tiny.bin";
}

Bytes read_file(const fs::path& path, std::size_t max_size) {
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) return {};
    auto size = fs::file_size(path, ec);
    if (ec || size == 0 || size > max_size) return {};
    std::ifstream input(path, std::ios::binary);
    if (!input) return {};
    Bytes bytes(static_cast<std::size_t>(size));
    if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size))) return {};
    return bytes;
}

bool verified(const Bytes& data, const char* expected) {
    unsigned char hash[EVP_MAX_MD_SIZE];
    unsigned int length = 0;
    if (data.empty() || EVP_Digest(data.data(), data.size(), hash, &length, EVP_sha256(), nullptr) != 1)
        return false;
    constexpr char hex[] = "0123456789abcdef";
    std::string digest;
    for (unsigned int i = 0; i < length; ++i) {
        digest += hex[hash[i] >> 4];
        digest += hex[hash[i] & 15];
    }
    return digest == expected;
}

struct Download {
    const std::atomic_bool& stopped;
    Bytes bytes;
    static std::size_t append(char* data, std::size_t size, std::size_t count, void* opaque) noexcept {
        auto& self = *static_cast<Download*>(opaque);
        if (self.stopped || !size || count > (max_tiny - self.bytes.size()) / size) return 0;
        try {
            self.bytes.insert(self.bytes.end(), data, data + size * count);
            return size * count;
        } catch (...) { return 0; }
    }
    static int progress(void* opaque, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
        return static_cast<Download*>(opaque)->stopped ? 1 : 0;
    }
};

Bytes fetch_tiny(const std::atomic_bool& stopped) {
    // This fixed, bodyless GET is the only network operation in the backend.
    // It finishes before capture starts. Do not inherit a user's curl CLI config.
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
        throw std::runtime_error("Couldn't initialize model download.");
    struct Cleanup { ~Cleanup() { curl_global_cleanup(); } } cleanup;
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl(curl_easy_init(), curl_easy_cleanup);
    if (!curl) throw std::runtime_error("Couldn't start model download.");
    Download download{stopped, {}};
    download.bytes.reserve(max_tiny);
    auto set = [&](CURLoption option, auto value) {
        if (curl_easy_setopt(curl.get(), option, value) != CURLE_OK)
            throw std::runtime_error("Couldn't configure secure model download.");
    };
    set(CURLOPT_URL, url);
    set(CURLOPT_PROTOCOLS_STR, "https");
    set(CURLOPT_REDIR_PROTOCOLS_STR, "https");
    set(CURLOPT_FOLLOWLOCATION, 1L);
    set(CURLOPT_MAXREDIRS, 6L);
    set(CURLOPT_FAILONERROR, 1L);
    set(CURLOPT_NOSIGNAL, 1L);
    set(CURLOPT_CONNECTTIMEOUT, 10L);
    set(CURLOPT_TIMEOUT, 300L);
    set(CURLOPT_LOW_SPEED_LIMIT, 1024L);
    set(CURLOPT_LOW_SPEED_TIME, 20L);
    set(CURLOPT_MAXFILESIZE_LARGE, static_cast<curl_off_t>(max_tiny));
    set(CURLOPT_WRITEFUNCTION, &Download::append);
    set(CURLOPT_WRITEDATA, &download);
    set(CURLOPT_NOPROGRESS, 0L);
    set(CURLOPT_XFERINFOFUNCTION, &Download::progress);
    set(CURLOPT_XFERINFODATA, &download);
    const auto result = curl_easy_perform(curl.get());
    if (stopped) return {};
    if (result != CURLE_OK)
        throw std::runtime_error("Voice model download failed. Check connection or set AGENT_WORLD_WHISPER_MODEL.");
    return std::move(download.bytes);
}
}  // namespace

Bytes cached_model(const fs::path& path, const char* digest, const std::atomic_bool& stopped, Fetch fetch) {
    if (stopped) return {};
    {
        auto data = read_file(path, max_tiny);
        if (verified(data, digest)) return data;
    }
    if (stopped) return {};
    auto data = fetch(stopped);
    if (stopped) return {};
    if (data.size() > max_tiny || !verified(data, digest))
        throw std::runtime_error("Voice model checksum mismatch. Download discarded.");

    // Publish by same-volume rename. Concurrent launches use independent staging
    // directories. Never truncate an existing file, including on cancellation.
    const auto parent = path.parent_path();
    std::error_code error;
    fs::create_directories(parent, error);
    const auto stage = parent / ("partial-" + std::to_string(std::random_device{}()));
    if (error || !fs::create_directory(stage, error))
        throw std::runtime_error("Can't create voice model cache. Check folder permissions.");
    const auto file = stage / "model.bin";
    struct Cleanup {
        const fs::path& file;
        const fs::path& stage;
        ~Cleanup() {
            std::error_code ignored;
            fs::remove(file, ignored);
            fs::remove(stage, ignored);
        }
    } cleanup{file, stage};
    std::ofstream output(file, std::ios::binary);
    output.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    output.close();
    if (!output) throw std::runtime_error("Can't save voice model. Check free disk space.");
    if (stopped) return {};
    fs::rename(file, path, error);
    if (error && !verified(read_file(path, max_tiny), digest))
        throw std::runtime_error("Can't install voice model in cache. Check folder permissions.");
    return data;
}

Bytes load_model(const std::atomic_bool& stopped) {
#ifdef _WIN32
    const auto local = environment(L"AGENT_WORLD_WHISPER_MODEL");
#else
    const auto local = environment("AGENT_WORLD_WHISPER_MODEL");
#endif
    if (!local.empty()) {
        // An explicit path is a trusted, offline override, never a download target.
        auto data = read_file(local, 512 * 1024 * 1024);
        if (data.empty()) throw std::runtime_error("Can't read AGENT_WORLD_WHISPER_MODEL (max 512 MiB).");
        return data;
    }
    return cached_model(cache_path(), sha256, stopped, fetch_tiny);
}

}  // namespace agent_world::voice
