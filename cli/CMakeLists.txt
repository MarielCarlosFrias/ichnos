add_executable(ichnos-cli
    src/main.cpp
)

# Single source of truth for the reported version (ADR 0009 / Fase 0).
target_compile_definitions(ichnos-cli PRIVATE
    ICHNOS_CLI_VERSION="${PROJECT_VERSION}"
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
