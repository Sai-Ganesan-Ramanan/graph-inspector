cmake_minimum_required(VERSION 3.20)
project(graph_inspector VERSION 1.0.0 LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
find_package(Threads REQUIRED)

if(MSVC)
  add_compile_options(/W4 /permissive- /utf-8)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

add_library(core STATIC src/graph.cpp src/eigen.cpp src/analysis.cpp src/json.cpp src/examples.cpp)
target_include_directories(core PUBLIC src)
target_link_libraries(core PUBLIC Threads::Threads)

set(web ${CMAKE_SOURCE_DIR}/web)
set(assets ${CMAKE_BINARY_DIR}/assets.cpp)
add_custom_command(
  OUTPUT ${assets}
  COMMAND ${CMAKE_COMMAND} -DWEB_DIR=${web} -DOUTPUT=${assets} -P ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
  DEPENDS ${web}/index.html ${web}/style.css ${web}/app.js ${web}/icon.svg cmake/embed.cmake
  VERBATIM)

add_executable(graph-inspector src/main.cpp src/server.cpp ${assets})
target_link_libraries(graph-inspector PRIVATE core)
if(WIN32)
  target_link_libraries(graph-inspector PRIVATE ws2_32 shell32)
endif()

enable_testing()
add_executable(tests tests/tests.cpp)
target_link_libraries(tests PRIVATE core)
foreach(suite parser eigen known_spectra invariants cuts edge_cases json)
  add_test(NAME ${suite} COMMAND tests ${suite})
endforeach()
