// What makes this game: the module configuration, the map and the view and light settings. No gameplay rules here:
// they belong in Retreat-Modules. The selected modules are installed by `retreat_game_modules` (Forge's).
#pragma once

#include <optional>
#include <string_view>

#include "retreat_engine_api/app.hpp"
#include "retreat_gameplay_api/sound.hpp"

namespace retreat::game_rules {

// The map every machine loads at startup.
inline constexpr std::string_view map_id = "graybox";
// The camera: it follows this machine's player, and shows the whole arena until there is one.
inline constexpr std::string_view camera_name = "arena_camera";

// The one call of the app (game/app/main.cpp): engine physics, this game's configuration, the selected modules,
// then the map, the view and the lights.
void configure_game(engine_api::App& app);

// A sound of `assets/sounds/` (made by `scripts/sounds/generate.mjs`) at `volume`. The volumes (recorded in
// CLAUDE.md) keep what repeats quiet and what matters louder.
[[nodiscard]] gameplay_api::SoundCue sound(std::string_view name, float volume);

// Someone who just starts the game plays alone; a server, a client and a script decide for themselves who plays.
[[nodiscard]] constexpr bool plays_alone(bool scripted, bool server, bool client) {
    return !(scripted || server || client);
}

}  // namespace retreat::game_rules
