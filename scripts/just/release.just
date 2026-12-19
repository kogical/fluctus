# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Versions and releases; see docs/dev/releases.md.

# Print this checkout's version (a release, or how far past one it is)
[group('release')]
version:
    @bun scripts/ts/src/release/version.ts

# Cut a release: `prepare X.Y.Z` bumps and drafts the changelog for a PR; `publish` tags it after merge
[group('release')]
[positional-arguments]
release *args:
    @bun scripts/ts/src/release/cli.ts "$@"
