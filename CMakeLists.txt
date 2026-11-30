cmake_minimum_required(VERSION 3.16)
project(VortexSearch LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

if(MSVC)
  add_compile_options(/W4)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

add_library(vortex_core
  src/text/tokenizer.cpp
  src/text/documents.cpp
  src/storage/segment.cpp
  src/storage/index_store.cpp
  src/output/html_writer.cpp
  src/cli/session_search.cpp
  src/query/filters.cpp
  src/query/lexer.cpp
  src/query/parser.cpp
  src/query/planner.cpp
  src/query/evaluator.cpp
  src/engine/binder.cpp
  src/dict/tst.cpp
  src/fuzzy/edit_distance.cpp
  src/fuzzy/bk_tree.cpp
  src/index/postings_ops.cpp
  src/ranking/ranker.cpp
  src/index/compressed_list.cpp
  src/output/snippet.cpp
  src/engine/engine.cpp
  src/cli/repl.cpp)
target_include_directories(vortex_core PUBLIC include)

add_library(vortex_bench bench/benchmark.cpp bench/evaluate.cpp)
target_include_directories(vortex_bench PUBLIC bench)
target_link_libraries(vortex_bench PUBLIC vortex_core)

add_executable(vortex src/main.cpp)
target_link_libraries(vortex PRIVATE vortex_bench)

add_executable(intersect_bench bench/intersect_bench.cpp)
target_link_libraries(intersect_bench PRIVATE vortex_core)
add_executable(make_dataset tools/make_dataset.cpp)
add_executable(feature_bench bench/feature_bench.cpp)
target_link_libraries(feature_bench PRIVATE vortex_core)

include(CTest)
if(BUILD_TESTING)
  foreach(name test_structures test_engine test_query test_advanced test_system)
    add_executable(${name} tests/${name}.cpp)
    target_link_libraries(${name} PRIVATE vortex_bench)
  endforeach()
  add_test(NAME structures COMMAND test_structures)
  add_test(NAME engine COMMAND test_engine ${CMAKE_CURRENT_BINARY_DIR})
  add_test(NAME query COMMAND test_query ${CMAKE_CURRENT_BINARY_DIR})
  add_test(NAME advanced COMMAND test_advanced ${CMAKE_CURRENT_BINARY_DIR})
  add_test(NAME system COMMAND test_system ${CMAKE_CURRENT_BINARY_DIR})
  add_test(NAME golden_session COMMAND ${CMAKE_COMMAND}
    -DVORTEX=$<TARGET_FILE:vortex> -DROOT=${CMAKE_CURRENT_SOURCE_DIR} -DOUT=${CMAKE_CURRENT_BINARY_DIR}
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_golden.cmake)
endif()
add_executable(cache_bench bench/cache_bench.cpp)
target_link_libraries(cache_bench PRIVATE vortex_core)
