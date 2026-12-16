// Optional module `projectile_launcher` of this game (see optional/projectile_launcher/setup.cpp).
#pragma once

#include "retreat_engine_api/app.hpp"

namespace retreat::game_rules {

// Declares what `projectile_launcher` brings into the game's Setup and adds the step that configures it.
void setup_projectile_launcher(engine_api::App& app);

}  // namespace retreat::game_rules
