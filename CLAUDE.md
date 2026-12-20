# Retreat-Arena

Third-person arena shooter, the first real Retreat game; later Forge's project template. Plan:
`../ARENA_PLAN.md`.

This file contains project facts and rules only. Personal preferences belong in `CLAUDE.local.md`.
The root `../CLAUDE.md` also applies here.

## Rules

- This repository only **selects modules, chooses the map and holds configuration** (including view and
  light setup until a module owns them). Gameplay mechanics go in `../Retreat-Modules`; capabilities in
  `../Retreat-Engine-3D`. Never add gameplay rules or `cfg(target_arch = "wasm32")` code here.
- Engine and modules are git dependencies; `Cargo.lock` pins the commits. The only engine crates used
  are `retreat_engine` (`launch`, `dispatch_command_line`, and `CommandScript` / `NetServer` /
  `NetClient` to know whether someone is just playing; tests also the simulation plugins and the
  network harness) and `retreat_engine_api`.
- A module every arena has is selected by its dependency in `Cargo.toml` and its plugin in
  `src/arena_game.rs::add_arena_plugins`, its numbers by inserting its config resource there.
- An **optional** module follows "Optional modules" below. Core files (everything outside
  `src/modules/`) never name an optional module's crate.
- Do not modify sibling repositories from this one without being asked.

## Optional modules (decided 2026-11-27, build pipeline step B1)

This repository is the builder's only template (`../BUILD_PIPELINE_PLAN.md`). `template.json` is the
data the builder reads: the options and their choices, the optional modules (`inventory`, `loot`,
`projectile_launcher`), what requires what (`loot` requires `inventory`) and how to leave one out:

1. delete `src/modules/<id>/` (its wiring, numbers and tests);
2. delete its two lines in `src/modules/mod.rs` (`mod <id>;` and `    <id>::MODULE,`);
3. delete its dependency line in `Cargo.toml` (one line, starting `<crate> = `; keep it one line).

No cargo features and no runtime switches: what is in the build is what these three places say.
A module's file has `pub const MODULE: OptionalModule` (`src/optional_module.rs`): `declare` adds
its items, start equipment and pickup kinds to `Setup`; `add` inserts its config and plugin. Modules
never name each other. The rule "with rockets and no `loot`, players start with the launcher" is
`Setup::found` carried from the start unless a module sets `places_pickups`. List order in
`src/modules/mod.rs` is the order of items on screen and of the full match's parts (`inventory`
before `loot` before `projectile_launcher`).

## Layout

- `src/main.rs` calls `retreat_engine::launch`.
- `assets/`: the game's files, each third-party one credited in `assets/CREDITS.md`. The fox is the
  character until real models exist.
- `src/arena_game.rs`: the modules every arena has, `MAP_ID`, the character model and its clips, one
  flat color per player, the character size, the rifle, health, match and HUD numbers, camera, sky and
  lights. A game started with no
  script and no network spawns the solo player (id 0). One directional light only: the browser draws
  no second one.
- `src/net_play_tests.rs`: server and clients in one process (this binary crate has no `tests/`).
  **Arena preset check** (decided 2026-11-26): `arena_preset_full_match` (a whole 180 s match over a
  lossy link, deterministic) together with the real-process network check is what proves the arena
  module set playable. Each optional module adds its part to that match and its own tests in
  `src/modules/<id>/tests.rs` (`ModuleTest`). In C++ the match is the test `ArenaPreset.FullMatch`.
- **What a script needs** is its first line: `# needs: <optional module ids>` or `# needs: nothing`,
  plus `# without: <ids>` for a script that only holds when a module is absent (those live in
  `scripts/verify/reduced/`). A core script asserts nothing an optional module
  changes (e.g. no reserve `+n` in the ammunition readout). The network scripts and `walk.cmds` (state
  hash) need all three.
- `node scripts/combinations/check.mjs [<name>...] [--list]`: makes each of the 6 selections from
  `template.json` in a temporary folder and runs fmt, clippy, tests (full match included), the
  WebAssembly check and its scripts; snapshots in `target/combinations/<name>/`. Run it, and open the
  pictures, when a change touches `src/`, `template.json`, `Cargo.toml` or a script (about 15
  minutes). Retreat-Forge checks what its builder makes of every
  selection (`scripts/check_selections.mjs` there). It rebuilds `target/debug/` for its copies: run
  `cargo build` before starting the game again.
- `scripts/sounds/generate.mjs` makes `assets/sounds/*.wav` (`--check` compares them).
- `scripts/verify/*.cmds`: one script per check that writes pictures. Run from the repository root and
  open every PNG in `target/snapshots/`:
  `cargo run -- --headless --commands scripts/verify/arena_map.cmds`
- `scripts/verify/network/`: `node scripts/verify/network/run.mjs [--browser | --served-page] [--software-renderer]`
  after `cargo build` (and `node scripts/web/build.mjs` for the browser). Client A moves, client B
  renders, watches, hits A with a rocket, kills it with a rifle shot and sees the respawn. Then client C joins the running match and everyone sees the result and the restart. Scripts set the match clock with `match.set_clock`. B turns its view when it is ready and A waits
  for that; the server puts B's character beside A's path and, once B aims (the yaw is the signal),
  puts A on the spot B aims at; B's script holds that spot (`assert.movement_near`).
  The network runner starts the executable itself and sets `BEVY_ASSET_ROOT`.
- `play.bat` (`scripts/play.ps1`): a local server and one client window (`play.bat -ClientCount 2` opens two, decided with the user 2026-12-02). `play-lan.bat`
  (`scripts/play-lan.ps1`, decided 2026-11-26): web build, then a server that serves it to the local
  network over HTTPS (`--serve-web`, engine capability).
- `scripts/package.mjs` (package plan P2, decided 2026-11-27; `../PACKAGE_PLAN.md`): the game for
  players in `dist/` (or `--out`): `web/` from the engine's `build_web.mjs --release --no-scripts`
  (profile `web-release` in `Cargo.toml`, `wasm-opt`, `.br` copies the server sends), the server as a
  release build for `x86_64-pc-windows-msvc` with the C runtime linked in (`+crt-static` for that
  target only), `start-server.bat` (ports from `RETREAT_PORT` / `RETREAT_WEB_PORT`, `BEVY_ASSET_ROOT`
  is `web/`), a README and `retreat-package.json` (marks a package: only a folder with it, or an
  empty one, is replaced). It lists missing tools with their install commands before building
  (Forge's window shows that list). Windows only. Checked by Retreat-Forge's
  `scripts/check_package.mjs` (package copied elsewhere, served, joined by a browser running
  `scripts/package_check/player.cmds`, kept outside `scripts/verify/` so that no loop or selection
  filter runs it alone). The development builds are untouched. Measured 2026-11-27: players download
  6.6 MB (30.3 MB unpacked, wasm 29.7 MB); about 30 minutes from scratch on 12 cores (browser 18, server 10);
  the two release builds add about 5 GB to `target/` (`x86_64-pc-windows-msvc/release`,
  `wasm32-unknown-unknown/web-release`, `release`, `web-release`): delete those folders after packaging
  when `target/` passes 10 GB.
- `scripts/web/`: `build.mjs` (browser build into `target/web/` by the engine's `build_web.mjs`)
  and `run_in_browser.mjs <script>`.
- **Browser picture scripts run locally, not in CI** (decided with the user 2026-11-27: the step took
  25-33 minutes a run). When a change touches browser-specific behavior (engine bump affecting
  rendering or web, `scripts/web/`, new asset loading), run
  `node scripts/web/run_in_browser.mjs <script> --timeout 900` for each `scripts/verify/*.cmds` and open
  the PNGs. `walk.cmds` asserts the same `state.hash` natively and in the browser, so run it there
  whenever the engine or movement changes. Do not wait on CI after pushing: check it once later.
- `scripts/verify/simulation/*.cmds`: checks with nothing to see (rules and timers). Run with
  `--headless --no-render`: a software renderer would take minutes per script.
- **Checks are the automated tests only** (the user's rule, 2026-12-17; root `CLAUDE.md`, "When to run which checks"):
  `node scripts/verify/all.mjs --fast` while working, then commit and
  `node ../Retreat-Engine-3D/scripts/checks/queue_submit.mjs --wait`. `scripts/verify/all.mjs` is THE gate list; its other
  gates (sounds, verify scripts, browser, network, platform, combinations) are tools run by name (`--only <gate>`). CI runs
  the same tests. Every "run it" above is for seeing or debugging a change, never a required step.

## Game numbers (decided 2026-11-25; set in `src/arena_game.rs`, those of an optional module in `src/modules/<id>/`)

| What | Value |
|---|---|
| Rifle | 20 damage, a shot every 0.15 s, 30 rounds, 1.5 s reload (automatic when empty), 100 m |
| Rockets | 80 on a direct hit, 80 to 20 over a 3 m blast, half to the shooter, 25 m/s, 4 s flight, one every 0.9 s, 4 rockets, 2 s reload |
| Match (decided 2026-11-26) | 180 s, result shown 8 s; 1 point a kill, -1 for a self-kill or a fall |
| Players | named by color: Red, Blue, Green, Yellow, Purple, Orange, Cyan, White |
| Scoreboard and kill feed | text size 22; a death stays 4 s, at most 4 |
| HUD looks (decided 2026-11-26) | black panel at 0.85 behind text; player lines in the player's color |
| Items (decided 2026-11-26) | carry at most 120 rifle rounds, 8 rockets, 3 health kits (50 hit points each); one slot per item; a life starts with 60 rounds and 1 kit; key E uses a kit |
| Loot (decided 2026-11-26) | 4 health spots (1 kit, back after 15 s), 4 ammo (30 rounds, 15 s), 2 rockets (4, 20 s), 1 launcher on the high platform (launcher + 4 rockets, 30 s, comes loaded: 4 in the magazine); taken within 0.9 m; death drops stay 20 s |
| Health | 100, respawn after 3 s, 1 s spawn protection (ends on firing), die below -10 m |
| Character size (decided 2026-11-26) | the fox: radius 0.35 m, height 1.2 m, eyes 1.0 m |
| HUD | hit marker 0.2 s, text size 28, crosshair 24 px, picked-up items named for 2 s at the bottom |
| Sound volumes (decided 2026-11-26, not judged by ear) | shot 0.3, reload 0.35, rocket 0.45, explosion 0.65, hit 0.35, death 0.45, respawn 0.3, jump 0.2, dash 0.3, match start and end 0.45, pickup 0.35 (launcher 0.45, from the dead 0.3), health kit used 0.35 |

## Platform (decided 2026-12-09, Retreat-Website build step 8)

- **The arena is played from the website.** The website's Play page frames the arena web build at
  `/builds/arena/index.html#play_token=<token>`; the engine reads and clears the fragment at launch and
  the first hello carries the token. The arena server is the same executable started with
  `RETREAT_PLATFORM_URL` (the website) and `RETREAT_PLATFORM_KEY` (the arena's server key from
  `retreat_site owner site.owner.server_key_create arena`; never committed, never in a file of this
  repository): it verifies every play token with the website (engine "Platform adapter and deferred
  identity") and lets the player in under the platform's per-game player id. Without the variables
  (`play.bat`, LAN play, every other check) nothing changes.
- **How the page finds the server:** the server runs with `--server-offer-file <builds dir>/arena/retreat-server.json`;
  the website serves it beside the build (no-store) and the page joins `https://<page host>:<port>`. So
  the arena server runs on the website's host (local and development use). A deployed site needs the
  address from the website instead; open until the cloud vendor is chosen.
- **What a player obtains (a placeholder, not an economy design):** module `match_rewards` (core, in
  `add_arena_plugins`; inert without a platform; generic: the items, trigger and recipients are this
  game's `arena_game.rs::match_rewards` config) declares one tradable item type, "Arena Champion Token"
  (`arena_champion_token`, schema 1), and grants one to the winner of each match (recipients `Winner`,
  `min_players` 1; a draw grants nothing), idempotent per run, match, item type and player. The
  game never touches balances. **No score reporting** to website boards yet (optional in step 8; left
  out to keep the step small: the engine's `PlatformCall::DeclareBoards` / `ReportScore` exist; what is
  missing is a generic module that decides which scores to report).
- **End-to-end check** `scripts/platform/end_to_end.mjs` (gate `platform:end_to_end`, a timing gate): a
  throwaway PostgreSQL and the website (`scripts/platform/website.mjs`: the Retreat-Website commit pinned
  there, fetched into `target/website/` and built into `target/website-target/`; `RETREAT_WEBSITE_DIR`
  uses a checkout of one's own), the arena key, the arena server (`scripts/platform/server.cmds`), headless
  Chrome through the website (sign up, Play form, three shots as `net.send rifle.fire` through `__retreat.command` in the frame: a headless frame gets no pointer lock),
  the server ends the match and grants the token, the inventory shows it, it is listed on the
  marketplace; a native client with the reused token is refused (`token_used`), and after the key is
  revoked one with a fresh token is refused (`server_key_revoked`). An expired token is covered by the
  engine's tests (a fake platform), because an expired signed token cannot be made cheaply. PNGs:
  `target/snapshots/platform/play_page.png`, `inventory.png`, `market.png`; logs `target/platform/`.
  Needs PostgreSQL's server binaries (`RETREAT_PG_BIN` or the usual places) and Chrome or Edge.
- **Hand test through the website: `play-site.bat`** (`scripts/platform/play_site.mjs`, decided 2026-12-10, website
  step 8 follow-up): builds (cargo, web build, the pinned website), starts PostgreSQL, the website on
  `127.0.0.1:8080` and the linked arena server, opens the default browser, prints the steps; Ctrl+C or closing the
  window stops all three. State lives in **`target/platform-site/`** (kept between runs, deleted by `cargo clean`):
  `postgres/data` (the cluster: accounts, items, listings), `postgres/arena-server-key.txt` (the arena key, made once
  by the owner command, replaced only when the site refuses it; never committed), `builds/` (`arena/` = `target/web`,
  `stub/`), `logs/`, `records/` (the engine's record store, `--records-dir`), `processes.json` (pids, so a start after a killed run stops the leftovers). PostgreSQL is
  started as `postgres` directly (not `pg_ctl start`, which detaches it), so closing the window ends it too; the
  next start recovers it. **Match length:** the real 180 s match by default (the real game); `--short` ends the
  first match 30 s after the first player appears (`scripts/platform/short_first_match.cmds`). Other options:
  `--no-browser`, `--no-build`, `--port <n>`. One copy of the website steps: `website.mjs` (shared with the
  end-to-end check). Pure parts (options, paths, arguments, text, key probe) in `play_site_plan.mjs`, tested by
  gate `platform:unit`; `--self-check` (gate `platform:play_site`, a timing gate) starts everything twice in a
  temporary state folder and checks the offer, the build, Play, an account surviving the restart, the kept key, and
  that everything stops.

## Status

Arena steps 1 to 7, the planned game is complete: animated, colored foxes walk the `graybox` arena and
fight timed free-for-all matches with a rifle and rockets, alone, on one computer or from browsers on
the local network (`play-lan.bat`). The server decides hits, deaths, scores and the match; the HUD
shows health, ammo, clock, kill feed, scoreboard and winner; weapons, hits, deaths, movement and the
match are heard. Players carry reserve ammunition and health kits (inventory and loot plan, steps L1 to L3: map pickups, launcher found on the map, death drops, pickup sounds and notices;
`../INVENTORY_LOOT_PLAN.md`). The server needs `--headless --no-render`. Not tried by hand or ear, or from a
second device.

## C++ game (`game/`, migration task A1, 2026-12-15)

The Rust game above stays frozen beside it until cutover. Root `../CLAUDE.md` "C++ rules" apply. The
Dungeon-Crawler C++ game copies this structure.

**Layout** (the shape Forge's generator gives a project, `../Retreat-Forge/CLAUDE.md` "C++ generator"):

- `game/{coresdk,engine,modules}.pin`: the three checkouts. CoreSDK must be the one the engine and Modules pin.
- `game/{CMakeLists.txt,CMakePresets.json,retreat_deps.cmake,vcpkg.json,app/}`, `game/retreat_game_modules/`,
  `.clang-format`, `.clang-tidy`, `scripts/cpp/cpp.mjs`: copied from a Forge-generated project; change the
  template in Forge, not these by hand. `retreat_game_modules` lists and installs the modules in order.
- `game/retreat_game_rules/`: everything that is this game's. `src/game.cpp` (`configure_game`: module
  configs, map, camera, sky, lights, solo player), `src/optional_glue.cpp`, `tests/` (one test executable,
  with the full-match preset check in `net_play*`). Numbers live where `src/arena_game.rs` has them.
- `game/retreat_game_rules/optional/<id>/`: one optional module's config, pickups and tests. Never include
  one from the core: `optional_glue.cpp` is the only file that names them, and Forge regenerates it.
- `template.json`: beside the Rust keys, `modules` (every game's modules, in order), `copy`, per optional
  module `cpp_directory`, `setup`, `setup_header`, and `scripts.cpp_prefix`.
- **Platform and website (task A2, 2026-12-16).** The adapter is the engine's (`retreat_engine_site`, linked by
  the same two variables); this game only configures what a winner gets (`match_rewards()` in `game.cpp`), so there
  is no platform code in `game/`. Differences from "Platform" above (the Rust one): the server holds one WebSocket to
  the website and its offer is `{"server_id"}` (engine "C++ website link"), a native client joins
  `--connect http://127.0.0.1:<port>` (no certificate), and the build players get is `web-release` in
  `target/web_release`, with compressed copies the website serves.
  - **Website install ("upload"):** copy that folder to `<RETREAT_BUILDS_DIR>/arena/` and start the server with
    `--server-offer-file <RETREAT_BUILDS_DIR>/arena/retreat-server.json`. Nothing is deployed anywhere.
  - **Gates** (`scripts/platform/`, `--cpp` picks the C++ game in `game_build.mjs`): `cpp_platform_requests` (the
    server's platform calls equal `migration/reference/platform/requests.json` byte for byte),
    `cpp_platform_end_to_end` (sign up, Play, join through the relay, compressed download, three shots, win, the
    token in the inventory and on the market, rejoin after a cut connection, reused token and revoked key refused) and
    `cpp_platform_play_site` (`play-site.bat --cpp` started twice).

**Scripts.** C++ runs the same `scripts/verify/*.cmds`. Where C++ needs other lines (a re-recorded physics
hash, a timing difference explained in `migration/parity.md`), add `cpp_<name>.cmds` beside it (simulation:
`cpp_simulation/<name>.cmds`); `scripts/verify/cpp_lists.mjs` picks it up, the Rust gates and
`combinations` skip `cpp_*`, and Forge gives a project the variant under the plain name. The network check
is `scripts/verify/cpp_net_arena/run.mjs [--browser]` (same `network/*.cmds`; every process's log and exit
code are kept in `target/checks/cpp_net_arena-*/`).

**Play a real press on a release build.** `scripts/game.mjs` of a generated project starts `native-release`: a
debug build's slow frames stretch one click over two or three shots.

**Commands.** `node scripts/cpp/cpp.mjs build|test <preset>`; the game is
`game/build/<preset>/app/arena.exe` (assets copied beside it). All gates: `scripts/verify/all.mjs` (`cpp_*`).
C++ snapshots: `target/snapshots/cpp/`.

## Rules without a fast test (task Q4b, 2026-12-20)

Every automated test takes at most 0.1 s (root `CLAUDE.md`). In a debug build the engine ticks a server in 0.27 ms but
each network client in about 1.4 ms (2.9 ms per tick with two clients for 43 entities), so a network test has room for
about 25 to 40 ticks. `net_play.cpp` therefore runs on a short clean link (`quick_link`), joins only until the clients
have their characters, and `game_app` shortens the game's times (respawn 0.2 s, spawn protection 0.05 s, match 2 s, result
0.2 s, rifle interval and reload 0.03 and 0.05 s; production defaults are unchanged); one client is used wherever player 0
is enough. Every wait is a bounded `run_until` on the state. What no longer has a test (Measured again on engines d7ea95f and d931fa2: the original tests still take 61 to 81 s (one walk test 1.0 s on both), the cost is the engine's client tick (`read_replicated_state`, `World::is_alive` per value), reported to Q4a. Closed (no further engine round): the deleted tests are in git at commit 2bafbe79f93e29463fa517fdc64567c0b61a9bf2, files `game/retreat_game_rules/tests/net_play_test.cpp` and `optional/*/tests/*.cpp`. Restore them when the engine ticks a client in about a tenth of today's time):

- **`ArenaPreset.FullMatch`** (the whole 180 s match over a lossy link, each optional module's part, sounds heard on a
  client, HUD banner and score row, the next match): about 34 s at any setting. Its parts that fit are tests of their own
  (damage, death, score, respawn, match end, winner, restart, predicted timers).
- **Every lossy-link flow** (`bad_link`, 8 ticks latency with 8 % loss): clients agreeing after damage and walking, a
  lag-compensated shot at a running target (`a_shot_at_a_running_target_hits_what_the_shooter_saw`), the loot flow, the
  inventory flow. A bug that shows only with loss or long latency is not covered here (the engine's own network tests and
  Retreat-Modules' `NetHarness` tests cover loss).
- **Holding fire until a kill** (rifle over the network, 5 hits, the victim's respawn and ammo refill) and **walking
  through a dead body**.
- **Walking with a jump, a dash and a look turn** (agreement of all three on every machine): the walk test only walks.
- **Loot**: the other player taking a death drop, what did not fit staying, drops ending with a new match.
- **Inventory**: the lossy resend of a lost `inventory.use`.
- **Projectile launcher** (rocket predicted once, the server's blast, a restart with a rocket in flight): no fast
  network test of it remains.
- **Second client**: most tests have only player 0; the two-client tests are `a_shot_clearly_above_a_fox_misses`.
- `scripts/platform/play_site_plan.test.mjs` is a `node --test` file, measured separately.
