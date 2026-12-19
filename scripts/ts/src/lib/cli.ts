// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// What every script shares: the repository root, argument parsing, usage text, fatal errors and
// the `main()` wrapper that turns a failed command into a short message and its exit code.
import path from "node:path";
import { parseArgs } from "node:util";

import { $ } from "bun";

/** The repository root (this file is scripts/ts/src/lib/cli.ts). */
export const ROOT = path.resolve(import.meta.dir, "../../../..");

/** The oldest Bun the scripts run on (`packageManager` in scripts/ts/package.json pins the exact one). */
export const MIN_BUN = "1.5.0";

/** The comment block at the top of `file`, after the SPDX lines, without the `//` markers. */
export async function header(file: string): Promise<string> {
  const lines = (await Bun.file(file).text()).split("\n");
  const out: string[] = [];
  for (const line of lines.slice(lines[0]?.startsWith("#!") ? 1 : 0)) {
    if (!line.startsWith("//")) break;
    if (line.includes("SPDX-")) continue;
    out.push(line.replace(/^\/\/ ?/, ""));
  }
  while (out[0] === "") out.shift();
  return `${out.join("\n").trimEnd()}\n`;
}

/** Print the script's header comment (its usage) to stderr and exit: 0 when asked for, 2 on a usage error. */
export async function usage(file: string, code = 2): Promise<never> {
  process.stderr.write(await header(file));
  process.exit(code);
}

/** Thrown to stop a script with a message and an exit code; `main()` prints it. */
export class Fatal extends Error {
  constructor(
    message: string,
    readonly code = 1,
  ) {
    super(message);
  }
}

/** Stop the script with `error: message` and exit code `code`. */
export function die(message: string, code = 1): never {
  throw new Fatal(message, code);
}

/** Stop unless running on Linux, for scripts that drive Linux-only tools (Plasma, KWin, systemd). */
export function linuxOnly(what: string): void {
  if (process.platform !== "linux") die(`${what} only works on Linux`);
}

/** True when `bin` is on PATH. */
export const have = (bin: string): boolean => Bun.which(bin) !== null;

/** Stop unless every program in `bins` is on PATH. */
export function need(bins: readonly string[], hint = ""): void {
  for (const bin of bins)
    if (!have(bin)) die(`${bin} not found on PATH${hint ? ` (${hint})` : ""}`);
}

export interface Args {
  /** `--name value`, `--name=value` and `name=value` options; a bare `--flag` is `true`. */
  options: Record<string, string | boolean | undefined>;
  positionals: string[];
}

/**
 * Parse `argv` (default: the script's arguments). Besides `--name value`, an argument written
 * `name=value` sets option `name` when `name` is one of `options`: that is how just passes
 * recipe parameters (`just update restart=yes`), so both spellings work everywhere.
 */
export function args(
  options: Record<
    string,
    { type: "string" | "boolean"; short?: string; default?: string | boolean }
  >,
  argv: string[] = Bun.argv.slice(2),
): Args {
  const parsed = parseArgs({
    args: argv,
    options,
    allowPositionals: true,
    strict: true,
  });
  const out: Args = { options: { ...parsed.values }, positionals: [] };
  for (const arg of parsed.positionals) {
    const match = /^([a-z][\w-]*)=(.*)$/s.exec(arg);
    const name = match?.[1];
    if (name !== undefined && options[name]?.type === "string")
      out.options[name] = match?.[2];
    else out.positionals.push(arg);
  }
  return out;
}

/** The value of a string option, or `fallback`. */
export function str(a: Args, name: string, fallback = ""): string {
  const value = a.options[name];
  return typeof value === "string" ? value : fallback;
}

/** Stop unless `value` is one of `allowed`. */
export function oneOf<T extends string>(
  name: string,
  value: string,
  allowed: readonly T[],
): T {
  const match = allowed.find((a) => a === value);
  if (match === undefined)
    die(`${name} must be ${allowed.join(", ")} (got '${value}')`, 2);
  return match;
}

/**
 * Run a script's body. `--help` prints its header; a `Fatal` prints `error: …`; a failed shell
 * command exits with that command's code (it has already printed its own output).
 */
export async function main(
  file: string,
  body: () => Promise<void>,
): Promise<void> {
  if (Bun.argv.includes("--help") || Bun.argv.includes("-h"))
    await usage(file, 0);
  if (!Bun.semver.satisfies(Bun.version, `>=${MIN_BUN}`)) {
    process.stderr.write(
      `error: Fluctus's scripts need Bun ${MIN_BUN} or newer (this is ${Bun.version}). Run: bun upgrade\n`,
    );
    process.exit(1);
  }
  try {
    await body();
  } catch (error) {
    if (error instanceof Fatal) {
      process.stderr.write(`error: ${error.message}\n`);
      process.exit(error.code);
    }
    if (error instanceof $.ShellError) process.exit(error.exitCode || 1);
    if (
      error instanceof TypeError &&
      "code" in error &&
      String(error.code).startsWith("ERR_PARSE_ARGS")
    ) {
      process.stderr.write(`error: ${error.message}\n`);
      await usage(file, 2);
    }
    throw error;
  }
}
