// The C++ lists of the gate list (`all.mjs`). The C++ game runs the Rust game's scripts; where its result must differ,
// `cpp_<stem>.cmds` (in `cpp_simulation/` for a simulation script) replaces the script of that name. The file says why.

import { existsSync, readdirSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const HERE = dirname(fileURLToPath(import.meta.url));

/** The `.cmds` stems of a folder of `scripts/verify`, without the variants. */
const stems = (folder) =>
  readdirSync(join(HERE, folder))
    .filter((name) => name.endsWith(".cmds") && !name.startsWith("cpp_"))
    .map((name) => name.slice(0, -".cmds".length))
    .sort();

/** Picture scripts: `{ stem, script }`, `script` from the repository root. */
export const CPP_PICTURE_SCRIPTS = stems(".").map((stem) => ({
  stem,
  script: existsSync(join(HERE, `cpp_${stem}.cmds`)) ? `scripts/verify/cpp_${stem}.cmds` : `scripts/verify/${stem}.cmds`,
}));

/** Scripts with nothing to see (rules and timers): no GPU. */
export const CPP_SIMULATION_SCRIPTS = stems("simulation").map((stem) => ({
  stem,
  script: existsSync(join(HERE, "cpp_simulation", `${stem}.cmds`))
    ? `scripts/verify/cpp_simulation/${stem}.cmds`
    : `scripts/verify/simulation/${stem}.cmds`,
}));

/** C++ simulation code of this repository: it may not call libm (gate `cpp_libm`). */
export const CPP_SIMULATION_FOLDERS = ["game/retreat_game_rules"];

/** C++ paths where a change can alter simulation bits: the release tests then run at low risk (`cppGates`). */
export const CPP_SIMULATION_MATH = ["game/**"];
