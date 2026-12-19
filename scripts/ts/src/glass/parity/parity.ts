#!/usr/bin/env bun
// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Quantitative visual parity test suite for Fluctus Glass against Apple Liquid Glass.
//
// Renders the real compiled KWin `fluctusglass.so` effect inside a headless nested kwin_wayland
// across three cases:
//   tahoe_card      the registered macOS 26 Tahoe Light wallpaper + Apple Music card geometry (no
//                   text or icons on our card; Apple's UI is masked out for pure-glass metrics)
//   control_center  a multi-shape Control Center layout (slider pills, square tile, circles) over
//                   the Tahoe Light wallpaper, next to Apple's Newsroom Control Center capture
//   optical_grid    a clean geometric grid + colour bars (no text or icons) to check refraction
//                   smoothness, two-zone lensing, dispersion, rim direction and edge hygiene
//
// Usage: just glass parity [out dir] [--cases tahoe_card,control_center,optical_grid]
//          [--ref png] [--gt png] [--cc-ref jpg] [--wp png] [--build dir]
//
// Apple's reference images are not redistributable, so they live outside the repository: put
// them in $FLUCTUS_PARITY_REFS (default ~/.cache/fluctus/parity-refs) or pass the paths.
import { mkdirSync, mkdtempSync, rmSync } from "node:fs";
import os from "node:os";
import path from "node:path";

import { $ } from "bun";

import { args, die, main, str, linuxOnly } from "../../lib/cli.ts";
import { buildDir } from "../../lib/paths.ts";
import { opticalGrid, tahoeBackdrop } from "./backdrops.ts";
import { blank, crop, load, paste, resize, save } from "./image.ts";
import { evaluateTahoeCard } from "./tahoe.ts";

const NESTED = path.join(import.meta.dir, "../nested.ts");
const HARNESS_DIR = import.meta.dir;
const REFS =
  Bun.env.FLUCTUS_PARITY_REFS ||
  path.join(
    Bun.env.XDG_CACHE_HOME || path.join(os.homedir(), ".cache"),
    "fluctus/parity-refs",
  );
const CASES = ["tahoe_card", "control_center", "optical_grid"] as const;

/** Render ParityHarness.qml in `mode` over `backdrop` in a nested KWin and screenshot it. */
async function capture(
  build: string,
  mode: string,
  backdrop: string,
  shot: string,
): Promise<void> {
  const tmp = mkdtempSync(path.join(os.tmpdir(), `fluctus-parity-${mode}-`));
  try {
    const wrapper = path.join(tmp, "RunHarness.qml");
    await Bun.write(
      wrapper,
      `import "file://${HARNESS_DIR}"\nParityHarness { mode: "${mode}" }\n`,
    );
    const env = {
      ...Bun.env,
      BACKDROP_IMAGE: backdrop,
      ANIMATE: "false",
      BLOCKS: "false",
      SHOW_TEXT: "false",
      FRAMELESS: "true",
      DEMO_QML: wrapper,
      FLUCTUS_NESTED_STAGE: path.join(tmp, "stage"),
    };
    const run =
      await $`timeout -k 5 60 ${process.execPath} ${NESTED} ${build} --screenshot ${shot} < /dev/null`
        .env(env)
        .nothrow()
        .quiet();
    if (!(await Bun.file(shot).exists())) {
      process.stderr.write(run.stdout);
      process.stderr.write(run.stderr);
      die(`Nested KWin capture failed for mode=${mode} (exit ${run.exitCode})`);
    }
  } finally {
    rmSync(tmp, { recursive: true, force: true });
  }
}

const fixed = (v: number, n: number, width = 0) => v.toFixed(n).padStart(width);
const signed = (v: number, n: number) => `${v >= 0 ? "+" : ""}${v.toFixed(n)}`;

await main(import.meta.path, async () => {
  linuxOnly("The parity test");
  const a = args({
    build: { type: "string" },
    out: { type: "string" },
    ref: { type: "string" },
    gt: { type: "string" },
    "cc-ref": { type: "string" },
    wp: { type: "string" },
    cases: { type: "string" },
  });
  const build = path.resolve(str(a, "build", buildDir()));
  const out = path.resolve(
    str(a, "out", a.positionals[0] ?? path.join(build, "parity")),
  );
  const ref = str(a, "ref", path.join(REFS, "music-card.png")); // Apple Music card on macOS 26 Tahoe Light
  const gt = str(a, "gt", path.join(REFS, "music-card-wallpaper.png")); // the same wallpaper crop without the card
  const ccRef = str(a, "cc-ref", path.join(REFS, "control-center.jpg")); // Apple Newsroom Control Center capture
  const wp = str(a, "wp", path.join(REFS, "tahoe-light.png")); // full-resolution Tahoe Light wallpaper
  const cases = str(a, "cases", CASES.join(","))
    .split(",")
    .map((c) => c.trim())
    .filter(Boolean);
  for (const c of cases)
    if (!(CASES as readonly string[]).includes(c))
      die(`unknown case '${c}' (${CASES.join(", ")})`, 2);
  mkdirSync(out, { recursive: true });
  const report: Record<string, unknown> = {};

  if (cases.includes("tahoe_card")) {
    const { image, xOff, sw, sh } = await tahoeBackdrop(await load(gt));
    const backdrop = path.join(out, "_bg_tahoe_1280x800.png");
    await save(image, backdrop);
    const shot = path.join(out, "case1_tahoe_raw.png");
    await capture(build, "tahoe_card", backdrop, shot);
    const m = await evaluateTahoeCard(shot, ref, gt, xOff, sw, sh, out);
    report.tahoe_card = m;
    console.log("=== CASE 1: TAHOE CARD PARITY ===");
    console.log(
      `  Glass RMSE: ${fixed(m.glass_rmse, 2, 5)}  SSIM: ${fixed(m.glass_ssim, 4)}`,
    );
    console.log(
      `  Inter RMSE: ${fixed(m.interior_rmse, 2, 5)}  SSIM: ${fixed(m.interior_ssim, 4)}`,
    );
    console.log(
      `  Bezel RMSE: ${fixed(m.bezel_rmse, 2, 5)}  SSIM: ${fixed(m.bezel_ssim, 4)}`,
    );
    console.log(
      `  Rim angular corr: ${signed(m.rim_angular_corr, 4)}  Ours=${JSON.stringify(m.rim_corners_ours)}  Apple=${JSON.stringify(m.rim_corners_apple)}`,
    );
    console.log(
      `  Dispersion corr:  ${signed(m.dispersion_corr, 4)}  std(ours)=${fixed(m.dispersion_std_ours, 1)} vs apple=${fixed(m.dispersion_std_apple, 1)}`,
    );
    console.log(
      `  Bezel clarity:    ours=${fixed(m.bezel_clarity_ours, 2)}x vs apple=${fixed(m.bezel_clarity_apple, 2)}x`,
    );
    console.log(`  Shadow RMSE:      ${fixed(m.shadow_rmse, 2)}`);
  }

  if (cases.includes("control_center")) {
    const shot = path.join(out, "case2_cc_raw.png");
    await capture(build, "control_center", wp, shot);
    if (await Bun.file(ccRef).exists()) {
      const ours = crop(await load(shot), 440, 40, 1080, 680);
      const full = await load(ccRef);
      const [rw, rh] = [full.width, full.height];
      const apple = await resize(
        crop(
          full,
          Math.trunc(rw * 0.48),
          Math.trunc(rh * 0.14),
          Math.trunc(rw * 0.87),
          Math.trunc(rh * 0.96),
        ),
        ours.width,
        ours.height,
      );
      const sbs = blank(ours.width * 2, ours.height);
      paste(sbs, ours, 0, 0);
      paste(sbs, apple, ours.width, 0);
      const file = path.join(out, "case2_cc_vs_apple.png");
      await save(sbs, file);
      report.control_center = { comparison_image: file };
      console.log(`=== CASE 2: CONTROL CENTER saved -> ${file} ===`);
    }
  }

  if (cases.includes("optical_grid")) {
    const backdrop = path.join(out, "_bg_grid_1280x800.png");
    await save(opticalGrid(), backdrop);
    const shot = path.join(out, "case3_optical_grid.png");
    await capture(build, "optical_grid", backdrop, shot);
    report.optical_grid = { image: shot };
    console.log(`=== CASE 3: OPTICAL GRID saved -> ${shot} ===`);
  }

  await Bun.write(
    path.join(out, "metrics.json"),
    JSON.stringify(report, null, 2),
  );
});
