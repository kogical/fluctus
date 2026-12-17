# Fluctus Glass client

A small Apache-2.0 library that lets any Qt app ask [Fluctus Glass](../../glass/README.md) for Liquid Glass behind parts of its own windows. It talks to the effect over D-Bus and links no GPL code, so you can embed it anywhere.

| Piece | For | Installed |
| --- | --- | --- |
| `Kogical.FluctusGlass` | QML: `GlassArea`, `GlassProfile`, `GlassSettingsDialog` | with Fluctus Glass, on the system QML path |
| `Fluctus::GlassClient` | C++: `GlassRequest`, `GlassProfile`, `GlassProtocol.hpp` | static library in this repository |
| `Fluctus::GlassWidgets` | Qt Widgets: `GlassMaterialWidget`, `GlassSettingsDialog` | static library in this repository (the Desktop Effects page uses it) |

## QML

```qml
import QtQuick
import Kogical.FluctusGlass

Window {
    color: "transparent"           // keep the area behind the glass see-through

    GlassArea {
        anchors.fill: parent
        anchors.margins: 16
        radius: 24
        profile: Plasmoid.configuration.glassProfile // optional: a saved GlassProfile JSON string
    }
}
```

`GlassArea` draws nothing itself. It tells the effect where your glass is and keeps that up to date as the item moves or resizes.

| Property | Meaning |
| --- | --- |
| `glassEnabled` | Turn the request on or off without removing the item |
| `mode` | `"glass"` (default), `"plain"` (frosted blur, even in global mode) or `"none"` (no backdrop effect) |
| `blurOnly` | Only set a rounded blur region; it becomes glass when the user runs global mode |
| `followGlobal`, `profile` | Use the user's global look, or a saved profile |
| `intensity` | Overall strength, 0–2 (default 1) |
| `radius`, `tint`, `bezel`, `refraction`, `dispersion`, `magnify`, `frost`, `saturation`, `brightness` | The material |
| `highlight`, `highlightWidth`, `sheen`, `lightAngle`, `edgeShade`, `grain`, borders, shadow | Lighting and finish |
| `pointerLight`, `pointerBulge`, `pointerRadius` | How the glass reacts to the pointer |
| `available`, `active` | Read-only: the effect is running, and it is rendering this area |

The complete list is in [GlassArea.hpp](qml/GlassArea.hpp); runnable demos are in [glass/examples](../../glass/examples/).

## Let users tune the glass

`GlassSettingsDialog` lets users customize Liquid Glass for your app alone, with **Global Default**, **Light**, **Medium**, **Full**, **Crystal**, **Plain Blur**, **Off**, **Reset to Global Defaults** and live sliders:

```qml
import QtQuick.Controls as QQC2
import Kogical.FluctusGlass

QQC2.Button {
    text: qsTr("Customize Liquid Glass…")
    onClicked: glassDialog.open()
}

GlassSettingsDialog {
    id: glassDialog
    profile: page.cfg_glassProfile
    onProfileChanged: page.cfg_glassProfile = profile
}
```

The Qt Widgets version:

```cpp
#include <FluctusGlass/GlassSettingsDialog.hpp>

if (const auto updated = fluctus::glass::GlassSettingsDialog::editProfile(savedJson, this)) {
    savedJson = *updated;
}
```

## C++

```cpp
#include <FluctusGlass/GlassRequest.hpp>

auto *glass = new fluctus::glass::GlassRequest(this);
glass->setWindow(window);
glass->setParameters(fluctus::glass::GlassParameters::preset(u"crystal"));
glass->setRegion(QRectF(16, 16, 400, 64), 24);
```

`setRegion` also sets the matching KWin blur region. That region gives the glass its shape, and it's what people without Fluctus Glass see: plain blur.

## The protocol

The D-Bus contract (service `com.kogical.Fluctus.Glass`, interface `com.kogical.Fluctus.Glass1`) is documented in [GlassProtocol.hpp](include/FluctusGlass/GlassProtocol.hpp). An app can only ask for glass on its own windows: the effect checks the caller's process id.

Licensed under [Apache-2.0](../../LICENSE).
