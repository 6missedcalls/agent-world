#pragma once

#include "companion.hpp"

#include <optional>
#include <string>

namespace agent_world {

class IslandPreferences;
class Typography;

struct PetLayout {
    Rectangle frame, close, area, footer, slider, back, forward, action, confirm;
    explicit PetLayout(Rectangle body);
    Rectangle tab(unsigned index) const;
    Rectangle skin(unsigned index) const;
    Rectangle effect(unsigned index) const;
};

// One selected project owns the entire interaction, including confirmation.
// Rebuilding the project list must never carry a confirmation into another island.
class PetCollection {
public:
    PetCollection() = default;
    PetCollection(const PetCollection&) = delete;
    PetCollection& operator=(const PetCollection&) = delete;
    ~PetCollection();

    enum Page { variants, growth, evolution, badges, prestige, page_count };
    bool active() const { return !root_.empty(); }
    void open(const std::string& root, Companion& pet, IslandPreferences& preferences);
    void close();
    void sync(const std::string& root, const Companion& pet, bool saved);
    void input(Rectangle body, Vector2 mouse, float wheel, bool pressed, bool escape,
               Companion& pet, IslandPreferences& preferences, bool down=false);
    void draw(Rectangle body, Vector2 mouse, const Typography& type, const Companion& pet,
              IslandStyle style, double now);
private:
    void previews(const Companion& pet, IslandStyle style, double now);
    void portrait(Rectangle bounds, unsigned slot, bool dim=false) const;
    std::string root_;
    Page page_ = variants;
    unsigned preview_ = 1;
    unsigned evolution_index_ = 0;
    std::optional<unsigned> confirming_;
    bool dragging_ = false;
    bool original_ = false;
    bool failed_ = false;
    RenderTexture2D atlas_{};
};

} // namespace agent_world
