cmake_minimum_required(VERSION 3.28)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Homebrew LLVM suggests exporting LDFLAGS that link its own libc++. libtorch uses the
# system libc++, and with both loaded `catch (const std::exception&)` misses libtorch
# errors. CMake reads LDFLAGS on first configure, so drop those entries before project().
string(REGEX REPLACE "(-L|-Wl,-rpath,)[^ ]*/llvm(@[0-9]+)?/lib/c\\+\\+" ""
  ldflags "$ENV{LDFLAGS}")
set(ENV{LDFLAGS} "${ldflags}")

project(rl_card_game LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Executables go directly in the build directory, libraries in build/lib.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/lib)

option(RLCG_BUILD_TESTS "Build unit tests" ON)
option(RLCG_SANITIZE "Build project code with ASan and UBSan" OFF)

# libtorch for macOS is built against libc++, so GCC/libstdc++ cannot link it.
if(APPLE AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  message(FATAL_ERROR "GCC cannot link libtorch on macOS; use Clang.")
endif()

include(cmake/Dependencies.cmake)
include(cmake/Modules.cmake)

add_subdirectory(src)

if(RLCG_BUILD_TESTS)
  enable_testing()
  add_subdirectory(test)
endif()
