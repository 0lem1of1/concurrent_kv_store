add_executable(ckv_unit_tests
    coarse_store_test.cpp
    sharded_store_test.cpp
)
target_link_libraries(ckv_unit_tests PRIVATE ckv GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(ckv_unit_tests)
