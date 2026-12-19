cmake_minimum_required(VERSION 3.24)

project(ichnos
    VERSION 1.4.0
    DESCRIPTION "Offline desktop SVG editor, vectorizer, CLI, and MCP server"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Subdirectories (gui) use CMAKE_INSTALL_DATADIR in their install() rules, so
# the GNUInstallDirs defaults must be defined before add_subdirectory.
include(GNUInstallDirs)

if(WIN32)
    # The GUI target compiles resources/ichnos.rc (icon + version resource).
    enable_language(RC)
endif()

option(ICHNOS_BUILD_TESTS "Build unit and integration tests" ON)
option(ICHNOS_BUILD_BENCH "Build reproducible benchmarks" ON)
option(ICHNOS_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(ICHNOS_ENABLE_TSAN "Enable ThreadSanitizer" OFF)
option(ICHNOS_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)

add_library(ichnos_compile_options INTERFACE)
target_compile_options(ichnos_compile_options INTERFACE
    $<$<CXX_COMPILER_ID:GNU,Clang>:
        -Wall
        -Wextra
        -Wpedantic
        -Wconversion
        -Wsign-conversion
        -Wshadow
        -Wnon-virtual-dtor
        -Wold-style-cast
        -Woverloaded-virtual
        $<$<BOOL:${ICHNOS_WARNINGS_AS_ERRORS}>:-Werror>
    >
    $<$<CXX_COMPILER_ID:MSVC>:/W4 /permissive->
)

if(ICHNOS_ENABLE_SANITIZERS AND ICHNOS_ENABLE_TSAN)
    message(FATAL_ERROR "Cannot enable both ASan/UBSan and TSan simultaneously.")
endif()

if(ICHNOS_ENABLE_SANITIZERS)
    target_compile_options(ichnos_compile_options INTERFACE
        -fsanitize=address,undefined -fno-omit-frame-pointer -g
    )
    target_link_options(ichnos_compile_options INTERFACE
        -fsanitize=address,undefined -fno-omit-frame-pointer
    )
endif()

if(ICHNOS_ENABLE_TSAN)
    target_compile_options(ichnos_compile_options INTERFACE
        -fsanitize=thread -fno-omit-frame-pointer -g
    )
    target_link_options(ichnos_compile_options INTERFACE
        -fsanitize=thread -fno-omit-frame-pointer
    )
endif()

add_subdirectory(core)
add_subdirectory(svg)
add_subdirectory(geom)
add_subdirectory(trace)
add_subdirectory(render)
add_subdirectory(ai)
add_subdirectory(cli)
add_subdirectory(mcp)
add_subdirectory(gui)

if(ICHNOS_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(ICHNOS_BUILD_BENCH)
    add_subdirectory(bench)
endif()

# Installation & Packaging (.deb via CPack, plus native bundles in packaging/)
install(TARGETS ichnos-cli ichnos-mcp ichnos-gui
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(FILES resources/ichnos.desktop
    DESTINATION ${CMAKE_INSTALL_DATADIR}/applications
)
install(FILES resources/icons/ichnos.svg
    DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
)
install(FILES resources/packaging/ichnos.png
    DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/512x512/apps
)
install(FILES LICENSE THIRD_PARTY_LICENSES.md
    DESTINATION ${CMAKE_INSTALL_DOCDIR}
)
install(DIRECTORY resources/examples
    DESTINATION ${CMAKE_INSTALL_DATADIR}/ichnos
)
install(DIRECTORY resources/catalog
    DESTINATION ${CMAKE_INSTALL_DATADIR}/ichnos
)
install(DIRECTORY resources/i18n
    DESTINATION ${CMAKE_INSTALL_DATADIR}/ichnos
)
install(DIRECTORY resources/icons
    DESTINATION ${CMAKE_INSTALL_DATADIR}/ichnos
    FILES_MATCHING PATTERN "*.png"
)

set(CPACK_PACKAGE_NAME "ichnos")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "100% offline SVG editor, vectorizer, CLI, and MCP server")
set(CPACK_PACKAGE_CONTACT "Ichnos Contributors <https://github.com/MarielCarlosFrias/ichnos>")
set(CPACK_PACKAGE_VENDOR "Ichnos Contributors")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/MarielCarlosFrias/ichnos")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
set(CPACK_RESOURCE_FILE_README "${CMAKE_CURRENT_SOURCE_DIR}/README.md")

if(UNIX AND NOT APPLE)
    set(CPACK_GENERATOR "DEB;TGZ")
    set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
    set(CPACK_DEBIAN_PACKAGE_SECTION "graphics")
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    set(CPACK_DEBIAN_PACKAGE_MAINTAINER "Ichnos Contributors <noreply@ichnos.local>")
    set(CPACK_DEBIAN_PACKAGE_DESCRIPTION "${CPACK_PACKAGE_DESCRIPTION_SUMMARY}\n Ichnos is a privacy-first, 100% offline SVG editor, raster-to-vector\n tracer, CLI, and MCP server.")
elseif(WIN32)
    set(CPACK_GENERATOR "ZIP")
    set(CPACK_PACKAGE_INSTALL_DIRECTORY "Ichnos")
elseif(APPLE)
    set(CPACK_GENERATOR "DragNDrop")
endif()
include(CPack)
