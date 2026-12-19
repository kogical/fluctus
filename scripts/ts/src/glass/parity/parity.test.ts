// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import { describe, expect, test } from 'bun:test';

import { opticalGrid } from './backdrops.ts';
import { blank, crop, decodePng, encodePng, load, paste, resize } from './image.ts';
import { corr, gradMag, percentile, rmse, sdRoundRect, ssim, std } from './metrics.ts';

const gradient = (w: number, h: number) => {
  const img = blank(w, h);
  for (let i = 0; i < w * h; i++) img.data.set([i % 256, (i * 7) % 256, 255 - (i % 256)], i * 3);
  return img;
};

describe('image', () => {
  test('PNG encode and decode round-trip exactly', () => {
    const img = gradient(37, 11);
    expect(decodePng(encodePng(img))).toEqual(img);
  });

  test("reads Bun.Image's own PNGs (RGBA, filtered rows)", async () => {
    const img = gradient(64, 48);
    const back = await load(encodePng(img));
    expect(back.width).toBe(64);
    expect(back.height).toBe(48);
    expect(back.data).toEqual(img.data);
  });

  test('resize keeps a flat colour flat', async () => {
    const img = blank(40, 20);
    img.data.fill(128);
    const small = await resize(img, 10, 5);
    expect([small.width, small.height]).toEqual([10, 5]);
    expect(small.data.every((v) => Math.abs(v - 128) <= 1)).toBe(true);
  });

  test('crop fills outside the image with black, paste clips', () => {
    const img = gradient(4, 4);
    const c = crop(img, -1, -1, 2, 2);
    expect([...c.data.subarray(0, 3)]).toEqual([0, 0, 0]);
    expect([...c.data.subarray(12, 15)]).toEqual([...img.data.subarray(0, 3)]);
    const dst = blank(3, 3);
    paste(dst, img, 1, 1);
    expect([...dst.data.subarray(12, 15)]).toEqual([...img.data.subarray(0, 3)]);
  });
});

describe('metrics', () => {
  test('percentile interpolates linearly, like numpy', () => {
    expect(percentile([1, 2, 3, 4], 80)).toBeCloseTo(3.4);
    expect(percentile([5], 85)).toBe(5);
  });

  test('corr and std', () => {
    expect(corr([1, 2, 3], [2, 4, 6])).toBeCloseTo(1);
    expect(corr([1, 2, 3], [3, 2, 1])).toBeCloseTo(-1);
    expect(std([2, 4, 4, 4, 5, 5, 7, 9])).toBe(2);
  });

  test('sdRoundRect is negative inside, positive outside', () => {
    expect(sdRoundRect(50, 50, 50, 50, 40, 20, 10)).toBeLessThan(0);
    expect(sdRoundRect(50, 75, 50, 50, 40, 20, 10)).toBeCloseTo(5);
    expect(sdRoundRect(95, 75, 50, 50, 40, 20, 10)).toBeGreaterThan(0);
  });

  test('identical images: zero RMSE, SSIM of one', () => {
    const img = gradient(8, 8);
    const all = new Uint8Array(64).fill(1);
    expect(rmse(img, img, all)).toBe(0);
    expect(ssim(img, img, all)).toBeCloseTo(1);
    expect(gradMag(img)[0]).toBe(0);
  });
});

test('the optical grid backdrop is 1280×800 with its bars in place', () => {
  const grid = opticalGrid();
  expect([grid.width, grid.height]).toEqual([1280, 800]);
  const at = (x: number, y: number) => [...grid.data.subarray((y * 1280 + x) * 3, (y * 1280 + x) * 3 + 3)];
  expect(at(700, 112)).toEqual([240, 235, 210]);
  expect(at(700, 108)).toEqual([250, 250, 255]);
});
