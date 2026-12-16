#!/usr/bin/env node
// Every check of Retreat-Arena, in parallel lanes: THE gate list of this repository (the one place;
// CLAUDE.md points here instead of repeating it). The runner is the engine's
// `scripts/checks/run_checks.mjs`, from `RETREAT_CHECKS_DIR` (the check queue sets it) or the engine
// checkout beside this repository; its header lists every option.
//
//   node scripts/verify/all.mjs                    the full check (the check queue runs it)
//   node scripts/verify/all.mjs --fast [--verify walk] [-- <cargo test args>]   while working
//   node scripts/verify/all.mjs --list             the plan
//
// The C++ gates (`game/`, names starting `cpp_`) use `scripts/cpp/cpp.mjs`; their lists are in
// `cpp_lists.mjs`. The other gates are those of the frozen Rust game and are skipped when no Rust input
// changed.
//
// Timing gates run last, one at a time, only when a changed file can affect what they prove (the
// root CLAUDE.md; `whenChanged` below is the one mapping): the network check (native and browser
// client), the website end-to-end check (scripts/platform/end_to_end.mjs, website build step 8), the
// setup of the hand-test launcher play-site.bat (play_site.mjs --self-check), their C++ versions
// (`cpp_platform_*`, which also compares the server's platform requests with the Rust reference) and
// the module selections (scripts/combinations/check.mjs, about 15 minutes; not a timing check, but it
// builds six copies of the game and is needed only when src/, template.json, Cargo.toml or a script
// changed, Arena CLAUDE.md).

import { existsSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

import { CPP_WEB_RELEASE_DIR, cppWebPageArguments, engineFolder } from "../platform/game_build.mjs";
import { CPP_PICTURE_SCRIPTS, CPP_SIMULATION_FOLDERS, CPP_SIMULATION_MATH, CPP_SIMULATION_SCRIPTS } from "./cpp_lists.mjs";

const SELF = fileURLToPath(import.meta.url);
const ARENA_ROOT = resolve(SELF, "..", "..", "..");

/** The shared runner's folder: `RETREAT_CHECKS_DIR`, else the engine checkout beside this repository or a parent. */
function checksFolder() {
  const set = process.env.RETREAT_CHECKS_DIR;
  if (set && existsSync(join(set, "run_checks.mjs"))) return set;
  for (let folder = ARENA_ROOT; folder !== dirname(folder); folder = dirname(folder)) {
    const found = join(folder, "Retreat-Engine-3D", "scripts", "checks");
    if (existsSync(join(found, "run_checks.mjs"))) return found;
  }
  throw new Error(`no check runner: clone Retreat-Engine-3D beside ${ARENA_ROOT} or set RETREAT_CHECKS_DIR to its scripts/checks`);
}

const load = (file) => import(pathToFileURL(join(checksFolder(), file)).href);
const { cppGates } = await load("cpp_gates.mjs");

const ENGINE = engineFolder(ARENA_ROOT).replaceAll("\\", "/");
/** The C++ game, in its build folder (the assets are beside it). */
const CPP_APP = "game/build/native-debug/app/arena.exe";

const cppScript = (kind, extra, pool) => ({ stem, script }) => ({
  name: `cpp_${kind}:${stem}`,
  pool,
  needs: ["cpp_native"],
  run: [CPP_APP, "--headless", ...extra, "--commands", script],
});

/** One picture script in the C++ web build, on one graphics backend. */
const cppBrowserPictures = (stem, backend) => `target/snapshots/web_cpp_${stem}_${backend}`;
const CPP_BROWSER_PICTURES = CPP_PICTURE_SCRIPTS.flatMap(({ stem }) => ["webgpu", "webgl2"].map((backend) => cppBrowserPictures(stem, backend)));
const cppBrowserCheck = ({ stem, script }, backend) => ({
  name: `cpp_browser:${stem}:${backend}`,
  pool: "browser",
  needs: ["cpp_web_page"],
  run: ["node", `${ENGINE}/scripts/web/run_in_browser.mjs`, script, "--web-dir", "target/web_cpp", "--snapshot-dir", cppBrowserPictures(stem, backend), "--timeout", "900", "--query", `gpu=${backend}`],
});

/** A server, a moving client and a watching client in real time; `client` is where the watching one runs. */
const cppNetworkGate = (client) => ({
  name: `cpp_net_arena:${client}`,
  pool: "timing",
  needs: ["cpp_native", "cpp_web_page"],
  run: ["node", "scripts/verify/cpp_net_arena/run.mjs", ...(client === "browser" ? ["--browser"] : [])],
  whenChanged: { paths: ["game/**", "assets/**", "scripts/verify/network/**", "scripts/verify/cpp_net_arena/**"], except: [] },
});

/** The arena server, the website and a browser in real time: the C++ game played through the website (A2). */
const cppPlatformGate = (name, args, extra = {}) => ({
  name: `cpp_platform_${name}`,
  pool: "timing",
  needs: ["cpp_native", "cpp_web_release_page"],
  run: ["node", ...args],
  whenChanged: { paths: ["game/**", "assets/**", "scripts/platform/**", "play-site.bat"], except: [] },
  ...extra,
});

export const CPP_GATES = [
  ...cppGates({ simulationMath: CPP_SIMULATION_MATH, simulationFolders: CPP_SIMULATION_FOLDERS }),
  ...CPP_PICTURE_SCRIPTS.map(cppScript("verify", [], "native")),
  ...CPP_SIMULATION_SCRIPTS.map(cppScript("simulation", ["--no-render"], "native")),
  { name: "cpp_web_page", pool: "tool", minRisk: "high", needs: ["cpp_web"], run: ["node", `${ENGINE}/scripts/web/build_web.mjs`, "--cpp", "web-dev", "--app", "arena", "--title", "Arena", "--build-dir", "game/build/web-dev/app", "--assets", "assets", "--no-build"] },
  ...CPP_PICTURE_SCRIPTS.flatMap((picture) => [cppBrowserCheck(picture, "webgpu"), cppBrowserCheck(picture, "webgl2")]),
  cppNetworkGate("native"),
  cppNetworkGate("browser"),
  // The page as players get it (size-optimized, with its compressed copies), for the website gates.
  { name: "cpp_web_release_page", pool: "tool", minRisk: "high", needs: ["cpp_release_web"], run: ["node", `${ENGINE}/scripts/web/build_web.mjs`, ...cppWebPageArguments("web-release", CPP_WEB_RELEASE_DIR), "--no-scripts"] },
  // The exact platform API calls of the arena server, against migration/reference/platform/requests.json.
  cppPlatformGate("requests", ["scripts/platform/cpp_requests.mjs"], { needs: ["cpp_native"], timeoutSeconds: 600 }),
  cppPlatformGate("end_to_end", ["scripts/platform/end_to_end.mjs", "--cpp", "--timeout", "1500"], { timeoutSeconds: 1800 }),
  cppPlatformGate("play_site", ["scripts/platform/play_site.mjs", "--cpp", "--self-check", "--no-build"], { timeoutSeconds: 900 }),
];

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
    each: { dir: "scripts/verify", suffix: ".cmds", exclude: ["cpp_*.cmds"] },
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
    each: { dir: "scripts/verify", suffix: ".cmds", exclude: ["cpp_*.cmds"] },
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

/** The frozen Rust game's gates that only a Rust input can change the result of (`rust_inputs.mjs`). */
export const RUST_GATES = ["fmt", "build", "test", "clippy", "wasm32", "web_build", "verify:", "simulation:", "browser:", "net:", "platform:end_to_end", "platform:play_site", "combinations"];

if (process.argv[1] && resolve(process.argv[1]) === SELF) {
  const { runChecks } = await load("run_checks.mjs");
  const code = await runChecks({
    root: ARENA_ROOT,
    entries: [...ARENA_GATES, ...CPP_GATES],
    frozenRust: RUST_GATES,
    argv: process.argv.slice(2),
    title: "arena checks",
    pictureFolders: ["target/snapshots", "target/snapshots/web", "target/snapshots/platform", "target/combinations", "target/snapshots/cpp", ...CPP_BROWSER_PICTURES],
  });
  process.exit(code);
}
