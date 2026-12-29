// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: GPL-3.0-or-later

#include "particlesservice.hpp"

#include "FluctusParticles/ParticlesProtocol.hpp"

#include <particles.h>

#include <QTest>

#include <array>

using namespace fluctus::particles;

class ParticlesLogicTests final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void serviceConfigClampingAndRoundtrip() {
        ParticlesService svc;
        svc.SetConfig(QVariantMap{
            {QString(protocol::key::kIntensity), 99.0},
            {QString(protocol::key::kWind), -999.0},
            {QString(protocol::key::kMaxSnowHeight), 2.0},
            {QString(protocol::key::kMinFlakeSize), 6.0},
            {QString(protocol::key::kMaxFlakeSize), 4.0},
            {QString(protocol::key::kFallSpeed), 9.0},
            {QString(protocol::key::kTurbulence), -2.0},
            {QString(protocol::key::kCursorRadius), 999.0},
            {QString(protocol::key::kMeltSpeed), 5.0},
            {QString(protocol::key::kAccumulatePlasmoids), false},
        });
        QCOMPARE(svc.config().slide_off_widgets, uint8_t{1});
        svc.SetConfig(QVariantMap{{QString(protocol::key::kSlideOffWidgets), false}});
        QCOMPARE(svc.GetState().value(QString(protocol::key::kSlideOffWidgets)).toBool(), false);
        // Snow never covers windows unless asked to.
        QCOMPARE(svc.config().screen_bottom_in_front, uint8_t{0});
        svc.SetConfig(QVariantMap{{QString(protocol::key::kScreenBottomInFront), true}});
        QCOMPARE(svc.config().screen_bottom_in_front, uint8_t{1});
        QCOMPARE(svc.GetState().value(QString(protocol::key::kScreenBottomInFront)).toBool(), true);
        QCOMPARE(svc.config().intensity, 2.5F);
        QCOMPARE(svc.config().wind, -180.0F);
        QCOMPARE(svc.config().max_snow_height, 4.0F);
        QCOMPARE(svc.config().min_flake_size, 6.0F);
        QCOMPARE(svc.config().max_flake_size, 6.0F);
        QCOMPARE(svc.config().fall_speed, 2.5F);
        QCOMPARE(svc.config().turbulence, 0.0F);
        QCOMPARE(svc.config().cursor_radius, 48.0F);
        QCOMPARE(svc.config().melt_speed, 2.0F);
        QCOMPARE(svc.config().accumulate_plasmoids, uint8_t{0});

        const QVariantMap state = svc.GetState();
        QCOMPARE(state.value(QString(protocol::key::kPreset)).toString(), QStringLiteral("snow"));
        QCOMPARE(state.value(QString(protocol::key::kAccumulatePlasmoids)).toBool(), false);
    }

    void ignoreListPersistenceAndToggle() {
        ParticlesService svc;
        QVERIFY(svc.toggleIgnored(QStringLiteral("plasmoid:12"), QStringLiteral("Digital Clock")));
        QVERIFY(svc.isIgnored(QStringLiteral("plasmoid:12")));
        QVERIFY(svc.toggleIgnored(QStringLiteral("app:konsole"), QStringLiteral("Konsole")));

        const QStringList serialized = svc.serializeIgnoredEntries();
        QCOMPARE(serialized.size(), 2);

        ParticlesService reloaded;
        reloaded.loadIgnoredEntries(serialized);
        QVERIFY(reloaded.isIgnored(QStringLiteral("plasmoid:12")));
        QVERIFY(reloaded.isIgnored(QStringLiteral("app:konsole")));
        QCOMPARE(reloaded.ignored().value(QStringLiteral("plasmoid:12")), QStringLiteral("Digital Clock"));

        QVERIFY(!reloaded.toggleIgnored(QStringLiteral("plasmoid:12"), QStringLiteral("Digital Clock")));
        QVERIFY(!reloaded.isIgnored(QStringLiteral("plasmoid:12")));
    }

    void plasmoidCollidersAndRustFfiRoundtrip() {
        ParticlesService svc;
        svc.setPlasmoidsDirect(QVariantList{
            QVariantMap{
                {QString(protocol::collider::kKey), QStringLiteral("plasmoid:7")},
                {QString(protocol::collider::kLabel), QStringLiteral("Weather")},
                {QString(protocol::collider::kX), 120.0},
                {QString(protocol::collider::kY), 220.0},
                {QString(protocol::collider::kWidth), 280.0},
                {QString(protocol::collider::kHeight), 180.0},
                {QString(protocol::collider::kRadius), 10.0},
                {QString(protocol::collider::kHasBackground), true},
            },
            // Too small: filtered out.
            QVariantMap{
                {QString(protocol::collider::kKey), QStringLiteral("plasmoid:tiny")},
                {QString(protocol::collider::kWidth), 4.0},
                {QString(protocol::collider::kHeight), 4.0},
            },
        });
        QCOMPARE(svc.plasmoids().size(), std::size_t{1});

        FpEngine *engine = fp_engine_new(&svc.config());
        QVERIFY(engine != nullptr);

        const PlasmoidCollider &p = svc.plasmoids()[0];
        const std::array<FpCollider, 1> colliders{FpCollider{
            .id = p.id,
            .x = p.x,
            .y = p.y,
            .width = p.width,
            .height = p.height,
            .corner_radius = p.radius,
            .kind = FP_COLLIDER_KIND_PLASMOID,
            .ignored = 0,
            .occludes = 1,
            .accumulates = 1,
            .glass = 0,
        }};

        FpFrameInput input{
            .dt_seconds = 1.0F / 60.0F,
            .bounds_x = 0.0F,
            .bounds_y = 0.0F,
            .bounds_width = 1280.0F,
            .bounds_height = 720.0F,
            .spawn_base_y = 24.0F,
            .cursor_x = 200.0F,
            .cursor_y = 260.0F,
            .cursor_valid = 1,
            .paused = 0,
            .pick_mode = 1,
            ._pad = 0,
            .colliders = colliders.data(),
            .collider_count = static_cast<uint32_t>(colliders.size()),
            .frozen = nullptr,
            .frozen_count = 0,
        };

        for (int i = 0; i < 180; ++i) {
            QCOMPARE(fp_engine_step(engine, &input), FP_STATUS_OK);
        }

        const FpStats stats = fp_engine_stats(engine);
        QVERIFY(stats.active_flakes > 50);
        QVERIFY(stats.total_snow_mass > 1.0F);
        QVERIFY(stats.snowcap_vertices > 0);

        const FpPickResult picked = fp_engine_pick_at(engine, 200.0F, 260.0F);
        QCOMPARE(picked.hit, uint8_t{1});
        QCOMPARE(picked.collider_id, p.id);

        QCOMPARE(fp_engine_burst_collider(engine, p.id), FP_STATUS_OK);
        fp_engine_destroy(engine);
    }

    void parsesPlasmaDesktopAppletsConfig() {
        const QString ini = QStringLiteral(R"(
[Containments][23]
formfactor=2
lastScreen=0
location=4
plugin=org.kde.panel

[Containments][43]
ItemGeometries-1920x1080=Applet-158:16,32,240,288,0;Applet-56:1376,16,544,368,0;
activityId=act-1
formfactor=0
lastScreen=0
location=0
plugin=org.kde.plasma.folder

[Containments][43][Applets][158]
plugin=com.kogical.fluctus.battery

[Containments][43][Applets][158][Configuration][Appearance]
cornerRadius=26

[Containments][43][Applets][56]
plugin=org.kde.plasma.comic
)");
        const OutputWorkArea beforePanel{
            .screenIndex = 0,
            .screenSize = QSize(1920, 1080),
            .workAreaOrigin = QPointF(0.0, 0.0),
        };
        const OutputWorkArea afterPanel{
            .screenIndex = 0,
            .screenSize = QSize(1920, 1080),
            .workAreaOrigin = QPointF(0.0, 24.0),
        };
        QVERIFY(beforePanel != afterPanel);
        QCOMPARE(afterPanel, (OutputWorkArea{.screenIndex = 0, .screenSize = QSize(1920, 1080), .workAreaOrigin = QPointF(0.0, 24.0)}));

        const auto parsedBefore = parsePlasmaAppletsConfig(ini, {beforePanel}, QStringLiteral("act-1"));
        const auto parsed = parsePlasmaAppletsConfig(ini, {afterPanel}, QStringLiteral("act-1"));
        QCOMPARE(parsedBefore.size(), std::size_t{2});
        QCOMPARE(parsed.size(), std::size_t{2});

        QCOMPARE(parsed[0].id, parsedBefore[0].id);
        QCOMPARE(parsedBefore[0].y, 32.0F);
        QCOMPARE(parsed[0].key, QStringLiteral("plasmoid:158"));
        QCOMPARE(parsed[0].label, QStringLiteral("Fluctus Battery"));
        QCOMPARE(parsed[0].radius, 26.0F);
        QCOMPARE(parsed[0].x, 16.0F);
        QCOMPARE(parsed[0].y, 56.0F); // 24 top bar + 32

        QCOMPARE(parsed[1].id, parsedBefore[1].id);
        QCOMPARE(parsedBefore[1].y, 16.0F);
        QCOMPARE(parsed[1].key, QStringLiteral("plasmoid:56"));
        QCOMPARE(parsed[1].label, QStringLiteral("Comic"));
        QCOMPARE(parsed[1].radius, 0.0F);
        QCOMPARE(parsed[1].x, 1376.0F);
        QCOMPARE(parsed[1].y, 40.0F); // 24 top bar + 16
    }
};

QTEST_GUILESS_MAIN(ParticlesLogicTests)
#include "test_particles_logic.moc"
