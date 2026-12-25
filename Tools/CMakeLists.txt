function(ursa_add_tool target module folder)
  ursa_module(${target} TYPE EXECUTABLE LAYER Program DIRECTORIES "${module}" FOLDER "${folder}"
    ${ARGN})
endfunction()

set(bin "${URSA_BINARY_ROOT}/$<CONFIG>")
set(editorBin "${URSA_BINARY_ROOT}/Editor/$<CONFIG>")
ursa_add_tool(UrsaCapture Capture Tools/Capture OUTPUT "${bin}" PRIVATE Ursa::Runtime)
if(URSA_BUILD_DEVELOPER)
  set(pakLibrary Ursa::Developer)
  set(pakDefinition URSA_HAS_EDITOR_ASSET_PIPELINE=1)
endif()
ursa_add_tool(UrsaPak Pak Programs OUTPUT "${bin}" PRIVATE Ursa::Engine ${pakLibrary}
  PRIVATE_DEFINITIONS URSA_BUILD_CONFIGURATION="$<CONFIG>" ${pakDefinition})
ursa_add_tool(UrsaShaderImporter ShaderImporter Tools/ShaderImporter OUTPUT "${bin}" PRIVATE Ursa::Engine)

if(WIN32)
  add_custom_target(UrsaEngineFormatCheck
    COMMAND "${URSA_SOURCE_ROOT}/Tools/RunPython.bat" "${CMAKE_CURRENT_SOURCE_DIR}/Format.py" --check --project-dir "${URSA_PROJECT_DIR}"
    WORKING_DIRECTORY "${URSA_SOURCE_ROOT}" VERBATIM)
  set_target_properties(UrsaEngineFormatCheck PROPERTIES FOLDER "Tools")
  if(CMAKE_GENERATOR MATCHES "^Visual Studio")
    add_custom_target(UrsaProjectStructureCheck
      COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/RunPython.bat"
        "${CMAKE_CURRENT_SOURCE_DIR}/CheckProjectStructure.py" --build-dir "${URSA_BINARY_ROOT}"
      VERBATIM)
    set_target_properties(UrsaProjectStructureCheck PROPERTIES FOLDER "Tools")
  endif()
endif()

if(URSA_BUILD_EDITOR)
  if(WIN32)
    ursa_add_tool(UrsaIdeBridge IdeBridge Tools/IdeBridge OUTPUT "${editorBin}"
      PRIVATE Ursa::Runtime SYSTEM ole32 oleaut32 comsuppw)
  endif()
  ursa_add_tool(UrsaSceneAuthor SceneAuthor Tools/SceneAuthor OUTPUT "${bin}" PRIVATE Ursa::Editor)
endif()

if(URSA_BUILD_DEVELOPER)
  ursa_add_tool(UrsaMeshMigrate MeshMigrate Tools/MeshMigrate OUTPUT "${bin}" PRIVATE Ursa::Developer
    PRIVATE_DEFINITIONS URSA_MESH_MIGRATION_ENGINE_ASSETS="${URSA_SOURCE_ROOT}/Assets")
  ursa_add_tool(UrsaAssetImport AssetImport Programs OUTPUT "${editorBin}" PRIVATE Ursa::Developer HOST_RUNTIME)
  ursa_add_tool(UrsaAssetMigrate AssetMigrate Tools/AssetMigrate OUTPUT "${bin}" PRIVATE Ursa::Developer)
  ursa_add_tool(UrsaScriptCompile ScriptCompile Programs OUTPUT "${bin}" PRIVATE Ursa::Developer HOST_RUNTIME
    DEPENDS UrsaManagedHostAssemblies UrsaManagedScriptCatalog)
  set_target_properties(UrsaScriptCompile PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY "${URSA_ENGINE_DIR}")
  if(NOT URSA_PROJECT_DIR STREQUAL "")
    set_target_properties(UrsaScriptCompile PROPERTIES
      VS_DEBUGGER_COMMAND_ARGUMENTS "\"${URSA_PROJECT_DIR}\" $<CONFIG>")
    add_custom_target(UrsaEnginePackage
      COMMAND UrsaPak --project-root "${URSA_PROJECT_DIR}" --configuration "$<CONFIG>"
        --output "${URSA_BINARY_ROOT}/Package/$<CONFIG>/Content.pak"
      DEPENDS UrsaPak VERBATIM)
    set_target_properties(UrsaEnginePackage PROPERTIES FOLDER "Tools/Pak")
  endif()
endif()

if(URSA_BUILD_PLAYER)
  ursa_add_tool(UrsaScriptPlayer ScriptPlayer Programs OUTPUT "${bin}" PRIVATE Ursa::DotNetHost HOST_RUNTIME
    PRIVATE_DEFINITIONS URSA_SCRIPT_PLAYER_ENGINE_ASSETS="${URSA_SOURCE_ROOT}/Assets")
  set_target_properties(UrsaScriptPlayer PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY "${URSA_ENGINE_DIR}")
  if(NOT URSA_PROJECT_DIR STREQUAL "")
    set_target_properties(UrsaScriptPlayer PROPERTIES
      VS_DEBUGGER_COMMAND_ARGUMENTS "--project \"${URSA_PROJECT_DIR}\"")
  endif()
endif()
