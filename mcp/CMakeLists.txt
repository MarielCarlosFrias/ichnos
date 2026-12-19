find_package(Qt6 REQUIRED COMPONENTS Core Gui)

add_library(ichnos-mcp-lib STATIC
    src/mcp_server.cpp
    src/components.cpp
    include/ichnos/mcp/mcp_server.hpp
)

add_library(Ichnos::McpLib ALIAS ichnos-mcp-lib)

target_include_directories(ichnos-mcp-lib
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_link_libraries(ichnos-mcp-lib
    PUBLIC
        Ichnos::Core
        Ichnos::Svg
        Ichnos::Geom
        Ichnos::Trace
        Ichnos::Render
        Qt6::Core
        Qt6::Gui
        ichnos_compile_options
)

target_compile_definitions(ichnos-mcp-lib
    PUBLIC
        ICHNOS_VERSION="${PROJECT_VERSION}"
)

add_executable(ichnos-mcp
    src/main.cpp
)

target_link_libraries(ichnos-mcp
    PRIVATE
        Ichnos::McpLib
        ichnos_compile_options
)
