ursa_module(UrsaShaderTools TYPE STATIC LAYER Developer ALIAS Ursa::ShaderTools FOLDER Developer STRICT
  DIRECTORIES Public Private
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>"
  PUBLIC_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/Public"
  PUBLIC Ursa::Core PRIVATE Ursa::Assets)
