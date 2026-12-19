# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Fluctus Updater: compiled Plasma::Applet (QML + built-in mascot packs embedded in the .so).
# Weaponizing human compassion to keep your Arch Linux system up to date.

set(FLUCTUS_UPDATER_APPLET_ID "com.kogical.fluctus.updater")

find_package(Qt6 6.8 REQUIRED COMPONENTS Gui Network DBus)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SYSTEMD REQUIRED IMPORTED_TARGET libsystemd)

# -----------------------------------------------------------------------------
# Pure C++23 Core Engine (zero Qt or KDE dependencies — headless unit-testable)
# -----------------------------------------------------------------------------
add_library(fluctus_updater_core STATIC
    src/core/UpdaterTypes.hpp
    src/core/ArchVersion.hpp
    src/core/ArchVersion.cpp
    src/core/PacmanLogParser.hpp
    src/core/PacmanLogParser.cpp
    src/core/PackageFilter.hpp
    src/core/PackageFilter.cpp
    src/core/MoodEngine.hpp
    src/core/MoodEngine.cpp
    src/core/MascotPack.hpp
    src/core/MascotPack.cpp
)
target_include_directories(fluctus_updater_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(fluctus_updater_core PRIVATE fluctus_warnings)
set_target_properties(fluctus_updater_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

# -----------------------------------------------------------------------------
# Qt / Linux Backend (watchers, async checkers, pack manager, list model)
# -----------------------------------------------------------------------------
find_package(KF6Archive 6.0 REQUIRED)

add_library(fluctus_updater_backend STATIC
    src/backend/UpdateListModel.hpp
    src/backend/UpdateListModel.cpp
    src/backend/SystemWatchers.hpp
    src/backend/SystemWatchers.cpp
    src/backend/UpdateChecker.hpp
    src/backend/UpdateChecker.cpp
    src/backend/PackManager.hpp
    src/backend/PackManager.cpp
    packs/packs.qrc
)
set_target_properties(fluctus_updater_backend PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    AUTOMOC ON
    AUTORCC ON
)
target_include_directories(fluctus_updater_backend PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(fluctus_updater_backend
    PUBLIC
        fluctus_updater_core
        Qt6::Core
        Qt6::Gui
        Qt6::Network
        KF6::Archive
    PRIVATE
        PkgConfig::SYSTEMD
        fluctus_warnings
)

# -----------------------------------------------------------------------------
# Compiled Plasma::Applet
# -----------------------------------------------------------------------------
set(FLUCTUS_UPDATER_QML_SOURCES
    package/contents/ui/main.qml
    package/contents/ui/Style.js
    package/contents/ui/WidgetSurface.qml
    package/contents/ui/GlassSurface.qml
    package/contents/ui/FrostedSurface.qml
    package/contents/ui/MascotView.qml
    package/contents/ui/CompactView.qml
    package/contents/ui/FullView.qml
    package/contents/ui/UpdateRow.qml
    package/contents/ui/ConfigSlider.qml
    package/contents/ui/ConfigHint.qml
    package/contents/ui/GlassEffectNotice.qml
    package/contents/ui/GlassProfileSettings.qml
    package/contents/ui/PreviewLockBanner.qml
    package/contents/ui/ConfigMascot.qml
    package/contents/ui/ConfigAppearance.qml
    package/contents/ui/ConfigBehavior.qml
    package/contents/ui/ConfigPreview.qml
    package/contents/config/config.qml
)

set(FLUCTUS_UPDATER_RESOURCES
    package/contents/config/main.xml
)

foreach(file IN LISTS FLUCTUS_UPDATER_QML_SOURCES FLUCTUS_UPDATER_RESOURCES)
    get_filename_component(alias "${file}" NAME)
    set_source_files_properties(${file} PROPERTIES QT_RESOURCE_ALIAS ${alias})
endforeach()
set_source_files_properties(
    package/contents/ui/Style.js
    PROPERTIES QT_QML_SKIP_QMLDIR_ENTRY TRUE
)

if(ECM_FOUND)
    find_package(KF6CoreAddons 6.0 REQUIRED)
    find_package(KF6I18n 6.0 REQUIRED)
    find_package(KF6KIO 6.0 REQUIRED)
    find_package(Plasma 6.0 REQUIRED)

    plasma_add_applet(${FLUCTUS_UPDATER_APPLET_ID}
        QML_SOURCES ${FLUCTUS_UPDATER_QML_SOURCES}
        RESOURCES ${FLUCTUS_UPDATER_RESOURCES}
        CPP_SOURCES
            src/backend/UpdaterApplet.hpp
            src/backend/UpdaterApplet.cpp
    )

    target_include_directories(${FLUCTUS_UPDATER_APPLET_ID} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )

    target_link_libraries(${FLUCTUS_UPDATER_APPLET_ID} PRIVATE
        fluctus_updater_core
        fluctus_updater_backend
        fluctus_warnings
        Fluctus::GlassClient
        kogical_liquidglass
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::DBus
        Qt6::Network
        Plasma::Plasma
        KF6::CoreAddons
        KF6::I18n
        KF6::KIOGui
    )

    fluctus_allow_sanitizer_undefs(${FLUCTUS_UPDATER_APPLET_ID})
endif()

if(FLUCTUS_BUILD_TESTS)
    add_subdirectory(tests)
endif()
