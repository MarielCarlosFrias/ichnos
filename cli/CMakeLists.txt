add_executable(ichnos-cli
    src/main.cpp
)

target_link_libraries(ichnos-cli
    PRIVATE
        Ichnos::Core
        Ichnos::Svg
        Ichnos::Geom
        Ichnos::Trace
        Ichnos::Render
        ichnos_compile_options
)
