cmake_minimum_required(VERSION 3.20)
project(chess_coach_engine CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(COACH_NATIVE   "Optimise for this CPU (-march=native)" ON)
option(COACH_SANITIZE "Build with address + undefined-behaviour sanitizers" OFF)
option(COACH_TESTS    "Build unit tests (fetches Catch2)" ON)

add_compile_options(-Wall -Wextra)
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  add_compile_options(-O3)
  if(COACH_NATIVE)
    add_compile_options(-march=native)
  endif()
endif()
if(COACH_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -g)
  add_link_options(-fsanitize=address,undefined)
endif()

# libcoach: the one core library. The UCI engine, the tests and (later) the
# Python module all link it.
add_library(coach STATIC
  src/bitboard.cpp
  src/position.cpp
  src/movegen.cpp
  src/perft.cpp
  src/eval.cpp
  src/see.cpp
  src/search.cpp
  src/san.cpp
  src/motifs.cpp
  src/features.cpp
  src/analysis.cpp
)
target_include_directories(coach PUBLIC include)
set_target_properties(coach PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_executable(perft apps/perft_main.cpp)
target_link_libraries(perft PRIVATE coach)

add_executable(epd apps/epd_main.cpp)
target_link_libraries(epd PRIVATE coach)

add_executable(coach_uci apps/uci_main.cpp)
target_link_libraries(coach_uci PRIVATE coach)

if(COACH_TESTS)
  include(FetchContent)
  FetchContent_Declare(Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG v3.7.1
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(Catch2)

  add_executable(coach_tests
    tests/test_bitboard.cpp
    tests/test_position.cpp
    tests/test_perft.cpp
    tests/test_search.cpp
    tests/test_coach.cpp
  )
  target_link_libraries(coach_tests PRIVATE coach Catch2::Catch2WithMain)
  enable_testing()
  add_test(NAME coach_tests COMMAND coach_tests)
endif()

# Python module `_coach` (nanobind). Built into server/coach_server/ so the
# backend imports it directly.
option(COACH_PYTHON "Build the _coach Python module" OFF)
if(COACH_PYTHON)
  find_package(Python 3.10 COMPONENTS Interpreter Development.Module REQUIRED)
  execute_process(COMMAND "${Python_EXECUTABLE}" -m nanobind --cmake_dir
                  OUTPUT_STRIP_TRAILING_WHITESPACE OUTPUT_VARIABLE nanobind_ROOT)
  find_package(nanobind CONFIG REQUIRED)
  nanobind_add_module(_coach python/coach_module.cpp)
  target_link_libraries(_coach PRIVATE coach)
  if(WIN32 AND NOT MSVC)
    target_compile_definitions(_coach PRIVATE MS_WIN64)  # MinGW-style toolchains (zig) vs MSVC Python headers
  endif()
  set(COACH_PY_OUT "${CMAKE_CURRENT_SOURCE_DIR}/../server/coach_server" CACHE PATH "Where to put _coach")
  set_target_properties(_coach PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${COACH_PY_OUT}"
                                          RUNTIME_OUTPUT_DIRECTORY "${COACH_PY_OUT}")
endif()
