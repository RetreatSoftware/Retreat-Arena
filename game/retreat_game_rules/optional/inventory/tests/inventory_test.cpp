// What `inventory` adds to the checks (port of src/modules/inventory/tests.rs).
#include <gtest/gtest.h>

#include "net_play.hpp"
#include "retreat_game_rules/game.hpp"
#include "retreat_module_inventory/config.hpp"

namespace retreat::game_rules::testing {
namespace {

// Player 1, wounded, uses the kit it started with.
MatchPart full_match(Game& game) {
    game.on_server("health.damage 1 60 0");
    game.run(60);
    // The input may be lost on the way: sent again until it arrived.
    for (int attempt = 0; attempt < 5; ++attempt) {
        if (health(game.server(), 1) == 40) {
            game.input(1, "inventory.use health_kit");
            game.run(61);
        }
    }
    game.on_server("assert.health 1 90");
    game.on_server("assert.inventory 1 health_kit 0");
    return {.kills = 0, .sounds = {"item/1/1"}};
}

// NOLINTNEXTLINE(bugprone-throwing-static-initialization): test registration; a failed allocation ends the run anyway
const RegisterModuleTest registered{{.module = "inventory", .full_match = &full_match, .quiet = nullptr}};

TEST(Inventory, its_sound_is_in_the_assets) {
    engine_netcore::NetHarness harness({}, 0, &game_app);
    const auto& config = harness.server_app().world().resource<const modules_inventory::InventoryConfig>();
    ASSERT_TRUE(config.use_sound.has_value());
    expect_asset(config.use_sound.value_or(gameplay_api::SoundCue{}).path);
}

TEST(Inventory, reserves_and_health_kits_agree_on_every_machine_over_a_lossy_link) {
    Game game({.latency_ticks = 8, .jitter_ticks = 2, .loss = 0.08F});
    game.face_off();
    // Client 1 shoots into the sky twice and reloads: the reserve pays.
    for (const char* line : {"rifle.fire 0 1.2", "rifle.fire 0 1.2", "rifle.reload"}) {
        game.input(1, line);
        game.run(21);
    }
    game.run(150);
    const std::uint32_t fired = 60 - items_of(game.server(), 1, "rifle_ammo");
    EXPECT_GE(fired, 1U);
    EXPECT_LE(fired, 2U) << fired << " rounds left the reserve";
    EXPECT_EQ(carried(game.server(), 1, gameplay_api::WeaponKind::Rifle).ammo, 30U);
    // Wounded, it uses its kit: at once on its own machine, then everywhere.
    game.on_server("health.damage 1 70 0");
    game.run(40);
    // The input may be lost on the way: then the prediction is taken back and it is sent again.
    int attempts = 0;
    while (health(game.server(), 1) == 30) {
        ASSERT_LE(++attempts, 5) << "no use of the kit ever arrived";
        game.input(1, "inventory.use health_kit");
        game.run(3);
        EXPECT_EQ(health(game.client(1), 1), 80U) << "predicted";
        EXPECT_EQ(health(game.server(), 1), 30U) << "not there yet";
        game.run(100);
    }
    EXPECT_EQ(health(game.server(), 1), 80U);
    for (api::App* app : game.machines()) {
        EXPECT_EQ(items_of(*app, 1, "health_kit"), 0U);
        EXPECT_EQ(items_of(*app, 1, "rifle_ammo"), 60 - fired);
        EXPECT_EQ(items_of(*app, 0, "health_kit"), 1U);
    }
    game.assert_clients_agree("after the kit");
    // A death empties it, the new life starts with the loadout.
    game.on_server("health.kill 1");
    game.run(40);
    for (std::size_t index = 0; index < 2; ++index) {
        EXPECT_EQ(items_of(game.client(index), 1, "rifle_ammo"), 0U);
    }
    game.run(250);
    for (api::App* app : game.machines()) {
        EXPECT_EQ(items_of(*app, 1, "rifle_ammo"), 60U);
        EXPECT_EQ(items_of(*app, 1, "health_kit"), 1U);
    }
    EXPECT_EQ(game.harness.server().stats().refusals(), 0U);
}

}  // namespace
}  // namespace retreat::game_rules::testing
