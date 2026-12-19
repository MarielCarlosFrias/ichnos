add_executable(ichnos_unit_tests
    unit/test_core.cpp
    unit/test_svg.cpp
    unit/test_geom_trace.cpp
    unit/test_render_cli.cpp
    unit/test_engine.cpp
    unit/test_ai.cpp
)

target_link_libraries(ichnos_unit_tests
    PRIVATE
        Ichnos::Core
        Ichnos::Svg
        Ichnos::Geom
        Ichnos::Trace
        Ichnos::Render
        Ichnos::Ai
        ichnos_compile_options
)

target_include_directories(ichnos_unit_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../trace/src)
target_compile_definitions(ichnos_unit_tests
    PRIVATE
        ICHNOS_CLI_BIN="$<TARGET_FILE:ichnos-cli>"
)

add_test(NAME ichnos_unit_tests COMMAND ichnos_unit_tests)

add_executable(ichnos_gui_tests
    unit/test_gui.cpp
)

target_link_libraries(ichnos_gui_tests
    PRIVATE
        Ichnos::GuiLib
        ichnos_compile_options
)

target_compile_definitions(ichnos_gui_tests
    PRIVATE
        ICHNOS_CATALOG_SOURCE_DIR="${CMAKE_SOURCE_DIR}/resources/catalog"
)

add_test(NAME ichnos_gui_tests COMMAND ichnos_gui_tests)
set_tests_properties(ichnos_gui_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(ichnos_mcp_tests
    unit/test_mcp.cpp
)

target_link_libraries(ichnos_mcp_tests
    PRIVATE
        Ichnos::McpLib
        ichnos_compile_options
)

add_test(NAME ichnos_mcp_tests COMMAND ichnos_mcp_tests)
set_tests_properties(ichnos_mcp_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_subdirectory(fuzz)
