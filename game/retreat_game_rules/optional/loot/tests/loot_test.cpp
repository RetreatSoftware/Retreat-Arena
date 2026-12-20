// What `loot` adds to the checks (port of src/modules/loot/tests.rs).
#include <gtest/gtest.h>

#include <algorithm>
#include <format>

#include "net_play.hpp"
#include "retreat_game_rules/setup.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_module_arena/module.hpp"
#include "retreat_module_loot/config.hpp"

namespace retreat::game_rules::testing {
namespace {

// A respawned dummy picking up its own drop is the server's to say.
void quiet(api::App& server) {
    server.world().resource<modules_loot::LootConfig>().drop_seconds = 0.0F;
}

// NOLINTNEXTLINE(bugprone-throwing-static-initialization): test registration; a failed allocation ends the run anyway
const RegisterModuleTest registered{{.module = "loot", .quiet = &quiet}};

TEST(Loot, every_declared_pickup_has_a_spot_on_the_map_and_its_sounds) {
    engine_netcore::NetHarness harness({}, 0, &game_app);
    const auto& config = harness.server_app().world().resource<const modules_loot::LootConfig>();
    const auto spots = modules_arena::graybox_map().pickup_spots;
    for (const auto& kind : config.kinds) {
        EXPECT_TRUE(std::ranges::any_of(spots, [&](const auto& spot) { return spot.kind == kind.kind; }))
            << "no spot holds " << kind.kind;
        ASSERT_TRUE(kind.sound.has_value()) << kind.kind;
        expect_asset(kind.sound.value_or(gameplay_api::SoundCue{}).path);
    }
    ASSERT_TRUE(config.drop_sound.has_value());
    expect_asset(config.drop_sound.value_or(gameplay_api::SoundCue{}).path);
}

// Speed (task Q4b): one client (player 0), a short clean link, a short respawn of the pickup. What the lossy-link
// version also proved (the other player taking a death drop, the drops ending with a new match) is in CLAUDE.md, "Rules
// without a fast test".
TEST(Loot, a_pickup_is_taken_once_and_comes_back_and_a_death_leaves_a_drop_on_every_machine) {
    Game game(quick_link, 2, 1);
    for (api::App* app : game.machines()) {
        for (auto& kind : app->world().resource<modules_loot::LootConfig>().kinds) {
            kind.respawn_seconds = 0.15F;
        }
    }
    game.on_server("physics.teleport player_0 20 0.6 6");
    game.run(6);
    game.on_client(0, "assert.loot_available ammo_northwest true");
    for (api::App* app : game.machines()) {
        EXPECT_EQ(items_of(*app, 0, "health_kit"), 2U) << "taken once";
    }
    game.on_client(0, "assert.loot_available health_east false");
    // It comes back, and is not taken by a player that is full.
    game.on_server("inventory.grant 0 health_kit 1");
    for (int tick = 0; tick < 30; ++tick) {
        game.run(1);
        if (api::run_command_line(game.client(0).world(), "assert.loot_available health_east true").has_value()) {
            break;
        }
    }
    game.on_client(0, "assert.loot_available health_east true");
    for (api::App* app : game.machines()) {
        EXPECT_EQ(items_of(*app, 0, "health_kit"), 3U) << "a full player takes nothing";
    }
    // A death leaves a drop everyone sees.
    game.on_server("physics.teleport player_0 0 0.6 0");
    game.run(3);
    game.on_server("health.kill 0");
    for (int tick = 0; tick < 20; ++tick) {
        game.run(1);
        if (api::run_command_line(game.client(0).world(), "assert.loot_drops 1").has_value()) {
            break;
        }
    }
    game.on_client(0, "assert.loot_drops 1");
    game.assert_clients_agree("after the death");
    EXPECT_EQ(game.harness.server().stats().refusals(), 0U);
}

}  // namespace
}  // namespace retreat::game_rules::testing
