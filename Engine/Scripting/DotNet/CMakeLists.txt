add_library(UrsaDotNetHostSupport INTERFACE)
add_library(Ursa::DotNetHostSupport ALIAS UrsaDotNetHostSupport)
target_include_directories(UrsaDotNetHostSupport INTERFACE "${URSA_DOTNET_HOST_PACK}")
target_link_libraries(UrsaDotNetHostSupport INTERFACE "${URSA_DOTNET_HOST_PACK}/nethost.lib")
set_target_properties(UrsaDotNetHostSupport PROPERTIES
  FOLDER "Engine/Scripting/DotNet" URSA_NETHOST_DLL "${URSA_DOTNET_HOST_PACK}/nethost.dll")

ursa_collect_sources(hostSources "${CMAKE_CURRENT_SOURCE_DIR}")
add_library(UrsaDotNetHost STATIC ${hostSources})
add_library(Ursa::DotNetHost ALIAS UrsaDotNetHost)
target_compile_features(UrsaDotNetHost PUBLIC cxx_std_17)
target_link_libraries(UrsaDotNetHost PUBLIC Ursa::Engine UrsaDotNetHostSupport)
add_dependencies(UrsaDotNetHost UrsaManagedHostAssemblies)
ursa_source_groups(UrsaDotNetHost "Engine/Scripting/DotNet")
