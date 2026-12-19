// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import { afterEach, expect, test } from 'bun:test';
import { mkdirSync, mkdtempSync, rmSync } from 'node:fs';
import os from 'node:os';
import path from 'node:path';

import { newestRelease } from '../install/channel.ts';
import { ROOT } from '../lib/cli.ts';
import { bump, SPOTS } from './bump.ts';
import { CHANGELOG_HEADER, draft, entry, notes, prepend } from './changelog.ts';
import { fromDescribe, projectVersion } from './version.ts';

test('entry sorts Conventional Commits into sections', () => {
  expect(entry({ subject: 'feat(media): hide paused apps', body: '' })).toEqual({
    section: 'feat',
    line: '- **media:** hide paused apps',
  });
  expect(entry({ subject: 'fix: keep a margin', body: '' })?.line).toBe('- keep a margin');
  expect(entry({ subject: 'feat(dock)!: new config', body: '' })?.section).toBe('breaking');
  expect(entry({ subject: 'fix: x', body: 'BREAKING CHANGE: y' })?.section).toBe('breaking');
  expect(entry({ subject: 'docs: re-verify', body: '' })).toBeUndefined();
  expect(entry({ subject: 'Revert "feat: x"', body: '' })).toBeUndefined();
});

test('draft lists sections oldest first, and says when nothing changed for users', () => {
  const commits = [
    { subject: 'fix(dock): second', body: '' },
    { subject: 'chore: noise', body: '' },
    { subject: 'feat: first', body: '' },
    { subject: 'feat: zeroth', body: '' },
  ];
  expect(draft('1.0.0', '2026-12-19', commits)).toBe(
    '## 1.0.0 - 2026-12-19\n\n### Added\n\n- zeroth\n- first\n\n### Fixed\n\n- **dock:** second\n',
  );
  expect(draft('1.0.1', '2026-12-20', [{ subject: 'docs: x', body: '' }])).toContain('No user-facing changes.');
});

test('prepend puts the newest release first, and notes reads one back', () => {
  const one = prepend(undefined, '## 1.0.0 - 2026-12-19\n\n- a\n');
  expect(one.startsWith(CHANGELOG_HEADER.trimEnd())).toBe(true);
  const two = prepend(one, '## 1.1.0 - 2026-12-20\n\n- b\n');
  expect(two.indexOf('## 1.1.0')).toBeLessThan(two.indexOf('## 1.0.0'));
  expect(notes(two, '1.1.0')).toBe('- b');
  expect(notes(two, '1.0.0')).toBe('- a');
  expect(notes(two, '2.0.0')).toBeUndefined();
});

test('fromDescribe turns git describe into a version', () => {
  expect(fromDescribe('v0.3.0-0-gabc1234')).toBe('0.3.0');
  expect(fromDescribe('v0.3.0-4-gabc1234\n')).toBe('0.3.0+4.gabc1234');
  expect(fromDescribe('v0.3.0-0-gabc1234-dirty')).toBe('0.3.0+0.gabc1234.dirty');
  expect(fromDescribe('nightly-1-gabc1234')).toBeUndefined();
});

test('newestRelease compares versions, not strings, and skips pre-releases', () => {
  expect(newestRelease(['v0.9.0', 'v0.10.0', 'v1.0.0-rc.1', 'other'])).toBe('v0.10.0');
  expect(newestRelease([])).toBeUndefined();
});

let tmp = '';
afterEach(() => {
  if (tmp) rmSync(tmp, { recursive: true, force: true });
});

test('bump sets the version in every spot of the real tree, and only there', async () => {
  tmp = mkdtempSync(path.join(os.tmpdir(), 'fluctus-bump-'));
  for (const spot of SPOTS) {
    mkdirSync(path.dirname(path.join(tmp, spot.file)), { recursive: true });
    await Bun.write(path.join(tmp, spot.file), Bun.file(path.join(ROOT, spot.file)));
  }
  const changed = await bump(tmp, '9.8.7');
  expect(changed.toSorted()).toEqual(SPOTS.map((s) => s.file).toSorted());
  expect(await projectVersion(tmp)).toBe('9.8.7');
  const read = (file: string) => Bun.file(path.join(tmp, file)).text();
  expect(await read('packaging/arch/fluctus-git/PKGBUILD')).toContain('pkgver=9.8.7.r0.g0000000\n');
  const dock: unknown = JSON.parse(await read('extensions/dock/package/metadata.json'));
  expect(dock).toMatchObject({ KPlugin: { Name: 'Fluctus Dock', Version: '9.8.7' } });
  expect(await read('Cargo.lock')).toContain('name = "liquidglass"\nversion = "9.8.7"');
  expect(await bump(tmp, '9.8.7')).toEqual([]);
});
