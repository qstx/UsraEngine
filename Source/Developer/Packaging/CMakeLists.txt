if(URSA_BUILD_DEVELOPER)
  set(pipeline Ursa::Developer)
  set(pipelineDefinition URSA_HAS_EDITOR_ASSET_PIPELINE=1)
endif()
ursa_module(UrsaPackaging TYPE STATIC LAYER Developer ALIAS Ursa::Packaging FOLDER Developer STRICT
  DIRECTORIES Public Private
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>"
  PUBLIC_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/Public"
  PRIVATE Ursa::Assets ${pipeline}
  PRIVATE_DEFINITIONS URSA_BUILD_CONFIGURATION="$<CONFIG>" ${pipelineDefinition})
