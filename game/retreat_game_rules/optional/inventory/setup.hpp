// Optional module `inventory` of this game (see optional/inventory/setup.cpp).
#pragma once

#include "retreat_engine_api/app.hpp"

namespace retreat::game_rules {

// Declares what `inventory` brings into the game's Setup and adds the step that configures it.
void setup_inventory(engine_api::App& app);

}  // namespace retreat::game_rules
