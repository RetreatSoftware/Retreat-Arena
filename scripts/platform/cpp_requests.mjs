#!/usr/bin/env node
// The platform API calls of the C++ arena server, against the frozen Rust server's (gate `cpp_platform_requests`):
// a fake platform answers as it did when migration/reference/platform/requests.json was captured, the server runs
// that folder's server.cmds, four native clients join with `token-1` to `token-4` (client.cmds), and every call must
// have the reference's method, path, authorization, content type and body, byte for byte (only the server's run id
// differs). The server also opens the website relay's WebSocket (`/api/v1/game/relay`), which the Rust server had not
// (migration/parity.md); it is refused here and not compared.
//
// Needs `cpp.mjs build native-debug`. Logs: target/platform/.
import { spawn } from "node:child_process";
import { appendFileSync, existsSync, mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { createServer } from "node:http";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

import { gameBuild } from "./game_build.mjs";

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), "..", "..");
const EXE = gameBuild(ROOT, true).exe;
const REFERENCE = join(ROOT, "migration", "reference", "platform");
const LOGS = join(ROOT, "target", "platform");
const RELAY_PATH = "/api/v1/game/relay";
const TIMEOUT_SECONDS = 300;

const children = [];
const stopAll = () => children.forEach((child) => child.exitCode === null && child.kill());
const sleep = (ms) => new Promise((wake) => setTimeout(wake, ms));
const withoutRunId = (text) => text.replace(/run-[0-9a-f]+-[0-9a-f]+/g, "run-<id>");

async function waitFor(what, seconds, ready) {
  const deadline = Date.now() + seconds * 1000;
  while (Date.now() < deadline) {
    const value = ready();
    if (value) return value;
    await sleep(50);
  }
  throw new Error(`timed out after ${seconds} s waiting for ${what}`);
}

/** The fake platform: each token and each grant gets the answer the reference recorded for it. */
function startPlatform(reference, calls) {
  const answers = new Map();
  for (const call of reference) {
    const key = answerKey(call.path, call.body);
    answers.set(key, [...(answers.get(key) ?? []), call.answered]);
  }
  const server = createServer((request, response) => {
    let body = "";
    request.on("data", (chunk) => (body += chunk));
    request.on("end", () => {
      calls.push({ method: request.method, path: request.url, authorization: request.headers.authorization, contentType: request.headers["content-type"], body });
      const answer = answers.get(answerKey(request.url, body))?.shift() ?? { status: 404, body: "not in the reference" };
      response.writeHead(answer.status);
      response.end(answer.body);
    });
  });
  server.on("upgrade", (_request, socket) => socket.end("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n"));
  return new Promise((ready) => server.listen(0, "127.0.0.1", () => ready(server)));
}

function answerKey(path, body) {
  return path === "/api/v1/game/verify-token" ? `${path} ${JSON.parse(body).token}` : path;
}

function startArena(name, args, env = {}) {
  const logFile = join(LOGS, `cpp_requests_${name}.log`);
  writeFileSync(logFile, "");
  let output = "";
  const child = spawn(EXE, ["--headless", "--no-render", "--real-time", ...args], { cwd: ROOT, env: { ...process.env, ...env }, windowsHide: true });
  for (const stream of [child.stdout, child.stderr]) {
    stream.on("data", (chunk) => {
      output += chunk;
      appendFileSync(logFile, chunk);
    });
  }
  children.push(child);
  return { child, output: () => output, logFile };
}

async function main() {
  if (!existsSync(EXE)) throw new Error(`${EXE} is missing; run node scripts/cpp/cpp.mjs build native-debug`);
  mkdirSync(LOGS, { recursive: true });
  const reference = JSON.parse(readFileSync(join(REFERENCE, "requests.json"), "utf8"));
  const calls = [];
  const platform = await startPlatform(reference, calls);
  const env = { RETREAT_PLATFORM_URL: `http://127.0.0.1:${platform.address().port}`, RETREAT_PLATFORM_KEY: "reference-test-key" };
  const server = startArena("server", ["--server", "0", "--commands", join(REFERENCE, "server.cmds")], env);
  const signaling = await waitFor("the server to listen", 60, () => server.output().match(/signaling (http:\/\/127\.0\.0\.1:\d+)/)?.[1]);
  const client = (number) => startArena(`client${number}`, ["--connect", signaling, "--identity-token", `token-${number}`, "--commands", join(REFERENCE, "client.cmds")]);
  const denials = () => server.output().split("\n").filter((line) => line.includes("denied by the identity check"));
  const denied = async (number, code) => {
    const before = denials().length;
    const refused = client(number);
    const line = await waitFor(`client ${number} to be refused`, 60, () => denials()[before]);
    if (!line.includes(code)) throw new Error(`client ${number} was refused, but not with \`${code}\`: ${line}`);
    refused.child.kill();
  };

  client(1);
  await waitFor("client 1 to join", 60, () => server.output().includes("joined as player `player-one`"));
  await denied(2, "token_used");
  await denied(3, "without a player id");
  await waitFor("the grant to be confirmed", 60, () => server.output().includes("platform: grant_item ok"));
  await denied(4, "http_403");

  const shape = (call) => JSON.stringify([call.method, call.path, call.authorization, call.contentType, withoutRunId(call.body)]);
  const made = calls.filter((call) => call.path !== RELAY_PATH).map(shape).sort();
  const expected = reference.map(shape).sort();
  if (made.join("\n") !== expected.join("\n")) {
    throw new Error(`the server's platform calls differ from the reference.\nmade:\n${made.join("\n")}\nreference:\n${expected.join("\n")}`);
  }
  console.log(`cpp_requests: PASS (${made.length} calls as the Rust server made them)`);
  platform.closeAllConnections();
  platform.close();
}

const watchdog = setTimeout(() => {
  console.error(`cpp_requests: FAIL: more than ${TIMEOUT_SECONDS} s`);
  stopAll();
  process.exit(1);
}, TIMEOUT_SECONDS * 1000);
try {
  await main();
  clearTimeout(watchdog);
  stopAll();
  process.exit(0);
} catch (error) {
  console.error(`cpp_requests: FAIL: ${error.stack ?? error.message} (logs in ${LOGS})`);
  stopAll();
  process.exit(1);
}
