#include "setup/sample.hpp"

#include <algorithm>

namespace agent_world::setup {

Sample::Sample(double time) : start_(time) {
    auto& island = islands_.front();
    island.project = &project_;
    island.label = "Meadow";
    island.center = {};
    constexpr const char* names[]{"Pip", "Nova", "Ash"};
    for (std::size_t i = 0; i < crew_.size(); ++i) {
        Agent& a = crew_[i];
        a.provider = i == 1 ? Provider::claude : Provider::codex;
        a.project = project_.root;
        a.character_name = names[i];
        a.character_id = a.session_id = "sample-" + a.character_name;
        a.appearance = generated_look(a.character_id);
        a.orchestrator = i == 0;
        island.agents.push_back(&a);
    }
    advance(time);
}

bool Sample::advance(double time) {
    const int beat = static_cast<int>(std::max(0., time - start_) / 5.);
    if (beat == beat_) return false;
    beat_ = beat;
    const int phase = beat % 4;
    const bool report = phase == 3;
    exchanges_.clear();
    if (phase == 1 || report)
        exchanges_.push_back({std::to_string(beat), crew_[report ? 1 : 0].character_id,
                              crew_[report ? 0 : 1].character_id, report});
    auto& island = islands_.front();
    island.working = 0;
    for (std::size_t i = 0; i < crew_.size(); ++i) {
        auto& a = crew_[i];
        const bool active = i == 0 || (i == 1 && phase != 0) || (i == 2 && phase == 2);
        a.status = active ? Status::working : Status::idle;
        a.last_event = active ? EventKind::turn_start : EventKind::turn_stop;
        a.activity = !active ? Activity::ordinary : i == 0 ? Activity::planning :
                     i == 1 ? Activity::writing : Activity::reviewing;
        if (active) ++island.working;
    }
    return true;
}

const char* Sample::caption() const {
    constexpr const char* captions[]{"Pip plans a task", "Pip hands it to Nova",
                                     "Nova builds and Ash reviews", "Nova reports back to Pip"};
    return captions[beat_ % 4];
}

}  // namespace agent_world::setup
