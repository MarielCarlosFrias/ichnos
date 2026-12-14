add_executable(ichnos_bench
    bench_trace.cpp
)

target_link_libraries(ichnos_bench
    PRIVATE
        Ichnos::Core
        Ichnos::Svg
        Ichnos::Trace
        Ichnos::Render
        ichnos_compile_options
)

enable_testing()
add_test(NAME ichnos_bench COMMAND ichnos_bench)
set_tests_properties(ichnos_bench PROPERTIES TIMEOUT 120 WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
