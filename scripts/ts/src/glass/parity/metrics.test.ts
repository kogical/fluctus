// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import { expect, test } from "bun:test";

import { blank } from "./image.ts";
import {
  corr,
  gradMag,
  percentile,
  rmse,
  sdRoundRect,
  ssim,
  std,
} from "./metrics.ts";

const gradient = (w: number, h: number) => {
  const img = blank(w, h);
  for (let i = 0; i < w * h; i++)
    img.data.set([i % 256, (i * 7) % 256, 255 - (i % 256)], i * 3);
  return img;
};

test("percentile interpolates linearly, like numpy", () => {
  expect(percentile([1, 2, 3, 4], 80)).toBeCloseTo(3.4);
  expect(percentile([5], 85)).toBe(5);
});

test("corr and std", () => {
  expect(corr([1, 2, 3], [2, 4, 6])).toBeCloseTo(1);
  expect(corr([1, 2, 3], [3, 2, 1])).toBeCloseTo(-1);
  expect(std([2, 4, 4, 4, 5, 5, 7, 9])).toBe(2);
});

test("sdRoundRect is negative inside, positive outside", () => {
  expect(sdRoundRect(50, 50, 50, 50, 40, 20, 10)).toBeLessThan(0);
  expect(sdRoundRect(50, 75, 50, 50, 40, 20, 10)).toBeCloseTo(5);
  expect(sdRoundRect(95, 75, 50, 50, 40, 20, 10)).toBeGreaterThan(0);
});

test("identical images: zero RMSE, SSIM of one", () => {
  const img = gradient(8, 8);
  const all = new Uint8Array(64).fill(1);
  expect(rmse(img, img, all)).toBe(0);
  expect(ssim(img, img, all)).toBeCloseTo(1);
  expect(gradMag(img)[0]).toBe(0);
});
