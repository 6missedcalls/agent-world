#pragma once

#include "window/gateway_link.hpp"
#include <utility>

namespace agent_world::viewer {

enum class GatewayPage { home, hermes, plugin, connect, chats, approvals, agents };

inline bool local_page(GatewayPage page) {
    return page == GatewayPage::home || page == GatewayPage::hermes || page == GatewayPage::plugin;
}

// Local setup works without a connection. Never seed a private form from a
// selected project, a device ID or the previous form. These fields are
// disposable and never change the map's visibility or connection grants.
struct ObserverForm {
    std::string project, hermes_project, agent = "main", gateway = "local", feedback;
    bool fixed = false, restricted = false;

    void open(bool privacy, std::string selected, const GatewayAccess& access) {
        *this = {};
        restricted = privacy;
        if (!privacy) {
            project = std::move(selected);
            gateway = access.gateway_id;
        }
    }

    GatewayPage initial(bool requests) const {
        return requests && !restricted ? GatewayPage::approvals : GatewayPage::home;
    }

    bool permits(GatewayPage page) const { return !restricted || local_page(page); }
};

} // namespace agent_world::viewer
