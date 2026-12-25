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
  set(editorSystem advapi32)
  set(editorResource "${CMAKE_CURRENT_BINARY_DIR}/Generated/UrsaEditor.rc")
  configure_file(Resources/UrsaEditor.rc.in "${editorResource}" @ONLY)
  set(editorBridge UrsaIdeBridge PARENT_SCOPE)
  set(editorResource "${editorResource}" PARENT_SCOPE)
endif()

ursa_module(UrsaEditorCore TYPE STATIC LAYER Editor ALIAS Ursa::Editor FOLDER Editor STRICT
  DIRECTORIES Public Private
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>"
  GENERATED "${CMAKE_CURRENT_BINARY_DIR}/Generated/EditorIcon.hpp"
  PRIVATE_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/Private" "${CMAKE_CURRENT_BINARY_DIR}/Generated"
  PRIVATE_DEFINITIONS URSA_EDITOR_VERSION="${PROJECT_VERSION}"
  PUBLIC_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/Public"
  PUBLIC Ursa::Developer
  PRIVATE UrsaImGuizmo Ursa::GuiBackend Ursa::DotNetHost Ursa::StbImage SYSTEM ${editorSystem})
