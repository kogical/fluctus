#!/usr/bin/env bun
// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Plays a launcher progress bar on one dock icon, for recording README clips.
//
// Usage: just dock demo [app] [seconds] [countdown]
//   app        desktop file id of a running app in the dock (default org.kde.dolphin)
//   seconds    how long the bar takes to fill (default 4)
//   countdown  seconds to wait first, so you can start recording and hover the icon (default 5)
//
// The bar fills smoothly, then hides; with that app's window preview open, the preview's glass
// ripples as it finishes. Any app may send this signal (com.canonical.Unity.LauncherEntry).
import { $ } from "bun";

import { args, main, need, linuxOnly } from "../lib/cli.ts";
import { smoothstep } from "./ease.ts";

const FPS = 30;

await main(import.meta.path, async () => {
  linuxOnly("The dock demo");
  need(["gdbus"]);
  const [app = "org.kde.dolphin", seconds = "4", countdown = "5"] = args(
    {},
  ).positionals;
  const uri = `application://${app.replace(/\.desktop$/, "")}.desktop`;
  const update = (props: string) =>
    $`gdbus emit --session --object-path /com/canonical/unity/launcherentry/fluctusdemo --signal com.canonical.Unity.LauncherEntry.Update ${uri} ${props}`.quiet();
  const hide = () => update('{"progress-visible": <false>}');
  process.on("SIGINT", () => void hide().finally(() => process.exit(130)));

  if (Number(countdown) > 0) {
    console.log(
      `Start recording and hover the ${app} icon; progress starts in ${countdown} seconds.`,
    );
    await Bun.sleep(Number(countdown) * 1000);
  }
  const frames = Math.trunc(Number(seconds) * FPS);
  for (let i = 0; i <= frames; i++) {
    await update(
      `{"progress": <${smoothstep(i / frames).toFixed(4)}>, "progress-visible": <true>}`,
    );
    await Bun.sleep(1000 / FPS);
  }
  await Bun.sleep(400);
  await hide();
  console.log(
    "Done: the bar finished and hid (the preview ripples if it was open).",
  );
});
