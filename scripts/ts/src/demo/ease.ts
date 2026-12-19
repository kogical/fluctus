// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

/** Ease in and out over t in 0..1. */
export const smoothstep = (t: number): number => t * t * (3 - 2 * t);

/** `from` to `to`, eased, at t in 0..1. */
export const ease = (from: number, to: number, t: number): number =>
  from + (to - from) * smoothstep(t);
