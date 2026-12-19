# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Fluctus Media: compiled Plasma::Applet (QML embedded into the plugin .so).
# Shared dependencies (ECM, Qt, fluctus_warnings, Fluctus::Mpris, GlassClient, LiquidGlass) come
# from the top level.

set(FLUCTUS_MEDIA_APPLET_ID "com.kogical.fluctus.media")

# -----------------------------------------------------------------------------
# Pure C++23 core: source picking, block lists, card fitting, cover colour
# -----------------------------------------------------------------------------
add_library(fluctus_media_core STATIC
    src/core/MediaLogic.hpp
    src/core/MediaLogic.cpp
)
target_include_directories(fluctus_media_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(fluctus_media_core PRIVATE fluctus_warnings)
set_target_properties(fluctus_media_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

# -----------------------------------------------------------------------------
# Sources model (Qt Core + DBus only, headless unit-testable)
# -----------------------------------------------------------------------------
add_library(fluctus_media_model STATIC
    src/backend/MediaSources.hpp
    src/backend/MediaSources.cpp
)
set_target_properties(fluctus_media_model PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    AUTOMOC ON
)
target_include_directories(fluctus_media_model PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(fluctus_media_model
    PUBLIC
        fluctus_media_core
        Fluctus::Mpris
        Qt6::Core
    PRIVATE
        fluctus_warnings
)
# Lets the applet name MediaSources in QML_FOREIGN.
qt_extract_metatypes(fluctus_media_model)

# -----------------------------------------------------------------------------
# Compiled Plasma::Applet
# -----------------------------------------------------------------------------
set(FLUCTUS_MEDIA_QML_SOURCES
    package/contents/ui/main.qml
    package/contents/ui/Style.js
    package/contents/ui/FullView.qml
    package/contents/ui/MediaCard.qml
    package/contents/ui/CardBlock.qml
    package/contents/ui/CoverArt.qml
    package/contents/ui/Scrubber.qml
    package/contents/ui/TransportControls.qml
    package/contents/ui/VolumeControl.qml
    package/contents/ui/SourceList.qml
    package/contents/ui/SourceRow.qml
    package/contents/ui/OtherAppRow.qml
    package/contents/ui/EmptyCard.qml
    package/contents/ui/LookBackdrop.qml
    package/contents/ui/CompactView.qml
    package/contents/ui/WidgetSurface.qml
    package/contents/ui/GlassSurface.qml
    package/contents/ui/FrostedSurface.qml
    package/contents/ui/ConfigHint.qml
    package/contents/ui/ConfigSlider.qml
    package/contents/ui/GlassEffectNotice.qml
    package/contents/ui/GlassProfileSettings.qml
    package/contents/ui/BlockEditor.qml
    package/contents/ui/Presets.js
    package/contents/ui/MediaPreview.qml
    package/contents/ui/ConfigPresets.qml
    package/contents/ui/ConfigAppearance.qml
    package/contents/ui/ConfigLayout.qml
    package/contents/ui/ConfigSources.qml
    package/contents/config/config.qml
)

set(FLUCTUS_MEDIA_RESOURCES
    package/contents/config/main.xml
)

foreach(file IN LISTS FLUCTUS_MEDIA_QML_SOURCES FLUCTUS_MEDIA_RESOURCES)
    get_filename_component(alias "${file}" NAME)
    set_source_files_properties(${file} PROPERTIES QT_RESOURCE_ALIAS ${alias})
endforeach()
# Imported by path (import "Style.js" as Style), not as a module type. Qt only looks for
# '.pragma library' in a file's first 128 bytes, which the SPDX header fills.
set_source_files_properties(package/contents/ui/Style.js package/contents/ui/Presets.js PROPERTIES QT_QML_SKIP_QMLDIR_ENTRY TRUE)

if(ECM_FOUND)
    find_package(KF6CoreAddons 6.0 REQUIRED)
    find_package(KF6I18n 6.0 REQUIRED)
    find_package(KF6PulseAudioQt 1.0 REQUIRED)
    find_package(Plasma 6.0 REQUIRED)
    find_package(Qt6 6.8 REQUIRED COMPONENTS Network)

    plasma_add_applet(${FLUCTUS_MEDIA_APPLET_ID}
        QML_SOURCES ${FLUCTUS_MEDIA_QML_SOURCES}
        RESOURCES ${FLUCTUS_MEDIA_RESOURCES}
        CPP_SOURCES
            src/backend/MprisTypes.hpp
            src/backend/AudioStreams.hpp
            src/backend/AudioStreams.cpp
            src/backend/CoverPalette.hpp
            src/backend/CoverPalette.cpp
            src/backend/MediaApplet.hpp
            src/backend/MediaApplet.cpp
    )

    # qmltyperegistrar includes the registered headers by bare file name.
    target_include_directories(${FLUCTUS_MEDIA_APPLET_ID} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${CMAKE_CURRENT_SOURCE_DIR}/src/backend
    )

    target_link_libraries(${FLUCTUS_MEDIA_APPLET_ID} PRIVATE
        fluctus_media_core
        fluctus_media_model
        fluctus_warnings
        Fluctus::Mpris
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
        KF6::PulseAudioQt
    )

    fluctus_allow_sanitizer_undefs(${FLUCTUS_MEDIA_APPLET_ID})
endif()

if(FLUCTUS_BUILD_TESTS)
    add_subdirectory(tests)
endif()
