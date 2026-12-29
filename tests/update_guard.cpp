#include "apple/update_guard.hpp"

#include <stdexcept>

using namespace agent_world;
using namespace agent_world::updates;
using namespace std::chrono_literals;

void require(bool result) {
    if (!result) throw std::runtime_error("unsafe update decision");
}

int main() {
    CharacterState roster;
    roster.characters.resize(3);
    require(runner_idle(roster));
    auto& worker = roster.characters.back();
    worker.running = true;
    require(!runner_idle(roster));
    worker.running = false;
    worker.queued = true;
    require(!runner_idle(roster));
    worker.queued = false;
    roster.save_pending = true;
    require(!runner_idle(roster));
    roster.save_pending = false;
    roster.storage_error = "disconnected";
    require(!runner_idle(roster));

    auto now = Clock::time_point{} + 20s;
    Snapshot raw;
    require(!hooks_idle(nullptr, false, now, now));
    require(!hooks_idle(&raw, true, now, now));
    require(!hooks_idle(&raw, false, {}, now));
    require(!hooks_idle(&raw, false, now - 3s, now));
    require(!hooks_idle(&raw, false, now + 1s, now));
    raw.agents.resize(2);
    raw.agents.back().project = "hidden";
    raw.agents.back().agent_id = "child";
    for (auto provider : {Provider::codex, Provider::claude}) {
        raw.agents.back().provider = provider;
        raw.agents.back().status = Status::working;
        require(!hooks_idle(&raw, false, now, now));
        raw.agents.back().status = Status::ended;
        require(hooks_idle(&raw, false, now, now));
    }

    Restart restart;
    int calls = 0;
    restart.defer([&] { require(!restart.pending()); ++calls; });
    restart.defer([&] { throw std::runtime_error("replaced a pending restart"); });
    auto poll = [&](bool ready) { restart.poll(now, [=] { return ready; }); now += 1s; };
    for (int i = 0; i < 5; ++i) poll(true);
    poll(false); // A new turn just before the deadline.
    for (int i = 0; i < 5; ++i) poll(true);
    now += 20min;
    for (int i = 0; i < 5; ++i) poll(true);
    require(calls == 0 && restart.pending());
    poll(true);
    poll(true);
    require(calls == 1 && !restart.pending());
    restart.defer([&] { ++calls; });
    restart.cancel();
    for (int i = 0; i < 10; ++i) poll(true);
    require(calls == 1 && !restart.pending());
}
