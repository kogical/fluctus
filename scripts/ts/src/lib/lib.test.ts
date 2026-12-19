// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import { expect, test } from 'bun:test';

import { packagesFor } from '../doctor/packages.ts';
import { migrated } from '../install/dock-migrate.ts';
import { args } from './cli.ts';
import { parseCache } from './cmake.ts';
import { restartMode } from './plasma.ts';

test('args accepts --name value, --name=value and name=value', () => {
  const spec = { restart: { type: 'string' as const }, yes: { type: 'boolean' as const } };
  expect(args(spec, ['update', 'restart=yes']).options.restart).toBe('yes');
  expect(args(spec, ['--restart', 'no', 'dock']).options.restart).toBe('no');
  expect(args(spec, ['--restart=ask', '--yes']).options).toMatchObject({ restart: 'ask', yes: true });
  // Unknown name=value stays a positional (an app id, a path with '=').
  expect(args(spec, ['org.kde.dolphin', 'x=1']).positionals).toEqual(['org.kde.dolphin', 'x=1']);
});

test('restartMode takes both spellings just passes', () => {
  expect(restartMode('yes')).toBe('yes');
  expect(restartMode('restart=no')).toBe('no');
  expect(() => restartMode('maybe')).toThrow('restart must be ask, yes, no');
});

test('parseCache reads KEY:TYPE=value lines', () => {
  const cache = parseCache(
    '# comment\n//help\nCARGO_EXECUTABLE:FILEPATH=/usr/bin/cargo\nFLUCTUS_GLASS_KWIN_VERSION:INTERNAL=6.8.4\nEMPTY:STRING=\n',
  );
  expect(cache).toEqual({ CARGO_EXECUTABLE: '/usr/bin/cargo', FLUCTUS_GLASS_KWIN_VERSION: '6.8.4', EMPTY: '' });
});

test('migrated moves only exact legacy applet lines', () => {
  const config = '[Containments][1][Applets][2]\nplugin=com.kogical.fluctus\nplugin=com.kogical.fluctus.battery\n';
  expect(migrated(config)).toBe(
    '[Containments][1][Applets][2]\nplugin=com.kogical.fluctus.dock\nplugin=com.kogical.fluctus.battery\n',
  );
  expect(migrated('plugin=com.kogical.fluctus.dock\n')).toBeUndefined();
});

test('packagesFor names each package once', () => {
  expect(packagesFor('pacman', ['Qt6Core', 'Qt6Gui', 'KWin'])).toEqual(['qt6-base', 'kwin']);
  expect(packagesFor('apt', ['KF6KIO'])).toEqual(['libkf6kio-dev']);
  expect(packagesFor('dnf', ['KF6KIO'])).toEqual(['kf6-kio-devel']);
});
