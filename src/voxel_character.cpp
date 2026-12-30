#include "voxel_character.hpp"

#include "raymath.h"
#include "rlgl.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace agent_world {
namespace {

constexpr int portrait_size = 72;
constexpr float unit = 1.f / 16.f;
constexpr Color porcelain{231, 235, 222, 255};
constexpr Color graphite{58, 72, 88, 255};
constexpr Color visor{26, 35, 49, 255};
constexpr Color brass{255, 211, 113, 255};
constexpr Color colors[] = {
    {98, 231, 192, 255}, {255, 188, 70, 255}, {239, 115, 139, 255}, {165, 136, 255, 255},
    {107, 197, 255, 255}, {255, 244, 210, 255}, {96, 103, 158, 255}
};
static_assert(sizeof(colors)/sizeof(colors[0]) == Appearance::colors);

enum class Limb { body, left_arm, right_arm, left_foot, right_foot, head, count };
struct Part {
    Vector3 corner;
    Vector3 size;
    Color color;
    Limb limb;
    unsigned faces = 0x3f;
};

void subtract(std::vector<Part>& result, const Part& coat) {
    const auto end = Vector3Add(coat.corner, coat.size);
    // Only the pieces already present can conflict with this new brick.
    for (std::size_t i = result.size(); i-- > 0;) {
        const auto base = result[i];
        if (base.limb != coat.limb) continue;
        auto lo = base.corner;
        auto hi = Vector3Add(lo, base.size);
        const auto a = Vector3Max(lo, coat.corner);
        const auto b = Vector3Min(hi, end);
        if (a.x >= b.x || a.y >= b.y || a.z >= b.z) continue;
        result[i] = result.back();
        result.pop_back();
        const auto keep = [&](Vector3 from, Vector3 to) {
            result.push_back({from, Vector3Subtract(to, from), base.color, base.limb, base.faces});
        };
        // Partition the old brick around the intersection into at most
        // six disjoint cuboids. All coordinates are exact voxel units.
        if (lo.y < a.y) { keep(lo, {hi.x,a.y,hi.z}); lo.y=a.y; }
        if (hi.y > b.y) { keep({lo.x,b.y,lo.z}, hi); hi.y=b.y; }
        if (lo.x < a.x) { keep(lo, {a.x,hi.y,hi.z}); lo.x=a.x; }
        if (hi.x > b.x) { keep({b.x,lo.y,lo.z}, hi); hi.x=b.x; }
        if (lo.z < a.z) keep(lo, {hi.x,hi.y,a.z});
        if (hi.z > b.z) keep({lo.x,lo.y,b.z}, hi);
    }
}

// Trim each face to its exposed area, including partial contacts such as
// buttons against a coat. Leave the solid volumes intact for ray picking.
std::vector<Part> exterior(const std::vector<Part>& solids) {
    std::vector<Part> visible, cuts;
    visible.reserve(solids.size()*2);
    for (auto part : solids) {
        const auto lo=part.corner, hi=Vector3Add(lo,part.size);
        for (unsigned mask : {1u,2u,4u,8u,16u,32u}) {
            cuts.clear();
            for (auto other : solids) {
                if (part.limb != other.limb) continue;
                const auto mn=other.corner, mx=Vector3Add(mn,other.size);
                if (mask < 4) {
                    if (mask==1 ? hi.y!=mn.y : lo.y!=mx.y) continue;
                    other.corner.y=lo.y;other.size.y=part.size.y;
                } else if (mask < 16) {
                    if (mask==4 ? hi.z!=mn.z : lo.z!=mx.z) continue;
                    other.corner.z=lo.z;other.size.z=part.size.z;
                } else {
                    if (mask==16 ? hi.x!=mn.x : lo.x!=mx.x) continue;
                    other.corner.x=lo.x;other.size.x=part.size.x;
                }
                if (part.faces & mask) {
                    cuts.push_back({lo, part.size, part.color, part.limb, mask});
                    part.faces &= ~mask;
                }
                subtract(cuts,other);
                if (cuts.empty()) break;
            }
            if (cuts.size()==1 && Vector3Equals(cuts[0].corner,lo) && Vector3Equals(cuts[0].size,part.size))
                part.faces |= mask;
            else visible.insert(visible.end(),cuts.begin(),cuts.end());
        }
        if (part.faces) visible.push_back(part);
    }
    return visible;
}

// Compose solid voxels once, on a sculpture-cache miss. Later details own the
// volume they cover. Never cut a hole for a part on a different moving joint.
std::vector<Part> dress(const std::vector<Part>& input) {
    std::vector<Part> result;
    result.reserve(input.size() * 2);
    for (const Part& coat : input) {
        subtract(result,coat);
        result.push_back(coat);
    }
    // Keep articulated pieces distinct from the chassis. Transform whole
    // assemblies about a shared pivot so the seams inside each stay closed.
    for (auto& part : result) {
        const bool arm = part.limb==Limb::left_arm || part.limb==Limb::right_arm;
        const bool leg = part.limb==Limb::left_foot || part.limb==Limb::right_foot;
        if (!arm && !leg) continue;
        const float side = part.limb==Limb::left_arm || part.limb==Limb::left_foot ? -1.f : 1.f;
        const Vector3 pivot = Vector3Scale(arm ? Vector3{3.25f*side,10.375f,.5f}
                                               : Vector3{2.5f*side,0,.5f}, unit);
        const Vector3 fit = arm ? Vector3{.9375f,.9375f,.9375f} : Vector3{.875f,1,.9375f};
        part.corner = Vector3Add(pivot, Vector3Multiply(Vector3Subtract(part.corner,pivot),fit));
        part.size = Vector3Multiply(part.size,fit);
    }
    return result;
}

std::vector<Part> sculpt(Appearance look, bool leader, bool blink = false) {
    std::vector<Part> parts;
    Limb group = Limb::body;
    const auto block = [&](int x, int y, int z, int w, int h, int d, Color color, Limb limb = Limb::body) {
        parts.push_back({{x * unit, y * unit, z * unit}, {w * unit, h * unit, d * unit}, color, limb == Limb::body ? group : limb});
    };
    const Color shell = avatar_color(look.shell);
    const Color accent = avatar_accent(look);
    const int hat = look.includes_hat() ? -1 : look.hat;
    const int half_head = hat == 4 ? 7 : hat == 6 ? 5 : 6;
    const int chin = 12;
    const int top = chin + 8;

    // A complete garment supplies its own torso and sleeves. Only the
    // exposed joints, hands and shoes are shared with the original shell.
    const bool jacket = look.outfit >= 5 && look.outfit <= 10 && look.outfit != 8;
    for (int side : {-1,1}) {
        const auto foot = side < 0 ? Limb::left_foot : Limb::right_foot;
        const auto arm = side < 0 ? Limb::left_arm : Limb::right_arm;
        const int boot_x = side < 0 ? -4 : 1;
        const int arm_x = side < 0 ? -6 : 4;
        block(boot_x, 1, -2, 3, 5, 4, graphite, foot);
        if (look.outfit != 10) block(boot_x, 0, -2, 3, 2, 6, porcelain, foot);
        if (!jacket) block(arm_x, 7, -2, 2, 4, 4, shell, arm);
        block(arm_x, 5, -1, 2, 3, 3, graphite, arm);
    }
    if (!jacket) {
        block(-4, 5, -3, 8, chin-5, 6, shell);
        block(-4, 5, 3, 8, 2, 1, graphite);
    }
    group = Limb::head;
    block(-half_head, chin, -4, 2*half_head, 8, 8, shell);
    block(1-half_head, chin+2, 4, 2*half_head-2, 4, 1, visor);
    // The eyes and visor share a transform. Bake the blink as a second
    // head shape so there is no competing visor surface behind either one.
    if (blink) {
        for (int x : {-3,1}) {
            parts.push_back({{x*unit, (chin+3.25f)*unit, 5*unit},
                             {2*unit, .5f*unit, .5f*unit}, porcelain, Limb::head});
        }
    } else if (look.face == 0) {
        block(-3, chin+3, 5, 2, 2, 1, porcelain);
        block(1, chin+3, 5, 2, 2, 1, porcelain);
    } else if (look.face == 1) {
        block(-3, chin+3, 5, 6, 1, 1, accent);
        block(-1, chin+3, 5, 2, 2, 1, porcelain);
    } else if (look.face == 2) {
        for (int x : {-3, 1}) {
            block(x, chin+4, 5, 2, 1, 1, porcelain);
            block(x-1, chin+3, 5, 1, 1, 1, porcelain);
            block(x+2, chin+3, 5, 1, 1, 1, porcelain);
        }
    } else {
        block(-3, chin+3, 5, 1, 3, 1, porcelain);
        block(2, chin+3, 5, 1, 3, 1, porcelain);
        block(-4, chin+2, 5, 2, 1, 1, accent);
        block(2, chin+2, 5, 2, 1, 1, accent);
    }

    group = Limb::head;
    switch (hat) {
        case 0:
            block(2, top, -2, 1, 3, 1, graphite);
            block(1, top+3, -3, 3, 2, 3, accent);
            break;
        case 1:
            block(-7, chin+2, -2, 1, 5, 4, accent);
            block(6, chin+2, -2, 1, 5, 4, accent);
            break;
        case 2:
            // Split helmet fins and a crystal set into the brow.
            block(-7, top-3, -3, 2, 6, 4, accent);
            block(5, top-3, -3, 2, 6, 4, accent);
            block(-8, top+2, -4, 2, 3, 3, porcelain);
            block(6, top+2, -4, 2, 3, 3, porcelain);
            block(-5, top-2, 4, 10, 2, 1, accent);
            block(-1, top-2, 5, 2, 3, 1, porcelain);
            break;
        case 3:
            // A scout's sun visor and ear receivers.
            block(-6, top-1, -3, 12, 2, 7, graphite);
            block(-7, top-1, 3, 14, 2, 4, accent);
            block(-8, chin+1, -2, 2, 5, 4, accent);
            block(6, chin+1, -2, 2, 5, 4, accent);
            block(8, chin+2, -1, 1, 3, 2, graphite);
            break;
        case 4:
            // Stepped ram horns with ivory tips.
            for (const int side : {-1, 1}) {
                block(side < 0 ? -9 : 7, top-4, -2, 2, 6, 5, accent);
                block(side < 0 ? -10 : 7, top+2, -2, 3, 3, 4, accent);
                block(side < 0 ? -8 : 5, top+4, -2, 3, 2, 3, porcelain);
            }
            break;
        case 5:
            // A hood and long, stepped writing plume tucked into the band.
            block(-6, top-1, -4, 12, 2, 8, accent);
            block(-6, chin, -4, 12, 1, 8, accent);
            block(-6, chin, -4, 2, 7, 6, accent);
            block(4, chin, -4, 2, 7, 6, accent);
            block(6, top-3, -2, 2, 5, 2, accent);
            block(7, top+1, -3, 2, 4, 2, porcelain);
            block(8, top+4, -4, 2, 3, 2, porcelain);
            break;
        case 6:
            // Two pointed fox ears.
            block(-5, top, -2, 4, 3, 4, accent);
            block(1, top, -2, 4, 3, 4, accent);
            block(-5, top+3, -2, 2, 2, 3, shell);
            block(3, top+3, -2, 2, 2, 3, shell);
            break;
    }
    group = Limb::body;
    switch (look.outfit) {
        case 5: {
            Color indigo{99,78,199,255},deep{73,60,151,255};
            block(-5,5,-4,10,7,8,indigo);
            block(-4,6,4,8,3,1,deep);
            block(-5,9,-6,10,3,3,deep);
            block(-4,10,-4,8,2,9,indigo);
            for (int s:{-1,1}) {
                block(s<0?-7:4,7,-3,3,4,6,indigo,s<0?Limb::left_arm:Limb::right_arm);
                block(s<0?-7:4,7,-2,3,1,5,deep,s<0?Limb::left_arm:Limb::right_arm);
                block(s<0?-2:1,9,5,1,3,1,porcelain);
                block(s<0?-2:1,8,5,1,1,1,brass);
            }
            group=Limb::head;
            block(-7,20,-2,14,1,4,graphite);
            block(-5,21,-2,10,1,4,brass);
            for(int s:{-1,1}){
                block(s<0?-7:6,16,-2,1,5,4,graphite);
                block(s<0?-9:6,13,-3,3,6,6,Color{247,165,50,255});
                block(s<0?-10:9,14,-2,1,4,4,brass);
                block(s<0?-10:9,15,-1,1,2,2,deep);
            }
            break;
        }
        case 6: case 7: {
            bool baker=look.outfit==7;
            Color apron=baker?Color{231,71,112,255}:Color{38,147,116,255};
            Color shirt=baker?Color{255,184,181,255}:Color{255,238,192,255};
            block(-4,5,-3,8,7,7,shirt);
            for (int s:{-1,1}) {
                block(s<0?-7:4,8,-2,3,3,5,shirt,s<0?Limb::left_arm:Limb::right_arm);
                block(s<0?-3:2,9,4,1,3,1,apron);
                block(s<0?-3:2,10,5,1,1,1,brass);
            }
            block(-4,4,4,8,6,1,apron);
            block(-5,5,-4,10,2,8,apron);
            if(baker) {
                for(int x=-4;x<4;x+=2) for(int y=4;y<10;y+=2)
                    if(((x+y)/2)%2==0) block(x,y,5,2,2,1,Color{255,176,185,255});
                group=Limb::head;
                block(-6,19,-4,12,3,8,porcelain); block(-6,20,4,12,1,1,apron);
                block(-7,22,-5,14,3,10,Color{255,235,206,255});
                for(int x=-6;x<6;x+=4) block(x,25,-4,4,x==-2?2:1,8,Color{255,248,228,255});
            } else {
                block(-2,7,5,4,2,1,porcelain);
                block(2,8,5,1,1,1,brass);
                block(-3,6,5,6,1,1,brass);
                block(-5,3,3,2,4,2,porcelain);
                block(-5,4,5,2,1,1,apron);
            }
            break;
        }
        case 8: {
            Color red{251,64,75,255},mint{106,234,192,255};
            block(-4,6,-8,8,6,5,mint);
            block(-3,6,-9,6,3,1,Color{44,164,151,255});
            block(-2,8,-10,4,1,1,brass);
            block(-5,10,-5,10,2,10,red);
            block(1,5,4,3,6,2,red);block(1,6,6,3,1,1,brass);
            block(4,9,-8,2,2,6,red);block(5,8,-10,2,2,4,red);
            break;
        }
        case 9: {
            Color night{55,70,122,255},orange{255,124,45,255};
            block(-4,5,-4,8,7,8,night);
            for(int s:{-1,1}) {
               block(s<0?-7:4,7,-3,3,4,6,night,s<0?Limb::left_arm:Limb::right_arm);
               block(s<0?-7:4,8,-3,3,1,7,Color{133,238,243,255},s<0?Limb::left_arm:Limb::right_arm);
            }
            for(int y=6;y<12;y++) block(y-10,y,4,2,1,1,porcelain);
            block(-6,4,4,6,4,3,orange); block(-6,6,7,6,2,1,Color{255,169,71,255});
            block(-4,5,8,2,2,1,graphite);
            break;
        }
        case 10: {
            Color rain{255,202,56,255},ochre{228,141,44,255};
            block(-5,4,-4,10,8,9,rain);
            for(int y=5;y<11;y+=2)block(0,y,5,1,1,1,graphite);
            for(int s:{-1,1}){
                block(s<0?-7:4,7,-3,3,4,6,rain,s<0?Limb::left_arm:Limb::right_arm);
                block(s<0?-4:1,0,-3,3,3,8,ochre,s<0?Limb::left_foot:Limb::right_foot);
                block(s<0?-4:1,0,-3,3,1,9,graphite,s<0?Limb::left_foot:Limb::right_foot);
            }
            group=Limb::head;
            block(-7,19,-5,14,2,10,rain);block(-6,21,-4,12,1,8,rain);
            block(-7,19,5,14,1,2,Color{159,215,237,255});
            block(-7,12,-5,14,7,2,ochre);
            block(-7,12,-4,1,7,8,rain);block(6,12,-4,1,7,8,rain);
            break;
        }

        case 0:
            block(-5, chin-2, -3, 10, 2, 7, accent);
            block(4, 8, -2, 3, 3, 6, graphite, Limb::right_arm);
            block(4, 8, 4, 3, 3, 1, accent, Limb::right_arm);
            break;
        case 1:
            block(-3, 7, -5, 6, 5, 2, accent);
            block(-2, 8, 3, 4, 2, 1, porcelain);
            block(-7, 6, -2, 4, 3, 4, accent, Limb::left_arm);
            block(3, 6, -2, 4, 3, 4, accent, Limb::right_arm);
            break;
        case 2:
            block(-7, 10, -3, 14, 2, 7, graphite);
            block(-5, 5, -3, 10, 5, 6, graphite);
            block(-3, 6, 3, 6, 4, 1, accent);
            block(5, 4, 0, 3, 5, 5, graphite, Limb::right_arm);
            block(5, 4, 4, 3, 5, 1, porcelain, Limb::right_arm);
            break;
        case 3:
            block(-4, 7, 3, 3, 4, 1, accent);
            block(-5, 4, -4, 10, 6, 2, accent);
            block(3, 4, -3, 2, 5, 4, accent);
            break;
        case 4:
            block(-5, chin-2, -3, 10, 2, 7, accent);
            block(3, chin-2, -7, 3, 2, 4, accent);
            block(4, chin-3, -9, 2, 2, 2, accent);
            block(3, 4, 0, 4, 4, 4, graphite);
            block(3, 6, 4, 4, 2, 1, accent);
            break;
    }
    group=Limb::body;
    if (leader) {
        // Place the support behind the helmet and clear of the arm swing.
        block(-10, 7, -7, 2, 20, 2, graphite);
        block(-16, 23, -7, 6, 4, 2, brass);
        block(-16, 22, -7, 3, 1, 2, brass);
        block(-10, 27, -7, 2, 1, 2, porcelain);
        block(-8, 7, -7, 5, 3, 2, graphite);
        block(-4, 7, -5, 1, 3, 2, graphite);
    }
    return dress(parts);
}

struct Sculpture {
    std::vector<Part> solids, visible;
};

const Sculpture& sculpture(Appearance look, bool leader, bool blink = false) {
    // Bound geometry storage even when many different sessions visit the world.
    struct Entry {
        Appearance look;
        bool leader = false, blink = false;
        Sculpture model;
    };
    static thread_local std::array<Entry,64> cache;
    static thread_local unsigned next = 0;
    for (const auto& entry : cache) {
        if (!entry.model.solids.empty() && entry.look == look && entry.leader == leader &&
            entry.blink == blink) return entry.model;
    }
    auto& entry = cache[next++ % cache.size()];
    entry = {look, leader, blink, {sculpt(look, leader, blink), {}}};
    entry.model.visible = exterior(entry.model.solids);
    return entry.model;
}

// Build the joint transforms once per character. Rendering and picking use
// opposite directions of the same rigid transform, including raised hands.
struct Frame {
    Vector3 origin;
    Vector3 x, y, z;
    Vector3 rotate(Vector3 v) const {
        return Vector3Add(Vector3Scale(x,v.x),Vector3Add(Vector3Scale(y,v.y),Vector3Scale(z,v.z)));
    }
    Vector3 inverse(Vector3 v) const {
        return {Vector3DotProduct(x,v),Vector3DotProduct(y,v),Vector3DotProduct(z,v)};
    }
    Vector3 point(Vector3 v) const { return Vector3Add(origin,rotate(v)); }
};

Frame frame(Vector3 center, float yaw, float pitch) {
    const float c=std::cos(yaw), s=std::sin(yaw), p=std::cos(pitch), q=std::sin(pitch);
    return {center, {c,0,-s}, {s*q,p,c*q}, {s*p,-q,c*p}};
}

using Bones = std::array<Frame, static_cast<unsigned>(Limb::count)>;
Bones rig(const AvatarPose& pose) {
    Bones bones{};
    auto& root = bones[0];
    root = frame(pose.position,pose.yaw,0);
    root.origin.y += pose.lift*pose.scale;
    for (int side : {-1,1}) {
        auto foot = root;
        const float step = -side*pose.stride;
        foot.origin = foot.point({0, (std::max(0.f,step)*.105f - pose.lift)*pose.scale,step*.17f*pose.scale});
        bones[unsigned(side < 0 ? Limb::left_foot : Limb::right_foot)] = foot;
        const float raise = side < 0 ? pose.left_arm : pose.right_arm;
        const Vector3 pivot{0,.65f*pose.scale,0};
        auto arm = frame(root.point(pivot),pose.yaw,-raise-.56f*side*pose.stride);
        arm.origin = Vector3Subtract(arm.origin,arm.rotate(pivot));
        // Swing the shoulder out and forward as the hand clears the chin.
        // A paired gesture already supplies a shared world-space contact.
        const float u = std::clamp((raise-.75f)/.87f,0.f,1.f);
        const float raised = u*u*(3.f-2.f*u);
        const float swing = raised;
        const float forward = .095f + .101f*std::clamp((raise-1.62f)/.84f,0.f,1.f);
        arm.origin = Vector3Add(arm.origin,root.rotate(Vector3Scale(
            {side*.185f,0.f,forward},swing*pose.scale)));
        if (pose.reaching==side) arm.origin = Vector3Add(arm.origin,pose.hand_shift);
        bones[unsigned(side < 0 ? Limb::left_arm : Limb::right_arm)] = arm;
    }
    const Vector3 neck{0,.75f*pose.scale,0};
    auto head = frame(root.point(neck),pose.yaw+pose.glance,pose.nod);
    head.origin = Vector3Subtract(head.origin,head.rotate(neck));
    head.origin.y += pose.scale*.25f*std::abs(std::sin(pose.nod));
    bones[unsigned(Limb::head)] = head;
    return bones;
}

Color shade(Color color, float factor) {
    return {static_cast<unsigned char>(color.r * factor), static_cast<unsigned char>(color.g * factor),
            static_cast<unsigned char>(color.b * factor), color.a};
}

void quad(Vector3 a, Vector3 b, Vector3 c, Vector3 d, Color color) {
    rlColor4ub(color.r, color.g, color.b, color.a);
    for (const auto point : {a, b, c, d}) rlVertex3f(point.x, point.y, point.z);
}

void block(const Frame& basis, Vector3 low, Vector3 high, Color color, unsigned faces) {
    rlCheckRenderBatchLimit(24);
    const auto a = basis.point(low), b = basis.point({high.x,low.y,low.z});
    const auto c = basis.point({low.x,low.y,high.z}), d = basis.point({high.x,low.y,high.z});
    const auto e = basis.point({low.x,high.y,low.z}), f = basis.point({high.x,high.y,low.z});
    const auto g = basis.point({low.x,high.y,high.z}), h = basis.point(high);
    const auto light = [color](Vector3 normal, float side) {
        const float strength = side*(.36f*normal.y + .14f*normal.z - .085f*normal.x);
        return shade(color, .72f+std::clamp(strength,-.24f,.28f));
    };
    if (faces & 1u) quad(e,g,h,f,light(basis.y,1));
    if (faces & 2u) quad(a,b,d,c,light(basis.y,-1));
    if (faces & 4u) quad(c,d,h,g,light(basis.z,1));
    if (faces & 8u) quad(b,a,e,f,light(basis.z,-1));
    if (faces & 16u) quad(d,b,f,h,light(basis.x,1));
    if (faces & 32u) quad(a,c,g,e,light(basis.x,-1));
}

void block(const Frame& basis, Vector3 low, Vector3 size, Color color) {
    block(basis, low, Vector3Add(low,size), color, 0x3f);
}

}  // namespace

Color avatar_color(int index) {
    return colors[index >= 0 && index < Appearance::colors ? index : 0];
}

void draw_voxel_box(Vector3 corner, Vector3 size, Color color) {
    rlCheckRenderBatchLimit(24);
    const float x = corner.x, y = corner.y, z = corner.z;
    const float r = x + size.x, t = y + size.y, f = z + size.z;
    const Vector3 lbb{x, y, z}, rbb{r, y, z}, lbf{x, y, f}, rbf{r, y, f};
    const Vector3 ltb{x, t, z}, rtb{r, t, z}, ltf{x, t, f}, rtf{r, t, f};
    quad(ltb, ltf, rtf, rtb, color);
    quad(lbb, rbb, rbf, lbf, shade(color, .52f));
    quad(lbf, rbf, rtf, ltf, shade(color, .84f));
    quad(rbb, lbb, ltb, rtb, shade(color, .71f));
    quad(rbf, rbb, rtb, rtf, shade(color, .65f));
    quad(lbb, lbf, ltf, ltb, shade(color, .67f));
}

void draw_block(Vector3 center, Vector3 size, Color color, float yaw, float pitch) {
    block(frame(center,yaw,pitch),Vector3Scale(size,-.5f),size,color);
}

Vector3 hand_position(const AvatarPose& pose, bool right) {
    const auto bones = rig(pose);
    return bones[unsigned(right ? Limb::right_arm : Limb::left_arm)].point(
        Vector3Scale({right ? .31f : -.31f,.405f,.032f},pose.scale));
}

void draw_smoke_break(Vector3 center, const AvatarPose& pose, float phase, Color ember, Color smoke) {
    // Anchor the prop just below the visor as the character tips its head.
    const float size=pose.scale*std::clamp(std::min(phase-.06f,.78f-phase)*8,0.f,1.f);
    if (size>0) {
        const auto head=rig(pose)[unsigned(Limb::head)];
        const auto mouth=Vector3Add(center,head.point(Vector3Scale({.08f,.81f,.24f},pose.scale)));
        const auto prop=frame(mouth,pose.yaw+pose.glance+.73f,pose.nod+.08f);
        const auto segment=[&](float start,float length,Color color) {
            block(prop,Vector3Scale({-.05f,-.05f,start},size),Vector3Scale({.1f,.1f,length},size),color);
        };
        segment(0,.13f,brass);
        segment(.13f,.26f,porcelain);
        segment(.39f,.07f,ember);
    }

    // A single oversized voxel ring rises independently of the head.
    const float u=(phase-.36f)/.64f;
    if (u<=0 || u>=1) return;
    const auto root=frame(Vector3Add(center,pose.position),pose.yaw,0);
    const float side=.12f*pose.scale*std::min({1.f,8*u,4*(1-u)});
    for (int x : {-1,0,1}) for (int y : {-1,0,1}) {
        if (!x && !y) continue;
        const float radius=(.04f+.21f*u)*(x && y?.73f:1.f);
        const Vector3 local{.56f+.52f*u+x*radius,1.f+.96f*u+y*radius,.42f};
        draw_block(root.point(Vector3Scale(local,pose.scale)),{side,side,side},smoke,pose.yaw);
    }
}

void draw_avatar(Appearance look, bool leader, const AvatarPose& pose) {
    const auto bones = rig(pose);
    const auto& root = bones[unsigned(Limb::body)];
    for (int side : {-1,1}) {
        const auto& arm = bones[unsigned(side < 0 ? Limb::left_arm : Limb::right_arm)];
        const auto start = root.point(Vector3Scale({side*.227f,.635f,0},pose.scale));
        const auto end = arm.point(Vector3Scale({side*.311f,.65f,0},pose.scale));
        auto span = Vector3Subtract(end,start);
        const float dist = Vector3Length(span);
        if (dist < .095f*pose.scale) continue;
        draw_block(Vector3Scale(Vector3Add(start,end),.5f),
                   {.135f*pose.scale,.126f*pose.scale,dist+.063f*pose.scale},
                   graphite,std::atan2(span.x,span.z));
    }
    const float collar = .25f*std::abs(std::sin(pose.nod));
    if (collar>.006f)
        draw_block(root.point(Vector3Scale({0,.75f+collar*.5f,0},pose.scale)),
                   Vector3Scale({.253f,collar+.08f,.25f},pose.scale),graphite,pose.yaw);
    for (const auto& part : sculpture(look, leader, pose.blink).visible) {
        block(bones[unsigned(part.limb)],Vector3Scale(part.corner,pose.scale),
              Vector3Scale(Vector3Add(part.corner,part.size),pose.scale),part.color,part.faces);
    }
}

RayCollision pick_avatar(Ray ray, Appearance look, bool leader, const AvatarPose& pose) {
    const auto bones = rig(pose);
    RayCollision nearest{};
    for (const auto& part : sculpture(look, leader, pose.blink).solids) {
        const auto& basis = bones[unsigned(part.limb)];
        Ray local{basis.inverse(Vector3Subtract(ray.position,basis.origin)),basis.inverse(ray.direction)};
        const auto low = Vector3Scale(part.corner,pose.scale);
        const auto hit = GetRayCollisionBox(local, {low,Vector3Add(low,Vector3Scale(part.size,pose.scale))});
        if (hit.hit && (!nearest.hit || hit.distance < nearest.distance)) {
            nearest = hit;
            nearest.point = basis.point(hit.point);
            nearest.normal = basis.rotate(hit.normal);
        }
    }
    return nearest;
}

Image make_avatar_portrait(Appearance look, bool leader) {
    auto atlas = GenImageColor(portrait_size, portrait_size, BLANK);
    if (!atlas.data) return atlas;
    const auto toward_camera = Vector3Normalize({.48f, .34f, 1.f});
    const auto right = Vector3Normalize(Vector3CrossProduct({0, 1, 0}, toward_camera));
    const auto up = Vector3CrossProduct(toward_camera, right);
    const auto direction = Vector3Negate(toward_camera);
    const auto origin = Vector3Add({0, .90f, 0}, Vector3Scale(toward_camera, 4.f));
    const auto& parts = sculpture(look, leader).solids;
    for (int y = 0; y < portrait_size; ++y) {
        const auto scan = Vector3Add(origin, Vector3Scale(up, (.5f-(y+.5f)/portrait_size) * 2.18f));
        for (int x = 0; x < portrait_size; ++x) {
            const Ray ray{Vector3Add(scan, Vector3Scale(right, ((x+.5f)/portrait_size-.5f) * 2.18f)), direction};
            float depth = std::numeric_limits<float>::max();
            Color pixel = BLANK;
            for (const auto& part : parts) {
                const auto hit = GetRayCollisionBox(ray, {part.corner, Vector3Add(part.corner, part.size)});
                if (!hit.hit || hit.distance >= depth) continue;
                depth = hit.distance;
                pixel = shade(part.color, hit.normal.y > .5f ? 1.f : hit.normal.z > .5f ? .84f : .65f);
            }
            ImageDrawPixel(&atlas, x, y, pixel);
        }
    }
    return atlas;
}

AvatarPortraits::~AvatarPortraits() {
    for (auto& sprite : cache_) if (sprite.texture.id) UnloadTexture(sprite.texture);
}

void AvatarPortraits::draw(Rectangle area, Appearance look, bool leader, float bob) const {
    area.y -= bob;
    auto* slot = &cache_[0];
    for (auto& sprite : cache_) {
        if (sprite.texture.id && sprite.look == look && sprite.leader == leader) {
            slot = &sprite;
            break;
        }
        if (sprite.used < slot->used) slot = &sprite;
    }
    if (!slot->texture.id || !(slot->look == look) || slot->leader != leader) {
        if (!can_generate_) {
            // A small matching visor stands in until the next visible frame.
            const float s = std::min(area.width, area.height) / 12;
            const float x = area.x + area.width / 2, y = area.y + area.height / 2;
            DrawRectangleRec({x-4*s,y-3*s,8*s,6*s},avatar_color(look.shell));
            DrawRectangleRec({x-3*s,y-s,6*s,2*s},visor);
            DrawRectangleRec({x-s,y-4*s,2*s,s},leader ? brass : avatar_accent(look));
            return;
        }
        can_generate_ = false;
        auto image = make_avatar_portrait(look, leader);
        if (!image.data) return;
        if (slot->texture.id) {
            rlDrawRenderBatchActive();
            UpdateTexture(slot->texture, image.data);
        } else {
            slot->texture = LoadTextureFromImage(image);
        }
        UnloadImage(image);
        slot->look = look;
        slot->leader = leader;
    }
    slot->used = ++clock_;
    if (slot->texture.id) DrawTexturePro(slot->texture, {0, 0, portrait_size, portrait_size}, area, {}, 0, WHITE);
}

}  // namespace agent_world
