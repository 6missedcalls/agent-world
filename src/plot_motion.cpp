#include "plot_motion.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace agent_world {
namespace {
constexpr float pi = 3.14159265f;
constexpr Vector2 spots[] = {
    {-2.86f,.06f}, {-.51f,-.46f}, {1.86f,-.25f}, // bench, map, crystal
    {1.50f,3.19f}, {-2.02f,2.98f}, {3.60f,-.42f}, {-3.78f,2.19f},
    {3.62f,2.06f}, {-.28f,3.24f}, {1.50f,-2.72f}
};

constexpr Vector2 meeting[] = {{-.66f,2.09f},{.71f,1.38f}};
constexpr Vector2 props[] = {{-2.76f,.87f},{.02f,.16f},{2.52f,.19f}};

float dist(Vector2 a, Vector2 b) { return std::hypot(a.x-b.x,a.y-b.y); }
float direction(Vector2 from, Vector2 to) { return std::atan2(to.x-from.x,to.y-from.y); }
float mix(float a,float b,float t) { return a+(b-a)*t; }
float cycle(float t) { return t-std::floor(t); }
float ease(float t) { t=std::clamp(t,0.f,1.f); return t*t*(3-2*t); }

std::string key(const Agent& a) {
    if (!a.character_id.empty()) return a.character_id;
    return std::string(name(a.provider)) + ":" + a.session_id + ":" + a.agent_id;
}

bool clear(Vector2 a, Vector2 b) {
    const float x=b.x-a.x, y=b.y-a.y;
    for (auto p : props) {
        const float t=std::clamp(((p.x-a.x)*x+(p.y-a.y)*y)/std::max(.00001f,x*x+y*y),0.f,1.f);
        if (dist({a.x+t*x,a.y+t*y}, p)<.73f) return false;
    }
    return true;
}

// Route through gaps beside the three solid props. This small visibility
// graph is only searched when a destination changes, never per walking step.
std::vector<Vector2> route(Vector2 from, Vector2 to) {
    if (clear(from,to)) return {to};
    Vector2 nodes[] = {from, {-3.86f,.06f},{-3.85f,1.67f},{-1.55f,.14f},{-1.48f,1.74f},
        {-.49f,-.51f},{1.12f,-.43f},{1.10f,1.32f},{3.48f,-.46f},{3.53f,1.15f},
        {1.79f,-.71f},{-.10f,1.26f},to};
    constexpr int n=std::size(nodes);
    float cost[n];
    int prev[n]{};
    bool used[n]{};
    std::fill_n(cost,n,std::numeric_limits<float>::max());
    cost[0]=0;
    for (int k=0; k<n; ++k) {
        int best=-1;
        for (int i=0; i<n; ++i)
            if (!used[i] && (best<0 || cost[i]<cost[best])) best=i;
        if (best==n-1 || cost[best]==std::numeric_limits<float>::max()) break;
        used[best]=true;
        for (int i=1; i<n; ++i) {
            const float next=cost[best]+dist(nodes[best],nodes[i]);
            if (!used[i] && next<cost[i] && clear(nodes[best],nodes[i])) {
                cost[i]=next;
                prev[i]=best;
            }
        }
    }
    std::vector<Vector2> path;
    for (int i=n-1; i; i=prev[i]) path.push_back(nodes[i]);
    return path;
}

bool available(const Agent& a) {
    return a.status==Status::idle && a.activity==Activity::ordinary;
}

void prune_returns(std::vector<ReturnNote>& notes, const std::vector<Performer>& cast, double now) {
    notes.erase(std::remove_if(notes.begin(),notes.end(),[&](const auto& note) {
        return now-note.started>1.25 || std::none_of(cast.begin(),cast.end(),[&](const auto& actor) {
            return actor.key==note.receiver;
        });
    }),notes.end());
}

void travel(Performer& a, Vector2 target, double now, float remaining) {
    if (dist(a.destination,target)>.01f) {
        a.destination=target;
        a.path=route(a.feet,target);
    }
    while (!a.path.empty() && remaining>0) {
        const auto waypoint=a.path.back();
        const float distance=dist(a.feet,waypoint);
        const float step=std::min(distance,remaining);
        remaining-=step;
        a.step+=step*6.2f;
        if (step>=distance) {
            a.feet=waypoint;
            a.path.pop_back();
            a.settled=now;
        } else {
            a.feet={mix(a.feet.x,waypoint.x,step/distance),mix(a.feet.y,waypoint.y,step/distance)};
        }
    }
}
} // namespace

void PlotMotion::child_stopped(const Agent& child, const std::vector<const Agent*>& agents, double now) {
    if (child.last_event!=EventKind::subagent_stop || child.agent_id.empty() || cast_.empty()) return;
    const int was=index(key(child));
    if (was<0) return; // Ignore old stops and never resurrect a departed worker.
    for (const auto* parent : agents) {
        const auto& session=parent->character_id.empty()?parent->session_id:parent->provider_session;
        if (parent->provider==child.provider && parent->agent_id.empty() && child.session_id==session) {
            // Returning reports can outnumber the actors still on the island.
            notes_.push_back({cast_[was].feet,key(*parent),now});
            break;
        }
    }
}

int PlotMotion::index(const std::string& k) const {
    for (std::size_t i=0; i<cast_.size(); ++i) if (cast_[i].key==k) return static_cast<int>(i);
    return -1;
}

void PlotMotion::schedule(Meeting m) {
    if (index(m.from)<0 || index(m.to)<0 || m.from==m.to) return;
    if (!meetings_.empty() && meetings_.front().social) meetings_.pop_front();
    if (meetings_.size()<cast_.size()*2) meetings_.push_back(std::move(m));
}

void PlotMotion::sync(const std::vector<const Agent*>& agents, const std::vector<Exchange>& events, double now) {
    const auto count=agents.size();
    // Preserve the workshop and the three prop positions. Larger groups
    // share the open lawn in staggered rows, with space for handoffs.
    stations_.assign(std::begin(spots),std::end(spots));
    crowd_scale_=1.f;
    if (count>stations_.size()) {
        for (int columns=6;;++columns) {
            const float pitch=8.6f/columns;
            stations_.resize(3);
            for (int row=0; row*pitch<4.9f; ++row) {
                for (int col=0; col<columns; ++col) {
                    Vector2 p{-4.3f+(col+.35f+.3f*(row%2))*pitch, 3.65f-row*pitch};
                    if (!clear(p,p)) continue;
                    const auto near=[&](Vector2 q){return dist(p,q)<pitch*.84f;};
                    if (std::any_of(spots,spots+3,near) || std::any_of(std::begin(meeting),std::end(meeting),near)) continue;
                    stations_.push_back(p);
                }
            }
            if (stations_.size()>=count) {
                crowd_scale_=std::min(.9f,pitch*.61f);
                break;
            }
        }
    }
    std::vector<Performer> next(count);
    std::vector<Meeting> children;
    for (std::size_t i=0; i<count; ++i) {
        const auto& a=*agents[i];
        auto& actor=next[i];
        actor.key=key(a);
        const int old=index(actor.key);
        if (old>=0) {
            actor=std::move(cast_[old]);
            if (a.completed_replies > actor.replies) {
                actor.reply_at = now;
                // A burst of replies sends several sparks. Finish the current
                // trip before choosing another desk, even if the roster sorts.
                if (now >= companion_free_) {
                    actor.visit_at = now;
                    companion_free_ = now+companion_visit_seconds;
                }
            }
            if ((actor.stamp!=a.last_event_ms || actor.last_event!=a.last_event) &&
                (a.last_event==EventKind::turn_stop || a.last_event==EventKind::turn_failed ||
                 a.last_event==EventKind::turn_interrupted)) actor.reaction=now;
        } else {
            unsigned seed=0;
            for (unsigned char c : actor.key) seed=seed*31+c;
            actor.offset=(seed%1000)*.01f;
            if (last_frame_>=0 && !a.agent_id.empty()) {
                for (std::size_t j=0; j<count; ++j) {
                    const auto& p=*agents[j];
                    if (p.provider==a.provider && p.agent_id.empty() &&
                        (p.character_id.empty() ? p.session_id : p.provider_session)==a.session_id)
                        children.push_back({key(p),actor.key});
                }
            }
        }
        actor.replies = a.completed_replies;
        actor.stamp=a.last_event_ms;
        actor.last_event=a.last_event;
    }
    cast_=std::move(next);
    // Offscreen islands still sync but skip advance().
    prune_returns(notes_,cast_,now);
    // Keep occupied places stable across sorting changes. Prioritize the map
    // for a lead, then reserve the two workstations for active characters.
    std::vector<bool> taken(stations_.size()), seated(count);
    const auto assign=[&](int spot, auto eligible) {
        for (int pass=0; pass<2; ++pass) for (std::size_t i=0;i<count;++i) {
            if (seated[i] || (pass==0 && cast_[i].station!=spot) || !eligible(*agents[i])) continue;
            cast_[i].station=spot;
            taken[spot]=seated[i]=true;
            return;
        }
    };
    assign(1,[](const Agent& a){return a.orchestrator || a.activity==Activity::planning || a.activity==Activity::reviewing;});
    const auto busy=[](const Agent& a){return a.status==Status::working;};
    for (std::size_t i=0; i<count; ++i) {
        const int old=cast_[i].station;
        if (!seated[i] && busy(*agents[i]) && old>=0 && old<3 && !taken[old])
            taken[old]=seated[i]=true;
    }
    for (int spot : {0,2,1}) if (!taken[spot]) assign(spot,busy);
    for (std::size_t i=0;i<count;++i) {
        const int old=cast_[i].station;
        if (!seated[i] && old>=3 && static_cast<std::size_t>(old)<taken.size() && !taken[old]) taken[old]=seated[i]=true;
    }
    std::size_t free=3;
    for (std::size_t i=0;i<count;++i) {
        auto& actor=cast_[i];
        if (!seated[i]) {
            while (free<taken.size() && taken[free]) ++free;
            if (free<taken.size()) actor.station=static_cast<int>(free++);
            else for (int spot : {2,0,1}) {
                if (!taken[spot]) { actor.station=spot; taken[spot]=true; break; }
            }
        }
        if (!actor.initialized) {
            actor.feet=actor.destination=stations_[actor.station];
            actor.initialized=true;
            actor.settled=now-.8;
            actor.pose.position={actor.feet.x,.054f,actor.feet.y};
        }
    }
    meetings_.erase(std::remove_if(meetings_.begin(),meetings_.end(),[&](const auto& m){
        const int i=index(m.from), j=index(m.to);
        return i<0 || j<0 || (m.social && (!available(*agents[i]) || !available(*agents[j])));
    }),meetings_.end());
    for (auto& m : children) schedule(std::move(m));
    for (const auto& e : events) schedule({e.from,e.to,e.report});
    parcel_={};
    if (next_visit_<0) next_visit_=now+3;
}

void PlotMotion::advance(const std::vector<const Agent*>& agents, double now, MotionStyle style, bool adult_mode) {
    const float dt=last_frame_<0 ? 0.f : static_cast<float>(std::clamp(now-last_frame_,0.,.16));
    last_frame_=now;
    prune_returns(notes_,cast_,now);
    parcel_={};
    if (meetings_.empty() && now>=next_visit_) {
        std::vector<std::size_t> idle;
        for (std::size_t i=0;i<cast_.size();++i)
            if (available(*agents[i]) && now-cast_[i].reaction>3) idle.push_back(i);
        if (idle.size()>=2) {
            schedule({cast_[idle[visit_%idle.size()]].key,cast_[idle[(visit_+1)%idle.size()]].key,false,true});
            ++visit_;
        }
        next_visit_=now+14;
    }
    // A lone idle character can interact with the garden, too. Real work
    // always preempts a visit, and idle animation never changes agent state.
    int host=index(friend_);
    if (host<0 || !available(*agents[host]) || !meetings_.empty() ||
        !cast_[host].path.empty() || now-landed_>=5.6) {
        friend_.clear();
        host=-1;
    }
    if (host<0 && meetings_.empty() && now>=next_flight_ && next_visit_-now>5.7) {
        for (std::size_t i=0;i<cast_.size();++i) {
            if (!available(*agents[i]) || !cast_[i].path.empty() || now-cast_[i].reaction<2) continue;
            host=static_cast<int>(i);
            friend_=cast_[i].key;
            landed_=now;
            next_flight_=now+12;
            break;
        }
    }
    Meeting* m=meetings_.empty()?nullptr:&meetings_.front();
    int left=m?index(m->from):-1, right=m?index(m->to):-1;
    if (m && stations_[cast_[left].station].x>stations_[cast_[right].station].x) std::swap(left,right);
    for (int i=0;i<static_cast<int>(cast_.size());++i) {
        auto& actor=cast_[i];
        const auto target=i==left?meeting[0]:i==right?meeting[1]:stations_[actor.station];
        travel(actor,target,now,dt*style.speed);
    }
    if (m && m->began<0 && cast_[left].path.empty() && cast_[right].path.empty()) m->began=now;
    const float elapsed=m && m->began>=0 ? static_cast<float>(now-m->began) : 0.f;
    // One short break per island. Recheck eligibility every frame so work
    // and switching Adult mode off also cancel an in-progress puff.
    constexpr double smoke_seconds=3.2;
    if (!adult_mode) next_smoke_=-1;
    else if (next_smoke_<0) next_smoke_=now+5;
    const bool quiet=adult_mode && !m && notes_.empty() &&
        std::all_of(agents.begin(),agents.end(),[](const Agent* a) {
            return available(*a) && !a->native_children && a->agent_id.empty();
        });
    for (int i=0;i<static_cast<int>(cast_.size());++i) {
        auto& actor=cast_[i];
        const auto& a=*agents[i];
        auto& pose=actor.pose;
        pose={};
        pose.position={actor.feet.x,.054f,actor.feet.y};
        pose.scale=crowd_scale_*(a.agent_id.empty()?1.f:.82f);
        const float t=static_cast<float>(now)+actor.offset;
        const float rest=static_cast<float>(now-actor.settled);
        float yaw=.68f;
        float phase=cycle(t*.32f);
        auto routine=Routine::relax;
        pose.lift=.018f*(1+std::sin(t*2.9f));
        pose.blink=cycle(t*.247f)<.034f;
        if (!actor.path.empty()) {
            routine=Routine::walk;
            yaw=direction(actor.feet,actor.path.back());
            pose.stride=std::sin(actor.step);
            pose.lift=.08f*std::abs(pose.stride);
        } else if (i==left || i==right) {
            yaw=direction(actor.feet,meeting[i==left?1:0]);
            const bool source=actor.key==m->from;
            phase=elapsed;
            if (m->social) {
                routine=Routine::wave;
                const float wave=elapsed-(source?0.f:.63f);
                pose.right_arm=ease(wave*3)*ease((1.78f-wave)*3)*(2.14f+.50f*std::sin(11*wave));
                pose.nod=.16f*std::sin(wave*6);
            } else {
                routine=source?Routine::offer:Routine::receive;
                pose.left_arm=pose.right_arm=ease(elapsed*3)*ease((2.04f-elapsed)*2.4f)*(source?1.34f:1.11f);
                pose.nod=.26f*ease(elapsed*3)*ease((2-elapsed)*3);
                if (!source) pose.nod+=.21f*std::sin((elapsed-1.26f)*9)*ease((elapsed-1.26f)*7);
            }
        } else if (a.status!=Status::working && now-actor.reaction<1.75 && a.activity!=Activity::waiting) {
            phase=static_cast<float>((now-actor.reaction)/1.75);
            if (a.last_event==EventKind::turn_stop) {
                routine=Routine::celebrate;
                const float jump=std::min(1.f,phase*2.5f);
                pose.position.y+=1.26f*jump*(1-jump);
                pose.left_arm=pose.right_arm=2.35f*ease(phase*8)*ease((.82f-phase)*3);
            } else {
                routine=Routine::attention;
                pose.nod=.32f;
                pose.glance=std::sin(phase*16)*.34f;
            }
        } else if (i==host) {
            routine=Routine::companion;
            phase=static_cast<float>(now-landed_)/5.6f;
            const float greet=ease(phase*4)*ease((1-phase)*4);
            pose.right_arm=greet*(1.94f+.10f*std::sin(phase*14));
            pose.glance=.54f*greet;
            pose.nod=.27f*greet;
            yaw=.32f;
        } else if (a.activity==Activity::waiting || a.activity==Activity::queued) {
            routine=Routine::listen;
            pose.glance=.65f*std::sin(t*1.45f);
            pose.left_arm=.48f+.4f*std::sin(t*1.9f);
        } else if (a.status==Status::working) {
            if (actor.station<3) yaw=direction(actor.feet,props[actor.station]);
            if (actor.station>=3) {
                // A portable workspace for every extra worker. Alternate hands,
                // then glance up to inspect the result. Reading is idle only.
                routine=Routine::operate;
                phase=cycle(t*(a.activity==Activity::writing?.51f:.38f));
                const float inspect=ease((phase-.60f)*7)*ease((1-phase)*7);
                const float tap=std::sin(phase*8*pi);
                pose.left_arm=1.03f-.52f*tap*(1-inspect);
                pose.right_arm=1.03f+.52f*tap+.58f*inspect;
                pose.nod=.26f+.095f*std::cos(phase*16*pi)-.34f*inspect;
                pose.glance=.29f*std::sin(phase*2*pi);
                pose.lift+=.066f*(1-std::abs(tap))+.067f*inspect;
                yaw+=.32f*std::sin(phase*2*pi);
            } else if (actor.station==0) {
                routine=Routine::build;
                phase=cycle(t*.91f);
                const float swing=ease((phase-.14f)/.52f)*(1-ease((phase-.66f)/.18f));
                pose.right_arm=.24f+swing*1.75f;
                pose.left_arm=.96f+.12f*std::sin(phase*2*pi);
                pose.lift+=swing*.065f;
                pose.nod=.29f-swing*.31f;
            } else if (actor.station==1) {
                routine=Routine::plan;
                pose.right_arm=1.18f+.34f*std::sin(phase*4*pi);
                pose.left_arm=1.0f;
                pose.nod=.24f+.12f*std::sin(phase*2*pi);
                pose.glance=.32f*std::cos(phase*2*pi);
            } else {
                routine=Routine::study;
                pose.left_arm=1.42f+.56f*std::cos(t*3);
                pose.right_arm=1.42f+.56f*std::sin(t*3);
                pose.nod=.1f+.24f*std::cos(t*3);
            }
        } else if (quiet && rest>1 && now-actor.visit_at>=companion_visit_seconds &&
                   (now>=next_smoke_ || (actor.routine==Routine::smoke && now-actor.smoke_at<smoke_seconds))) {
            if (now>=next_smoke_) {
                actor.smoke_at=now;
                next_smoke_=now+32+actor.offset;
                // Leave room for the smoke ring before the next social or
                // garden visit. Real assignments still interrupt immediately.
                next_visit_=std::max(next_visit_,now+smoke_seconds);
                next_flight_=std::max(next_flight_,now+smoke_seconds);
            }
            routine=Routine::smoke;
            phase=static_cast<float>((now-actor.smoke_at)/smoke_seconds);
            const float puff=ease(phase*5)*ease((.84f-phase)*4);
            pose.glance=.36f*puff;
            pose.nod=-.18f*puff+.13f*std::sin(phase*4*pi)*puff;
            pose.right_arm=1.88f*puff;
            pose.blink=phase>.26f && phase<.40f;
        } else {
            const float mood=cycle(t/11.f);
            pose.glance=.5f*std::sin(t*1.3f);
            if (mood<.44f) {
                routine=Routine::read;
                pose.nod=.27f+.06f*std::sin(t*4);
                pose.glance*=.38f;
                pose.left_arm=1.20f;
                pose.right_arm=1.20f+.28f*std::sin(t*2);
            } else if (mood>.76f) {
                const float stretch=std::sin((mood-.76f)*pi/.24f);
                pose.right_arm=pose.left_arm=2.60f*stretch;
                pose.nod=-.30f*stretch;
            }
        }
        const float turn=yaw-actor.angle;
        actor.angle+=std::atan2(std::sin(turn),std::cos(turn))*std::min(1.f,dt*10);
        pose.yaw=actor.angle;
        actor.routine=routine;
        actor.phase=phase;
        if (style.gesture) style.gesture(actor,t);
        if (routine!=Routine::walk) {
            const float blend=ease(rest*4);
            pose.left_arm*=blend;
            pose.right_arm*=blend;
        }
    }
    for (const auto& note : notes_) {
        const int target=index(note.receiver);
        auto& pose=cast_[target].pose;
        const float t=static_cast<float>(now-note.started);
        if (t>.65f && cast_[target].routine!=Routine::walk) {
            pose.left_arm=1.55f*ease((t-.65f)*5);
            pose.nod=.24f*std::sin((t-.65f)*6);
        }
    }
    if (m && m->began>=0) {
        if (!m->social && elapsed>.20f && elapsed<1.91f)
            parcel_={index(m->from),index(m->to),m->report,ease((elapsed-.56f)/.80f)};
        if (elapsed>(m->social?2.55f:2.18f)) {
            meetings_.pop_front();
            next_visit_=now+9;
        }
    }
}

} // namespace agent_world
