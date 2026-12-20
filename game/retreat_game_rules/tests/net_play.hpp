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
// A short, clean link: the tests of the rules (not of the link) use it, because a test takes at most 0.1 s and a tick
// of a client costs about 1.4 ms in a debug build (task Q4b).
inline constexpr engine_net::LinkConditions quick_link{.latency_ticks = 1, .jitter_ticks = 0, .loss = 0.0F};

// The whole game on one machine of the harness.
void game_app(api::App& app);

class Game {
public:
    // A server and `clients` joined clients (at most 2: players 0 and 1); each client has a character. It runs only
    // until they have joined.
    explicit Game(const engine_net::LinkConditions& link = quick_link, std::int64_t margin_ticks = 2,
                  std::uint32_t clients = 2);

    engine_netcore::NetHarness harness;
    std::uint32_t client_count;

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
        std::vector<api::App*> all{&harness.server_app()};
        for (std::uint32_t index = 0; index < client_count; ++index) {
            all.push_back(&harness.client_app(index));
        }
        return all;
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

// What an optional module adds to the checks every selection runs.
struct ModuleTest {
    // The module's id; tests run in the order the modules are set up (`Setup::modules`).
    std::string_view module;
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
