if(URSA_ENABLE_TRACY)
  list(APPEND runtimePublic "$<$<NOT:$<CONFIG:Publish>>:Tracy::TracyClient>")
  list(APPEND publicDefinitions "$<$<NOT:$<CONFIG:Publish>>:URSA_ENABLE_TRACY=1>")
  list(APPEND privateDefinitions "$<$<NOT:$<CONFIG:Publish>>:TRACY_VK_USE_SYMBOL_TABLE=1>")
endif()
if(URSA_ENABLE_DEEP_PROFILING)
  list(APPEND publicDefinitions "$<$<NOT:$<CONFIG:Publish>>:URSA_ENABLE_DEEP_PROFILING=1>")
endif()
if(URSA_ENABLE_TRACY_MEMORY)
  list(APPEND publicDefinitions "$<$<NOT:$<CONFIG:Publish>>:URSA_ENABLE_TRACY_MEMORY=1>")
endif()
if(URSA_ENABLE_TRACY_DIAGNOSTICS)
  list(APPEND publicDefinitions "$<$<NOT:$<CONFIG:Publish>>:URSA_ENABLE_TRACY_DIAGNOSTICS=1>")
endif()
set(URSA_PROFILING_REVISION "unknown")
if(URSA_ENABLE_TRACY_DIAGNOSTICS)
  find_package(Git QUIET)
  if(GIT_FOUND)
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${URSA_SOURCE_ROOT}" rev-parse --short HEAD
      RESULT_VARIABLE URSA_REVISION_RESULT OUTPUT_VARIABLE URSA_REVISION_OUTPUT
      OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(URSA_REVISION_RESULT EQUAL 0)
      set(URSA_PROFILING_REVISION "${URSA_REVISION_OUTPUT}")
    endif()
  endif()
endif()
list(APPEND privateDefinitions
  URSA_TRACY_MEMORY_CALLSTACK_DEPTH=${URSA_TRACY_MEMORY_CALLSTACK_DEPTH})
# Profiling metadata is only consumed here; a new Git revision must not invalidate every Runtime object.
set_property(SOURCE Core/Profiler.cpp APPEND PROPERTY COMPILE_DEFINITIONS
  URSA_PROFILING_VERSION="${PROJECT_VERSION}"
  URSA_PROFILING_REVISION="${URSA_PROFILING_REVISION}")
list(APPEND privateDefinitions GLFW_INCLUDE_NONE)
list(APPEND privateDefinitions
  URSA_ENGINE_ASSET_SOURCE_DIR="${URSA_SOURCE_ROOT}/Assets"
  URSA_ENGINE_FRAMEWORK_DIR="${URSA_BINARY_ROOT}/Managed/$<CONFIG>"
  URSA_BUILD_CONFIGURATION="$<CONFIG>")

if(MSVC)
  list(APPEND privateDefinitions _SILENCE_STDEXT_ARR_ITERS_DEPRECATION_WARNING)
endif()
ursa_module(UrsaRuntime TYPE STATIC LAYER Runtime ALIAS Ursa::Runtime FOLDER Runtime STRICT
  DIRECTORIES Core Window Rhi Vfs Diagnostics
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>"
  PUBLIC_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}"
  PUBLIC EASTL ${runtimePublic}
  PRIVATE glfw Vulkan::Vulkan GPUOpen::VulkanMemoryAllocator spdlog::spdlog nlohmann_json::nlohmann_json
  PUBLIC_DEFINITIONS ${publicDefinitions}
  PRIVATE_DEFINITIONS ${privateDefinitions})
target_compile_features(UrsaRuntime PUBLIC cxx_std_17)
if(MSVC)
  set_source_files_properties(Rhi/Vulkan/Vma.cpp PROPERTIES COMPILE_OPTIONS /W0)
endif()
