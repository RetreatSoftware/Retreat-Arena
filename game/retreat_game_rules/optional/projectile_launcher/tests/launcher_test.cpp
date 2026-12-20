// What `projectile_launcher` adds to the checks (port of src/modules/projectile_launcher/tests.rs).
// The rocket flights over the network are not tests any more (task Q4b): CLAUDE.md, "Rules without a fast test".
#include <gtest/gtest.h>

#include "net_play.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_module_projectile_launcher/config.hpp"

namespace retreat::game_rules::testing {
namespace {

using modules_projectile_launcher::LauncherConfig;

TEST(Launcher, its_sounds_are_in_the_assets) {
    engine_netcore::NetHarness harness({}, 0, &game_app);
    const auto& config = harness.server_app().world().resource<const LauncherConfig>();
    for (const auto& cue : {config.launch_sound, config.explosion_sound, config.reload_sound}) {
        ASSERT_TRUE(cue.has_value());
        expect_asset(cue.value_or(gameplay_api::SoundCue{}).path);
    }
}

}  // namespace
}  // namespace retreat::game_rules::testing
