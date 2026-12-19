// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// The statistics the parity report uses, over masked pixels of RGB images.
import type { Rgb } from "./image.ts";

/** A per-pixel mask: 1 where the pixel counts. */
export type Mask = Uint8Array;

/** Signed distance to a superellipse-cornered rounded rectangle (negative inside). */
export function sdRoundRect(
  px: number,
  py: number,
  cx: number,
  cy: number,
  hw: number,
  hh: number,
  r: number,
  n = 2.2,
): number {
  const qx = Math.abs(px - cx) - hw + r;
  const qy = Math.abs(py - cy) - hh + r;
  if (qx > 0 && qy > 0) {
    const s = ((qx / r) ** n + (qy / r) ** n) ** (1 / n);
    return (s - 1) * r;
  }
  return (
    Math.hypot(Math.max(qx, 0), Math.max(qy, 0)) +
    Math.min(Math.max(qx, qy), 0) -
    r
  );
}

export const mean = (v: ArrayLike<number>): number => {
  let sum = 0;
  for (let i = 0; i < v.length; i++) sum += v[i] ?? 0;
  return v.length > 0 ? sum / v.length : Number.NaN;
};

/** Population variance (numpy's default). */
export function variance(v: ArrayLike<number>): number {
  const m = mean(v);
  let sum = 0;
  for (let i = 0; i < v.length; i++) sum += ((v[i] ?? 0) - m) ** 2;
  return v.length > 0 ? sum / v.length : Number.NaN;
}

export const std = (v: ArrayLike<number>): number => Math.sqrt(variance(v));

/** Pearson correlation (numpy's corrcoef[0, 1]). */
export function corr(a: ArrayLike<number>, b: ArrayLike<number>): number {
  const [ma, mb] = [mean(a), mean(b)];
  let [ab, aa, bb] = [0, 0, 0];
  for (let i = 0; i < a.length; i++) {
    const [da, db] = [(a[i] ?? 0) - ma, (b[i] ?? 0) - mb];
    ab += da * db;
    aa += da * da;
    bb += db * db;
  }
  return ab / Math.sqrt(aa * bb);
}

/** The q-th percentile with linear interpolation (numpy's default). */
export function percentile(v: ArrayLike<number>, q: number): number {
  const sorted = Float64Array.from(v).toSorted();
  if (sorted.length === 0) return Number.NaN;
  const at = (q / 100) * (sorted.length - 1);
  const lo = Math.floor(at);
  const hi = Math.min(lo + 1, sorted.length - 1);
  return (
    (sorted[lo] ?? 0) + ((sorted[hi] ?? 0) - (sorted[lo] ?? 0)) * (at - lo)
  );
}

/** Values of a single-channel plane where `mask` is set. */
export function pick(plane: Float32Array, mask: Mask): Float32Array {
  let n = 0;
  for (const m of mask) n += m;
  const out = new Float32Array(n);
  let j = 0;
  for (let i = 0; i < mask.length; i++) if (mask[i]) out[j++] = plane[i] ?? 0;
  return out;
}

/** One channel of an image as a plane. */
export function channel(img: Rgb, ch: 0 | 1 | 2): Float32Array {
  const out = new Float32Array(img.width * img.height);
  for (let i = 0; i < out.length; i++) out[i] = img.data[i * 3 + ch] ?? 0;
  return out;
}

/** Rec. 709 luminance. */
export function lum(img: Rgb): Float32Array {
  const out = new Float32Array(img.width * img.height);
  for (let i = 0; i < out.length; i++) {
    out[i] =
      0.2126 * (img.data[i * 3] ?? 0) +
      0.7152 * (img.data[i * 3 + 1] ?? 0) +
      0.0722 * (img.data[i * 3 + 2] ?? 0);
  }
  return out;
}

/** Root mean square difference over every channel of the masked pixels. */
export function rmse(a: Rgb, b: Rgb, mask: Mask): number {
  let sum = 0;
  let n = 0;
  for (let i = 0; i < mask.length; i++) {
    if (!mask[i]) continue;
    for (let ch = 0; ch < 3; ch++)
      sum += ((a.data[i * 3 + ch] ?? 0) - (b.data[i * 3 + ch] ?? 0)) ** 2;
    n += 3;
  }
  return Math.sqrt(sum / n);
}

/** Global luminance + per-channel structural similarity over masked pixels. */
export function ssim(a: Rgb, b: Rgb, mask: Mask): number {
  const c1 = (0.01 * 255) ** 2;
  const c2 = (0.03 * 255) ** 2;
  let total = 0;
  for (const ch of [0, 1, 2] as const) {
    const x = pick(channel(a, ch), mask);
    const y = pick(channel(b, ch), mask);
    const [mx, my] = [mean(x), mean(y)];
    let cov = 0;
    for (let i = 0; i < x.length; i++)
      cov += ((x[i] ?? 0) - mx) * ((y[i] ?? 0) - my);
    cov /= x.length;
    total +=
      ((2 * mx * my + c1) * (2 * cov + c2)) /
      ((mx * mx + my * my + c1) * (variance(x) + variance(y) + c2));
  }
  return total / 3;
}

/** Gradient magnitude of luminance (backward differences, zero at the first row and column). */
export function gradMag(img: Rgb): Float32Array {
  const l = lum(img);
  const { width: w, height: h } = img;
  const out = new Float32Array(w * h);
  for (let y = 0; y < h; y++) {
    for (let x = 0; x < w; x++) {
      const i = y * w + x;
      const gx = x > 0 ? Math.abs((l[i] ?? 0) - (l[i - 1] ?? 0)) : 0;
      const gy = y > 0 ? Math.abs((l[i] ?? 0) - (l[i - w] ?? 0)) : 0;
      out[i] = Math.hypot(gx, gy);
    }
  }
  return out;
}

/** `n` decimal places, as a number. */
export const round = (value: number, n: number): number =>
  Number(value.toFixed(n));
