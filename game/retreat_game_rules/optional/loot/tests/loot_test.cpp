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

// Puts player 1 on the first spot of `kind` and checks the pickup was taken.
void walk_onto(Game& game, std::string_view kind) {
    const auto& spots = game.server().world().resource<const gameplay_api::PickupSpots>().spots;
    const auto spot = std::ranges::find(spots, kind, &gameplay_api::PickupSpot::kind);
    ASSERT_NE(spot, spots.end()) << "the map has no spot of kind " << kind;
    const std::string name = spot->name;
    game.on_server(std::format("physics.teleport player_1 {} {} {}", spot->feet.x, spot->feet.y + 0.6F, spot->feet.z));
    game.run(100);
    game.on_server(std::format("assert.loot_available {} false", name));
}

// Whether `setting` holds every piece of the equipment found on the map.
bool holds_all(const PickupSetting& setting, const Setup& setup) {
    return std::ranges::all_of(setup.found, [&](const auto& found) {
        return std::ranges::any_of(setting.contents, [&](const auto& content) { return content.first == found.first; });
    });
}

// Player 1 takes what its victim dropped, a health kit, and all equipment found on the map.
MatchPart full_match(Game& game) {
    game.on_server("assert.loot_drops 1");
    game.on_server(std::format("physics.teleport player_1 {} 0.6 {}", target_feet.x, target_feet.z));
    game.run(40);
    game.on_server("assert.loot_drops 0");
    game.client(1).run_schedule(api::Schedule::Update);
    game.on_client(1, "assert.hud_shown hud_pickup0 true");
    walk_onto(game, "health");
    const game_rules::Setup setup = game.server().world().resource<const game_rules::Setup>();
    // The spot that holds all of the equipment, when some module declared any.
    for (const PickupSetting& setting : setup.pickups) {
        if (!setup.found.empty() && holds_all(setting, setup)) {
            walk_onto(game, setting.kind);
            for (const auto& [item, count] : setting.contents) {
                game.on_server(std::format("assert.inventory 1 {} {}", item.value, count));
            }
            break;
        }
    }
    return {.kills = 0, .sounds = {"loot/1/"}};
}

// A respawned dummy picking up its own drop is the server's to say.
void quiet(api::App& server) {
    server.world().resource<modules_loot::LootConfig>().drop_seconds = 0.0F;
}

// NOLINTNEXTLINE(bugprone-throwing-static-initialization): test registration; a failed allocation ends the run anyway
const RegisterModuleTest registered{{.module = "loot", .full_match = &full_match, .quiet = &quiet}};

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

TEST(Loot, pickups_and_death_drops_agree_on_every_machine_over_a_lossy_link) {
    Game game({.latency_ticks = 8, .jitter_ticks = 2, .loss = 0.08F});
    game.face_off();
    game.on_server("physics.teleport player_1 20 0.6 6");
    game.run(100);
    for (std::size_t client = 0; client < 2; ++client) {
        game.on_client(client, "assert.loot_available health_east false");
        game.on_client(client, "assert.loot_available ammo_northwest true");
    }
    for (api::App* app : game.machines()) {
        EXPECT_EQ(items_of(*app, 1, "health_kit"), 2U) << "taken once";
    }
    // It comes back after fifteen seconds, and is not taken by a player that is full.
    game.on_server("inventory.grant 1 health_kit 1");
    game.run(15ULL * 64);
    for (std::size_t client = 0; client < 2; ++client) {
        game.on_client(client, "assert.loot_available health_east true");
    }
    // A death leaves a drop everyone sees; the other player takes it.
    game.on_server("health.kill 1");
    game.run(60);
    for (std::size_t client = 0; client < 2; ++client) {
        game.on_client(client, "assert.loot_drops 1");
    }
    game.on_server("physics.teleport player_0 20 0.6 6");
    game.run(100);
    for (api::App* app : game.machines()) {
        EXPECT_EQ(items_of(*app, 0, "health_kit"), 3U);
        EXPECT_EQ(items_of(*app, 0, "rifle_ammo"), 120U);
    }
    // What did not fit (two kits) still lies there, until the new match.
    for (std::size_t client = 0; client < 2; ++client) {
        game.on_client(client, "assert.loot_drops 1");
    }
    game.on_server("match.restart");
    game.run(100);
    for (std::size_t client = 0; client < 2; ++client) {
        game.on_client(client, "assert.loot_drops 0");
    }
    game.assert_clients_agree("after the restart");
    EXPECT_EQ(game.harness.server().stats().refusals(), 0U);
}

}  // namespace
}  // namespace retreat::game_rules::testing
