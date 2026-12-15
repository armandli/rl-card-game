# libtorch: a prebuilt distribution found on disk.
# Override with -DTORCH_PATH=... (or `make TORCH_PATH=...`).
set(torch_default /opt/libtorch)
if(EXISTS "$ENV{HOME}/.local/libtorch/share/cmake/Torch/TorchConfig.cmake")
  set(torch_default "$ENV{HOME}/.local/libtorch")
endif()
set(TORCH_PATH "${torch_default}" CACHE PATH "Path to libtorch installation")

# A CUDA build of libtorch enables the CUDA language, which needs nvcc. The toolkit
# installer does not put nvcc on PATH, so also look in its default location.
if(NOT CMAKE_CUDA_COMPILER AND NOT DEFINED ENV{CUDACXX})
  find_program(nvcc nvcc HINTS /usr/local/cuda/bin NO_CACHE)
  if(nvcc)
    set(CMAKE_CUDA_COMPILER ${nvcc})
  endif()
endif()
# libtorch would otherwise copy CMAKE_CXX_STANDARD, but nvcc does not support C++26.
set(CMAKE_CUDA_STANDARD 20)

find_package(Torch REQUIRED PATHS ${TORCH_PATH} NO_DEFAULT_PATH)

# Everything else is downloaded at a pinned release.
include(FetchContent)

set(CLI11_PRECOMPILED ON) # header-only CLI11 is slow to compile in every app
FetchContent_Declare(cli11
  GIT_REPOSITORY https://github.com/CLIUtils/CLI11.git
  GIT_TAG v2.7.2
  GIT_SHALLOW TRUE
  SYSTEM)

FetchContent_Declare(ftxui
  GIT_REPOSITORY https://github.com/ArthurSonzogni/FTXUI.git
  GIT_TAG v7.0.3
  GIT_SHALLOW TRUE
  SYSTEM)

FetchContent_MakeAvailable(cli11 ftxui)

if(RLCG_BUILD_TESTS)
  set(INSTALL_GTEST OFF)
  FetchContent_Declare(googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.18.0
    GIT_SHALLOW TRUE
    SYSTEM)
  FetchContent_MakeAvailable(googletest)
endif()
