# Reference output of the frozen Rust arena (migration task G)

Rust commit `cbcf165` (modules as its `Cargo.lock` pins, `49c1c9f1`). Captured 2026-12-11 on Windows 11,
Ryzen 5 7600, AMD Radeon RX 7600 (driver 26.11.2), Vulkan.

| Folder | Proves | Produced by | Used by |
|---|---|---|---|
| `scripts/` | every `.cmds` script: log, asserted values and hashes, snapshots | `retreat_arena --headless [--no-render] --commands <script>`, `BEVY_ASSET_ROOT=.` | C++ arena task (A1), S gate |
| `multiprocess/network/` | server and clients playing a match | `node scripts/verify/network/run.mjs` | C++ network and arena tasks |

`scripts/results.json` lists each script's exit code, seconds and images.

- **Images are JPEG quality 90 converted from the PNGs** (full 1280x720), for side-by-side review only. Hashes
  and asserted values in the logs are exact; physics hashes are re-recorded by C++.
- Failed on the frozen build when run alone (each needs another build or a harness):
  `verify/reduced/rockets_unlimited.cmds` (needs the reduced module build), `package_check/player.cmds`,
  `platform/denied_client.cmds`, `platform/server.cmds` (never exits without the website harness; stopped),
  `platform/short_first_match.cmds` (timed out at 900 s).
- Not captured: the platform end-to-end check (needs the website), module combinations, browser runs.

Also: `commands.txt` (every registered command id) and `platform/`: the exact requests the arena server sends to
the website, against a local fake (`server.cmds`, `client.cmds`; clients 1-4 with `--identity-token`).
`requests.json` holds method, path, headers, body and the canned answer (allow, 401 error body, non-JSON, 403
empty, grant 503 then 200); `server.log` shows each decision. The key and tokens are fake. Not covered: item
consume/list, boards and scores (the arena sends none).
