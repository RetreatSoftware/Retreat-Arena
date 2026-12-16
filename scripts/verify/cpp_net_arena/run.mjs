// The arena's network check for the C++ game: `../network/run.mjs` (the Rust game's) ported, same client and server
// scripts and same checks, over the C++ transport (WebRTC, the page and its signaling served by the server).
//
//   node scripts/verify/cpp_net_arena/run.mjs [--browser]   (client B in headless Chrome, on the page the server serves)
//
// Needs `cpp.mjs build native-debug` and, for the page (always served), the web build in target/web_cpp (gate
// `cpp_web_page`). `RETREAT_ENGINE_DIR` / `game/engine.pin` name the engine whose browser runner is used.
// A script is `../network/<name>.cmds`, or `cpp_<name>.cmds` beside this file where the C++ game must differ.
import { spawn, spawnSync } from "node:child_process";
import { existsSync, mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const root = resolve(here, "..", "..", "..");
const exe = join(root, "game", "build", "native-debug", "app", "arena.exe");
const browser = process.argv.includes("--browser");
const pin = () => readFileSync(join(root, "game", "engine.pin"), "utf8").match(/^commit\s+([0-9a-f]{40})/m)[1];
const engine = process.env.RETREAT_ENGINE_DIR ?? join(process.env.RETREAT_ENGINE_CACHE ?? "C:/retreat-tools/engine", pin().slice(0, 12));
const TIMEOUT_MS = 900_000;
/** Where the server puts player 1, until the match restarts. */
const PLACE_B = [3, 0.6, 18];
/** How far apart two machines may see a body. */
const TOLERANCE = 0.05;
/** Where the server puts player 0 to be shot. */
const SHOT_A = [-0.15, 0.6, 17.37];
const processes = [];

/** Every process's whole output and exit code, kept after each run (a silent end is traced from these). */
function keepLogs() {
  const folder = join(root, "target", "checks", `cpp_net_arena-${browser ? "browser" : "native"}`);
  mkdirSync(folder, { recursive: true });
  for (const p of processes) writeFileSync(join(folder, `${p.name.replaceAll(" ", "_")}.log`), `${p.output}\nexit ${p.exited}\n`);
}

function fail(message) {
  keepLogs();
  // The errors first: a GitHub annotation keeps only about the first 4000 characters.
  const errors = processes.flatMap((p) =>
    p.output.split("\n").filter((line) => /ERROR|panicked|net server:/.test(line)).slice(0, 5).map((line) => `${p.name}: ${line.slice(0, 600)}`));
  const tails = processes.map((p) => `----- ${p.name} (exit ${p.exited}) -----\n${p.output.split("\n").slice(-40).join("\n")}`);
  const report = `${message}\n${errors.join("\n")}\n${tails.join("\n")}`;
  console.error(`cpp network check: FAIL: ${report}`);
  // A GitHub annotation is readable without the raw log.
  if (process.env.GITHUB_ACTIONS) {
    console.log(`::error title=Network check failed::${report.replaceAll("%", "%25").replaceAll("\r", "%0D").replaceAll("\n", "%0A").slice(0, 60000)}`);
  }
  processes.forEach(killTree);
  process.exit(1);
}

/** The whole tree: killing the browser runner alone leaves its Chrome running on Windows. */
function killTree(started) {
  if (started.exited !== null) return;
  if (process.platform === "win32") spawnSync("taskkill", ["/PID", String(started.child.pid), "/T", "/F"], { stdio: "ignore", windowsHide: true });
  else started.child.kill("SIGKILL");
}

function start(name, command, args) {
  const child = spawn(command, args, { cwd: root, windowsHide: true });
  const started = { name, child, output: "", exited: null };
  const collect = (chunk) => {
    // Without the terminal color codes of the engine's log.
    started.output += chunk.toString().replace(/\u001b\[[0-9;]*m/g, "");
  };
  child.stdout.on("data", collect);
  child.stderr.on("data", collect);
  child.on("error", (error) => fail(`cannot start ${name} (${command}): ${error.message}`));
  child.on("exit", (code) => {
    started.exited = code;
    if (code !== 0) fail(`${name} exited with code ${code}`);
  });
  processes.push(started);
  return started;
}

async function waitFor(what, check) {
  const deadline = Date.now() + TIMEOUT_MS;
  for (;;) {
    const found = check();
    if (found) return found;
    if (Date.now() > deadline) fail(`timed out waiting for ${what}`);
    await new Promise((done) => setTimeout(done, 100));
  }
}

const positions = (p) =>
  new Map([...p.output.matchAll(/net-body (\S+) (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)/g)].map((m) => [m[1], [Number(m[2]), Number(m[3]), Number(m[4])]]));
const statesOfA = (p) =>
  [...p.output.matchAll(/net-state (player_0 \S+ v\d+ [0-9a-f]*)/g)].map((m) => m[1]).sort();
const distance = (a, b) => Math.hypot(...a.map((value, axis) => value - b[axis]));

if (!existsSync(exe)) fail(`${exe} does not exist; run \`node scripts/cpp/cpp.mjs build native-debug\` first`);
const script = (name) =>
  existsSync(join(here, `cpp_${name}.cmds`)) ? `scripts/verify/cpp_net_arena/cpp_${name}.cmds` : `scripts/verify/network/${name}.cmds`;
const headless = ["--headless", "--no-render", "--real-time"];
const server = start("server", exe, [...headless, "--server", "0", "--serve-web", join("target", "web_cpp"), "--web-port", "0", "--commands", script("server")]);
const url = (await waitFor("the server to listen", () => server.output.match(/signaling (http:\/\/127\.0\.0\.1:\d+)/)))[1];
const connect = ["--connect", url];
const a = start("client a", exe, [...headless, ...connect, "--commands", script("client_a")]);
await waitFor("client a to join as player 0", () => /net client 0: joined/.test(a.output));
// The browser opens the page over the LAN address when one is named (Windows Firewall blocks an exe nobody allowed).
const lan = process.env.RETREAT_LAN_ADDRESS;
const b = browser
  ? start("browser client b", process.execPath, [
      join(engine, "scripts", "web", "run_in_browser.mjs"),
      script("client_b"),
      "--timeout", String(TIMEOUT_MS / 1000),
      "--url", lan ? url.replace("127.0.0.1", lan) : url,
      "--query", "real_time=1",
      "--snapshot-dir", "target/snapshots/web_cpp_net",
    ])
  : start("client b", exe, ["--headless", "--real-time", ...connect, "--commands", script("client_b")]);
// Client C joins the match that is already running, once the server's script asks for it.
await waitFor("the server to ask for client c", () => /net server: tick /.test(server.output));
start("client c", exe, [...headless, ...connect, "--commands", script("client_c")]);
await waitFor("every process to finish", () => processes.every((p) => p.exited === 0));

const seenByServer = positions(server).get("player_0");
if (!seenByServer) fail("the server printed no position for player_0");
if (distance(seenByServer, SHOT_A) < 5) fail(`player_0 did not respawn at a spawn point: ${seenByServer}`);
for (const p of [a, b]) {
  const seen = positions(p).get("player_0");
  if (!seen || distance(seen, seenByServer) > TOLERANCE) fail(`${p.name} sees player_0 at ${seen}, the server at ${seenByServer}`);
}
// The restart moved player 1 (who never walked) to a spawn point; the others print after it left.
const own = positions(b).get("player_1");
if (!own || distance(own, PLACE_B) < 5) fail(`the restart should have moved player_1 from ${PLACE_B}, client b sees ${own}`);
const states = JSON.stringify(statesOfA(server));
if (!states.includes("movement.state")) fail(`the server printed no movement state: ${states}`);
for (const p of [a, b]) {
  if (JSON.stringify(statesOfA(p)) !== states) fail(`synced state of player_0 differs on ${p.name}: ${JSON.stringify(statesOfA(p))} vs ${states}`);
}
console.log(`cpp network check: player_0 at ${seenByServer.join(" ")} on every process; ${statesOfA(server).length} synced values agree`);
for (const p of processes) console.log(`cpp network check: ${p.name}: ${p.output.match(/net-stats (role=.*)/)?.[1]?.trim() ?? "no net-stats"}`);
keepLogs();
console.log("cpp network check: PASS");
