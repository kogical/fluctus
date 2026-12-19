// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Case 1: our Tahoe card against Apple's. Pixel, optical, dispersion, rim-angle and clarity
// metrics over the glass only (Apple's UI masked out), plus a diagnostic montage.
import path from "node:path";

import { blank, crop, load, paste, resize, type Rgb, save } from "./image.ts";
import {
  corr,
  gradMag,
  lum,
  type Mask,
  mean,
  percentile,
  pick,
  rmse,
  round,
  sdRoundRect,
  ssim,
  std,
} from "./metrics.ts";

export interface TahoeMetrics {
  glass_rmse: number;
  glass_ssim: number;
  interior_rmse: number;
  interior_ssim: number;
  bezel_rmse: number;
  bezel_ssim: number;
  rim_angular_corr: number;
  rim_corners_ours: Record<"TL" | "BR" | "TR" | "BL", number>;
  rim_corners_apple: Record<"TL" | "BR" | "TR" | "BL", number>;
  dispersion_corr: number;
  dispersion_std_ours: number;
  dispersion_std_apple: number;
  bezel_clarity_ours: number;
  bezel_clarity_apple: number;
  shadow_rmse: number;
  diagnostic_image: string;
}

/** Apple's UI on the card, in 1600×1200 reference coordinates: rows r0..r1, columns c0..c1. */
const APPLE_UI: readonly [r0: number, r1: number, c0: number, c1: number][] = [
  [295, 545, 330, 580], // album art
  [360, 520, 615, 1145], // title and artist
  [645, 715, 355, 485], // 0:22
  [645, 715, 1105, 1245], // -2:31
  [715, 795, 355, 1245], // scrubber
  [805, 925, 355, 1245], // controls
];

const mask = (n: number, f: (i: number) => boolean): Mask => {
  const m = new Uint8Array(n);
  for (let i = 0; i < n; i++) m[i] = f(i) ? 1 : 0;
  return m;
};

export async function evaluateTahoeCard(
  shotPath: string,
  refPath: string,
  gtPath: string,
  xOff: number,
  sw: number,
  sh: number,
  outDir: string,
): Promise<TahoeMetrics> {
  const ours = crop(await load(shotPath), xOff, 0, xOff + sw, sh);
  const ref = await resize(await load(refPath), sw, sh);
  const gt = await resize(await load(gtPath), sw, sh);
  const [W, H, N] = [sw, sh, sw * sh];
  const scale = 2 / 3;

  // The card at 2/3 scale (ParityHarness puts it at x=290, y=154, 700×491, corner radius 101).
  const [x0, y0, w, h, R] = [290 - xOff, 154, 700, 491, 101];
  const [cx, cy] = [x0 + w * 0.5, y0 + h * 0.5];
  const d = new Float32Array(N);
  for (let y = 0; y < H; y++)
    for (let x = 0; x < W; x++)
      d[y * W + x] = sdRoundRect(x, y, cx, cy, w * 0.5, h * 0.5, R, 2.2);
  const depth = (i: number) => Math.max(-(d[i] ?? 0), 0);
  const xs = (i: number) => i % W;
  const ys = (i: number) => Math.floor(i / W);

  const ui = new Uint8Array(N);
  for (const [r0, r1, c0, c1] of APPLE_UI) {
    for (let y = Math.trunc(r0 * scale); y < Math.trunc(r1 * scale); y++) {
      for (let x = Math.trunc(c0 * scale); x < Math.trunc(c1 * scale); x++)
        ui[y * W + x] = 1;
    }
  }
  const inside = (i: number) => (d[i] ?? 0) < 0;
  const clean = mask(N, (i) => inside(i) && !ui[i]);
  const cleanInt = mask(N, (i) => Boolean(clean[i]) && depth(i) > 38);
  const cleanBez = mask(
    N,
    (i) => Boolean(clean[i]) && depth(i) <= 38 && depth(i) > 2,
  );
  const shadowBand = mask(
    N,
    (i) => !inside(i) && (d[i] ?? 0) > 2 && (d[i] ?? 0) < 40 && ys(i) > cy,
  );

  // 1. Core RMSE and SSIM.
  const metrics = {
    glass_rmse: rmse(ours, ref, clean),
    interior_rmse: rmse(ours, ref, cleanInt),
    bezel_rmse: rmse(ours, ref, cleanBez),
    shadow_rmse: rmse(ours, ref, shadowBand),
    glass_ssim: ssim(ours, ref, clean),
    interior_ssim: ssim(ours, ref, cleanInt),
    bezel_ssim: ssim(ours, ref, cleanBez),
  };

  // 2. Rim specular profile: 72 angles around the perimeter, 0.5..4.5 px deep.
  const [lo, lr, lg] = [lum(ours), lum(ref), lum(gt)];
  const dLumOurs = lo.map((v, i) => v - (lg[i] ?? 0));
  const dLumRef = lr.map((v, i) => v - (lg[i] ?? 0));
  const rim = mask(N, (i) => depth(i) >= 0.5 && depth(i) <= 4.5);
  const bins = Array.from(
    { length: 73 },
    (_, k) => -Math.PI + (2 * Math.PI * k) / 72,
  );
  const profOurs: number[] = [];
  const profRef: number[] = [];
  const rimIdx = [...rim.keys()].filter((i) => rim[i]);
  const angle = (i: number) => Math.atan2(ys(i) - cy, xs(i) - cx);
  for (let k = 0; k < 72; k++) {
    const sel = rimIdx.filter(
      (i) => angle(i) >= (bins[k] ?? 0) && angle(i) < (bins[k + 1] ?? 0),
    );
    if (sel.length === 0) continue;
    profOurs.push(
      percentile(
        sel.map((i) => dLumOurs[i] ?? 0),
        80,
      ),
    );
    profRef.push(
      percentile(
        sel.map((i) => dLumRef[i] ?? 0),
        80,
      ),
    );
  }
  const rimCorr = profOurs.length > 5 ? corr(profOurs, profRef) : 0;

  // Directional rim modulation: (TL + BR) against (TR + BL) corner boost.
  const cornerRim = (dl: Float32Array, sx: number, sy: number) => {
    const sel = rimIdx.filter(
      (i) => (xs(i) - cx) * sx > w * 0.25 && (ys(i) - cy) * sy > h * 0.25,
    );
    return sel.length > 10
      ? percentile(
          sel.map((i) => dl[i] ?? 0),
          85,
        )
      : 0;
  };
  const corners = (dl: Float32Array) => ({
    TL: round(cornerRim(dl, -1, -1), 1),
    BR: round(cornerRim(dl, 1, 1), 1),
    TR: round(cornerRim(dl, 1, -1), 1),
    BL: round(cornerRim(dl, -1, 1), 1),
  });

  // 3. Chromatic dispersion in the right bezel: R - G deviation from the bare wallpaper.
  const rightBez = mask(
    N,
    (i) => Boolean(cleanBez[i]) && xs(i) > cx + w * 0.15,
  );
  const rg = (img: Rgb) =>
    Float32Array.from({ length: N }, (_, i) => {
      const own = (img.data[i * 3] ?? 0) - (img.data[i * 3 + 1] ?? 0);
      return own - ((gt.data[i * 3] ?? 0) - (gt.data[i * 3 + 1] ?? 0));
    });
  const [rgOurs, rgRef] = [pick(rg(ours), rightBez), pick(rg(ref), rightBez)];

  // 4. Bezel clarity against interior smoothness (gradient magnitude ratio).
  const clarity = (img: Rgb) => {
    const gm = gradMag(img);
    return mean(pick(gm, cleanBez)) / Math.max(mean(pick(gm, cleanInt)), 1e-3);
  };

  // 5. Diagnostic montage. Top row: ours | Apple | 3× error heat map (dimmed outside the clean glass).
  const err = blank(W, H);
  for (let i = 0; i < N; i++) {
    for (let ch = 0; ch < 3; ch++) {
      const e =
        Math.abs((ours.data[i * 3 + ch] ?? 0) - (ref.data[i * 3 + ch] ?? 0)) *
        3;
      err.data[i * 3 + ch] = clean[i] ? e : e * 0.25;
    }
  }
  const [tw, th] = [533, 400];
  const top = blank(tw * 3, th);
  paste(top, await resize(ours, tw, th), 0, 0);
  paste(top, await resize(ref, tw, th), tw, 0);
  paste(top, await resize(err, tw, th), tw * 2, 0);
  // Bottom row: each corner, ours next to Apple's.
  const cw = Math.floor((tw * 3) / 4);
  const square = Math.floor(cw / 2) - 2;
  const boxes: [number, number, number, number][] = [
    [x0 - 30, y0 - 30, x0 + 170, y0 + 170],
    [x0 + w - 170, y0 - 30, x0 + w + 30, y0 + 170],
    [x0 - 30, y0 + h - 170, x0 + 170, y0 + h + 30],
    [x0 + w - 170, y0 + h - 170, x0 + w + 30, y0 + h + 30],
  ];
  const diag = blank(tw * 3, th + Math.floor(cw / 2));
  paste(diag, top, 0, 0);
  for (const [k, box] of boxes.entries()) {
    paste(
      diag,
      await resize(crop(ours, ...box), square, square, "bilinear"),
      k * cw,
      th,
    );
    paste(
      diag,
      await resize(crop(ref, ...box), square, square, "bilinear"),
      k * cw + square + 2,
      th,
    );
  }
  const diagPath = path.join(outDir, "case1_tahoe_diagnostic.png");
  await save(diag, diagPath);

  // A full-size side by side (ours | Apple) for looking at by eye.
  const sbs = blank(sw * 2, sh);
  paste(sbs, ours, 0, 0);
  paste(sbs, ref, sw, 0);
  await save(sbs, path.join(outDir, "case1_side_by_side.png"));

  return {
    glass_rmse: round(metrics.glass_rmse, 2),
    glass_ssim: round(metrics.glass_ssim, 4),
    interior_rmse: round(metrics.interior_rmse, 2),
    interior_ssim: round(metrics.interior_ssim, 4),
    bezel_rmse: round(metrics.bezel_rmse, 2),
    bezel_ssim: round(metrics.bezel_ssim, 4),
    rim_angular_corr: round(rimCorr, 4),
    rim_corners_ours: corners(dLumOurs),
    rim_corners_apple: corners(dLumRef),
    dispersion_corr: round(corr(rgOurs, rgRef), 4),
    dispersion_std_ours: round(std(rgOurs), 2),
    dispersion_std_apple: round(std(rgRef), 2),
    bezel_clarity_ours: round(clarity(ours), 2),
    bezel_clarity_apple: round(clarity(ref), 2),
    shadow_rmse: round(metrics.shadow_rmse, 2),
    diagnostic_image: diagPath,
  };
}
