# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0

add_executable(test_dock_physics
    test_dock_physics.cpp
)

target_link_libraries(test_dock_physics PRIVATE
    fluctus_core
    fluctus_warnings
    Qt6::Test
)

add_test(NAME DockPhysicsTests COMMAND test_dock_physics)

add_executable(test_dock_layout_item
    test_dock_layout_item.cpp
)

target_link_libraries(test_dock_layout_item PRIVATE
    fluctus_quick
    fluctus_warnings
    Qt6::Test
)

add_test(NAME DockLayoutItemTests COMMAND test_dock_layout_item)
set_tests_properties(DockLayoutItemTests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)
add_executable(test_stacks
    test_stacks.cpp
)

target_link_libraries(test_stacks PRIVATE
    fluctus_quick
    fluctus_warnings
    Qt6::Test
)

add_test(NAME StacksTests COMMAND test_stacks)
set_tests_properties(StacksTests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)
add_executable(test_stack_apps_model
    test_stack_apps_model.cpp
)

target_link_libraries(test_stack_apps_model PRIVATE
    fluctus_quick
    fluctus_warnings
    Qt6::Test
)

add_test(NAME StackAppsModelTests COMMAND test_stack_apps_model)
set_tests_properties(StackAppsModelTests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)
add_executable(test_stack_drop_policy
    test_stack_drop_policy.cpp
)

target_link_libraries(test_stack_drop_policy PRIVATE
    fluctus_quick
    fluctus_warnings
    Qt6::Test
)

add_test(NAME StackDropPolicyTests COMMAND test_stack_drop_policy)
set_tests_properties(StackDropPolicyTests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)
add_executable(test_stack_editor
    test_stack_editor.cpp
)

target_link_libraries(test_stack_editor PRIVATE
    fluctus_quick
    fluctus_warnings
    Qt6::Test
)

add_test(NAME StackEditorTests COMMAND test_stack_editor)
set_tests_properties(StackEditorTests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)
add_executable(test_app_picker_model
    test_app_picker_model.cpp
)

target_link_libraries(test_app_picker_model PRIVATE
    fluctus_quick
    fluctus_warnings
    Qt6::Test
)

add_test(NAME AppPickerModelTests COMMAND test_app_picker_model)
set_tests_properties(AppPickerModelTests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)
set(FLUCTUS_DOCK_TESTS DockPhysicsTests DockLayoutItemTests StacksTests StackAppsModelTests StackDropPolicyTests StackEditorTests AppPickerModelTests)

if(TARGET fluctus_stacks_io)
    add_executable(test_stack_store
        test_stack_store.cpp
    )
    target_link_libraries(test_stack_store PRIVATE
        fluctus_stacks_io
        fluctus_quick
        fluctus_warnings
        Qt6::Test
    )
    add_test(NAME StackStoreTests COMMAND test_stack_store)
    set_tests_properties(StackStoreTests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
    list(APPEND FLUCTUS_DOCK_TESTS StackStoreTests)

    add_executable(test_stack_config_entry
        test_stack_config_entry.cpp
    )
    target_link_libraries(test_stack_config_entry PRIVATE
        fluctus_stacks_io
        fluctus_warnings
        KF6::ConfigGui
        Qt6::Test
    )
    add_test(NAME StackConfigEntryTests COMMAND test_stack_config_entry)
    set_tests_properties(StackConfigEntryTests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
    list(APPEND FLUCTUS_DOCK_TESTS StackConfigEntryTests)

    add_executable(test_stack_anchors
        test_stack_anchors.cpp
    )
    target_link_libraries(test_stack_anchors PRIVATE
        fluctus_stacks_io
        fluctus_warnings
        Qt6::Test
    )
    add_test(NAME StackAnchorsTests COMMAND test_stack_anchors)
    set_tests_properties(StackAnchorsTests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
    list(APPEND FLUCTUS_DOCK_TESTS StackAnchorsTests)
endif()

set_tests_properties(${FLUCTUS_DOCK_TESTS} PROPERTIES LABELS dock)
