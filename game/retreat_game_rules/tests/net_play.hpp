// The harness of the game's network tests (port of src/net_play_tests.rs): a real server and clients of the whole game
// in one process, and the helpers the core and optional tests share.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "retreat_engine_api/input_key.hpp"
#include "retreat_engine_netcore/harness.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/types.hpp"
#include "retreat_gameplay_api/weapon.hpp"
#include "retreat_module_character_movement/state.hpp"

namespace retreat::game_rules::testing {

namespace api = retreat::engine_api;
using gameplay_api::Vec3;

// Open ground: the shooter's feet, and the target's 8 m north of them.
inline constexpr Vec3 shooter_feet{-8.0F, 0.0F, 26.0F};
inline constexpr Vec3 target_feet{-8.0F, 0.0F, 18.0F};

// A slow, jittery link that loses packets.
inline constexpr engine_net::LinkConditions bad_link{.latency_ticks = 4, .jitter_ticks = 1, .loss = 0.05F};

// The whole game on one machine of the harness.
void game_app(api::App& app);

class Game {
public:
    // A server and two joined clients; each client has a character.
    explicit Game(const engine_net::LinkConditions& link = bad_link, std::int64_t margin_ticks = 4);

    engine_netcore::NetHarness harness;

    void run(std::uint64_t ticks) {
        harness.run(ticks);
    }
    [[nodiscard]] api::App& server() {
        return harness.server_app();
    }
    [[nodiscard]] api::App& client(std::size_t index) {
        return harness.client_app(index);
    }
    // Every machine, the server first.
    [[nodiscard]] std::vector<api::App*> machines() {
        return {&harness.server_app(), &harness.client_app(0), &harness.client_app(1)};
    }
    // Runs a command; a failure fails the test with its message.
    void on_server(std::string_view line);
    void on_client(std::size_t index, std::string_view line);
    // A client sends this line as its input of the next tick.
    void input(std::size_t client_index, std::string_view line);
    void hold_axis(std::size_t client_index, std::string_view axis, float value);
    void press(std::size_t client_index, api::InputKey key, bool down);
    // The fire button (the cursor is taken before the first shot).
    void hold_fire(bool down);
    // Puts client 1's character (the shooter) and client 0's (the target) in place; the spawn protection is over
    // afterwards.
    void face_off();
    // Runs until the server's player has `wanted` health, at most `most` ticks.
    void run_until_health(std::uint32_t player, std::uint32_t wanted, std::uint64_t most);
    void assert_clients_agree(std::string_view moment);
};

struct Character {
    Vec3 feet;
    modules_character_movement::MovementState state;
    gameplay_api::LookAngles look;
};
[[nodiscard]] Character character(api::App& app, std::uint32_t player);
[[nodiscard]] std::uint32_t health(api::App& app, std::uint32_t player);
[[nodiscard]] std::size_t players_with_health(api::App& app);
[[nodiscard]] gameplay_api::WeaponStatus carried(api::App& app, std::uint32_t player, gameplay_api::WeaponKind kind);
[[nodiscard]] std::uint32_t items_of(api::App& app, std::uint32_t player, std::string_view item);
[[nodiscard]] api::Entity entity_named(api::App& app, std::string_view name);

// Fails when the game names a file its assets do not have. The web build's test runner sees no host files, so it
// checks nothing there.
void expect_asset(std::string_view path);

// What a module did in the full match.
struct MatchPart {
    // Kills by player 1.
    std::int32_t kills = 0;
    // Starts of sound ids client 0 must have been asked for.
    std::vector<std::string> sounds;
};

// What an optional module adds to the checks every selection runs.
struct ModuleTest {
    // The module's id; parts run in the order the modules are set up (`Setup::modules`).
    std::string_view module;
    // Its part of the full match, after the opening rifle kill (player 1 killed player 0, who has respawned).
    MatchPart (*full_match)(Game&) = nullptr;
    // Switches off, on the server, what a client cannot predict (may be null).
    void (*quiet)(api::App&) = nullptr;
};

// The optional modules' tests of this build, in order.
[[nodiscard]] std::vector<ModuleTest> module_tests();
// Defined once per optional module's test file: `const RegisterModuleTest registered{{...}};`. Tests only: a module
// left out of the game has no test file.
struct RegisterModuleTest {
    explicit RegisterModuleTest(const ModuleTest& test);
};

}  // namespace retreat::game_rules::testing
