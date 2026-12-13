add_library(ichnos-svg STATIC
    src/svg_parser.cpp
    src/svg_writer.cpp
    src/file_io.cpp
)

add_library(Ichnos::Svg ALIAS ichnos-svg)

target_include_directories(ichnos-svg
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_link_libraries(ichnos-svg
    PUBLIC
        Ichnos::Core
        ichnos_compile_options
)
