cmake_minimum_required(VERSION 3.24)

project(ichnos
    VERSION 0.1.0
    DESCRIPTION "Offline desktop SVG editor, vectorizer, CLI, and MCP server"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(ICHNOS_BUILD_TESTS "Build unit and integration tests" ON)
option(ICHNOS_BUILD_BENCH "Build reproducible benchmarks" ON)
option(ICHNOS_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(ICHNOS_ENABLE_TSAN "Enable ThreadSanitizer" OFF)
option(ICHNOS_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)

add_library(ichnos_compile_options INTERFACE)
target_compile_options(ichnos_compile_options INTERFACE
    $<$<CXX_COMPILER_ID:GNU,Clang>:
        -Wall
        -Wextra
        -Wpedantic
        -Wconversion
        -Wsign-conversion
        -Wshadow
        -Wnon-virtual-dtor
        -Wold-style-cast
        -Woverloaded-virtual
        $<$<BOOL:${ICHNOS_WARNINGS_AS_ERRORS}>:-Werror>
    >
    $<$<CXX_COMPILER_ID:MSVC>:/W4 /permissive->
)

if(ICHNOS_ENABLE_SANITIZERS AND ICHNOS_ENABLE_TSAN)
    message(FATAL_ERROR "Cannot enable both ASan/UBSan and TSan simultaneously.")
endif()

if(ICHNOS_ENABLE_SANITIZERS)
    target_compile_options(ichnos_compile_options INTERFACE
        -fsanitize=address,undefined -fno-omit-frame-pointer -g
    )
    target_link_options(ichnos_compile_options INTERFACE
        -fsanitize=address,undefined -fno-omit-frame-pointer
    )
endif()

if(ICHNOS_ENABLE_TSAN)
    target_compile_options(ichnos_compile_options INTERFACE
        -fsanitize=thread -fno-omit-frame-pointer -g
    )
    target_link_options(ichnos_compile_options INTERFACE
        -fsanitize=thread -fno-omit-frame-pointer
    )
endif()

add_subdirectory(core)
add_subdirectory(svg)
add_subdirectory(geom)
add_subdirectory(trace)
add_subdirectory(render)
add_subdirectory(ai)
add_subdirectory(cli)
add_subdirectory(mcp)
add_subdirectory(gui)

if(ICHNOS_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(ICHNOS_BUILD_BENCH)
    add_subdirectory(bench)
endif()
