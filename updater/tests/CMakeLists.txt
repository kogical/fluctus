# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0

add_executable(test_updater_core test_updater_core.cpp)
set_target_properties(test_updater_core PROPERTIES AUTOMOC ON)
target_link_libraries(test_updater_core PRIVATE
    fluctus_updater_core
    fluctus_updater_backend
    fluctus_warnings
    Qt6::Core
    Qt6::Test
    KF6::Archive
)
add_test(NAME test_updater_core COMMAND test_updater_core)
set_tests_properties(test_updater_core PROPERTIES LABELS updater)
