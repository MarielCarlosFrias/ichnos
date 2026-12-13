add_library(ichnos-core STATIC
    src/types.cpp
    src/style.cpp
    src/path.cpp
    src/document.cpp
    src/command.cpp
)

add_library(Ichnos::Core ALIAS ichnos-core)

target_include_directories(ichnos-core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_link_libraries(ichnos-core
    PUBLIC
        ichnos_compile_options
)
