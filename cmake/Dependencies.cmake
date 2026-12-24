# Third-party dependencies, pinned to exact release tags.
# Small libraries come from FetchContent; Boost and OpenSSL are large system
# packages found with find_package (macOS: `brew install boost openssl@3`,
# Debian/Ubuntu: `apt install libboost-dev libssl-dev`).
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

# SIMD JSON parser for exchange messages.
FetchContent_Declare(simdjson
  GIT_REPOSITORY https://github.com/simdjson/simdjson.git
  GIT_TAG        v5.5.0
  GIT_SHALLOW    TRUE
  SYSTEM)
set(SIMDJSON_DEVELOPER_MODE OFF CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(quill tomlplusplus simdjson)

# Boost.Beast (header-only) for WebSocket/HTTP; OpenSSL for TLS.
if(APPLE AND NOT OPENSSL_ROOT_DIR)
  execute_process(COMMAND brew --prefix openssl@3
                  OUTPUT_VARIABLE _brew_openssl OUTPUT_STRIP_TRAILING_WHITESPACE
                  ERROR_QUIET)
  if(_brew_openssl)
    set(OPENSSL_ROOT_DIR "${_brew_openssl}")
  endif()
endif()
find_package(OpenSSL 3 REQUIRED)
find_package(Boost 1.83 REQUIRED CONFIG)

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
