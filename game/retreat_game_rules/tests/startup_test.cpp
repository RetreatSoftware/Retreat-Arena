// A game someone just starts: no script and no network (port of the startup test of src/arena_game.rs).
#include <gtest/gtest.h>

#include <cstddef>

#include "net_play.hpp"
#include "retreat_engine_api/game_camera.hpp"
#include "retreat_engine_core/app_runner.hpp"
#include "retreat_engine_core/engine_install.hpp"
#include "retreat_engine_netcore/commands.hpp"
#include "retreat_engine_physics_app/physics_app.hpp"
#include "retreat_game_rules/game.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_module_arena/module.hpp"

namespace retreat::game_rules::testing {
namespace {

TEST(Startup, loads_the_map_and_a_lone_player) {
    engine_api::App app;
    engine_core::install_engine_commands(app, 0);
    engine_physics_app::install_physics_app(app);
    engine_netcore::install_net_commands(app);
    game_app(app);
    engine_core::AppRunner runner(app);
    const auto started = runner.start();
    ASSERT_TRUE(started.has_value()) << started.error().message;
    engine_api::World& world = app.world();
    EXPECT_EQ(world.resource<const modules_arena::LoadedArena>().id, map_id);
    std::size_t cameras = 0;
    world.for_each_named_in_name_order<const engine_api::GameCamera>(
        [&](engine_api::Entity, const engine_api::GameCamera&) { ++cameras; });
    EXPECT_EQ(cameras, 1U);
    EXPECT_EQ(world.resource<const gameplay_api::SoloPlayer>().player, gameplay_api::PlayerId{.value = 0});
}

}  // namespace
}  // namespace retreat::game_rules::testing
