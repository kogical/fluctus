# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Build, test, lint and format the whole repository. CI runs `just ci`.

# Build everything
[group('build')]
build:
    @bun scripts/ts/src/build/cli.ts build

# Force CMake to configure again (after installing new libraries or changing options)
[group('build')]
reconfigure:
    @bun scripts/ts/src/build/cli.ts reconfigure

# Delete build output: the CMake trees in build/ and Cargo's target/ (install records are kept)
[group('build')]
clean:
    @bun scripts/ts/src/build/cli.ts clean

# Format everything
[group('check')]
fmt: scripts-fmt
    @bun scripts/ts/src/build/cli.ts fmt

# Check formatting, lint and type-check: the scripts, docs/, compat/, rustfmt, clang-tidy and clippy (warnings are errors)
[group('check')]
lint: scripts-lint docs-check
    @bun scripts/ts/src/compat/cli.ts check
    @bun scripts/ts/src/build/cli.ts lint

# Run every test: the scripts, the Rust crates, then all C++ tests
[group('check')]
test: scripts-test
    @bun scripts/ts/src/build/cli.ts test

# Run the C++ tests under AddressSanitizer + UndefinedBehaviorSanitizer
[group('check')]
test-san:
    @bun scripts/ts/src/build/cli.ts test-san

# Everything CI runs
[group('check')]
ci: lint test test-san
