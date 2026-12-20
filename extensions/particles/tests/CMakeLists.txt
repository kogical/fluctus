# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: GPL-3.0-or-later

add_executable(test_particles_logic test_particles_logic.cpp)
target_link_libraries(test_particles_logic PRIVATE fluctus_particles_logic fluctus_warnings Qt6::Test)
set_target_properties(test_particles_logic PROPERTIES AUTOMOC ON)
add_test(NAME ParticlesLogicTests COMMAND test_particles_logic)
set_tests_properties(ParticlesLogicTests PROPERTIES LABELS particles)
