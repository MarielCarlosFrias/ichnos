find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

set(CMAKE_AUTOMOC ON)

add_library(ichnos-gui-lib STATIC
    src/batch_trace.cpp
    src/theme.cpp
    src/icons.cpp
    src/canvas_widget.cpp
    src/panels.cpp
    src/trace_panel.cpp
    src/settings.cpp
    src/preferences_dialog.cpp
    src/catalog_dialog.cpp
    src/main_window.cpp
    include/ichnos/gui/design_tokens.hpp
    include/ichnos/gui/canvas_widget.hpp
    include/ichnos/gui/panels.hpp
    include/ichnos/gui/trace_panel.hpp
    include/ichnos/gui/main_window.hpp
    include/ichnos/gui/settings.hpp
    include/ichnos/gui/preferences_dialog.hpp
    include/ichnos/gui/catalog_dialog.hpp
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

if(WIN32)
    # qt_add_executable gives the GUI a Windows subsystem entry point (no
    # console window) and links Qt6::EntryPoint as needed.
    qt_add_executable(ichnos-gui
        src/main.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/../resources/ichnos.rc
    )
    # rc.exe resolves the icon reference relative to the resources directory.
    target_include_directories(ichnos-gui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../resources)
else()
    add_executable(ichnos-gui
        src/main.cpp
    )
endif()

target_compile_definitions(ichnos-gui
    PRIVATE
        ICHNOS_VERSION="${PROJECT_VERSION}"
)

target_link_libraries(ichnos-gui
    PRIVATE
        Ichnos::GuiLib
        ichnos_compile_options
)

# --- i18n: compile the .ts sources to .qm and ship them next to the binary.
# The translator in src/main.cpp looks in <app dir>/i18n and /usr/share/ichnos/i18n.
find_program(QT_LRELEASE_EXECUTABLE
    NAMES lrelease lrelease-qt6 lrelease6 pyside6-lrelease
    PATHS /usr/lib/qt6/bin /usr/lib/qt6/libexec /usr/lib/x86_64-linux-gnu/qt6/bin
)
# Some distributions ship an lrelease that cannot locate a Qt installation
# ("could not find a Qt installation of ''"); verify it actually runs before
# relying on it, and fall back to the checked-in .qm files otherwise.
set(ICHNOS_LRELEASE_USABLE OFF)
if(QT_LRELEASE_EXECUTABLE AND EXISTS "${QT_LRELEASE_EXECUTABLE}")
    execute_process(
        COMMAND ${QT_LRELEASE_EXECUTABLE} -version
        RESULT_VARIABLE ICHNOS_LRELEASE_RC
        OUTPUT_QUIET
        ERROR_QUIET
    )
    if(ICHNOS_LRELEASE_RC EQUAL 0)
        set(ICHNOS_LRELEASE_USABLE ON)
    else()
        message(STATUS "lrelease at ${QT_LRELEASE_EXECUTABLE} is not usable (exit ${ICHNOS_LRELEASE_RC})")
    endif()
endif()
if(ICHNOS_LRELEASE_USABLE)
    set(I18N_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../resources/i18n)
    set(QM_OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/i18n)
    file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/i18n)
    set(ICHNOS_QM_FILES)
    file(GLOB ICHNOS_TS_FILES ${I18N_DIR}/ichnos_*.ts)
    foreach(TS_FILE ${ICHNOS_TS_FILES})
        get_filename_component(TS_NAME ${TS_FILE} NAME_WE)
        set(QM_FILE ${CMAKE_CURRENT_BINARY_DIR}/i18n/${TS_NAME}.qm)
        add_custom_command(
            OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/i18n/${TS_NAME}.qm
            COMMAND ${QT_LRELEASE_EXECUTABLE} ${TS_FILE} -qm ${CMAKE_CURRENT_BINARY_DIR}/i18n/${TS_NAME}.qm
            DEPENDS ${TS_FILE}
            COMMENT "Compiling translation ${TS_NAME}"
            VERBATIM
        )
        list(APPEND ICHNOS_QM_FILES ${CMAKE_CURRENT_BINARY_DIR}/i18n/${TS_NAME}.qm)
    endforeach()
    add_custom_target(ichnos_translations ALL DEPENDS ${ICHNOS_QM_FILES})
    add_dependencies(ichnos-gui ichnos_translations)
    add_custom_command(TARGET ichnos-gui POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:ichnos-gui>/i18n
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ICHNOS_QM_FILES} $<TARGET_FILE_DIR:ichnos-gui>/i18n
        COMMENT "Installing translations next to the GUI binary"
    )
    install(FILES ${ICHNOS_QM_FILES} DESTINATION ${CMAKE_INSTALL_DATADIR}/ichnos/i18n)
else()
    # Fall back to the checked-in .qm files so language switching works on
    # machines without Qt Linguist tools. These are refreshed on every build
    # that has lrelease; regenerate manually after editing a .ts otherwise
    # (pyside6-lrelease resources/i18n/ichnos_pt_BR.ts -qm resources/i18n/ichnos_pt_BR.qm).
    message(STATUS "lrelease not found: using checked-in .qm files from resources/i18n")
    set(ICHNOS_QM_FILES
        ${CMAKE_CURRENT_SOURCE_DIR}/../resources/i18n/ichnos_en.qm
        ${CMAKE_CURRENT_SOURCE_DIR}/../resources/i18n/ichnos_pt_BR.qm)
    add_custom_command(TARGET ichnos-gui POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:ichnos-gui>/i18n
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ICHNOS_QM_FILES} $<TARGET_FILE_DIR:ichnos-gui>/i18n
        COMMENT "Installing checked-in translations next to the GUI binary"
    )
    install(FILES ${ICHNOS_QM_FILES} DESTINATION ${CMAKE_INSTALL_DATADIR}/ichnos/i18n)
endif()

# Generated UI icon set (vector-style glyphs, white on transparent): the app
# loads and tints them at runtime from <appdir>/icons or the system path.
set(ICONS_SRC_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../resources/icons)
add_custom_command(TARGET ichnos-gui POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:ichnos-gui>/icons
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${ICONS_SRC_DIR} $<TARGET_FILE_DIR:ichnos-gui>/icons
    COMMENT "Installing icons next to the GUI binary"
)

# Offline catalog (free templates, training files and guides) next to the GUI
# binary; the app also checks the install layouts and the build-tree fallback.
set(CATALOG_SRC_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../resources/catalog)
add_custom_command(TARGET ichnos-gui POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:ichnos-gui>/catalog
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CATALOG_SRC_DIR} $<TARGET_FILE_DIR:ichnos-gui>/catalog
    COMMENT "Installing offline catalog next to the GUI binary"
)
