cmake_minimum_required(VERSION 3.16)

project(hyperonx_rescue
    VERSION 0.1.0
    DESCRIPTION "HyperonX Rescue - make abandoned software maintainable again"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

if(MSVC)
    add_compile_options(/W4 /permissive-)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

add_library(rescue_core STATIC
    src/lexer.cpp
    src/scanner.cpp
    src/graph.cpp
    src/html_map.cpp
    src/characterization.cpp
    src/migration.cpp
    src/diff.cpp
    src/sarif.cpp
    src/cli.cpp
)
target_include_directories(rescue_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

add_executable(rescue src/main.cpp)
target_link_libraries(rescue PRIVATE rescue_core)

option(RESCUE_BUILD_TESTS "Build the rescue test suite" ON)
if(RESCUE_BUILD_TESTS)
    enable_testing()
    add_executable(rescue_tests tests/test_main.cpp)
    target_link_libraries(rescue_tests PRIVATE rescue_core)
    target_compile_definitions(rescue_tests PRIVATE
        RESCUE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME rescue_tests COMMAND rescue_tests)

    add_test(NAME rescue_smoke_scan
        COMMAND rescue scan ${CMAKE_CURRENT_SOURCE_DIR}/examples/legacy-demo --json ${CMAKE_CURRENT_BINARY_DIR}/smoke_scan.json)
    add_test(NAME rescue_smoke_map
        COMMAND rescue map ${CMAKE_CURRENT_SOURCE_DIR}/examples/legacy-demo --out ${CMAKE_CURRENT_BINARY_DIR}/smoke_map.html)
    add_test(NAME rescue_smoke_plan
        COMMAND rescue plan ${CMAKE_CURRENT_SOURCE_DIR}/examples/legacy-demo --out ${CMAKE_CURRENT_BINARY_DIR}/smoke_PLAN.md)
endif()

install(TARGETS rescue RUNTIME DESTINATION bin)
