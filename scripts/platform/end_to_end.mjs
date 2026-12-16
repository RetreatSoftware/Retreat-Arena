#!/usr/bin/env node
// The arena with the website, end to end (Retreat-Website build step 8, WEBSITE_SPEC.md §10 last
// bullet; a local gate, `platform:end_to_end` in scripts/verify/all.mjs):
//
//   1. the website (website.mjs) on a throwaway PostgreSQL, with the seeded games, a server key for
//      `arena`, and RETREAT_BUILDS_DIR = a temp folder holding the arena web build (target/web) in
//      arena/ and the website's stub build in stub/;
//   2. the arena server (target/debug), linked with RETREAT_PLATFORM_URL / RETREAT_PLATFORM_KEY, writing
//      its offer to builds/arena/retreat-server.json, running scripts/platform/server.cmds;
//   3. headless Chrome through the website: sign up (command API), open the arena's page, submit its
//      Play form (DOM, no pixel clicks); the Play page frames the arena build with the play token, the
//      build joins the server, which verifies the token with the website and lets the player in under
//      the platform's player id; the player fires three shots (`net.send rifle.fire`) through `__retreat.command`;
//   4. the server ends the match, the only player wins, and the server grants one Arena Champion Token;
//      the inventory shows it and it is listed on the marketplace (command API);
//   5. refusals: a native client with the browser's already used token is denied (`token_used`); after
//      the owner revokes the arena key, a native client with a fresh token is denied
//      (`server_key_revoked`, with how to make a new key).
//
// PNGs (open them): target/snapshots/platform/play_page.png, inventory.png, market.png.
// Needs: cargo build, node scripts/web/build.mjs (the check runner builds both first), PostgreSQL
// server binaries, Chrome or Edge. Logs: target/platform/.
//
//   node scripts/platform/end_to_end.mjs [--cpp] [--timeout <seconds>]
//
// --cpp plays the C++ game (gate `cpp_platform_end_to_end`): game/build/native-debug's server and client, and
// the web-release build as players get it (target/web_release, gate `cpp_web_release_page`). The server registers
// with the website's relay instead of writing a port and certificate, and two more things are checked: the browser
// gets the compressed copies, and a player whose connection is cut rejoins as the same player.

import { spawn, spawnSync } from "node:child_process";
import { appendFileSync, cpSync, existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

import { gameBuild } from "./game_build.mjs";
import { buildWebsite, findKey, ownerCommand, startSite, startThrowawayPostgres, websiteCheckout } from "./website.mjs";

const ARENA_ROOT = resolve(dirname(fileURLToPath(import.meta.url)), "..", "..");
const CPP = process.argv.includes("--cpp");
const { exe: EXE, webBuild: WEB_BUILD } = gameBuild(ARENA_ROOT, CPP);
const SNAPSHOTS = join(ARENA_ROOT, "target", "snapshots", "platform");
const LOGS = join(ARENA_ROOT, "target", "platform");
const ITEM_NAME = "Arena Champion Token";
const timeoutArgument = process.argv.indexOf("--timeout");
const TIMEOUT_SECONDS = timeoutArgument > 0 ? Number(process.argv[timeoutArgument + 1]) : 600;

const cleanups = [];
function cleanUp() {
  while (cleanups.length > 0) {
    try {
      cleanups.pop()();
    } catch (error) {
      console.error(`end_to_end: cleanup: ${error.message}`);
    }
  }
}

/** Ends a process and every process it started (Windows needs a tree kill). */
function killTree(child) {
  if (!child || child.exitCode !== null || child.signalCode !== null) return;
  if (process.platform === "win32") {
    spawnSync("taskkill", ["/PID", String(child.pid), "/T", "/F"], { stdio: "ignore", windowsHide: true });
  } else {
    child.kill("SIGKILL");
  }
}

function sleep(ms) {
  return new Promise((wake) => setTimeout(wake, ms));
}

/** Waits until `ready()` gives a value (polled every 250 ms); fails with `what` after `seconds`. */
async function waitFor(what, seconds, ready) {
  const deadline = Date.now() + seconds * 1000;
  let last = "";
  while (Date.now() < deadline) {
    try {
      const value = await ready();
      if (value) return value;
    } catch (error) {
      last = error.message;
    }
    await sleep(250);
  }
  throw new Error(`end_to_end: timed out after ${seconds} s waiting for ${what}${last ? ` (last: ${last})` : ""}`);
}

/** Starts the arena executable with a log file; returns the child and a function giving its output. */
function startArena(name, args, env = {}) {
  const logFile = join(LOGS, `${CPP ? "cpp_" : ""}${name}.log`);
  writeFileSync(logFile, "");
  let output = "";
  const child = spawn(EXE, args, {
    cwd: ARENA_ROOT,
    env: { ...process.env, BEVY_ASSET_ROOT: ARENA_ROOT, ...env },
    stdio: ["ignore", "pipe", "pipe"],
    windowsHide: true,
  });
  for (const stream of [child.stdout, child.stderr]) {
    stream.on("data", (chunk) => {
      output += chunk;
      appendFileSync(logFile, chunk);
    });
  }
  cleanups.push(() => killTree(child));
  return { child, output: () => output, logFile };
}

/** The engine checkout Cargo.lock pins (its browser launcher is used, as run_in_browser.mjs does). */
async function browserLauncher() {
  const { engineCheckout } = await import(pathToFileURL(join(ARENA_ROOT, "scripts", "web", "engine_checkout.mjs")).href);
  return import(pathToFileURL(join(engineCheckout(), "scripts", "web", "browser_launch.mjs")).href);
}

/** A page of the browser: navigate, evaluate (awaiting promises) and capture. */
async function openPage(devtools) {
  const { targetId } = await devtools.call("Target.createTarget", { url: "about:blank" });
  const { sessionId } = await devtools.call("Target.attachToTarget", { targetId, flatten: true });
  await devtools.call("Page.enable", {}, sessionId);
  await devtools.call("Emulation.setDeviceMetricsOverride", { width: 1280, height: 800, deviceScaleFactor: 1, mobile: false }, sessionId);
  const evaluate = async (expression) => {
    const answer = await devtools.call("Runtime.evaluate", { expression, awaitPromise: true, returnByValue: true }, sessionId);
    if (answer.exceptionDetails) {
      throw new Error(answer.exceptionDetails.exception?.description ?? answer.exceptionDetails.text);
    }
    return answer.result.value;
  };
  return {
    evaluate,
    async open(url) {
      await devtools.call("Page.navigate", { url }, sessionId);
      await waitFor(`${url} to load`, 30, async () => (await evaluate("document.readyState")) === "complete" && (await evaluate("location.href")).startsWith(url.split("#")[0]));
    },
    async capture(name, height = 800) {
      await devtools.call("Emulation.setDeviceMetricsOverride", { width: 1280, height, deviceScaleFactor: 1, mobile: false }, sessionId);
      const { data } = await devtools.call("Page.captureScreenshot", { format: "png" }, sessionId);
      await devtools.call("Emulation.setDeviceMetricsOverride", { width: 1280, height: 800, deviceScaleFactor: 1, mobile: false }, sessionId);
      mkdirSync(SNAPSHOTS, { recursive: true });
      const file = join(SNAPSHOTS, `${name}.png`);
      writeFileSync(file, Buffer.from(data, "base64"));
      console.log(`end_to_end: snapshot ${file}`);
    },
  };
}

/** Runs a site command line through the command API in the page (its session cookie, CSRF header). */
function siteCommand(page, line) {
  return page.evaluate(`(async () => {
    const session = await (await fetch("/api/v1/session")).json();
    const answer = await fetch("/api/v1/commands", {
      method: "POST",
      headers: { "content-type": "application/json", "x-retreat-csrf": session.csrf_token },
      body: JSON.stringify({ line: ${JSON.stringify(line)} }),
    });
    return { status: answer.status, body: await answer.json() };
  })()`);
}

/** Runs a command in the arena build inside the Play page's frame (`window.__retreat`). */
function gameCommand(page, line) {
  return page.evaluate(`document.querySelector("[data-play-frame]").contentWindow.__retreat.command(${JSON.stringify(line)}).then(() => "ok")`);
}

/** How a native client reaches the server: the C++ server's signaling address (from its output), or the Rust offer. */
function clientAddress(server, offer) {
  if (!CPP) return ["--connect", `https://127.0.0.1:${offer.web_transport_port}`, "--cert-hash", offer.certificate_hash];
  return ["--connect", server.output().match(/signaling (http:\/\/127\.0\.0\.1:\d+)/)[1]];
}

/** The players the C++ server let in, in order. */
const joinsOf = (server) => [...server.output().matchAll(/joined as player `(p_[0-9a-f]{32})`/g)].map((match) => match[1]);

/** The page got the game's WebAssembly as a compressed copy (fewer bytes on the wire than the module holds). */
async function expectCompressedDownload(page) {
  const sizes = await page.evaluate(`(() => {
    const frame = document.querySelector("[data-play-frame]").contentWindow;
    const wasm = frame.performance.getEntriesByType("resource").find((entry) => entry.name.endsWith(".wasm"));
    return wasm ? { sent: wasm.encodedBodySize, size: wasm.decodedBodySize } : null;
  })()`);
  if (!sizes || !(sizes.sent < sizes.size / 2)) throw new Error(`end_to_end: the game's .wasm was not sent compressed: ${JSON.stringify(sizes)}`);
  console.log(`end_to_end: the browser got ${sizes.sent} bytes for a ${sizes.size} byte .wasm`);
}

/** Cuts the browser player's connection; it must come back as the same platform player. */
async function expectRejoin(page, server) {
  const player = joinsOf(server)[0];
  const joins = joinsOf(server).length;
  await gameCommand(page, "net.drop_link");
  await waitFor("the player to rejoin", 90, async () => joinsOf(server).length > joins && (await gameCommand(page, "assert.net_joined")));
  const again = joinsOf(server).at(-1);
  if (again !== player) throw new Error(`end_to_end: rejoined as ${again}, not ${player}`);
  console.log(`end_to_end: rejoined as the same player ${again} after the connection was cut`);
}

/** Runs a native client with `token` that the server must refuse; returns the refusal it logged. */
async function expectRefusedJoin(name, server, offer, token, code) {
  const deniedBefore = (server.output().match(/denied by the identity check/g) ?? []).length;
  const client = startArena(name, [
    "--headless", "--no-render", "--real-time",
    ...clientAddress(server, offer),
    "--identity-token", token,
    "--commands", "scripts/platform/denied_client.cmds",
  ]);
  const line = await waitFor(`the server to refuse ${name} with ${code}`, 60, () => {
    const lines = server.output().split("\n").filter((text) => text.includes("denied by the identity check"));
    return lines.length > deniedBefore ? lines[lines.length - 1] : null;
  });
  if (!line.includes(code)) throw new Error(`end_to_end: ${name} was refused, but not with ${code}: ${line}`);
  await waitFor(`${name} to fail its join`, 60, () => client.child.exitCode !== null);
  if (client.child.exitCode === 0) throw new Error(`end_to_end: ${name} joined although its token is refused; log ${client.logFile}`);
  console.log(`end_to_end: refused as expected (${code}): ${line.trim()}`);
  return line;
}

async function main() {
  for (const needed of [EXE, join(WEB_BUILD, "index.html")]) {
    if (!existsSync(needed)) throw new Error(`end_to_end: ${needed} is missing; build it first (${CPP ? "gates cpp_native and cpp_web_release_page" : "cargo build and node scripts/web/build.mjs"})`);
  }
  rmSync(SNAPSHOTS, { recursive: true, force: true });
  mkdirSync(LOGS, { recursive: true });

  // 1. The website.
  const checkout = websiteCheckout(ARENA_ROOT);
  // A checkout of one's own (RETREAT_WEBSITE_DIR) builds into its own target/; the pinned one into ours.
  const siteTarget = process.env.RETREAT_WEBSITE_DIR ? join(checkout, "target") : join(ARENA_ROOT, "target", "website-target");
  const siteExe = buildWebsite(checkout, siteTarget);
  const database = await startThrowawayPostgres();
  cleanups.push(database.stop);
  const builds = mkdtempSync(join(tmpdir(), "retreat-arena-e2e-builds-"));
  cleanups.push(() => rmSync(builds, { recursive: true, force: true, maxRetries: 10, retryDelay: 200 }));
  cpSync(join(checkout, "crates", "retreat_site", "game_builds", "stub"), join(builds, "stub"), { recursive: true });
  cpSync(WEB_BUILD, join(builds, "arena"), { recursive: true });
  ownerCommand(siteExe, database.url, "site.owner.games_seed");
  const serverKey = findKey(ownerCommand(siteExe, database.url, "site.owner.server_key_create arena"), "server_key");
  if (!serverKey?.startsWith("rsk_")) throw new Error("end_to_end: the owner command printed no server key");
  const site = await startSite(siteExe, database.url, builds, join(LOGS, "website.log"));
  cleanups.push(() => killTree(site.process));
  console.log(`end_to_end: website at ${site.url}`);

  // 2. The arena server, linked to the website.
  const offerFile = join(builds, "arena", "retreat-server.json");
  rmSync(offerFile, { force: true });
  const server = startArena(
    "server",
    ["--headless", "--no-render", "--real-time", "--server", "0", "--server-offer-file", offerFile, "--commands", "scripts/platform/server.cmds"],
    { RETREAT_PLATFORM_URL: site.url, RETREAT_PLATFORM_KEY: serverKey },
  );
  await waitFor("the arena server to write its offer", 120, () => (CPP ? existsSync(offerFile) : server.output().includes("server offer written")));
  if (!server.output().includes(`retreat-platform: linked to ${site.url}`)) throw new Error("end_to_end: the arena server did not link to the website");
  const offer = JSON.parse(readFileSync(offerFile, "utf8"));

  // 3. A player in the browser.
  const { findBrowser, startBrowserWithRenderer, endBrowser } = await browserLauncher();
  cleanups.push(endBrowser);
  const { devtools } = await startBrowserWithRenderer(findBrowser(), { size: "1280,800" }, "end_to_end");
  const page = await openPage(devtools);
  await page.open(`${site.url}/`);
  const signup = await siteCommand(page, "site.account.signup e2e-player@example.com Arena_Player long-password-1");
  if (signup.status !== 200) throw new Error(`end_to_end: sign up failed: ${JSON.stringify(signup.body)}`);
  await page.open(`${site.url}/games/arena`);
  await page.evaluate(`document.querySelector('form[action="/games/arena/play"]').submit(); "sent"`);
  await waitFor("the Play page with the arena frame", 30, () => page.evaluate(`!!document.querySelector("[data-play-frame]")`));
  const usedToken = await page.evaluate(`new URL(document.querySelector("[data-play-frame]").src).hash.split("play_token=")[1]`);
  if (!usedToken?.startsWith("rpt1.")) throw new Error("end_to_end: the Play page framed the build without a play token");
  // The C++ page has no script state to wait for; its join below answers only once it runs.
  if (!CPP) await waitFor("the arena build to start", 300, () =>
    page.evaluate(`(() => { const game = document.querySelector("[data-play-frame]").contentWindow; return !!game.__retreat && (() => { const s = game.__retreat.status(); return (typeof s === "string" ? JSON.parse(s) : s)?.script === "none"; })(); })()`),
  );
  // The game clears it as it starts; the C++ page may still be loading here.
  await waitFor("the build to clear the play token from its address", CPP ? 300 : 10, () =>
    page.evaluate(`!document.querySelector("[data-play-frame]").contentWindow.location.hash.includes("play_token")`),
  );
  await waitFor("the browser player to join the server", 300, () => gameCommand(page, "assert.net_joined"));
  if (CPP) await expectCompressedDownload(page);
  // Three rifle shots as the player's input (`net.send`: the line the trigger sends for a click; a headless
  // page in a frame gets no pointer lock, which a real click needs first).
  for (let shot = 0; shot < 3; shot++) {
    await gameCommand(page, "net.send rifle.fire 0 0");
    await sleep(400);
  }
  await waitFor("the HUD to show three rounds fired", 60, () => gameCommand(page, "assert.ui_text hud_ammo_rifle Rifle 27/30 +60"));
  await page.capture("play_page");

  // 4. The win and the grant.
  // The winner is named by the platform's per-game player id (`p_` + 32 hex), never an account id.
  const won = await waitFor("the server to grant the item to the winner's platform id", 120, () =>
    server.output().match(/match_rewards: match 1: granting `arena_champion_token` to (p_[0-9a-f]{32})/),
  );
  console.log(`end_to_end: the player joined and won as platform player ${won[1]}`);
  await waitFor("the website to confirm the grant", 60, () => server.output().includes("platform: grant_item ok"));
  if (CPP) await expectRejoin(page, server);
  await page.open(`${site.url}/inventory`);
  const inventory = await page.evaluate("document.body.innerText");
  if (!inventory.includes(ITEM_NAME)) throw new Error(`end_to_end: the inventory does not show the ${ITEM_NAME}:\n${inventory}`);
  await page.capture("inventory");
  const itemId = await page.evaluate(`document.querySelector('form[action^="/inventory/items/"]').getAttribute("action").split("/")[3]`);
  const listing = await siteCommand(page, `site.market.list ${itemId} 25`);
  if (listing.status !== 200) throw new Error(`end_to_end: listing the token failed: ${JSON.stringify(listing.body)}`);
  await page.open(`${site.url}/market`);
  const market = await page.evaluate("document.body.innerText");
  if (!market.includes(ITEM_NAME)) throw new Error(`end_to_end: the marketplace does not show the listed ${ITEM_NAME}:\n${market}`);
  await page.capture("market");

  // 5. Refusals.
  await expectRefusedJoin("reused_token_client", server, offer, usedToken, "token_used");
  ownerCommand(siteExe, database.url, "site.owner.server_key_revoke arena");
  const fresh = await siteCommand(page, "site.game.play arena");
  const freshToken = findKey(fresh.body, "play_token");
  if (!freshToken) throw new Error(`end_to_end: no fresh play token: ${JSON.stringify(fresh.body)}`);
  const revoked = await expectRefusedJoin("revoked_key_client", server, offer, freshToken, "server_key_revoked");
  if (!revoked.includes("server_key_create")) throw new Error(`end_to_end: the revoked-key refusal does not say how to make a new key: ${revoked}`);

  console.log("end_to_end: PASS (signed up, played the arena from the Play page, won, the token is in the inventory and listed; a reused token and a revoked key are refused)");
}

const watchdog = setTimeout(() => {
  console.error(`end_to_end: FAIL: the whole check took more than ${TIMEOUT_SECONDS} s`);
  cleanUp();
  process.exit(1);
}, TIMEOUT_SECONDS * 1000);
for (const signal of ["SIGINT", "SIGTERM", "SIGBREAK"]) {
  process.on(signal, () => {
    cleanUp();
    process.exit(1);
  });
}
try {
  await main();
  clearTimeout(watchdog);
  cleanUp();
  process.exit(0);
} catch (error) {
  console.error(`end_to_end: FAIL: ${error.stack ?? error.message}`);
  console.error(`end_to_end: logs in ${LOGS}`);
  clearTimeout(watchdog);
  cleanUp();
  process.exit(1);
}
