include(GoogleTest)

add_executable(tb_tests
  test_decimal.cpp
  test_spsc_ring.cpp
  test_object_pool.cpp
  test_config.cpp
  test_clock.cpp
)
target_link_libraries(tb_tests PRIVATE tb_core GTest::gtest_main)
tb_apply_compiler_options(tb_tests)

gtest_discover_tests(tb_tests DISCOVERY_TIMEOUT 30)
