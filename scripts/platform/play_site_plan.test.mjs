// Tests of play_site_plan.mjs (gate `platform:unit`): node --test scripts/platform/play_site_plan.test.mjs

import assert from "node:assert/strict";
import { join } from "node:path";
import { test } from "node:test";

import {
  arenaServerArguments,
  parsePlaySiteArguments,
  PLAY_SITE_PORT,
  playSiteInstructions,
  playSitePaths,
  serverKeyProbeVerdict,
} from "./play_site_plan.mjs";

test("no arguments: the real match, the browser opens, builds first, port 8080", () => {
  assert.deepEqual(parsePlaySiteArguments([]), { short: false, browser: true, build: true, port: PLAY_SITE_PORT, selfCheck: false, cpp: false });
});

test("every option is read", () => {
  assert.deepEqual(parsePlaySiteArguments(["--short", "--no-browser", "--no-build", "--port", "9090", "--self-check"]), {
    short: true,
    browser: false,
    build: false,
    port: 9090,
    selfCheck: true,
    cpp: false,
  });
});

test("an unknown argument or a bad port fails with the usage", () => {
  assert.throws(() => parsePlaySiteArguments(["--fast"]), /unknown argument --fast[\s\S]*--short/);
  assert.throws(() => parsePlaySiteArguments(["--port"]), /--port needs a port number/);
  assert.throws(() => parsePlaySiteArguments(["--port", "70000"]), /--port needs a port number/);
});

test("the key file lives beside its database, the offer inside the arena build", () => {
  const paths = playSitePaths(join("x", "state"));
  assert.equal(paths.serverKey, join("x", "state", "postgres", "arena-server-key.txt"));
  assert.equal(paths.offer, join("x", "state", "builds", "arena", "retreat-server.json"));
});

test("the server runs the real match unless --short, which runs the short first match script in real time", () => {
  const paths = playSitePaths("s");
  const real = arenaServerArguments(paths, { short: false });
  assert.deepEqual(real, ["--headless", "--no-render", "--server", "0", "--server-offer-file", paths.offer, "--records-dir", paths.records]);
  const short = arenaServerArguments(paths, { short: true });
  assert.deepEqual(short.slice(-3), ["--real-time", "--commands", "scripts/platform/short_first_match.cmds"]);
});

test("the instructions name the address, the steps and how to stop", () => {
  const text = playSiteInstructions({ url: "http://127.0.0.1:8080", short: false, paths: playSitePaths("s") });
  for (const part of ["http://127.0.0.1:8080/", "Sign up", "Play", "Arena Champion Token", "Market", "test balances", "Ctrl+C"]) {
    assert.ok(text.includes(part), `missing ${part}`);
  }
  assert.ok(playSiteInstructions({ url: "u", short: true, paths: playSitePaths("s") }).includes("30 s after you appear"));
});

test("a refused key is replaced, an accepted one kept, anything else is an error", () => {
  assert.equal(serverKeyProbeVerdict(401, { error: { code: "server_key_revoked" } }), "replace");
  assert.equal(serverKeyProbeVerdict(401, { error: { code: "server_key_unknown" } }), "replace");
  assert.equal(serverKeyProbeVerdict(404, { error: { code: "player_unknown" } }), "keep");
  assert.throws(() => serverKeyProbeVerdict(503, { error: { code: "database_error" } }), /unexpected answer/);
});

test("--cpp plays the C++ game", () => {
  assert.equal(parsePlaySiteArguments(["--cpp"]).cpp, true);
});
