// The game's gameplay state over the network: a real server and two clients in one process, with latency, jitter and
// loss (the engine's harness). The server decides; clients must end up with the same health, scores and phase, and
// predict the timers without further corrections. Ports the tests of src/net_play_tests.rs.
//
// Speed (task Q4b): a test takes at most 0.1 s and a tick of a client costs about 1.4 ms in a debug build, so every
// test runs a few dozen ticks on a short clean link, with the game's times shortened by `game_app` (respawn, spawn
// protection, match length, rifle interval) and every wait bounded and ended by the state it waits for. The rules are
// the same at any length. What no longer has a test is in CLAUDE.md, "Rules without a fast test".
#include "net_play.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <set>
#include <string>
#include <vector>

#include "retreat_engine_api/analog_input.hpp"
#include "retreat_engine_api/lag_compensation.hpp"
#include "retreat_engine_api/net_view.hpp"
#include "retreat_engine_api/physics_queries.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/kill_log.hpp"
#include "retreat_gameplay_api/match_state.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_module_character_movement/module.hpp"
#include "retreat_module_health/config.hpp"

namespace retreat::game_rules::testing {
namespace {

using modules_character_movement::advance_axis;
using modules_character_movement::strafe_axis;

float distance(const Vec3& from, const Vec3& to) {
    const float dx = from.x - to.x;
    const float dy = from.y - to.y;
    const float dz = from.z - to.z;
    return std::sqrt((dx * dx) + (dy * dy) + (dz * dz));
}

gameplay_api::KillLog kill_log(api::App& app) {
    std::vector<gameplay_api::KillLog> logs;
    app.world().for_each_named_in_name_order<const gameplay_api::KillLog>(
        [&](api::Entity /*entity*/, const gameplay_api::KillLog& log) { logs.push_back(log); });
    EXPECT_EQ(logs.size(), 1U) << "one match";
    return logs.empty() ? gameplay_api::KillLog{} : logs.front();
}

bool finished(api::App& app) {
    bool is_finished = false;
    app.world().for_each_named_in_name_order<const gameplay_api::MatchState>(
        [&](api::Entity /*entity*/, const gameplay_api::MatchState& state) {
            is_finished = state.phase.kind == gameplay_api::MatchPhase::Kind::Finished;
        });
    return is_finished;
}

// Runs until `done` holds, at most `most` ticks; fails the test when it never does.
template <class Done>
void run_until(Game& game, std::uint64_t most, const char* what, Done done) {
    for (std::uint64_t tick = 0; tick < most && !done(); ++tick) {
        game.run(1);
    }
    EXPECT_TRUE(done()) << what << " did not happen in " << most << " ticks";
}

TEST(NetPlay, clients_follow_damage_death_score_and_respawn) {
    Game game(quick_link, 2, 1);
    game.on_server("health.add_dummy 11");
    game.on_server("health.add_dummy 12");
    run_until(game, 20, "the dummies reach the client", [&] { return players_with_health(game.client(0)) == 3; });
    game.run(5);  // their spawn protection
    game.on_server("health.damage 11 60 12");
    game.run(4);
    EXPECT_EQ(health(game.server(), 0), 100U);
    EXPECT_EQ(health(game.server(), 11), 40U);
    EXPECT_EQ(health(game.server(), 12), 100U);
    // Player 0 and the two dummies, and no other.
    EXPECT_EQ(players_with_health(game.server()), 3U);
    game.assert_clients_agree("after damage");

    game.on_server("health.damage 11 60 12");
    game.run(4);
    game.on_server("assert.health_dead 11");
    game.on_server("assert.match_score 12 1");
    game.assert_clients_agree("after the death");

    // The respawn is a timer every machine runs itself.
    run_until(game, 40, "the respawn", [&] { return health(game.server(), 11) == 100; });
    game.run(4);
    game.assert_clients_agree("after the respawn");
}

TEST(NetPlay, a_match_ends_with_its_winner_and_restarts_by_itself_on_every_machine) {
    Game game(quick_link, 2, 1);
    game.on_server("health.add_dummy 11");
    run_until(game, 20, "the dummy reaches the client", [&] { return players_with_health(game.client(0)) == 2; });
    game.run(6);  // its spawn protection
    game.on_server("health.damage 11 100 0");
    game.run(4);
    game.on_server("match.set_clock 0.05");
    run_until(game, 30, "the end", [&] { return finished(game.client(0)) && finished(game.server()); });
    game.on_server("assert.match_winner 0");
    game.on_client(0, "assert.match_winner 0");
    game.assert_clients_agree("at the end");
    const gameplay_api::KillLog log = kill_log(game.server());
    EXPECT_EQ(log.entries().size(), 1U);
    EXPECT_TRUE(kill_log(game.client(0)) == log);
    // The pause ends by itself.
    run_until(game, 40, "the restart", [&] { return !finished(game.server()) && !finished(game.client(0)); });
    game.on_server("assert.match_running");
    game.on_server("assert.match_score 0 0");
    game.assert_clients_agree("after the restart");
    EXPECT_TRUE(kill_log(game.client(0)).entries().empty());
}

TEST(NetPlay, predicted_timers_need_no_corrections) {
    Game game(quick_link, 2, 1);
    game.on_server("health.add_dummy 11");
    // Only what a client can predict may happen: modules switch off what is the server's to say.
    for (const ModuleTest& module : module_tests()) {
        if (module.quiet != nullptr) {
            module.quiet(game.server());
        }
    }
    run_until(game, 20, "the dummy reaches the client", [&] { return players_with_health(game.client(0)) == 2; });
    game.on_server("health.kill 11");
    game.run(4);
    // From here on nothing happens that a client cannot predict: the respawn, the new protection and the match clock.
    const std::uint64_t before = game.harness.client(0).stats().corrections;
    run_until(game, 40, "the respawn", [&] { return health(game.server(), 11) == 100; });
    game.run(6);
    EXPECT_EQ(game.harness.client(0).stats().corrections, before);
    game.assert_clients_agree("after predicting");
}

TEST(NetPlay, characters_walk_and_every_machine_agrees) {
    Game game(quick_link, 2, 1);
    const Vec3 start = character(game.server(), 0).feet;
    game.hold_axis(0, advance_axis, 1.0F);
    game.run(24);
    game.hold_axis(0, advance_axis, 0.0F);
    // Standing still, every machine sees the same character.
    run_until(game, 30, "the client agrees",
              [&] { return distance(character(game.client(0), 0).feet, character(game.server(), 0).feet) < 0.05F; });
    const Character truth = character(game.server(), 0);
    EXPECT_GT(distance(truth.feet, start), 1.5F) << "walked";
    const Character seen = character(game.client(0), 0);
    EXPECT_LT(distance(seen.feet, truth.feet), 0.05F);
    EXPECT_TRUE(seen.state == truth.state);
    EXPECT_TRUE(seen.look == truth.look);
    EXPECT_EQ(game.harness.server().stats().refusals(), 0U);
}

TEST(NetPlay, a_players_own_movement_is_predicted_before_the_server_answers) {
    Game game({.latency_ticks = 6, .jitter_ticks = 0, .loss = 0.0F}, 2, 1);
    const Vec3 start = character(game.client(0), 0).feet;
    game.hold_axis(0, advance_axis, 1.0F);
    // Less than one trip to the server.
    game.run(5);
    const Vec3 mine = character(game.client(0), 0).feet;
    const Vec3 server = character(game.server(), 0).feet;
    EXPECT_GT(distance(mine, start), 0.1F) << "predicted";
    EXPECT_GT(distance(mine, start), distance(server, start)) << "ahead of the server";
}

TEST(NetPlay, walking_alone_on_a_good_link_needs_no_corrections) {
    Game game(quick_link, 2, 1);
    const std::uint64_t before = game.harness.client(0).stats().corrections;
    game.hold_axis(0, advance_axis, 1.0F);
    game.run(20);
    game.hold_axis(0, advance_axis, 0.0F);
    game.run(10);
    EXPECT_EQ(game.harness.client(0).stats().corrections, before);
}

TEST(NetPlay, a_dead_character_respawns_at_a_spawn_point_on_every_machine) {
    Game game(quick_link, 2, 1);
    const auto spawns = game.server().world().resource<const gameplay_api::SpawnPoints>().points;
    // Away from every spawn point, standing still.
    const Vec3 away{10.0F, 0.0F, 10.0F};
    game.on_server("physics.teleport player_0 10 0.6 10");
    run_until(game, 30, "standing at the new place", [&] {
        return distance(character(game.client(0), 0).feet, character(game.server(), 0).feet) < 0.05F &&
               distance(character(game.server(), 0).feet, away) < 0.5F;
    });
    game.on_server("health.kill 0");
    run_until(game, 40, "the respawn", [&] { return health(game.server(), 0) == 100; });
    // The body is put at a spawn point and settles on the ground.
    run_until(game, 40, "the new place", [&] {
        const Vec3 feet = character(game.server(), 0).feet;
        return character(game.server(), 0).state.grounded &&
               std::ranges::any_of(spawns, [&](const auto& spawn) { return distance(spawn.feet, feet) < 0.1F; }) &&
               distance(character(game.client(0), 0).feet, feet) < 0.05F;
    });
    const Character back = character(game.server(), 0);
    EXPECT_GT(distance(back.feet, away), 5.0F) << "it was moved";
    EXPECT_TRUE(std::ranges::any_of(spawns, [&](const gameplay_api::SpawnPoint& spawn) {
        return distance(spawn.feet, back.feet) < 0.1F;
    })) << "not a spawn point";
    EXPECT_LT(distance(character(game.client(0), 0).feet, back.feet), 0.05F);
}

TEST(NetPlay, a_shot_clearly_above_a_fox_misses) {
    Game game(quick_link, 2, 2);
    game.face_off();
    api::App& app = game.server();
    const auto own = entity_named(app, "player_1");
    const auto target = entity_named(app, "player_0");
    const auto hits_at = [&](float height) {
        const api::RayCast cast{.origin = {shooter_feet.x, shooter_feet.y + height, shooter_feet.z},
                                .direction = {0.0F, 0.0F, -1.0F},
                                .max_distance = 20.0F,
                                .exclude = {own}};
        const auto hit = api::cast_ray(app.world(), cast);
        return hit && hit->entity == target;
    };
    EXPECT_TRUE(hits_at(1.0F));
    EXPECT_FALSE(hits_at(1.35F));
}

}  // namespace
}  // namespace retreat::game_rules::testing
