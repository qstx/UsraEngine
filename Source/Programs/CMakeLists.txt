function(ursa_add_tool target module folder)
  ursa_module(${target} TYPE EXECUTABLE LAYER Program DIRECTORIES "${module}" FOLDER "${folder}"
    ${ARGN})
endfunction()

set(bin "${URSA_BINARY_ROOT}/$<CONFIG>")
set(editorBin "${URSA_BINARY_ROOT}/Editor/$<CONFIG>")
ursa_add_tool(UrsaCapture Capture Programs OUTPUT "${bin}" PRIVATE Ursa::Diagnostics)
ursa_add_tool(UrsaPak Pak Programs OUTPUT "${bin}" PRIVATE Ursa::Packaging Ursa::Core)
ursa_add_tool(UrsaShaderImporter ShaderImporter Programs OUTPUT "${bin}" PRIVATE Ursa::ShaderTools)

if(URSA_BUILD_EDITOR)
  if(WIN32)
    ursa_add_tool(UrsaIdeBridge IdeBridge Programs OUTPUT "${editorBin}"
      PRIVATE Ursa::IdeNavigation)
  endif()
  ursa_add_tool(UrsaEditor Editor Programs OUTPUT "${editorBin}" HOST_RUNTIME
    GENERATED ${editorResource} PRIVATE Ursa::Editor DEPENDS ${editorBridge})
  set_target_properties(UrsaEditor PROPERTIES VS_DEBUGGER_WORKING_DIRECTORY "${URSA_ENGINE_DIR}")
  if(NOT URSA_PROJECT_DIR STREQUAL "")
    set_target_properties(UrsaEditor PROPERTIES VS_DEBUGGER_COMMAND_ARGUMENTS "--project \"${URSA_PROJECT_DIR}\"")
  endif()
  ursa_add_tool(UrsaSceneAuthor SceneAuthor Programs OUTPUT "${bin}" PRIVATE Ursa::Editor)
endif()

if(URSA_BUILD_DEVELOPER)
  ursa_add_tool(UrsaMeshMigrate MeshMigrate Programs OUTPUT "${bin}" PRIVATE Ursa::Developer
    PRIVATE_DEFINITIONS URSA_MESH_MIGRATION_ENGINE_ASSETS="${URSA_SOURCE_ROOT}/Assets")
  ursa_add_tool(UrsaAssetImport AssetImport Programs OUTPUT "${editorBin}" PRIVATE Ursa::Developer HOST_RUNTIME)
  ursa_add_tool(UrsaAssetMigrate AssetMigrate Programs OUTPUT "${bin}" PRIVATE Ursa::Developer)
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
  ursa_add_tool(UrsaScriptPlayer ScriptPlayer Programs OUTPUT "${bin}" PRIVATE Ursa::DotNetHost HOST_RUNTIME)
  set_target_properties(UrsaScriptPlayer PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY "${URSA_ENGINE_DIR}")
  if(NOT URSA_PROJECT_DIR STREQUAL "")
    set_target_properties(UrsaScriptPlayer PROPERTIES
      VS_DEBUGGER_COMMAND_ARGUMENTS "--project \"${URSA_PROJECT_DIR}\"")
  endif()
endif()
