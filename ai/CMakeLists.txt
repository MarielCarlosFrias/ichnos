find_package(Qt6 REQUIRED COMPONENTS Core)

add_library(ichnos-ai STATIC
    src/ai_engine.cpp
)

add_library(Ichnos::Ai ALIAS ichnos-ai)

target_include_directories(ichnos-ai
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_link_libraries(ichnos-ai
    PUBLIC
        Ichnos::Core
        Ichnos::Trace
        Qt6::Core
        ${CMAKE_DL_LIBS}
        ichnos_compile_options
)
