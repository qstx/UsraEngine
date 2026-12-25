if(URSA_ENABLE_TRACY)
  list(APPEND runtimePublic "$<$<NOT:$<CONFIG:Publish>>:Tracy::TracyClient>")
  list(APPEND publicDefinitions "$<$<NOT:$<CONFIG:Publish>>:URSA_ENABLE_TRACY=1>")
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
set_property(SOURCE Private/Core/Profiler.cpp APPEND PROPERTY COMPILE_DEFINITIONS
  URSA_PROFILING_VERSION="${PROJECT_VERSION}"
  URSA_PROFILING_REVISION="${URSA_PROFILING_REVISION}")
if(MSVC)
  list(APPEND privateDefinitions _SILENCE_STDEXT_ARR_ITERS_DEPRECATION_WARNING)
endif()

ursa_module(UrsaCore TYPE STATIC LAYER Core ALIAS Ursa::Core FOLDER Runtime STRICT
  DIRECTORIES Public Private OUTPUT "${URSA_BINARY_ROOT}/Runtime/$<CONFIG>"
  PUBLIC_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/Public"
  PRIVATE_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/Private"
  PUBLIC EASTL ${runtimePublic} PRIVATE spdlog::spdlog
  PUBLIC_DEFINITIONS ${publicDefinitions}
  PRIVATE_DEFINITIONS ${privateDefinitions})
target_compile_features(UrsaCore PUBLIC cxx_std_17)
