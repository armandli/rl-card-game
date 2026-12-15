# test/<module>/*_test.cpp becomes the executable build/<module>_tests.
include(GoogleTest)

file(GLOB test_dirs CONFIGURE_DEPENDS LIST_DIRECTORIES true *)

foreach(dir IN LISTS test_dirs)
  file(GLOB_RECURSE sources CONFIGURE_DEPENDS ${dir}/*_test.cpp)
  if(NOT sources)
    continue()
  endif()

  cmake_path(GET dir FILENAME module)
  add_executable(${module}_tests ${sources})
  target_link_libraries(${module}_tests PRIVATE
    rlcg_options rlcg_${module} GTest::gtest_main)
  gtest_discover_tests(${module}_tests
    TEST_PREFIX ${module}. DISCOVERY_TIMEOUT 60)
endforeach()
