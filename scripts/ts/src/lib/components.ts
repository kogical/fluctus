// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// The installable components: their CMake install component, build targets, tests and Plasma
// plugin id. Everything that builds, tests or installs one component reads it from here.

export type Applet = "dock" | "battery" | "updater" | "media";
export type ComponentName = Applet | "glass" | "particles";

export interface Component {
  name: ComponentName;
  title: string;
  /** CMake targets that build the installable plugin(s). */
  targets: string[];
  /** CMake test targets; CTest runs the tests labelled with the component's name. */
  tests: string[];
  /** The Plasma applet id, for applets. */
  applet?: string;
}

export const COMPONENTS: Record<ComponentName, Component> = {
  dock: {
    name: "dock",
    title: "Fluctus Dock",
    applet: "com.kogical.fluctus.dock",
    targets: ["com.kogical.fluctus.dock"],
    tests: [
      "test_dock_physics",
      "test_dock_layout_item",
      "test_stacks",
      "test_stack_apps_model",
      "test_stack_drop_policy",
      "test_stack_editor",
      "test_app_picker_model",
      "test_stack_store",
      "test_stack_config_entry",
      "test_stack_anchors",
      "test_drag_intent_policy",
      "test_stack_pin_swap",
      "test_pin_entry",
      "test_drag_to_create",
    ],
  },
  battery: {
    name: "battery",
    title: "Fluctus Battery",
    applet: "com.kogical.fluctus.battery",
    targets: ["com.kogical.fluctus.battery"],
    tests: ["test_battery_core"],
  },
  updater: {
    name: "updater",
    title: "Fluctus Updater",
    applet: "com.kogical.fluctus.updater",
    targets: ["com.kogical.fluctus.updater"],
    tests: ["test_updater_core"],
  },
  media: {
    name: "media",
    title: "Fluctus Media",
    applet: "com.kogical.fluctus.media",
    targets: ["com.kogical.fluctus.media"],
    tests: ["test_media_core"],
  },
  glass: {
    name: "glass",
    title: "Fluctus Glass",
    targets: [
      "fluctusglass",
      "kwin_fluctusglass_config",
      "fluctus_glass_qmlplugin",
    ],
    tests: ["test_glass_logic", "test_glassclient", "test_glassrequest"],
  },
  particles: {
    name: "particles",
    title: "Fluctus Particles",
    targets: ["fluctusparticles", "kwin_fluctusparticles_config"],
    tests: ["test_particles_logic"],
  },
};

/** The Plasma applets, in install order. */
export const APPLETS: readonly Applet[] = [
  "dock",
  "battery",
  "updater",
  "media",
];

export const NAMES: readonly ComponentName[] = [
  ...APPLETS,
  "glass",
  "particles",
];

export const isApplet = (name: string): name is Applet =>
  APPLETS.some((a) => a === name);

export function isComponent(name: string): name is ComponentName {
  return NAMES.some((n) => n === name);
}
