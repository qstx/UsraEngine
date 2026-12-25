if(WIN32)
  add_custom_target(UrsaEngineFormatCheck
    COMMAND "${URSA_SOURCE_ROOT}/Tools/RunPython.bat" "${CMAKE_CURRENT_SOURCE_DIR}/Format.py" --check --project-dir "${URSA_PROJECT_DIR}"
    WORKING_DIRECTORY "${URSA_SOURCE_ROOT}" VERBATIM)
  set_target_properties(UrsaEngineFormatCheck PROPERTIES FOLDER "Tools")
  if(CMAKE_GENERATOR MATCHES "^Visual Studio")
    add_custom_target(UrsaProjectStructureCheck
      COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/RunPython.bat"
        "${CMAKE_CURRENT_SOURCE_DIR}/CheckProjectStructure.py" --build-dir "${URSA_BINARY_ROOT}"
      VERBATIM)
    set_target_properties(UrsaProjectStructureCheck PROPERTIES FOLDER "Tools")
  endif()
endif()
