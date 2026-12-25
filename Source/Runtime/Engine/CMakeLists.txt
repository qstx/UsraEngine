ursa_module(UrsaEngine TYPE STATIC LAYER Engine ALIAS Ursa::Engine FOLDER Engine STRICT
  DIRECTORIES Public Private
  OUTPUT "${URSA_BINARY_ROOT}/Engine/$<CONFIG>"
  PUBLIC_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/Public" "${URSA_BINDINGS_GENERATED_DIR}/Native"
  PUBLIC Ursa::Rendering Ursa::Assets Ursa::Diagnostics
  PRIVATE Ursa::Physics
  DEPENDS UrsaBindingsGenerated)
