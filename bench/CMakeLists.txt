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
