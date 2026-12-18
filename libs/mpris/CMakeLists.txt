# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Fluctus MPRIS client (Apache-2.0): MPRIS media players on the session bus, as a Qt list model.
# Qt Core and Qt DBus only, so any app or applet can embed it. Applets expose the types to QML
# themselves with QML_FOREIGN (see dock/src/backend/MprisTypes.hpp).
#
#   Fluctus::Mpris    static C++ library (MprisModel, MprisPlayer, MprisMatching.hpp)

add_library(fluctus_mpris STATIC
    include/FluctusMpris/MprisMatching.hpp
    include/FluctusMpris/MprisModel.hpp
    include/FluctusMpris/MprisPlayer.hpp
    src/MprisMatching.cpp
    src/MprisModel.cpp
    src/MprisPlayer.cpp
)
add_library(Fluctus::Mpris ALIAS fluctus_mpris)
set_target_properties(fluctus_mpris PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    AUTOMOC ON
)
target_include_directories(fluctus_mpris PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
target_link_libraries(fluctus_mpris
    PUBLIC
        Qt6::Core
        Qt6::DBus
    PRIVATE
        fluctus_warnings
)
# Lets consumers name these types in QML_FOREIGN.
qt_extract_metatypes(fluctus_mpris)

if(FLUCTUS_BUILD_TESTS)
    add_subdirectory(tests)
endif()
