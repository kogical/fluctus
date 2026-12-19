# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Checks for the TypeScript scripts in scripts/ts themselves.

# Format the scripts
[group('scripts')]
scripts-fmt:
    cd scripts/ts && bun fmt

# Check the scripts' formatting, lint them, and type-check them
[group('scripts')]
scripts-lint:
    cd scripts/ts && bun install --frozen-lockfile --silent
    cd scripts/ts && bun fmt --check
    cd scripts/ts && bun lint --max-warnings=0
    cd scripts/ts && bun check

# Run the scripts' tests
[group('scripts')]
scripts-test:
    cd scripts/ts && bun test
