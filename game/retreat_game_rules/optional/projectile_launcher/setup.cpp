// Optional module `projectile_launcher`: the rockets. Requires nothing. Its items count only in a game with an
// inventory, its pickups only in a game that places them.
#include "optional/projectile_launcher/setup.hpp"

#include "retreat_game_rules/game.hpp"
#include "retreat_game_rules/setup.hpp"
#include "retreat_module_projectile_launcher/config.hpp"

namespace retreat::game_rules {
namespace {

// The rockets' numbers (recorded in CLAUDE.md): a direct hit and one rifle shot kill.
void apply(engine_api::App& app, const Setup& /*setup*/) {
    app.insert_resource(modules_projectile_launcher::LauncherConfig{
        .damage = 80,
        .edge_damage = 20,
        .blast_radius = 3.0F,
        .self_damage_percent = 50,
        .speed = 25.0F,
        .rocket_radius = 0.15F,
        .lifetime_seconds = 4.0F,
        .fire_interval_seconds = 0.9F,
        .magazine = 4,
        .reload_seconds = 2.0F,
        .aim_range = 100.0F,
        .launch_sound = sound("rocket_launch", 0.45F),
        .explosion_sound = sound("explosion", 0.65F),
        .reload_sound = sound("rifle_reload", 0.35F),
    });
}

}  // namespace

// The launcher and its rockets as items: found on the map, or carried from the start when the game places no pickups.
void setup_projectile_launcher(engine_api::App& app) {
    using gameplay_api::ItemKind;
    const gameplay_api::ItemId rockets{.value = "rockets"};
    const gameplay_api::ItemId launcher{.value = "launcher"};
    Setup& setup = setup_of(app);
    setup.modules.emplace_back("projectile_launcher");
    setup.items.push_back(
        {.id = rockets, .name = "Rockets", .kind = ItemKind::ammo(gameplay_api::WeaponKind::Launcher), .max_count = 8});
    setup.items.push_back({.id = launcher,
                           .name = "Rocket launcher",
                           .kind = ItemKind::weapon_of(gameplay_api::WeaponKind::Launcher),
                           .max_count = 1});
    setup.found.emplace_back(launcher, 1);
    setup.found.emplace_back(rockets, 8);
    setup.pickups.push_back({.kind = "rockets",
                             .contents = {{rockets, 4}},
                             .respawn_seconds = 20.0F,
                             .color = {1.0F, 0.4F, 0.05F},
                             .size = {0.65F, 0.22F, 0.22F},
                             .sound = sound("pickup_ammo", 0.35F)});
    setup.pickups.push_back({.kind = "launcher",
                             .contents = {{launcher, 1}, {rockets, 4}},
                             .respawn_seconds = 30.0F,
                             .color = {0.75F, 0.2F, 1.0F},
                             .size = {1.1F, 0.28F, 0.28F},
                             .sound = sound("pickup_weapon", 0.45F)});
    setup.apply.push_back(&apply);
}

}  // namespace retreat::game_rules
