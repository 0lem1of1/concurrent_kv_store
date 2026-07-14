add_executable(ckv_stress_tests
    coarse_stress_test.cpp
    differential_stress_test.cpp
)
target_link_libraries(ckv_stress_tests PRIVATE ckv GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(ckv_stress_tests)
