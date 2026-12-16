# C++ Arena compared with the frozen Rust Arena (migration task A1, 2026-12-15)

Rust reference: `migration/reference/` (its README). C++: `game/`, pictures in `target/snapshots/cpp/`.
Windows 11, AMD Radeon RX 7600.

## Pictures

All 50 reference pictures of the full game (`reference/scripts/`, without `reduced/`) were put side by side with the C++ ones and looked at (every script in
`scripts/verify/` that draws, including `visuals` and `colors`, the character visuals). Mean difference per
channel, of 255: 0.66 to 1.54 (edge smoothing and shadow edges of a different renderer), except
`rockets_walked_through` 1.89, `match_scoreboard_held` 1.71, `match_result` 1.94, `match_scoreboard_full`
2.85 and `match_result_full` 3.06 (text rasterizing over larger text areas; same words, columns and colors).

## Differences found and fixed (engine)

1. **Stairs slowed a character.** A walking character touched each riser's edge a tick early and lost speed:
   about 2.5 m behind Rust over `walk.cmds`, which then missed the high platform.
2. **Camera against a wall.** A shape cast starting in touch hit at distance 0, so the camera ended 0.18 m
   from the head instead of 0.66 m (`wall_backed`, `wall_facing_away`, `walk_wall_camera`).
3. **Scoreboard columns.** UI labels collapsed runs of spaces (`Red 1 1 0` instead of columns).

## Differences kept

| Where | Difference | Why |
|---|---|---|
| `scripts/verify/cpp_walk.cmds` | `assert.state_hash 0x72055014016bd6b2` (Rust `0x4a59c0fb64689990`) | C++ physics hashes are re-recorded (migration plan, section 3); positions match the Rust run |
| `scripts/verify/cpp_simulation/sounds.cmds` | the hit sound is asserted before the rifle's line | The hit sound is 0.09 s long. Rust starts it later (its clip loads on first use), so it still plays one line later there |
| `commands.txt` | C++ registers more commands (`light.*`, `render.*`, `net.drop_link`, ...) | Engine additions; every Rust command id is registered (`wait` belongs to the script runner) |

## Simulation, commands and network

- Every `scripts/verify/*.cmds` and `simulation/*.cmds` passes natively (with the two variants above).
- Browser: every picture script in WebGPU and WebGL2 (gates `cpp_browser:*`).
- Network: `scripts/verify/cpp_net_arena/run.mjs`, native clients and with a browser client, using the Rust
  `network/*.cmds` unchanged.
- The full-match preset check (`arena_preset_full_match`; in C++ `ArenaPreset.FullMatch`) is ported in `game/retreat_game_rules/tests/`.
- A project Forge creates from this template builds and passes its scripts, with every module and with
  `rockets=off items=none`.

## Network match pictures

The 13 client B pictures of `reference/multiprocess/network/` against the C++ network check: same scene, HUD,
kill feed, scoreboard and winner in all of them. Mean difference 1.5-3.7 natively (the respawned player may
face another way: real time) and 6-12 in the browser (a different window shape; same content, looked at).

The `native-debug` build counts 164-200 late inputs per match (Rust 23-30, three runs each; `native-release` 10-14).
It also fired two or three shots for one `input.tap`, because the tapped button stayed down for every tick of a long
frame; fixed in A2 (a tap is down for one tick; Rust releases it after the frame, like the old C++). A real press
still lasts whole frames, in both builds, so Forge's Play runs `native-release`. Checked by hand on a Forge-made
project started with `node scripts/game.mjs play`: 8 mouse presses of 80 ms fired 8 shots. A press that goes down and
up within one frame (seen once with an instant synthetic click) fires nothing, in the C++ game.

## Platform and website (task A2, 2026-12-16)

The server makes the same platform calls as the Rust one (gate `cpp_platform_requests`: method, path, key, content
type and body; only the run id differs). Kept differences:

| Where | Difference | Why |
|---|---|---|
| Connection setup | The server also opens `GET /api/v1/game/relay` (WebSocket) with its key; the offer file is `{"server_id"}`, not port and certificate hash | WebRTC through the website's relay (plan section 6, task N6) |
| Native client | `--connect http://...`, no `--cert-hash` | same |
| Web downloads | `.br` and `.gz` copies | Rust wrote `.br` only and served the LAN page over HTTPS; the C++ LAN page is plain HTTP, where Chrome takes no Brotli |

## Not compared

- The reduced-module reference script `verify/reduced/rockets_unlimited.cmds` failed on the Rust build when
  run alone (reference README).
