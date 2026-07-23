cmake_minimum_required(VERSION 3.25)
project(tradeup_solver CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
  add_compile_options(/W4 /permissive-)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

find_package(Threads REQUIRED)

include(FetchContent)
FetchContent_Declare(json URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz)
FetchContent_Declare(Catch2 GIT_REPOSITORY https://github.com/catchorg/Catch2.git GIT_TAG v3.5.2)
FetchContent_MakeAvailable(json Catch2)

add_library(tus_lib
  src/core/snapshot.cpp
  src/kernel/eval.cpp
  src/kernel/bpeval.cpp
  src/solver/evsteps.cpp
  src/solver/dpbound.cpp
  src/solver/brute.cpp
  src/solver/splits.cpp
  src/solver/bnb.cpp
  src/solver/solve.cpp
  src/solver/blueprint.cpp
  bench/synthgen.cpp
)
target_include_directories(tus_lib PUBLIC src bench ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(tus_lib PUBLIC nlohmann_json::nlohmann_json Threads::Threads)

add_executable(tus src/cli/main.cpp)
target_link_libraries(tus PRIVATE tus_lib)

# B&B skip-chains recurse once per pool item; real pools reach thousands of
# listings, overflowing the 1 MB MSVC default stack. 16 MB covers any realistic
# pool until the M4 iterative-DFS rewrite.
if(MSVC)
  target_link_options(tus PRIVATE /STACK:16777216)
endif()

enable_testing()
file(GLOB TEST_SRC tests/test_*.cpp)
add_executable(tus_tests ${TEST_SRC})
target_link_libraries(tus_tests PRIVATE tus_lib Catch2::Catch2WithMain)
add_test(NAME all COMMAND tus_tests WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
