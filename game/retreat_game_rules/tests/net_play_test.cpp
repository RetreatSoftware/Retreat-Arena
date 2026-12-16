// The game's gameplay state over the network: a real server and two clients in one process, with latency, jitter and
// loss (the engine's harness). The server decides; clients must end up with the same health, scores and phase, and
// predict the timers without further corrections. Ports the tests of src/net_play_tests.rs.
//
// `ArenaPreset.FullMatch` is the arena preset check (decided 2026-11-26): a whole match of the game's own length over a
// lossy link, to the next match; each optional module adds its part (optional/<id>/tests/).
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

std::vector<std::uint64_t> corrections(Game& game) {
    return {game.harness.client(0).stats().corrections, game.harness.client(1).stats().corrections};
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

// The ids of every sound a machine asked for, with the ticks' repeats folded together.
std::set<std::string> sounds_asked(api::App& app) {
    std::set<std::string> ids;
    for (const api::SoundEvent& event : app.world().resource<const api::SoundEvents>().requests) {
        ids.insert(event.id);
    }
    return ids;
}

// Client 0 walks forward, turns with the mouse, jumps and dashes; client 1 strafes.
void walk_around(Game& game) {
    game.hold_axis(0, advance_axis, 1.0F);
    game.hold_axis(1, strafe_axis, 1.0F);
    game.run(40);
    game.client(0).world().resource<api::AnalogInput>().add_look({-150.0F, 20.0F});
    game.run(20);
    game.press(0, api::InputKey::Space, true);
    game.run(10);
    game.press(0, api::InputKey::Space, false);
    game.run(60);
    game.press(0, api::InputKey::ControlLeft, true);
    game.run(20);
    game.press(0, api::InputKey::ControlLeft, false);
    game.hold_axis(0, advance_axis, 0.0F);
    game.hold_axis(1, strafe_axis, 0.0F);
    game.run(200);
}

Vec3 eye(api::App& app, std::uint32_t player) {
    const Vec3 feet = character(app, player).feet;
    return {feet.x, feet.y + app.world().resource<const gameplay_api::CharacterSize>().eye_height, feet.z};
}

api::RayCast shot(api::App& app, const gameplay_api::LookAngles& look) {
    return {.origin = eye(app, 1),
            .direction = gameplay_api::view_direction(look),
            .max_distance = 100.0F,
            .exclude = {entity_named(app, "player_1")}};
}

// The yaw (level shots) at which client 1 sees the target at `view_tick`: the middle of the directions that hit it.
gameplay_api::LookAngles aim_at_what_client_1_sees(Game& game, double view_tick) {
    api::App& app = game.client(1);
    const auto target = entity_named(app, "player_0");
    const float pitch = -0.08F;
    std::vector<float> hits;
    for (int step = -900; step <= 900; ++step) {
        const float yaw = static_cast<float>(step) * 0.001F;
        const auto hit = api::cast_ray_at(app.world(), shot(app, {.yaw = yaw, .pitch = pitch}), view_tick);
        if (hit && hit->entity == target) {
            hits.push_back(yaw);
        }
    }
    EXPECT_FALSE(hits.empty()) << "client 1 does not see the target";
    return {.yaw = hits.empty() ? 0.0F : hits[hits.size() / 2], .pitch = pitch};
}

bool server_hits_now(Game& game, const gameplay_api::LookAngles& look) {
    api::App& app = game.server();
    const auto hit = api::cast_ray(app.world(), shot(app, look));
    return hit && hit->entity == entity_named(app, "player_0");
}

// The HUD is drawn once per frame: the harness steps ticks only.
void draw_hud(Game& game, std::size_t client) {
    game.client(client).run_schedule(api::Schedule::Update);
}

TEST(NetPlay, clients_follow_damage_death_respawn_score_and_restart) {
    Game game;
    game.on_server("health.add_dummy 11");
    game.on_server("health.add_dummy 12");
    game.run(100);
    game.on_server("health.damage 11 60 12");
    game.run(60);
    EXPECT_EQ(health(game.server(), 0), 100U);
    EXPECT_EQ(health(game.server(), 1), 100U);
    EXPECT_EQ(health(game.server(), 11), 40U);
    EXPECT_EQ(health(game.server(), 12), 100U);
    // Those four and no other.
    EXPECT_EQ(players_with_health(game.server()), 4U);
    game.assert_clients_agree("after damage");

    game.on_server("health.damage 11 60 12");
    game.run(60);
    game.on_server("assert.health_dead 11");
    game.on_server("assert.match_score 12 1");
    game.assert_clients_agree("after the death");

    // The respawn is a timer every machine runs itself.
    game.run(200);
    game.on_server("assert.health 11 100");
    game.assert_clients_agree("after the respawn");

    game.on_server("match.end");
    game.run(60);
    EXPECT_TRUE(finished(game.server()));
    game.assert_clients_agree("after the end");

    game.run(700);
    game.on_server("assert.match_running");
    game.on_server("assert.match_score 12 0");
    game.assert_clients_agree("after the restart");
}

TEST(NetPlay, predicted_timers_need_no_corrections) {
    Game game;
    game.on_server("health.add_dummy 11");
    // Only what a client can predict may happen: modules switch off what is the server's to say.
    for (const ModuleTest& module : module_tests()) {
        if (module.quiet != nullptr) {
            module.quiet(game.server());
        }
    }
    game.run(100);
    game.on_server("health.kill 11");
    game.run(60);
    // From here on nothing happens that a client cannot predict: the respawn, the new protection and the match clock.
    const auto before = corrections(game);
    game.run(400);
    game.on_server("assert.health 11 100");
    EXPECT_EQ(corrections(game), before);
    game.assert_clients_agree("after predicting");
}

TEST(NetPlay, characters_walk_and_every_machine_agrees_over_a_bad_link) {
    Game game;
    const std::vector<Vec3> start{character(game.server(), 0).feet, character(game.server(), 1).feet};
    walk_around(game);
    for (std::uint32_t id = 0; id < 2; ++id) {
        const Character truth = character(game.server(), id);
        EXPECT_GT(distance(truth.feet, start[id]), 3.0F) << "player " << id << " walked";
        EXPECT_TRUE(truth.state.grounded) << "player " << id;
        for (std::size_t index = 0; index < 2; ++index) {
            const Character seen = character(game.client(index), id);
            EXPECT_LT(distance(seen.feet, truth.feet), 0.05F) << "client " << index << " player " << id;
            EXPECT_TRUE(seen.state == truth.state) << "client " << index << " player " << id;
            EXPECT_TRUE(seen.look == truth.look) << "client " << index << " player " << id;
        }
    }
    EXPECT_NE(character(game.server(), 0).look.yaw, 0.0F);
    EXPECT_EQ(game.harness.server().stats().refusals(), 0U);
}

TEST(NetPlay, a_players_own_movement_is_predicted_before_the_server_answers) {
    Game game({.latency_ticks = 10, .jitter_ticks = 0, .loss = 0.0F});
    const Vec3 start = character(game.client(0), 0).feet;
    game.hold_axis(0, advance_axis, 1.0F);
    // Less than one trip to the server.
    game.run(8);
    const Vec3 mine = character(game.client(0), 0).feet;
    const Vec3 server = character(game.server(), 0).feet;
    EXPECT_GT(distance(mine, start), 0.2F) << "predicted";
    EXPECT_GT(distance(mine, start), distance(server, start)) << "ahead of the server";
}

TEST(NetPlay, walking_alone_on_a_good_link_needs_no_corrections) {
    Game game(engine_net::LinkConditions{});
    const std::uint64_t before = corrections(game)[0];
    game.hold_axis(0, advance_axis, 1.0F);
    game.run(150);
    game.hold_axis(0, advance_axis, 0.0F);
    game.run(100);
    EXPECT_EQ(corrections(game)[0], before);
}

TEST(NetPlay, a_dead_character_respawns_at_a_spawn_point_and_walks_again_on_every_machine) {
    Game game;
    const auto spawns = game.server().world().resource<const gameplay_api::SpawnPoints>().points;
    game.hold_axis(0, advance_axis, 1.0F);
    game.run(150);
    const Vec3 away = character(game.server(), 0).feet;
    game.hold_axis(0, advance_axis, 0.0F);
    game.run(100);
    game.on_server("health.kill 0");
    game.run(300);
    game.on_server("assert.health 0 100");
    const Character back = character(game.server(), 0);
    EXPECT_GT(distance(back.feet, away), 5.0F);
    EXPECT_TRUE(std::ranges::any_of(spawns, [&](const gameplay_api::SpawnPoint& spawn) {
        return distance(spawn.feet, back.feet) < 0.1F;
    })) << "not a spawn point";
    EXPECT_TRUE(back.state.grounded);
    for (std::size_t index = 0; index < 2; ++index) {
        EXPECT_LT(distance(character(game.client(index), 0).feet, back.feet), 0.05F) << "client " << index;
    }
    // It moves again, and everyone still agrees.
    game.hold_axis(0, advance_axis, 1.0F);
    game.run(60);
    game.hold_axis(0, advance_axis, 0.0F);
    game.run(200);
    const Vec3 walked = character(game.server(), 0).feet;
    EXPECT_GT(distance(walked, back.feet), 3.0F);
    for (std::size_t index = 0; index < 2; ++index) {
        EXPECT_LT(distance(character(game.client(index), 0).feet, walked), 0.05F) << "client " << index;
    }
}

TEST(NetPlay, a_shot_at_a_running_target_hits_what_the_shooter_saw_over_a_lossy_link) {
    Game game({.latency_ticks = 8, .jitter_ticks = 2, .loss = 0.08F});
    game.face_off();
    // The target sprints sideways.
    game.press(0, api::InputKey::ShiftLeft, true);
    game.hold_axis(0, strafe_axis, 1.0F);
    game.run(30);
    const std::uint32_t shots = 3;
    std::uint32_t would_have_missed = 0;
    for (std::uint32_t count = 0; count < shots; ++count) {
        const double view_tick = game.client(1).world().resource<const api::NetViewTick>().view.value_or(0.0);
        EXPECT_GT(view_tick, 0.0) << "the client draws from the server's past";
        const gameplay_api::LookAngles aim = aim_at_what_client_1_sees(game, view_tick);
        would_have_missed += server_hits_now(game, aim) ? 0U : 1U;
        game.input(1, std::format("rifle.fire {} {} {}", aim.yaw, aim.pitch, view_tick));
        game.run(15);
    }
    game.hold_axis(0, strafe_axis, 0.0F);
    game.press(0, api::InputKey::ShiftLeft, false);
    game.run(30);
    EXPECT_EQ(would_have_missed, shots) << "without lag compensation every shot would miss";
    const auto rifle = carried(game.server(), 1, gameplay_api::WeaponKind::Rifle);
    // An input may be lost; every one that arrived must hit.
    const std::uint32_t fired = 30 - rifle.ammo;
    EXPECT_GE(fired, 2U) << "only " << fired << " shots arrived";
    EXPECT_EQ(rifle.hits_landed, fired) << "every shot that arrived hit";
    EXPECT_EQ(health(game.server(), 0), 100 - (20 * rifle.hits_landed));
    game.run(100);
    game.assert_clients_agree("after the shots");
    for (std::size_t index = 0; index < 2; ++index) {
        EXPECT_EQ(carried(game.client(index), 1, gameplay_api::WeaponKind::Rifle).hits_landed, rifle.hits_landed);
    }
}

TEST(NetPlay, holding_fire_kills_and_the_victim_respawns_on_every_machine) {
    Game game;
    game.face_off();
    // No camera on this machine: the shots go where the player looks.
    game.client(1).world().despawn(entity_named(game.client(1), "arena_camera"));
    // From the eyes down to the middle of a body 8 m ahead.
    game.on_client(1, "movement.look 0 -0.087");
    game.run(30);
    game.hold_fire(true);
    for (int tick = 0; tick < 200 && health(game.server(), 0) != 0; ++tick) {
        game.run(1);
    }
    game.hold_fire(false);
    game.on_server("assert.health_dead 0");
    game.run(40);
    game.on_server("assert.rifle_hits 1 5");
    game.on_server("assert.match_score 1 1");
    game.assert_clients_agree("after the kill");
    const auto shooter = carried(game.server(), 1, gameplay_api::WeaponKind::Rifle);
    for (std::size_t index = 0; index < 2; ++index) {
        EXPECT_TRUE(carried(game.client(index), 1, gameplay_api::WeaponKind::Rifle) == shooter);
    }
    game.run(250);
    game.on_server("assert.health 0 100");
    game.on_server("assert.rifle_ammo 0 30");
    const Vec3 back = character(game.server(), 0).feet;
    EXPECT_GT(distance(back, target_feet), 5.0F) << "at a spawn point";
    for (std::size_t index = 0; index < 2; ++index) {
        EXPECT_LT(distance(character(game.client(index), 0).feet, back), 0.05F);
    }
    game.assert_clients_agree("after the respawn");
    EXPECT_EQ(game.harness.server().stats().refusals(), 0U);
}

TEST(NetPlay, a_dead_player_is_walked_through_on_every_machine) {
    Game game;
    game.face_off();
    game.on_server("health.kill 0");
    game.run(30);
    // The shooter walks north through the body, before it respawns.
    game.hold_axis(1, advance_axis, 1.0F);
    game.run(100);
    game.hold_axis(1, advance_axis, 0.0F);
    game.run(40);
    game.on_server("assert.health_dead 0");
    const Vec3 walked = character(game.server(), 1).feet;
    EXPECT_LT(walked.z, target_feet.z - 1.0F) << "stopped by the dead";
    EXPECT_LT(std::abs(walked.x - target_feet.x), 0.1F) << "pushed aside";
    for (std::size_t index = 0; index < 2; ++index) {
        EXPECT_LT(distance(character(game.client(index), 1).feet, walked), 0.05F);
    }
}

TEST(NetPlay, a_shot_clearly_above_a_fox_misses) {
    Game game;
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

TEST(NetPlay, a_match_ends_with_its_winner_and_restarts_by_itself_on_every_machine) {
    Game game;
    game.face_off();
    game.on_server("health.damage 0 100 1");
    game.run(40);
    game.on_server("match.set_clock 1");
    game.run(100);
    game.on_server("assert.match_winner 1");
    game.assert_clients_agree("at the end");
    const gameplay_api::KillLog log = kill_log(game.server());
    EXPECT_EQ(log.entries().size(), 1U);
    for (std::size_t index = 0; index < 2; ++index) {
        EXPECT_TRUE(kill_log(game.client(index)) == log);
        game.on_client(index, "assert.match_winner 1");
    }
    // The pause is 8 s.
    game.run(520);
    game.on_server("assert.match_running");
    game.on_server("assert.match_score 1 0");
    game.assert_clients_agree("after the restart");
    for (std::size_t index = 0; index < 2; ++index) {
        EXPECT_TRUE(kill_log(game.client(index)).entries().empty());
    }
}

TEST(ArenaPreset, FullMatch) {
    Game game;
    game.on_server("assert.match_running");
    // Both walk, jump and dash.
    walk_around(game);
    game.face_off();
    game.client(1).world().despawn(entity_named(game.client(1), "arena_camera"));
    // A rifle kill by holding the button.
    game.on_client(1, "movement.look 0 -0.05");
    game.run(30);
    game.hold_fire(true);
    game.run_until_health(0, 0, 300);
    game.hold_fire(false);
    game.run_until_health(0, 100, 300);
    // Each optional module plays its part, in list order.
    std::int32_t kills = 1;
    std::vector<std::string> module_sounds;
    for (const ModuleTest& module : module_tests()) {
        const MatchPart part = module.full_match(game);
        kills += part.kills;
        module_sounds.insert(module_sounds.end(), part.sounds.begin(), part.sounds.end());
    }
    game.assert_clients_agree("after the modules' parts");
    game.on_server(std::format("assert.match_score 1 {}", kills));
    // The rest of the match, on its own clock.
    std::uint64_t ticks = 0;
    while (!finished(game.server())) {
        game.run(64);
        ticks += 64;
        ASSERT_LE(ticks, 180U * 64U) << "the match did not end after its length";
    }
    game.run(100);
    game.on_server("assert.match_winner 1");
    game.assert_clients_agree("at the end");
    for (std::size_t client = 0; client < 2; ++client) {
        // The result and the scoreboard are on screen.
        draw_hud(game, client);
        game.on_client(client, "assert.match_winner 1");
        game.on_client(client, "assert.hud_text hud_match_banner Blue wins");
        game.on_client(client, "assert.hud_shown hud_match_score_row1 true");
    }
    game.run(8ULL * 64);
    game.on_server("assert.match_running");
    game.on_server("assert.match_score 1 0");
    game.on_server("assert.health 0 100");
    game.assert_clients_agree("in the next match");
    EXPECT_EQ(game.harness.server().stats().refusals(), 0U);
    // Everything that happened was heard on a client, the other player's sounds included.
    const std::set<std::string> heard = sounds_asked(game.client(0));
    std::vector<std::string> expected{"rifle/1/1",     "death/0/0",   "respawn/0/1",  "move/0/jump/1",
                                      "move/0/dash/1", "match/0/end", "match/1/start"};
    expected.insert(expected.end(), module_sounds.begin(), module_sounds.end());
    for (const std::string& start : expected) {
        EXPECT_TRUE(std::ranges::any_of(heard, [&](const std::string& id) { return id.starts_with(start); }))
            << "no sound `" << start << "..`";
    }
    const std::set<std::string> own = sounds_asked(game.client(1));
    EXPECT_TRUE(std::ranges::any_of(own, [](const std::string& id) { return id.starts_with("hud/hit/"); }));
}

}  // namespace
}  // namespace retreat::game_rules::testing
