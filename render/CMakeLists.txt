find_package(Qt6 REQUIRED COMPONENTS Core Gui)

add_library(ichnos-render STATIC
    src/render.cpp
)

add_library(Ichnos::Render ALIAS ichnos-render)

target_include_directories(ichnos-render
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_link_libraries(ichnos-render
    PUBLIC
        Ichnos::Core
        Ichnos::Trace
        Qt6::Core
        Qt6::Gui
        ichnos_compile_options
)
