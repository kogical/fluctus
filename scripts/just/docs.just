# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# The developer docs and the brand kit.

# Check docs/ against docs/WRITING.md: size limits, headers, links, index, stale docs
[group('docs')]
docs-check:
    @bun scripts/ts/src/docs/check.ts

# Render the brand kit's app icons (64 to 512 px) and social preview to PNG in build/branding/
[group('docs')]
branding:
    @bun scripts/ts/src/branding/render.ts
