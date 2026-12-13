find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

set(CMAKE_AUTOMOC ON)

add_library(ichnos-gui-lib STATIC
    src/theme.cpp
    src/icons.cpp
    src/canvas_widget.cpp
    src/panels.cpp
    src/trace_panel.cpp
    src/main_window.cpp
    include/ichnos/gui/design_tokens.hpp
    include/ichnos/gui/canvas_widget.hpp
    include/ichnos/gui/panels.hpp
    include/ichnos/gui/trace_panel.hpp
    include/ichnos/gui/main_window.hpp
)

add_library(Ichnos::GuiLib ALIAS ichnos-gui-lib)

target_include_directories(ichnos-gui-lib
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_link_libraries(ichnos-gui-lib
    PUBLIC
        Ichnos::Core
        Ichnos::Svg
        Ichnos::Geom
        Ichnos::Trace
        Ichnos::Render
        Ichnos::Ai
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        ichnos_compile_options
)

add_executable(ichnos-gui
    src/main.cpp
)

target_link_libraries(ichnos-gui
    PRIVATE
        Ichnos::GuiLib
        ichnos_compile_options
)
