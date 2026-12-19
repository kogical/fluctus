// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// RGB images as float pixels, for the parity metrics. Bun.Image decodes any format, resizes and
// re-encodes; this file only reads and writes the plain 8-bit, non-interlaced PNGs that Bun.Image
// produces, which is all the metrics need to get at the pixels.

/** An RGB image: 3 floats per pixel (0..255), row-major. */
export interface Rgb {
  width: number;
  height: number;
  data: Float32Array;
}

export const blank = (width: number, height: number): Rgb => ({
  width,
  height,
  data: new Float32Array(width * height * 3),
});

const SIGNATURE = [137, 80, 78, 71, 13, 10, 26, 10];
const CHANNELS: Record<number, number> = { 0: 1, 2: 3, 4: 2, 6: 4 };

function paeth(a: number, b: number, c: number): number {
  const p = a + b - c;
  const [pa, pb, pc] = [Math.abs(p - a), Math.abs(p - b), Math.abs(p - c)];
  return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

/** Decode an 8-bit, non-interlaced grey, grey+alpha, RGB or RGBA PNG to RGB (alpha is dropped). */
export function decodePng(bytes: Uint8Array): Rgb {
  if (!SIGNATURE.every((b, i) => bytes[i] === b)) throw new Error("not a PNG");
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  let width = 0;
  let height = 0;
  let channels = 0;
  const idat: Uint8Array[] = [];
  for (let at = 8; at < bytes.length;) {
    const length = view.getUint32(at);
    const type = String.fromCharCode(...bytes.subarray(at + 4, at + 8));
    const body = bytes.subarray(at + 8, at + 8 + length);
    if (type === "IHDR") {
      width = view.getUint32(at + 8);
      height = view.getUint32(at + 12);
      const [depth, colorType, , , interlace] = body.subarray(8, 13);
      channels = CHANNELS[colorType ?? -1] ?? 0;
      if (depth !== 8 || channels === 0 || interlace !== 0) {
        throw new Error(
          `unsupported PNG (depth ${depth}, color type ${colorType}, interlace ${interlace})`,
        );
      }
    } else if (type === "IDAT") idat.push(body);
    else if (type === "IEND") break;
    at += 12 + length;
  }
  const joined = new Uint8Array(idat.reduce((n, c) => n + c.length, 0));
  let offset = 0;
  for (const part of idat) {
    joined.set(part, offset);
    offset += part.length;
  }
  // IDAT is a zlib stream: a 2-byte header, raw DEFLATE, then an Adler-32 checksum.
  const raw = Bun.inflateSync(joined.subarray(2, joined.length - 4));

  const stride = width * channels;
  const pixels = new Uint8Array(stride * height);
  for (let y = 0; y < height; y++) {
    const filter = raw[y * (stride + 1)];
    const src = y * (stride + 1) + 1;
    const row = y * stride;
    for (let x = 0; x < stride; x++) {
      const a = x >= channels ? (pixels[row + x - channels] ?? 0) : 0;
      const b = y > 0 ? (pixels[row - stride + x] ?? 0) : 0;
      const c =
        x >= channels && y > 0 ? (pixels[row - stride + x - channels] ?? 0) : 0;
      const value = raw[src + x] ?? 0;
      const predicted =
        filter === 1
          ? a
          : filter === 2
            ? b
            : filter === 3
              ? (a + b) >> 1
              : filter === 4
                ? paeth(a, b, c)
                : 0;
      pixels[row + x] = (value + predicted) & 0xff;
    }
  }

  const out = blank(width, height);
  for (let i = 0; i < width * height; i++) {
    for (let ch = 0; ch < 3; ch++)
      out.data[i * 3 + ch] =
        pixels[i * channels + (channels < 3 ? 0 : ch)] ?? 0;
  }
  return out;
}

function chunk(type: string, body: Uint8Array): Uint8Array {
  const out = new Uint8Array(12 + body.length);
  const view = new DataView(out.buffer);
  view.setUint32(0, body.length);
  out.set(new TextEncoder().encode(type), 4);
  out.set(body, 8);
  view.setUint32(
    8 + body.length,
    Bun.hash.crc32(out.subarray(4, 8 + body.length)),
  );
  return out;
}

/** Wrap raw DEFLATE in the zlib format PNG requires (Bun.deflateSync writes raw DEFLATE). */
function zlib(data: Uint8Array<ArrayBuffer>): Uint8Array {
  const deflated = Bun.deflateSync(data, { level: 6 });
  const out = new Uint8Array(deflated.length + 6);
  out.set([0x78, 0x9c]);
  out.set(deflated, 2);
  new DataView(out.buffer).setUint32(out.length - 4, Bun.hash.adler32(data));
  return out;
}

/** Encode as an 8-bit RGB PNG; values are clamped to 0..255 and truncated, like numpy's uint8 cast. */
export function encodePng(img: Rgb): Uint8Array<ArrayBuffer> {
  const stride = img.width * 3;
  const raw = new Uint8Array((stride + 1) * img.height);
  for (let y = 0; y < img.height; y++) {
    for (let x = 0; x < stride; x++) {
      raw[y * (stride + 1) + 1 + x] = Math.trunc(
        Math.min(255, Math.max(0, img.data[y * stride + x] ?? 0)),
      );
    }
  }
  const header = new Uint8Array(13);
  new DataView(header.buffer).setUint32(0, img.width);
  new DataView(header.buffer).setUint32(4, img.height);
  header.set([8, 2, 0, 0, 0], 8);
  const parts = [
    new Uint8Array(SIGNATURE),
    chunk("IHDR", header),
    chunk("IDAT", zlib(raw)),
    chunk("IEND", new Uint8Array()),
  ];
  const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0));
  let offset = 0;
  for (const part of parts) {
    out.set(part, offset);
    offset += part.length;
  }
  return out;
}

/** Read any image Bun.Image can decode (PNG, JPEG, WebP, …) as RGB. */
export async function load(
  file: string | Uint8Array<ArrayBuffer>,
): Promise<Rgb> {
  return decodePng(
    await new Bun.Image(typeof file === "string" ? file : file.buffer)
      .png()
      .bytes(),
  );
}

export const save = async (img: Rgb, file: string): Promise<void> =>
  void (await Bun.write(file, encodePng(img)));

/** Resize to exactly `width`×`height` (lanczos3 by default, like PIL's LANCZOS). */
export async function resize(
  img: Rgb,
  width: number,
  height: number,
  filter: "lanczos3" | "bilinear" | "nearest" = "lanczos3",
): Promise<Rgb> {
  const png = encodePng(img);
  return decodePng(
    await new Bun.Image(png.buffer)
      .resize(width, height, { fit: "fill", filter })
      .png()
      .bytes(),
  );
}

/** The box [x0, x1) × [y0, y1); parts outside the image are black, like PIL's crop. */
export function crop(
  img: Rgb,
  x0: number,
  y0: number,
  x1: number,
  y1: number,
): Rgb {
  const out = blank(x1 - x0, y1 - y0);
  for (let y = y0; y < y1; y++) {
    if (y < 0 || y >= img.height) continue;
    for (let x = x0; x < x1; x++) {
      if (x < 0 || x >= img.width) continue;
      const from = (y * img.width + x) * 3;
      out.data.set(
        img.data.subarray(from, from + 3),
        ((y - y0) * out.width + (x - x0)) * 3,
      );
    }
  }
  return out;
}

/** Copy `src` into `dst` with its top-left corner at (x, y), clipped to `dst`. */
export function paste(dst: Rgb, src: Rgb, x: number, y: number): void {
  for (let row = 0; row < src.height; row++) {
    const dy = y + row;
    if (dy < 0 || dy >= dst.height) continue;
    for (let col = 0; col < src.width; col++) {
      const dx = x + col;
      if (dx < 0 || dx >= dst.width) continue;
      const from = (row * src.width + col) * 3;
      dst.data.set(
        src.data.subarray(from, from + 3),
        (dy * dst.width + dx) * 3,
      );
    }
  }
}
