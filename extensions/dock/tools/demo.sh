#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Plays a launcher progress bar on one dock icon, for recording README clips. Run it through
# `just dock demo [app] [seconds] [countdown]`:
#   app        desktop file id of a running app in the dock (default org.kde.dolphin)
#   seconds    how long the bar takes to fill (default 4)
#   countdown  seconds to wait first, so you can start recording and hover the icon (default 5)
# The bar fills smoothly, then hides; with that app's window preview open, the preview's glass
# ripples as it finishes. Any app may send this signal (com.canonical.Unity.LauncherEntry).
set -euo pipefail

app="${1:-org.kde.dolphin}"
seconds="${2:-4}"
countdown="${3:-5}"
fps=30
uri="application://${app%.desktop}.desktop"

update() { # GVariant dict of launcher properties
    gdbus emit --session --object-path /com/canonical/unity/launcherentry/fluctusdemo \
        --signal com.canonical.Unity.LauncherEntry.Update "$uri" "$1" >/dev/null
}
trap 'update "{\"progress-visible\": <false>}"' INT TERM

if [[ "$countdown" != 0 ]]; then
    echo "Start recording and hover the ${app} icon; progress starts in ${countdown} seconds."
    sleep "$countdown"
fi

frames=$(awk -v s="$seconds" -v f="$fps" 'BEGIN { printf "%d", s * f }')
delay=$(awk -v f="$fps" 'BEGIN { printf "%.4f", 1 / f }')
for ((i = 0; i <= frames; i++)); do
    p=$(awk -v i="$i" -v n="$frames" 'BEGIN { t = i / n; printf "%.4f", t * t * (3 - 2 * t) }')
    update "{\"progress\": <$p>, \"progress-visible\": <true>}"
    sleep "$delay"
done
sleep 0.4
update "{\"progress-visible\": <false>}"
echo "Done: the bar finished and hid (the preview ripples if it was open)."
