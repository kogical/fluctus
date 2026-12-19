// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// The benchmark's summary table: per scenario and metric, the median with glass off and on, the
// spread, and the difference.

export const METRICS: readonly [key: string, label: string][] = [
  ["kwin_cpu_pct", "kwin CPU %"],
  ["shell_cpu_pct", "plasmashell CPU %"],
  ["gpu_util_pct", "GPU util %"],
  ["gpu_power_w", "GPU power W"],
  ["vram_mb", "VRAM MB"],
  ["kwin_mem_mb", "kwin mem MB"],
  ["shell_mem_mb", "plasmashell mem MB"],
];

export function median(values: readonly number[]): number {
  const sorted = values.toSorted((a, b) => a - b);
  const mid = Math.floor(sorted.length / 2);
  return sorted.length % 2 === 1
    ? (sorted[mid] ?? 0)
    : ((sorted[mid - 1] ?? 0) + (sorted[mid] ?? 0)) / 2;
}

const fmt = (v: number[]): string =>
  `${median(v).toFixed(1)} (${Math.min(...v).toFixed(1)}..${Math.max(...v).toFixed(1)})`;

type Row = Record<string, number | boolean | string | null>;

export function summarize(
  results: readonly Row[],
  scenarios: readonly string[],
): string {
  const lines: string[] = [];
  for (const scenario of scenarios) {
    const rows = results.filter((r) => r.scenario === scenario);
    if (rows.length === 0) continue;
    lines.push(
      `\n${scenario}  (median of ${Math.floor(rows.length / 2)} runs each; spread = min..max)`,
    );
    lines.push(
      `  ${"metric".padEnd(20)}${"glass off".padStart(18)}${"glass on".padStart(18)}${"on - off".padStart(12)}`,
    );
    for (const [key, label] of METRICS) {
      const values = (glass: boolean) =>
        rows.flatMap((r) => {
          const v = r[key];
          return r.glass === glass && typeof v === "number" ? [v] : [];
        });
      const [off, on] = [values(false), values(true)];
      if (off.length === 0 || on.length === 0) continue;
      const delta = median(on) - median(off);
      lines.push(
        `  ${label.padEnd(20)}${fmt(off).padStart(18)}${fmt(on).padStart(18)}${`${delta >= 0 ? "+" : ""}${delta.toFixed(1)}`.padStart(12)}`,
      );
    }
  }
  return lines.join("\n");
}
