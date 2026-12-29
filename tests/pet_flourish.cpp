#include "pets/pet_flourish.hpp"

#include <limits>
#include <set>
#include <stdexcept>
#include <vector>

namespace {
void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

// Capture the actual voxel positions, dimensions and colors on a coarse
// grid. Distinct names alone should not count as distinct Play effects.
std::vector<int> frame(unsigned level, float phase) {
    constexpr Vector3 center{7,2,-4};
    std::vector<int> result;
    agent_world::flourish::render(level,center,phase,[&](Vector3 p,Vector3 size,Color ink,float yaw) {
        const auto x=p.x-center.x, y=p.y-center.y, z=p.z-center.z;
        const float lateral=std::abs(x*std::cos(yaw)-z*std::sin(yaw));
        check(lateral>.58f && lateral<2.5f && y>-.95f && y<2.1f &&
              x*std::sin(yaw)+z*std::cos(yaw)<0,"Flourish crossed the face or left its bounds");
        check(size.x>0 && size.y>0 && size.z>0,"Empty flourish particle");
        for (float v : {x,y,z,size.x,size.y,size.z}) result.push_back(static_cast<int>(std::round(v*40)));
        result.push_back(ink.r*65536+ink.g*256+ink.b);
    });
    check(result.size()<=40*7,"Flourish exceeded its voxel budget");
    return result;
}
}

void check_pet_flourish() {
    using namespace agent_world;
    std::set<std::string> names;
    std::set<std::vector<int>> frames;
    for (unsigned level=0; level<=10000; ++level) {
        const auto name=pet_flourish_name(level);
        if (level<30 || level%5 || level>9995) {
            check(name=="None" && frame(level,.5f).empty(),"Flourish available outside a milestone");
            continue;
        }
        check(name.size()<=17 && names.insert(name).second,"Long or repeated flourish name");
        if (level>30) {
            const auto last=flourish::design(level-5), current=flourish::design(level);
            check(last.path!=current.path && last.palette!=current.palette && last.glyph!=current.glyph,
                  "A consecutive unlock repeated a trait");
        }
        const auto peak=frame(level,.5f);
        check(!peak.empty() && frames.insert(peak).second,"Missing or repeated Play effect");
        const auto tint=pet_flourish_color(level);
        check(peak[6]==tint.r*65536+tint.g*256+tint.b,"Swatch does not match the first particle");
        check(frame(level,.25f)!=frame(level,.75f),"Flourish stayed still during Play");
    }
    check(frames.size()==1994,"Incomplete flourish collection");
    check(frame(std::numeric_limits<unsigned>::max(),.5f).empty(),"Invalid level wrapped");
    for (float phase : {-1.f,0.f,1.f,2.f,std::numeric_limits<float>::quiet_NaN()})
        check(frame(30,phase).empty(),"Particles visible outside Play");
}
