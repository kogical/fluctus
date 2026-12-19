#!/usr/bin/env bun
// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Render the brand kit's app icons (64 to 512 px) and social preview to PNG in build/branding/,
// with rsvg-convert, resvg or ImageMagick, whichever is installed.
//
// Usage: bun src/branding/render.ts
import { mkdirSync } from "node:fs";
import path from "node:path";

import { $ } from "bun";

import { die, have, main, ROOT } from "../lib/cli.ts";
import { rel } from "../lib/paths.ts";

const SRC = path.join(ROOT, "assets/branding");
const OUT = path.join(ROOT, "build/branding");

async function render(
  svg: string,
  png: string,
  width: number,
  height: number,
): Promise<void> {
  const [w, h] = [String(width), String(height)];
  if (have("rsvg-convert"))
    await $`rsvg-convert -w ${w} -h ${h} ${svg} -o ${png}`;
  else if (have("resvg")) await $`resvg -w ${w} -h ${h} ${svg} ${png}`;
  else if (have("magick"))
    await $`magick -background none -density 384 ${svg} -resize ${`${w}x${h}`} ${png}`;
  else
    die("Install rsvg-convert (librsvg), resvg or ImageMagick to render PNGs.");
  console.log(`Wrote ${rel(png)}`);
}

await main(import.meta.path, async () => {
  mkdirSync(OUT, { recursive: true });
  for (const shape of ["square", "rounded", "squircle"]) {
    for (const size of [64, 128, 256, 512]) {
      await render(
        path.join(SRC, `logos/fluctus-app-icon-${shape}.svg`),
        path.join(OUT, `fluctus-app-icon-${shape}-${size}.png`),
        size,
        size,
      );
    }
  }
  await render(
    path.join(SRC, "social/fluctus-social-preview.svg"),
    path.join(OUT, "fluctus-social-preview-1280x640.png"),
    1280,
    640,
  );
});
