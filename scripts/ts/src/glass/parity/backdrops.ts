// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// The 1280×800 backdrops the nested KWin shows behind the glass in each parity case.
import { blank, paste, resize, type Rgb } from "./image.ts";

export const W = 1280;
export const H = 800;

/** The 1600×1200 registered Tahoe wallpaper at exactly 2/3 scale (1067×800), centred, edges extended. */
export async function tahoeBackdrop(
  wallpaper: Rgb,
): Promise<{ image: Rgb; xOff: number; sw: number; sh: number }> {
  const [sw, sh] = [1067, 800];
  const scaled = await resize(wallpaper, sw, sh);
  const xOff = Math.floor((W - sw) / 2); // 106
  const image = blank(W, H);
  paste(image, scaled, xOff, 0);
  for (let y = 0; y < H; y++) {
    const left = y * sw * 3;
    const right = (y * sw + sw - 1) * 3;
    for (let x = 0; x < W; x++) {
      if (x >= xOff && x < xOff + sw) continue;
      const from = x < xOff ? left : right;
      image.data.set(scaled.data.subarray(from, from + 3), (y * W + x) * 3);
    }
  }
  return { image, xOff, sw, sh };
}

const BARS: readonly [x0: number, x1: number, rgb: [number, number, number]][] =
  [
    [660, 740, [240, 235, 210]],
    [740, 820, [30, 95, 225]],
    [820, 900, [55, 200, 220]],
    [900, 980, [220, 65, 130]],
    [980, 1060, [20, 35, 95]],
    [1060, 1140, [245, 185, 65]],
    [1140, 1220, [40, 165, 120]],
  ];

const clip = (v: number): number => Math.trunc(Math.min(255, Math.max(0, v)));

/** A crisp, high-contrast optical test chart: gradient, diagonal ribbons, a 40 px grid and colour bars. */
export function opticalGrid(): Rgb {
  const img = blank(W, H);
  const set = (x: number, y: number, rgb: readonly number[]) =>
    img.data.set(rgb, (y * W + x) * 3);
  for (let y = 0; y < H; y++) {
    for (let x = 0; x < W; x++) {
      // Smooth diagonal blue/teal/gold/magenta gradient.
      const t = (x / W) * 0.7 + (y / H) * 0.3;
      let rgb = [
        clip(30 + 190 * Math.sin(t * Math.PI * 1.4) ** 2),
        clip(60 + 165 * Math.sin((t + 0.35) * Math.PI * 1.2) ** 2),
        clip(110 + 135 * Math.cos(t * Math.PI * 0.9) ** 2),
      ];
      // Diagonal dark ribbon with a bright edge line.
      const diag = (((x - 0.8 * y) % 160) + 160) % 160;
      if (diag < 38) rgb = [15, 38, 165];
      else if (diag < 46) rgb = [235, 245, 255];
      // Crisp 40 px grid lines.
      if (x % 40 < 2 || y % 40 < 2) rgb = rgb.map((v) => clip(v + 55));
      set(x, y, rgb);
    }
  }
  // Vertical colour bars with 36 px stripes, for pill and circle refraction.
  for (const [x0, x1, rgb] of BARS) {
    for (let y = 100; y < 520; y++) {
      for (let x = x0; x < x1; x++)
        set(x, y, y % 36 < 4 ? [250, 250, 255] : rgb);
    }
  }
  return img;
}
