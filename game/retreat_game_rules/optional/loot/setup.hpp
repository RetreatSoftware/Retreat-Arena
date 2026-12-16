// Optional module `loot` of this game (see optional/loot/setup.cpp).
#pragma once

#include "retreat_engine_api/app.hpp"

namespace retreat::game_rules {

// Declares what `loot` brings into the game's Setup and adds the step that configures it.
void setup_loot(engine_api::App& app);

}  // namespace retreat::game_rules
