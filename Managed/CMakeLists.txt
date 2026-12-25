file(GLOB_RECURSE managedSources CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/*.cs" "${CMAKE_CURRENT_SOURCE_DIR}/*.csproj"
  "${CMAKE_CURRENT_SOURCE_DIR}/*.props" "${CMAKE_CURRENT_SOURCE_DIR}/*.targets")
list(FILTER managedSources EXCLUDE REGEX "/(bin|obj)/")
list(APPEND managedSources "${URSA_SOURCE_ROOT}/Directory.Build.props")
# A stable input-list path also invalidates custom commands when a glob loses
# files, or MSBuild loaded the previous project before CMake regenerated it.
set(managedSourceList "${URSA_BINARY_ROOT}/Managed/SourceInputs.txt")
string(JOIN "\n" managedSourceListContent ${managedSources})
file(CONFIGURE OUTPUT "${managedSourceList}" CONTENT "${managedSourceListContent}\n" @ONLY)

# This tool precedes the framework build: it only references SDK Roslyn and binding support.
file(GLOB bindingGeneratorSources CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/Ursa.Bindings/*.cs"
  "${CMAKE_CURRENT_SOURCE_DIR}/Ursa.Bindings/*.csproj"
  "${CMAKE_CURRENT_SOURCE_DIR}/Ursa.BindingsGenerator/*.cs"
  "${CMAKE_CURRENT_SOURCE_DIR}/Ursa.BindingsGenerator/*.csproj")
list(APPEND bindingGeneratorSources "${CMAKE_CURRENT_SOURCE_DIR}/Directory.Build.targets"
  "${URSA_SOURCE_ROOT}/Directory.Build.props")
set(bindingToolSourceList "${URSA_BINARY_ROOT}/Managed/BindingToolInputs.txt")
string(JOIN "\n" bindingToolSourceListContent ${bindingGeneratorSources})
file(CONFIGURE OUTPUT "${bindingToolSourceList}" CONTENT "${bindingToolSourceListContent}\n" @ONLY)
set(bindingGeneratorSources "${bindingGeneratorSources}" PARENT_SCOPE)
set(URSA_BINDINGS_GENERATOR_DIR "${URSA_BINARY_ROOT}/Managed/BindingTools/$<CONFIG>")
set(URSA_BINDINGS_GENERATOR "${URSA_BINDINGS_GENERATOR_DIR}/Ursa.BindingsGenerator.dll")
set(URSA_BINDINGS_GENERATOR "${URSA_BINDINGS_GENERATOR}" PARENT_SCOPE)
set(URSA_BINDINGS_GENERATOR_STAMP "${URSA_BINDINGS_GENERATOR_DIR}/Built.stamp")
set(URSA_BINDINGS_GENERATOR_STAMP "${URSA_BINDINGS_GENERATOR_STAMP}" PARENT_SCOPE)
add_custom_command(OUTPUT "${URSA_BINDINGS_GENERATOR_STAMP}"
  BYPRODUCTS "${URSA_BINDINGS_GENERATOR}" "${URSA_BINDINGS_GENERATOR_DIR}/Ursa.Bindings.dll"
  COMMAND "${URSA_DOTNET_EXECUTABLE}" build
    "${CMAKE_CURRENT_SOURCE_DIR}/Ursa.BindingsGenerator/Ursa.BindingsGenerator.csproj"
    --configuration "$<CONFIG>" --nologo -m:1
    --artifacts-path "${URSA_BINARY_ROOT}/Managed/BindingToolArtifacts"
    --output "${URSA_BINDINGS_GENERATOR_DIR}"
  COMMAND "${CMAKE_COMMAND}" -E touch "${URSA_BINDINGS_GENERATOR_STAMP}"
  DEPENDS ${bindingGeneratorSources} "${bindingToolSourceList}"
  VERBATIM)
add_custom_target(UrsaBindingsGenerator DEPENDS "${URSA_BINDINGS_GENERATOR_STAMP}" SOURCES ${bindingGeneratorSources})
set_property(TARGET UrsaBindingsGenerator PROPERTY URSA_LAYER Engine)
ursa_source_groups(UrsaBindingsGenerator "Managed/Tools")

set(URSA_BINDINGS_GENERATED_DIR "${URSA_BINARY_ROOT}/Bindings/$<CONFIG>")
add_custom_command(OUTPUT "${URSA_BINDINGS_GENERATED_DIR}/Generated.stamp"
  COMMAND "${URSA_DOTNET_EXECUTABLE}" "${URSA_BINDINGS_GENERATOR}"
    --input "${CMAKE_CURRENT_SOURCE_DIR}" --output "${URSA_BINDINGS_GENERATED_DIR}"
  COMMAND "${CMAKE_COMMAND}" -E touch "${URSA_BINDINGS_GENERATED_DIR}/Generated.stamp"
  DEPENDS UrsaBindingsGenerator "${URSA_BINDINGS_GENERATOR_STAMP}" ${managedSources} "${managedSourceList}"
  VERBATIM)
add_custom_target(UrsaBindingsGenerated DEPENDS "${URSA_BINDINGS_GENERATED_DIR}/Generated.stamp")
add_dependencies(UrsaBindingsGenerated UrsaBindingsGenerator)
set_property(TARGET UrsaBindingsGenerated PROPERTY URSA_LAYER Engine)
set_target_properties(UrsaBindingsGenerated PROPERTIES FOLDER "Managed/Bindings")
set(URSA_BINDINGS_GENERATED_DIR "${URSA_BINDINGS_GENERATED_DIR}" PARENT_SCOPE)

set(bindingsSnapshot "${URSA_SOURCE_ROOT}/Source/Runtime/Engine/Bindings/Generated")
add_custom_target(UrsaUpdateBindingsSnapshot
  COMMAND "${URSA_DOTNET_EXECUTABLE}" "${URSA_BINDINGS_GENERATOR}"
    --input "${CMAKE_CURRENT_SOURCE_DIR}" --output "${bindingsSnapshot}" --native-only
  DEPENDS UrsaBindingsGenerator "${URSA_BINDINGS_GENERATOR_STAMP}" VERBATIM)
ursa_collect_sources(bindingSnapshots "${bindingsSnapshot}/Native")
add_custom_target(UrsaCheckBindingsSnapshot
  COMMAND "${URSA_DOTNET_EXECUTABLE}" "${URSA_BINDINGS_GENERATOR}"
    --input "${CMAKE_CURRENT_SOURCE_DIR}" --output "${bindingsSnapshot}" --native-only --check
  DEPENDS UrsaBindingsGenerated VERBATIM SOURCES ${bindingSnapshots})
add_dependencies(UrsaCheckBindingsSnapshot UrsaBindingsGenerated)
set_property(TARGET UrsaCheckBindingsSnapshot PROPERTY URSA_LAYER Engine)
ursa_source_groups(UrsaCheckBindingsSnapshot "Managed/Bindings")
set_target_properties(UrsaUpdateBindingsSnapshot PROPERTIES FOLDER "Managed/Bindings")

set(managedOutputs
  "${URSA_MANAGED_OUTPUT_DIR}/Ursa.Bindings.dll"
  "${URSA_MANAGED_OUTPUT_DIR}/Ursa.Bindings.pdb"
  "${URSA_MANAGED_OUTPUT_DIR}/Ursa.ManagedHost.dll"
  "${URSA_MANAGED_OUTPUT_DIR}/Ursa.ManagedHost.pdb"
  "${URSA_MANAGED_OUTPUT_DIR}/Ursa.ManagedHost.deps.json"
  "${URSA_MANAGED_OUTPUT_DIR}/Ursa.ManagedHost.runtimeconfig.json"
  "${URSA_MANAGED_OUTPUT_DIR}/Ursa.Runtime.dll"
  "${URSA_MANAGED_OUTPUT_DIR}/Ursa.Runtime.pdb"
  "${URSA_MANAGED_OUTPUT_DIR}/Ursa.Rendering.dll"
  "${URSA_MANAGED_OUTPUT_DIR}/Ursa.Rendering.pdb")
add_custom_command(OUTPUT "${URSA_MANAGED_OUTPUT_DIR}/Built.stamp" ${managedOutputs}
  COMMAND "${URSA_DOTNET_EXECUTABLE}" build "${CMAKE_CURRENT_SOURCE_DIR}/Ursa.ManagedHost/Ursa.ManagedHost.csproj"
    --artifacts-path "${URSA_MANAGED_ARTIFACTS_ROOT}"
    --configuration "$<CONFIG>" --output "${URSA_MANAGED_OUTPUT_DIR}" --nologo -m:1 ${URSA_MANAGED_WARNING_FLAGS} ${URSA_MANAGED_PROFILE_FLAGS}
    "-p:UrsaBindingsGenerator=${URSA_BINDINGS_GENERATOR}"
    "-p:UrsaFormalBuildRoot=${URSA_BINARY_ROOT}"
    "-p:UrsaBindingsGeneratedDir=${URSA_BINARY_ROOT}/Bindings/$<CONFIG>"
  COMMAND "${CMAKE_COMMAND}" -E touch "${URSA_MANAGED_OUTPUT_DIR}/Built.stamp"
  DEPENDS UrsaBindingsGenerated UrsaCheckBindingsSnapshot ${managedSources} "${managedSourceList}"
  VERBATIM)
add_custom_target(UrsaManagedHostAssemblies DEPENDS "${URSA_MANAGED_OUTPUT_DIR}/Built.stamp" ${managedOutputs}
  SOURCES ${managedSources})
add_dependencies(UrsaManagedHostAssemblies UrsaBindingsGenerated UrsaCheckBindingsSnapshot)
set_property(TARGET UrsaManagedHostAssemblies PROPERTY URSA_LAYER Host)
ursa_source_groups(UrsaManagedHostAssemblies "Managed")

# The standalone player needs only the managed host and runtime assemblies.
if(NOT URSA_BUILD_DEVELOPER AND NOT URSA_BUILD_TESTS)
  return()
endif()

set(editorOutputs
  "${URSA_MANAGED_OUTPUT_DIR}/Ursa.Editor.dll"
  "${URSA_MANAGED_OUTPUT_DIR}/Ursa.Editor.pdb")
add_custom_command(OUTPUT ${editorOutputs}
  COMMAND "${URSA_DOTNET_EXECUTABLE}" build "${CMAKE_CURRENT_SOURCE_DIR}/Ursa.Editor/Ursa.Editor.csproj"
    --artifacts-path "${URSA_MANAGED_ARTIFACTS_ROOT}"
    --configuration "$<CONFIG>" --output "${URSA_MANAGED_OUTPUT_DIR}" --nologo -m:1 ${URSA_MANAGED_WARNING_FLAGS} ${URSA_MANAGED_PROFILE_FLAGS}
    "-p:UrsaBindingsGenerator=${URSA_BINDINGS_GENERATOR}"
    "-p:UrsaFormalBuildRoot=${URSA_BINARY_ROOT}"
    "-p:UrsaBindingsGeneratedDir=${URSA_BINARY_ROOT}/Bindings/$<CONFIG>"
  DEPENDS UrsaManagedHostAssemblies ${managedSources} "${managedSourceList}"
  VERBATIM)
add_custom_target(UrsaManagedEditorAssembly DEPENDS ${editorOutputs})
add_dependencies(UrsaManagedEditorAssembly UrsaManagedHostAssemblies)
set_property(TARGET UrsaManagedEditorAssembly PROPERTY URSA_LAYER Developer)
set_target_properties(UrsaManagedEditorAssembly PROPERTIES FOLDER "Managed")

set(frameworkCatalogInput "${URSA_BINARY_ROOT}/Managed/Tools/$<CONFIG>/FrameworkCatalogInput.json")
file(GENERATE OUTPUT "${frameworkCatalogInput}" CONTENT "{
  \"RuntimeAssembly\": \"${URSA_MANAGED_OUTPUT_DIR}/Ursa.Runtime.dll\",
  \"RenderingAssembly\": \"${URSA_MANAGED_OUTPUT_DIR}/Ursa.Rendering.dll\",
  \"EditorAssembly\": \"${URSA_MANAGED_OUTPUT_DIR}/Ursa.Editor.dll\",
  \"BindingsAssembly\": \"${URSA_MANAGED_OUTPUT_DIR}/Ursa.Bindings.dll\",
  \"ReferenceDirectory\": \"${URSA_DOTNET_REFERENCE_PACK}\",
  \"OutputPath\": \"${URSA_MANAGED_OUTPUT_DIR}/FrameworkTypeCatalog.json\",
  \"Configuration\": \"$<CONFIG>\",
  \"Sources\": []
}")
add_custom_command(OUTPUT "${URSA_BINARY_ROOT}/Managed/Tools/$<CONFIG>/Built.stamp"
  "${URSA_MANAGED_OUTPUT_DIR}/FrameworkTypeCatalog.json"
  "${URSA_BINARY_ROOT}/Managed/Tools/$<CONFIG>/Ursa.ScriptCatalogGenerator.dll"
  "${URSA_BINARY_ROOT}/Managed/Tools/$<CONFIG>/Ursa.ScriptCatalogGenerator.pdb"
  COMMAND "${URSA_DOTNET_EXECUTABLE}" build "${CMAKE_CURRENT_SOURCE_DIR}/Ursa.ScriptCatalogGenerator/Ursa.ScriptCatalogGenerator.csproj"
    --artifacts-path "${URSA_MANAGED_ARTIFACTS_ROOT}"
    --configuration "$<CONFIG>" --output "${URSA_BINARY_ROOT}/Managed/Tools/$<CONFIG>" --nologo -m:1 ${URSA_MANAGED_WARNING_FLAGS}
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${URSA_BINARY_ROOT}/Managed/Tools/$<CONFIG>"
  COMMAND "${URSA_DOTNET_EXECUTABLE}" "${URSA_BINARY_ROOT}/Managed/Tools/$<CONFIG>/Ursa.ScriptCatalogGenerator.dll"
    "${frameworkCatalogInput}"
  COMMAND "${CMAKE_COMMAND}" -E touch "${URSA_BINARY_ROOT}/Managed/Tools/$<CONFIG>/Built.stamp"
  DEPENDS UrsaManagedEditorAssembly ${managedSources} "${managedSourceList}" "${frameworkCatalogInput}"
  VERBATIM)
add_custom_target(UrsaManagedScriptCatalog DEPENDS "${URSA_BINARY_ROOT}/Managed/Tools/$<CONFIG>/Built.stamp"
  "${URSA_MANAGED_OUTPUT_DIR}/FrameworkTypeCatalog.json")
add_dependencies(UrsaManagedScriptCatalog UrsaManagedEditorAssembly)
set_property(TARGET UrsaManagedScriptCatalog PROPERTY URSA_LAYER Developer)
set_target_properties(UrsaManagedScriptCatalog PROPERTIES FOLDER "Managed/Tools")

add_custom_command(OUTPUT "${URSA_BINARY_ROOT}/Managed/Tools/$<CONFIG>/DeepProfiler.stamp"
  BYPRODUCTS "${URSA_BINARY_ROOT}/Managed/Tools/$<CONFIG>/Ursa.DeepProfiler.dll"
  COMMAND "${URSA_DOTNET_EXECUTABLE}" build "${CMAKE_CURRENT_SOURCE_DIR}/Ursa.DeepProfiler/Ursa.DeepProfiler.csproj"
    --artifacts-path "${URSA_MANAGED_ARTIFACTS_ROOT}"
    --configuration "$<CONFIG>" --output "${URSA_BINARY_ROOT}/Managed/Tools/$<CONFIG>" --nologo -m:1 ${URSA_MANAGED_WARNING_FLAGS}
  COMMAND "${CMAKE_COMMAND}" -E touch "${URSA_BINARY_ROOT}/Managed/Tools/$<CONFIG>/DeepProfiler.stamp"
  DEPENDS ${managedSources} "${managedSourceList}" VERBATIM)
add_custom_target(UrsaManagedDeepProfiler DEPENDS "${URSA_BINARY_ROOT}/Managed/Tools/$<CONFIG>/DeepProfiler.stamp")
set_property(TARGET UrsaManagedDeepProfiler PROPERTY URSA_LAYER Developer)
set_target_properties(UrsaManagedDeepProfiler PROPERTIES FOLDER "Managed/Tools")
