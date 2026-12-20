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

## Play on this computer (a server and a window)

```powershell
.\play.bat
```

Builds the C++ game (the first time takes a while), then runs a server and one window; `.\play.bat -ClientCount 2` opens two,
so you can fight someone. Closing every window stops the server. With nobody else there, it is for looking around.

## Play on the local network (browsers)

```powershell
.\play-lan.bat
```

It builds the game and its browser page (the first time takes several minutes), then runs the server, which serves the page. Then:

1. If Windows asks about the firewall, allow the app on **Private networks**.
2. On each device on the same network, open the address the window prints (for example `http://192.168.1.20:8443/`) in Chrome or
   Edge.

The page joins by itself. Ctrl+C stops the server. If the printed address is wrong (a VPN), pass the computer's address:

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
(in `target\platform-site`; deleting `target` deletes them). It needs PostgreSQL installed (its programs
are used; the PostgreSQL service and its password are not).

## Checks

Only automated tests are checks: `node scripts/verify/all.mjs --fast` while working (the check queue runs the whole list; the
gate list is `scripts/verify/all.mjs`). The picture scripts in `scripts/verify/*.cmds` are tools; run one natively with
`node scripts/verify/all.mjs --only cpp_verify:walk` and open the PNGs in `target/snapshots/cpp/`.

## Leaving modules out

The rockets, the inventory and the loot are optional ([template.json](template.json)): without the
rockets there is only the rifle; without items ammunition has no end; with an inventory but no loot,
players start with the rocket launcher. Retreat-Forge generates a project with the choices you make.
