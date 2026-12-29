#include "island_style.hpp"
#include "raymath.h"

#include <algorithm>
#include <cmath>

namespace agent_world {
namespace {
constexpr Color hull{32,30,67,255}, steel{75,80,139,255}, deck{99,104,163,255};
constexpr Color glass{24,36,72,255}, aqua{59,251,246,255}, rose{255,75,174,255};
constexpr Color ice{205,254,255,255}, violet{154,112,255,255}, yellow{255,208,88,255};
constexpr float tau=6.2831853f, front=.714f;
float fract(float t) { return t-std::floor(t); }

void sky(int width,int height,double time,Vector3 camera) {
    const float unit=std::max(2.f,std::round(height/206.f));
    const float w=width/unit, h=height/unit, t=static_cast<float>(time);
    auto pixel=[&](float x,float y,float dx,float dy,Color color) {
        DrawRectangleRec({std::round(x)*unit,std::round(y)*unit,std::round(dx)*unit,std::round(dy)*unit},color);
    };
    const int a=height*.34f, b=height*.57f;
    constexpr Color dusk{120,61,175,255}, haze{255,117,159,255};
    DrawRectangleGradientV(0,0,width,a,{18,19,63,255},dusk);
    DrawRectangleGradientV(0,a,width,b-a,dusk,haze);
    DrawRectangleGradientV(0,b,width,height-b,haze,hull);
    const float pan=std::clamp(camera.z-camera.x,-120.f,120.f);
    for (int i=0;i<95;++i) {
        const float x=fract(.618034f*i+pan*.00016f)*w;
        const float y=fract(i*.431f+.17f*std::sin(i*53.f))*h*.38f;
        pixel(x,y,1,1,ColorAlpha(ice,.54f+.34f*std::sin(t*1.7f+i)));
    }
    // A slatted sunset above the far skyline. Pixel units stay stable on Retina.
    const float x=w*.80f+pan*.04f, y=h*.28f;
    for (int r=30;r<=51;r+=7) DrawCircleV({x*unit,y*unit},r*unit,{255,125,169,16});
    for (int j=-26;j<=26;++j) {
        if (j>=-2 && (j+2)%5 <= j/10) continue;
        const int half=std::sqrt(702-j*j);
        const Color c{255,static_cast<unsigned char>(155-j*3),static_cast<unsigned char>(123+j),255};
        pixel(x-half,y+j,2*half+1,1,c);
    }
    constexpr Color layers[]={{132,68,151,255},{76,49,126,255},{39,35,85,255}};
    for (int l=0;l<3;++l) {
        const int step=10+l*5;
        const float shift=std::fmod(pan*(.15f+.1f*l),float(step));
        for (int i=-2;i*step<w+step;++i) {
            const unsigned seed=(i*97u+37u*l+44u)*2654435761u;
            const float left=step*i+shift, top=h*(.55f+l*.16f)-(seed>>20)%39;
            const int size=step-1-(seed%3);
            const auto c=layers[l];
            pixel(left,top,size,h,c);
            pixel(left+2,top-3,size-5,4,c);
            if (seed%4==0) {
                pixel(left+3,top-12,1,10,c);
                pixel(left+3,top-13,1,1,rose);
            }
            const Color light=ColorAlpha(seed%2?rose:aqua,l==0?.18f:.34f);
            if (seed%5==0) pixel(left+size-2,top+2,1,22,light);
            for (int j=0;j<9;++j)
                if ((seed>>j)&1) pixel(left+2,top+3+j*4,size/3,1,light);
        }
    }
    for (int i=0;i<13;++i) {
        const int d=i%2?1:-1;
        const float px=fract(.4831f*i+d*t*(.032f+.006f*(i%4)))*(w+28)-14;
        const float py=h*(.39f+.59f*fract(.381f*i));
        const auto c=i%2?aqua:rose;
        pixel(px-(d>0?10:0),py,10,1,ColorAlpha(c,.38f));
        pixel(px-1,py,3,1,c);
    }
}

Vector3 at(Vector3 p,float x,float y,float z,float yaw=0) {
    const float c=std::cos(yaw),s=std::sin(yaw);
    return {p.x+x*c+z*s,p.y+y,p.z+z*c-x*s};
}
void box(Vector3 p,float w,float h,float d,Color c,float yaw=0,float pitch=0) {
    draw_block(p,{w,h,d},c,yaw,pitch);
}

void tower(Vector3 p,float w,float h,Color trim,bool active) {
    box(at(p,0,h*.5f,0),w,h,w,hull);
    box(at(p,0,h*.5f,0),w+.04f,h-.18f,w-.17f,steel);
    for (int i=0;i<6;++i) {
        const auto floor=at(p,0,h*(.12f+.15f*i),0);
        box(floor,w+.07f,.12f,w+.04f,glass);
        box(at(floor,-.06f,0,w*.53f),w*(i%2?.62f:.81f),.065f,.06f,i==4||active?trim:deck);
    }
    box(at(p,w*.52f,h*.53f,-w*.26f),.075f,h*.75f,.12f,trim);
    box(at(p,0,h,0),w+.13f,.08f,w+.13f,trim);
    box(at(p,0,h+.10f,0),w+.06f,.16f,w+.06f,steel);
    box(at(p,0,h+.23f,0),w*.65f,.16f,w*.65f,hull);
    box(at(p,0,h+.52f,0),.07f,.53f,.07f,deck);
    box(at(p,0,h+.8f,0),.13f,.11f,.13f,rose);
}

void cruiser(Vector3 c,float angle,float radius,float height,int dir,Color color) {
    // Traffic dips below the deck in the foreground, keeping the crew in view.
    const float near=std::max(0.f,std::cos(angle-front));
    const auto p=at(c,radius*std::sin(angle),height-2.14f*near*near,radius*std::cos(angle));
    const float yaw=angle+dir*tau*.25f;
    auto part=[&](float x,float y,float z,float w,float h,float d,Color tint) {
        box(at(p,x,y,z,yaw),w,h,d,tint,yaw);
    };
    part(0,0,0,.64f,.18f,1.36f,hull);
    part(0,.096f,.05f,.71f,.17f,1.42f,color);
    part(0,.23f,-.08f,.55f,.21f,.76f,glass);
    part(0,.37f,-.135f,.5f,.08f,.45f,color);
    part(0,.17f,-.61f,.85f,.06f,.17f,steel);
    for (int d : {-1,1}) {
        part(d*.215f,.11f,.77f,.205f,.102f,.05f,ice);
        part(d*.335f,0,-.55f,.195f,.21f,.43f,steel);
        part(d*.335f,0,-.80f,.143f,.14f,.095f,aqua);
        part(d*.335f,0,-1.f,.059f,.066f,.40f,ice);
        part(d*.335f,0,-1.4f,.037f,.036f,.37f,aqua);
    }
}

void cargo_shuttle(Vector3 pad,float time) {
    const float clock=std::fmod(time,18.f);
    const auto ramp=[clock](float start,float duration) {
        const float u=std::clamp((clock-start)/duration,0.f,1.f);
        return u*u*(3.f-2.f*u);
    };
    // The docking jaws close around the skids after touchdown.
    const float latched=ramp(4.8f,.45f)-ramp(8.2f,.45f);
    for (int side : {-1,1}) {
        const auto jaw=at(pad,0,.13f,side*(.7f-.16f*latched));
        box(jaw,.40f,.14f,.13f,steel);
        box(at(jaw,0,.082f,0),.25f,.024f,.08f,latched>.95f?aqua:yellow);
    }

    // Approach along the rear edge of the island. Turn back toward open sky
    // only after lifting clear of the pad and its clamps.
    const float scale=ramp(0,.85f)-ramp(13.5f,.85f);
    if (scale<=0) return;
    const float distance=1.f-ramp(.45f,3.1f)+ramp(10.95f,3.1f);
    const float hover=1.f-ramp(3.4f,1.4f)+ramp(8.7f,1.4f);
    const float height=1.14f*hover+1.30f*distance;
    const auto belly=at(pad,-4.80f*distance,.10f+height,0);
    const float yaw=tau*(.25f+.5f*ramp(9.65f,1.3f));
    const auto part=[&](float x,float y,float z,float w,float h,float d,Color color) {
        box(at(belly,x*scale,y*scale,z*scale,yaw),w*scale,h*scale,d*scale,color,yaw);
    };
    // A low flatbed hauler with a glazed cab and a strapped amber cargo pod.
    part(0,.25f,0,.68f,.18f,1.38f,steel);
    part(0,.43f,.42f,.60f,.26f,.46f,ice);
    part(0,.45f,.57f,.62f,.14f,.21f,glass);
    part(0,.51f,-.24f,.65f,.36f,.75f,yellow);
    for (int side : {-1,1}) {
        part(0,.51f,-.24f+side*.24f,.67f,.39f,.08f,hull);
        part(side*.39f,.055f,0,.18f,.11f,.96f,hull);
        part(side*.42f,.22f,0,.23f,.23f,.69f,deck);
        part(side*.43f,.345f,.22f,.14f,.055f,.15f,side<0?rose:aqua);
        part(side*.42f,.12f,-.31f,.20f,.14f,.24f,hull);
        if (height>.01f) {
            const float plume=std::min(height,.28f+.09f*std::sin(time*26.f+side));
            part(side*.42f,.05f-plume*.5f,-.31f,.14f,plume,.17f,aqua);
        }
    }
    if (fract(time*.92f)<.18f) part(0,.59f,.39f,.11f,.06f,.12f,rose);
}

void terrain(Vector3 c,std::size_t index,bool selected,bool active,double time) {
    const float t=static_cast<float>(time)+index*1.47f;
    box(at(c,0,-.9f,0),8.8f,.48f,8.8f,hull);
    box(at(c,0,-.72f,0),9.62f,.13f,9.62f,rose);
    box(at(c,0,-.48f,0),9.91f,.38f,9.91f,hull);
    box(at(c,0,-.23f,0),10.01f,.12f,10.01f,selected?aqua:violet);
    box(at(c,0,-.105f,0),10.f,.14f,10.f,steel);
    for (int x=-2;x<=2;++x) for (int z=-2;z<=2;++z)
        box(at(c,1.97f*x,-.035f,1.97f*z),1.91f,.085f,1.91f,
            (x+z)%2?Color{77,83,142,255}:Color{87,93,153,255});
    for (int j=0;j<4;++j) {
        const float yaw=tau*j/4;
        auto part=[&](float x,float y,float z,float w,float h,float d,Color color) {
            box(at(c,x,y,z,yaw),w,h,d,color,yaw);
        };
        part(0,.015f,4.8f,8.6f,.018f,.065f,aqua);
        part(0,-.5f,4.94f,3.46f,.39f,.36f,steel);
        for (int i=-3;i<=3;++i) part(.4f*i,-.49f,5.13f,.23f,.18f,.055f,i%3?hull:ice);
        part(-4.03f,-.75f,4.03f,1.68f,1.08f,1.68f,steel);
        part(-4.03f,-1.35f,4.03f,1.58f,.25f,1.58f,hull);
        part(-4.03f,-1.54f,4.03f,1.42f,.16f,1.42f,aqua);
        part(-4.03f,-1.65f,4.03f,1.08f,.15f,1.08f,ice);
        const float jet=.17f+.13f*std::sin(t*5+j);
        part(-4.03f,-1.7f-jet*.5f,4.03f,.76f,jet,.76f,aqua);
        part(-4.56f,.017f,2.59f,.06f,.015f,3.7f,violet);
        part(-4.56f,.017f,.72f,.18f,.015f,.18f,ice);
        for (int k=0;k<4;++k) part(3.3f+.28f*k,.014f,4.53f,.13f,.018f,.27f,k==3?rose:ice);
    }
    tower(at(c,-3.51f,0,-3.44f),1.49f,2.23f,rose,active);
    tower(at(c,-1.80f,0,-3.78f),1.39f,3.33f,aqua,active);
    tower(at(c,-.47f,0,-2.77f),1.11f,1.74f,violet,active);
    tower(at(c,3.49f,0,-3.68f),1.31f,2.08f,rose,active);
    const auto pad=at(c,-2.31f,.03f,-1.94f);
    box(pad,2.08f,.12f,1.58f,glass);
    for (int s : {-1,1}) box(at(pad,s*.45f,.078f,0),.17f,.04f,1.09f,ice);
    box(at(pad,0,.078f,0),1,.04f,.17f,ice);
    cargo_shuttle(pad,t);
    cruiser(c,t*.47f,7.32f,1.11f+.32f*std::sin(t*.94f),1,ice);
    cruiser(c,3-t*.35f,7.94f,2.22f+.27f*std::sin(t*.84f),-1,rose);
}

void gesture(Performer& actor,float t) {
    auto& p=actor.pose;
    switch (actor.routine) {
        case Routine::walk:
            p.stride=p.lift=0;
            p.position.y+=.23f+.044f*std::sin(t*7);
            p.left_arm=p.right_arm=-.37f;
            break;
        case Routine::build:
            p.lift=.045f+.044f*std::sin(4*t);
            p.nod=.14f+.19f*std::sin(4*t);
            p.glance=.26f*std::cos(4*t);
            p.left_arm=1.2f+.49f*std::sin(4*t);
            p.right_arm=1.16f+.61f*std::cos(4*t);
            break;
        case Routine::plan:
        case Routine::study:
            p.right_arm=1.41f+.56f*std::sin(t*4);
            p.left_arm=.9f+.2f*std::cos(t*4);
            p.glance=.38f*std::sin(t*2);
            break;
        case Routine::offer:
        case Routine::receive:
            p.right_arm*=1.22f;
            p.left_arm*=.58f;
            break;
        case Routine::companion:
            p.glance*=std::sin(actor.phase*tau*2);
            p.right_arm*=.68f;
            break;
        default: break;
    }
}

// Render a directed stream of packets for both a worker's report and a
// disappearing provider child. Coordinates come from the live animated rig.
void transfer(Vector3 a,Vector3 b,float u,Color color,float t,float lift=.23f) {
    auto arc=[&](float f) {
        auto p=Vector3Lerp(a,b,f);
        p.y+=lift+4.4f*f*(1-f);
        return p;
    };
    for (int k=0;k<=14;++k) {
        const float f=(k+fract(t*3))/15;
        const float s=.067f+.05f*std::max(0.f,1-std::abs(u-f)*4);
        box(arc(f),s,s,s,k%3?color:ice,front);
    }
    const auto p=arc(u);
    box(p,.244f,.244f,.244f,ice,t*4,.76f);
    for (int k=0;k<4;++k) {
        const float angle=t*6+tau*k/4;
        box(at(p,.266f*std::cos(angle),.266f*std::sin(angle),0,front),.122f,.122f,.122f,color,t,.75f);
    }
}

void console(Vector3 p,const AvatarPose& pose,float phase) {
    const float s=pose.scale,yaw=pose.yaw;
    const auto part=[&](float x,float y,float z,float w,float h,float d,Color color) {
        box(at(p,x*s,y*s,z*s,yaw),w*s,h*s,d*s,color,yaw);
    };
    part(0,.52f,.42f,.92f,.095f,.43f,glass);
    part(0,.47f,.42f,.79f,.04f,.34f,violet);
    for (int side : {-1,1}) {
        const float arm=side<0?pose.left_arm:pose.right_arm;
        part(.31f*side,.585f,.36f,.195f,.047f,.16f,arm<.94f?ice:aqua);
        part(.31f*side,.522f,.644f,.20f,.062f,.03f,arm<.94f?rose:violet);
    }
    const float u=phase*tau;
    const float lift=std::max(0.f,-std::sin(u));
    const auto core=at(p,0,(.78f+.30f*lift)*s,.53f*s,yaw);
    box(core,.214f*s,.214f*s,.214f*s,phase>.65f?ice:aqua,u*2,.72f);
    for (int i=0;i<3;++i) {
        const float angle=2*u+tau*i/3;
        const auto dot=at(core,.245f*s*std::cos(angle),.092f*s*std::sin(angle),.16f*s*std::sin(angle),yaw);
        box(dot,.078f*s,.078f*s,.078f*s,rose,yaw);
    }
}

void props(const PlotMotion& motion,Vector3 c,const std::vector<const Agent*>& agents,double time) {
    const auto& cast=motion.cast();
    const float t=static_cast<float>(time);
    bool building=false,planning=false,tuning=false;
    std::size_t finished=0;
    for (std::size_t i=0;i<cast.size();++i) {
        const auto& a=cast[i];
        const auto& pose=a.pose;
        const auto p=Vector3Add(c,pose.position);
        const float yaw=pose.yaw;
        finished+=agents[i]->completed_replies;
        switch (a.routine) {
            case Routine::walk:
                for (int s : {-1,1}) {
                    box(at(p,s*.17f,-.09f,0,yaw),.085f,.16f,.15f,aqua,yaw);
                    box(at(p,s*.17f,-.145f,-.17f,yaw),.046f,.05f,.32f,ice,yaw);
                }
                break;
            case Routine::build: building=true; break;
            case Routine::plan: planning=true; break;
            case Routine::study: tuning=true; break;
            case Routine::operate: console(p,pose,a.phase); break;
            case Routine::smoke: draw_smoke_break(c,pose,a.phase,rose,ice); break;
            case Routine::read: {
                const auto screen=at(p,0,.79f*pose.scale,.55f*pose.scale,yaw);
                box(screen,.67f,.42f,.062f,glass,yaw);
                for (int row=0;row<3;++row)
                    box(at(screen,0,.115f-row*.115f,.041f,yaw),.38f+.16f*std::sin(t*5+row),.047f,.025f,
                        row==1?rose:aqua,yaw);
                break;
            }
            case Routine::companion: {
                const float u=a.phase*tau;
                const auto drone=at(p,.74f*std::sin(2*u),1.44f+.14f*std::cos(3*u),.9f+.33f*std::cos(u),yaw);
                const float scale=std::min(1.f,4*std::sin(u*.5f));
                box(drone,.44f*scale,.28f*scale,.38f*scale,ice,front);
                box(at(drone,0,0,.19f*scale,front),.34f*scale,.13f*scale,.08f*scale,glass,front);
                box(at(drone,0,0,.24f*scale,front),.13f*scale,.09f*scale,.04f*scale,rose,front);
                for (int d : {-1,1})
                    box(at(drone,d*.29f*scale,.12f*scale,0,front),.29f*scale,.04f*scale,.08f*scale,aqua,t*19);
                break;
            }
            case Routine::celebrate:
            case Routine::attention:
            case Routine::wave: {
                const bool alert=a.routine==Routine::attention;
                auto mark=at(p,0,2.f+.11f*std::sin(t*6),0);
                box(mark,.45f,.45f,.09f,alert?yellow:aqua,front);
                box(at(mark,0,0,.05f,front),.35f,.35f,.04f,glass,front);
                if (alert) {
                    box(at(mark,0,.06f,.09f,front),.069f,.16f,.04f,yellow,front);
                    box(at(mark,0,-.1f,.09f,front),.069f,.065f,.04f,yellow,front);
                } else {
                    for (int s : {-1,1}) box(at(mark,.078f*s,.06f,.09f,front),.057f,.083f,.04f,ice,front);
                    box(at(mark,0,-.078f,.09f,front),.16f,.04f,.04f,rose,front);
                }
                break;
            }
            default: break;
        }
    }
    const auto printer=at(c,-2.76f,.62f,.87f);
    const auto table=at(c,.02f,.62f,.16f);
    const auto core=at(c,2.52f,.62f,.19f);
    for (auto p : {printer,table,core}) {
        box(at(p,0,-.32f,0),.74f,.61f,.68f,hull);
        box(at(p,0,-.12f,0),.83f,.079f,.78f,aqua);
        box(p,.98f,.17f,.83f,steel);
        box(at(p,0,.09f,0),.81f,.04f,.73f,glass);
    }
    for (int s : {-1,1}) box(at(printer,.425f*s,.39f,0),.08f,.69f,.14f,steel);
    const float scan=building?.21f+.43f*(1+std::sin(t*4))*.5f:.15f;
    box(at(printer,0,scan,0),.85f,.05f,.47f,building?rose:violet);
    if (building) box(at(printer,0,.12f+(scan-.12f)*.5f,0),.41f,scan-.12f,.41f,ice);
    for (int j=0;j<4;++j) {
        const float h=planning?.31f+.24f*std::sin(3*t+j*1.2f):.074f;
        box(at(table,.177f*(j-1.5f),.12f+h*.5f,0,front),.124f,h,.135f,j%2?aqua:violet,front);
    }
    const float rate=tuning?4.f:1.f;
    box(at(core,0,.44f,0),.31f,.31f,.31f,tuning?yellow:violet,t*rate,.79f);
    for (int i=0;i<7;++i) {
        float u=t*rate+i*tau/7;
        box(at(core,.398f*std::cos(u),.44f+.16f*std::sin(u),.38f*std::sin(u)),.07f,.07f,.07f,aqua);
    }
    for (int i=0;i<8;++i)
        box(at(c,-3.64f+.38f*i,.076f,4.42f),.26f,.104f,.38f,i<static_cast<int>(finished)?aqua:hull);
    for (const auto& note : motion.notes()) {
        const auto actor=std::find_if(cast.begin(),cast.end(),[&](const auto& a){return a.key==note.receiver;});
        if (actor==cast.end()) continue;
        const float age=static_cast<float>(time-note.started);
        if (age<0) continue;
        const auto hand=Vector3Add(c,hand_position(actor->pose,false));
        constexpr float flight=.95f, flash=.30f;
        if (age<flight) {
            transfer(at(c,note.origin.x,1,note.origin.y),hand,age/flight,aqua,t,0);
        } else if (age<flight+flash) {
            const float phase=(age-flight)/flash;
            const float radius=(.18f+.33f*phase)*actor->pose.scale;
            const float pixel=(.13f-.09f*phase)*actor->pose.scale;
            for (int k=0;k<8;++k) {
                const float angle=tau*k/8;
                const auto point=at(hand,radius*std::cos(angle),radius*std::sin(angle),0,front);
                box(point,pixel,pixel,pixel,aqua,front);
            }
        }
    }
    const auto parcel=motion.parcel();
    if (parcel.source>=0) {
        auto palm=[&](int slot){return Vector3Add(c,hand_position(cast[slot].pose,true));};
        transfer(palm(parcel.source),palm(parcel.target),parcel.flight,parcel.report?aqua:rose,t);
    }
}
} // namespace

const SceneStyle& neon_style() {
    static const SceneStyle style{"Neon 2099",sky,terrain,props,{3.4f,gesture}};
    return style;
}
} // namespace agent_world
