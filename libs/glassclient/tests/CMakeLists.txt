# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0

add_executable(test_glassclient test_glassclient.cpp)
target_link_libraries(test_glassclient PRIVATE Fluctus::GlassClient fluctus_warnings Qt6::Test)
set_target_properties(test_glassclient PROPERTIES AUTOMOC ON)
add_test(NAME GlassClientTests COMMAND test_glassclient)
set_tests_properties(GlassClientTests PROPERTIES LABELS glass)

# On a private bus: the live session's may have the real effect on it.
add_executable(test_glassrequest test_glassrequest.cpp)
target_link_libraries(test_glassrequest PRIVATE Fluctus::GlassClient fluctus_warnings Qt6::Test Qt6::Gui)
set_target_properties(test_glassrequest PROPERTIES AUTOMOC ON)
find_program(DBUS_RUN_SESSION dbus-run-session)
if(DBUS_RUN_SESSION)
    add_test(NAME GlassRequestTests COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:test_glassrequest>)
else()
    add_test(NAME GlassRequestTests COMMAND test_glassrequest)
endif()
set_tests_properties(GlassRequestTests PROPERTIES LABELS glass ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
