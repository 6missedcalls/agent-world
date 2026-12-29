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

enum class Limb { body, left_arm, right_arm, left_foot, right_foot, head, eyes, count };
struct Part {
    Vector3 corner;
    Vector3 size;
    Color color;
    Limb limb;
};

std::vector<Part> sculpt(Appearance look, bool leader) {
    std::vector<Part> parts;
    Limb group = Limb::body;
    const auto block = [&](int x, int y, int z, int w, int h, int d, Color color, Limb limb = Limb::body) {
        parts.push_back({{x * unit, y * unit, z * unit}, {w * unit, h * unit, d * unit}, color, limb == Limb::body ? group : limb});
    };
    const Color shell = avatar_color(look.shell);
    const Color accent = avatar_accent(look);
    const int half_head = look.hat == 4 ? 7 : look.hat == 6 ? 5 : 6;
    const int chin = 12;
    const int top = chin + 8;

    block(-4, 1, -2, 3, 5, 4, graphite, Limb::left_foot);
    block(1, 1, -2, 3, 5, 4, graphite, Limb::right_foot);
    block(-4, 0, -2, 3, 2, 6, porcelain, Limb::left_foot);
    block(1, 0, -2, 3, 2, 6, porcelain, Limb::right_foot);
    block(-4, 5, -3, 8, chin-5, 6, shell);
    block(-4, 5, 3, 8, 2, 1, graphite);
    block(-6, 7, -2, 2, 4, 4, shell, Limb::left_arm);
    block(4, 7, -2, 2, 4, 4, shell, Limb::right_arm);
    block(-6, 6, -1, 2, 2, 3, graphite, Limb::left_arm);
    block(4, 6, -1, 2, 2, 3, graphite, Limb::right_arm);
    group = Limb::head;
    block(-half_head, chin, -4, 2*half_head, 8, 8, shell);
    block(1-half_head, chin+2, 4, 2*half_head-2, 4, 1, visor);
    group = Limb::eyes;
    if (look.face == 0) {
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
    switch (look.hat) {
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
            block(-6, chin-1, -4, 12, 2, 8, accent);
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
        case 0:
            block(-5, chin-2, -3, 10, 2, 7, accent);
            block(4, 8, -2, 3, 3, 6, graphite, Limb::right_arm);
            block(4, 8, 4, 3, 3, 1, accent, Limb::right_arm);
            break;
        case 1:
            block(-3, 7, -5, 6, 6, 2, accent);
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
    if (leader) {
        // A backpack-mounted signal flag stays visible above every helmet.
        block(-9, 7, -5, 2, 20, 2, graphite);
        block(-15, 23, -5, 6, 4, 2, brass);
        block(-15, 22, -5, 3, 1, 2, brass);
        block(-9, 27, -5, 2, 1, 2, porcelain);
        block(-9, 7, -5, 6, 3, 2, graphite);
    }
    return parts;
}

const std::vector<Part>& sculpture(Appearance look, bool leader) {
    // Bound geometry storage even when many different sessions visit the world.
    struct Entry {
        Appearance look;
        bool leader = false;
        std::vector<Part> parts;
    };
    static thread_local std::array<Entry, 64> cache;
    static thread_local unsigned next = 0;
    for (const auto& entry : cache) {
        if (!entry.parts.empty() && entry.look == look && entry.leader == leader) return entry.parts;
    }
    auto& entry = cache[next++ % cache.size()];
    entry = {look, leader, sculpt(look, leader)};
    return entry.parts;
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
        bones[unsigned(side < 0 ? Limb::left_arm : Limb::right_arm)] = arm;
    }
    const Vector3 neck{0,.75f*pose.scale,0};
    auto head = frame(root.point(neck),pose.yaw+pose.glance,pose.nod);
    head.origin = Vector3Subtract(head.origin,head.rotate(neck));
    bones[unsigned(Limb::head)] = bones[unsigned(Limb::eyes)] = head;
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

void block(const Frame& basis, Vector3 low, Vector3 size, Color color) {
    rlCheckRenderBatchLimit(24);
    const auto dx = Vector3Scale(basis.x,size.x), dy = Vector3Scale(basis.y,size.y);
    const auto dz = Vector3Scale(basis.z,size.z);
    const auto a = basis.point(low), b = Vector3Add(a,dx);
    const auto c = Vector3Add(a,dz), d = Vector3Add(b,dz);
    const auto e = Vector3Add(a,dy), f = Vector3Add(b,dy);
    const auto g = Vector3Add(c,dy), h = Vector3Add(d,dy);
    const auto light = [color](Vector3 normal, float side) {
        const float strength = side*(.36f*normal.y + .14f*normal.z - .085f*normal.x);
        return shade(color, .72f+std::clamp(strength,-.24f,.28f));
    };
    quad(e,g,h,f,light(basis.y,1));
    quad(a,b,d,c,light(basis.y,-1));
    quad(c,d,h,g,light(basis.z,1));
    quad(b,a,e,f,light(basis.z,-1));
    quad(d,b,f,h,light(basis.x,1));
    quad(a,c,g,e,light(basis.x,-1));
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
        Vector3Scale({right ? .31f : -.31f,.42f,.09f},pose.scale));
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
    for (const auto& part : sculpture(look, leader)) {
        if (part.limb == Limb::eyes && pose.blink) continue;
        block(bones[unsigned(part.limb)],Vector3Scale(part.corner,pose.scale),
              Vector3Scale(part.size,pose.scale),part.color);
    }
    if (pose.blink) {
        for (float x : {-.19f,.06f}) {
            block(bones[unsigned(Limb::head)],Vector3Scale({x,.955f,.311f},pose.scale),
                  Vector3Scale({.13f,.034f,.034f},pose.scale),porcelain);
        }
    }
}

RayCollision pick_avatar(Ray ray, Appearance look, bool leader, const AvatarPose& pose) {
    const auto bones = rig(pose);
    RayCollision nearest{};
    for (const auto& part : sculpture(look, leader)) {
        if (part.limb == Limb::eyes && pose.blink) continue;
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
    const auto& parts = sculpture(look, leader);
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
