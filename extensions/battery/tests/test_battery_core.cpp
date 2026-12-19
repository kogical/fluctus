// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "backend/BatteryDeviceModel.hpp"
#include "core/AdaptiveLayout.hpp"
#include "core/BatteryLogic.hpp"
#include "core/BatteryTypes.hpp"

#include <QtTest/QtTest>

using namespace fluctus::battery;

class TestBatteryCore : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void primaryPercentagePrefersPrimaryThenMinLR() {
        core::BatteryDevice earbuds;
        earbuds.powerAvailable = true;
        earbuds.cells = {
            core::BatteryCell{.role = core::CellRole::Left, .percentage = 84.0, .coarse = core::CoarseLevel::None, .charging = core::ChargingState::Discharging, .voltageMv = std::nullopt},
            core::BatteryCell{.role = core::CellRole::Right, .percentage = 62.0, .coarse = core::CoarseLevel::None, .charging = core::ChargingState::Discharging, .voltageMv = std::nullopt},
            core::BatteryCell{.role = core::CellRole::Case, .percentage = 95.0, .coarse = core::CoarseLevel::None, .charging = core::ChargingState::Full, .voltageMv = std::nullopt},
        };
        const auto pct = core::primaryPercentage(earbuds);
        QVERIFY(pct.has_value());
        QCOMPARE(*pct, 62.0);

        core::BatteryDevice coarseOnly;
        coarseOnly.powerAvailable = true;
        coarseOnly.cells = {
            core::BatteryCell{.role = core::CellRole::Primary, .percentage = std::nullopt, .coarse = core::CoarseLevel::Low, .charging = core::ChargingState::Unknown, .voltageMv = std::nullopt},
        };
        const auto coarsePct = core::primaryPercentage(coarseOnly);
        QVERIFY(coarsePct.has_value());
        QCOMPARE(*coarsePct, 20.0);
    }

    void unreadableBatteriesStayVisibleAndNeedPermission() {
        auto stub = [](std::string id, core::UnavailableReason reason) {
            core::BatteryDevice dev;
            dev.id = id;
            dev.name = id;
            dev.powerAvailable = false;
            dev.unavailableReason = reason;
            return dev;
        };
        const std::vector<core::BatteryDevice> devices{
            stub("keychron", core::UnavailableReason::PermissionDenied),
            stub("asleep", core::UnavailableReason::DeviceAsleep),
            stub("led", core::UnavailableReason::UnsupportedProtocol),
            stub("keychron", core::UnavailableReason::PermissionDenied),
        };

        core::FilterOptions hideStubs;
        hideStubs.showStubs = false;
        const auto visible = core::sortAndFilterDevices(devices, hideStubs);
        QCOMPARE(visible.size(), std::size_t{3});
        for (const auto &dev : visible) {
            QVERIFY(dev.id != "led");
        }

        const auto needing = core::devicesNeedingPermission(devices);
        QCOMPARE(needing.size(), std::size_t{1});
        QCOMPARE(needing.front(), std::string("keychron"));
    }

    void severityAndFormatting() {
        QCOMPARE(core::classifySeverity(8.0, core::ChargingState::Discharging), core::BatterySeverity::Critical);
        QCOMPARE(core::classifySeverity(18.0, core::ChargingState::Discharging), core::BatterySeverity::Warning);
        QCOMPARE(core::classifySeverity(8.0, core::ChargingState::Charging), core::BatterySeverity::Charging);
        QCOMPARE(core::classifySeverity(100.0, core::ChargingState::Full), core::BatterySeverity::Full);
        QCOMPARE(core::classifySeverity(65.0, core::ChargingState::Discharging), core::BatterySeverity::Normal);
        QCOMPARE(core::classifySeverity(std::nullopt, core::ChargingState::Unknown), core::BatterySeverity::Unknown);

        QCOMPARE(core::formatPercentage(83.4, core::CoarseLevel::None), std::string("83%"));
        QCOMPARE(core::formatPercentage(std::nullopt, core::CoarseLevel::Low), std::string("Low"));
        QCOMPARE(core::formatPercentage(std::nullopt, core::CoarseLevel::None), std::string("—"));
    }

    void adaptiveLayoutBreakpointsAcrossResolutions() {
        // Tiny 24px top/bottom panel bar
        const auto micro = core::computeLayoutMetrics(120.0, 24.0, true, false);
        QCOMPARE(micro.mode, core::FormMode::MicroPanel);
        QVERIFY(!micro.showSecondaryLabel);
        QVERIFY(micro.fontSizePx >= 9.5 && micro.fontSizePx <= 13.0);
        QVERIFY(micro.iconSize >= 12.0 && micro.iconSize <= 20.0);

        // Standard 44px panel
        const auto standard = core::computeLayoutMetrics(140.0, 44.0, true, false);
        QCOMPARE(standard.mode, core::FormMode::CompactPanel);
        QVERIFY(standard.showSecondaryLabel);

        // Narrow 30px vertical panel
        const auto vertical = core::computeLayoutMetrics(30.0, 180.0, true, true);
        QCOMPARE(vertical.mode, core::FormMode::MicroPanel);
        QVERIFY(vertical.stackVertically);

        // Tiny desktop tile
        const auto tinyDesk = core::computeLayoutMetrics(150.0, 140.0, false, false);
        QCOMPARE(tinyDesk.mode, core::FormMode::DesktopTiny);
        QCOMPARE(tinyDesk.columns, 1);
        QVERIFY(tinyDesk.ringSize >= 42.0);

        // Compact desktop card
        const auto compactDesk = core::computeLayoutMetrics(280.0, 240.0, false, false);
        QCOMPARE(compactDesk.mode, core::FormMode::DesktopCompact);
        QCOMPARE(compactDesk.columns, 1);

        // Wide 4K desktop dashboard
        const auto wideDesk = core::computeLayoutMetrics(640.0, 320.0, false, false);
        QCOMPARE(wideDesk.mode, core::FormMode::DesktopExpanded);
        QVERIFY(wideDesk.columns >= 3 && wideDesk.columns <= 4);
    }

    void parsesScintillaJsonAndUpdatesModel() {
        const QByteArray json = R"([
            {
                "id": "sysfs:AC",
                "name": "AC Adapter",
                "vendor": null,
                "model": null,
                "category": "line_power",
                "transport": "internal",
                "available": false,
                "source": null,
                "unavailable_reason": "no_battery",
                "cells": []
            },
            {
                "id": "bt:11:22:33:44:55:66",
                "name": "Pro Earbuds",
                "vendor": "Acme",
                "model": "Buds 2",
                "category": "earbuds",
                "transport": "ble",
                "available": true,
                "source": "ble_gatt",
                "unavailable_reason": null,
                "cells": [
                    {"role": "left", "percentage": 40.0, "coarse": null, "charging": "discharging", "voltage_mv": null},
                    {"role": "right", "percentage": 35.0, "coarse": null, "charging": "discharging", "voltage_mv": null},
                    {"role": "case", "percentage": 90.0, "coarse": null, "charging": "charging", "voltage_mv": 4150}
                ]
            },
            {
                "id": "sysfs:BAT0",
                "name": "Laptop Battery",
                "vendor": "Lenovo",
                "model": "BAT0",
                "category": "laptop",
                "transport": "internal",
                "available": true,
                "source": "sysfs",
                "unavailable_reason": null,
                "cells": [
                    {"role": "primary", "percentage": 83.0, "coarse": null, "charging": "discharging", "voltage_mv": 12400}
                ]
            },
            {
                "id": "usb:1234:5678",
                "name": "Wired Keyboard",
                "vendor": null,
                "model": null,
                "category": "keyboard",
                "transport": "usb",
                "available": false,
                "source": null,
                "unavailable_reason": "no_battery",
                "cells": []
            }
        ])";

        const auto parsed = backend::parseScintillaJson(json);
        QCOMPARE(parsed.size(), std::size_t{4});

        backend::BatteryDeviceModel model;
        model.setRawDevices(parsed);

        // Default filter hides line_power and stubs -> 2 devices, Laptop first
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(model.batteryCount(), 2);
        QVERIFY(model.hasAnyBattery());
        QCOMPARE(model.primaryName(), QStringLiteral("Laptop Battery"));
        QCOMPARE(model.primaryPercentageText(), QStringLiteral("83%"));
        QCOMPARE(model.chargingCount(), 1); // Earbuds case is charging

        const QModelIndex idx0 = model.index(0, 0);
        const QModelIndex idx1 = model.index(1, 0);
        QCOMPARE(model.data(idx0, backend::BatteryDeviceModel::NameRole).toString(), QStringLiteral("Laptop Battery"));
        QCOMPARE(model.data(idx1, backend::BatteryDeviceModel::NameRole).toString(), QStringLiteral("Pro Earbuds"));
        QCOMPARE(model.data(idx1, backend::BatteryDeviceModel::PercentageRole).toDouble(), 35.0);
        QCOMPARE(model.data(idx1, backend::BatteryDeviceModel::CellCountRole).toInt(), 3);

        // Enable stubs & pin earbuds as preferred device
        core::FilterOptions opts;
        opts.showStubs = true;
        opts.hideLinePower = true;
        opts.preferredDeviceId = "bt:11:22:33:44:55:66";
        model.setFilterOptions(opts, 20.0, 10.0);

        QCOMPARE(model.rowCount(), 3);
        QCOMPARE(model.primaryName(), QStringLiteral("Pro Earbuds"));
        QCOMPARE(model.primaryPercentageText(), QStringLiteral("35%"));

        // Malformed JSON safely yields empty vector
        QVERIFY(backend::parseScintillaJson(QByteArray("{not-an-array")).empty());

        // Network transport (e.g. KDE Connect) parses and labels cleanly
        QCOMPARE(core::parseTransport("network"), core::Transport::Network);
        const QByteArray netJson = R"([{
            "id": "bt:AA:BB:CC:DD:EE:01",
            "name": "Pixel 9",
            "vendor": null,
            "model": null,
            "category": "phone",
            "transport": "network",
            "available": true,
            "source": "kdeconnect",
            "unavailable_reason": null,
            "cells": [
                {"role": "primary", "percentage": 29.0, "coarse": null, "charging": "discharging", "voltage_mv": null}
            ]
        }])";
        const auto netDevices = backend::parseScintillaJson(netJson);
        QCOMPARE(netDevices.size(), std::size_t{1});
        QCOMPARE(netDevices[0].transport, core::Transport::Network);
        backend::BatteryDeviceModel netModel;
        netModel.setRawDevices(netDevices);
        QCOMPARE(
            netModel.data(netModel.index(0, 0), backend::BatteryDeviceModel::TransportLabelRole).toString(),
            QStringLiteral("Network")
        );
    }

    void hiddenDevicesExcludedFromModelButKeptInAllDevices() {
        auto makeBattery = [](std::string id, std::string name, core::DeviceCategory cat, double pct) {
            core::BatteryDevice dev;
            dev.id = std::move(id);
            dev.name = std::move(name);
            dev.category = cat;
            dev.powerAvailable = true;
            dev.cells = {
                core::BatteryCell{
                    .role = core::CellRole::Primary,
                    .percentage = pct,
                    .coarse = core::CoarseLevel::None,
                    .charging = core::ChargingState::Discharging,
                    .voltageMv = std::nullopt,
                },
            };
            return dev;
        };

        core::BatteryDevice permDevice;
        permDevice.id = "hid:keychron";
        permDevice.name = "Keychron Receiver";
        permDevice.category = core::DeviceCategory::Keyboard;
        permDevice.powerAvailable = false;
        permDevice.unavailableReason = core::UnavailableReason::PermissionDenied;

        std::vector<core::BatteryDevice> raw{
            makeBattery("hid:mouse", "Gaming Mouse", core::DeviceCategory::Mouse, 53.0),
            makeBattery("bt:phone", "Phone", core::DeviceCategory::Phone, 100.0),
            permDevice,
        };

        backend::BatteryDeviceModel model;
        model.setRawDevices(raw);

        // Initially all 3 devices appear (2 readable batteries + 1 needing permission)
        QCOMPARE(model.rowCount(), 3);
        QCOMPARE(model.batteryCount(), 2);
        QCOMPARE(model.allDevices().size(), 3);
        QCOMPARE(model.permissionNeededNames().size(), 1);

        // Hide the phone (even if preferred) and the permission-needed receiver
        core::FilterOptions opts;
        opts.preferredDeviceId = "bt:phone";
        opts.hiddenDeviceIds = {"bt:phone", "hid:keychron"};
        model.setFilterOptions(opts, 20.0, 10.0);

        // Filtered model only has the mouse; summary falls back to the mouse; permission notice clears
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.batteryCount(), 1);
        QCOMPARE(model.primaryId(), QStringLiteral("hid:mouse"));
        QCOMPARE(model.primaryName(), QStringLiteral("Gaming Mouse"));
        QVERIFY(model.permissionNeededNames().isEmpty());

        // allDevices still contains all 3 candidate devices so Settings checkboxes can unhide them
        QCOMPARE(model.allDevices().size(), 3);
    }

    void refreshWithSameDevicesUsesDataChangedNotModelReset() {
        auto makeBattery = [](std::string id, double pct) {
            core::BatteryDevice dev;
            dev.id = id;
            dev.name = id;
            dev.category = core::DeviceCategory::Mouse;
            dev.powerAvailable = true;
            dev.cells = {
                core::BatteryCell{
                    .role = core::CellRole::Primary,
                    .percentage = pct,
                    .coarse = core::CoarseLevel::None,
                    .charging = core::ChargingState::Discharging,
                    .voltageMv = std::nullopt,
                },
            };
            return dev;
        };

        backend::BatteryDeviceModel model;
        model.setRawDevices({makeBattery("hid:mouse", 53.0), makeBattery("bt:phone", 90.0)});

        QSignalSpy resetSpy(&model, &QAbstractItemModel::modelReset);
        QSignalSpy changedSpy(&model, &QAbstractItemModel::dataChanged);
        QSignalSpy insertSpy(&model, &QAbstractItemModel::rowsInserted);
        QSignalSpy removeSpy(&model, &QAbstractItemModel::rowsRemoved);

        // Same devices in same order, slightly updated percentage -> dataChanged, no modelReset
        model.setRawDevices({makeBattery("hid:mouse", 52.0), makeBattery("bt:phone", 90.0)});
        QCOMPARE(resetSpy.count(), 0);
        QCOMPARE(insertSpy.count(), 0);
        QCOMPARE(removeSpy.count(), 0);
        QCOMPARE(changedSpy.count(), 2);
        QCOMPARE(model.data(model.index(0, 0), backend::BatteryDeviceModel::PercentageRole).toDouble(), 52.0);

        // A new device connects -> incremental rowsInserted, no modelReset
        model.setRawDevices({
            makeBattery("hid:mouse", 52.0),
            makeBattery("bt:headset", 75.0),
            makeBattery("bt:phone", 90.0),
        });
        QCOMPARE(resetSpy.count(), 0);
        QCOMPARE(insertSpy.count(), 1);
        QCOMPARE(model.rowCount(), 3);

        // A device disconnects -> incremental rowsRemoved, no modelReset
        model.setRawDevices({makeBattery("hid:mouse", 52.0), makeBattery("bt:phone", 90.0)});
        QCOMPARE(resetSpy.count(), 0);
        QCOMPARE(removeSpy.count(), 1);
        QCOMPARE(model.rowCount(), 2);
    }
};

QTEST_MAIN(TestBatteryCore)
#include "test_battery_core.moc"
