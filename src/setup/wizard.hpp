#pragma once

#include "setup/wizard_flow.hpp"

#include <future>
#include <utility>

namespace agent_world {
class Typography;
namespace setup {

class Wizard {
public:
    explicit Wizard(const std::filesystem::path& state, bool auto_open = true);
    bool active() const { return active_; }
    bool busy() const { return job_.valid(); }
    void open();
    void tick(bool interactive, const Snapshot* incoming);
    void draw(const Typography& type) const;
    bool take_demo() { return std::exchange(demo_, false); }

private:
    void update();
    void submit();
    void activate(wizard::Command command, wizard::Slot slot);

    std::filesystem::path state_;
    wizard::Flow flow_;
    wizard::Card card_;
    wizard::Slot focus_ = wizard::primary;
    std::future<Report> job_;
    bool active_ = false, demo_ = false;
    double changed_ = 0, copied_until_ = 0;
};

}  // namespace setup
}  // namespace agent_world
