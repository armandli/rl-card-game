# Each .cpp here holds one main() and becomes the executable build/<file name>.
file(GLOB app_sources CONFIGURE_DEPENDS *.cpp)

foreach(source IN LISTS app_sources)
  cmake_path(GET source STEM app)
  add_executable(${app} ${source})
  target_link_libraries(${app} PRIVATE
    rlcg_options rlcg_rl rlcg_ui CLI11::CLI11)
endforeach()
