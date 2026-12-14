add_executable(ichnos_fuzz_svg_parser
    fuzz_svg_parser.cpp
    main.cpp
)

target_link_libraries(ichnos_fuzz_svg_parser
    PRIVATE
        Ichnos::Core
        Ichnos::Svg
        ichnos_compile_options
)

add_test(NAME ichnos_fuzz_svg_parser
         COMMAND ichnos_fuzz_svg_parser 20000 ${CMAKE_CURRENT_SOURCE_DIR}/corpus)
set_tests_properties(ichnos_fuzz_svg_parser PROPERTIES
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
