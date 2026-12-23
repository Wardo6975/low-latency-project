add_executable(tb_bench
  bench_spsc_ring.cpp
  bench_core.cpp
)
target_link_libraries(tb_bench PRIVATE tb_core benchmark::benchmark_main)
tb_apply_compiler_options(tb_bench)
