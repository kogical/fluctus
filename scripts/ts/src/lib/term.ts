// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Terminal output: colors only on a terminal (and never with NO_COLOR), a yes/no question, and
// the loud notice for the one step people miss.

const ESC = "\u001B[";

function colors(stream: "stdout" | "stderr"): boolean {
  if (Bun.env.NO_COLOR) return false;
  return stream === "stdout"
    ? Bun.enableANSIColors
    : (process.stderr.isTTY satisfies boolean);
}

const wrap =
  (open: string) =>
  (text: string, stream: "stdout" | "stderr" = "stdout"): string =>
    colors(stream) ? `${ESC}${open}m${text}${ESC}0m` : text;

export const bold = wrap("1");
export const red = wrap("31");
export const green = wrap("32");
export const yellow = wrap("33");
export const boldYellow = wrap("1;33");

/** Print to stderr. */
export const warn = (text: string): void =>
  void process.stderr.write(`${text}\n`);

/** True when a person can answer questions: stdin is a terminal. */
export const interactive = (): boolean => process.stdin.isTTY satisfies boolean;

/** Ask a yes/no question; anything but y/Y (or no terminal to ask on) is no. */
export function confirm(question: string): boolean {
  if (!interactive()) return false;
  return /^y$/i.test((prompt(`${question} [y/N]`) ?? "").trim());
}
