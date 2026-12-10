# Retreat Arena

A third-person arena shooter built with the [Retreat engine](https://github.com/RetreatSoftware/Retreat-Engine-3D)
and [Retreat modules](https://github.com/RetreatSoftware/Retreat-Modules): two to eight foxes in their
own colors fight timed free-for-all matches with a rifle and rockets, with sound, on one computer or
over the local network. Asset credits: [assets/CREDITS.md](assets/CREDITS.md).

All commands are PowerShell, run from this folder.

## How to play

| | |
|---|---|
| Mouse | look (the first click takes the mouse, Escape releases it) |
| W A S D | move; Shift sprint, Space jump, Ctrl dash |
| Left mouse (hold) | rifle |
| Right mouse (hold) | rockets (they fly, so aim ahead of someone running) |
| R | reload (from the reserve shown as `+n`) |
| E | use a health kit (restores 50) |
| Q | swap shoulder |
| Tab (hold) | scoreboard |

Five rifle hits kill, or one direct rocket and one rifle hit; you come back after 3 seconds. A match
lasts three minutes; the winner is shown for eight seconds, then the next match starts. Every life
starts with the rifle, 60 spare rounds and one health kit. Nothing is kept after a death or a match.

## Loot

Walk over a turning box to pick it up. The screen names what you got, and everyone near hears it. A
box you have no room for stays (you carry at most 120 rifle rounds, 8 rockets and 3 health kits).

| Box | Gives | Where | Back after |
|---|---|---|---|
| green cube | 1 health kit | 4 places | 15 s |
| yellow crate | 30 rifle rounds | 4 places | 15 s |
| orange bar | 4 rockets | east and west | 20 s |
| long violet bar | rocket launcher (loaded) and 4 rockets | the high platform | 30 s |
| white cube | what a dead player carried | where they fell | gone after 20 s |

You need the launcher to fire rockets.

## Play alone

```powershell
cargo run
```

There is nobody to shoot at: it is for looking around.

## Play on this computer (a server and two windows)

```powershell
.\play.bat
```

Closing both windows stops the server.

## Play on the local network (browsers)

```powershell
.\play-lan.bat
```

It builds the web version (the first time takes several minutes; needs Node,
`rustup target add wasm32-unknown-unknown` and `wasm-bindgen-cli`), then runs the server, which
serves the game's page. Then:

1. If Windows asks about the firewall, allow the app on **Private networks** (other devices need TCP
   port 8443 and UDP port 5000).
2. On each device on the same network, open the address printed after `players on this network open`
   (for example `https://192.168.1.20:8443/`) in Chrome or Edge. On this computer
   `https://localhost:8443/` also works.
3. The browser warns that the certificate is not trusted (the server made it): choose **Advanced**,
   then **Proceed**. Nothing is installed. The warning comes back after every server restart.

The page joins by itself. Ctrl+C stops the server. After changing the game, run `play-lan.bat` again.
If the printed address is wrong (a VPN), pass the computer's address:

```powershell
.\play-lan.bat -LanAddress 192.168.1.20
```

## Play through the website (accounts, items, marketplace)

```powershell
.\play-site.bat
```

Builds what is needed, starts the Retreat website on this PC with the arena, and opens it in your
browser (use Chrome or Edge). Sign up, open Games > Arena > Play, and win a match (alone, you win when
the clock ends): your inventory then holds an **Arena Champion Token**, which you can list on the
Market. Balances are test balances with no value. `.\play-site.bat --short` ends the first match 30
seconds after you appear instead of after three minutes.

Ctrl+C (then `Y`) or closing the window stops everything. Accounts and items stay for the next start
(in `target\platform-site`; `cargo clean` deletes them). It needs PostgreSQL installed (its programs
are used; the PostgreSQL service and its password are not).

## Package for players

One folder, `dist`, to copy to the Windows PC that hosts the game: a smaller browser game (release
build, compressed) and its server, which need neither Rust nor Node there. Both are release builds,
so the first time takes long (about 30 minutes); it needs `cargo install wasm-opt --locked` besides
the tools of `play-lan.bat`, and lists what is missing before it builds.

```powershell
node scripts/package.mjs
```

On the host, `start-server.bat` in that folder starts the server; the folder's own README says what
players see. `--out <folder>` puts the package elsewhere.

## Start the parts by hand

1. Server (leave it running). It prints `listening on UDP port 5000 certificate-hash <hash>`; the
   hash changes every start.

```powershell
cargo run -- --headless --no-render --server 5000
```

2. Each player, in another terminal (replace `HASH`):

```powershell
cargo run -- --connect https://127.0.0.1:5000 --cert-hash HASH
```

## Checks

Pictures are written to `target/snapshots/` (browser: `target/snapshots/web/`). `cargo test`
includes the preset check `arena_preset_full_match`: a whole match over a lossy link.

```powershell
cargo run -- --headless --commands scripts/verify/walk.cmds
```

```powershell
cargo run -- --headless --commands scripts/verify/arena_map.cmds
```

```powershell
cargo run -- --headless --commands scripts/verify/visuals.cmds
```

```powershell
cargo run -- --headless --commands scripts/verify/colors.cmds
```

```powershell
cargo run -- --headless --commands scripts/verify/combat.cmds
```

```powershell
cargo run -- --headless --commands scripts/verify/wall.cmds
```

```powershell
cargo run -- --headless --commands scripts/verify/rockets.cmds
```

```powershell
cargo run -- --headless --commands scripts/verify/match.cmds
```

```powershell
cargo run -- --headless --commands scripts/verify/inventory.cmds
```

```powershell
cargo run -- --headless --commands scripts/verify/loot.cmds
```

```powershell
cargo run -- --headless --no-render --commands scripts/verify/simulation/sounds.cmds
```

```powershell
cargo run -- --headless --no-render --commands scripts/verify/simulation/health_match.cmds
```

```powershell
node scripts/verify/network/run.mjs
```

```powershell
node scripts/web/build.mjs
```

```powershell
node scripts/web/run_in_browser.mjs scripts/verify/walk.cmds
```

```powershell
node scripts/verify/network/run.mjs --served-page
```

## Leaving modules out

The rockets, the inventory and the loot are optional ([template.json](template.json)): without the
rockets there is only the rifle; without items ammunition has no end; with an inventory but no loot,
players start with the rocket launcher. To check every combination:

```powershell
node scripts/combinations/check.mjs
```
