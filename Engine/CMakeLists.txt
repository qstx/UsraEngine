ursa_module(UrsaEngine TYPE STATIC LAYER Engine ALIAS Ursa::Engine FOLDER Engine STRICT
  DIRECTORIES Application Animation Math Material Mesh Shader Scene Rendering Gui ScriptableAssets Serialization Scripting
  EXCLUDE "/Scripting/(DotNet|Bindings/Generated)/"
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>"
  PUBLIC_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}" "${URSA_BINDINGS_GENERATED_DIR}/Native"
  PUBLIC Ursa::Runtime nlohmann_json::nlohmann_json UrsaImGui
  PRIVATE Jolt
  DEPENDS UrsaBindingsGenerated)
