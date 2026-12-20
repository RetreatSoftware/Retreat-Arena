// What `inventory` adds to the checks (port of src/modules/inventory/tests.rs).
//
// Speed (task Q4b): one client (player 0), a short clean link and the rifle's reload shortened by `game_app`; the
// lossy-link versions of these flows are not tests any more (CLAUDE.md, "Rules without a fast test").
#include <gtest/gtest.h>

#include "net_play.hpp"
#include "retreat_game_rules/game.hpp"
#include "retreat_module_inventory/config.hpp"

namespace retreat::game_rules::testing {
namespace {

// A test only changes `quiet`: a respawned dummy picking up its own kit is the server's to say; nothing here.
// NOLINTNEXTLINE(bugprone-throwing-static-initialization): test registration; a failed allocation ends the run anyway
const RegisterModuleTest registered{{.module = "inventory", .quiet = nullptr}};

// Runs until `done` holds, at most `most` ticks.
template <class Done>
bool run_until_done(Game& game, std::uint64_t most, Done done) {
    for (std::uint64_t tick = 0; tick < most && !done(); ++tick) {
        game.run(1);
    }
    return done();
}

TEST(Inventory, its_sound_is_in_the_assets) {
    engine_netcore::NetHarness harness({}, 0, &game_app);
    const auto& config = harness.server_app().world().resource<const modules_inventory::InventoryConfig>();
    ASSERT_TRUE(config.use_sound.has_value());
    expect_asset(config.use_sound.value_or(gameplay_api::SoundCue{}).path);
}

TEST(Inventory, the_reserve_pays_for_a_reload_on_every_machine) {
    Game game(quick_link, 2, 1);
    // Two shots into the sky, then a reload: the reserve pays.
    for (const char* line : {"rifle.fire 0 1.2", "rifle.fire 0 1.2"}) {
        game.input(0, line);
        game.run(3);
    }
    ASSERT_TRUE(run_until_done(game, 20,
                               [&] { return carried(game.server(), 0, gameplay_api::WeaponKind::Rifle).ammo == 28; }));
    game.input(0, "rifle.reload");
    ASSERT_TRUE(run_until_done(game, 20,
                               [&] { return carried(game.server(), 0, gameplay_api::WeaponKind::Rifle).ammo == 30; }));
    game.run(3);
    for (api::App* app : game.machines()) {
        EXPECT_EQ(items_of(*app, 0, "rifle_ammo"), 58U) << "two rounds left the reserve";
    }
    game.assert_clients_agree("after the reload");
}

TEST(Inventory, a_health_kit_heals_at_once_on_its_own_machine_then_everywhere_and_a_death_resets_the_loadout) {
    Game game(quick_link, 2, 1);
    // A respawned player picking up its own drop is the server's to say.
    for (const ModuleTest& module : module_tests()) {
        if (module.quiet != nullptr) {
            module.quiet(game.server());
        }
    }
    game.run(6);  // spawn protection
    game.on_server("health.damage 0 70 1");
    ASSERT_TRUE(run_until_done(game, 10, [&] { return health(game.client(0), 0) == 30; }));
    game.input(0, "inventory.use health_kit");
    game.run(1);
    EXPECT_EQ(health(game.client(0), 0), 80U) << "predicted";
    EXPECT_EQ(health(game.server(), 0), 30U) << "not there yet";
    ASSERT_TRUE(run_until_done(game, 10, [&] { return health(game.server(), 0) == 80; }));
    game.run(3);
    for (api::App* app : game.machines()) {
        EXPECT_EQ(items_of(*app, 0, "health_kit"), 0U);
    }
    game.assert_clients_agree("after the kit");
    // A death empties it, the new life starts with the loadout.
    game.on_server("health.kill 0");
    ASSERT_TRUE(run_until_done(game, 10, [&] { return items_of(game.client(0), 0, "rifle_ammo") == 0; }));
    ASSERT_TRUE(run_until_done(game, 40, [&] { return health(game.server(), 0) == 100; }));
    game.run(3);
    for (api::App* app : game.machines()) {
        EXPECT_EQ(items_of(*app, 0, "rifle_ammo"), 60U);
        EXPECT_EQ(items_of(*app, 0, "health_kit"), 1U);
    }
    EXPECT_EQ(game.harness.server().stats().refusals(), 0U);
}

}  // namespace
}  // namespace retreat::game_rules::testing
