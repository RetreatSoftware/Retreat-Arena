// Which game the website scripts play: the frozen Rust one (until cutover) or the C++ one (`--cpp`). The one place
// that says where each build is and how to make it.
import { readFileSync } from "node:fs";
import { join, resolve } from "node:path";

/** The folder of the C++ web build players get (web-release, compressed). */
export const CPP_WEB_RELEASE_DIR = "target/web_release";

/** The engine checkout the C++ game builds against (`game/retreat_deps.cmake`): its web scripts. */
export function engineFolder(root) {
  if (process.env.RETREAT_ENGINE_DIR) return resolve(process.env.RETREAT_ENGINE_DIR);
  const commit = readFileSync(join(root, "game", "engine.pin"), "utf8").match(/^commit\s+([0-9a-f]{40})/m)?.[1];
  if (!commit) throw new Error("game/engine.pin has no `commit <40 hex>` line");
  return join(process.env.RETREAT_ENGINE_CACHE ?? "C:/retreat-tools/engine", commit.slice(0, 12));
}

/** `build_web.mjs` arguments of the Arena's C++ page from `preset` into `out` (the build must exist). */
export function cppWebPageArguments(preset, out) {
  return ["--cpp", preset, "--app", "arena", "--title", "Arena", "--build-dir", `game/build/${preset}/app`, "--assets", "assets", "--no-build", "--out", out];
}

/** `{ exe, webBuild, buildSteps }` of the game in `root`; a build step is `[program, args, what]`. */
export function gameBuild(root, cpp) {
  const suffix = process.platform === "win32" ? ".exe" : "";
  if (!cpp) {
    return {
      exe: join(root, "target", "debug", `retreat_arena${suffix}`),
      webBuild: join(root, "target", "web"),
      buildSteps: [
        ["cargo", ["build"], "building the game (cargo build)"],
        ["node", ["scripts/web/build.mjs"], "building the web build (node scripts/web/build.mjs)"],
      ],
    };
  }
  return {
    exe: join(root, "game", "build", "native-debug", "app", `arena${suffix}`),
    webBuild: join(root, CPP_WEB_RELEASE_DIR),
    get buildSteps() {
      const build = (preset) => ["node", ["scripts/cpp/cpp.mjs", "build", preset], `building the C++ game (${preset})`];
      const page = [join(engineFolder(root), "scripts", "web", "build_web.mjs"), ...cppWebPageArguments("web-release", CPP_WEB_RELEASE_DIR), "--no-scripts"];
      return [build("native-debug"), build("web-release"), ["node", page, "making the web page (build_web.mjs)"]];
    },
  };
}
