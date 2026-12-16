add_library(ichnos-trace STATIC
    src/image.cpp
    src/contour.cpp
    src/quantize.cpp
    src/pixel_art.cpp
    src/centerline.cpp
    src/trace.cpp
    src/quality.cpp
    src/lab.cpp
    src/analyze.cpp
    src/coverage.cpp
    src/components.cpp
)

add_library(Ichnos::Trace ALIAS ichnos-trace)

target_include_directories(ichnos-trace
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_link_libraries(ichnos-trace
    PUBLIC
        Ichnos::Core
        Ichnos::Geom
        ichnos_compile_options
)
