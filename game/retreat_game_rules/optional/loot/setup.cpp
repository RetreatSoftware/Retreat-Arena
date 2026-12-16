// Optional module `loot`: map pickups and what the dead drop. Requires `inventory`.
#include "optional/loot/setup.hpp"

#include <utility>

#include "retreat_game_rules/game.hpp"
#include "retreat_game_rules/setup.hpp"
#include "retreat_module_loot/config.hpp"

namespace retreat::game_rules {
namespace {

// What lies at the map's pickup spots and what the dead leave (recorded in CLAUDE.md). A spot of a kind nothing
// declared stays empty.
void apply(engine_api::App& app, const Setup& setup) {
    modules_loot::LootConfig config;
    for (const PickupSetting& setting : setup.pickups) {
        config.kinds.push_back({.kind = setting.kind,
                                .contents = setting.contents,
                                .respawn_seconds = setting.respawn_seconds,
                                .look = {.color = setting.color, .size = setting.size},
                                .sound = setting.sound});
    }
    config.reach = 0.9F;
    config.drop_seconds = 20.0F;
    config.drop_look = {.color = {0.95F, 0.95F, 0.95F}, .size = {0.3F, 0.3F, 0.3F}};
    config.drop_sound = sound("pickup_ammo", 0.3F);
    app.insert_resource(std::move(config));
}

}  // namespace

// Health and rifle rounds; other modules declare what else may be found.
void setup_loot(engine_api::App& app) {
    Setup& setup = setup_of(app);
    setup.modules.emplace_back("loot");
    setup.places_pickups = true;
    setup.pickups.push_back({.kind = "health",
                             .contents = {{{.value = "health_kit"}, 1}},
                             .respawn_seconds = 15.0F,
                             .color = {0.1F, 0.9F, 0.2F},
                             .size = {0.45F, 0.45F, 0.45F},
                             .sound = sound("pickup_health", 0.35F)});
    setup.pickups.push_back({.kind = "ammo",
                             .contents = {{{.value = "rifle_ammo"}, 30}},
                             .respawn_seconds = 15.0F,
                             .color = {1.0F, 0.85F, 0.1F},
                             .size = {0.55F, 0.25F, 0.4F},
                             .sound = sound("pickup_ammo", 0.35F)});
    setup.apply.push_back(&apply);
}

}  // namespace retreat::game_rules
