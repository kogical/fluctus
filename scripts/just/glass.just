# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Fluctus Glass. Run `just` here, or `just glass <recipe>` from the repository root.

import 'common.just'

effect := "fluctusglass"
targets := "fluctusglass kwin_fluctusglass_config fluctus_glass_qmlplugin"
kwin := "dbus-send --session --print-reply --dest=org.kde.KWin"

# List the glass recipes
[private]
default:
    @just --list

# Build the KWin effect, its settings page and the Kogical.FluctusGlass QML module
build: (configure preset) (has-kwin preset) (compile preset targets)

# Build and run the effect's unit tests
test: (configure preset) (has-kwin preset) (compile preset "test_glass_logic") (ctest preset "glass")

# Same tests under AddressSanitizer + UndefinedBehaviorSanitizer
test-san: (configure san_preset) (has-kwin san_preset) (compile san_preset "test_glass_logic") (ctest san_preset "glass")

# Install the effect (asks for sudo when the prefix is not writable); then run `just glass enable`
install: build (install-component "glass")

# Remove the installed effect (and turn it off first)
uninstall: disable-if-installed (uninstall-component "glass")

# Reinstall the effect and restart it in the running KWin. KWin never unloads a plugin, so new
# code only runs after you log out and back in; the restart applies settings and resets state.
update: install reload

# Restart the effect in the running KWin. It keeps running the code KWin loaded at login: log out
# and back in to run a new build.
reload:
    -@{{ kwin }} /Effects org.kde.kwin.Effects.unloadEffect string:{{ effect }} >/dev/null
    @{{ kwin }} /Effects org.kde.kwin.Effects.loadEffect string:{{ effect }} >/dev/null
    @echo "Restarted {{ effect }} in KWin."
    @just relogin-notice

# The one step people miss: say it loudly (bold yellow box on a terminal, plain text otherwise).
[private]
relogin-notice:
    #!/usr/bin/env bash
    if [ -t 1 ]; then b=$'\e[1;33m'; r=$'\e[0m'; else b=; r=; fi
    printf '\n%s┃ LOG OUT AND BACK IN to run the new Fluctus Glass build.%s\n' "$b" "$r"
    printf '%s┃ KWin keeps running the effect code it loaded at login; until then you are testing the OLD build.%s\n\n' "$b" "$r"

# Turn the effect on, now and for future sessions
enable:
    kwriteconfig6 --file kwinrc --group Plugins --key {{ effect }}Enabled true
    @{{ kwin }} /Effects org.kde.kwin.Effects.loadEffect string:{{ effect }} >/dev/null

# Turn the effect off, now and for future sessions
disable:
    kwriteconfig6 --file kwinrc --group Plugins --key {{ effect }}Enabled false
    -@{{ kwin }} /Effects org.kde.kwin.Effects.unloadEffect string:{{ effect }} >/dev/null 2>&1

# Run the freshly built effect in a nested, isolated KWin (see tools/run-nested.sh for options)
nested *args: build
    "{{ root }}/extensions/glass/tools/run-nested.sh" "{{ build_dir }}" {{ args }}

# Score the effect against Apple's Liquid Glass reference images (see tools/verify-glass-parity.py)
parity out=(build_dir / "parity") *args: build
    python3 "{{ root }}/extensions/glass/tools/verify-glass-parity.py" --build "{{ build_dir }}" --out "{{ out }}" {{ args }}

# A/B resource benchmark of the loaded effect vs stock blur in this session (~20 min; see tools/bench/bench.py)
bench *args:
    python3 "{{ root }}/extensions/glass/tools/bench/bench.py" --out "{{ build_dir }}/bench.json" {{ args }}

[private]
disable-if-installed:
    @[ ! -f "{{ state_dir }}/glass.manifest" ] || just disable

# Stop with a clear message when CMake skipped the effect (missing KWin or Vulkan headers).
[private]
has-kwin p:
    @grep -q '^FLUCTUS_GLASS_KWIN_VERSION:' "{{ root }}/build/{{ p }}/CMakeCache.txt" || \
        { "{{ root }}/tools/glass-skipped.sh" "{{ root }}/build/{{ p }}/CMakeCache.txt" "{{ state_dir }}"; exit 1; }
