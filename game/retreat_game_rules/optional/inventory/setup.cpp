// Optional module `inventory`: reserve ammunition and health kits. Requires nothing.
#include "optional/inventory/setup.hpp"

#include <cstdint>

#include "retreat_game_rules/game.hpp"
#include "retreat_game_rules/setup.hpp"
#include "retreat_module_inventory/config.hpp"

namespace retreat::game_rules {
namespace {

// What every new life starts with, and what using a kit sounds like.
void apply(engine_api::App& app, const Setup& setup) {
    ItemCounts loadout = setup.start;
    if (!setup.places_pickups) {
        loadout.insert(loadout.end(), setup.found.begin(), setup.found.end());
    }
    app.insert_resource(modules_inventory::InventoryConfig{
        // One slot per item the game has: nothing is ever turned away for lack of room.
        .slots = static_cast<std::uint32_t>(setup.items.size()),
        .loadout = loadout,
        .use_sound = sound("heal", 0.35F),
    });
}

}  // namespace

// The reserve ammunition and the health kit (recorded in CLAUDE.md). Item ids are stable: commands, scripts and one
// day saved games name them.
void setup_inventory(engine_api::App& app) {
    using gameplay_api::ItemKind;
    Setup& setup = setup_of(app);
    setup.modules.emplace_back("inventory");
    setup.items.push_back({.id = {.value = "rifle_ammo"},
                           .name = "Rifle rounds",
                           .kind = ItemKind::ammo(gameplay_api::WeaponKind::Rifle),
                           .max_count = 120});
    setup.items.push_back(
        {.id = {.value = "health_kit"}, .name = "Health kit", .kind = ItemKind::heal(50), .max_count = 3});
    setup.start.push_back({{.value = "rifle_ammo"}, 60});
    setup.start.push_back({{.value = "health_kit"}, 1});
    setup.apply.push_back(&apply);
}

}  // namespace retreat::game_rules
