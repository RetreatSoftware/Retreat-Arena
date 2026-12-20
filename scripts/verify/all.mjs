#!/usr/bin/env node
// Every check of Retreat-Arena, in parallel lanes: THE gate list of this repository (the one place;
// CLAUDE.md points here instead of repeating it). The runner is the engine's
// `scripts/checks/run_checks.mjs`, from `RETREAT_CHECKS_DIR` (the check queue sets it) or the engine
// checkout beside this repository; its header lists every option.
//
//   node scripts/verify/all.mjs                    the full check (the check queue runs it)
//   node scripts/verify/all.mjs --fast             while working: the tests a change can reach
//   node scripts/verify/all.mjs --list             the plan
//
// The C++ gates (`game/`, names starting `cpp_`) use `scripts/cpp/cpp.mjs`; their lists are in `cpp_lists.mjs`.
//
// Timing gates run last, one at a time, only when a changed file can affect what they prove (the
// root CLAUDE.md; `whenChanged` below is the one mapping): the network check (native and browser
// client), the website end-to-end check (scripts/platform/end_to_end.mjs, website build step 8), the setup of the
// hand-test launcher play-site.bat (play_site.mjs --self-check) and the comparison of the server's platform requests
// with the frozen Rust server's reference (`migration/reference/platform`): the `cpp_platform_*` gates.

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
  { name: "cpp_web_page", pool: "tool", needs: ["cpp_web"], run: ["node", `${ENGINE}/scripts/web/build_web.mjs`, "--cpp", "web-dev", "--app", "arena", "--title", "Arena", "--build-dir", "game/build/web-dev/app", "--assets", "assets", "--no-build"] },
  ...CPP_PICTURE_SCRIPTS.flatMap((picture) => [cppBrowserCheck(picture, "webgpu"), cppBrowserCheck(picture, "webgl2")]),
  cppNetworkGate("native"),
  cppNetworkGate("browser"),
  // The page as players get it (size-optimized, with its compressed copies), for the website gates.
  { name: "cpp_web_release_page", pool: "tool", needs: ["cpp_release_web"], run: ["node", `${ENGINE}/scripts/web/build_web.mjs`, ...cppWebPageArguments("web-release", CPP_WEB_RELEASE_DIR), "--no-scripts"] },
  // The exact platform API calls of the arena server, against migration/reference/platform/requests.json.
  cppPlatformGate("requests", ["scripts/platform/cpp_requests.mjs"], { needs: ["cpp_native"], timeoutSeconds: 600 }),
  cppPlatformGate("end_to_end", ["scripts/platform/end_to_end.mjs", "--timeout", "1500"], { timeoutSeconds: 1800 }),
  cppPlatformGate("play_site", ["scripts/platform/play_site.mjs", "--self-check", "--no-build"], { timeoutSeconds: 900 }),
];

/** Tool gates (not tests, started by name): the sounds' generator check and the pure parts of play-site.bat. */
export const TOOL_GATES = [
  { name: "sounds", pool: "tool", run: ["node", "scripts/sounds/generate.mjs", "--check"] },
  { name: "platform:unit", pool: "tool", mode: "both", run: ["node", "--test", "scripts/platform/play_site_plan.test.mjs"] },
];

if (process.argv[1] && resolve(process.argv[1]) === SELF) {
  const { runChecks } = await load("run_checks.mjs");
  const code = await runChecks({
    root: ARENA_ROOT,
    entries: [...TOOL_GATES, ...CPP_GATES],
    argv: process.argv.slice(2),
    title: "arena checks",
    pictureFolders: ["target/snapshots/platform", "target/snapshots/cpp", ...CPP_BROWSER_PICTURES],
  });
  process.exit(code);
}
