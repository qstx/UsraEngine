ursa_add_test_executable(UrsaCpuProfilerTests CpuProfilerTests.cpp)
target_link_libraries(UrsaCpuProfilerTests PRIVATE Ursa::Runtime)
add_test(NAME UrsaCpuProfilerTests COMMAND UrsaCpuProfilerTests)

ursa_add_cpu_tests(UrsaRuntimeCoreCpuTests
  ProfilerCompileTests.cpp EastlAllocatorTests.cpp MemoryAllocatorTests.cpp TemporaryAllocatorTests.cpp MemoryFactoryTests.cpp StringInteropTests.cpp)
target_link_libraries(UrsaRuntimeCoreCpuTests PRIVATE Ursa::Runtime)

ursa_add_test_executable(UrsaProfilerMemoryTests ProfilerMemoryTests.cpp)
target_link_libraries(UrsaProfilerMemoryTests PRIVATE Ursa::Runtime)

add_test(NAME UrsaProfilerMemoryTests COMMAND UrsaProfilerMemoryTests)

add_test(NAME UrsaProfilerGpuMemoryTests COMMAND UrsaProfilerMemoryTests --gpu)

ursa_add_test_executable(UrsaLogTests LogTests.cpp)
target_link_libraries(UrsaLogTests PRIVATE Ursa::Runtime)

ursa_add_output_test(UrsaLogTests UrsaLogTests "\\[RHI\\].*")

ursa_finalize_test_directory()
