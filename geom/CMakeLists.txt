add_library(ichnos-geom STATIC
    src/rdp.cpp
    src/bezier_fit.cpp
    src/primitive_fit.cpp
)

add_library(Ichnos::Geom ALIAS ichnos-geom)

target_include_directories(ichnos-geom
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_link_libraries(ichnos-geom
    PUBLIC
        Ichnos::Core
        ichnos_compile_options
)
