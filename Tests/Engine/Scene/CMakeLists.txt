ursa_add_test_executable(UrsaSceneGraphTests SceneTests.cpp)
target_link_libraries(UrsaSceneGraphTests PRIVATE Ursa::Engine)

add_test(NAME UrsaSceneGraphTests COMMAND UrsaSceneGraphTests)

ursa_add_cpu_tests(UrsaEngineSceneCpuTests
  GameObjectTests.cpp LightingTests.cpp PhysicsTests.cpp)
target_link_libraries(UrsaEngineSceneCpuTests PRIVATE Ursa::Engine)

ursa_finalize_test_directory()
