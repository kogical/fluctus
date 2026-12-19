# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0

add_executable(test_mpris test_mpris.cpp FakeMprisPlayer.hpp)
target_link_libraries(test_mpris PRIVATE Fluctus::Mpris fluctus_warnings Qt6::Test)
set_target_properties(test_mpris PROPERTIES AUTOMOC ON)

# The bus tests run against a fake player on a private session bus; without dbus-run-session they
# use the desktop's bus, and skip when there is none.
find_program(FLUCTUS_DBUS_RUN_SESSION dbus-run-session)
if(FLUCTUS_DBUS_RUN_SESSION)
    add_test(NAME MprisTests COMMAND ${FLUCTUS_DBUS_RUN_SESSION} -- $<TARGET_FILE:test_mpris>)
else()
    add_test(NAME MprisTests COMMAND test_mpris)
endif()
# The dock is the library's consumer, so `just dock test` runs these too.
set_tests_properties(MprisTests PROPERTIES LABELS dock)
