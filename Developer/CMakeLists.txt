ursa_collect_sources(developerSources
  "${CMAKE_CURRENT_SOURCE_DIR}/Assets"
  "${CMAKE_CURRENT_SOURCE_DIR}/Scripting"
  "${CMAKE_CURRENT_SOURCE_DIR}/Workspace")
add_library(UrsaDeveloper STATIC ${developerSources})
add_library(Ursa::Developer ALIAS UrsaDeveloper)
ursa_source_groups(UrsaDeveloper "Developer")
target_include_directories(UrsaDeveloper PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(UrsaDeveloper PUBLIC Ursa::Engine PRIVATE Ursa::DotNetHost assimp::assimp Ursa::StbImage)
target_compile_definitions(UrsaDeveloper PRIVATE
  URSA_DXC_EXECUTABLE="${URSA_DXC_EXECUTABLE}"
  URSA_SPIRV_VAL_EXECUTABLE="${URSA_SPIRV_VAL_EXECUTABLE}"
  URSA_SPIRV_CROSS_EXECUTABLE="${URSA_SPIRV_CROSS_EXECUTABLE}")

add_dependencies(UrsaDeveloper UrsaManagedScriptCatalog UrsaManagedDeepProfiler)
target_compile_definitions(UrsaDeveloper PUBLIC
  URSA_DOTNET_EXECUTABLE_PATH="${URSA_DOTNET_EXECUTABLE}"
  URSA_DOTNET_RUNTIME_ASSEMBLY_PATH="${URSA_MANAGED_OUTPUT_DIR}/Ursa.Runtime.dll"
  URSA_DOTNET_EDITOR_ASSEMBLY_PATH="${URSA_MANAGED_OUTPUT_DIR}/Ursa.Editor.dll"
  URSA_DOTNET_CATALOG_GENERATOR_PATH="${URSA_BINARY_ROOT}/Managed/Tools/$<CONFIG>/Ursa.ScriptCatalogGenerator.dll"
  URSA_DOTNET_REFERENCE_PACK_PATH="${URSA_DOTNET_REFERENCE_PACK}")

if(MSVC)
  target_compile_options(UrsaDeveloper PRIVATE /W4 /permissive-)
else()
  target_compile_options(UrsaDeveloper PRIVATE -Wall -Wextra -Wpedantic)
endif()
