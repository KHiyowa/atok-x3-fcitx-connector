cmake_minimum_required(VERSION 3.16)
project(atok_kwin_panel_helper LANGUAGES C CXX)

find_package(PkgConfig REQUIRED)
pkg_check_modules(WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client)
find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
find_file(INPUT_METHOD_XML
    input-method-unstable-v1.xml
    PATHS /usr/share/wayland-protocols/unstable/input-method
    NO_DEFAULT_PATH REQUIRED)
find_file(XDG_SHELL_XML xdg-shell.xml
    PATHS /usr/share/wayland-protocols/stable/xdg-shell NO_DEFAULT_PATH REQUIRED)
find_file(TEXT_INPUT_XML text-input-unstable-v3.xml
    PATHS /usr/share/wayland-protocols/unstable/text-input NO_DEFAULT_PATH REQUIRED)

set(PROTOCOL_HEADER "${CMAKE_CURRENT_BINARY_DIR}/input-method-unstable-v1-client-protocol.h")
set(PROTOCOL_CODE "${CMAKE_CURRENT_BINARY_DIR}/input-method-unstable-v1-protocol.c")
set(XDG_HEADER "${CMAKE_CURRENT_BINARY_DIR}/xdg-shell-client-protocol.h")
set(XDG_CODE "${CMAKE_CURRENT_BINARY_DIR}/xdg-shell-protocol.c")
set(TEXT_INPUT_HEADER "${CMAKE_CURRENT_BINARY_DIR}/text-input-unstable-v3-client-protocol.h")
set(TEXT_INPUT_CODE "${CMAKE_CURRENT_BINARY_DIR}/text-input-unstable-v3-protocol.c")
add_custom_command(OUTPUT "${PROTOCOL_HEADER}"
    COMMAND "${WAYLAND_SCANNER}" client-header "${INPUT_METHOD_XML}" "${PROTOCOL_HEADER}"
    DEPENDS "${INPUT_METHOD_XML}" VERBATIM)
add_custom_command(OUTPUT "${PROTOCOL_CODE}"
    COMMAND "${WAYLAND_SCANNER}" private-code "${INPUT_METHOD_XML}" "${PROTOCOL_CODE}"
    DEPENDS "${INPUT_METHOD_XML}" VERBATIM)
add_custom_command(OUTPUT "${XDG_HEADER}"
    COMMAND "${WAYLAND_SCANNER}" client-header "${XDG_SHELL_XML}" "${XDG_HEADER}"
    DEPENDS "${XDG_SHELL_XML}" VERBATIM)
add_custom_command(OUTPUT "${XDG_CODE}"
    COMMAND "${WAYLAND_SCANNER}" private-code "${XDG_SHELL_XML}" "${XDG_CODE}"
    DEPENDS "${XDG_SHELL_XML}" VERBATIM)
add_custom_command(OUTPUT "${TEXT_INPUT_HEADER}"
    COMMAND "${WAYLAND_SCANNER}" client-header "${TEXT_INPUT_XML}" "${TEXT_INPUT_HEADER}"
    DEPENDS "${TEXT_INPUT_XML}" VERBATIM)
add_custom_command(OUTPUT "${TEXT_INPUT_CODE}"
    COMMAND "${WAYLAND_SCANNER}" private-code "${TEXT_INPUT_XML}" "${TEXT_INPUT_CODE}"
    DEPENDS "${TEXT_INPUT_XML}" VERBATIM)

add_executable(kwin_panel_helper kwin_panel_helper.cpp
    ../../src/fcitx5/wayland_detail_anchor.cpp
    "${PROTOCOL_CODE}" "${PROTOCOL_HEADER}"
    "${XDG_CODE}" "${XDG_HEADER}"
    "${TEXT_INPUT_CODE}" "${TEXT_INPUT_HEADER}")
target_include_directories(kwin_panel_helper PRIVATE
    "${CMAKE_CURRENT_BINARY_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../src/fcitx5")
target_compile_features(kwin_panel_helper PRIVATE cxx_std_17)
target_compile_options(kwin_panel_helper PRIVATE -Wall -Wextra -Werror)
target_link_libraries(kwin_panel_helper PRIVATE PkgConfig::WAYLAND_CLIENT)
