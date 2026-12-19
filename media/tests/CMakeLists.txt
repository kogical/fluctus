# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0

add_executable(test_media_core
    test_media_core.cpp
    ${PROJECT_SOURCE_DIR}/libs/mpris/tests/FakeMprisPlayer.hpp
)
set_target_properties(test_media_core PROPERTIES AUTOMOC ON)
target_include_directories(test_media_core PRIVATE ${PROJECT_SOURCE_DIR}/libs/mpris/tests)
target_link_libraries(test_media_core PRIVATE
    fluctus_media_core
    fluctus_media_model
    fluctus_warnings
    Qt6::Core
    Qt6::DBus
    Qt6::Test
)

# The sources test runs fake players on a private session bus; without dbus-run-session it uses
# the desktop's bus, and skips when there is none.
find_program(FLUCTUS_DBUS_RUN_SESSION dbus-run-session)
if(FLUCTUS_DBUS_RUN_SESSION)
    add_test(NAME test_media_core COMMAND ${FLUCTUS_DBUS_RUN_SESSION} -- $<TARGET_FILE:test_media_core>)
else()
    add_test(NAME test_media_core COMMAND test_media_core)
endif()
set_tests_properties(test_media_core PROPERTIES LABELS media)
