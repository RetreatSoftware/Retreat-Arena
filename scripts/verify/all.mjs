#!/usr/bin/env node
// Every check of Retreat-Arena, in parallel lanes: THE gate list of this repository (the one place;
// CLAUDE.md points here instead of repeating it). The runner is the engine's
// `scripts/checks/run_checks.mjs`, loaded from the engine checkout Cargo.lock pins
// (`scripts/web/engine_checkout.mjs`), as Dungeon-Crawler does; its header lists every option.
//
//   node scripts/verify/all.mjs                    the full check (the check queue runs it)
//   node scripts/verify/all.mjs --fast [--verify walk] [-- <cargo test args>]   while working
//   node scripts/verify/all.mjs --list             the plan
//
// To try an engine runner before Cargo.lock pins it, set RETREAT_ENGINE_SCRIPTS to that engine
// checkout's `scripts` folder.
//
// Timing gates run last, one at a time, only when a changed file can affect what they prove (the
// root CLAUDE.md; `whenChanged` below is the one mapping): the network check (native and browser
// client), the website end-to-end check (scripts/platform/end_to_end.mjs, website build step 8), the
// setup of the hand-test launcher play-site.bat (play_site.mjs --self-check) and
// the module selections (scripts/combinations/check.mjs, about 15 minutes; not a timing check, but it
// builds six copies of the game and is needed only when src/, template.json, Cargo.toml or a script
// changed, Arena CLAUDE.md).

import { join, resolve } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

import { ARENA_ROOT, engineCheckout } from "../web/engine_checkout.mjs";

const EXE = resolve(ARENA_ROOT, "target", "debug", process.platform === "win32" ? "retreat_arena.exe" : "retreat_arena");
const ASSET_ENV = { BEVY_ASSET_ROOT: ARENA_ROOT };
/** What the game is made of: a change here can change anything a timing check proves. */
const GAME = ["src/**", "Cargo.toml", "Cargo.lock", "assets/**"];
const WEB = ["scripts/web/**"];

export const ARENA_GATES = [
  { name: "fmt", pool: "tool", mode: "both", run: ["cargo", "fmt", "--all", "--check"] },
  { name: "sounds", pool: "tool", run: ["node", "scripts/sounds/generate.mjs", "--check"] },
  // The pure parts of the website launcher play-site.bat (scripts/platform/play_site_plan.mjs).
  { name: "platform:unit", pool: "tool", mode: "both", run: ["node", "--test", "scripts/platform/play_site_plan.test.mjs"] },
  { name: "build", pool: "cargo", uses: ["target-debug"], run: ["cargo", "build"] },
  { name: "test", pool: "cargo", mode: "both", uses: ["target-debug"], run: ["cargo", "test"], fastArgs: [] },
  { name: "clippy", pool: "cargo", uses: ["target-debug"], run: ["cargo", "clippy", "--all-targets", "--", "-D", "warnings"] },
  // In --fast runs; a full run skips it: the web build compiles the game for wasm32 (`coveredBy`).
  { name: "wasm32", pool: "cargo", mode: "both", coveredBy: "web_build", uses: ["target-wasm32-debug"], run: ["cargo", "check", "--target", "wasm32-unknown-unknown"] },
  { name: "web_build", pool: "cargo", uses: ["target-wasm32-web-dev"], run: ["node", "scripts/web/build.mjs"] },
  {
    each: { dir: "scripts/verify", suffix: ".cmds" },
    name: "verify:{stem}",
    pool: "native",
    needs: ["build"],
    env: ASSET_ENV,
    run: [EXE, "--headless", "--commands", "{file}"],
  },
  // Rules and timers with nothing to see: no GPU (Arena CLAUDE.md).
  {
    each: { dir: "scripts/verify/simulation", suffix: ".cmds" },
    name: "simulation:{stem}",
    pool: "native",
    needs: ["build"],
    env: ASSET_ENV,
    run: [EXE, "--headless", "--no-render", "--commands", "{file}"],
  },
  // Every picture script in the browser build too (local gate since 2026-11-27; on the GPU it is fast).
  {
    each: { dir: "scripts/verify", suffix: ".cmds" },
    name: "browser:{stem}",
    pool: "browser",
    needs: ["web_build"],
    run: ["node", "scripts/web/run_in_browser.mjs", "{file}", "--timeout", "900"],
  },
  {
    name: "net:native",
    pool: "timing",
    needs: ["build"],
    run: ["node", "scripts/verify/network/run.mjs"],
    whenChanged: { paths: [...GAME, "scripts/verify/network/**"], except: [] },
  },
  {
    name: "net:browser",
    pool: "timing",
    needs: ["build", "web_build"],
    run: ["node", "scripts/verify/network/run.mjs", "--browser"],
    whenChanged: { paths: [...GAME, ...WEB, "scripts/verify/network/**"], except: [] },
  },
  {
    name: "platform:end_to_end",
    pool: "timing",
    needs: ["build", "web_build"],
    run: ["node", "scripts/platform/end_to_end.mjs", "--timeout", "1500"],
    whenChanged: { paths: [...GAME, ...WEB, "scripts/platform/**"], except: [] },
    timeoutSeconds: 1800,
  },
  // play-site.bat's setup, twice in a temporary state folder (play_site.mjs --self-check).
  {
    name: "platform:play_site",
    pool: "timing",
    needs: ["build", "web_build"],
    run: ["node", "scripts/platform/play_site.mjs", "--self-check", "--no-build"],
    whenChanged: { paths: [...GAME, ...WEB, "scripts/platform/**", "play-site.bat"], except: [] },
    timeoutSeconds: 900,
  },
  {
    name: "combinations",
    pool: "timing",
    needs: ["build"],
    uses: ["target-debug"],
    run: ["node", "scripts/combinations/check.mjs"],
    whenChanged: { paths: ["src/**", "template.json", "Cargo.toml", "scripts/verify/**"], except: [] },
    timeoutSeconds: 3600,
  },
];

/** The engine's scripts folder: the pinned checkout's, or RETREAT_ENGINE_SCRIPTS to try another. */
function engineScripts() {
  const override = process.env.RETREAT_ENGINE_SCRIPTS;
  if (override) {
    console.log(`arena checks: using the engine runner in ${override} (RETREAT_ENGINE_SCRIPTS), not the pinned one`);
    return override;
  }
  return join(engineCheckout(), "scripts");
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const { runChecks } = await import(pathToFileURL(join(engineScripts(), "checks", "run_checks.mjs")).href);
  const code = await runChecks({
    root: ARENA_ROOT,
    entries: ARENA_GATES,
    argv: process.argv.slice(2),
    title: "arena checks",
    pictureFolders: ["target/snapshots", "target/snapshots/web", "target/snapshots/platform", "target/combinations"],
  });
  process.exit(code);
}
