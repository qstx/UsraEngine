ursa_module(UrsaDotNetHostSupport TYPE INTERFACE LAYER Host ALIAS Ursa::DotNetHostSupport
  FOLDER Engine/Scripting/DotNet
  PUBLIC_INCLUDES "${URSA_DOTNET_HOST_PACK}"
  SYSTEM "${URSA_DOTNET_HOST_PACK}/nethost.lib")
set_property(TARGET UrsaDotNetHostSupport PROPERTY URSA_NETHOST_DLL "${URSA_DOTNET_HOST_PACK}/nethost.dll")

ursa_module(UrsaDotNetHost TYPE STATIC LAYER Host ALIAS Ursa::DotNetHost FOLDER Engine/Scripting/DotNet
  DIRECTORIES Public Private
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>"
  PUBLIC_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/Public"
  PUBLIC Ursa::Engine PRIVATE UrsaDotNetHostSupport
  PRIVATE_DEFINITIONS URSA_SCRIPT_PLAYER_ENGINE_ASSETS="${URSA_SOURCE_ROOT}/Assets"
  DEPENDS UrsaManagedHostAssemblies)
target_compile_features(UrsaDotNetHost PUBLIC cxx_std_17)
