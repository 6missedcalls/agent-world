#pragma once

#include "character_client.hpp"
#include "character_provider.hpp"
#include "delegation.hpp"
#include "chat_view.hpp"
#include "prompt.hpp"
#include "project_labels.hpp"
#include "references/reference_picker.hpp"
#include "voxel_character.hpp"
#include "raylib.h"

#include <array>
#include <atomic>
#include <future>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace agent_world {

class IdleCharacters;
namespace viewer { class GatewayPanel; }

class CharacterPanel {
public:
    CharacterPanel(const AvatarPortraits& portraits, const ProjectLabels& projects, viewer::GatewayPanel& gateway)
        : gateway_(gateway), portraits_(portraits), projects_(projects) {}
    ~CharacterPanel() { stopping_ = true; }
    bool visible() const;
    bool dictating() const { return prompt_.active(); }
    bool busy_for_restart() const { return pending_.valid() || dictating() || prompt_.has_drafts(); }
    bool dragging() const;
    bool docked(Rectangle body, Rectangle sidebar) const;
    bool covers(Rectangle body, Rectangle sidebar, Vector2 point) const;
    void cancel_pointer();
    void roster();
    void solo_mode(bool active) { solo_=active; }
    void idle_characters(const IdleCharacters& idle) { idle_ = &idle; }
    std::optional<std::string> take_idle_toggle() {
        auto id = std::move(idle_toggle_);
        idle_toggle_.reset();
        return id;
    }
    std::optional<TeamWatch> take_watch() {
        auto watch = std::move(watch_);
        watch_.reset();
        return watch;
    }
    void create();
    void close() { ++view_; prompt_.leave(); mode_ = Mode::closed; pending_drag_.clear(); }
    void conversation(const Character& character, bool dictate = false);
    void poll_command();
    void gateway_receipt(const std::string& id, const std::string& sent, const std::string& notice);
    void disconnect_gateway() {
        if (remote_ && mode_ == Mode::conversation) close();
        prompt_.forget_gateway_drafts();
    }
    void sync(CharacterClient& characters, const CharacterState& state);
    std::string take_arrival() { return std::exchange(arrival_, {}); }
    static bool voice_shortcut();
    void update_voice(bool focused) { prompt_.update(focused, notice_); }
    void dropped(CharacterClient& characters, const std::string& project);
    void input(Rectangle body, Rectangle sidebar, Vector2 mouse, float wheel, CharacterClient& characters,
               const CharacterState& state, Font regular);
    void draw(Rectangle body, Rectangle sidebar, Vector2 mouse, const CharacterState& state,
              Font regular, Font bold);

private:
    enum class Mode { closed, roster, project, create, models, conversation, recipients, delegation, trust };
    Rectangle frame(Rectangle body, Rectangle sidebar) const;
    Rectangle list(Rectangle panel) const;

    void input_project(Rectangle panel, Vector2 mouse, CharacterClient& characters, Font regular);
    void input_roster(Rectangle panel, Vector2 mouse, float wheel, CharacterClient& characters,
                      const CharacterState& state);
    void draw_project(Rectangle panel, Vector2 mouse, Font regular, Font bold) const;
    void draw_list(Rectangle panel, Vector2 mouse, const CharacterState& state, const Character* character,
                   Font regular, Font bold, const std::string& notice) const;

    void roll();
    void load_models(bool refresh = false);
    void poll_models();
    void input_creator(Rectangle panel, Vector2 mouse, CharacterClient& characters,
                       const CharacterState& state);
    void input_models(Rectangle panel, Vector2 mouse, float wheel);
    void draw_creator(Rectangle panel, Vector2 mouse, Font regular, Font bold) const;

    bool input_picker(Rectangle history, Rectangle field, Vector2 mouse, float wheel, bool enter, bool shift);
    void input_conversation(Rectangle body, Rectangle panel, Vector2 mouse, float wheel,
                            CharacterClient& characters, const CharacterState& state,
                            const Character& character, Font regular);
    void draw_conversation(Rectangle body, Rectangle panel, Vector2 mouse, const CharacterState& state,
                           const Character& character, Font regular, Font bold, const std::string& notice);

    enum class Submission { message, native, assigned, report };
    void parties(CharacterClient& characters, const CharacterState& state, const Character& character);
    void submit(CharacterClient& characters, const Character& lead, Submission action);
    void input_trust(Rectangle panel, Vector2 mouse, float wheel, CharacterClient& characters,
                     const Character& character);
    void input_delegation(Rectangle panel, Vector2 mouse, CharacterClient& characters,
                          const CharacterState& state, const Character& character);
    void input_recipients(Rectangle panel, Vector2 mouse, float wheel, CharacterClient& characters,
                          const Character& character);
    void draw_trust(Rectangle panel, Vector2 mouse, Font regular, Font bold);
    void draw_delegation(Rectangle panel, const CharacterState& state, const Character& lead,
                         Vector2 mouse, Font regular, Font bold);

    // One action per panel. Callbacks run on the game thread and may only
    // change the originating view. Navigation never waits for a reply.
    template<class Action>
    void perform(Action action, std::function<void(std::string, bool)> completion = {}) {
        if (pending_.valid()) return;
#ifdef AGENT_WORLD_PORTABLE
        pending_ = std::async(std::launch::async, std::move(action));
#else
        pending_ = action(); // Queued on the existing runner connection thread.
#endif
        notice_.clear();
        finish_ = std::move(completion);
        origin_ = view_;
        origin_mode_ = mode_;
    }
    std::future<std::string> pending_;
    std::function<void(std::string, bool)> finish_;
    Mode origin_mode_ = Mode::closed;
    std::size_t origin_ = 0, view_ = 0;
    CharacterPlacement placement_;
    std::string arrival_, dropped_id_, dropped_project_;
    std::set<std::string> trusted_projects_;
    std::string trust_project_;
    Submission pending_submission_ = Submission::message;
    std::optional<TeamWatch> watch_;
    viewer::GatewayPanel& gateway_;
    bool remote_ = false;
    std::string painted_run_;
    const Character* current(const CharacterState& state) const;
    const AvatarPortraits& portraits_;
    const ProjectLabels& projects_;
    std::array<Appearance, 3> looks_{};
    int chosen_ = 0;
    bool editing_ = false;
    Appearance saved_look_{};
    bool motion_page_ = false;
    int motion_sample_ = 0;
    std::array<bool,5> locked_{};
    float view_angle_ = 0;
    void reset_wardrobe();
    bool solo_ = false;
    const IdleCharacters* idle_ = nullptr;
    std::optional<std::string> idle_toggle_;
    Mode mode_ = Mode::closed;
    Mode painted_mode_ = Mode::closed;
    double entered_at_ = 0;
    std::string id_;
    std::string pending_drag_;
    std::string dragging_;
    Vector2 press_{};
    std::string name_;
    std::size_t name_cursor_ = 0;
    bool name_selected_ = false;
    PromptDraft project_path_;
    PromptComposer prompt_;
    references::Picker picker_;
    bool picked_with_mouse_ = false;
    std::string notice_;
    std::string linked_chat_;
    struct Catalog {
        std::vector<CharacterModel> rows;
        std::string diagnostic;
        std::future<ModelDiscovery> load;
        bool attempted = false;
    };
    // Keep the cancellation flag alive until all model discovery futures finish.
    std::atomic<bool> stopping_{false};
    std::array<Catalog, 2> catalogs_;
    std::size_t tab_ = 0;
    std::optional<CharacterModel> model_;
    bool leader_ = false;
    float scroll_ = 0;
    ChatView chat_;
    bool expanded_ = false;
    std::vector<std::pair<std::string, std::string>> recipients_;
};

}  // namespace agent_world
