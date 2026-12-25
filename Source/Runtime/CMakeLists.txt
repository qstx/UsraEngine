function(ursa_runtime_module name layer)
  ursa_module(Ursa${name} TYPE STATIC LAYER ${layer} ALIAS Ursa::${name} FOLDER Runtime STRICT
    DIRECTORIES "${name}/Public" "${name}/Private"
    OUTPUT "${URSA_BINARY_ROOT}/Runtime/$<CONFIG>"
    PUBLIC_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/${name}/Public"
    PRIVATE_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/${name}/Private"
    ${ARGN})
endfunction()

add_subdirectory(Core)
if(MSVC)
  set_source_files_properties(Rhi/Private/Rhi/Vulkan/Vma.cpp PROPERTIES COMPILE_OPTIONS /W0)
endif()
if(URSA_ENABLE_TRACY)
  set(rhiTracy "$<$<NOT:$<CONFIG:Publish>>:TRACY_VK_USE_SYMBOL_TABLE=1>")
endif()
ursa_runtime_module(Vfs Vfs PUBLIC Ursa::Core PRIVATE nlohmann_json::nlohmann_json
  PRIVATE_DEFINITIONS
    URSA_ENGINE_ASSET_SOURCE_DIR="${URSA_SOURCE_ROOT}/Assets"
    URSA_ENGINE_FRAMEWORK_DIR="${URSA_BINARY_ROOT}/Managed/$<CONFIG>"
    URSA_BUILD_CONFIGURATION="$<CONFIG>")
ursa_runtime_module(Window Window PUBLIC Ursa::Core PRIVATE glfw PRIVATE_DEFINITIONS GLFW_INCLUDE_NONE)
ursa_runtime_module(Rhi Rhi PUBLIC Ursa::Core PRIVATE glfw Vulkan::Vulkan GPUOpen::VulkanMemoryAllocator
  PRIVATE_DEFINITIONS GLFW_INCLUDE_NONE ${rhiTracy})
ursa_runtime_module(Diagnostics Diagnostics PUBLIC Ursa::Core PRIVATE Ursa::Vfs nlohmann_json::nlohmann_json)
ursa_runtime_module(Physics Physics PUBLIC Ursa::Core PRIVATE Jolt)


ursa_runtime_module(Assets Assets PUBLIC Ursa::Vfs nlohmann_json::nlohmann_json)
ursa_module(UrsaGuiBackend TYPE STATIC LAYER GuiBackend ALIAS Ursa::GuiBackend FOLDER Runtime STRICT
  DIRECTORIES GuiBackend/Internal GuiBackend/Private
  OUTPUT "${URSA_BINARY_ROOT}/Runtime/$<CONFIG>"
  PUBLIC_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/GuiBackend/Internal"
  PUBLIC Ursa::Assets Ursa::Rhi PRIVATE UrsaImGui)
ursa_runtime_module(Rendering Rendering PUBLIC Ursa::Assets Ursa::Rhi Ursa::Window Ursa::Diagnostics
  PRIVATE Ursa::GuiBackend UrsaImGui)
add_subdirectory(Engine)
add_subdirectory(DotNetHost)
