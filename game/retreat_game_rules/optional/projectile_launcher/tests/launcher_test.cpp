// What `projectile_launcher` adds to the checks (port of src/modules/projectile_launcher/tests.rs).
#include <gtest/gtest.h>

#include <algorithm>
#include <format>

#include "net_play.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_module_projectile_launcher/config.hpp"
#include "retreat_module_projectile_launcher/flight.hpp"
#include "retreat_module_projectile_launcher/state.hpp"

namespace retreat::game_rules::testing {
namespace {

using modules_projectile_launcher::LauncherConfig;
using modules_projectile_launcher::Rocket;

// A rocket kill by player 1, with the launcher it carries: from the start, or found on the map by an earlier module's
// part.
MatchPart full_match(Game& game) {
    game.face_off();
    game.on_client(1, "movement.look 0 -0.05");
    game.run(30);
    // Two direct hits, three if the first part left the target wounded.
    for (const std::uint32_t left : {20U, 0U}) {
        game.input(1, "launcher.fire 0 -0.05");
        game.run(1);
        game.run_until_health(0, left, 200);
        game.run(60);
    }
    game.run_until_health(0, 100, 300);
    const auto& own = game.client(1).world().resource<const api::SoundEvents>().requests;
    EXPECT_TRUE(std::ranges::any_of(own, [](const api::SoundEvent& event) { return event.id.ends_with("/boom"); }));
    return {.kills = 1, .sounds = {"rocket/1/"}};
}

// NOLINTNEXTLINE(bugprone-throwing-static-initialization): test registration; a failed allocation ends the run anyway
const RegisterModuleTest registered{{.module = "projectile_launcher", .full_match = &full_match, .quiet = nullptr}};

// Gives a server player the launcher and rockets where players carry items (a game without an inventory gives everyone
// the launcher), and lets its client learn of it.
void arm_with_launcher(Game& game, std::uint32_t id) {
    bool carries = false;
    game.server().world().for_each_named_in_name_order<const gameplay_api::PlayerId, const gameplay_api::Inventory>(
        [&](api::Entity /*entity*/, const gameplay_api::PlayerId& player, const gameplay_api::Inventory& /*items*/) {
            carries = carries || player.value == id;
        });
    if (carries) {
        game.on_server(std::format("inventory.grant {} launcher 1", id));
        game.on_server(std::format("inventory.grant {} rockets 8", id));
    }
    // Long enough that the client knows, and its input pacing has settled again.
    game.run(100);
}

struct SeenRocket {
    api::Entity entity;
    std::string name;
    [[nodiscard]] bool operator==(const SeenRocket&) const = default;
};

// Every rocket on one machine.
std::vector<SeenRocket> rockets(api::App& app) {
    api::World& world = app.world();
    std::vector<SeenRocket> seen;
    world.for_each_named_in_name_order<const Rocket>([&](api::Entity entity, const Rocket& /*rocket*/) {
        if (!world.has<api::RetiredEntity>(entity)) {
            seen.push_back({.entity = entity, .name = std::string(world.name_of(entity).value_or(""))});
        }
    });
    return seen;
}

TEST(Launcher, its_sounds_are_in_the_assets) {
    engine_netcore::NetHarness harness({}, 0, &game_app);
    const auto& config = harness.server_app().world().resource<const LauncherConfig>();
    for (const auto& cue : {config.launch_sound, config.explosion_sound, config.reload_sound}) {
        ASSERT_TRUE(cue.has_value());
        expect_asset(cue.value_or(gameplay_api::SoundCue{}).path);
    }
}

TEST(Launcher, a_rocket_is_predicted_once_and_the_server_decides_its_blast_over_a_lossy_link) {
    Game game({.latency_ticks = 8, .jitter_ticks = 2, .loss = 0.08F});
    game.face_off();
    arm_with_launcher(game, 1);
    // Level with the target's middle, 8 m ahead.
    game.input(1, "launcher.fire 0 -0.05");
    game.run(1);
    const std::vector<SeenRocket> predicted = rockets(game.client(1));
    ASSERT_EQ(predicted.size(), 1U) << "the shooter sees its rocket at once";
    EXPECT_TRUE(rockets(game.server()).empty());
    bool server_had_it = false;
    for (int tick = 0; tick < 120; ++tick) {
        game.run(1);
        for (const SeenRocket& found : rockets(game.client(1))) {
            ASSERT_TRUE(found == predicted.front()) << "tick " << tick << ": the shooter keeps one rocket";
        }
        for (api::App* app : {&game.server(), &game.client(0)}) {
            const auto seen = rockets(*app);
            ASSERT_LE(seen.size(), 1U) << "tick " << tick;
            server_had_it = server_had_it || !seen.empty();
        }
    }
    EXPECT_TRUE(server_had_it);
    const std::size_t parts = modules_projectile_launcher::blast_look(3.0F).size();
    for (api::App* app : game.machines()) {
        EXPECT_TRUE(rockets(*app).empty()) << "the exploded rocket is removed";
        const auto played = api::run_command_line(app->world(), std::format("assert.effects_played {}", parts));
        EXPECT_TRUE(played.has_value()) << "one explosion, replays included: " << played.error().message;
        const auto launcher = carried(*app, 1, gameplay_api::WeaponKind::Launcher);
        EXPECT_EQ(launcher.ammo, 3U);
        EXPECT_EQ(launcher.hits_landed, 1U);
    }
    EXPECT_EQ(health(game.server(), 0), 20U);
    game.assert_clients_agree("after the rocket");
}

TEST(Launcher, a_restart_with_a_rocket_in_flight_resets_everything_over_a_lossy_link) {
    Game game({.latency_ticks = 8, .jitter_ticks = 2, .loss = 0.08F});
    const auto spawns = game.server().world().resource<const gameplay_api::SpawnPoints>().points;
    game.face_off();
    arm_with_launcher(game, 1);
    game.on_server("health.damage 0 40 1");
    game.input(1, "rifle.fire 0 0.5");
    game.run(31);
    // Straight up: it would fly for four seconds.
    game.input(1, "launcher.fire 0 1.4");
    game.run(41);
    EXPECT_EQ(rockets(game.server()).size(), 1U) << "in flight";
    game.on_server("match.restart");
    game.run(100);
    for (api::App* app : game.machines()) {
        EXPECT_TRUE(rockets(*app).empty()) << "the old match's rocket is gone";
        for (std::uint32_t id = 0; id < 2; ++id) {
            EXPECT_EQ(health(*app, id), 100U);
            EXPECT_EQ(carried(*app, id, gameplay_api::WeaponKind::Rifle).ammo, 30U);
            EXPECT_EQ(carried(*app, id, gameplay_api::WeaponKind::Launcher).ammo, 4U);
            const Vec3 feet = character(*app, id).feet;
            EXPECT_TRUE(std::ranges::any_of(spawns,
                                            [&](const gameplay_api::SpawnPoint& spawn) {
                                                const float dx = spawn.feet.x - feet.x;
                                                const float dy = spawn.feet.y - feet.y;
                                                const float dz = spawn.feet.z - feet.z;
                                                return (dx * dx) + (dy * dy) + (dz * dz) < 0.01F;
                                            }))
                << "player " << id << " is not at a spawn point";
        }
    }
    game.assert_clients_agree("after the restart");
}

}  // namespace
}  // namespace retreat::game_rules::testing
