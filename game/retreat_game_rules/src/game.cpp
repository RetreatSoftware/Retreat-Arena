#include "retreat_game_rules/game.hpp"

#include <array>
#include <format>
#include <numbers>
#include <string>
#include <utility>

#include "retreat_engine_api/game_camera.hpp"
#include "retreat_engine_api/light.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_core/command_dispatch.hpp"
#include "retreat_engine_core/command_script.hpp"
#include "retreat_engine_netcore/client.hpp"
#include "retreat_engine_netcore/server.hpp"
#include "retreat_engine_physics_app/physics_app.hpp"
#include "retreat_game_modules/install_modules.hpp"
#include "retreat_game_rules/optional_glue.hpp"
#include "retreat_game_rules/setup.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/roster.hpp"
#include "retreat_module_character_movement/config.hpp"
#include "retreat_module_character_visuals/config.hpp"
#include "retreat_module_combat_hud/config.hpp"
#include "retreat_module_health/config.hpp"
#include "retreat_module_match/config.hpp"
#include "retreat_module_match_rewards/module.hpp"
#include "retreat_module_rifle/config.hpp"

namespace retreat::game_rules {
namespace {

namespace api = retreat::engine_api;

// The player of a game played alone.
constexpr std::uint32_t solo_player_id = 0;

// The sky behind the arena, sRGB.
constexpr std::string_view sky_command = "render.clear_color 0.53 0.7 0.86";
constexpr float sun_illuminance = 8'000.0F;
// Light from everywhere, so faces turned away from the sun stay readable.
constexpr float ambient_brightness = 600.0F;

// The character everyone is shown as, until real models exist: the fox (credits in assets/CREDITS.md). The model is
// about 1.2 m tall at this scale and faces +Z.
constexpr std::string_view character_model_path = "models/Fox.glb";
constexpr float character_model_scale = 0.012F;

// The size of every character: the fox's, so a shot that clearly passes above it misses.
gameplay_api::CharacterSize character_size() {
    return {.radius = 0.35F, .height = 1.2F, .eye_height = 1.0F};
}

// Name and color of every player, in player order. The colors replace the fox's texture (`flat_colors`), so they show
// as written; the HUD calls and colors players the same way.
gameplay_api::PlayerRoster player_roster() {
    const auto entry = [](const char* name, float red, float green, float blue) {
        return gameplay_api::RosterEntry{.name = name, .color = api::SrgbColor{red, green, blue}};
    };
    return {.entries = {entry("Red", 0.85F, 0.12F, 0.1F), entry("Blue", 0.12F, 0.35F, 0.95F),
                        entry("Green", 0.15F, 0.7F, 0.2F), entry("Yellow", 0.95F, 0.8F, 0.1F),
                        entry("Purple", 0.55F, 0.2F, 0.85F), entry("Orange", 0.95F, 0.45F, 0.05F),
                        entry("Cyan", 0.1F, 0.8F, 0.85F), entry("White", 0.92F, 0.92F, 0.92F)}};
}

// The match (recorded in CLAUDE.md): three minutes, then the result for eight seconds.
modules_match::MatchConfig match_rules() {
    return {.length_seconds = 180.0F,
            .result_seconds = 8.0F,
            .points_per_kill = 1,
            .points_per_self_kill = -1,
            .start_sound = sound("match_start", 0.45F),
            .end_sound = sound("match_end", 0.45F)};
}

// What a match winner obtains on the platform (decided 2026-12-09, Retreat-Website build step 8; a placeholder, not
// an economy design): one tradable "Arena Champion Token". Granted only by a server linked to the website
// (`RETREAT_PLATFORM_URL`); see CLAUDE.md "Platform".
modules_match_rewards::MatchRewardsConfig match_rewards() {
    const std::string champion_token = "arena_champion_token";
    return {.item_types = {{.type_key = champion_token, .name = "Arena Champion Token", .tradable = true}},
            .schema_version = 1,
            .rewards = {{.type_key = champion_token,
                         .recipients = modules_match_rewards::MatchRewardRecipients::winner(),
                         .min_players = 1}}};
}

modules_character_movement::MovementConfig movement() {
    modules_character_movement::MovementConfig config;
    config.jump_sound = sound("jump", 0.2F);
    config.dash_sound = sound("dash", 0.3F);
    return config;
}

// The rifle's numbers (recorded in CLAUDE.md): 5 hits kill, about 7 shots a second.
modules_rifle::RifleConfig rifle() {
    modules_rifle::RifleConfig config;
    config.damage = 20;
    config.fire_interval_seconds = 0.15F;
    config.magazine = 30;
    config.reload_seconds = 1.5F;
    config.range = 100.0F;
    config.shot_sound = sound("rifle_shot", 0.3F);
    config.reload_sound = sound("rifle_reload", 0.35F);
    return config;
}

modules_health::HealthConfig health() {
    return {.max_health = 100,
            .respawn_delay_seconds = 3.0F,
            .spawn_protection_seconds = 1.0F,
            .fall_out_height = -10.0F,
            .death_sound = sound("death", 0.45F),
            .respawn_sound = sound("respawn", 0.3F)};
}

modules_combat_hud::CombatHudConfig combat_hud() {
    modules_combat_hud::CombatHudConfig config;
    config.hit_marker_seconds = 0.2F;
    config.hit_marker_text = "HIT";
    config.font_size = 28.0F;
    config.crosshair_size = 24.0F;
    config.scoreboard_font_size = 22.0F;
    config.kill_feed_seconds = 4.0F;
    config.kill_feed_lines = 4;
    config.pickup_seconds = 2.0F;
    config.panel = api::SrgbColor{0.0F, 0.0F, 0.0F, 0.85F};
    config.hit_sound = sound("hit", 0.35F);
    return config;
}

// How characters look: the fox, one color per player.
modules_character_visuals::CharacterVisualsConfig character_visuals() {
    const auto clip = [](const char* name, float rate, std::optional<float> matched_speed) {
        return modules_character_visuals::Clip{.name = name, .rate = rate, .matched_speed = matched_speed};
    };
    modules_character_visuals::CharacterVisualsConfig config;
    config.model = modules_character_visuals::CharacterModel{
        .path = std::string(character_model_path),
        .scale = character_model_scale,
        .yaw = std::numbers::pi_v<float>,
        // The fox has no idle or jump clip: it looks around when standing and holds a slow running stride in the air.
        .idle = clip("Survey", 1.0F, std::nullopt),
        .walk = clip("Walk", 1.0F, 3.0F),
        .run = clip("Run", 1.0F, 7.0F),
        .air = clip("Run", 0.4F, std::nullopt)};
    config.flat_colors = true;
    return config;
}

// The core modules' numbers. A module without a line here uses its defaults.
void configure_core_modules(api::App& app) {
    app.insert_resource(character_size());
    app.insert_resource(character_visuals());
    app.insert_resource(rifle());
    app.insert_resource(health());
    app.insert_resource(combat_hud());
    app.insert_resource(match_rules());
    app.insert_resource(match_rewards());
    app.insert_resource(player_roster());
    app.insert_resource(movement());
}

// Loads the map through its command, like any other entry point.
void load_chosen_map(api::World& world) {
    engine_core::dispatch_command_line(world, "arena startup", std::format("arena.load {}", map_id));
}

void spawn_view(api::World& world) {
    namespace math = retreat::coresdk_math;
    const auto camera = world.spawn_named(std::string(camera_name));
    const auto sun = world.spawn_named("arena_sun");
    if (!camera || !sun) {
        throw api::FatalError("the arena's camera or sun could not be created: something else took its name");
    }
    world.add<api::GameCamera>(*camera, api::GameCamera::looking_at({0.0F, 48.0F, 56.0F}, {0.0F, 0.0F, 4.0F}));
    const math::Vec3 sun_position{25.0F, 40.0F, 15.0F};
    world.add<api::Transform>(
        *sun, api::Transform{.translation = sun_position,
                             .rotation = api::look_rotation({-25.0F, -40.0F, -15.0F}, {0.0F, 1.0F, 0.0F})});
    world.add<api::DirectionalLight>(*sun, api::DirectionalLight{.illuminance = sun_illuminance, .shadows = true});
    world.insert_resource(api::GlobalAmbientLight{.brightness = ambient_brightness});
    engine_core::dispatch_command_line(world, "arena startup", sky_command);
}

void start_playing(api::World& world) {
    engine_core::dispatch_command_line(world, "arena startup", std::format("shoulder.follow {}", camera_name));
    if (plays_alone(world.has_resource<engine_core::CommandScript>(), world.has_resource<engine_netcore::NetServer>(),
                    world.has_resource<engine_netcore::NetClient>())) {
        engine_core::dispatch_command_line(world, "arena startup", std::format("spawn.solo {}", solo_player_id));
    }
}

}  // namespace

gameplay_api::SoundCue sound(std::string_view name, float volume) {
    return {.path = std::format("sounds/{}.wav", name), .volume = volume};
}

Setup& setup_of(api::App& app) {
    return app.world().init_resource<Setup>();
}

void configure_game(api::App& app) {
    // The platform leaves physics to the game; the engine's test harness installs it before the game.
    if (!app.world().has_resource<engine_physics_app::PhysicsScene>()) {
        engine_physics_app::install_physics_app(app);
    }
    configure_core_modules(app);
    // The optional modules declare what they bring, then each is configured from everything declared.
    configure_optional_modules(app);
    const Setup declared = setup_of(app);
    app.insert_resource(gameplay_api::ItemCatalog{.items = declared.items});
    for (const auto apply : declared.apply) {
        apply(app, declared);
    }
    game_modules::install_modules(app);
    app.add_system(api::Schedule::Startup, api::system_desc("arena.load_map", &load_chosen_map));
    app.add_system(api::Schedule::Startup, api::system_desc("arena.spawn_view", &spawn_view, {"arena.load_map"}));
    app.add_system(api::Schedule::Startup,
                   api::system_desc("arena.start_playing", &start_playing, {"arena.spawn_view"}));
}

}  // namespace retreat::game_rules
