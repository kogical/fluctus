// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import { describe, expect, test } from "bun:test";

import {
  blank,
  crop,
  decodePng,
  encodePng,
  load,
  paste,
  resize,
} from "./image.ts";

const gradient = (w: number, h: number) => {
  const img = blank(w, h);
  for (let i = 0; i < w * h; i++)
    img.data.set([i % 256, (i * 7) % 256, 255 - (i % 256)], i * 3);
  return img;
};

describe("image", () => {
  test("PNG encode and decode round-trip exactly", () => {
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

  test("resize keeps a flat colour flat", async () => {
    const img = blank(40, 20);
    img.data.fill(128);
    const small = await resize(img, 10, 5);
    expect([small.width, small.height]).toEqual([10, 5]);
    expect(small.data.every((v) => Math.abs(v - 128) <= 1)).toBe(true);
  });

  test("crop fills outside the image with black, paste clips", () => {
    const img = gradient(4, 4);
    const c = crop(img, -1, -1, 2, 2);
    expect([...c.data.subarray(0, 3)]).toEqual([0, 0, 0]);
    expect([...c.data.subarray(12, 15)]).toEqual([...img.data.subarray(0, 3)]);
    const dst = blank(3, 3);
    paste(dst, img, 1, 1);
    expect([...dst.data.subarray(12, 15)]).toEqual([
      ...img.data.subarray(0, 3),
    ]);
  });
});
