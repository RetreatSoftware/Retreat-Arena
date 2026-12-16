#!/usr/bin/env node
// The arena played through the website on this PC, for a hand test (`play-site.bat`; website build
// step 8 follow-up, decided 2026-12-10). It:
//
//   1. builds what is missing: cargo build, the web build (node scripts/web/build.mjs), and the website
//      at the commit website.mjs pins (fetched into target/website/, built into target/website-target/);
//   2. starts PostgreSQL kept in target/platform-site/postgres/ (accounts and items survive restarts;
//      `cargo clean` deletes them), seeds the games, and makes the arena's server key once (kept in
//      target/platform-site/postgres/arena-server-key.txt, never committed; replaced only when the site
//      refuses it);
//   3. starts the website on 127.0.0.1:8080 with RETREAT_BUILDS_DIR = target/platform-site/builds/
//      (arena/ = target/web, stub/ = the website's stub build) and the arena server with
//      RETREAT_PLATFORM_URL / RETREAT_PLATFORM_KEY and its offer file in builds/arena/;
//   4. opens the default browser at the site and prints what to do;
//   5. stops the server, the website and PostgreSQL on Ctrl+C or when the window closes.
//
// Match length: the real 180 s match by default (the real game); `--short` ends the first match 30 s
// after the first player appears (scripts/platform/short_first_match.cmds). The pure parts (options,
// paths, arguments, text, key probe) are in play_site_plan.mjs with tests. `--self-check` (gate
// `platform:play_site`) runs the setup twice in a temporary state folder and checks the site, the
// offer, the link, an account surviving the restart, the kept key, and that everything stops.
//
//   node scripts/platform/play_site.mjs [--cpp] [--short] [--no-browser] [--no-build] [--port <n>] [--self-check]
//
// --cpp plays the C++ game instead (`play-site.bat --cpp`, gate `cpp_platform_play_site`): its native-debug
// server and its web-release build (target/web_release, compressed as players get it).

import { spawn, spawnSync } from "node:child_process";
import { appendFileSync, cpSync, existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

import { arenaServerArguments, parsePlaySiteArguments, playSiteInstructions, playSitePaths, serverKeyProbeVerdict } from "./play_site_plan.mjs";
import { gameBuild } from "./game_build.mjs";
import { buildWebsite, findKey, freePort, ownerCommand, startPersistentPostgres, startSite, websiteCheckout } from "./website.mjs";

const ARENA_ROOT = resolve(dirname(fileURLToPath(import.meta.url)), "..", "..");
const CPP = process.argv.includes("--cpp");
const { exe: EXE, webBuild: WEB_BUILD } = gameBuild(ARENA_ROOT, CPP);
// Both games' servers: the state folder is shared, so a run may leave the other one's.
const PROCESS_IMAGES = { site: ["retreat_site"], server: ["retreat_arena", "arena"] };

function sleep(ms) {
  return new Promise((wake) => setTimeout(wake, ms));
}

/** Ends a process and every process it started (Windows needs a tree kill). */
function killTree(pid) {
  if (process.platform === "win32") spawnSync("taskkill", ["/PID", String(pid), "/T", "/F"], { stdio: "ignore", windowsHide: true });
  else {
    try {
      process.kill(pid, "SIGKILL");
    } catch {
      // Already gone.
    }
  }
}

/** True when process `pid` is alive and its executable is `image` (so a reused pid is never killed). */
function isProcessOf(pid, images) {
  if (process.platform === "win32") {
    const listed = spawnSync("tasklist", ["/FI", `PID eq ${pid}`, "/FO", "CSV", "/NH"], { encoding: "utf8", windowsHide: true });
    return images.some((image) => listed.stdout.toLowerCase().includes(`"${image}.exe"`));
  }
  const listed = spawnSync("ps", ["-p", String(pid), "-o", "comm="], { encoding: "utf8" });
  return images.includes(listed.stdout.trim());
}

/** Stops a website or arena server a killed earlier run left behind (recorded in processes.json). */
function stopLeftovers(paths) {
  if (!existsSync(paths.processes)) return;
  const recorded = JSON.parse(readFileSync(paths.processes, "utf8"));
  for (const [role, pid] of Object.entries(recorded)) {
    if (PROCESS_IMAGES[role] && isProcessOf(pid, PROCESS_IMAGES[role])) {
      console.log(`play_site: stopping the ${role} (pid ${pid}) left running by an earlier run`);
      killTree(pid);
    }
  }
  rmSync(paths.processes, { force: true });
}

function run(command, args, what) {
  console.log(`play_site: ${what}`);
  const result = spawnSync(command, args, { cwd: ARENA_ROOT, stdio: "inherit", windowsHide: true, shell: false });
  if (result.status !== 0) throw new Error(`play_site: ${what} failed (exit ${result.status}); see the output above`);
}

/** The arena key: the kept one if the site accepts it, else a new one (written to the key file). */
async function arenaServerKey(siteExe, databaseUrl, siteUrl, keyFile) {
  if (existsSync(keyFile)) {
    const key = readFileSync(keyFile, "utf8").trim();
    const answer = await fetch(`${siteUrl}/api/v1/game/items?player=p_${"0".repeat(32)}`, { headers: { authorization: `Bearer ${key}` } });
    if (serverKeyProbeVerdict(answer.status, await answer.json()) === "keep") {
      console.log(`play_site: using the arena server key kept in ${keyFile}`);
      return { key, created: false };
    }
    console.log("play_site: the kept arena server key is refused by the site; making a new one");
  }
  const key = findKey(ownerCommand(siteExe, databaseUrl, "site.owner.server_key_create arena"), "server_key");
  if (!key?.startsWith("rsk_")) throw new Error("play_site: the owner command printed no server key");
  writeFileSync(keyFile, `${key}\n`);
  console.log(`play_site: made the arena server key, kept in ${keyFile}`);
  return { key, created: true };
}

/** Starts the arena server; resolves once it wrote its offer and linked to the site. */
async function startArenaServer(paths, options, siteUrl, key) {
  const logFile = join(paths.logs, "arena-server.log");
  writeFileSync(logFile, "");
  let output = "";
  // The copied web build brings a placeholder offer; only the running server's offer may be there.
  if (CPP) rmSync(paths.offer, { force: true });
  const server = spawn(EXE, arenaServerArguments(paths, options), {
    cwd: ARENA_ROOT,
    env: { ...process.env, BEVY_ASSET_ROOT: ARENA_ROOT, RETREAT_PLATFORM_URL: siteUrl, RETREAT_PLATFORM_KEY: key },
    stdio: ["ignore", "pipe", "pipe"],
    windowsHide: true,
  });
  for (const stream of [server.stdout, server.stderr]) {
    stream.on("data", (chunk) => {
      output += chunk;
      appendFileSync(logFile, chunk);
    });
  }
  const deadline = Date.now() + 120_000;
  // The C++ server writes its offer once the website registered it.
  while (!(CPP ? existsSync(paths.offer) : output.includes("server offer written"))) {
    if (server.exitCode !== null) throw new Error(`play_site: the arena server exited (${server.exitCode}); log ${logFile}`);
    if (Date.now() > deadline) throw new Error(`play_site: the arena server wrote no offer within 120 s; log ${logFile}`);
    await sleep(250);
  }
  if (!output.includes(`retreat-platform: linked to ${siteUrl}`)) throw new Error(`play_site: the arena server did not link to ${siteUrl}; log ${logFile}`);
  return { process: server, logFile, output: () => output };
}

/**
 * Starts PostgreSQL, the website and the arena server for `options` with state in `stateDir`.
 * Returns `{ url, paths, keyCreated, databaseCreated, server, site, stop, isStopped }` (isStopped is async). On a failure everything
 * started so far is stopped.
 */
async function startPlaySite(options, stateDir) {
  const paths = playSitePaths(stateDir);
  mkdirSync(paths.logs, { recursive: true });
  stopLeftovers(paths);
  const stops = [];
  const stop = () => {
    while (stops.length > 0) {
      try {
        stops.pop()();
      } catch (error) {
        console.error(`play_site: stopping: ${error.message}`);
      }
    }
    rmSync(paths.processes, { force: true });
  };
  try {
    const checkout = websiteCheckout(ARENA_ROOT);
    const siteTarget = process.env.RETREAT_WEBSITE_DIR ? join(checkout, "target") : join(ARENA_ROOT, "target", "website-target");
    const siteExe = buildWebsite(checkout, siteTarget);

    const database = await startPersistentPostgres(paths.postgres);
    stops.push(database.stop);
    if (database.created) {
      console.log(`play_site: made a new database in ${paths.postgres}`);
      rmSync(paths.serverKey, { force: true });
    }
    ownerCommand(siteExe, database.url, "site.owner.games_seed");

    // The builds folder: the arena web build as arena/, the website's stub build as stub/.
    rmSync(paths.builds, { recursive: true, force: true, maxRetries: 10, retryDelay: 200 });
    cpSync(WEB_BUILD, join(paths.builds, "arena"), { recursive: true });
    cpSync(join(checkout, "crates", "retreat_site", "game_builds", "stub"), join(paths.builds, "stub"), { recursive: true });

    const site = await startSite(siteExe, database.url, paths.builds, join(paths.logs, "website.log"), options.port).catch((error) => {
      throw new Error(`${error.message} (is port ${options.port} taken? Start with --port <n>)`);
    });
    stops.push(() => killTree(site.process.pid));
    const { key, created: keyCreated } = await arenaServerKey(siteExe, database.url, site.url, paths.serverKey);
    const server = await startArenaServer(paths, options, site.url, key);
    stops.push(() => killTree(server.process.pid));
    writeFileSync(paths.processes, JSON.stringify({ site: site.process.pid, server: server.process.pid }));
    // After stop(): true once PostgreSQL is down and both processes reported their exit (up to 10 s).
    const isStopped = async () => {
      for (let attempt = 0; attempt < 40; attempt++) {
        if (!database.isRunning() && site.process.exitCode !== null && server.process.exitCode !== null) return true;
        await sleep(250);
      }
      return false;
    };
    return { url: site.url, paths, keyCreated, databaseCreated: database.created, server, site, stop, isStopped };
  } catch (error) {
    stop();
    throw error;
  }
}

/** A minimal browser for the self-check: keeps the session cookies and sends the CSRF header. */
async function siteSession(url) {
  const cookies = new Map();
  const request = async (path, init = {}) => {
    const answer = await fetch(`${url}${path}`, {
      ...init,
      headers: { ...(init.headers ?? {}), cookie: [...cookies].map(([name, value]) => `${name}=${value}`).join("; ") },
    });
    for (const line of answer.headers.getSetCookie()) {
      const [pair] = line.split(";");
      const at = pair.indexOf("=");
      cookies.set(pair.slice(0, at), pair.slice(at + 1));
    }
    return answer;
  };
  const csrf = (await (await request("/api/v1/session")).json()).csrf_token;
  return async (line) => {
    const answer = await request("/api/v1/commands", {
      method: "POST",
      headers: { "content-type": "application/json", "x-retreat-csrf": csrf },
      body: JSON.stringify({ line }),
    });
    return { status: answer.status, body: await answer.json() };
  };
}

function expect(condition, message) {
  if (!condition) throw new Error(`play_site self-check: ${message}`);
  console.log(`play_site self-check: ok  ${message}`);
}

/** Two starts in one temporary state folder: everything up, an account and the key kept, all stopped. */
async function selfCheck(options) {
  const stateDir = mkdtempSync(join(tmpdir(), "retreat-arena-play-site-"));
  try {
    const port = await freePort();
    const first = await startPlaySite({ ...options, port }, stateDir);
    let firstStopped;
    try {
      expect(first.databaseCreated && first.keyCreated, "the first start made the database and the server key");
      const offer = await (await fetch(`${first.url}/builds/arena/retreat-server.json`)).json();
      const offered = CPP ? /^[0-9a-f]{32}$/.test(offer.server_id) : Number.isInteger(offer.web_transport_port) && /^[0-9a-f]{64}$/.test(offer.certificate_hash);
      expect(offered, "the site serves the arena server's offer");
      expect((await fetch(`${first.url}/builds/arena/index.html`)).ok, "the site serves the arena web build");
      expect((await (await fetch(`${first.url}/games/arena`)).text()).includes("Arena"), "the arena game page answers");
      const command = await siteSession(first.url);
      const signup = await command("site.account.signup self-check@example.com Self_Check long-password-1");
      expect(signup.status === 200, "an account signs up");
      const play = await command("site.game.play arena");
      expect(String(findKey(play.body, "play_token") ?? "").startsWith("rpt1."), "Play gives a play token");
    } finally {
      first.stop();
      firstStopped = await first.isStopped();
    }
    expect(firstStopped, "Stop ended the arena server, the website and PostgreSQL");

    const second = await startPlaySite({ ...options, port }, stateDir);
    try {
      expect(!second.databaseCreated && !second.keyCreated, "the second start kept the database and the server key");
      const command = await siteSession(second.url);
      const login = await command("site.account.login self-check@example.com long-password-1");
      expect(login.status === 200, "the account made before the restart signs in");
    } finally {
      second.stop();
    }
    expect(await second.isStopped(), "Stop ended everything again");
    console.log("play_site self-check: PASS");
  } finally {
    rmSync(stateDir, { recursive: true, force: true, maxRetries: 10, retryDelay: 200 });
  }
}

/** The hand test: start, open the browser, print the steps, stop on Ctrl+C or window close. */
async function playByHand(options) {
  const running = await startPlaySite(options, join(ARENA_ROOT, "target", "platform-site"));
  let stopping = false;
  const stopAndExit = (code) => {
    if (stopping) return;
    stopping = true;
    console.log("play_site: stopping the arena server, the website and PostgreSQL");
    running.stop();
    process.exit(code);
  };
  // SIGINT: Ctrl+C. SIGHUP: the console window closed (Windows gives about 10 s). SIGBREAK: Ctrl+Break.
  for (const signal of ["SIGINT", "SIGTERM", "SIGHUP", "SIGBREAK"]) process.on(signal, () => stopAndExit(0));
  running.server.process.on("exit", (code) => {
    console.error(`play_site: the arena server exited (${code}); log ${running.server.logFile}`);
    stopAndExit(1);
  });
  running.site.process.on("exit", (code) => {
    console.error(`play_site: the website exited (${code}); log ${join(running.paths.logs, "website.log")}`);
    stopAndExit(1);
  });
  console.log(playSiteInstructions({ url: running.url, short: options.short, paths: running.paths }));
  if (options.browser) {
    if (process.platform === "win32") spawnSync("cmd", ["/c", "start", "", `${running.url}/`], { stdio: "ignore", windowsHide: true });
    else spawnSync("xdg-open", [`${running.url}/`], { stdio: "ignore" });
  }
  // Stays up until a signal or a child's exit.
  setInterval(() => {}, 1 << 30);
}

let options;
try {
  options = parsePlaySiteArguments(process.argv.slice(2));
} catch (error) {
  console.error(error.message);
  process.exit(2);
}
try {
  if (options.build) {
    for (const [command, args, what] of gameBuild(ARENA_ROOT, CPP).buildSteps) run(command, args, what);
  }
  for (const needed of [EXE, join(WEB_BUILD, "index.html")]) {
    if (!existsSync(needed)) throw new Error(`play_site: ${needed} is missing; run without --no-build`);
  }
  if (options.selfCheck) {
    await selfCheck({ ...options, browser: false });
    process.exit(0);
  }
  await playByHand(options);
} catch (error) {
  console.error(`play_site: FAIL: ${error.stack ?? error.message}`);
  process.exit(1);
}
