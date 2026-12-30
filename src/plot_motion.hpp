#pragma once

#include "voxel_character.hpp"
#include "world.hpp"

#include <deque>

namespace agent_world {


constexpr double companion_visit_seconds = 3.6;

enum class Routine { walk, relax, companion, read, operate, build, study, plan, listen, wave, offer, receive, celebrate, attention, smoke };

enum class Greeting { wave, cookies, umbrella, high_five, retry };
constexpr Greeting greeting_for(unsigned chance, unsigned outcome, Greeting local) {
    // The rare trigger and its outcome are separate rolls, shared by both actors.
    return chance < 10 ? (outcome < 95 ? Greeting::high_five : Greeting::retry) : local;
}

struct Performer {
    std::string key;
    int station = -1;
    Vector2 feet{}, destination{};
    std::vector<Vector2> path;
    float step = 0, angle = .69f, offset = 0;
    double settled = 0, reaction = -10;
    EventKind last_event{};
    std::int64_t stamp = 0;
    std::size_t replies = 0;
    double reply_at = -10, visit_at = -10, smoke_at = -10;
    bool initialized = false;
    AvatarPose pose{};
    Routine routine = Routine::relax;
    float phase = 0;
    Greeting greeting = Greeting::wave;
    bool on_left = false;
};

struct MotionStyle {
    float speed = 2.75f;
    void (*gesture)(Performer&, float time) = nullptr;
    Greeting local = Greeting::wave;
};

struct Meeting {
    std::string from, to;
    bool report = false, social = false;
    double began = -1;
    Greeting greeting = Greeting::wave;
};

// Used by the map and the creator. These functions change poses only.
void apply_personality(Performer& actor, const Appearance& look, float time);
void paired_gesture(Performer& left, Performer& right, Greeting gesture, float seconds);

struct ReturnNote {
    Vector2 origin;
    std::string receiver;
    double started;
};

struct Parcel {
    int source = -1, target = -1;
    bool report = false;
    float flight = 0;
};

// All positions are local to the project, so rearranging islands doesn't
// change paths. Only sync() sees session metadata. The frame loop uses slots.
class PlotMotion {
public:
    void sync(const std::vector<const Agent*>& agents, const std::vector<Exchange>& events, double now);
    void child_stopped(const Agent& child, const std::vector<const Agent*>& agents, double now);
    const std::vector<ReturnNote>& notes() const { return notes_; }
    void advance(const std::vector<const Agent*>& agents, double now, MotionStyle style = {}, bool adult_mode = false);
    const std::vector<Performer>& cast() const { return cast_; }
    Parcel parcel() const { return parcel_; }
    bool has_meeting() const { return !meetings_.empty(); }

private:
    int index(const std::string& key) const;
    void schedule(Meeting meeting);
    std::vector<Performer> cast_;
    std::vector<Vector2> stations_;
    float crowd_scale_ = 1;
    std::deque<Meeting> meetings_;
    std::vector<ReturnNote> notes_;
    double last_frame_ = -1, next_visit_ = -1;
    unsigned visit_ = 0;
    std::string friend_;
    double next_flight_ = 2, landed_ = 0;
    double companion_free_ = -1;
    double next_smoke_ = -1;
    Parcel parcel_{};
};

} // namespace agent_world
