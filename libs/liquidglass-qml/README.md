# Kogical.LiquidGlass

A Qt Quick (Qt 6.8+) glass material: one QML item and one fragment shader, with no Plasma or KDE dependency, so the folder drops into any CMake and Qt Quick project. Fluctus Dock draws its backgrounds with it.

Use it when your app draws glass itself, over its own content. To refract other windows behind yours, ask [Fluctus Glass](../../extensions/glass/README.md) through the [glass client](../glassclient/README.md) instead.

![The materials side by side](docs/demo.png)

## Features

- **The Fluctus Glass optics.** The same lens bezel, colour fringing, opposing specular rims, sheen and outside-only shadow as the KWin effect, generated from the same shader source.
- **Backdrop mode.** Give it the `Item` behind it and it refracts, fringes, frosts and saturates that content.
- **Overlay mode.** Without a backdrop it draws only the glass layers, meant to sit on top of compositor blur (KWin blur-behind, for example).
- **Recipes.** `liquid`, `frosted`, `acrylic` (with grain), `clear` and `solid`, each in light and dark. Every value can be overridden.

## Use

```cmake
add_subdirectory(third_party/liquidglass)
target_link_libraries(myapp PRIVATE kogical_liquidglass)
```

```qml
import Kogical.LiquidGlass

Item {
    Image { id: wallpaper; anchors.fill: parent; source: "wall.jpg" }

    LiquidGlass {
        width: 520; height: 72; radius: 26
        material: "liquid"          // liquid | frosted | acrylic | clear | solid
        dark: true
        backdrop: wallpaper         // omit for overlay mode (compositor blur)
        highlight: 1.0              // any recipe value can be overridden
    }
}
```

It's a static QML module without a plugin. Its files live under `qrc:/qt/qml/Kogical/LiquidGlass`, which is on Qt's default import path, so linking the target is all you need.

## Demo

```sh
cd examples/demo
cmake -S . -B build -G Ninja && cmake --build build
./build/liquidglass_demo                 # interactive
./build/liquidglass_demo --grab out.png  # render one frame to a PNG and exit
```

## Key properties

| Property | Meaning |
|---|---|
| `material`, `dark` | Recipe selection (see `GlassMaterials.qml`) |
| `radius` | Corner radius (px) |
| `tint`, `tintAlpha` | Body colour and opacity |
| `bezel`, `refraction`, `dispersion` | Lens width, displacement (px), RGB split |
| `frost`, `saturation`, `brightness` | Backdrop blur 0–1 and colour lift (backdrop mode) |
| `highlight`, `highlightWidth`, `lightAngle`, `sheen` | Rim specular and lighting |
| `edgeShade`, `grain` | Refraction darkening band, film grain |
| `innerBorderColor`, `outerBorderColor`, `borderWidth` | Dual hairline |
| `shadowColor`, `shadowBlur`, `shadowOffsetX/Y` | Outside-only drop shadow |

How it's generated from the shared shader: [docs/liquidglass/engine.md](../../docs/liquidglass/engine.md).

Licensed under [Apache-2.0](../../LICENSE).
