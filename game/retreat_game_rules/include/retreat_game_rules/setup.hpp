// What the optional modules bring to the game (port of src/optional_module.rs). Each optional module lives in
// `optional/<module id>/` and only declares into `Setup`, then adds an `apply` step; `configure_game` runs the steps
// after every module has declared, so what one module says reaches another (modules never name each other).
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/sound.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::game_rules {

using ItemCounts = std::vector<std::pair<gameplay_api::ItemId, std::uint32_t>>;

// What one kind of pickup spot holds and how it looks and sounds (recorded in CLAUDE.md).
struct PickupSetting {
    // The map's name for the kind of spot.
    std::string kind;
    ItemCounts contents;
    float respawn_seconds = 0.0F;
    // sRGB 0-1.
    gameplay_api::Vec3 color;
    // Width, height and depth of the box, metres.
    gameplay_api::Vec3 size;
    std::optional<gameplay_api::SoundCue> sound;
};

struct Setup {
    // The ids of the optional modules that declared, in the order they were set up (the glue's order).
    std::vector<std::string> modules;
    // The game's items, in the order they are listed on screen.
    std::vector<gameplay_api::ItemDefinition> items;
    // What every new life carries.
    ItemCounts start;
    // Equipment that is found on the map; carried from the start when nothing places pickups.
    ItemCounts found;
    // What may lie at the map's pickup spots.
    std::vector<PickupSetting> pickups;
    // A selected module places pickups on the map.
    bool places_pickups = false;
    // Each inserts one optional module's configuration, from everything declared.
    std::vector<void (*)(engine_api::App&, const Setup&)> apply;
};

// The `Setup` resource of `app` (created on first use).
[[nodiscard]] Setup& setup_of(engine_api::App& app);

}  // namespace retreat::game_rules
