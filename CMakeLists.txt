cmake_minimum_required(VERSION 3.20)

project(ALL
    VERSION 1.0.0
    DESCRIPTION "Assembler, linker and user-space ELF loader for a documented x86-64 subset"
    LANGUAGES C
)

include(GNUInstallDirs)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "ALL 1.0.0 richiede Linux")
endif()
if(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
    message(FATAL_ERROR "ALL 1.0.0 richiede un host x86-64")
endif()

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_executable(all-tool
    src/main.c
    src/lexer.c
    src/parser.c
    src/encoder.c
    src/elf_writer.c
)
target_include_directories(all-tool PRIVATE include)
target_compile_definitions(all-tool PRIVATE ALL_VERSION="${PROJECT_VERSION}")

add_executable(all-ld src/all_ld.c)
target_compile_definitions(all-ld PRIVATE ALL_VERSION="${PROJECT_VERSION}")

add_executable(all-loader src/all_loader.c)
target_compile_definitions(all-loader PRIVATE ALL_VERSION="${PROJECT_VERSION}")
target_compile_options(all-loader PRIVATE -fPIE -fno-stack-protector)
target_link_options(all-loader PRIVATE -pie)

foreach(target all-tool all-ld all-loader)
    target_compile_options(${target} PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Wformat=2
    )
endforeach()

install(TARGETS all-tool all-ld all-loader
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(PROGRAMS all-studio DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES gui/all_studio.py DESTINATION ${CMAKE_INSTALL_DATADIR}/all/gui)
install(FILES share/applications/all-studio.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES assets/all-studio.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps RENAME all-studio.svg)

install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES README.md LICENSE CHANGELOG.md DESTINATION ${CMAKE_INSTALL_DOCDIR})
install(DIRECTORY docs/ DESTINATION ${CMAKE_INSTALL_DOCDIR}/docs)

enable_testing()
add_test(
    NAME all-integration
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_tests.sh
        $<TARGET_FILE:all-tool>
        $<TARGET_FILE:all-ld>
        $<TARGET_FILE:all-loader>
        ${CMAKE_CURRENT_SOURCE_DIR}/tests
)
