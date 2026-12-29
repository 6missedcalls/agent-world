#include "companion.hpp"
#include "raymath.h"

#include <algorithm>
#include <cmath>

namespace agent_world {
namespace {

constexpr float tau = 6.2831853f, front = .714f;
constexpr auto nest = companion_nest;
constexpr float visit=static_cast<float>(companion_visit_seconds);
constexpr Color bark{139,81,58,255}, gold{255,185,66,255}, bud{255,94,126,255},
    mint{142,230,116,255}, fern{54,159,94,255}, cream{255,245,187,255},
    hull{50,46,104,255}, steel{106,103,187,255}, rose{255,75,172,255},
    aqua{61,246,248,255}, ice{204,246,255,255};

float ease(float u) {
    u = std::clamp(u,0.f,1.f);
    return u*u*(3-2*u);
}

float window(float t, float start, float peak, float release, float end) {
    return ease((t-start)/(peak-start))*ease((end-t)/(end-release));
}

float patrol_time(unsigned level, double now) {
    return static_cast<float>(std::fmod(now,level>=1000 ? 26. : 16.));
}

// Camera-relative offsets. Positions stay local until the draw pass so the
// same route works on a reordered island and in the viewer's hit test.
Vector3 at(Vector3 p, float x, float y, float z) {
    return {p.x+x*std::cos(front)+z*std::sin(front), p.y+y,
            p.z+z*std::cos(front)-x*std::sin(front)};
}

Vector3 lookout(unsigned level) {
    return at(nest,1.57f,level>=2000 ? 1.88f : .67f,-.79f);
}

Vector3 garden() { return at(nest,-1.85f,-1.31f,1.15f); }

// Use only the cast that actually made it through the viewer's filters.
// Rank by stable seats, not by list order (recent activity reorders it).
struct Desks {
    const Performer* favorite = nullptr;
    const Performer* other = nullptr;
    bool busy = false;
};

Desks desks(const PlotMotion& plot, unsigned level) {
    Desks result;
    const auto score = [level](const Performer& actor) {
        if (level>=75 && level<100) return Vector3DistanceSqr(nest,actor.pose.position);
        return static_cast<float>(actor.station);
    };
    for (const auto& actor : plot.cast()) {
        switch (actor.routine) {
        case Routine::build: case Routine::plan: case Routine::operate: case Routine::study:
        case Routine::offer: case Routine::receive: result.busy=true; break;
        default: break;
        }
        if (!result.favorite || score(actor)<score(*result.favorite)) {
            result.other=result.favorite;
            result.favorite=&actor;
        } else if (!result.other || score(actor)<score(*result.other)) result.other=&actor;
    }
    return result;
}

void patrol(CompanionPose& pose, const Companion& pet, unsigned level,
            const PlotMotion& plot, double now) {
    const auto home=pose.position;
    const auto crew=desks(plot,level);
    const float time=patrol_time(level,now);
    if (level>=50 && !crew.busy && !plot.has_meeting()) {
        // Settle into the cushion before the next trip. Folded paws sit
        // directly on the bed even in Neon, where the pet normally floats.
        pose.rest=window(time,0,1,3.1f,4);
        pose.position.y+=(nest.y+.74f+.024f*std::sin(time*4)-home.y)*pose.rest;
    }
    if (time<4) return;

    // A single worker gets a desk visit and a loop around the near side.
    // With nobody in view a young pet stays home. Fliers use the clear lawn.
    if (!crew.favorite && level<100) return;
    const auto goal=[&](const Performer* actor, float side) {
        const float height=level>=8000 ? 3.12f : level>=100 ? 2.44f : 1.65f;
        return actor ? at(actor->pose.position,side*.95f,height,.12f)
                     : at(nest,side*2.8f,2.18f,-2.5f);
    };
    const auto first=goal(crew.favorite,-1);
    const auto second=goal(crew.other,1);
    // Each segment meets the next with zero velocity and bank. Add the arc
    // after easing so a landing does not instantly reverse a vertical drop.
    auto leg=[&](Vector3 a,Vector3 b,float begin,float end,float lift,float turn) {
        float u=ease((time-begin)/(end-begin));
        float arc=4*u*(1-u);
        pose.position=at(Vector3Lerp(a,b,u),turn*arc,lift*arc,0);
        pose.bank=std::clamp(turn,-1.f,1.f)*arc;
        pose.yaw+=arc*std::clamp((b.x-a.x)-(b.z-a.z),-.76f,.76f);
        pose.flight=arc;
        return u;
    };
    if (time<10) {
        if (level<100) {
            if (level<75) leg(home,first,4,6,1.18f,0);
            else {
                const auto middle=Vector3Lerp(home,first,.5f);
                if (time<5) leg(home,middle,4,5,1,0);
                else leg(middle,first,5,6,.85f,0);
            }
        } else if (time<7) leg(home,first,4,7,1.1f,-.56f);
        else leg(first,second,7,10,.68f,level>=8000 ? 1.12f : .48f);
        return;
    }
    if (time<13) {
        const float u=leg(level>=100 ? second : first,home,10,13,.95f,0);
        if (level>=250) {
            pose.position=at(pose.position,.86f*std::sin(tau*u),0,.53f*(1-std::cos(tau*u)));
            pose.bank=std::sin(tau*u)*.74f;
        }
        return;
    }
    if (level<1000) return;
    const auto roof=at(lookout(level),0,.99f,0);
    if (time<17) {
        leg(home,roof,13,15,.72f,.57f);
        pose.yaw-=.74f*window(time,15,15.6f,16.5f,17);
    } else if (time<22) {
        if (level<5000) {
            leg(roof,home,17,level>=3500 ? 18.4f : 20,level>=3500 ? .06f : .53f,-.56f);
            if (level>=3500) pose.dive=window(time,17,17.28f,17.78f,18.2f);
        } else {
            // Fly out past the lip before dropping below deck. The lower
            // garden hangs off the near face, well clear of adjacent plots.
            const auto lip=at(nest,-.7f,1.83f,2.03f);
            const auto low=at(garden(),0,level>=6500 ? .85f : .40f,.7f);
            const auto rise=at(nest,-.95f,1.76f,2.2f);
            if (time<18) leg(roof,lip,17,18,.26f,.4f);
            else if (time<19.3f) {
                leg(lip,low,18,19.3f,0,-.35f);
                pose.dive=window(time,18,18.22f,18.75f,19.21f);
            } else if (time<21) {
                const float u=leg(low,rise,19.64f,21,.23f,0);
                if (level>=7500) {
                    pose.position=at(pose.position,.7f*std::sin(tau*u),0,.33f*(1-std::cos(tau*u)));
                    pose.bank=-std::sin(tau*u);
                }
            } else leg(rise,level>=7500 ? roof : home,21,22,.4f,.42f);
        }
    } else {
        // Each completed training goal adds a new bank, climb or turn to
        // the practice pass. No counters are advanced by animation time.
        const auto drills=pet.training().completed;
        const float turn=(drills%2 ? -1.f : 1.f)*(.65f+.13f*(drills/2%5));
        const float u=leg(level>=7500 ? roof : home,home,22,25,.89f+.18f*(drills/10%4),turn);
        pose.position=at(pose.position,0,0,.74f*std::sin(tau*u));
        pose.bank+=.25f*std::sin(tau*u);
        pose.bank=std::clamp(pose.bank,-1.f,1.f);
    }
}

// Follow the actual mail paths from the two scenery renderers. Only an
// active transfer may interrupt a patrol. Idle greetings never invent mail.
void escort(CompanionPose& pose, const PlotMotion& plot, unsigned level, bool neon, double now) {
    const auto join=[&](Vector3 goal, float blend) {
        pose.position=Vector3Lerp(pose.position,goal,blend);
        pose.flight+=(1-pose.flight)*blend;
        pose.rest*=1-blend;
        pose.dive*=1-blend;
    };
    const auto& cast=plot.cast();
    const auto parcel=plot.parcel();
    if (parcel.source>=0 && parcel.target>=0) {
        const auto hands=[&](int i) {
            const auto& pose=cast[i].pose;
            const auto right=hand_position(pose,true);
            return neon ? right : Vector3Lerp(right,hand_position(pose,false),.5f);
        };
        const float u=parcel.flight;
        const float t=cast[parcel.source].phase;
        auto point=Vector3Lerp(hands(parcel.source),hands(parcel.target),u);
        point.y+=neon ? .23f+4.4f*u*(1-u) : .21f+3.6f*u*(1-u);
        join(at(point,.65f*(2*u-1),1.31f,-.38f),window(t,.20f,.56f,1.36f,1.91f));
    }
    // Native reports can overlap. A trained formation flies between the
    // two incoming notes until they converge on the receiving lead.
    Vector3 formation{};
    float strength=0;
    for (const auto& note : plot.notes()) {
        const float age=static_cast<float>(now-note.started);
        const float weight=window(age,0,.35f,.91f,1.25f);
        if (weight<=0) continue;
        const auto lead=std::find_if(cast.begin(),cast.end(),[&](const auto& a){return a.key==note.receiver;});
        if (lead==cast.end()) continue;
        const float u=std::min(1.f,age/(neon ? .95f : 1.25f));
        auto p=Vector3Lerp({note.origin.x,1,note.origin.y},hand_position(lead->pose,false),u);
        p.y+=4.4f*u*(1-u);
        const bool paired=strength>0;
        formation=Vector3Lerp(formation,p,weight/(strength+weight));
        strength+=weight;
        if (paired || level<8500) break;
    }
    if (strength>0) join(at(formation,.73f,1.18f,-.17f),std::min(1.f,strength));
}

const Performer* visitor(const PlotMotion& motion, double now) {
    const Performer* latest=nullptr;
    for (const auto& actor : motion.cast()) {
        if (actor.visit_at>=0 && now>=actor.visit_at && now-actor.visit_at<companion_visit_seconds+.95 &&
            (!latest || latest->visit_at<actor.visit_at)) latest=&actor;
    }
    return latest;
}

} // namespace

CompanionPose companion_pose(const Companion& pet, const PlotMotion& motion, IslandStyle style, double now, bool preview) {
    const float t=static_cast<float>(now);
    const bool neon=style==IslandStyle::neon;
    const float play=std::clamp(static_cast<float>(now-pet.played)/1.6f,0.f,1.f);
    const float leap=4*play*(1-play);
    const float bob=neon ? .10f*std::sin(t*3.6f) : .028f*std::sin(t*4.f);
    CompanionPose pose{};
    pose.preview=preview;
    pose.yaw=front+(preview ? .13f : .22f)*std::sin(t*1.65f);
    pose.bounce=leap;
    if (!pet.stage) {
        if (pet.ready()) pose.yaw+=.42f*std::sin(11*t)*std::pow(std::max(0.f,std::cos(2*t)),4.f);
        pose.position=at(nest,0,.67f+bob+.47f*leap,0);
        return pose;
    }
    const unsigned level=pet.form_level();
    const float lift=level>=20 ? .32f+.10f*std::sin(t*2) : 0;
    const auto home=at(nest,0,.77f+(neon?.16f:0.f)+bob+lift,0);
    pose.position=home;
    if (preview && pet.played<0 && level>=50 && level<100) {
        // The close-up has room for a nap or a first jump on the spot.
        if (level<75) {
            pose.rest=1;
            pose.position.y=nest.y+.74f+.024f*std::sin(t*4);
        } else {
            const float u=std::min(1.f,std::fmod(t,1.65f)/.86f);
            pose.flight=4*u*(1-u);
            pose.position.y+=.27f*pose.flight;
        }
    }
    if (!preview) {
        if (level>=30) patrol(pose,pet,level,motion,now);
        if (level>=500) escort(pose,motion,level,neon,now);
        const auto* actor=visitor(motion,now);
        if (actor && !(pet.upgraded && pet.stage==1 && actor->visit_at<=pet.played)) {
            const float age=static_cast<float>(now-actor->visit_at);
            const float u=window(age,0,1.2f,visit-1.2f,visit);
            const float returning=window(age,1.2f,visit-1.2f,visit,visit+.95f);
            const auto goal=at(actor->pose.position,.92f,(level>=8000 ? 1.08f : 1.62f)+bob,.34f);
            pose.position=Vector3Lerp(Vector3Lerp(pose.position,home,returning),goal,u);
            pose.position.y+=(neon ? 1.42f : 1.92f)*4*u*(1-u);
            if (level>=250 && age>visit-1.2f && age<visit) {
                pose.position=at(pose.position,.75f*std::sin(u*tau),0,.48f*(1-std::cos(u*tau)));
                pose.bank=std::sin(u*tau);
            }
            pose.yaw-=1.2f*u;
            pose.flight=std::max(pose.flight*(1-returning)*(1-u),4*u*(1-u));
            pose.dive*=(1-u)*(1-returning);
            pose.rest*=(1-u)*(1-returning);
        }
        // A handoff or reply can interrupt the lowest part of a dive.
        // Clear the near edge before crossing it, in either direction.
        if (level>=5000 && pose.position.y<.74f) {
            const float edge=ease((6.64f-pose.position.z)/1.29f);
            pose.position.y+=(.74f-pose.position.y)*edge;
        }
    }
    // Offset Play from the current flight, including a delivery in progress.
    if (play<1) {
        pose.rest*=1-leap;
        pose.flight=std::max(pose.flight,leap);
        if (neon) {
            const float spin=ease((play-.1f)/.8f);
            pose.position=at(pose.position,1.24f*leap*std::sin(tau*play),1.65f*std::sin(spin*tau*.5f),.67f*leap);
            pose.yaw+=tau*spin;
        } else {
            const float hop=play<.72f ? play/.72f : (play-.72f)/.28f;
            pose.position=at(pose.position,.81f*leap*std::sin(tau*play),(play<.72f ? 1.42f : .35f)*4*hop*(1-hop),.8f*leap);
            pose.yaw+=.72f*std::sin(2*tau*play)*leap;
        }
    }
    return pose;
}

Vector3 pet_star_position(unsigned index, Vector3 tip, const PlotMotion& motion, Vector3 center,
                          double now, const CompanionPose& pose) {
    if (pose.preview) return tip;
    // Stagger the outgoing stars along the pet's desk circuit. A saved
    // reply can call them out between circuits too. Each route rejoins its
    // exact animated tip rather than a cached point at the nest.
    const float delay=index*.083f;
    const float t=static_cast<float>(std::fmod(now,26.))-delay;
    float dispatch=std::max(ease(pose.bounce),window(t,3.6f,5.8f,9.7f,12.1f));
    const auto* reporting=visitor(motion,now);
    if (reporting)
        dispatch=std::max(dispatch,window(static_cast<float>(now-reporting->visit_at)-delay,0,1,1.72f,2.9f));
    const auto parcel=motion.parcel();
    if (dispatch<=0 && !parcel.report && motion.notes().empty()) return tip;
    const float angle=index*tau/9+.32f*t;
    Vector3 target=at(nest,2.52f*std::sin(angle),2.2f+.8f*std::cos(angle),-1.65f);
    const auto& crew=motion.cast();
    if (!crew.empty()) {
        const auto start=reporting ? static_cast<std::size_t>(reporting-crew.data()) : 0;
        const auto& actor=crew[(start+index)%crew.size()];
        target=at(actor.pose.position,1.05f*std::sin(angle),2.27f+.63f*std::cos(angle),-.65f);
    }
    const float arc=4*dispatch*(1-dispatch);
    auto star=at(Vector3Lerp(tip,Vector3Add(center,target),dispatch),
              std::sin(angle)*1.36f*arc,arc*(1.2f+.55f*std::cos(angle)),0);
    // A return can begin while the other stars are still perched. Send
    // one guide per report, even when there is no saved character reply.
    if (index<motion.notes().size()) {
        const auto& note=motion.notes()[index];
        const auto lead=std::find_if(crew.begin(),crew.end(),[&](const auto& a){return a.key==note.receiver;});
        if (lead!=crew.end()) {
            const float age=static_cast<float>(now-note.started);
            const float u=std::clamp(age/1.08f,0.f,1.f);
            auto p=Vector3Lerp({note.origin.x,1,note.origin.y},hand_position(lead->pose,false),u);
            p.y+=.56f+4.4f*u*(1-u);
            star=Vector3Lerp(star,Vector3Add(center,p),window(age,0,.26f,.99f,1.25f));
        }
    } else if (index==motion.notes().size() && parcel.report && parcel.source>=0) {
        const auto& source=crew[parcel.source];
        const float u=parcel.flight;
        auto p=Vector3Lerp(hand_position(source.pose,true),hand_position(crew[parcel.target].pose,true),u);
        p.y+=.88f+4*u*(1-u);
        star=Vector3Lerp(star,Vector3Add(center,p),window(source.phase,.2f,.56f,1.36f,1.91f));
    }
    return star;
}

namespace {

void star(Vector3 p, float size, Color color) {
    draw_block(p,{size,size*.32f,size*.29f},color,front);
    draw_block(p,{size*.32f,size,size*.29f},color,front);
}

// A pot grows beside the original perch. Replies first bring back the seed,
// then water its leaves. Neon uses the same transfer to refill a battery.
void tend(Vector3 base, Vector3 p, unsigned level, bool neon, float age) {
    const auto pot=at(base,-1.02f,.1f,.16f);
    const Color frame=neon ? hull : bark, bright=neon ? aqua : mint;
    draw_block(pot,{.43f,.26f,.39f},frame,front);
    draw_block(at(pot,0,.14f,0),{.54f,.085f,.48f},neon ? steel : gold,front);
    const auto seed=at(pot,0,.28f,0);
    draw_block(seed,{.19f,.21f,.19f},neon ? rose : cream,front,.55f);
    if (level>=40) {
        const float growth=window(age,3.3f,3.71f,3.9f,4.49f);
        if (neon) {
            draw_block(at(pot,0,.42f,0),{.36f,.56f,.24f},steel,front);
            draw_block(at(pot,0,.74f,0),{.18f,.07f,.15f},aqua,front);
            for (int i=0;i<3;++i)
                draw_block(at(pot,0,.28f+i*.15f,.13f),{.25f,.086f,.05f},
                           i==2 && growth<.5f ? hull : aqua,front);
        } else {
            draw_block(at(pot,0,.44f,0),{.07f,.52f,.07f},fern,front);
            for (int side : {-1,1})
                draw_block(at(pot,side*.14f,.49f+.07f*side,.04f),{.25f,.13f,.16f},mint,front,.64f);
            draw_block(at(pot,0,.76f+.08f*growth,0),{.24f,.24f,.24f},bud,front,.72f);
        }
        if (growth>0) star(at(pot,0,1.01f+.16f*growth,0),growth*.34f,bright);
    }
    if (age<1.4f || age>3.9f) return;
    const float drop=ease((age-3.05f)/.7f);
    const float size=.23f*window(age,1.4f,1.68f,3.63f,3.9f);
    const auto cargo=at(p,-.33f,-.27f,.52f);
    const auto finish=level<40 ? seed : at(pot,0,.75f,0);
    auto spot=Vector3Lerp(cargo,finish,drop);
    spot.y+=2.9f*drop*(1-drop);
    draw_block(spot,{size,size*1.34f,size},level<40 ? (neon ? rose : cream) : aqua,front,.42f);
}

void build_home(Vector3 base, Vector3 center, unsigned level, bool neon, float t) {
    const auto frame=neon ? hull : bark, edge=neon ? steel : fern;
    const auto bright=neon ? aqua : mint;
    for (int i=-4;i<=4;++i) {
        const float a=i*.52f;
        auto pad=at(base,.76f*std::sin(a),.17f,-.58f*std::cos(a));
        draw_block(pad,{.43f,.21f,.22f},i%2 ? edge : frame,front-a,neon ? 0 : .37f);
        draw_block(at(pad,0,.14f,0),{.22f,.08f,.16f},bright,front-a);
    }
    if (level<1000) return;
    const auto ledge=Vector3Add(center,lookout(level));
    const float rise=ledge.y-center.y;
    draw_block(at(ledge,0,-.5f*rise,0),{.2f,rise,.21f},frame,front);
    draw_block(ledge,{1.28f,.17f,.66f},edge,front);
    draw_block(at(ledge,0,.105f,0),{1.03f,.06f,.54f},bright,front);
    if (level<2000) return;
    for (int side : {-1,1}) {
        draw_block(at(ledge,.48f*side,-.3f,0),{.23f,.46f,.36f},frame,front);
        draw_block(at(ledge,.59f*side,-.14f,0),{.27f,.16f,.43f},neon ? rose : mint,front);
    }
    if (level<6500) return;
    const auto bed=Vector3Add(center,garden());
    draw_block(bed,{2.23f,.19f,.53f},neon ? steel : bark,front);
    draw_block(at(bed,0,.046f,.27f),{2.23f,.057f,.05f},neon ? aqua : mint,front);
    for (int side : {-1,1}) {
        // The bed follows the camera plane. Its brackets run straight
        // back to the near edge, hence their different lengths.
        const auto cable=at(bed,.88f*side,.61f,0);
        const float reach=cable.z-center.z-4.8f;
        draw_block(cable,{.09f,1.26f,.08f},edge,front);
        draw_block({cable.x,center.y-.05f,cable.z-reach*.5f},{.14f,.13f,reach+.15f},edge,0);
        draw_block(at(cable,0,.57f,0),{.2f,.16f,.2f},bright,front);
    }
    for (int i=-3;i<=3;++i) {
        const float wave=.1f*std::sin(t*2+i);
        const float h=.36f+.09f*(i%3)+(neon ? wave : 0);
        const auto plant=at(bed,.3f*i,-h*.5f,.11f);
        draw_block(plant,{neon ? .19f : .11f,h,.14f},edge,front);
        draw_block(at(plant,wave*.34f,-h*.5f,0),{.23f,.19f,.2f},
                   i%2 ? bright : (neon ? rose : bud),front,neon ? 0 : .58f);
        if (!neon) {
            draw_block(at(plant,.07f,.09f,0),{.19f,.13f,.22f},mint,front,.27f);
            draw_block(at(plant,-.09f,-.02f,.04f),{.2f,.12f,.16f},fern,front,-.27f);
        }
    }
    if (level>=7500) {
        for (int i=0;i<6;++i) {
            const float u=std::fmod(t*.64f+i/6.f,1.f);
            const float a=tau*u+i;
            const float size=.11f*std::sin(u*tau*.5f);
            draw_block(at(bed,.7f*std::sin(a)+.9f*u,2.9f*u,.62f+.35f*std::cos(a)),
                       {size,size*1.64f,size},i%2 ? bright : cream,front);
        }
    }
}

} // namespace

void draw_pet_habitat(const Companion& pet, const PlotMotion& motion, IslandStyle style, Vector3 center,
                      double now, const CompanionPose& pose) {
    const auto level=pet.form_level();
    if (level<35) return;
    const float t=static_cast<float>(now);
    const bool neon=style==IslandStyle::neon;
    const auto base=Vector3Add(center,nest);
    const auto p=Vector3Add(center,pose.position);
    // The first seed arrives with a real reply. Once the garden is planted,
    // the regular trip home at second 13 also waters or recharges it.
    float age=-1;
    if (!pose.preview) {
        if (const auto* reporter=visitor(motion,now))
            age=static_cast<float>(now-reporter->visit_at);
        else if (level>=40 && (level>=100 || !motion.cast().empty()))
            age=patrol_time(level,now)-13+visit;
    }
    tend(base,p,level,neon,age);
    if (level>=45) build_home(base,center,pose.preview ? 45 : level,neon,t);
    if (level<9000 || level==Companion::max_level) return;
    const unsigned count=level>=9900 ? 7 : level>=9500 ? 3 : 1;
    for (unsigned i=0;i<count;++i) {
        const float a=(static_cast<float>(i)-.5f*(count-1))*.47f;
        // Rehearse the seven-point arch at the original nest while the pet
        // explores its new routes. Leave the face clear in close-up portraits.
        const auto origin=count==7 && !pose.preview ? base : p;
        const auto tip=at(origin,1.61f*std::sin(a),.5f+1.65f*std::cos(a),-.19f);
        star(pet_star_position(i,tip,motion,center,now,pose),.25f+.044f*std::cos(t*3+i),
             i%2 ? (neon ? ice : cream) : gold);
    }
    if (level>=9995)
        for (int side : {-1,1}) star(at(base,.49f*side,.31f,.68f),.27f,neon ? aqua : cream);
}

} // namespace agent_world
