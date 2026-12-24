cmake_minimum_required(VERSION 3.25)
project(trading_bot VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(TB_BUILD_TESTS      "Build unit tests"        ON)
option(TB_BUILD_BENCHMARKS "Build micro-benchmarks"  ON)
option(TB_SANITIZE         "Enable ASan + UBSan"     OFF)
option(TB_NATIVE           "Tune for the build CPU (-march/-mcpu=native)" ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

include(cmake/Dependencies.cmake)
include(cmake/CompilerOptions.cmake)

# ---------------------------------------------------------------- core library
add_library(tb_core
  src/core/clock.cpp
  src/core/thread_utils.cpp
  src/core/decimal.cpp
  src/config/config.cpp
  src/log/log.cpp
)
target_include_directories(tb_core PUBLIC include)
target_link_libraries(tb_core
  PUBLIC  quill::quill
  PRIVATE tomlplusplus::tomlplusplus)
tb_apply_compiler_options(tb_core)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_package(Threads REQUIRED)
  target_link_libraries(tb_core PUBLIC Threads::Threads)
endif()

# ---------------------------------------------------------------- market data (pure logic)
# Order book, Binance message parsing, depth sync. No network code, so it is
# fully unit-testable with recorded or synthetic messages.
add_library(tb_md
  src/md/order_book.cpp
  src/md/binance_parser.cpp
  src/md/depth_sync.cpp
  src/md/book_check.cpp
)
target_link_libraries(tb_md PUBLIC tb_core simdjson::simdjson)
tb_apply_compiler_options(tb_md)

# ---------------------------------------------------------------- live I/O
# TLS WebSocket + HTTPS clients and the Binance feed handler thread.
add_library(tb_live
  src/net/url.cpp
  src/net/tls_clients.cpp
  src/md/binance_feed.cpp
)
target_link_libraries(tb_live PUBLIC tb_md PRIVATE Boost::headers OpenSSL::SSL OpenSSL::Crypto)
tb_apply_compiler_options(tb_live)

# ---------------------------------------------------------------- executable
add_executable(trading_bot src/main.cpp)
target_link_libraries(trading_bot PRIVATE tb_live)
tb_apply_compiler_options(trading_bot)

# ---------------------------------------------------------------- tests / bench
if(TB_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

if(TB_BUILD_BENCHMARKS)
  add_subdirectory(bench)
endif()
