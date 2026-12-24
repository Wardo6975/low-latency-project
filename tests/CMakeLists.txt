include(GoogleTest)

add_executable(tb_tests
  test_decimal.cpp
  test_spsc_ring.cpp
  test_object_pool.cpp
  test_config.cpp
  test_clock.cpp
  test_order_book.cpp
  test_binance_parser.cpp
  test_depth_sync.cpp
  test_net_metrics.cpp
)
target_link_libraries(tb_tests PRIVATE tb_live GTest::gtest_main)
tb_apply_compiler_options(tb_tests)

gtest_discover_tests(tb_tests DISCOVERY_TIMEOUT 30)
