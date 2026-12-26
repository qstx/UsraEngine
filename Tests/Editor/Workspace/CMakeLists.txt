if(URSA_BUILD_EDITOR)

  ursa_add_test_executable(UrsaAssetPreviewWorkspaceTests AssetPreviewWorkspaceTests.cpp)
  target_link_libraries(UrsaAssetPreviewWorkspaceTests PRIVATE Ursa::Editor)
  add_test(NAME UrsaAssetPreviewWorkspaceTests COMMAND "${URSA_SOURCE_ROOT}/Tools/RunPython.bat" "${CMAKE_CURRENT_SOURCE_DIR}/AssetPreviewWorkspaceTests.py"
    --executable "$<TARGET_FILE:UrsaAssetPreviewWorkspaceTests>"
    --evidence-root "${URSA_BINARY_ROOT}/Temp/Preview/$<CONFIG>")
  # Two resource variants, each with four separate Editor processes and a cold project switch.
  set_tests_properties(UrsaAssetPreviewWorkspaceTests PROPERTIES RESOURCE_LOCK UrsaEditorColdStart TIMEOUT 1800
    ENVIRONMENT "URSA_USER_DATA_ROOT=${URSA_BINARY_ROOT}/Temp/AssetPreviewWorkspaceUser/$<CONFIG>;TEMP=${URSA_BINARY_ROOT}/Temp;TMP=${URSA_BINARY_ROOT}/Temp")

  ursa_add_test_executable(UrsaEditorWorkspaceWindowTests EditorWorkspaceWindowTests.cpp)
  target_link_libraries(UrsaEditorWorkspaceWindowTests PRIVATE Ursa::Editor)

  add_test(NAME UrsaEditorWorkspaceWindowTests COMMAND UrsaEditorWorkspaceWindowTests)
  set_tests_properties(UrsaEditorWorkspaceWindowTests PROPERTIES
    ENVIRONMENT "URSA_USER_DATA_ROOT=${URSA_BINARY_ROOT}/Temp/IconWorkspaceUser;TEMP=${URSA_BINARY_ROOT}/Temp;TMP=${URSA_BINARY_ROOT}/Temp")

  ursa_add_test_executable(UrsaEditorSelectionContextTests EditorSelectionContextTests.cpp)
  target_link_libraries(UrsaEditorSelectionContextTests PRIVATE Ursa::Editor)

  add_test(NAME UrsaEditorSelectionContextTests COMMAND UrsaEditorSelectionContextTests)

  ursa_add_test_executable(UrsaEditorPanelInteractionTests EditorPanelInteractionTests.cpp)
  target_link_libraries(UrsaEditorPanelInteractionTests PRIVATE Ursa::Editor)
  add_test(NAME UrsaEditorPanelInteractionTests COMMAND UrsaEditorPanelInteractionTests)

  ursa_add_test_executable(UrsaHierarchyLayoutTests HierarchyLayoutTests.cpp)
  target_link_libraries(UrsaHierarchyLayoutTests PRIVATE Ursa::Editor)
  add_test(NAME UrsaHierarchyLayoutTests COMMAND UrsaHierarchyLayoutTests)

  ursa_add_test_executable(UrsaEditorDragSessionTests EditorDragSessionTests.cpp)
  target_link_libraries(UrsaEditorDragSessionTests PRIVATE Ursa::Editor)

  add_test(NAME UrsaEditorDragSessionTests COMMAND UrsaEditorDragSessionTests)

  ursa_add_test_executable(UrsaEditorCommandsTests EditorCommandsTests.cpp)
  target_link_libraries(UrsaEditorCommandsTests PRIVATE Ursa::Editor)

  add_test(NAME UrsaEditorCommandsTests COMMAND UrsaEditorCommandsTests)

  ursa_add_test_executable(UrsaProjectWorkspaceTests ProjectWorkspaceTests.cpp)
  target_link_libraries(UrsaProjectWorkspaceTests PRIVATE Ursa::Editor)

  add_test(NAME UrsaProjectWorkspaceTests COMMAND UrsaProjectWorkspaceTests)
  ursa_require_test_content(UrsaProjectWorkspaceTests UrsaProjectWorkspaceTests)

  ursa_add_test_executable(UrsaEditorDocumentsTests EditorDocumentsTests.cpp)
  target_link_libraries(UrsaEditorDocumentsTests PRIVATE Ursa::Editor)

  add_test(NAME UrsaEditorDocumentsTests COMMAND UrsaEditorDocumentsTests)
  ursa_require_test_content(UrsaEditorDocumentsTests UrsaEditorDocumentsTests)

  ursa_add_test_executable(UrsaProjectBrowserModelTests ProjectBrowserModelTests.cpp)
  target_link_libraries(UrsaProjectBrowserModelTests PRIVATE Ursa::Editor)

  add_test(NAME UrsaProjectBrowserModelTests COMMAND UrsaProjectBrowserModelTests)
  set_tests_properties(UrsaProjectBrowserModelTests PROPERTIES
    ENVIRONMENT "TEMP=${URSA_BINARY_ROOT}/Temp;TMP=${URSA_BINARY_ROOT}/Temp")
endif()
ursa_finalize_test_directory()
