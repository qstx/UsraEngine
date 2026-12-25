set(URSA_IMGUIZMO_ROOT "${URSA_SOURCE_ROOT}/ThirdParty/imguizmo/src")
add_library(UrsaImGuizmo STATIC "${URSA_IMGUIZMO_ROOT}/ImGuizmo.cpp")
set_target_properties(UrsaImGuizmo PROPERTIES FOLDER "ThirdParty")
target_include_directories(UrsaImGuizmo PUBLIC "${URSA_IMGUIZMO_ROOT}")
target_link_libraries(UrsaImGuizmo PUBLIC UrsaImGui)

ursa_collect_sources(URSA_EDITOR_SOURCES
  "${CMAKE_CURRENT_SOURCE_DIR}/Application" "${CMAKE_CURRENT_SOURCE_DIR}/Assets"
  "${CMAKE_CURRENT_SOURCE_DIR}/Console" "${CMAKE_CURRENT_SOURCE_DIR}/Inspector"
  "${CMAKE_CURRENT_SOURCE_DIR}/Scene" "${CMAKE_CURRENT_SOURCE_DIR}/Serialization"
  "${CMAKE_CURRENT_SOURCE_DIR}/Scripting" "${CMAKE_CURRENT_SOURCE_DIR}/Tools"
  "${CMAKE_CURRENT_SOURCE_DIR}/Ui" "${CMAKE_CURRENT_SOURCE_DIR}/Workspace")
add_library(UrsaEditorCore STATIC ${URSA_EDITOR_SOURCES})
add_library(Ursa::Editor ALIAS UrsaEditorCore)
ursa_source_groups(UrsaEditorCore "Editor")

# Embed the editor branding so every launcher works without an external icon file.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "Resources/UrsaEditor.png")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/Resources/UrsaEditor.png" editorIconHex HEX)
string(REGEX REPLACE ".." "0x\\0," editorIconBytes "${editorIconHex}")
configure_file(Resources/EditorIcon.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/Generated/EditorIcon.hpp" @ONLY)
target_include_directories(UrsaEditorCore PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/Generated")
target_compile_definitions(UrsaEditorCore PRIVATE URSA_EDITOR_VERSION="${PROJECT_VERSION}")
target_include_directories(UrsaEditorCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(UrsaEditorCore PUBLIC Ursa::Developer UrsaImGuizmo PRIVATE Ursa::DotNetHost Ursa::StbImage)
if(WIN32)
  target_link_libraries(UrsaEditorCore PRIVATE advapi32)
endif()

ursa_collect_sources(editorLauncherSources "${CMAKE_CURRENT_SOURCE_DIR}/Launcher")
add_executable(UrsaEditor ${editorLauncherSources})
ursa_source_groups(UrsaEditor "Programs")

if(WIN32)
  enable_language(RC)
  configure_file(Resources/UrsaEditor.rc.in "${CMAKE_CURRENT_BINARY_DIR}/Generated/UrsaEditor.rc" @ONLY)
  target_sources(UrsaEditor PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/Generated/UrsaEditor.rc")
endif()
target_link_libraries(UrsaEditor PRIVATE Ursa::Editor)
ursa_attach_dotnet_host_runtime(UrsaEditor)
set_target_properties(UrsaEditor PROPERTIES VS_DEBUGGER_WORKING_DIRECTORY "${URSA_ENGINE_DIR}")
if(NOT URSA_PROJECT_DIR STREQUAL "")
  set_target_properties(UrsaEditor PROPERTIES
    VS_DEBUGGER_COMMAND_ARGUMENTS "--project \"${URSA_PROJECT_DIR}\"")
endif()

if(MSVC)
  target_compile_options(UrsaEditorCore PRIVATE /W4 /permissive-)
else()
  target_compile_options(UrsaEditorCore PRIVATE -Wall -Wextra -Wpedantic)
endif()
