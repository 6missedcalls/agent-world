#pragma once

#include "prompt.hpp"
#include "plugin_skills.hpp"

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <optional>

namespace agent_world::references {

// One picker per window. Only a completed snapshot for the active project
// and provider may supply suggestions. No filesystem calls on the UI thread.
class Picker {
public:
    using Clock = std::chrono::steady_clock;
    using PluginLookup = std::function<decltype(plugin_skills)>;
    explicit Picker(PluginLookup lookup = plugin_skills) : lookup_(std::move(lookup)) {}
    ~Picker() { if (cancel_plugins_) *cancel_plugins_ = true; }
    void reset();
    void update(const PromptDraft& draft, const std::string& project, Provider provider,
                Clock::time_point now = Clock::now());
    const Entry* hover(std::optional<Hover> target, Clock::time_point now = Clock::now());
    void dismiss() { dismissed_ = true; }
    bool visible() const { return query_.has_value() && !dismissed_; }
    bool loading_plugins() const { return !files() && plugin_pending_.valid() && !*cancel_plugins_; }
    bool loading() const { return !catalog_ || (rows_.empty() && loading_plugins()); }
    bool files() const { return query_ && query_->trigger == '@'; }
    char trigger() const { return query_ ? query_->trigger : ' '; }
    const std::vector<Entry>& rows() const { return rows_; }
    std::size_t selected() const { return selected_; }
    void move(int delta);
    bool accept(PromptDraft& draft, std::size_t index);

private:
    bool refresh(Clock::time_point now);
    bool refresh_plugins(Clock::time_point now);
    PluginLookup lookup_;
    std::shared_ptr<std::atomic<bool>> cancel_plugins_;
    std::future<std::vector<Entry>> plugin_pending_;
    Clock::time_point plugin_refresh_at_{};
    std::vector<Entry> plugins_, skills_;
    std::string project_;
    Provider provider_ = Provider::codex;
    std::future<Catalog> pending_;
    bool obsolete_ = false;
    std::shared_ptr<const Catalog> catalog_;
    Clock::time_point refresh_at_{};
    std::optional<Hover> hovered_;
    Clock::time_point preview_at_{};
    std::future<Entry> excerpt_;
    bool obsolete_excerpt_ = false;
    std::optional<Entry> preview_;
    std::optional<Query> query_;
    bool dismissed_ = false;
    std::vector<Entry> rows_;
    std::size_t selected_ = 0;
};

}  // namespace agent_world::references
