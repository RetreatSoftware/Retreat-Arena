// The pure parts of play_site.mjs (the hand-test launcher `play-site.bat`): its options, where it keeps
// its state, the arena server's arguments, the text it prints, and what a server-key probe means. No
// process, file or network access here, so play_site_plan.test.mjs can check every rule.

import { join } from "node:path";

/** The website's address for hand tests (WEBSITE_SPEC: the site's default bind). */
export const PLAY_SITE_PORT = 8080;
/** With `--short`, the first match ends this many seconds after the first player appears. */
export const SHORT_MATCH_SECONDS = 30;

export const PLAY_SITE_USAGE = `play-site.bat [--cpp] [--short] [--no-browser] [--no-build] [--port <n>]
  --cpp         play the C++ game (game/) instead of the Rust one
  --short       the first match ends ${SHORT_MATCH_SECONDS} s after the first player appears (default: the real 180 s match)
  --no-browser  do not open the browser
  --no-build    do not run cargo build and the web build first
  --port <n>    the website's port (default ${PLAY_SITE_PORT})
  --self-check  start everything twice in a temporary state folder, check it, stop (no browser; a check gate)`;

/** Parses the launcher's arguments; throws with the usage on anything unknown. */
export function parsePlaySiteArguments(argv) {
  const options = { short: false, browser: true, build: true, port: PLAY_SITE_PORT, selfCheck: false, cpp: false };
  for (let index = 0; index < argv.length; index++) {
    const argument = argv[index];
    if (argument === "--short") options.short = true;
    else if (argument === "--cpp") options.cpp = true;
    else if (argument === "--no-browser") options.browser = false;
    else if (argument === "--no-build") options.build = false;
    else if (argument === "--self-check") options.selfCheck = true;
    else if (argument === "--port") {
      const port = Number(argv[++index]);
      if (!Number.isInteger(port) || port < 1 || port > 65535) throw new Error(`play_site: --port needs a port number (1-65535)\n${PLAY_SITE_USAGE}`);
      options.port = port;
    } else {
      throw new Error(`play_site: unknown argument ${argument}\n${PLAY_SITE_USAGE}`);
    }
  }
  return options;
}

/**
 * Where the launcher keeps its state (`target/platform-site/` by default: kept between runs, ignored by
 * git, deleted by `cargo clean`). The server key file sits beside the database it belongs to.
 */
export function playSitePaths(stateDir) {
  return {
    state: stateDir,
    postgres: join(stateDir, "postgres"),
    serverKey: join(stateDir, "postgres", "arena-server-key.txt"),
    builds: join(stateDir, "builds"),
    offer: join(stateDir, "builds", "arena", "retreat-server.json"),
    logs: join(stateDir, "logs"),
    // The engine's record store of a server playing without a script (else `records/` in the repository).
    records: join(stateDir, "records"),
    processes: join(stateDir, "processes.json"),
  };
}

/** The arena server's command line (after the executable). */
export function arenaServerArguments(paths, options) {
  const args = ["--headless", "--no-render", "--server", "0", "--server-offer-file", paths.offer, "--records-dir", paths.records];
  if (options.short) args.push("--real-time", "--commands", "scripts/platform/short_first_match.cmds");
  return args;
}

/** What the window prints once everything runs. */
export function playSiteInstructions({ url, short, paths }) {
  const matchLine = short
    ? `The first match ends ${SHORT_MATCH_SECONDS} s after you appear (--short); later matches last 3 minutes.`
    : "A match lasts 3 minutes (the clock is at the top); start with --short for a 30 s first match.";
  return [
    "",
    `play_site: the website is at ${url}/ (open it in Chrome or Edge).`,
    "  1. Sign up (any email and a password of 10+ characters; nothing is sent anywhere).",
    "  2. Games > Arena > Play. Click the game to take the mouse (Escape gives it back).",
    `  3. Win the match: the best score when the clock ends wins; alone, you win. ${matchLine}`,
    "  4. Inventory shows the Arena Champion Token; list it for sale, then see it on Market.",
    "     Balances are test balances (the Wallet's daily faucet), with no value.",
    `play_site: accounts and items are kept in ${paths.postgres} (cargo clean deletes them); logs in ${paths.logs}.`,
    "play_site: Ctrl+C or closing this window stops the game server, the website and PostgreSQL.",
    "",
  ].join("\n");
}

/**
 * What the site's answer to a probe with the kept server key means (GET /api/v1/game/items for a player
 * id nobody has: the key is checked first). Returns "keep" or "replace"; throws on anything else.
 */
export function serverKeyProbeVerdict(status, body) {
  const code = body?.error?.code ?? "";
  if (status === 401 && code.startsWith("server_key_")) return "replace";
  if (status === 404 && code === "player_unknown") return "keep";
  throw new Error(`play_site: unexpected answer to the server key probe: ${status} ${JSON.stringify(body)}`);
}
