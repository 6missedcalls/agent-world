#include "plot_props.hpp"
#include "raymath.h"

#include <algorithm>
#include <cmath>

namespace agent_world {
namespace {
constexpr Color oak{166,91,63,255}, bark{98,55,64,255}, honey{244,166,85,255};
constexpr Color steel{78,83,121,255}, dark{42,39,72,255}, silver{164,194,213,255};
constexpr Color paper{255,246,197,255}, sun{255,201,62,255}, ember{255,103,61,255};
constexpr Color gem{80,246,227,255}, ocean{55,141,176,255}, plum{158,115,236,255};
constexpr float toward_camera=.714f, tau=6.2831853f;

Vector3 offset(Vector3 center,float x,float y,float z,float yaw=0) {
    const float s=std::sin(yaw), c=std::cos(yaw);
    return {center.x+x*c+z*s,center.y+y,center.z+z*c-x*s};
}

void box(Vector3 at, float w, float h, float d, Color color, float yaw=0, float pitch=0) {
    draw_block(at,{w,h,d},color,yaw,pitch);
}

void sparkle(Vector3 point, float size, Color color) {
    box(point,size*.35f,size*1.8f,size*.35f,color,toward_camera);
    box(point,size*1.52f,size*.38f,size*.35f,color,toward_camera);
}

void bench(Vector3 c, const Performer* smith) {
    auto base=offset(c,-2.76f,0,.87f);
    for (int side : {-1,1}) {
        box(offset(base,.54f*side,.22f,0),.20f,.40f,.51f,bark);
        box(offset(base,.54f*side,.1f,0),.25f,.12f,.58f,steel);
        box(offset(base,.54f*side,.36f,.32f),.10f,.09f,.07f,honey);
    }
    box(offset(base,0,.32f,0),1.48f,.17f,.65f,oak);
    box(offset(base,0,.43f,0),1.54f,.09f,.68f,honey);
    box(offset(base,.28f,.49f,0),.75f,.09f,.61f,steel);
    box(offset(base,.28f,.55f,0),.55f,.06f,.44f,smith?ember:silver);
    box(offset(base,-.45f,.57f,.04f),.34f,.19f,.37f,bark);
    box(offset(base,-.45f,.68f,.04f),.41f,.06f,.42f,oak);
    for (int i=0;i<3;++i) {
        box(offset(base,-.56f+.11f*i,.73f+.04f*i,.04f),.066f,.3f,.09f,i==1?sun:steel);
    }
    if (!smith) return;
    // The strike is at phase .84. Fire the sparks from the workpiece only
    // while the mallet is down, and follow the same hand through its recovery.
    const auto& pose=smith->pose;
    auto hand=Vector3Add(c,hand_position(pose,true));
    const float tilt=pose.right_arm-.24f;
    const auto point=[&](float length) {
        return offset(hand,0,std::sin(tilt)*length,std::cos(tilt)*length,pose.yaw);
    };
    box(point(.18f),.078f,.082f,.65f,oak,pose.yaw,-tilt);
    box(point(.48f),.23f,.32f,.21f,dark,pose.yaw,-tilt);
    box(point(.48f),.25f,.13f,.22f,sun,pose.yaw,-tilt);
    const float age=std::fmod(smith->phase+.16f,1.f)*2.65f;
    if (age<1) for (int j=0;j<7;++j) {
        const float phi=j*tau/7;
        const auto p=offset(base,.30f+age*.6f*std::cos(phi),.58f+age*(1.85f-1.5f*age+.2f*(j%3)),
                            age*.46f*std::sin(phi));
        sparkle(p,.106f*(1-age),j%2?sun:paper);
    }
}

void map_table(Vector3 c, const Performer* planner) {
    const auto at=offset(c,.02f,0,.16f);
    const auto part=[&](float x,float y,float z,float w,float h,float d,Color color) {
        box(offset(at,x,y,z,.64f),w,h,d,color,.64f);
    };
    part(0,.10f,0,.88f,.12f,.57f,bark);
    part(0,.29f,0,.46f,.32f,.34f,oak);
    part(0,.48f,0,1.40f,.14f,.80f,bark);
    part(0,.57f,0,1.42f,.075f,.82f,honey);
    part(0,.62f,0,1.12f,.038f,.68f,paper);
    for (int side : {-1,1}) {
        part(.51f*side,.67f,0,.115f,.12f,.73f,paper);
        part(.51f*side,.67f,.38f,.082f,.079f,.056f,oak);
    }
    part(-.18f,.65f,.05f,.30f,.025f,.26f,ocean);
    part(.18f,.65f,-.08f,.28f,.025f,.18f,plum);
    for (int j=0;j<4;++j) part(-.25f+j*.15f,.68f,.16f-j*.065f,.07f,.058f,.06f,bark);
    if (planner) {
        const float u=planner->phase;
        const float x=-.25f+.25f*(1-std::cos(tau*u));
        part(x,.78f,-x*.6f,.075f,.21f,.075f,ember);
        part(x,.90f,-x*.6f,.145f,.11f,.12f,sun);
        sparkle(offset(at,x,1.06f+.12f*std::sin(u*tau*2),-x*.6f,.64f),.09f,paper);
    }
}

void crystal(Vector3 c, bool active, float t) {
    const auto at=offset(c,2.52f,0,.19f);
    box(offset(at,0,.1f,0),.96f,.14f,.96f,steel);
    box(offset(at,0,.24f,0),.77f,.16f,.77f,dark);
    box(offset(at,0,.36f,0),.70f,.08f,.70f,active?gem:ocean);
    box(offset(at,0,.46f,0),.80f,.12f,.80f,steel);
    for (int side : {-1,1})
        box(offset(at,0,.59f,.34f*side),.22f,.18f,.18f,honey);
    const float h=active?1.13f+.18f*std::sin(t*3):.74f;
    const float yaw=active?t*2:.55f;
    box(offset(at,0,h,0),.37f,.37f,.37f,active?gem:plum,yaw,.78f);
    box(offset(at,0,h,0),.24f,.56f,.24f,active?paper:ocean,yaw);
    if (active) for (int i=0;i<5;++i) {
        const float phase=t*3+i*tau/5;
        sparkle(offset(at,.51f*std::sin(phase),h+.2f*std::sin(phase*2),.51f*std::cos(phase)),
                .07f+.035f*(i%2),i%2?gem:paper);
    }
}

void book(Vector3 c, const AvatarPose& pose, Color cover, float phase) {
    const auto at=offset(Vector3Add(c,pose.position),0,(.61f+pose.lift)*pose.scale,.425f*pose.scale,pose.yaw);
    const float s=pose.scale;
    for (int side : {-1,1}) {
        const float yaw=pose.yaw+side*.27f;
        auto page=offset(at,.162f*s*side,0,-.03f*s,pose.yaw);
        box(page,.354f*s,.35f*s,.065f*s,cover,yaw,-.42f);
        box(offset(page,0,.048f*s,-.036f*s,yaw),.294f*s,.316f*s,.048f*s,paper,yaw,-.42f);
        box(offset(page,0,.04f*s,.041f*s,yaw),.124f*s,.088f*s,.028f*s,sun,yaw,-.42f);
    }
    box(offset(at,0,0,.048f,pose.yaw),.065f*s,.34f*s,.061f*s,dark,pose.yaw,-.42f);
    if (phase<.36f) {
        const float yaw=pose.yaw+phase*8.72f;
        box(offset(at,.13f*s,.10f*s,0,yaw),.26f*s,.26f*s,.022f*s,paper,yaw,-.35f);
    }
}

void drafting_board(Vector3 p,const AvatarPose& pose,float phase) {
    const float s=pose.scale,yaw=pose.yaw;
    auto part=[&](float x,float y,float z,float w,float h,float d,Color color) {
        box(offset(p,x*s,y*s,z*s,yaw),w*s,h*s,d*s,color,yaw);
    };
    part(0,.466f,.44f,.91f,.115f,.54f,oak);
    part(0,.543f,.44f,.82f,.044f,.48f,ocean);
    for (int side : {-1,1}) {
        part(.405f*side,.568f,.44f,.095f,.10f,.545f,paper);
        part(.305f*side,.23f,.48f,.095f,.46f,.12f,bark);
    }
    for (int i=0;i<4;++i)
        part(-.21f+.135f*i,.574f,.39f+.044f*(i%2),.095f,.03f,.104f,phase*4>i?paper:steel);
    const auto grip=hand_position(pose,true);
    const auto nib=offset(grip,0,-.071f*s,.037f*s,yaw);
    // The pose is local to the island. Attach the feather to the moving wrist.
    auto feather=Vector3Add(Vector3Subtract(p,pose.position),nib);
    for (int j=0;j<4;++j)
        box(offset(feather,.049f*s*j,.115f*s*j,0,yaw),.089f*s,.131f*s,.08f*s,j==0?bark:j==3?paper:sun,yaw);
}

void envelope(Vector3 at, bool report, float scale) {
    const auto part=[&](float x,float y,float z,float w,float h,float d,Color color){
        box(offset(at,x*scale,y*scale,z*scale,toward_camera),w*scale,h*scale,d*scale,
            color,toward_camera,-.24f);
    };
    part(0,0,0,.63f,.43f,.10f,dark);
    part(0,0,.04f,.555f,.35f,.08f,paper);
    for (int side : {-1,1}) for (int i=0;i<3;++i)
        part(side*(.22f-.076f*i),.125f-.05f*i,.074f,.09f,.05f,.063f,oak);
    part(0,-.027f,.11f,.15f,.136f,.058f,report?gem:ember);
}

void butterfly(Vector3 center, const AvatarPose& pose, float u) {
    // Lift off from a blossom, settle on a raised hand, then flutter away.
    const auto flower=offset(center,2.71f,.42f,4.06f);
    const auto hand=offset(Vector3Add(center,hand_position(pose,true)),0,.16f,.055f);
    const float f=std::clamp(std::min(u,1-u)*3.1f,0.f,1.f);
    const float land=f*f*(3-2*f);
    auto p=Vector3Lerp(flower,hand,land);
    p.y+=land*(1-land)*5.4f+.07f*(1-land)*std::sin(u*68);
    p.x+=std::sin(u*22)*(1-land)*.34f;
    const float flap=.59f+.50f*std::sin(u*(tau*17));
    box(p,.21f,.072f,.068f,bark,.14f);
    for (int side : {-1,1}) {
        auto wing=offset(p,0,.117f*std::sin(flap),side*.117f*std::cos(flap),.14f);
        box(wing,.19f,.056f,.228f,sun,.14f,-side*flap);
        box(offset(wing,.045f,.102f*std::sin(flap),side*.102f*std::cos(flap),.14f),
            .135f,.07f,.074f,ember,.14f,-side*flap);
    }
}

void signal(Vector3 at, Routine routine, float phase) {
    // Small pixel emotes face the player. Idle greetings never display mail.
    const bool happy=routine==Routine::wave;
    const bool done=routine==Routine::celebrate;
    at.y+=1.98f+.055f*std::sin(phase*7);
    const float yaw=toward_camera;
    box(at,.63f,.44f,.105f,dark,yaw);
    box(at,.50f,.56f,.105f,dark,yaw);
    box(offset(at,0,-.30f,0,yaw),.14f,.13f,.12f,dark,yaw);
    if (happy) {
        for (int d : {-1,1}) box(offset(at,.10f*d,.099f,.066f,yaw),.142f,.135f,.07f,ember,yaw);
        for(int i=0;i<3;++i) box(offset(at,0,.026f-i*.074f,.067f,yaw),.385f-i*.129f,.084f,.07f,ember,yaw);
    } else if (done) {
        for (int i=-2;i<=3;++i) box(offset(at,(i-.5f)*.074f,(std::abs(i)-1.5f)*.073f,.07f,yaw),.094f,.094f,.08f,gem,yaw);
    } else {
        box(offset(at,0,.076f,.08f,yaw),.09f,.196f,.06f,sun,yaw);
        box(offset(at,0,-.112f,.08f,yaw),.09f,.09f,.06f,sun,yaw);
    }
}
} // namespace

void draw_plot_props(const PlotMotion& motion, Vector3 center, const std::vector<const Agent*>& agents, double time) {
    const auto& cast=motion.cast();
    if (cast.empty()) return;
    const float t=static_cast<float>(time);
    const Performer* smith=nullptr;
    const Performer* planner=nullptr;
    bool tuning=false;
    std::size_t finished=0;
    for (std::size_t i=0; i<cast.size(); ++i) {
        const auto& actor=cast[i];
        const auto& pose=actor.pose;
        const auto at=Vector3Add(center,pose.position);
        finished+=agents[i]->completed_replies;
        switch (actor.routine) {
            case Routine::companion: butterfly(center,pose,actor.phase); break;
            case Routine::smoke: draw_smoke_break(center,pose,actor.phase,ember,silver); break;
            case Routine::build: smith=&actor; break;
            case Routine::plan: planner=&actor; break;
            case Routine::study: tuning=true; break;
            case Routine::operate: drafting_board(at,pose,actor.phase); break;
            case Routine::read: book(center,pose,avatar_accent(agents[i]->appearance),actor.phase); break;
            case Routine::wave:
                if (actor.phase>.75f && actor.phase<2.16f) signal(at,actor.routine,actor.phase);
                break;
            case Routine::attention:
            case Routine::celebrate: signal(at,actor.routine,actor.phase); break;
            default: break;
        }
    }
    bench(center,smith);
    map_table(center,planner);
    crystal(center,tuning,t);
    // Each saved reply lights one blossom along the garden edge.
    for (std::size_t i=0; i<std::min<std::size_t>(finished,8); ++i) {
        const auto p=offset(center,-3.19f+i*.35f,.25f,4.63f-(i%2)*.19f);
        box(p,.05f,.45f,.05f,ocean);
        box(offset(p,0,.29f,0),.18f,.22f,.18f,i%2?sun:gem,.5f,.75f);
        sparkle(offset(p,0,.53f+.1f*std::sin(t*2+i),0),.076f,paper);
    }
    for (const auto& note : motion.notes()) {
        const auto actor=std::find_if(cast.begin(),cast.end(),[&](const auto& a){return a.key==note.receiver;});
        if (actor==cast.end()) continue;
        const float u=std::clamp(static_cast<float>(time-note.started)/1.25f,0.f,1.f);
        auto p=Vector3Lerp({note.origin.x,1.f,note.origin.y},hand_position(actor->pose,false),u);
        p.y+=4.4f*u*(1-u);
        envelope(Vector3Add(center,p),true,.94f);
    }
    const auto parcel=motion.parcel();
    if (parcel.source>=0) {
        const auto hands=[&](int slot) {
            const auto& pose=cast[slot].pose;
            return Vector3Scale(Vector3Add(hand_position(pose,true),hand_position(pose,false)),.5f);
        };
        const float u=parcel.flight;
        auto p=Vector3Add(center,Vector3Lerp(hands(parcel.source),hands(parcel.target),u));
        p.y+=.21f+3.6f*u*(1-u);
        envelope(p,parcel.report,1.f+.18f*std::sin(u*3.141593f));
        for(int i : {-1,1}) sparkle(offset(p,.447f*i,.14f*i,0,toward_camera),.105f,parcel.report?gem:sun);
    }
}

} // namespace agent_world
