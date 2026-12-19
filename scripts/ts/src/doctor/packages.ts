// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Which package provides each build dependency, per package manager.

export type PackageManager = "pacman" | "apt" | "dnf";

/** The install command line for each package manager. */
export const INSTALL: Record<PackageManager, string> = {
  pacman: "sudo pacman -S --needed",
  apt: "sudo apt install",
  dnf: "sudo dnf install",
};

const QT_BASE = {
  pacman: "qt6-base",
  apt: "qt6-base-dev",
  dnf: "qt6-qtbase-devel",
};
const QT_DECLARATIVE = {
  pacman: "qt6-declarative",
  apt: "qt6-declarative-dev",
  dnf: "qt6-qtdeclarative-devel",
};

const kf6 = (pacman: string): Record<PackageManager, string> => ({
  pacman,
  apt: `libkf6${pacman}-dev`,
  dnf: `kf6-${pacman}-devel`,
});

/** Package names, keyed by the tool, CMake config or file the doctor looks for. */
export const PACKAGES: Record<string, Record<PackageManager, string>> = {
  cmake: { pacman: "cmake", apt: "cmake", dnf: "cmake" },
  ninja: { pacman: "ninja", apt: "ninja-build", dnf: "ninja-build" },
  "c++": { pacman: "gcc", apt: "g++", dnf: "gcc-c++" },
  cargo: { pacman: "rust", apt: "cargo", dnf: "cargo" },
  ECM: {
    pacman: "extra-cmake-modules",
    apt: "extra-cmake-modules",
    dnf: "extra-cmake-modules",
  },
  Qt6Core: QT_BASE,
  Qt6Gui: QT_BASE,
  Qt6DBus: QT_BASE,
  Qt6Test: QT_BASE,
  Qt6Network: QT_BASE,
  Qt6Widgets: QT_BASE,
  Qt6Qml: QT_DECLARATIVE,
  Qt6Quick: QT_DECLARATIVE,
  Qt6ShaderTools: {
    pacman: "qt6-shadertools",
    apt: "qt6-shadertools-dev",
    dnf: "qt6-qtshadertools-devel",
  },
  KF6WindowSystem: kf6("kwindowsystem"),
  KF6CoreAddons: kf6("kcoreaddons"),
  KF6Config: kf6("kconfig"),
  KF6GuiAddons: kf6("kguiaddons"),
  KF6I18n: kf6("ki18n"),
  KF6ItemModels: kf6("kitemmodels"),
  KF6GlobalAccel: kf6("kglobalaccel"),
  KF6Service: kf6("kservice"),
  KF6KIO: kf6("kio"),
  KF6ConfigWidgets: kf6("kconfigwidgets"),
  KF6KCMUtils: kf6("kcmutils"),
  KF6WidgetsAddons: kf6("kwidgetsaddons"),
  Plasma: { pacman: "libplasma", apt: "libplasma-dev", dnf: "libplasma-devel" },
  KF6PulseAudioQt: {
    pacman: "pulseaudio-qt",
    apt: "libkf6pulseaudioqt-dev",
    dnf: "kf6-pulseaudio-qt-devel",
  },
  PlasmaActivitiesStats: {
    pacman: "plasma-activities-stats",
    apt: "libplasmaactivitiesstats-dev",
    dnf: "plasma-activities-stats-devel",
  },
  LibTaskManager: {
    pacman: "plasma-workspace",
    apt: "plasma-workspace-dev",
    dnf: "plasma-workspace-devel",
  },
  KDecoration3: {
    pacman: "kdecoration",
    apt: "libkdecorations3-dev",
    dnf: "kdecoration-devel",
  },
  KWin: { pacman: "kwin", apt: "kwin-dev", dnf: "kwin-devel" },
  "vulkan_core.h": {
    pacman: "vulkan-headers",
    apt: "libvulkan-dev",
    dnf: "vulkan-headers",
  },
  "libvulkan.so": {
    pacman: "vulkan-icd-loader",
    apt: "libvulkan-dev",
    dnf: "vulkan-loader-devel",
  },
};

/** The packages to install for `keys`, without duplicates, in first-seen order. */
export function packagesFor(
  pm: PackageManager,
  keys: readonly string[],
): string[] {
  return [
    ...new Set(
      keys
        .map((key) => PACKAGES[key]?.[pm])
        .filter((name) => name !== undefined),
    ),
  ];
}
