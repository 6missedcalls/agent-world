#include "world_scene.hpp"
#include "path_utf8.hpp"
#include "island_visibility.hpp"
#include "plot_props.hpp"
#include "sky.hpp"
#include "text_layout.hpp"
#include "window_layout.hpp"

#include "raymath.h"
#include "rlgl.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <unordered_map>
#include <utility>

namespace agent_world {
namespace {
namespace fs = std::filesystem;

constexpr Color soil{130, 83, 73, 255};
constexpr Color sod{124, 184, 115, 255};
constexpr Color mint{116, 235, 212, 255};
constexpr Color apricot{255, 170, 123, 255};
constexpr Color ink{20, 29, 44, 255};
constexpr float half_tile = 5.0f;
constexpr double entrance_duration = 1.15;


fs::path canonical_or_normal(const fs::path& path) {
    std::error_code error;
    const auto canonical = fs::weakly_canonical(path, error);
    return error ? path.lexically_normal() : canonical;
}

bool is_date_directory(const std::string& name) {
    if (name.size() != 10 || name[4] != '-' || name[7] != '-') return false;
    return std::all_of(name.begin(), name.begin() + 4, [](char ch) { return ch >= '0' && ch <= '9'; }) &&
           name[5] >= '0' && name[5] <= '9' && name[6] >= '0' && name[6] <= '9' &&
           name[8] >= '0' && name[8] <= '9' && name[9] >= '0' && name[9] <= '9';
}

bool is_generated_workspace(const fs::path& project, const fs::path& codex_documents) {
    if (codex_documents.empty()) return false;
    const auto relative = project.lexically_relative(codex_documents);
    auto part = relative.begin();
    if (part == relative.end() || !is_date_directory(path_utf8(*part))) return false;
    const auto day = *part++;
    if (part == relative.end() || has_git_marker(project)) return false;

    // Projectless chats receive a dated working folder with work/ and outputs/.
    const auto workspace = codex_documents / day / *part;
    std::error_code error;
    return fs::is_directory(workspace / "work", error) &&
           fs::is_directory(workspace / "outputs", error);
}

Color shade(Color color, float amount) {
    return {static_cast<unsigned char>(color.r * amount),
            static_cast<unsigned char>(color.g * amount),
            static_cast<unsigned char>(color.b * amount), color.a};
}

void tree(Vector3 at, float scale, Color leaves) {
    const auto block = [&](float x, float y, float z, float w, float h, float d, Color color) {
        draw_voxel_box({at.x+x*scale, y*scale, at.z+z*scale}, {w*scale, h*scale, d*scale}, color);
    };
    block(-.14f, 0, -.14f, .28f, 1.26f, .28f, {136, 104, 84, 255});
    block(-.63f, .85f, -.45f, 1.03f, .68f, .91f, leaves);
    block(.37f, 1.06f, -.33f, .35f, .50f, .61f, shade(leaves, .87f));
    block(-.38f, 1.50f, -.36f, .78f, .50f, .70f, leaves);
    block(-.19f, 1.98f, -.20f, .43f, .26f, .38f, {134, 178, 140, 255});
}

void workshop(Vector3 center, bool working, Color roof, double time) {
    const float x = center.x - 3.25f;
    const float z = center.z - 3.65f;
    constexpr Color wall{227, 160, 106, 255};
    constexpr Color pale{255, 214, 149, 255};
    const Color light = working ? Color{255, 243, 111, 255} : Color{255, 180, 87, 255};
    draw_voxel_box({x - .18f, .02f, z - .18f}, {3.76f, .17f, 2.66f}, {139, 151, 147, 255});
    draw_voxel_box({x, .19f, z}, {3.4f, 1.32f, 2.28f}, wall);
    // A stepped gable and projecting awning keep the door legible from the map camera.
    for (int tier = 0; tier < 4; ++tier) {
        const float inset = .28f * tier;
        draw_voxel_box({x - .16f, 1.51f + .16f*tier, z - .16f + inset},
                       {3.72f, .16f, 2.60f - 2*inset}, tier == 3 ? pale : roof);
    }
    draw_voxel_box({x + .38f, 1.92f, z + .79f}, {.42f, .70f, .43f}, ink);
    draw_voxel_box({x + .33f, 2.62f, z + .74f}, {.52f, .10f, .53f}, pale);
    if (working) {
        for (int i = 0; i < 2; ++i) {
            const float age = static_cast<float>(std::fmod(time * .62 + .5 * i, 1.));
            const float size = .14f * (1.f-age);
            draw_voxel_box({x+.54f+age*.32f, 2.76f+age*.68f, z+.94f},
                           {size, size, size}, {182, 205, 207, 255});
        }
    }
    draw_voxel_box({x + .14f, 1.29f, z + 2.26f}, {1.68f, .11f, .44f}, roof);
    draw_voxel_box({x + .16f, .47f, z + 2.26f}, {1.62f, .09f, .24f}, pale);
    draw_voxel_box({x + .14f, 1.26f, z + 2.68f}, {1.68f, .09f, .05f}, {224, 174, 115, 255});
    draw_voxel_box({x + .24f, .6f, z + 2.27f}, {1.45f, .56f, .055f}, ink);
    draw_voxel_box({x + .34f, .68f, z + 2.322f}, {1.25f, .4f, .03f}, light);
    draw_voxel_box({x + .95f, .68f, z + 2.355f}, {.046f, .4f, .026f}, ink);
    draw_voxel_box({x + 2.10f, .20f, z + 2.26f}, {.70f, .99f, .10f}, ink);
    draw_voxel_box({x + 2.19f, .21f, z + 2.35f}, {.52f, .88f, .08f}, {105, 140, 151, 255});
    draw_voxel_box({x + 2.55f, .55f, z + 2.433f}, {.07f, .07f, .035f}, pale);
    draw_voxel_box({x + 2.0f, .035f, z + 2.26f}, {.9f, .09f, .37f}, pale);
    draw_voxel_box({x + 3.39f, .74f, z + .6f}, {.04f, .46f, 1.1f}, ink);
    draw_voxel_box({x + 3.43f, .80f, z + .69f}, {.025f, .33f, .92f}, light);
    // A workbench under the side window and a half-open toolbox.
    constexpr Color timber{178, 135, 99, 255};
    for (const float leg_z : {.55f, 1.57f}) {
        draw_voxel_box({x+3.59f, .02f, z+leg_z}, {.41f, .43f, .13f}, timber);
    }
    draw_voxel_box({x+3.44f, .45f, z+.48f}, {.67f, .12f, 1.28f}, timber);
    draw_voxel_box({x+3.59f, .57f, z+.64f}, {.31f, .16f, .43f}, roof);
    draw_voxel_box({x+3.59f, .73f, z+.64f}, {.07f, .14f, .43f}, pale);
}

void island_ground(Vector3 c, bool selected) {
    const Color trim = selected ? mint : Color{99, 133, 122, 255};
    // The square turf is the drop target. The rock below it narrows into ledges.
    draw_voxel_box({c.x-3.55f, -1.61f, c.z-3.44f}, {7.18f, .51f, 7.11f}, {90, 64, 100, 255});
    draw_voxel_box({c.x-4.46f, -1.13f, c.z-4.32f}, {8.87f, .51f, 8.70f}, {112, 79, 100, 255});
    draw_voxel_box({c.x-4.83f, -.65f, c.z-4.81f}, {9.64f, .49f, 9.62f}, soil);
    draw_voxel_box({c.x-half_tile, -.18f, c.z-half_tile}, {10, .18f, 10}, trim);
    draw_voxel_box({c.x-4.92f, -.012f, c.z-4.92f}, {9.84f, .026f, 9.84f}, sod);
    for (const auto ledge : {Vector2{-3.48f, 4.33f}, Vector2{1.85f, 4.33f}, Vector2{4.32f, -.9f}}) {
        draw_voxel_box({c.x+ledge.x, -.98f, c.z+ledge.y}, {.76f, .39f, .44f}, {105, 119, 117, 255});
        draw_voxel_box({c.x+ledge.x+.1f, -.62f, c.z+ledge.y+.14f}, {.54f, .08f, .29f}, sod);
    }
    constexpr Color trail{224, 186, 133, 255};
    // Stone walks connect the workshop door, the character gathering area and the landing.
    for (int i = 0; i < 7; ++i) {
        draw_voxel_box({c.x-.95f, .015f, c.z-1.22f + i*.85f}, {.68f, .024f, .77f}, trail);
    }
    for (int i = 0; i < 5; ++i) {
        draw_voxel_box({c.x-.20f + i*.89f, .015f, c.z-.39f}, {.80f, .024f, .74f}, trail);
    }
    constexpr Color meadow{145, 199, 111, 255};
    for (const auto patch : {Vector2{-4.1f, -2.1f}, Vector2{2.1f, -3.0f}, Vector2{-3.5f, 3.2f},
                             Vector2{1.7f, 3.9f}, Vector2{3.6f, 1.6f}}) {
        draw_voxel_box({c.x+patch.x-.47f, .014f, c.z+patch.y-.29f}, {.94f, .02f, .59f}, meadow);
        draw_voxel_box({c.x+patch.x-.28f, .034f, c.z+patch.y}, {.07f, .16f, .08f}, meadow);
        draw_voxel_box({c.x+patch.x-.15f, .034f, c.z+patch.y+.07f}, {.08f, .11f, .08f}, meadow);
    }
    // Flower patches and a short split-rail fence at the clearing.
    for (int i=0; i<16; ++i) {
        const float x = c.x+(i<8 ? -3.1f : 2.2f)+(i%4)*.39f;
        const float z = c.z+3.7f+((i*5)%7)*.13f;
        const float h = .16f+(i%3)*.064f;
        draw_voxel_box({x,.024f,z},{.058f,h,.058f},{55,133,80,255});
        draw_voxel_box({x-.052f,h,z-.05f},{.15f,.12f,.15f},i%3 ? Color{255,229,129,255} : Color{255,131,149,255});
    }
    constexpr Color cedar{175,99,64,255};
    draw_voxel_box({c.x-4.6f,.3f,c.z-3.65f},{.12f,.15f,2.98f}, cedar);
    for (int i=0; i<4; ++i) {
        draw_voxel_box({c.x-4.63f,.015f,c.z-3.65f+i*.96f},{.20f,.61f,.20f}, cedar);
    }
    constexpr Color water{75, 198, 223, 255};
    constexpr Color foam{178, 255, 246, 255};
    draw_voxel_box({c.x+2.62f, .015f, c.z-2.36f}, {1.68f, .026f, 1.17f}, water);
    draw_voxel_box({c.x+4.28f, .015f, c.z-2.12f}, {.72f, .026f, .61f}, water);
    draw_voxel_box({c.x+4.96f, -.78f, c.z-2.12f}, {.07f, .82f, .61f}, water);
    draw_voxel_box({c.x+4.94f, -.94f, c.z-1.88f}, {.10f, .98f, .18f}, foam);
    draw_voxel_box({c.x+3.06f, .042f, c.z-2.08f}, {.41f, .012f, .045f}, foam);
    draw_voxel_box({c.x+3.62f, .042f, c.z-1.72f}, {.25f, .012f, .045f}, foam);
}

AvatarPose agent_pose(const Island& tile, const PlotMotion& motion, std::size_t slot) {
    auto pose=motion.cast()[slot].pose;
    pose.position=Vector3Add(pose.position,tile.center);
    return pose;
}

void robot(const Agent& agent, const AvatarPose& pose, bool selected) {
    const float x = pose.position.x, z = pose.position.z, scale = pose.scale;
    if (selected) {
        draw_voxel_box({x - .57f*scale, .027f, z - .49f*scale}, {1.14f*scale, .009f, 1.04f*scale},
                       {232, 243, 251, 255});
    }
    const auto avatar = agent.appearance;
    const auto shadow = agent.status == Status::working ? shade(avatar_accent(avatar), .67f)
                                                        : Color{66, 85, 92, 255};
    draw_voxel_box({x - .44f*scale, .037f, z - .36f*scale}, {.88f*scale, .013f, .78f*scale}, shadow);
    draw_avatar(avatar, agent.orchestrator, pose);
}

void child_entrance(IslandStyle style, const AvatarPose& pose, float phase, float seed) {
    const auto light = [&](float x, float y, float z, float w, float h, float d, Color color) {
        const float s = pose.scale;
        draw_voxel_box({pose.position.x + (x - w*.5f)*s, pose.position.y + y*s,
                        pose.position.z + (z - d*.5f)*s}, {w*s, h*s, d*s}, color);
    };
    const float fade = std::min(1.f, (1.f - phase)*3.f);
    if (style == IslandStyle::neon) {
        constexpr Color cyan{53, 235, 255, 255};
        constexpr Color core{182, 255, 255, 255};
        const float reach = .52f + .16f*phase;
        const float beam = 1.5f*(1.f - phase);
        for (float side : {-1.f, 1.f}) {
            // Open rails frame the silhouette while the beam collapses into the pad.
            light(side*reach, .018f, 0, .08f*fade, .055f*fade, .8f*fade, cyan);
            light(side*reach, .04f, side*.28f, .085f*fade, beam, .085f*fade, cyan);
            light(side*reach, .04f + beam, side*.28f, .15f*fade, .08f*fade, .15f*fade, core);
        }
    } else {
        constexpr Color gold{255, 181, 59, 255};
        constexpr Color glow{255, 245, 157, 255};
        for (int i = 0; i < 6; ++i) {
            const float angle = seed + i*(2.f*PI/6.f) + phase*1.9f;
            const float radius = .36f + .55f*phase;
            const float flicker = .5f + .5f*std::sin(i*2.3f + phase*12.f);
            const float size = (.10f + .065f*flicker)*fade;
            light(radius*std::cos(angle), .06f + phase*(.48f + .14f*(i%3)) + .08f*flicker,
                  radius*std::sin(angle), size, size, size, flicker > .5f ? glow : gold);
        }
    }
}

void meadow(Vector3 c, std::size_t index, bool selected, bool working, double time) {
    constexpr Color roofs[] = {{211, 80, 75, 255}, {115, 104, 186, 255}, {61, 157, 167, 255}};
    island_ground(c, selected);
    workshop(c, working, roofs[index % 3], time);
    tree({c.x + 3.55f, 0, c.z - 3.49f}, 1.12f, {98, 157, 126, 255});
    tree({c.x + 2.2f, 0, c.z - 4.12f}, .75f, {121, 171, 134, 255});
    tree({c.x - 4.0f, 0, c.z + 3.75f}, .82f, {97, 148, 128, 255});
    draw_voxel_box({c.x+.12f, .025f, c.z+4.05f}, {.38f, .16f, .38f}, soil);
    draw_voxel_box({c.x+.22f, .18f, c.z+4.15f}, {.18f, .68f, .18f}, {137, 142, 157, 255});
    draw_voxel_box({c.x+.12f, .86f, c.z+4.05f}, {.38f, .29f, .38f}, working ? apricot : Color{202, 182, 142, 255});
    draw_voxel_box({c.x+.07f, 1.15f, c.z+4.f}, {.48f, .08f, .48f}, soil);

}

void island(const Island& tile, PlotMotion& motion, std::size_t index, bool selected, const Agent* selected_agent,
            const std::unordered_map<std::string, double>& child_arrivals, double time) {
    const auto& style=scene_style(tile.style);
    const auto c=tile.center;
    motion.advance(tile.agents,time,style.animation,tile.adult_mode);
    style.terrain(c,index,selected,tile.working>0,time);
    if (!motion.cast().empty()) style.props(motion,c,tile.agents,time);
    if (tile.companion.present) draw_companion(tile.companion,motion,tile.style,c,time);
    for (std::size_t i = 0; i < motion.cast().size(); ++i) {
        const auto* agent = tile.agents[i];
        const auto pose = agent_pose(tile, motion, i);
        robot(*agent, pose, agent == selected_agent);
        if (agent->agent_id.empty()) continue;
        const auto& actor = motion.cast()[i];
        const auto arrival = child_arrivals.find(actor.key);
        if (arrival == child_arrivals.end()) continue;
        const double phase = (time - arrival->second) / entrance_duration;
        if (phase >= 0 && phase < 1)
            child_entrance(tile.style, pose, static_cast<float>(phase), actor.offset);
    }
}

bool visible(Vector2 point, int width, int height, float padding) {
    return point.x >= -padding && point.x <= width + padding &&
           point.y >= -padding && point.y <= height + padding;
}

Vector3 ground(Ray ray) {
    const float t = -ray.position.y / ray.direction.y;
    return {ray.position.x + t * ray.direction.x, 0, ray.position.z + t * ray.direction.z};
}

Camera3D camera_at(Vector3 center, float zoom) {
    // Widening an orthographic view alone leaves the nearest rows behind
    // the camera. Pull back along the same axis without changing the scale.
    const auto axis = Vector3Normalize({13,12,15});
    const float distance = std::clamp(2*zoom,24.f,static_cast<float>(RL_CULL_DISTANCE_FAR/2));
    return {Vector3Add(center,Vector3Scale(axis,distance)),center,{0,1,0},zoom,CAMERA_ORTHOGRAPHIC};
}

float zoom_for_bounds(Vector3 center, float half_width, float half_depth, Rectangle viewport) {
    constexpr float reference = 18.f;
    const auto camera = camera_at(center, reference);
    const int width = std::max(1, static_cast<int>(viewport.width));
    const int height = std::max(1, static_cast<int>(viewport.height));
    float ratio = 0;
    for (float x : {-half_width, half_width}) {
        for (float z : {-half_depth, half_depth}) {
            for (float y : {-1.65f, 2.5f}) {
                const auto p = GetWorldToScreenEx({center.x + x, y, center.z + z}, camera, width, height);
                ratio = std::max({ratio, std::abs(2 * p.x - width) / (width * .86f),
                                         std::abs(2 * p.y - height) / (height * .79f)});
            }
        }
    }
    return std::max(10.f, reference * ratio);
}

}  // namespace

const SceneStyle& scene_style(IslandStyle style) {
    static const SceneStyle outdoor{"Meadow", evening_sky, meadow, draw_plot_props, {}};
    return style==IslandStyle::neon ? neon_style() : outdoor;
}

Color provider_color(Provider provider) { return provider == Provider::codex ? mint : apricot; }
const char* provider_label(Provider provider) { return provider == Provider::codex ? "Codex" : "Claude Code"; }

void ProjectLabels::rebuild(const std::vector<Project>& projects) {
    // Count before hiding or soloing so switching views preserves the alias.
    // Never use a parent folder to distinguish two checkouts on a recording.
    names_.clear();
    std::unordered_map<std::string, std::size_t> counts;
    for (const auto& project : projects) {
        auto name = path_utf8(path_from_utf8(project.root).filename());
        if (name.empty()) name = "Project";
        if (names_.emplace(project.root, name).second) ++counts[name];
    }
    // Root order makes collisions deterministic across discovery order and
    // restarts. Reserve real names too. Put the tag first so clipping keeps it.
    for (auto& [root, name] : names_) {
        if (counts.at(name) == 1) continue;
        auto tag = 1000 + island_key(root) % 9000;
        std::string candidate;
        do {
            candidate = "#" + std::to_string(tag++) + " " + name;
        } while (!counts.emplace(candidate, 1).second);
        name = std::move(candidate);
    }
}

std::vector<Island> make_islands(const Snapshot& snapshot, const IslandVisibility& visibility,
                                 std::vector<const Project*>& hidden, ProjectLabels& labels) {
    labels.rebuild(snapshot.projects);
    hidden.clear();
    std::vector<Island> islands;
    islands.reserve(snapshot.projects.size());
    static const auto home_root = [] {
        const auto home = home_directory();
        return home.empty() ? fs::path{} : canonical_or_normal(home);
    }();
    static const auto codex_documents = home_root.empty()
        ? fs::path{} : canonical_or_normal(home_root / "Documents" / "Codex");
    for (const auto& project : snapshot.projects) {
        const auto root = path_from_utf8(project.root);
        if (root.empty() || root == root.root_path() || root == home_root ||
            is_generated_workspace(root, codex_documents)) continue;
        // Filter before assigning positions or attaching live and returning agents.
        if (!visibility.visible(project.root)) {
            if (!visibility.solo() && !visibility.locked()) hidden.push_back(&project);
            continue;
        }
        islands.push_back({&project, labels.get(project.root), {}, {}, 0});
        islands.back().adult_mode = visibility.adult_mode();
    }
    std::sort(islands.begin(), islands.end(), [](const Island& a, const Island& b) {
        if (a.project->first_seen_ms != b.project->first_seen_ms) {
            return a.project->first_seen_ms < b.project->first_seen_ms;
        }
        return a.project->root < b.project->root;
    });
    std::unordered_map<std::string, size_t> index;
    for (std::size_t i = 0; i < islands.size(); ++i) {
        islands[i].center = {static_cast<float>(i % 3) * 13.6f, 0, static_cast<float>(i / 3) * 13.6f};
        index.emplace(islands[i].project->root, i);
    }
    for (const auto& agent : snapshot.agents) {
        if (agent.status != Status::working && agent.status != Status::idle) {
            if (agent.last_event==EventKind::subagent_stop) {
                auto it=index.find(agent.project);
                if (it!=index.end()) islands[it->second].stopped.push_back(&agent);
            }
            continue;
        }
        auto it = index.find(agent.project);
        if (it == index.end()) continue;
        auto& tile = islands[it->second];
        if (!agent.character_id.empty()) {
            tile.companion.present = true;
            tile.companion.count_replies(agent.completed_replies);
        }
        if (visibility.idle.hidden(agent)) continue;
        tile.agents.push_back(&agent);
        if (agent.status == Status::working) ++tile.working;
    }
    for (auto& tile : islands) {
        std::stable_sort(tile.agents.begin(), tile.agents.end(), [](const Agent* a, const Agent* b) {
            if ((a->native_children!=0)!=(b->native_children!=0)) return a->native_children!=0;
            if (a->status != b->status) return a->status == Status::working;
            return a->last_event_ms > b->last_event_ms;
        });
    }
    return islands;
}

WorldScene::~WorldScene() {
    if (texture_.id) UnloadRenderTexture(texture_);
}

Camera3D WorldScene::camera() const {
    // Shift the camera along its right axis so the center of the uncovered
    // world stays usable under the roster. Picking uses this same camera.
    auto view = camera_at(target_, zoom_);
    const auto right = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(view.target, view.position), view.up));
    const auto offset = Vector3Scale(right, center_shift_*zoom_);
    view.target = Vector3Add(view.target, offset);
    view.position = Vector3Add(view.position, offset);
    return view;
}

void WorldScene::sync(const std::vector<Island>& islands, const std::vector<Exchange>& exchanges,
                      bool connected, double time, bool roster_ready) {
    // On attach, baseline the runner's bounded history. A new viewer must
    // never replay a previous window's animation as a fresh assignment.
    std::vector<Exchange> fresh;
    if (connected) {
        auto start=exchanges.begin();
        if (!last_exchange_.empty()) {
            auto last=std::find_if(start,exchanges.end(),[&](const auto& e){return e.id==last_exchange_;});
            if (last!=exchanges.end()) start=std::next(last);
        }
        if (connected_) fresh.assign(start,exchanges.end());
        if (!exchanges.empty()) last_exchange_=exchanges.back().id;
    }
    connected_=connected;
    std::unordered_map<std::string,PlotMotion> next;
    std::unordered_map<std::string, double> next_children;
    // The first hook snapshot is history even if managed characters appeared sooner.
    const double new_child_start = roster_ready_ ? time : -entrance_duration;
    for (const auto& tile : islands) {
        auto& plot=next[tile.project->root];
        const auto old=plots_.find(tile.project->root);
        if (old!=plots_.end()) plot=std::move(old->second);
        for (auto* child : tile.stopped) plot.child_stopped(*child,tile.agents,time);
        plot.sync(tile.agents,fresh,time);
        if (!roster_ready) continue;
        for (std::size_t i = 0; i < tile.agents.size(); ++i) {
            const auto& agent = *tile.agents[i];
            if (agent.agent_id.empty() || !agent.character_id.empty()) continue;
            const auto& key = plot.cast()[i].key;
            const auto prior = child_arrivals_.find(key);
            next_children.emplace(key, prior == child_arrivals_.end() ? new_child_start : prior->second);
        }
    }
    roster_ready_ = roster_ready;
    child_arrivals_ = std::move(next_children);
    plots_=std::move(next);
}

void WorldScene::fit(const std::vector<Island>& islands, Rectangle viewport, Rectangle card) {
    if (islands.empty()) return;
    auto low = islands.front().center, high = low;
    for (const auto& island : islands) {
        low = Vector3Min(low, island.center);
        high = Vector3Max(high, island.center);
    }
    target_ = destination_ = Vector3Scale(Vector3Add(low,high),.5f);
    zoom_ = zoom_for_bounds(target_, (high.x-low.x)*.5f + half_tile,
                            (high.z-low.z)*.5f + half_tile, viewport);
    if (islands.size() == 1 || viewport.height < minimum_window_height) return;

    // Keep the centers clickable between the pet controls and the active
    // watch or session card. The islands' edges can extend past this band.
    const auto hud = make_window_layout(viewport.width,viewport.height,false);
    const float top = hud.collection.y + hud.collection.height + 8;
    const float bottom = (card.height > 0 ? card.y : hud.party.y) - 8;
    if (bottom <= top) return;
    const auto project_y = [&](Vector3 point) {
        return GetWorldToScreenEx(point,camera(),static_cast<int>(viewport.width),
                                  static_cast<int>(viewport.height)).y;
    };
    const float span = std::abs(project_y(high)-project_y(low));
    zoom_ *= std::max(1.f,span/(bottom-top));
    const float radius = std::min(span,bottom-top)*.5f;
    const float middle = viewport.height*.5f;
    const float offset = std::clamp(middle,top+radius,bottom-radius) - middle;
    if (offset != 0) pan({0,0},{0,offset},viewport);
}

void WorldScene::focus(Vector3 position, Rectangle viewport) {
    destination_ = position;
    zoom_ = zoom_for_bounds(position, half_tile, half_tile, viewport);
}

void WorldScene::zoom(float scroll) {
    zoom_ = std::clamp(zoom_ * std::pow(.88f, scroll), 8.f, std::max(180.f, zoom_));
}

Ray WorldScene::ray_at(Vector2 point, Rectangle viewport) const {
    return GetScreenToWorldRayEx({point.x - viewport.x, point.y - viewport.y}, camera(),
                                 static_cast<int>(viewport.width), static_cast<int>(viewport.height));
}

void WorldScene::pan(Vector2 from, Vector2 to, Rectangle viewport) {
    const auto before = ground(ray_at(from, viewport));
    const auto after = ground(ray_at(to, viewport));
    target_.x += before.x - after.x;
    target_.z += before.z - after.z;
    destination_ = target_;
}

std::optional<std::size_t> WorldScene::pick(Vector2 mouse, Rectangle viewport,
                                           const std::vector<Island>& islands) const {
    if (!CheckCollisionPointRec(mouse, viewport)) return std::nullopt;
    const auto point = ground(ray_at(mouse, viewport));
    for (std::size_t i = 0; i < islands.size(); ++i) {
        const auto center = islands[i].center;
        if (std::abs(point.x - center.x) <= half_tile && std::abs(point.z - center.z) <= half_tile) {
            return i;
        }
    }
    return std::nullopt;
}

bool WorldScene::on_companion(Vector2 mouse, Rectangle viewport, const Island& tile, double time) const {
    if (!tile.companion.present || !CheckCollisionPointRec(mouse,viewport)) return false;
    const auto it = plots_.find(tile.project->root);
    if (it == plots_.end()) return false;
    const auto pose = companion_pose(tile.companion,it->second,tile.style,time);
    const auto p = GetWorldToScreenEx(Vector3Add(tile.center,pose.position),camera(),viewport.width,viewport.height);
    const float body = tile.companion.form_level()>=100 ? .86f : .57f;
    const float radius = std::max(9.f,body*viewport.height/zoom_);
    return std::hypot(mouse.x-viewport.x-p.x,mouse.y-viewport.y-p.y) <= radius;
}

const Agent* WorldScene::pick_agent(Vector2 mouse, Rectangle viewport,
                                    const std::vector<Island>& islands, double time, Routine* routine) const {
    (void)time; // Hit-test exactly the poses displayed in the last frame.
    if (!CheckCollisionPointRec(mouse, viewport)) return nullptr;
    const Vector2 local{mouse.x - viewport.x, mouse.y - viewport.y};
    const auto c = camera();
    const int width = static_cast<int>(viewport.width);
    const int height = static_cast<int>(viewport.height);
    const Ray ray = ray_at(mouse, viewport);
    const float radius = std::max(12.f, height * .53f / zoom_);
    float closest = radius * radius;
    const Agent* hit = nullptr;
    RayCollision nearest{};
    for (const auto& island : islands) {
        auto plot=plots_.find(island.project->root);
        if (plot==plots_.end()) continue;
        for (std::size_t i=0; i<plot->second.cast().size(); ++i) {
            const auto pose=agent_pose(island,plot->second,i);
            const auto* agent = island.agents[i];
            const auto point = GetWorldToScreenEx({pose.position.x, pose.position.y + (.82f + pose.lift) * pose.scale,
                                                   pose.position.z}, c, width, height);
            // Include tall headgear and the standard when the body's center is near a viewport edge.
            const float reach = std::max(radius, 2.2f * pose.scale * height / zoom_);
            const float dx = local.x - point.x, dy = local.y - point.y;
            if (std::abs(dx) > reach || std::abs(dy) > reach) continue;
            const auto collision = pick_avatar(ray, agent->appearance, agent->orchestrator, pose);
            if (collision.hit) {
                if (nearest.hit && collision.distance >= nearest.distance) continue;
                nearest = collision;
            } else {
                // Only use the proximity fallback until an actual avatar is hit.
                if (nearest.hit) continue;
                const float distance = dx * dx + dy * dy;
                if (distance >= closest) continue;
                closest = distance;
            }
            hit = agent;
            if (routine) *routine = plot->second.cast()[i].routine;
        }
    }
    return hit;
}

void WorldScene::resize(Rectangle viewport, float pixel_scale) {
    const float scale = std::min({std::clamp(pixel_scale, 1.f, 2.f),
                                  1536.f / viewport.width, 1024.f / viewport.height});
    // Keep the texture allocation stable over most steps of a live window resize.
    const auto bucket = [](float pixels) { return std::max(64, static_cast<int>(std::ceil(pixels / 64)) * 64); };
    const int width = bucket(viewport.width * scale);
    const int height = bucket(viewport.height * scale);
    if (texture_.texture.width == width && texture_.texture.height == height) return;
    if (texture_.id) UnloadRenderTexture(texture_);
    texture_ = LoadRenderTexture(width, height);
    if (texture_.id) SetTextureFilter(texture_.texture, TEXTURE_FILTER_BILINEAR);
}

void WorldScene::arrive(std::string character, double time) {
    arriving_ = std::move(character);
    arrival_time_ = time;
}

void WorldScene::draw(Rectangle viewport, const std::vector<Island>& islands,
                      std::optional<std::size_t> selected, const Agent* selected_agent,
                      Font font, double time, float pixel_scale) {
    resize(viewport, pixel_scale);
    if (!texture_.id) return;
    // Preserve the original 19% step at 30 Hz across changes in frame rate.
    const double elapsed = last_draw_ < 0 ? 1.0 / 30 : std::clamp(time - last_draw_, 0., .15);
    last_draw_ = time;
    const float blend = static_cast<float>(1 - std::pow(.81, 30 * elapsed));
    target_.x += (destination_.x - target_.x) * blend;
    target_.z += (destination_.z - target_.z) * blend;
    const auto c = camera();
    const int width = static_cast<int>(viewport.width);
    const int height = static_cast<int>(viewport.height);
    const float margin = 6.2f * height / zoom_;
    const float width_pixels = static_cast<float>(texture_.texture.width);
    const float height_pixels = static_cast<float>(texture_.texture.height);

    BeginTextureMode(texture_);
    // Clear the previous frame's depth before painting the sky and the 3D pass.
    ClearBackground(ui::edge);
    const auto style=selected && *selected<islands.size()?islands[*selected].style:IslandStyle::meadow;
    scene_style(style).sky(texture_.texture.width, texture_.texture.height, time, target_);
    BeginMode3D(c);
    // The camera and picking ray both use the logical viewport aspect ratio.
    // A texture bucket can use slightly different proportions during a resize.
    const double top = c.fovy * .5;
    const double right = top * width / height;
    rlSetMatrixProjection(MatrixOrtho(-right, right, -top, top, rlGetCullDistanceNear(), rlGetCullDistanceFar()));
    rlDisableBackfaceCulling();
    rlBegin(RL_QUADS);
    for (std::size_t i = 0; i < islands.size(); ++i) {
        const auto point = GetWorldToScreenEx(islands[i].center, c, width, height);
        if (visible(point, width, height, margin))
            island(islands[i], plots_.at(islands[i].project->root), i, i == selected, selected_agent,
                   child_arrivals_, time);
    }
    rlEnd();
    rlDrawRenderBatchActive();
    rlEnableBackfaceCulling();
    EndMode3D();
    EndTextureMode();

    const Rectangle source{0, 0, width_pixels, -height_pixels};
    DrawTexturePro(texture_.texture, source, viewport, {}, 0, WHITE);
    BeginScissorMode(static_cast<int>(viewport.x), static_cast<int>(viewport.y), width, height);
    const float arrival = static_cast<float>((time-arrival_time_) / .68);
    if (arrival >= 1) arriving_.clear();
    for (std::size_t i = 0; i < islands.size(); ++i) {
        const auto& tile = islands[i];
        if (tile.working && visible(GetWorldToScreenEx(tile.center,c,width,height),width,height,margin)) {
            const auto& cast=plots_.at(tile.project->root).cast();
            for (std::size_t slot=0;slot<cast.size();++slot) {
                if (tile.agents[slot]->status!=Status::working) continue;
                const auto& actor=cast[slot];
                auto above=Vector3Add(tile.center,actor.pose.position);
                above.y+=(1.86f+actor.pose.lift)*actor.pose.scale;
                const auto head=GetWorldToScreenEx(above,c,width,height);
                if (!visible(head,width,height,20)) continue;
                // Screen-space pixels keep the marker legible even in world view.
                const float u=std::clamp(std::round(height*actor.pose.scale*.041f/zoom_),1.f,3.f);
                ui::work_signal(head.x+viewport.x,head.y+viewport.y-4*u,u,
                                static_cast<float>(time)+actor.offset,tile.style==IslandStyle::neon);
            }
        }
        if (!arriving_.empty()) {
            for (std::size_t slot = 0; slot < tile.agents.size(); ++slot) {
                const auto& agent = *tile.agents[slot];
                if (arriving_ != agent.character_id) continue;
                const auto pose = agent_pose(tile, plots_.at(tile.project->root), slot);
                const auto at = GetWorldToScreenEx(pose.position, c, width, height);
                const Vector2 center{viewport.x+at.x, viewport.y+at.y};
                const float fade = 1-arrival;
                const float radius = (12+30*(1-fade*fade)) * std::clamp(height / (zoom_*40.f), .45f, 1.35f);
                const auto color = avatar_accent(agent.appearance);
                DrawEllipseLines(static_cast<int>(center.x), static_cast<int>(center.y), radius, .47f*radius,
                                 ColorAlpha(color, .85f*fade));
                for (int spark = 0; spark < 5; ++spark) {
                    const float angle = static_cast<float>(spark) * 1.256637f + arrival * .52f;
                    const Vector2 particle{center.x+std::cos(angle)*radius,
                                           center.y+std::sin(angle)*radius*.49f-14*arrival};
                    DrawCircleV(particle, 1.5f*fade, ColorAlpha(color, fade));
                }
                break;
            }
        }
        if (islands.size() == 1 || zoom_ < 18) continue;
        // Don't squeeze every label into the view when the camera is far out.
        if (zoom_ > 37 && i != selected && tile.working == 0) continue;
        const auto at = GetWorldToScreenEx({tile.center.x + 4.25f, -1.45f, tile.center.z + 4.25f},
                                          c, width, height);
        if (!visible(at, width, height, 0)) continue;
        constexpr float size = 21;
        const auto label = fit_label(font, tile.label, size, 188);
        const auto text = MeasureTextEx(font, label.c_str(), size, .2f);
        const Rectangle chip{viewport.x + at.x - (text.x + 40) * .5f, viewport.y + at.y-6, text.x + 40, 32};
        ui::plate(chip, ui::panel, i == selected ? ui::gold : ui::line);
        ui::gem(chip.x + 14, chip.y + 16, tile.working ? ui::green : ui::lilac);
        DrawTextEx(font, label.c_str(), {chip.x + 25, chip.y + 4}, size, .2f, ui::cream);
    }
    EndScissorMode();
}

}  // namespace agent_world
