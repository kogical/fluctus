# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Install, update and remove Fluctus on this machine.

# Check the build tools and libraries, and say what to install and run next
[group('install')]
doctor:
    @bun scripts/ts/src/doctor/cli.ts

# Install every component that can be built here (asks for sudo when needed)
[group('install')]
install:
    @bun scripts/ts/src/install/cli.ts install

# Remove every installed component
[group('install')]
uninstall:
    @bun scripts/ts/src/install/cli.ts uninstall

# Go to the newest release (channel=stable) or main (channel=main), reinstall all, restart (restart=ask|yes|no)
[group('install')]
[positional-arguments]
update *args:
    @bun scripts/ts/src/install/cli.ts update "$@"
