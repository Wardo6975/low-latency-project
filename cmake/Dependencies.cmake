# Third-party dependencies, pinned to exact release tags.
# FetchContent keeps M1 self-contained (no package manager needed).
# M2 adds Boost.Beast / OpenSSL / simdjson; we may switch to vcpkg then.
include(FetchContent)
set(FETCHCONTENT_QUIET ON)

# Async low-latency logger (header-only).
FetchContent_Declare(quill
  GIT_REPOSITORY https://github.com/odygrd/quill.git
  GIT_TAG        v14.1.0
  GIT_SHALLOW    TRUE
  SYSTEM)

# TOML config parser.
FetchContent_Declare(tomlplusplus
  GIT_REPOSITORY https://github.com/marzer/tomlplusplus.git
  GIT_TAG        v3.5.2
  GIT_SHALLOW    TRUE
  SYSTEM)

FetchContent_MakeAvailable(quill tomlplusplus)

if(TB_BUILD_TESTS)
  FetchContent_Declare(googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG        v1.18.0
    GIT_SHALLOW    TRUE
  SYSTEM)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)
endif()

if(TB_BUILD_BENCHMARKS)
  FetchContent_Declare(benchmark
    GIT_REPOSITORY https://github.com/google/benchmark.git
    GIT_TAG        v1.10.0
    GIT_SHALLOW    TRUE
  SYSTEM)
  set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
  set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(benchmark)
endif()
