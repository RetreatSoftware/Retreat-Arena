#include "net_play.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <format>
#include <optional>
#include <utility>

#include "retreat_engine_api/analog_input.hpp"
#include "retreat_engine_api/net_view.hpp"
#include "retreat_engine_core/platform_install.hpp"
#include "retreat_engine_core/view_install.hpp"
#include "retreat_engine_input/input.hpp"
#include "retreat_engine_visuals/visuals.hpp"
#include "retreat_game_rules/game.hpp"
#include "retreat_game_rules/optional_glue.hpp"
#include "retreat_game_rules/setup.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/match_state.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/score.hpp"
#include "retreat_module_health/config.hpp"
#include "retreat_module_match/config.hpp"
#include "retreat_module_rifle/config.hpp"

namespace retreat::game_rules::testing {
namespace {

using gameplay_api::PlayerId;

std::vector<ModuleTest>& registry() {
    static std::vector<ModuleTest> tests;
    return tests;
}

// Health by player, the scoreboard and whether the match is finished (not the countdown: a client runs ahead of the
// server).
struct Gameplay {
    std::vector<std::pair<std::uint32_t, std::uint32_t>> health;
    std::vector<gameplay_api::Scoreboard> boards;
    std::vector<bool> finished;
    [[nodiscard]] bool operator==(const Gameplay&) const = default;
};

Gameplay gameplay(api::App& app) {
    api::World& world = app.world();
    Gameplay seen;
    world.for_each_named_in_name_order<const PlayerId, const gameplay_api::Health>(
        [&](api::Entity /*entity*/, const PlayerId& player, const gameplay_api::Health& health) {
            seen.health.emplace_back(player.value, health.current());
        });
    std::ranges::sort(seen.health);
    world.for_each_named_in_name_order<const gameplay_api::Scoreboard>(
        [&](api::Entity /*entity*/, const gameplay_api::Scoreboard& board) { seen.boards.push_back(board); });
    world.for_each_named_in_name_order<const gameplay_api::MatchState>(
        [&](api::Entity /*entity*/, const gameplay_api::MatchState& state) {
            seen.finished.push_back(state.phase.kind == gameplay_api::MatchPhase::Kind::Finished);
        });
    return seen;
}

template <class Component>
Component of_player(api::App& app, std::uint32_t player, const char* what) {
    api::World& world = app.world();
    std::optional<Component> found;
    world.for_each_named_in_name_order<const PlayerId, const Component>(
        [&](api::Entity /*entity*/, const PlayerId& id, const Component& component) {
            if (id.value == player) {
                found = component;
            }
        });
    if (!found) {
        ADD_FAILURE() << "player " << player << " has no " << what;
        return Component{};
    }
    return *found;
}

engine_netcore::HarnessConfig config(const engine_net::LinkConditions& link, std::int64_t margin_ticks) {
    engine_netcore::HarnessConfig made;
    made.margin_ticks = margin_ticks;
    made.state_interval_ticks = 2;
    made.up = link;
    made.down = link;
    made.seed = 3;
    return made;
}

}  // namespace

void expect_asset([[maybe_unused]] std::string_view path) {
#ifndef __EMSCRIPTEN__
    const std::filesystem::path file = std::filesystem::path(RETREAT_GAME_ASSETS) / path;
    EXPECT_TRUE(std::filesystem::is_regular_file(file)) << file.string() << " does not exist";
#endif
}

std::size_t players_with_health(api::App& app) {
    return gameplay(app).health.size();
}

std::vector<ModuleTest> module_tests() {
    std::vector<ModuleTest> tests = registry();
    engine_api::App app;
    configure_optional_modules(app);
    const std::vector<std::string>& order = setup_of(app).modules;
    std::ranges::sort(
        tests, {}, [&order](const ModuleTest& test) { return std::ranges::find(order, test.module) - order.begin(); });
    return tests;
}

RegisterModuleTest::RegisterModuleTest(const ModuleTest& test) {
    registry().push_back(test);
}

void game_app(api::App& app) {
    engine_core::install_view(app);
    engine_core::install_engine_platform(app);
    engine_visuals::install_visuals(app, false);
    engine_input::install_input(app);
    configure_game(app);
    // Shorter times (task Q4b: a test takes at most 0.1 s and a tick costs ms): the rules are the same at any length.
    app.world().resource<modules_health::HealthConfig>().respawn_delay_seconds = 0.2F;
    app.world().resource<modules_health::HealthConfig>().spawn_protection_seconds = 0.05F;
    app.world().resource<modules_rifle::RifleConfig>().fire_interval_seconds = 0.03F;
    app.world().resource<modules_rifle::RifleConfig>().reload_seconds = 0.05F;
    app.world().resource<modules_match::MatchConfig>().length_seconds = 2.0F;
    app.world().resource<modules_match::MatchConfig>().result_seconds = 0.2F;
}

Game::Game(const engine_net::LinkConditions& link, std::int64_t margin_ticks, std::uint32_t clients)
    : harness(config(link, margin_ticks), clients, &game_app), client_count(clients) {
    EXPECT_TRUE(harness.run_until_joined(150)) << "the clients did not join";
    // Each client has its character (and the others' health) before the test starts.
    for (std::uint64_t tick = 0; tick < 150; ++tick) {
        bool ready = true;
        for (std::uint32_t index = 0; index < clients; ++index) {
            ready = ready && players_with_health(client(index)) >= clients;
        }
        if (ready) {
            break;
        }
        harness.run(1);
    }
    harness.run(2);
}

void Game::on_server(std::string_view line) {
    const auto result = api::run_command_line(server().world(), line);
    EXPECT_TRUE(result.has_value()) << "`" << line << "` failed: " << result.error().message;
}

void Game::on_client(std::size_t index, std::string_view line) {
    const auto result = api::run_command_line(client(index).world(), line);
    EXPECT_TRUE(result.has_value()) << "client " << index << ": `" << line << "` failed: " << result.error().message;
}

void Game::input(std::size_t client_index, std::string_view line) {
    client(client_index).world().resource<api::NetInputQueue>().push(std::string(line));
}

void Game::hold_axis(std::size_t client_index, std::string_view axis, float value) {
    const auto held = client(client_index).world().resource<api::AnalogInput>().force_axis(axis, value);
    EXPECT_TRUE(held.has_value()) << "a declared axis: " << axis;
}

void Game::press(std::size_t client_index, api::InputKey key, bool down) {
    auto& state = client(client_index).world().resource<engine_input::InputState>();
    if (down) {
        state.press(key);
    } else {
        state.release(key);
    }
}

void Game::hold_fire(bool down) {
    // The cursor is taken before the first shot (the click that takes it does not shoot).
    on_client(1, "input.capture_cursor");
    run(2);
    press(1, api::InputKey::MouseLeft, down);
}

void Game::face_off() {
    for (const auto& [name, feet] : {std::pair{"player_1", shooter_feet}, std::pair{"player_0", target_feet}}) {
        on_server(std::format("physics.teleport {} {} 0.6 {}", name, feet.x, feet.z));
    }
    run(12);
}

void Game::run_until_health(std::uint32_t player, std::uint32_t wanted, std::uint64_t most) {
    for (std::uint64_t tick = 0; tick < most; ++tick) {
        if (health(server(), player) == wanted) {
            return;
        }
        run(1);
    }
    FAIL() << "player " << player << " has " << health(server(), player) << " health after " << most << " ticks, not "
           << wanted;
}

void Game::assert_clients_agree(std::string_view moment) {
    const Gameplay truth = gameplay(server());
    for (std::size_t index = 0; index < client_count; ++index) {
        EXPECT_TRUE(gameplay(client(index)) == truth) << "client " << index << " " << moment;
    }
}

Character character(api::App& app, std::uint32_t player) {
    const auto& size = app.world().resource<const gameplay_api::CharacterSize>();
    const auto transform = of_player<api::Transform>(app, player, "place");
    return {.feet = size.feet(transform.translation),
            .state = of_player<modules_character_movement::MovementState>(app, player, "movement"),
            .look = of_player<gameplay_api::LookAngles>(app, player, "view")};
}

std::uint32_t health(api::App& app, std::uint32_t player) {
    return of_player<gameplay_api::Health>(app, player, "health").current();
}

gameplay_api::WeaponStatus carried(api::App& app, std::uint32_t player, gameplay_api::WeaponKind kind) {
    const auto weapons = of_player<gameplay_api::Weapons>(app, player, "weapons");
    const gameplay_api::WeaponStatus* status = weapons.of(kind);
    if (status == nullptr) {
        ADD_FAILURE() << "player " << player << " has no weapon of this kind";
        return {};
    }
    return *status;
}

std::uint32_t items_of(api::App& app, std::uint32_t player, std::string_view item) {
    return of_player<gameplay_api::Inventory>(app, player, "inventory").count({.value = std::string(item)});
}

api::Entity entity_named(api::App& app, std::string_view name) {
    const auto found = app.world().find_by_name(name);
    EXPECT_TRUE(found.has_value()) << "no entity " << name;
    return found.value_or(api::Entity{});
}

}  // namespace retreat::game_rules::testing
