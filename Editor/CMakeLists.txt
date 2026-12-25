set(URSA_IMGUIZMO_ROOT "${URSA_SOURCE_ROOT}/ThirdParty/imguizmo/src")
add_library(UrsaImGuizmo STATIC "${URSA_IMGUIZMO_ROOT}/ImGuizmo.cpp")
set_target_properties(UrsaImGuizmo PROPERTIES FOLDER "ThirdParty")
target_include_directories(UrsaImGuizmo PUBLIC "${URSA_IMGUIZMO_ROOT}")
target_link_libraries(UrsaImGuizmo PUBLIC UrsaImGui)

# Embed the editor branding so every launcher works without an external icon file.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "Resources/UrsaEditor.png")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/Resources/UrsaEditor.png" editorIconHex HEX)
string(REGEX REPLACE ".." "0x\\0," editorIconBytes "${editorIconHex}")
configure_file(Resources/EditorIcon.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/Generated/EditorIcon.hpp" @ONLY)
if(WIN32)
  enable_language(RC)
  set(editorSystem advapi32)
  set(editorResource "${CMAKE_CURRENT_BINARY_DIR}/Generated/UrsaEditor.rc")
  configure_file(Resources/UrsaEditor.rc.in "${editorResource}" @ONLY)
  set(editorBridge UrsaIdeBridge)
endif()

ursa_module(UrsaEditorCore TYPE STATIC LAYER Editor ALIAS Ursa::Editor FOLDER Editor STRICT
  DIRECTORIES Application Assets Console Inspector Scene Serialization Scripting Tools Ui Workspace
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>"
  GENERATED "${CMAKE_CURRENT_BINARY_DIR}/Generated/EditorIcon.hpp"
  PRIVATE_INCLUDES "${CMAKE_CURRENT_BINARY_DIR}/Generated"
  PRIVATE_DEFINITIONS URSA_EDITOR_VERSION="${PROJECT_VERSION}"
  PUBLIC_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}"
  PUBLIC Ursa::Developer UrsaImGuizmo Ursa::DotNetHost
  PRIVATE Ursa::StbImage SYSTEM ${editorSystem})

ursa_module(UrsaEditor TYPE EXECUTABLE LAYER Program FOLDER Programs HOST_RUNTIME
  DIRECTORIES Launcher
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>"
  GENERATED ${editorResource}
  PRIVATE Ursa::Editor DEPENDS ${editorBridge})
set_target_properties(UrsaEditor PROPERTIES VS_DEBUGGER_WORKING_DIRECTORY "${URSA_ENGINE_DIR}")
if(NOT URSA_PROJECT_DIR STREQUAL "")
  set_target_properties(UrsaEditor PROPERTIES
    VS_DEBUGGER_COMMAND_ARGUMENTS "--project \"${URSA_PROJECT_DIR}\"")
endif()
