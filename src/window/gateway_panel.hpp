#pragma once

#include "characters.hpp"
#include "voxel_character.hpp"
#include "typography.hpp"
#include "window/gateway_setup.hpp"

namespace agent_world { class CharacterPanel; }

namespace agent_world::viewer {

class GatewayPanel {
public:
    GatewayPanel(const std::filesystem::path& state, const AvatarPortraits& portraits)
        : portraits_(portraits), state_(state), player_(state,false), manager_(state,true) {}
    static Rectangle button(Rectangle body);
    void badge(Rectangle body, const Typography& type, Vector2 mouse, bool restricted) const;
    bool visible() const { return visible_; }
    bool busy() const { return player_.busy() || manager_.busy(); }
    void show(std::string project = {}, bool restricted = false);
    void watch(bool restricted) { show({}, restricted); enter(Tab::home); }
    void hide();
    void select(const Agent& agent, CharacterPanel& panel, bool dictate=false);
    void poll(CharacterPanel& panel);
    const Character* conversation(const std::string& id) const {
        return !chat_.id.empty() && chat_.id==id ? &chat_ : nullptr;
    }
    const GatewayEvent& thread() const { return thread_; }
    bool pending_review() const { return !requests_.rows.empty(); }
    void browse(bool reviews);
    std::string send_openclaw(const Character& character, const std::string& op,
                              const std::string& text, const std::string& painted_run);
    void draw(Rectangle body, const Typography& type, bool interactive,
              const Snapshot* snapshot, bool restricted);

private:
    using Tab = GatewayPage;
    enum class Edit { none, create, rename, remove };
    void enter(Tab tab);
    void receive(GatewayEvent event, bool manage, CharacterPanel& panel);
    void copy_setup(int option);
    double copied_until_ = 0;
    void clear_chat();
    const AvatarPortraits& portraits_;
    Character chat_;
    bool open_chat_ = false, resolving_ = false;
    std::filesystem::path state_;
    GatewayLink player_, manager_;
    GatewayAccess access_;
    GatewayEvent play_, admin_, roster_, managed_, thread_, review_, requests_;
    ObserverForm form_;
    std::string agent_, notice_, submitted_, field_;
    bool credentials_ = false, confirm_forget_ = false;
    GatewayRow editing_;
    bool visible_ = false, opening_ = false, details_ = false;
    bool play_online() const { return play_.status == "connected"; }
    bool admin_online() const { return admin_.status == "connected"; }
    Tab tab_ = Tab::home;
    Edit edit_ = Edit::none;
    float scroll_ = 0;
    int focus_ = 0;
    std::size_t caret_ = 0;
    bool selected_ = false;
};

} // namespace agent_world::viewer
