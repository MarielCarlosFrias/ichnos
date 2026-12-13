add_executable(ichnos_unit_tests
    unit/test_core.cpp
    unit/test_svg.cpp
    unit/test_geom_trace.cpp
)

target_link_libraries(ichnos_unit_tests
    PRIVATE
        Ichnos::Core
        Ichnos::Svg
        Ichnos::Geom
        Ichnos::Trace
        ichnos_compile_options
)

add_test(NAME ichnos_unit_tests COMMAND ichnos_unit_tests)
