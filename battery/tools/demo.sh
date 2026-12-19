#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Plays a scripted scene with a fake device in the installed Fluctus Battery, for recording
# README clips. Run it through `just battery demo <action>`:
#   start   restart plasmashell in demo mode, showing only the fake mouse at 0%
#   reset   put the mouse back at 0% without playing, ready for the next take
#   play    reset to 0%, then after a countdown (default 3 s, `just battery demo play 0` for
#           none) plug the mouse in and charge it smoothly to 100%. Run it again to replay.
#   loop    the same, replayed every few seconds until Ctrl+C
#   stop    remove the scene; the widget goes back to real devices
set -euo pipefail

dir="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}/fluctus"
scene="$dir/battery-demo.json"
fps=30
low=0
high=100

frame() { # percentage charging-state
    printf '[{"id":"demo-mouse","name":"Keychron M6","vendor":"Keychron","model":"M6","category":"mouse","transport":"wireless_dongle","available":true,"source":"demo","cells":[{"role":"primary","percentage":%s,"charging":"%s"}]}]\n' "$1" "$2" >"$scene.tmp"
    mv "$scene.tmp" "$scene"
}

# Eases from $1 to $2 percent over $3 seconds (smoothstep), one frame per 1/fps.
rise() {
    local frames
    frames=$(awk -v s="$3" -v f="$fps" 'BEGIN { printf "%d", s * f }')
    for ((i = 1; i <= frames; i++)); do
        frame "$(awk -v a="$1" -v b="$2" -v i="$i" -v n="$frames" 'BEGIN { t = i / n; printf "%.2f", a + (b - a) * t * t * (3 - 2 * t) }')" charging
        sleep "$(awk -v f="$fps" 'BEGIN { printf "%.4f", 1 / f }')"
    done
}

scene_once() {
    frame "$low" discharging; sleep 1.5
    frame "$low" charging; sleep 0.6
    rise "$low" "$high" 4
    frame "$high" full
}

countdown="${2:-3}"

case "${1:-play}" in
start)
    mkdir -p "$dir"
    frame "$low" discharging
    if systemctl --user is-active --quiet plasma-plasmashell.service 2>/dev/null; then
        systemctl --user set-environment FLUCTUS_BATTERY_DEMO="$scene"
        systemctl --user restart plasma-plasmashell.service
        systemctl --user unset-environment FLUCTUS_BATTERY_DEMO
    else
        kquitapp6 plasmashell || true
        for _ in $(seq 50); do pgrep -u "$(id -u)" -x plasmashell >/dev/null || break; sleep 0.2; done
        FLUCTUS_BATTERY_DEMO="$scene" kstart plasmashell >/dev/null 2>&1 &
    fi
    echo "Demo mode on: Fluctus Battery shows only a fake Keychron M6. Next: just battery demo play"
    ;;
reset)
    [[ -d "$dir" ]] || { echo "Run 'just battery demo start' first." >&2; exit 1; }
    frame "$low" discharging
    echo "Ready at ${low}%. Play with: just battery demo play"
    ;;
play | loop)
    [[ -f "$scene" ]] || { echo "Run 'just battery demo start' first." >&2; exit 1; }
    frame "$low" discharging
    if [[ "$countdown" != 0 ]]; then
        echo "Start recording; the scene plays in $countdown seconds."
        sleep "$countdown"
    else
        sleep 0.5 # let the ring settle back to the start
    fi
    if [[ "$1" == loop ]]; then
        while true; do scene_once; sleep 2; frame "$low" discharging; sleep 0.5; done
    fi
    scene_once
    echo "Done, holding at ${high}%. Replay with 'just battery demo play', or 'just battery demo stop'."
    ;;
stop)
    rm -f "$scene" "$scene.tmp"
    echo "Demo scene removed: the widget is back to real devices. Restart plasmashell to leave demo mode entirely."
    ;;
*)
    echo "usage: just battery demo start|reset|play|loop|stop [countdown seconds]" >&2
    exit 1
    ;;
esac
