# Compile options for our own code only, not for dependencies.
add_library(rlcg_options INTERFACE)
target_compile_options(rlcg_options INTERFACE -Wall -Wextra -Wpedantic)
if(RLCG_SANITIZE)
  target_compile_options(rlcg_options INTERFACE
    -fsanitize=address,undefined -fno-omit-frame-pointer)
  target_link_options(rlcg_options INTERFACE -fsanitize=address,undefined)
endif()

# rlcg_add_module(<name> [DEPS <target>...])
#
# Defines library rlcg_<name> from src/<name>/*.cpp. A module with no .cpp files
# (empty or header-only) becomes an INTERFACE library. Files are discovered
# automatically, so adding a source needs no CMake change.
# Headers are included relative to src/, e.g. #include "model/device.h".
function(rlcg_add_module name)
  cmake_parse_arguments(PARSE_ARGV 1 ARG "" "" "DEPS")
  file(GLOB_RECURSE sources CONFIGURE_DEPENDS
    ${PROJECT_SOURCE_DIR}/src/${name}/*.cpp)

  if(sources)
    add_library(rlcg_${name} STATIC ${sources})
    target_link_libraries(rlcg_${name} PRIVATE rlcg_options)
    set(scope PUBLIC)
  else()
    add_library(rlcg_${name} INTERFACE)
    set(scope INTERFACE)
  endif()

  target_include_directories(rlcg_${name} ${scope} ${PROJECT_SOURCE_DIR}/src)
  target_link_libraries(rlcg_${name} ${scope} ${ARG_DEPS})
endfunction()
