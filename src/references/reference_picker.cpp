#include "reference_picker.hpp"
#include "path_utf8.hpp"

#include <algorithm>

namespace agent_world::references {
namespace {
bool same(const Query& a, const Query& b) {
    return a.begin == b.begin && a.end == b.end && a.trigger == b.trigger && a.prefix == b.prefix;
}
}  // namespace

void Picker::reset() {
    project_.clear();
    query_.reset();
    catalog_.reset();
    if (cancel_plugins_) *cancel_plugins_ = true;
    plugins_.clear();
    skills_.clear();
    plugin_refresh_at_ = {};
    hovered_.reset();
    preview_.reset();
    obsolete_excerpt_ = excerpt_.valid();
    rows_.clear();
    selected_ = 0;
    // Destroying an async future can block. Drain the previous scan on a
    // later frame instead of waiting or launching an unbounded string of jobs.
    obsolete_ = pending_.valid();
}

// Keep a usable snapshot while rescanning. Only an open menu or an active
// local preview can request a scan, even when the window stays open for hours.
bool Picker::refresh(Clock::time_point now) {
    if (pending_.valid()) {
        if (pending_.wait_for(Clock::duration::zero()) != std::future_status::ready) return false;
        auto result = pending_.get();
        if (!obsolete_) {
            catalog_ = std::make_shared<Catalog>(std::move(result));
            refresh_at_ = now + std::chrono::seconds(5);
            preview_.reset();
            obsolete_excerpt_ = excerpt_.valid();
            return true;
        }
        obsolete_ = false;
    }
    if (catalog_ && now < refresh_at_) return false;
    try {
        pending_ = std::async(std::launch::async, [project=project_, provider=provider_] {
            try {
                return discover(path_from_utf8(project), provider);
            } catch (const std::exception&) {
                return Catalog{};
            }
        });
    } catch (const std::system_error&) {
        if (!catalog_) catalog_ = std::make_shared<Catalog>();
        refresh_at_ = now + std::chrono::seconds(5);
    }
    return false;
}

// Resolve local entries first. A slow or missing provider should never delay
// file browsing, typing or selecting an already available skill.
bool Picker::refresh_plugins(Clock::time_point now) {
    if (!lookup_ || !catalog_ || catalog_->root.empty()) return false;
    if (plugin_pending_.valid()) {
        if (plugin_pending_.wait_for(Clock::duration::zero()) != std::future_status::ready) return false;
        auto entries = plugin_pending_.get();
        if (!*cancel_plugins_) {
            plugins_ = std::move(entries);
            if (hovered_ && hovered_->kind == Kind::skill) preview_.reset();
            return true;
        }
    }
    if (now < plugin_refresh_at_) return false;
    // Claude reads a local registry. Codex needs a short-lived app-server.
    plugin_refresh_at_ = now + std::chrono::seconds(provider_ == Provider::codex ? 30 : 5);
    cancel_plugins_ = std::make_shared<std::atomic<bool>>(false);
    try {
        plugin_pending_ = std::async(std::launch::async,
            [lookup=lookup_, project=path_utf8(catalog_->root), provider=provider_, stop=cancel_plugins_] {
                try {
                    return lookup(project,provider,[&] { return stop->load(); });
                } catch (const std::exception&) {
                    return std::vector<Entry>{};
                }
            });
    } catch (const std::system_error&) {
        plugins_.clear();
        return true;
    }
    return false;
}

void Picker::update(const PromptDraft& draft, const std::string& project, Provider provider,
                    Clock::time_point now) {
    if (project != project_ || provider != provider_) {
        reset();
        project_ = project;
        provider_ = provider;
    }
    auto next = project.empty() || draft.selected ? std::nullopt :
        completion(draft.text, draft.cursor, provider == Provider::codex ? '$' : '/');
    const bool changed = next && (!query_ || !same(*query_,*next));
    if (!next || changed) {
        query_ = std::move(next);
        dismissed_ = false;
        selected_ = 0;
        rows_.clear();
    }
    const bool previewing = hovered_ && hovered_->kind != Kind::web && now >= preview_at_;
    if (project.empty() || (!visible() && !previewing)) return;
    bool refreshed = refresh(now);
    const bool skill_hover = previewing && hovered_->kind == Kind::skill && !hovered_->target.empty() &&
        hovered_->target.front() == (provider == Provider::codex ? '$' : '/');
    if ((visible() && !files()) || skill_hover) {
        if (refresh_plugins(now)) refreshed = true;
    }
    if (refreshed && catalog_) {
        skills_ = catalog_->skills;
        if (!plugins_.empty()) {
            skills_.insert(skills_.end(),plugins_.begin(),plugins_.end());
            sort_skills(skills_);
        }
    }
    if (!visible() || !catalog_ || (!changed && !refreshed)) return;
    const auto previous = rows_.empty() ? std::string{} : rows_[selected_].name;
    rows_ = files() ? matches(catalog_->files,query_->prefix,64)
                    : matches(skills_,query_->prefix,skills_.size());
    // If another file appeared above the selection, Enter should still
    // insert the item the user chose with the arrow keys.
    selected_ = 0;
    if (!previous.empty()) {
        for (std::size_t i=0; i<rows_.size(); ++i)
            if (rows_[i].name == previous) { selected_ = i; break; }
    }
}

const Entry* Picker::hover(std::optional<Hover> target, Clock::time_point now) {
    if (!target || !hovered_ || target->kind != hovered_->kind || target->target != hovered_->target) {
        hovered_ = std::move(target);
        preview_at_ = now + std::chrono::milliseconds(350);
        preview_.reset();
        obsolete_excerpt_ = excerpt_.valid();
        return nullptr;
    }
    if (now < preview_at_) return nullptr;
    if (preview_) return &*preview_;
    if (hovered_->kind == Kind::web) {
        if (!web_link(hovered_->target)) return nullptr;
        preview_ = Entry{"Web address",hovered_->target};
        return &*preview_;
    }
    if (!catalog_) return nullptr;
    if (hovered_->kind == Kind::skill) {
        preview_ = skill_preview(skills_,hovered_->target,provider_,loading_plugins());
        return &*preview_;
    }
    if (excerpt_.valid()) {
        if (excerpt_.wait_for(Clock::duration::zero()) != std::future_status::ready) return nullptr;
        auto result = excerpt_.get();
        if (!obsolete_excerpt_) {
            preview_ = std::move(result);
            return &*preview_;
        }
        obsolete_excerpt_ = false;
    }
    try {
        excerpt_ = std::async(std::launch::async, [snapshot=catalog_, item=*hovered_, provider=provider_] {
            try {
                return preview(*snapshot,item,provider);
            } catch (const std::exception&) {
                return Entry{item.target,"Preview unavailable"};
            }
        });
    } catch (const std::system_error&) {
        preview_ = Entry{hovered_->target,"Preview unavailable"};
    }
    return nullptr;
}

void Picker::move(int delta) {
    if (rows_.empty()) return;
    const int count = static_cast<int>(rows_.size());
    selected_ = (static_cast<int>(selected_) + delta % count + count) % count;
}

bool Picker::accept(PromptDraft& draft, std::size_t index) {
    if (!visible() || draft.selected || index >= rows_.size()) return false;
    if (!insert(draft.text, draft.cursor, *query_, rows_[index].name, prompt_limit)) return false;
    // Before punctuation or a line suffix the caret stays on the completed
    // reference. Keep that new token dismissed until the next edit.
    query_ = completion(draft.text, draft.cursor, trigger());
    dismiss();
    return true;
}

}  // namespace agent_world::references
