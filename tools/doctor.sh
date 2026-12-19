#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# `just doctor`: check the build tools and libraries every component needs, name the packages to
# install (pacman, apt or dnf) and say what to run next. Also catches a build tree or an installed
# Fluctus Glass left stale by a system upgrade.
#
# Usage: doctor.sh <repository root> <build dir> <install state dir>

root="$1"
build_dir="$2"
state_dir="$3"
cache="$build_dir/CMakeCache.txt"

if [ -t 1 ]; then bold=$'\e[1m'; red=$'\e[31m'; yellow=$'\e[33m'; green=$'\e[32m'; reset=$'\e[0m'
else bold=; red=; yellow=; green=; reset=; fi

# --- Package manager --------------------------------------------------------------------------
if command -v pacman >/dev/null; then pm=pacman; install_cmd="sudo pacman -S --needed"
elif command -v apt-get >/dev/null; then pm=apt; install_cmd="sudo apt install"
elif command -v dnf >/dev/null; then pm=dnf; install_cmd="sudo dnf install"
else pm=; install_cmd=; fi

# Package names: "pacman|apt|dnf" per dependency.
declare -A packages=(
    [cmake]="cmake|cmake|cmake"
    [ninja]="ninja|ninja-build|ninja-build"
    [c++]="gcc|g++|gcc-c++"
    [cargo]="rust|cargo|cargo"
    [ECM]="extra-cmake-modules|extra-cmake-modules|extra-cmake-modules"
    [Qt6Core]="qt6-base|qt6-base-dev|qt6-qtbase-devel"
    [Qt6Gui]="qt6-base|qt6-base-dev|qt6-qtbase-devel"
    [Qt6DBus]="qt6-base|qt6-base-dev|qt6-qtbase-devel"
    [Qt6Test]="qt6-base|qt6-base-dev|qt6-qtbase-devel"
    [Qt6Network]="qt6-base|qt6-base-dev|qt6-qtbase-devel"
    [Qt6Widgets]="qt6-base|qt6-base-dev|qt6-qtbase-devel"
    [Qt6Qml]="qt6-declarative|qt6-declarative-dev|qt6-qtdeclarative-devel"
    [Qt6Quick]="qt6-declarative|qt6-declarative-dev|qt6-qtdeclarative-devel"
    [Qt6ShaderTools]="qt6-shadertools|qt6-shadertools-dev|qt6-qtshadertools-devel"
    [KF6WindowSystem]="kwindowsystem|libkf6windowsystem-dev|kf6-kwindowsystem-devel"
    [KF6CoreAddons]="kcoreaddons|libkf6coreaddons-dev|kf6-kcoreaddons-devel"
    [KF6Config]="kconfig|libkf6config-dev|kf6-kconfig-devel"
    [KF6GuiAddons]="kguiaddons|libkf6guiaddons-dev|kf6-kguiaddons-devel"
    [KF6I18n]="ki18n|libkf6i18n-dev|kf6-ki18n-devel"
    [KF6ItemModels]="kitemmodels|libkf6itemmodels-dev|kf6-kitemmodels-devel"
    [KF6GlobalAccel]="kglobalaccel|libkf6globalaccel-dev|kf6-kglobalaccel-devel"
    [KF6Service]="kservice|libkf6service-dev|kf6-kservice-devel"
    [KF6KIO]="kio|libkf6kio-dev|kf6-kio-devel"
    [KF6ConfigWidgets]="kconfigwidgets|libkf6configwidgets-dev|kf6-kconfigwidgets-devel"
    [KF6KCMUtils]="kcmutils|libkf6kcmutils-dev|kf6-kcmutils-devel"
    [KF6WidgetsAddons]="kwidgetsaddons|libkf6widgetsaddons-dev|kf6-kwidgetsaddons-devel"
    [Plasma]="libplasma|libplasma-dev|libplasma-devel"
    [KF6PulseAudioQt]="pulseaudio-qt|libkf6pulseaudioqt-dev|kf6-pulseaudio-qt-devel"
    [PlasmaActivitiesStats]="plasma-activities-stats|libplasmaactivitiesstats-dev|plasma-activities-stats-devel"
    [LibTaskManager]="plasma-workspace|plasma-workspace-dev|plasma-workspace-devel"
    [KDecoration3]="kdecoration|libkdecorations3-dev|kdecoration-devel"
    [KWin]="kwin|kwin-dev|kwin-devel"
    [vulkan_core.h]="vulkan-headers|libvulkan-dev|vulkan-headers"
    [libvulkan.so]="vulkan-icd-loader|libvulkan-dev|vulkan-loader-devel"
)
package_for() {
    local names="${packages[$1]}"
    case "$pm" in
        pacman) echo "${names%%|*}" ;;
        apt) names="${names#*|}"; echo "${names%%|*}" ;;
        dnf) echo "${names##*|}" ;;
    esac
}

# --- Where things are looked up ---------------------------------------------------------------
# CMake package configs under the usual prefixes and CMAKE_PREFIX_PATH (Nix, custom prefixes).
search_roots=(/usr /usr/local)
IFS=: read -r -a extra_roots <<<"${CMAKE_PREFIX_PATH:-}"
search_roots+=("${extra_roots[@]}")
config_dirs=()
for prefix in "${search_roots[@]}"; do
    [ -n "$prefix" ] || continue
    for dir in "$prefix"/lib/cmake "$prefix"/lib64/cmake "$prefix"/lib/*-linux-gnu*/cmake "$prefix"/share/ECM/cmake; do
        [ -d "$dir" ] && config_dirs+=("$dir")
    done
done
declare -A configs=()
while IFS= read -r file; do
    name="${file##*/}"; name="${name%Config.cmake}"; name="${name%-config.cmake}"
    configs[$name]="$file"
done < <(find "${config_dirs[@]}" -maxdepth 2 \( -name '*Config.cmake' -o -name '*-config.cmake' \) 2>/dev/null)

# Headers and libraries: the compiler's own search path, plus the extra prefixes.
include_dirs=()
if command -v c++ >/dev/null; then
    while IFS= read -r dir; do include_dirs+=("$dir"); done < <(
        c++ -x c++ -E -v - </dev/null 2>&1 | sed -n '/^#include <...>/,/^End of search/{s/^ //p}')
fi
lib_dirs=()
for prefix in "${search_roots[@]}"; do
    [ -n "$prefix" ] || continue
    include_dirs+=("$prefix/include")
    for dir in "$prefix"/lib "$prefix"/lib64 "$prefix"/lib/*-linux-gnu*; do [ -d "$dir" ] && lib_dirs+=("$dir"); done
done
has_file() { local name="$1"; shift; for dir in "$@"; do [ -f "$dir/$name" ] && return 0; done; return 1; }

# --- Checks -----------------------------------------------------------------------------------
missing_required=()
missing_glass=()
report() {  # report <ok|missing|optional> <label> [package key] [required|glass]
    local status="$1" label="$2" key="${3:-}" group="${4:-required}" hint=""
    case "$status" in
        ok) printf '  %sok%s       %s\n' "$green" "$reset" "$label" ;;
        missing)
            if [ -n "$pm" ]; then hint=" ($(package_for "$key"))"; fi
            printf '  %smissing%s  %s%s\n' "$red" "$reset" "$label" "$hint"
            if [ "$group" = glass ]; then missing_glass+=("$key"); else missing_required+=("$key"); fi ;;
    esac
}
check_config() {  # check_config <config name> <label> <required|glass>
    if [ -n "${configs[$1]:-}" ]; then report ok "$2"; else report missing "$2" "$1" "$3"; fi
}

printf '%sBuild tools%s\n' "$bold" "$reset"
for tool in cmake ninja c++ cargo; do
    if command -v "$tool" >/dev/null; then report ok "$tool"; else report missing "$tool" "$tool"; fi
done
optional=()
for tool in ccache sccache mold lld run-clang-tidy rsvg-convert; do
    command -v "$tool" >/dev/null && optional+=("$tool")
done
[ ${#optional[@]} -eq 0 ] || printf '  optional: %s\n' "${optional[*]}"

printf '\n%sLibraries for Fluctus Dock, Battery, Updater and Media%s\n' "$bold" "$reset"
check_config ECM "extra-cmake-modules" required
for module in Core Gui DBus Network Qml Quick ShaderTools Test; do
    check_config "Qt6$module" "Qt 6 $module" required
done
for framework in WindowSystem CoreAddons Config GuiAddons I18n ItemModels GlobalAccel Service KIO; do
    check_config "KF6$framework" "KF6 $framework" required
done
check_config Plasma "libplasma" required
check_config KF6PulseAudioQt "PulseAudioQt (per-app volume in Fluctus Media)" required
check_config PlasmaActivitiesStats "Plasma Activities Stats" required
check_config LibTaskManager "Plasma task manager library" required

printf '\n%sLibraries for Fluctus Glass (optional; the rest builds without them)%s\n' "$bold" "$reset"
check_config KWin "KWin development files" glass
check_config KDecoration3 "KDecoration3" glass
check_config Qt6Widgets "Qt 6 Widgets" glass
for framework in ConfigWidgets KCMUtils WidgetsAddons; do
    check_config "KF6$framework" "KF6 $framework" glass
done
# KWin 6.8.4 and later include <vulkan/vulkan_core.h> in their headers.
if has_file vulkan/vulkan_core.h "${include_dirs[@]}"; then report ok "Vulkan headers"
else report missing "Vulkan headers" vulkan_core.h glass; fi
if has_file libvulkan.so "${lib_dirs[@]}"; then report ok "Vulkan library"
else report missing "Vulkan library" libvulkan.so glass; fi

# --- Stale state left behind by upgrades ------------------------------------------------------
stale=()
if [ -f "$cache" ]; then
    cargo_cached="$(sed -n 's/^CARGO_EXECUTABLE:FILEPATH=//p' "$cache")"
    if [ -n "$cargo_cached" ] && [ ! -e "$cargo_cached" ]; then
        stale+=("The build tree still points at $cargo_cached, which no longer exists.")
        needs_reconfigure=1
    fi
fi
kwin_version=""
if [ -n "${configs[KWin]:-}" ]; then
    kwin_version="$(sed -n 's/^set(PACKAGE_VERSION "\([^"]*\)").*/\1/p' "${configs[KWin]%/*}/KWinConfigVersion.cmake" 2>/dev/null)"
fi
glass_so="$(grep -m1 '/fluctusglass\.so$' "$state_dir/glass.manifest" 2>/dev/null)"
glass_built_for=""
if [ -n "$glass_so" ] && [ -f "$glass_so" ]; then
    # KWin only loads an effect whose plugin IID names its exact version.
    glass_built_for="$(grep -ao 'org\.kde\.kwin\.EffectPluginFactory[0-9.]*' "$glass_so" | head -n1)"
    glass_built_for="${glass_built_for#org.kde.kwin.EffectPluginFactory}"
fi
glass_outdated=0
if [ -n "$glass_built_for" ] && [ -n "$kwin_version" ] && [ "$glass_built_for" != "$kwin_version" ]; then
    stale+=("The installed Fluctus Glass was built for KWin $glass_built_for, but KWin $kwin_version is installed: KWin will not load it.")
    glass_outdated=1
fi

# --- Verdict ----------------------------------------------------------------------------------
dedupe() { printf '%s\n' "$@" | awk 'NF && !seen[$0]++' | tr '\n' ' ' | sed 's/ $//'; }
to_install=()
for key in "${missing_required[@]}" "${missing_glass[@]}"; do
    if [ -n "$pm" ]; then to_install+=("$(package_for "$key")"); fi
done

echo
if [ ${#stale[@]} -gt 0 ]; then
    for line in "${stale[@]}"; do printf '%s!%s %s\n' "$yellow" "$reset" "$line"; done
    echo
fi

steps=()
if [ ${#to_install[@]} -gt 0 ]; then
    if [ -n "$pm" ]; then steps+=("$install_cmd $(dedupe "${to_install[@]}")")
    else steps+=("# Install the missing packages listed above with your package manager"); fi
    [ -f "$cache" ] && steps+=("just reconfigure")
elif [ "${needs_reconfigure:-0}" -eq 1 ]; then
    steps+=("just reconfigure")
fi
if [ ${#missing_required[@]} -gt 0 ] || [ ${#to_install[@]} -gt 0 ] || [ "${needs_reconfigure:-0}" -eq 1 ]; then
    steps+=("just install")
elif [ $glass_outdated -eq 1 ]; then
    steps+=("just update")
fi
# A first install turns the effect on separately.
first_glass=0
[ ${#missing_glass[@]} -eq 0 ] && [ -z "$glass_so" ] && first_glass=1

if [ ${#steps[@]} -eq 0 ]; then
    printf '%sAll set.%s To build and install everything, run:\n' "$green" "$reset"
    printf '  %sjust install%s\n' "$bold" "$reset"
    [ $first_glass -eq 1 ] && printf '  %sjust glass enable%s\n' "$bold" "$reset"
    exit 0
fi
[ $first_glass -eq 1 ] && [ ${#missing_required[@]} -eq 0 ] && steps+=("just glass enable")

if [ ${#missing_required[@]} -gt 0 ]; then
    echo "Fluctus cannot build until the missing packages are installed. Run:"
elif [ ${#missing_glass[@]} -gt 0 ]; then
    echo "Fluctus Dock and Fluctus Battery build as is; Fluctus Glass needs the packages above. Run:"
else
    echo "Run:"
fi
for step in "${steps[@]}"; do printf '  %s%s%s\n' "$bold" "$step" "$reset"; done
if [ $glass_outdated -eq 1 ] || { [ -n "$glass_so" ] && [ ${#missing_glass[@]} -gt 0 ]; }; then
    echo "Then log out and back in: KWin loads the new Fluctus Glass only at login."
fi
[ ${#missing_required[@]} -eq 0 ]
