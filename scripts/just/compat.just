# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# The Plasma releases Fluctus was tested on; see docs/dev/releases.md.

# Plasma compatibility: `latest` release, `check` compat/plasma.json, or `propose` it in a PR (CI)
[group('release')]
[positional-arguments]
compat *args:
    @bun scripts/ts/src/compat/cli.ts "$@"
