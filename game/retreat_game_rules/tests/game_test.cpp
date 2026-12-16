// The game's own settings (ports the tests of src/arena_game.rs; its startup test is in startup_test.cpp).
#include "retreat_game_rules/game.hpp"

#include <gtest/gtest.h>

#include <optional>

#include "net_play.hpp"
#include "retreat_game_rules/setup.hpp"
#include "retreat_module_character_movement/config.hpp"
#include "retreat_module_combat_hud/config.hpp"
#include "retreat_module_health/config.hpp"
#include "retreat_module_match/config.hpp"
#include "retreat_module_rifle/config.hpp"

namespace retreat::game_rules::testing {
namespace {

void expect_sound_exists(const std::optional<gameplay_api::SoundCue>& cue) {
    ASSERT_TRUE(cue.has_value()) << "the game gives every sound a cue";
    const gameplay_api::SoundCue named = cue.value_or(gameplay_api::SoundCue{});
    expect_asset(named.path);
    EXPECT_TRUE(named.validate().has_value());
}

TEST(Game, every_sound_the_game_names_is_in_its_assets) {
    engine_netcore::NetHarness harness({}, 0, &game_app);
    api::World& world = harness.server_app().world();
    const auto& rifle = world.resource<const modules_rifle::RifleConfig>();
    const auto& health = world.resource<const modules_health::HealthConfig>();
    const auto& hud = world.resource<const modules_combat_hud::CombatHudConfig>();
    const auto& rules = world.resource<const modules_match::MatchConfig>();
    const auto& movement = world.resource<const modules_character_movement::MovementConfig>();
    for (const auto& cue :
         {rifle.shot_sound, rifle.reload_sound, health.death_sound, health.respawn_sound, hud.hit_sound,
          rules.start_sound, rules.end_sound, movement.jump_sound, movement.dash_sound}) {
        expect_sound_exists(cue);
    }
    for (const PickupSetting& pickup : world.resource<const game_rules::Setup>().pickups) {
        expect_sound_exists(pickup.sound);
    }
}

TEST(Game, only_an_unscripted_game_without_a_network_gets_a_lone_player) {
    EXPECT_TRUE(plays_alone(false, false, false));
    EXPECT_FALSE(plays_alone(true, false, false));
    EXPECT_FALSE(plays_alone(false, true, false));
    EXPECT_FALSE(plays_alone(false, false, true));
}

}  // namespace
}  // namespace retreat::game_rules::testing
