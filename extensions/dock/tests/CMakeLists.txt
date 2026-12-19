# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0

# fluctus_dock_test(<target> <test name> <libraries...>): one test executable built from
# <target>.cpp, run offscreen and labelled "dock".
function(fluctus_dock_test target name)
    add_executable(${target} ${target}.cpp)
    target_link_libraries(${target} PRIVATE ${ARGN} fluctus_warnings Qt6::Test)
    add_test(NAME ${name} COMMAND ${target})
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" LABELS dock)
endfunction()

fluctus_dock_test(test_dock_physics DockPhysicsTests fluctus_core)
fluctus_dock_test(test_dock_layout_item DockLayoutItemTests fluctus_quick)
fluctus_dock_test(test_stacks StacksTests fluctus_quick)
fluctus_dock_test(test_stack_apps_model StackAppsModelTests fluctus_quick)
fluctus_dock_test(test_stack_drop_policy StackDropPolicyTests fluctus_quick)
fluctus_dock_test(test_stack_editor StackEditorTests fluctus_quick)
fluctus_dock_test(test_app_picker_model AppPickerModelTests fluctus_quick)

if(TARGET fluctus_stacks_io)
    fluctus_dock_test(test_stack_store StackStoreTests fluctus_stacks_io fluctus_quick)
    fluctus_dock_test(test_stack_config_entry StackConfigEntryTests fluctus_stacks_io KF6::ConfigGui)
    fluctus_dock_test(test_stack_anchors StackAnchorsTests fluctus_stacks_io)
endif()
