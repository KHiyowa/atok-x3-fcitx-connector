cmake_minimum_required(VERSION 3.16)
project(atok_x3_fcitx_connector LANGUAGES C CXX)
include(GNUInstallDirs)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
option(ATOK_SANITIZE "Enable ASan/UBSan for the connector (not the ATOK product)" OFF)
option(ATOK_BUILD_DETAIL_VIEWER "Build the isolated Qt detail viewer" OFF)
option(ATOK_DETAIL_LAYER_SHELL "Use LayerShellQt for the opt-in detail viewer on native Wayland (experimental)" OFF)
option(ATOK_DETAIL_KWIN_PLACEMENT "Receive candidate geometry from an optional KWin script for adjacent placement (experimental; requires layer shell viewer)" OFF)
option(ATOK_FCITX_TRACE_DETAIL_DEFAULT "Enable metadata-only detail-window and lifecycle diagnostics by default" OFF)
set(ATOK_IIIMF_SOURCE_DIR "$ENV{IIIMF_SOURCE_DIR}" CACHE PATH
    "External IIIMF source tree (used by adapter and host CTests; never copied into this repository)")
if(ATOK_IIIMF_SOURCE_DIR)
    get_filename_component(ATOK_IIIMF_SOURCE_DIR "${ATOK_IIIMF_SOURCE_DIR}" REALPATH)
    if(NOT EXISTS "${ATOK_IIIMF_SOURCE_DIR}/include/iiimcf.h")
        message(FATAL_ERROR "ATOK_IIIMF_SOURCE_DIR must point to an external IIIMF source tree containing include/iiimcf.h")
    endif()
else()
    message(STATUS "IIIMF-dependent adapter/host CTests are NOT registered: set IIIMF_SOURCE_DIR or -DATOK_IIIMF_SOURCE_DIR=... to the external source tree")
endif()
find_package(PkgConfig REQUIRED)
if(ATOK_DETAIL_LAYER_SHELL AND NOT ATOK_BUILD_DETAIL_VIEWER)
    message(FATAL_ERROR "ATOK_DETAIL_LAYER_SHELL requires ATOK_BUILD_DETAIL_VIEWER=ON")
endif()
if(ATOK_DETAIL_KWIN_PLACEMENT AND (NOT ATOK_DETAIL_LAYER_SHELL OR NOT ATOK_BUILD_DETAIL_VIEWER))
    message(FATAL_ERROR "ATOK_DETAIL_KWIN_PLACEMENT requires ATOK_DETAIL_LAYER_SHELL=ON and ATOK_BUILD_DETAIL_VIEWER=ON")
endif()
if(ATOK_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()
if(ATOK_DETAIL_KWIN_PLACEMENT)
    find_program(ATOK_WAYLAND_SCANNER wayland-scanner)
    find_file(ATOK_INPUT_METHOD_V1_XML input-method-unstable-v1.xml
        PATHS /usr/share/wayland-protocols/unstable/input-method
              /usr/local/share/wayland-protocols/unstable/input-method)
    if(NOT ATOK_WAYLAND_SCANNER OR NOT ATOK_INPUT_METHOD_V1_XML)
        message(FATAL_ERROR "ATOK_DETAIL_KWIN_PLACEMENT requires wayland-scanner and wayland-protocols input-method v1 XML")
    endif()
    pkg_check_modules(ATOK_WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client)
    set(ATOK_INPUT_METHOD_V1_HEADER "${CMAKE_CURRENT_BINARY_DIR}/input-method-unstable-v1-client-protocol.h")
    set(ATOK_INPUT_METHOD_V1_CODE "${CMAKE_CURRENT_BINARY_DIR}/input-method-unstable-v1-protocol.c")
    add_custom_command(OUTPUT "${ATOK_INPUT_METHOD_V1_HEADER}" "${ATOK_INPUT_METHOD_V1_CODE}"
        COMMAND "${ATOK_WAYLAND_SCANNER}" client-header "${ATOK_INPUT_METHOD_V1_XML}" "${ATOK_INPUT_METHOD_V1_HEADER}"
        COMMAND "${ATOK_WAYLAND_SCANNER}" private-code "${ATOK_INPUT_METHOD_V1_XML}" "${ATOK_INPUT_METHOD_V1_CODE}"
        DEPENDS "${ATOK_INPUT_METHOD_V1_XML}" VERBATIM)
    add_library(atok_wayland_detail_anchor STATIC
        src/fcitx5/wayland_detail_anchor.cpp "${ATOK_INPUT_METHOD_V1_CODE}" "${ATOK_INPUT_METHOD_V1_HEADER}")
    set_target_properties(atok_wayland_detail_anchor PROPERTIES POSITION_INDEPENDENT_CODE ON)
    target_include_directories(atok_wayland_detail_anchor PUBLIC src/fcitx5 PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    target_link_libraries(atok_wayland_detail_anchor PUBLIC PkgConfig::ATOK_WAYLAND_CLIENT)
    target_compile_options(atok_wayland_detail_anchor PRIVATE -Wall -Wextra -Werror)
endif()
find_package(Fcitx5Core 5.1.19 REQUIRED)
find_package(Fcitx5Utils 5.1.19 REQUIRED)
if(NOT DEFINED FCITX_INSTALL_ADDONDIR OR NOT DEFINED FCITX_INSTALL_PKGDATADIR)
    message(FATAL_ERROR "Fcitx5 did not provide its addon and package data install paths")
endif()
pkg_check_modules(XKB REQUIRED IMPORTED_TARGET xkbcommon)
add_library(atok_ipc STATIC src/fcitx5/async_client.cpp src/fcitx5/protocol.cpp src/fcitx5/aux_service.cpp src/ipc/kana_save_policy.c src/ipc/kana_baseline.c src/ipc/dicset_profile.c src/ipc/native_save_policy.c)
set_target_properties(atok_ipc PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(atok_ipc PUBLIC src/fcitx5 src/ipc)
target_link_libraries(atok_ipc PUBLIC Fcitx5::Utils)
target_compile_options(atok_ipc PRIVATE -Wall -Wextra -Werror)
# Installed settings launcher and its interpreter, passed from CMake so the
# addon never guesses the deployed paths.
find_program(ATOK_GUI_PYTHON NAMES python3)
if(NOT ATOK_GUI_PYTHON)
    set(ATOK_GUI_PYTHON "/usr/bin/python3")
endif()
set(ATOK_INSTALLED_DEFINITIONS_BASE
    ATOK_DEFAULT_WORKER_PATH="${CMAKE_INSTALL_FULL_LIBDIR}/atokx3/atok-worker"
    ATOK_DEFAULT_GUI_LAUNCHER="${CMAKE_INSTALL_FULL_LIBDIR}/atokx3/atokx3-tool.py"
    ATOK_DEFAULT_GUI_PYTHON="${ATOK_GUI_PYTHON}")
# The detail viewer is staged next to the worker and launcher.  Test-only
# targets may substitute a self-capturing executable for the default artifact.
set(ATOK_INSTALLED_DEFINITIONS ${ATOK_INSTALLED_DEFINITIONS_BASE}
    ATOK_DEFAULT_DETAIL_VIEWER="${CMAKE_INSTALL_FULL_LIBDIR}/atokx3/atok-detail-viewer"
    ATOK_DEFAULT_HELP_OPENER="${CMAKE_INSTALL_FULL_LIBDIR}/atokx3/atokx3-help-opener")
add_library(atokx3 MODULE src/fcitx5/engine.cpp src/fcitx5/engine_reply_detail.cpp src/fcitx5/engine_reply_input.cpp src/fcitx5/detail_bridge.cpp src/fcitx5/native_worker.cpp src/fcitx5/keymap.cpp src/fcitx5/kana_layout.cpp src/fcitx5/factory.cpp)
set_target_properties(atokx3 PROPERTIES PREFIX "")
target_link_libraries(atokx3 PRIVATE atok_ipc Fcitx5::Core PkgConfig::XKB)
target_compile_options(atokx3 PRIVATE -Wall -Wextra -Werror)
target_compile_definitions(atokx3 PRIVATE ${ATOK_INSTALLED_DEFINITIONS})
if(ATOK_DETAIL_KWIN_PLACEMENT)
    target_sources(atokx3 PRIVATE src/fcitx5/wayland_detail_anchor_controller.cpp)
    target_link_libraries(atokx3 PRIVATE atok_wayland_detail_anchor)
    target_compile_definitions(atokx3 PRIVATE ATOK_DETAIL_KWIN_PLACEMENT=1)
endif()
if(ATOK_FCITX_TRACE_DETAIL_DEFAULT)
    target_compile_definitions(atokx3 PRIVATE ATOK_FCITX_TRACE_DETAIL_DEFAULT=1)
endif()
file(WRITE "${CMAKE_BINARY_DIR}/atokx3-install-paths.txt"
    "FCITX_ADDON_DIR=${FCITX_INSTALL_ADDONDIR}\nFCITX_DATA_DIR=${FCITX_INSTALL_PKGDATADIR}\nLIBDIR=${CMAKE_INSTALL_FULL_LIBDIR}\nDATADIR=${CMAKE_INSTALL_FULL_DATADIR}\n")
configure_file(data/atokx3-addon.conf data/addon/atokx3.conf COPYONLY)
configure_file(data/atokx3-inputmethod.conf data/inputmethod/atokx3.conf COPYONLY)
install(TARGETS atokx3 LIBRARY DESTINATION "${FCITX_INSTALL_ADDONDIR}")
install(FILES data/atokx3-addon.conf DESTINATION "${FCITX_INSTALL_PKGDATADIR}/addon" RENAME atokx3.conf)
install(FILES data/atokx3-inputmethod.conf DESTINATION "${FCITX_INSTALL_PKGDATADIR}/inputmethod" RENAME atokx3.conf)
if(ATOK_BUILD_DETAIL_VIEWER)
    find_package(Qt6 REQUIRED COMPONENTS Widgets)
    # The viewer is a separate process. LayerShellQt is an optional, experimental
    # link used only by that process (never by the Fcitx addon) and is enabled
    # explicitly with ATOK_DETAIL_LAYER_SHELL=ON.
    set(ATOK_DETAIL_VIEWER_LIBS Qt6::Widgets)
    set(ATOK_DETAIL_VIEWER_DEFINITIONS)
    if(ATOK_DETAIL_LAYER_SHELL)
        find_package(LayerShellQt REQUIRED)
        pkg_check_modules(WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client)
        list(APPEND ATOK_DETAIL_VIEWER_LIBS LayerShellQt::Interface PkgConfig::WAYLAND_CLIENT)
        list(APPEND ATOK_DETAIL_VIEWER_DEFINITIONS ATOK_DETAIL_LAYER_SHELL=1)
    endif()
    if(ATOK_DETAIL_KWIN_PLACEMENT)
        find_package(Qt6 REQUIRED COMPONENTS DBus)
        add_library(atok_detail_placement STATIC src/detail/placement_bus.cpp src/detail/placement_bus.h
            src/detail/kwin_placement_controller.cpp src/detail/kwin_placement_controller.h
            src/detail/placement_script.cpp src/detail/placement_script.h)
        target_include_directories(atok_detail_placement PUBLIC src/detail)
        target_link_libraries(atok_detail_placement PUBLIC Qt6::Core Qt6::DBus Qt6::Gui)
        target_compile_options(atok_detail_placement PRIVATE -Wall -Wextra -Werror)
        target_compile_definitions(atok_detail_placement PUBLIC ATOK_DETAIL_KWIN_PLACEMENT=1)
        set_target_properties(atok_detail_placement PROPERTIES
            AUTOMOC ON POSITION_INDEPENDENT_CODE ON)
        list(APPEND ATOK_DETAIL_VIEWER_LIBS atok_detail_placement)
        list(APPEND ATOK_DETAIL_VIEWER_DEFINITIONS ATOK_DETAIL_KWIN_PLACEMENT=1)
    endif()
    if(ATOK_FCITX_TRACE_DETAIL_DEFAULT)
        # The diagnostic bundle's default-on trace applies to the viewer too.
        list(APPEND ATOK_DETAIL_VIEWER_DEFINITIONS ATOK_FCITX_TRACE_DETAIL_DEFAULT=1)
    endif()
    set(ATOK_DETAIL_VIEWER_SOURCES src/detail/viewer.cpp src/detail/detail_message.cpp src/detail/detail_model.cpp
        src/detail/layer_shell_surface.cpp src/detail/layer_shell_surface.h)
    if(ATOK_DETAIL_KWIN_PLACEMENT)
        list(APPEND ATOK_DETAIL_VIEWER_SOURCES src/detail/placement_script.qrc)
        set(CMAKE_AUTORCC ON)
    endif()
    add_library(atok_detail_audio STATIC src/detail/audio_player.cpp)
    target_include_directories(atok_detail_audio PUBLIC src/detail)
    target_link_libraries(atok_detail_audio PRIVATE Qt6::Widgets)
    list(APPEND ATOK_DETAIL_VIEWER_LIBS atok_detail_audio)
    add_executable(atok-detail-viewer ${ATOK_DETAIL_VIEWER_SOURCES})
    target_include_directories(atok-detail-viewer PRIVATE src/detail src/fcitx5)
    target_link_libraries(atok-detail-viewer PRIVATE ${ATOK_DETAIL_VIEWER_LIBS})
    if(ATOK_DETAIL_VIEWER_DEFINITIONS)
        target_compile_definitions(atok-detail-viewer PRIVATE ${ATOK_DETAIL_VIEWER_DEFINITIONS})
    endif()
    target_compile_options(atok-detail-viewer PRIVATE -Wall -Wextra -Werror)
    install(TARGETS atok-detail-viewer RUNTIME DESTINATION "${CMAKE_INSTALL_LIBDIR}/atokx3")
endif()
# Test target helpers.  The Engine implementation is shared by many tests that
# differ only in their compile definitions and entry point.  Keep the shared
# source list here so a new Engine translation unit is wired once for every
# test; each caller below states only its own differences.
set(ATOK_ENGINE_TEST_SOURCES
    src/fcitx5/keymap.cpp
    src/fcitx5/kana_layout.cpp
    src/fcitx5/native_worker.cpp
    src/fcitx5/engine.cpp
    src/fcitx5/engine_reply_detail.cpp
    src/fcitx5/engine_reply_input.cpp
    src/fcitx5/detail_bridge.cpp)
set(ATOK_ENGINE_TEST_LIBRARIES atok_ipc Fcitx5::Core PkgConfig::XKB)
# Test executables keep their assertions in every build type.  Release adds
# -DNDEBUG, which would otherwise turn assert() into a no-op and leave the
# variables and side effects it guarded unused (or missing).
set(ATOK_ENGINE_TEST_COMPILE_OPTIONS -Wall -Wextra -Werror -UNDEBUG)
# Engine tests normally receive test-only asset paths instead of the installed
# viewer/help artifacts.  Tests that emulate an installed addon use
# ATOK_ENGINE_TEST_INSTALLED_DEFINITIONS instead, and detail-window tests add
# their own self-capturing viewer path via SELF_DETAIL_VIEWER.
set(ATOK_ENGINE_TEST_ASSET_DEFINITIONS
    ATOK_TEST_KANA_TEMPLATE="${CMAKE_CURRENT_SOURCE_DIR}/data/kana-custom.xkb"
    ATOK_TEST_NATIVE_MOCK="${CMAKE_CURRENT_SOURCE_DIR}/tests/fcitx5/mock_native_worker.py"
    ATOK_TEST_MAC_KANA_SAMPLE="${CMAKE_CURRENT_SOURCE_DIR}/data/kana-us-mac.xkb")
set(ATOK_ENGINE_TEST_DEFINITIONS
    ${ATOK_INSTALLED_DEFINITIONS_BASE}
    ${ATOK_ENGINE_TEST_ASSET_DEFINITIONS})
set(ATOK_ENGINE_TEST_INSTALLED_DEFINITIONS ${ATOK_INSTALLED_DEFINITIONS})
function(atok_add_engine_test target)
    cmake_parse_arguments(ARG "SELF_DETAIL_VIEWER" "" "DEFINITIONS;EXTRA_SOURCES" ${ARGN})
    add_executable(${target} ${ARG_EXTRA_SOURCES} ${ATOK_ENGINE_TEST_SOURCES})
    target_link_libraries(${target} PRIVATE ${ATOK_ENGINE_TEST_LIBRARIES})
    target_compile_options(${target} PRIVATE ${ATOK_ENGINE_TEST_COMPILE_OPTIONS})
    if(ARG_DEFINITIONS)
        target_compile_definitions(${target} PRIVATE ${ARG_DEFINITIONS})
    endif()
    if(ARG_SELF_DETAIL_VIEWER)
        target_compile_definitions(${target} PRIVATE
            ATOK_DEFAULT_DETAIL_VIEWER="$<TARGET_FILE:${target}>")
    endif()
endfunction()

# Detail-viewer tests share the model translation unit and the Qt libraries.
# Add future parser modules to ATOK_DETAIL_TEST_SOURCES once and every test
# using the model picks them up.  Per-test differences stay at the call site.
set(ATOK_DETAIL_TEST_SOURCES src/detail/detail_model.cpp)
# Tests that include viewer.cpp rather than linking the viewer executable need
# the widget-independent protocol parser alongside it. Keep this list separate
# from ATOK_DETAIL_TEST_SOURCES: model-only tests must not pull in Qt widget
# parser dependencies just because the viewer gained a new translation unit.
set(ATOK_DETAIL_VIEWER_TEST_SOURCES src/detail/detail_message.cpp src/detail/layer_shell_surface.cpp)
# Detail tests rely on assert() as their only check, so the default test
# options must keep assertions enabled in Release builds as well.
set(ATOK_DETAIL_TEST_COMPILE_OPTIONS -Wall -Wextra -Werror -UNDEBUG)
set(ATOK_DETAIL_TEST_COMPILE_OPTIONS_UNDEBUG -Wall -Wextra -Werror -UNDEBUG)
function(atok_add_detail_test target)
    cmake_parse_arguments(ARG
        "UNDEBUG;QRC;TESTING;NO_MODEL;NO_VIEWER_LIBS;VIEWER"
        ""
        "SOURCES;INCLUDES;DEFINITIONS"
        ${ARGN})
    set(sources ${ARG_SOURCES})
    if(NOT ARG_NO_MODEL)
        list(APPEND sources ${ATOK_DETAIL_TEST_SOURCES})
    endif()
    if(ARG_VIEWER)
        list(APPEND sources ${ATOK_DETAIL_VIEWER_TEST_SOURCES})
    endif()
    if(ARG_QRC AND ATOK_DETAIL_KWIN_PLACEMENT)
        list(APPEND sources src/detail/placement_script.qrc)
    endif()
    add_executable(${target} ${sources})
    if(ARG_INCLUDES)
        target_include_directories(${target} PRIVATE ${ARG_INCLUDES})
    endif()
    if(NOT ARG_NO_VIEWER_LIBS)
        target_link_libraries(${target} PRIVATE ${ATOK_DETAIL_VIEWER_LIBS})
    endif()
    if(ARG_DEFINITIONS)
        target_compile_definitions(${target} PRIVATE ${ARG_DEFINITIONS})
    endif()
    if(ARG_TESTING)
        target_compile_definitions(${target} PRIVATE ATOK_DETAIL_VIEWER_TESTING=1)
    endif()
    if(ARG_UNDEBUG)
        target_compile_options(${target} PRIVATE ${ATOK_DETAIL_TEST_COMPILE_OPTIONS_UNDEBUG})
    else()
        target_compile_options(${target} PRIVATE ${ATOK_DETAIL_TEST_COMPILE_OPTIONS})
    endif()
endfunction()

include(CTest)
if(BUILD_TESTING)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME native_worker_exit
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/test_native_worker_exit_red.py)
    set_tests_properties(native_worker_exit PROPERTIES TIMEOUT 30)
    add_test(NAME native_worker_reclaim
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/test_native_worker_reclaim_red.py)
    set_tests_properties(native_worker_reclaim PROPERTIES TIMEOUT 60)
    add_test(NAME native_aux_recovery_wiring
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/test_native_aux_recovery_red.py)
    atok_add_detail_test(test_detail_model
        SOURCES tests/unit/test_detail_model.cpp
        INCLUDES src/detail
        NO_VIEWER_LIBS)
    add_test(NAME detail_model COMMAND test_detail_model)
    atok_add_detail_test(test_detail_model_edges
        SOURCES tests/unit/test_detail_model_edges.cpp
        INCLUDES src/detail
        NO_VIEWER_LIBS)
    add_test(NAME detail_model_edges COMMAND test_detail_model_edges)
    atok_add_detail_test(test_detail_first_show_gate
        SOURCES tests/unit/test_detail_first_show_gate.cpp
        INCLUDES src/detail
        UNDEBUG NO_MODEL NO_VIEWER_LIBS)
    add_test(NAME detail_first_show_gate COMMAND test_detail_first_show_gate)
    atok_add_detail_test(test_detail_styles
        SOURCES tests/unit/test_detail_styles.cpp
        INCLUDES src/detail
        UNDEBUG NO_VIEWER_LIBS)
    add_test(NAME detail_styles COMMAND test_detail_styles)
    foreach(test_name IN ITEMS native_values sound)
        atok_add_detail_test(test_detail_${test_name}
            SOURCES tests/unit/test_detail_${test_name}.cpp
            INCLUDES src/detail
            UNDEBUG NO_VIEWER_LIBS)
        add_test(NAME detail_${test_name} COMMAND test_detail_${test_name})
    endforeach()
    add_executable(test_detail_protocol tests/fcitx5/test_detail_protocol.cpp src/fcitx5/protocol.cpp)
    target_include_directories(test_detail_protocol PRIVATE src/fcitx5)
    target_compile_options(test_detail_protocol PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME detail_protocol COMMAND test_detail_protocol)
    add_executable(test_detail_anchor_policy tests/fcitx5/test_detail_anchor_policy.cpp)
    target_include_directories(test_detail_anchor_policy PRIVATE src/fcitx5)
    target_compile_options(test_detail_anchor_policy PRIVATE -Wall -Wextra -Werror)
    add_test(NAME detail_anchor_policy COMMAND test_detail_anchor_policy)
    add_executable(test_conversion_key_policy tests/fcitx5/test_conversion_key_policy.cpp)
    target_include_directories(test_conversion_key_policy PRIVATE src/fcitx5)
    target_compile_options(test_conversion_key_policy PRIVATE -Wall -Wextra -Werror)
    add_test(NAME conversion_key_policy COMMAND test_conversion_key_policy)
    if(ATOK_DETAIL_KWIN_PLACEMENT)
        add_executable(test_detail_anchor_connection tests/fcitx5/test_detail_anchor_connection.cpp)
        target_link_libraries(test_detail_anchor_connection PRIVATE atok_wayland_detail_anchor)
        target_compile_options(test_detail_anchor_connection PRIVATE -Wall -Wextra -Werror)
        add_test(NAME detail_anchor_connection COMMAND test_detail_anchor_connection)
        set_tests_properties(detail_anchor_connection PROPERTIES TIMEOUT 5)
    endif()
    add_executable(test_electronic_protocol tests/fcitx5/test_electronic_protocol.cpp src/fcitx5/protocol.cpp)
    target_include_directories(test_electronic_protocol PRIVATE src/fcitx5)
    target_compile_options(test_electronic_protocol PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME electronic_protocol COMMAND test_electronic_protocol)
    add_executable(test_dictionary_resources_protocol tests/unit/test_dictionary_resources_protocol.cpp src/fcitx5/protocol.cpp)
    target_include_directories(test_dictionary_resources_protocol PRIVATE src/fcitx5)
    target_compile_options(test_dictionary_resources_protocol PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME dictionary_resources_protocol COMMAND test_dictionary_resources_protocol)
    add_executable(test_span_link_protocol tests/fcitx5/test_span_link_protocol.cpp src/fcitx5/protocol.cpp)
    target_include_directories(test_span_link_protocol PRIVATE src/fcitx5)
    target_compile_options(test_span_link_protocol PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME span_link_protocol COMMAND test_span_link_protocol)
    add_executable(test_span_audio_protocol tests/fcitx5/test_span_audio_protocol_red.cpp src/fcitx5/protocol.cpp)
    target_include_directories(test_span_audio_protocol PRIVATE src/fcitx5)
    target_compile_options(test_span_audio_protocol PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME span_audio_protocol COMMAND test_span_audio_protocol)
    add_executable(test_rawdic_data tests/unit/test_rawdic_data.c src/ipc/rawdic_data.c)
    target_include_directories(test_rawdic_data PRIVATE src/ipc)
    target_compile_options(test_rawdic_data PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME rawdic_data COMMAND test_rawdic_data)
    add_executable(test_span_link_anchor tests/unit/test_span_link_anchor_red.c
        src/worker/span_link_anchor.c)
    target_include_directories(test_span_link_anchor PRIVATE src/worker)
    target_compile_options(test_span_link_anchor PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME span_link_anchor COMMAND test_span_link_anchor)
    add_executable(test_span_link_wire tests/unit/test_span_link_wire_red.c
        src/ipc/span_link_wire.c src/ipc/wire.c)
    target_include_directories(test_span_link_wire PRIVATE
        "${ATOK_IIIMF_SOURCE_DIR}/include" src/ipc)
    target_compile_options(test_span_link_wire PRIVATE
        -Wall -Wextra -Werror -UNDEBUG ${ATOK_PREDICTION_M32})
    target_link_options(test_span_link_wire PRIVATE ${ATOK_PREDICTION_M32})
    add_test(NAME span_link_wire COMMAND test_span_link_wire)
    add_executable(test_span_link_anchor_differential
        tests/unit/test_span_link_anchor_differential.cpp
        src/worker/span_link_anchor.c src/detail/detail_model.cpp)
    target_include_directories(test_span_link_anchor_differential PRIVATE
        src/worker src/detail)
    target_compile_options(test_span_link_anchor_differential PRIVATE
        -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME span_link_anchor_differential
        COMMAND test_span_link_anchor_differential)
    add_executable(test_detail_navigation_parser tests/fcitx5/test_detail_navigation_parser.cpp)
    target_link_libraries(test_detail_navigation_parser PRIVATE Fcitx5::Core)
    target_compile_options(test_detail_navigation_parser PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME detail_navigation_parser COMMAND test_detail_navigation_parser)
    add_executable(test_insert_nonce tests/fcitx5/test_insert_nonce.cpp)
    target_compile_options(test_insert_nonce PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME insert_nonce COMMAND test_insert_nonce)
    add_executable(test_candidate_key_labels tests/fcitx5/test_candidate_key_labels.cpp)
    target_compile_options(test_candidate_key_labels PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME candidate_key_labels COMMAND test_candidate_key_labels)
    add_executable(test_home_release tests/fcitx5/test_home_release.cpp)
    target_compile_options(test_home_release PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME home_release COMMAND test_home_release)
    add_executable(test_detail_audio_bridge tests/fcitx5/test_detail_audio_bridge.cpp src/fcitx5/protocol.cpp)
    target_include_directories(test_detail_audio_bridge PRIVATE src/fcitx5)
    target_link_libraries(test_detail_audio_bridge PRIVATE Fcitx5::Core)
    target_compile_options(test_detail_audio_bridge PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME detail_audio_bridge COMMAND test_detail_audio_bridge)
    set_tests_properties(detail_audio_bridge PROPERTIES TIMEOUT 15)
    add_executable(test_detail_pidfd_unavailable tests/fcitx5/test_detail_pidfd_unavailable_red.cpp)
    target_link_libraries(test_detail_pidfd_unavailable PRIVATE Fcitx5::Core)
    target_compile_options(test_detail_pidfd_unavailable PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME detail_pidfd_unavailable COMMAND test_detail_pidfd_unavailable)
    add_executable(test_detail_pidfd_probe tests/fcitx5/test_detail_pidfd_probe_red.cpp)
    target_link_libraries(test_detail_pidfd_probe PRIVATE Fcitx5::Core)
    target_compile_options(test_detail_pidfd_probe PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME detail_pidfd_probe COMMAND test_detail_pidfd_probe)
    add_executable(test_detail_reap_red tests/fcitx5/test_detail_reap_red.cpp)
    target_link_libraries(test_detail_reap_red PRIVATE Fcitx5::Core)
    target_compile_options(test_detail_reap_red PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    foreach(detail_reap_mode normal term ignore abandon multiple)
        add_test(NAME detail_reap_${detail_reap_mode}
            COMMAND test_detail_reap_red ${detail_reap_mode})
    endforeach()
    add_executable(test_detail_reap_no_pidfd tests/fcitx5/test_detail_reap_red.cpp)
    target_link_libraries(test_detail_reap_no_pidfd PRIVATE Fcitx5::Core)
    target_compile_definitions(test_detail_reap_no_pidfd PRIVATE
        ATOK_DETAIL_TEST_PIDFD_PROBE_FAILURE)
    target_compile_options(test_detail_reap_no_pidfd PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME detail_reap_no_pidfd COMMAND test_detail_reap_no_pidfd unavailable)
    set_tests_properties(detail_reap_normal detail_reap_term detail_reap_ignore
        detail_reap_abandon detail_reap_multiple detail_reap_no_pidfd
        PROPERTIES TIMEOUT 10 SKIP_RETURN_CODE 77)
    # Compile the same policy test in both build modes: ordinary and the
    # diagnostic bundle's default-on detail/lifecycle traces.
    add_executable(test_trace_flags_normal tests/unit/test_trace_flags.cpp)
    target_include_directories(test_trace_flags_normal PRIVATE src/fcitx5)
    target_compile_options(test_trace_flags_normal PRIVATE -Wall -Wextra -Werror)
    add_test(NAME trace_flags_normal COMMAND test_trace_flags_normal)
    add_executable(test_trace_flags_diagnostic tests/unit/test_trace_flags.cpp)
    target_include_directories(test_trace_flags_diagnostic PRIVATE src/fcitx5)
    target_compile_definitions(test_trace_flags_diagnostic PRIVATE ATOK_FCITX_TRACE_DETAIL_DEFAULT=1)
    target_compile_options(test_trace_flags_diagnostic PRIVATE -Wall -Wextra -Werror)
    add_test(NAME trace_flags_diagnostic COMMAND test_trace_flags_diagnostic --diagnostic)
    if(ATOK_BUILD_DETAIL_VIEWER)
        atok_add_detail_test(test_detail_span_audio
            SOURCES tests/unit/test_detail_span_audio_red.cpp src/detail/detail_message.cpp
            INCLUDES src/detail
            UNDEBUG)
        add_test(NAME detail_span_audio COMMAND test_detail_span_audio)
        set_tests_properties(detail_span_audio PROPERTIES TIMEOUT 15)
        atok_add_detail_test(test_detail_tables
            SOURCES tests/unit/test_detail_tables.cpp
            INCLUDES src/detail
            UNDEBUG)
        add_test(NAME detail_tables COMMAND test_detail_tables)
        set_tests_properties(detail_tables PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
        atok_add_detail_test(test_detail_indent
            SOURCES tests/unit/test_detail_indent.cpp
            INCLUDES src/detail
            UNDEBUG)
        add_test(NAME detail_indent COMMAND test_detail_indent)
        set_tests_properties(detail_indent PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
        atok_add_detail_test(test_detail_markup_resources
            SOURCES tests/unit/test_detail_markup_resources.cpp
            INCLUDES src/detail
            DEFINITIONS ${ATOK_DETAIL_VIEWER_DEFINITIONS}
            UNDEBUG QRC VIEWER)
        add_test(NAME detail_markup_resources COMMAND test_detail_markup_resources)
        set_tests_properties(detail_markup_resources PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
        atok_add_detail_test(test_detail_native_layout
            SOURCES tests/unit/test_detail_native_layout.cpp
            INCLUDES src/detail src/fcitx5
            DEFINITIONS ${ATOK_DETAIL_VIEWER_DEFINITIONS}
            UNDEBUG QRC VIEWER)
        add_test(NAME detail_native_layout COMMAND test_detail_native_layout)
        set_tests_properties(detail_native_layout PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
        atok_add_detail_test(test_detail_kwic_copy
            SOURCES tests/unit/test_detail_kwic_copy.cpp
            INCLUDES src/detail src/fcitx5
            DEFINITIONS ${ATOK_DETAIL_VIEWER_DEFINITIONS}
            UNDEBUG QRC VIEWER)
        add_test(NAME detail_kwic_copy COMMAND test_detail_kwic_copy)
        set_tests_properties(detail_kwic_copy PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
        atok_add_detail_test(test_detail_copy_menu
            SOURCES tests/unit/test_detail_copy_menu.cpp
            INCLUDES src/detail src/fcitx5
            DEFINITIONS ${ATOK_DETAIL_VIEWER_DEFINITIONS}
            UNDEBUG QRC VIEWER)
        add_test(NAME detail_copy_menu COMMAND test_detail_copy_menu)
        set_tests_properties(detail_copy_menu PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
        atok_add_detail_test(test_detail_viewer
            SOURCES tests/unit/test_detail_viewer.cpp
            INCLUDES src/detail
            DEFINITIONS ${ATOK_DETAIL_VIEWER_DEFINITIONS})
        atok_add_detail_test(test_audio_player
            SOURCES tests/unit/test_audio_player.cpp
            INCLUDES src/detail
            UNDEBUG)
        add_test(NAME detail_audio_player COMMAND test_audio_player)
        set_tests_properties(detail_audio_player PROPERTIES TIMEOUT 15)
        atok_add_detail_test(test_audio_viewer
            SOURCES tests/unit/test_audio_viewer.cpp
            DEFINITIONS ${ATOK_DETAIL_VIEWER_DEFINITIONS}
            UNDEBUG QRC VIEWER)
        add_test(NAME detail_audio_viewer COMMAND test_audio_viewer)
        set_tests_properties(detail_audio_viewer PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
        add_test(NAME detail_viewer COMMAND test_detail_viewer)
        set_tests_properties(detail_viewer PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
        atok_add_detail_test(test_explain_viewer
            SOURCES tests/unit/test_explain_viewer.cpp
            INCLUDES src/detail src/fcitx5
            DEFINITIONS ${ATOK_DETAIL_VIEWER_DEFINITIONS}
            UNDEBUG VIEWER)
        add_test(NAME explain_viewer COMMAND test_explain_viewer)
        set_tests_properties(explain_viewer PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
        atok_add_detail_test(test_detail_select_fallback
            SOURCES tests/unit/test_detail_select_fallback.cpp
            INCLUDES src/detail src/fcitx5
            DEFINITIONS ${ATOK_DETAIL_VIEWER_DEFINITIONS}
            UNDEBUG VIEWER)
        add_test(NAME detail_select_fallback COMMAND test_detail_select_fallback)
        set_tests_properties(detail_select_fallback PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
        atok_add_detail_test(test_detail_viewer_acceptance
            SOURCES tests/unit/test_detail_viewer_acceptance.cpp
            INCLUDES src/detail
            DEFINITIONS ${ATOK_DETAIL_VIEWER_DEFINITIONS} VIEWER)
        add_test(NAME detail_viewer_acceptance COMMAND test_detail_viewer_acceptance)
        set_tests_properties(detail_viewer_acceptance PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
        atok_add_detail_test(test_detail_viewer_stream
            SOURCES tests/unit/test_detail_viewer_stream.cpp
            INCLUDES src/detail
            DEFINITIONS ${ATOK_DETAIL_VIEWER_DEFINITIONS} VIEWER)
        add_test(NAME detail_viewer_stream COMMAND test_detail_viewer_stream)
        set_tests_properties(detail_viewer_stream PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
        atok_add_detail_test(test_detail_viewer_integration
            SOURCES tests/unit/test_detail_viewer_integration.cpp
            INCLUDES src/detail
            DEFINITIONS ${ATOK_DETAIL_VIEWER_DEFINITIONS} VIEWER)
        add_test(NAME detail_viewer_integration COMMAND test_detail_viewer_integration)
        set_tests_properties(detail_viewer_integration PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
        atok_add_detail_test(test_detail_first_show_viewer
            SOURCES tests/unit/test_detail_first_show_viewer.cpp
            INCLUDES src/detail src/fcitx5
            DEFINITIONS ${ATOK_DETAIL_VIEWER_DEFINITIONS}
            TESTING QRC VIEWER)
        add_test(NAME detail_first_show_viewer COMMAND test_detail_first_show_viewer)
        set_tests_properties(detail_first_show_viewer PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
        atok_add_detail_test(test_detail_viewer_window
            SOURCES tests/unit/test_detail_viewer_window.cpp
            INCLUDES src/detail
            DEFINITIONS ${ATOK_DETAIL_VIEWER_DEFINITIONS} VIEWER)
        add_test(NAME detail_viewer_window COMMAND test_detail_viewer_window)
        set_tests_properties(detail_viewer_window PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
        atok_add_detail_test(test_detail_dictionary_tabs
            SOURCES tests/unit/test_detail_dictionary_tabs.cpp
            INCLUDES src/detail
            DEFINITIONS ${ATOK_DETAIL_VIEWER_DEFINITIONS} VIEWER)
        add_test(NAME detail_dictionary_tabs COMMAND test_detail_dictionary_tabs)
        set_tests_properties(detail_dictionary_tabs PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
        if(ATOK_DETAIL_LAYER_SHELL)
            atok_add_detail_test(test_detail_layer_shell_registry_remove
                SOURCES tests/unit/test_detail_layer_shell_registry_remove.cpp
                INCLUDES src/detail
                DEFINITIONS ${ATOK_DETAIL_VIEWER_DEFINITIONS})
            add_test(NAME detail_layer_shell_registry_remove
                COMMAND test_detail_layer_shell_registry_remove)
            atok_add_detail_test(test_detail_layer_surface_updates
                SOURCES tests/unit/test_detail_layer_surface_updates.cpp
                INCLUDES src/detail
                DEFINITIONS ${ATOK_DETAIL_VIEWER_DEFINITIONS} VIEWER)
            add_test(NAME detail_layer_surface_updates COMMAND test_detail_layer_surface_updates)
            set_tests_properties(detail_layer_surface_updates PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
            atok_add_detail_test(test_detail_viewer_layer_shell
                SOURCES tests/unit/test_detail_viewer_layer_shell.cpp
                INCLUDES src/detail src/fcitx5
                DEFINITIONS ${ATOK_DETAIL_VIEWER_DEFINITIONS} VIEWER)
            add_test(NAME detail_viewer_layer_shell COMMAND test_detail_viewer_layer_shell)
            set_tests_properties(detail_viewer_layer_shell PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
        endif()
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
        find_program(ATOK_DBUS_RUN_SESSION dbus-run-session)
        add_test(NAME detail_surface_contract
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/test_detail_surface_contract.py)
        if(ATOK_DETAIL_KWIN_PLACEMENT)
            add_test(NAME detail_controller_contract COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/test_detail_controller_contract.py)
            add_executable(test_detail_placement tests/unit/test_detail_placement.cpp)
            target_include_directories(test_detail_placement PRIVATE src/detail)
            target_link_libraries(test_detail_placement PRIVATE Qt6::Core)
            target_compile_options(test_detail_placement PRIVATE -Wall -Wextra -Werror -UNDEBUG)
            add_test(NAME detail_placement COMMAND test_detail_placement)
            add_executable(test_detail_placement_decision tests/unit/test_detail_placement_decision.cpp)
            target_link_libraries(test_detail_placement_decision PRIVATE atok_detail_placement Qt6::Core)
            target_compile_options(test_detail_placement_decision PRIVATE -Wall -Wextra -Werror -UNDEBUG)
            add_test(NAME detail_placement_decision COMMAND test_detail_placement_decision)
            add_executable(test_detail_placement_controller tests/unit/test_detail_placement_controller.cpp)
            target_link_libraries(test_detail_placement_controller PRIVATE atok_detail_placement Qt6::Core Qt6::DBus Qt6::Gui)
            target_compile_options(test_detail_placement_controller PRIVATE -Wall -Wextra -Werror -UNDEBUG)
            set_target_properties(test_detail_placement_controller PROPERTIES AUTOMOC ON)
            if(ATOK_DBUS_RUN_SESSION)
                add_test(NAME detail_placement_controller COMMAND ${ATOK_DBUS_RUN_SESSION} -- $<TARGET_FILE:test_detail_placement_controller>)
                set_tests_properties(detail_placement_controller PROPERTIES ENVIRONMENT "ATOK_DETAIL_TEST_PRIVATE_BUS=1" TIMEOUT 20)
            endif()
            add_executable(test_detail_placement_bus tests/unit/test_detail_placement_bus.cpp)
            target_link_libraries(test_detail_placement_bus PRIVATE atok_detail_placement Qt6::Core)
            target_compile_options(test_detail_placement_bus PRIVATE -Wall -Wextra -Werror -UNDEBUG)
            if(ATOK_DBUS_RUN_SESSION)
                add_test(NAME detail_placement_bus COMMAND ${ATOK_DBUS_RUN_SESSION} -- $<TARGET_FILE:test_detail_placement_bus>)
                set_tests_properties(detail_placement_bus PROPERTIES
                    ENVIRONMENT "ATOK_DETAIL_TEST_PRIVATE_BUS=1" TIMEOUT 20)
            endif()
            add_executable(test_detail_placement_script tests/unit/test_detail_placement_script.cpp src/detail/placement_script.qrc)
            target_include_directories(test_detail_placement_script PRIVATE src/detail)
            target_link_libraries(test_detail_placement_script PRIVATE atok_detail_placement Qt6::Core Qt6::DBus Qt6::Gui)
            target_compile_options(test_detail_placement_script PRIVATE -Wall -Wextra -Werror)
            set_target_properties(test_detail_placement_script PROPERTIES AUTOMOC ON)
            if(ATOK_DBUS_RUN_SESSION)
                add_test(NAME detail_placement_script COMMAND ${ATOK_DBUS_RUN_SESSION} -- $<TARGET_FILE:test_detail_placement_script>)
                set_tests_properties(detail_placement_script PROPERTIES ENVIRONMENT "ATOK_DETAIL_TEST_PRIVATE_BUS=1" TIMEOUT 15)
            endif()
            add_executable(test_detail_placement_driver tests/integration/detail_placement_driver.cpp)
            target_link_libraries(test_detail_placement_driver PRIVATE Qt6::Core Qt6::DBus)
            target_compile_options(test_detail_placement_driver PRIVATE -Wall -Wextra -Werror)
            atok_add_detail_test(test_detail_placement_viewer
                SOURCES tests/unit/test_detail_placement_viewer.cpp
                INCLUDES src/detail src/fcitx5
                DEFINITIONS ${ATOK_DETAIL_VIEWER_DEFINITIONS} VIEWER)
            add_test(NAME detail_placement_viewer COMMAND test_detail_placement_viewer)
            set_tests_properties(detail_placement_viewer PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
            atok_add_detail_test(test_detail_visible_placement_viewer
                SOURCES tests/unit/test_detail_visible_placement_viewer.cpp
                INCLUDES src/detail src/fcitx5
                DEFINITIONS ${ATOK_DETAIL_VIEWER_DEFINITIONS}
                TESTING QRC VIEWER)
            add_test(NAME detail_visible_placement_viewer COMMAND test_detail_visible_placement_viewer)
            set_tests_properties(detail_visible_placement_viewer PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
            atok_add_detail_test(test_detail_viewer_pane
                SOURCES tests/unit/test_detail_viewer_pane.cpp
                INCLUDES src/detail src/fcitx5
                DEFINITIONS ${ATOK_DETAIL_VIEWER_DEFINITIONS}
                TESTING QRC UNDEBUG VIEWER)
            if(ATOK_DBUS_RUN_SESSION)
                add_test(NAME detail_viewer_pane COMMAND ${ATOK_DBUS_RUN_SESSION} -- $<TARGET_FILE:test_detail_viewer_pane>)
                set_tests_properties(detail_viewer_pane PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
            endif()
        endif()
    endif()
    add_executable(test_native_store_port tests/unit/test_native_store_port.c src/host/native_store.c)
    target_include_directories(test_native_store_port PRIVATE src/host)
    target_compile_options(test_native_store_port PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME native_store_port COMMAND test_native_store_port)
    # Host adapter byway/prediction test. The IIIMF headers are an external
    # product asset that must never be copied into the repository, so the
    # target builds only when a source tree is provided. -m32 matches the
    # worker ABI; without multilib (fcitx5 dev container) it falls back to
    # the host architecture, which is sufficient for adapter unit tests.
    if(ATOK_IIIMF_SOURCE_DIR)
        include(CheckCSourceCompiles)
        # The default try_compile target is an executable, so this probes a
        # full -m32 compile AND link; the worker ABI needs both (multilib).
        set(CMAKE_REQUIRED_FLAGS "-m32")
        check_c_source_compiles("int main(void){return 0;}" ATOK_HOST_M32_SUPPORT)
        unset(CMAKE_REQUIRED_FLAGS)
        if(ATOK_HOST_M32_SUPPORT)
            set(ATOK_PREDICTION_M32 -m32)
        endif()
        add_executable(test_prediction_adapter tests/unit/test_prediction_adapter.c src/host/atok_adapter.c)
        target_include_directories(test_prediction_adapter PRIVATE "${ATOK_IIIMF_SOURCE_DIR}/include" src/host)
        target_compile_options(test_prediction_adapter PRIVATE -Wall -Wextra -Werror -UNDEBUG ${ATOK_PREDICTION_M32})
        if(ATOK_PREDICTION_M32)
            target_link_options(test_prediction_adapter PRIVATE ${ATOK_PREDICTION_M32})
        endif()
        add_test(NAME prediction_adapter COMMAND test_prediction_adapter)
        add_executable(test_window_actions_adapter tests/unit/test_window_actions_adapter.c src/host/atok_adapter.c)
        target_include_directories(test_window_actions_adapter PRIVATE "${ATOK_IIIMF_SOURCE_DIR}/include" src/host)
        target_compile_options(test_window_actions_adapter PRIVATE -Wall -Wextra -Werror -UNDEBUG ${ATOK_PREDICTION_M32})
        if(ATOK_PREDICTION_M32)
            target_link_options(test_window_actions_adapter PRIVATE ${ATOK_PREDICTION_M32})
        endif()
        add_test(NAME window_actions_adapter COMMAND test_window_actions_adapter)
        add_executable(test_type26_resource_host tests/unit/test_type26_resource_host.c
            src/host/atok_adapter.c src/ipc/rawdic_data.c src/ipc/wire.c src/ipc/dicset_profile.c)
        target_include_directories(test_type26_resource_host PRIVATE
            "${ATOK_IIIMF_SOURCE_DIR}/include" src/host src/worker src/ipc)
        target_compile_options(test_type26_resource_host PRIVATE
            -Wall -Wextra -Werror -UNDEBUG -ffunction-sections -fdata-sections ${ATOK_PREDICTION_M32})
        target_link_options(test_type26_resource_host PRIVATE
            -Wl,--gc-sections ${ATOK_PREDICTION_M32})
        add_test(NAME type26_resource_host_boundary COMMAND test_type26_resource_host)
        set_tests_properties(type26_resource_host_boundary PROPERTIES TIMEOUT 15)
        add_executable(test_correction_capture_contract
            tests/unit/test_correction_capture_contract.c
            src/host/le_host.c src/host/atok_adapter.c)
        target_include_directories(test_correction_capture_contract PRIVATE
            "${ATOK_IIIMF_SOURCE_DIR}/include" src/host src/worker)
        target_compile_options(test_correction_capture_contract PRIVATE
            -Wall -Wextra -Werror -UNDEBUG -ffunction-sections -fdata-sections ${ATOK_PREDICTION_M32})
        target_link_options(test_correction_capture_contract PRIVATE
            -Wl,--gc-sections ${ATOK_PREDICTION_M32})
        add_test(NAME correction_capture_contract COMMAND test_correction_capture_contract)
        add_executable(test_span_link_host_contract
            tests/unit/test_span_link_host_contract_red.c
            src/host/le_host.c src/host/atok_adapter.c src/worker/span_link_anchor.c)
        target_include_directories(test_span_link_host_contract PRIVATE
            "${ATOK_IIIMF_SOURCE_DIR}/include" src/host src/worker)
        target_compile_options(test_span_link_host_contract PRIVATE
            -Wall -Wextra -Werror -UNDEBUG -ffunction-sections -fdata-sections ${ATOK_PREDICTION_M32})
        target_link_options(test_span_link_host_contract PRIVATE
            -Wl,--gc-sections ${ATOK_PREDICTION_M32})
        target_link_libraries(test_span_link_host_contract PRIVATE ${CMAKE_DL_LIBS})
        add_test(NAME span_link_host_contract COMMAND test_span_link_host_contract)
        add_executable(test_span_link_provenance
            tests/unit/test_span_link_provenance_red.c src/host/atok_adapter.c
            src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/wire.c
            src/ipc/kana_save_policy.c src/ipc/native_save_policy.c
            src/ipc/kana_baseline.c src/worker/span_link_anchor.c)
        target_include_directories(test_span_link_provenance PRIVATE
            "${ATOK_IIIMF_SOURCE_DIR}/include" src/host src/ipc src/worker)
        target_compile_options(test_span_link_provenance PRIVATE
            -Wall -Wextra -Werror -UNDEBUG ${ATOK_PREDICTION_M32})
        target_link_options(test_span_link_provenance PRIVATE ${ATOK_PREDICTION_M32})
        target_link_libraries(test_span_link_provenance PRIVATE ${CMAKE_DL_LIBS})
        add_test(NAME span_link_provenance COMMAND test_span_link_provenance)
        add_executable(test_span_link_host
            tests/unit/test_span_link_host.c src/host/atok_adapter.c
            src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/wire.c
            src/ipc/kana_save_policy.c src/ipc/native_save_policy.c
            src/ipc/kana_baseline.c src/worker/span_link_anchor.c)
        target_include_directories(test_span_link_host PRIVATE
            "${ATOK_IIIMF_SOURCE_DIR}/include" src/host src/ipc src/worker)
        target_compile_options(test_span_link_host PRIVATE
            -Wall -Wextra -Werror -UNDEBUG -ffunction-sections -fdata-sections ${ATOK_PREDICTION_M32})
        target_link_options(test_span_link_host PRIVATE
            -Wl,--gc-sections ${ATOK_PREDICTION_M32})
        target_link_libraries(test_span_link_host PRIVATE ${CMAKE_DL_LIBS})
        add_test(NAME span_link_host COMMAND test_span_link_host)
        add_executable(test_span_link_restore_r3
            tests/unit/test_span_link_restore_r3_red.c src/host/atok_adapter.c
            src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/wire.c
            src/ipc/kana_save_policy.c src/ipc/native_save_policy.c
            src/ipc/kana_baseline.c src/worker/span_link_anchor.c)
        target_include_directories(test_span_link_restore_r3 PRIVATE
            "${ATOK_IIIMF_SOURCE_DIR}/include" src/host src/ipc src/worker)
        target_compile_options(test_span_link_restore_r3 PRIVATE
            -Wall -Wextra -Werror -UNDEBUG -ffunction-sections -fdata-sections ${ATOK_PREDICTION_M32})
        target_link_options(test_span_link_restore_r3 PRIVATE
            -Wl,--gc-sections ${ATOK_PREDICTION_M32})
        target_link_libraries(test_span_link_restore_r3 PRIVATE ${CMAKE_DL_LIBS})
        add_test(NAME span_link_restore_r3 COMMAND test_span_link_restore_r3)
        add_executable(test_span_link_lease
            tests/unit/test_span_link_lease_red.c src/host/atok_adapter.c
            src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/wire.c
            src/ipc/kana_save_policy.c src/ipc/native_save_policy.c
            src/ipc/kana_baseline.c src/worker/span_link_anchor.c)
        target_include_directories(test_span_link_lease PRIVATE
            "${ATOK_IIIMF_SOURCE_DIR}/include" src/host src/ipc src/worker)
        target_compile_options(test_span_link_lease PRIVATE
            -Wall -Wextra -Werror -UNDEBUG -ffunction-sections -fdata-sections ${ATOK_PREDICTION_M32})
        target_link_options(test_span_link_lease PRIVATE
            -Wl,--gc-sections ${ATOK_PREDICTION_M32})
        target_link_libraries(test_span_link_lease PRIVATE ${CMAKE_DL_LIBS})
        add_test(NAME span_link_lease COMMAND test_span_link_lease)
        add_executable(test_span_link_chain
            tests/unit/test_span_link_chain_red.c src/host/atok_adapter.c
            src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/wire.c
            src/ipc/kana_save_policy.c src/ipc/native_save_policy.c
            src/ipc/kana_baseline.c src/worker/span_link_anchor.c)
        target_include_directories(test_span_link_chain PRIVATE
            "${ATOK_IIIMF_SOURCE_DIR}/include" src/host src/ipc src/worker)
        target_compile_options(test_span_link_chain PRIVATE
            -Wall -Wextra -Werror -UNDEBUG -ffunction-sections -fdata-sections ${ATOK_PREDICTION_M32})
        target_link_options(test_span_link_chain PRIVATE
            -Wl,--gc-sections ${ATOK_PREDICTION_M32})
        target_link_libraries(test_span_link_chain PRIVATE ${CMAKE_DL_LIBS})
        add_test(NAME span_link_chain COMMAND test_span_link_chain)
        add_executable(test_type26_schema2_tx
            tests/unit/test_type26_schema2_tx.c
            src/worker/worker_dictionary.c src/host/atok_adapter.c)
        target_include_directories(test_type26_schema2_tx PRIVATE
            "${ATOK_IIIMF_SOURCE_DIR}/include" src/host src/worker src/ipc)
        target_compile_definitions(test_type26_schema2_tx PRIVATE WORKER_DICTIONARY_TESTING)
        target_compile_options(test_type26_schema2_tx PRIVATE
            -Wall -Wextra -Werror -UNDEBUG -ffunction-sections -fdata-sections ${ATOK_PREDICTION_M32})
        target_link_options(test_type26_schema2_tx PRIVATE
            -Wl,--gc-sections ${ATOK_PREDICTION_M32})
        foreach(type26_tx_mode order empty-prefix empty-prefix-becomes-nonempty empty-prefix-input-change rotate identity-gap identity-partial dup-path
                select-fail restore-fail input-drift body-alias output-seen
                invalid-body owned-result schema2-wire schema2-bad-id
                schema2-duplicate-id schema2-empty-name schema2-empty-body
                schema2-invalid-utf16 schema2-resource-state schema2-path
                schema2-duplicate-path
                schema2-empty-title schema2-title-limit schema2-entry-limit
                schema2-selected-index schema2-capacity render-schema1 single-cached unset-rotate
                missing-profile missing-utf8 restore-priority heading-drift
                output-restore-fail detail-only request-flags profile-read-fail)
            string(REPLACE "-" "_" type26_tx_test_name "${type26_tx_mode}")
            add_test(NAME type26_schema2_tx_${type26_tx_test_name}
                COMMAND test_type26_schema2_tx ${type26_tx_mode})
        endforeach()
        add_executable(test_type26_schema2_tx_host
            tests/unit/test_type26_schema2_tx_host.c src/worker/worker_dictionary.c
            src/host/atok_adapter.c src/host/electronic_title.c src/ipc/aux_wire.c
            src/ipc/kana_save_policy.c src/ipc/native_save_policy.c
            src/ipc/kana_baseline.c src/ipc/span_link_wire.c
            src/worker/span_link_anchor.c)
        target_include_directories(test_type26_schema2_tx_host PRIVATE
            "${ATOK_IIIMF_SOURCE_DIR}/include" src/host src/worker src/ipc)
        target_compile_definitions(test_type26_schema2_tx_host PRIVATE WORKER_DICTIONARY_TESTING)
        target_compile_options(test_type26_schema2_tx_host PRIVATE
            -Wall -Wextra -Werror -UNDEBUG -ffunction-sections -fdata-sections ${ATOK_PREDICTION_M32})
        target_link_options(test_type26_schema2_tx_host PRIVATE
            -Wl,--gc-sections ${ATOK_PREDICTION_M32})
        target_link_libraries(test_type26_schema2_tx_host PRIVATE ${CMAKE_DL_LIBS})
        foreach(type26_host_mode h-order h-empty-prefix h-empty-prefix-output-sticky h-empty-prefix-becomes-nonempty h-empty-prefix-input-change h-duplicate-path h-rotate-during-select h-rotate-prefix-republish h-select-bad-body h-input-mutate h-input-safe-restore-refused h-output-raw h-output-commit h-output-input-mutate dispatch-schema2 dispatch-schema2-input-drift dispatch-schema2-unknown-no-notice dispatch-schema2-select-failed-key)
            string(REPLACE "-" "_" type26_host_test_name "${type26_host_mode}")
            add_test(NAME type26_schema2_tx_host_${type26_host_test_name}
                COMMAND test_type26_schema2_tx_host ${type26_host_mode})
        endforeach()
        add_executable(test_type26_schema2_audio
            tests/unit/test_type26_schema2_audio_red.c
            src/worker/worker_dictionary.c src/host/atok_adapter.c
            src/host/electronic_title.c src/ipc/aux_wire.c
            src/ipc/kana_save_policy.c src/ipc/native_save_policy.c
            src/ipc/kana_baseline.c src/ipc/span_link_wire.c
            src/worker/span_link_anchor.c)
        target_include_directories(test_type26_schema2_audio PRIVATE
            "${ATOK_IIIMF_SOURCE_DIR}/include" src/host src/worker src/ipc)
        target_compile_definitions(test_type26_schema2_audio PRIVATE
            WORKER_DICTIONARY_TESTING)
        target_compile_options(test_type26_schema2_audio PRIVATE
            -Wall -Wextra -Werror -UNDEBUG -ffunction-sections -fdata-sections
            ${ATOK_PREDICTION_M32})
        target_link_options(test_type26_schema2_audio PRIVATE
            -Wl,--gc-sections ${ATOK_PREDICTION_M32})
        target_link_libraries(test_type26_schema2_audio PRIVATE ${CMAKE_DL_LIBS})
        foreach(type26_audio_mode
                selfcheck-rawdic dispatch-schema2 dispatch-schema2-input-drift
                dispatch-schema2-unknown-no-notice dispatch-schema2-select-failed-key
                dispatch-schema2-resources dispatch-schema2-publish-success
                dispatch-schema2-publish-fail-after-114
                dispatch-schema2-publish-grant-consumed
                dispatch-schema2-publish-capture-drift
                dispatch-schema2-publish-render-failed
                dispatch-schema2-publish-audio-failed
                dispatch-schema2-publish-select-failed
                dispatch-schema2-publish-input-drift
                dispatch-schema2-publish-output-seen
                dispatch-schema2-publish-replaces-old-root
                 dispatch-schema2-publish-empty-prefix
                 dispatch-span-link-one-hop dispatch-span-link-resources
                 dispatch-span-link-restore-failed
                 dispatch-span-link-published-map dispatch-span-link-nonroot
                 dispatch-span-link-nonroot-resources
                 dispatch-span-link-nonroot-audio-fail
                 dispatch-span-link-empty-name
                 dispatch-span-link-empty-name-fail
                 dispatch-span-link-nonroot-restore-failure
                 dispatch-type22-id-gap dispatch-type22-middle-skip
                 dispatch-span-link-nonroot-resource-output
                 dispatch-span-link-nonroot-ordered
                 dispatch-span-link-resource-input-drift
                 dispatch-span-link-resource-output
                 dispatch-span-link-lease-reuse
                 dispatch-span-link-chain-two
                 dispatch-span-link-chain-mid-fail
                 dispatch-span-link-chain-depth
                 dispatch-span-link-chain-output-mid
                 span-link-stage-audio span-link-send-staged-audio
                dispatch-schema2-audio-fail
                dispatch-schema2-audio-partial dispatch-schema2-audio-same-key
                dispatch-schema2-images-eight dispatch-schema2-images-limit-split
                dispatch-schema2-image-sound-real-image
                dispatch-schema2-image-sound-real-image-limit-split
                dispatch-schema2-entry-budgets dispatch-schema2-base-missing
                dispatch-schema2-shared-budget dispatch-schema2-resource-input-drift
                dispatch-schema2-resource-output dispatch-schema2-image-format-zero
                dispatch-schema2-image-empty dispatch-schema2-image-audio-format
                dispatch-schema2-image-sound-collision renderer-regressions
                renderer-utf16be
                render-over-8m send-audio-declaration-mismatch send-audio-over-8m
                h-order h-duplicate-path h-rotate-during-select
                h-rotate-prefix-republish h-select-bad-body h-input-mutate
                h-input-safe-restore-refused h-output-raw h-output-commit
                h-output-input-mutate)
            string(REPLACE "-" "_" type26_audio_test_name "${type26_audio_mode}")
            add_test(NAME type26_schema2_audio_${type26_audio_test_name}
                COMMAND test_type26_schema2_audio ${type26_audio_mode})
            set_tests_properties(type26_schema2_audio_${type26_audio_test_name}
                PROPERTIES TIMEOUT 20)
        endforeach()
        foreach(span_diag_name publish restore_failed audio_failed nonroot_output chain_output
                restored_output name_failed)
            if(span_diag_name STREQUAL "publish")
                set(span_diag_mode dispatch-schema2-publish-success)
                set(span_diag_expected
                    "ATOK_SPAN_DIAG event=q26 reason=root_published"
                    "ATOK_SPAN_DIAG event=q26 reason=link_root_ready")
            elseif(span_diag_name STREQUAL "restore_failed")
                set(span_diag_mode dispatch-span-link-restore-failed)
                set(span_diag_expected "ATOK_SPAN_DIAG event=q27 reason=restore_failed")
            elseif(span_diag_name STREQUAL "audio_failed")
                set(span_diag_mode dispatch-span-link-nonroot-audio-fail)
                set(span_diag_expected "ATOK_SPAN_DIAG event=q27 reason=audio_send_failed")
            elseif(span_diag_name STREQUAL "nonroot_output")
                set(span_diag_mode dispatch-span-link-nonroot-resource-output)
                set(span_diag_expected "ATOK_SPAN_DIAG event=q27 reason=unexpected_output_before_restore")
            elseif(span_diag_name STREQUAL "restored_output")
                set(span_diag_mode dispatch-span-link-resource-output)
                set(span_diag_expected "ATOK_SPAN_DIAG event=q27 reason=unexpected_output_after_restore")
            elseif(span_diag_name STREQUAL "name_failed")
                set(span_diag_mode dispatch-span-link-empty-name-fail)
                set(span_diag_expected "ATOK_SPAN_DIAG event=q27 reason=name")
            else()
                set(span_diag_mode dispatch-span-link-chain-output-mid)
                set(span_diag_expected "ATOK_SPAN_DIAG event=q27 reason=unexpected_output_before_restore")
            endif()
            add_test(NAME span_diag_runtime_${span_diag_name}
                COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/test_span_diagnostics_runtime.sh"
                    "$<TARGET_FILE:test_type26_schema2_audio>"
                    "${span_diag_mode}" ${span_diag_expected})
        endforeach()
        add_executable(test_type26_schema2_audio_missing_span_capture
            tests/unit/test_type26_schema2_audio_red.c
            src/worker/worker_dictionary.c src/host/atok_adapter.c
            src/host/electronic_title.c src/ipc/aux_wire.c
            src/ipc/kana_save_policy.c src/ipc/native_save_policy.c
            src/ipc/kana_baseline.c src/ipc/span_link_wire.c
            src/worker/span_link_anchor.c)
        target_include_directories(test_type26_schema2_audio_missing_span_capture PRIVATE
            "${ATOK_IIIMF_SOURCE_DIR}/include" src/host src/worker src/ipc)
        target_compile_definitions(test_type26_schema2_audio_missing_span_capture PRIVATE
            TEST_MISSING_SPAN_CAPTURE WORKER_DICTIONARY_TESTING)
        target_compile_options(test_type26_schema2_audio_missing_span_capture PRIVATE
            -Wall -Wextra -Werror -UNDEBUG -ffunction-sections -fdata-sections
            ${ATOK_PREDICTION_M32})
        target_link_options(test_type26_schema2_audio_missing_span_capture PRIVATE
            -Wl,--gc-sections ${ATOK_PREDICTION_M32})
        target_link_libraries(test_type26_schema2_audio_missing_span_capture PRIVATE ${CMAKE_DL_LIBS})
        add_test(NAME type26_schema2_audio_dispatch_missing_span_capture
            COMMAND test_type26_schema2_audio_missing_span_capture dispatch-missing-span-capture)
        set_tests_properties(type26_schema2_audio_dispatch_missing_span_capture
            PROPERTIES TIMEOUT 20)
        add_executable(test_type26_schema2_audio_missing_ordered_restore
            tests/unit/test_type26_schema2_audio_red.c
            src/worker/worker_dictionary.c src/host/atok_adapter.c
            src/host/electronic_title.c src/ipc/aux_wire.c
            src/ipc/kana_save_policy.c src/ipc/native_save_policy.c
            src/ipc/kana_baseline.c src/ipc/span_link_wire.c
            src/worker/span_link_anchor.c)
        target_include_directories(test_type26_schema2_audio_missing_ordered_restore PRIVATE
            "${ATOK_IIIMF_SOURCE_DIR}/include" src/host src/worker src/ipc)
        target_compile_definitions(test_type26_schema2_audio_missing_ordered_restore PRIVATE
            TEST_MISSING_ORDERED_RESTORE WORKER_DICTIONARY_TESTING)
        target_compile_options(test_type26_schema2_audio_missing_ordered_restore PRIVATE
            -Wall -Wextra -Werror -UNDEBUG -ffunction-sections -fdata-sections
            ${ATOK_PREDICTION_M32})
        target_link_options(test_type26_schema2_audio_missing_ordered_restore PRIVATE
            -Wl,--gc-sections ${ATOK_PREDICTION_M32})
        target_link_libraries(test_type26_schema2_audio_missing_ordered_restore PRIVATE ${CMAKE_DL_LIBS})
        add_test(NAME type26_schema2_audio_dispatch_missing_ordered_restore
            COMMAND test_type26_schema2_audio_missing_ordered_restore dispatch-missing-ordered-restore)
        set_tests_properties(type26_schema2_audio_dispatch_missing_ordered_restore
            PROPERTIES TIMEOUT 20)
        add_executable(test_type26_schema2_audio_missing_search_next
            tests/unit/test_type26_schema2_audio_red.c
            src/worker/worker_dictionary.c src/host/atok_adapter.c
            src/host/electronic_title.c src/ipc/aux_wire.c
            src/ipc/kana_save_policy.c src/ipc/native_save_policy.c
            src/ipc/kana_baseline.c src/ipc/span_link_wire.c
            src/worker/span_link_anchor.c)
        target_include_directories(test_type26_schema2_audio_missing_search_next PRIVATE
            "${ATOK_IIIMF_SOURCE_DIR}/include" src/host src/worker src/ipc)
        target_compile_definitions(test_type26_schema2_audio_missing_search_next PRIVATE
            TEST_MISSING_SEARCH_NEXT WORKER_DICTIONARY_TESTING)
        target_compile_options(test_type26_schema2_audio_missing_search_next PRIVATE
            -Wall -Wextra -Werror -UNDEBUG -ffunction-sections -fdata-sections
            ${ATOK_PREDICTION_M32})
        target_link_options(test_type26_schema2_audio_missing_search_next PRIVATE
            -Wl,--gc-sections ${ATOK_PREDICTION_M32})
        target_link_libraries(test_type26_schema2_audio_missing_search_next PRIVATE ${CMAKE_DL_LIBS})
        add_test(NAME type26_schema2_audio_dispatch_missing_search_next
            COMMAND test_type26_schema2_audio_missing_search_next dispatch-missing-search-next)
        set_tests_properties(type26_schema2_audio_dispatch_missing_search_next
            PROPERTIES TIMEOUT 20)
        add_executable(test_host_republish_probe
            tests/unit/test_host_republish_probe.c src/host/atok_adapter.c
            src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/wire.c
            src/ipc/kana_save_policy.c src/ipc/native_save_policy.c
            src/ipc/kana_baseline.c src/worker/span_link_anchor.c)
        target_include_directories(test_host_republish_probe PRIVATE
            "${ATOK_IIIMF_SOURCE_DIR}/include" src/host src/ipc src/worker)
        target_compile_options(test_host_republish_probe PRIVATE
            -Wall -Wextra -Werror -UNDEBUG -ffunction-sections -fdata-sections ${ATOK_PREDICTION_M32})
        target_link_options(test_host_republish_probe PRIVATE
            -Wl,--gc-sections ${ATOK_PREDICTION_M32})
        target_link_libraries(test_host_republish_probe PRIVATE ${CMAKE_DL_LIBS})
        add_test(NAME host_republish_probe COMMAND test_host_republish_probe)
    endif()
    add_executable(test_native_save_policy tests/unit/test_native_save_policy.c src/ipc/native_save_policy.c)
    target_include_directories(test_native_save_policy PRIVATE src/ipc)
    target_compile_options(test_native_save_policy PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME native_save_policy COMMAND test_native_save_policy)
    add_executable(test_kana_baseline tests/unit/test_kana_baseline.c src/ipc/kana_baseline.c)
    target_include_directories(test_kana_baseline PRIVATE src/ipc)
    target_compile_options(test_kana_baseline PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME kana_baseline COMMAND test_kana_baseline)
    add_executable(test_kana_mode_only tests/unit/test_kana_mode_only.c src/ipc/kana_baseline.c)
    target_include_directories(test_kana_mode_only PRIVATE src/ipc)
    target_compile_options(test_kana_mode_only PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME kana_mode_only COMMAND test_kana_mode_only)
    add_executable(test_kana_save_policy tests/unit/test_kana_save_policy.c src/ipc/kana_save_policy.c)
    target_include_directories(test_kana_save_policy PRIVATE src/ipc)
    target_compile_options(test_kana_save_policy PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME kana_save_policy COMMAND test_kana_save_policy)
    add_executable(test_dicset_profile tests/unit/test_dicset_profile.c src/ipc/dicset_profile.c)
    target_include_directories(test_dicset_profile PRIVATE src/ipc)
    target_compile_options(test_dicset_profile PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME dicset_profile COMMAND test_dicset_profile)
    atok_add_engine_test(test_fcitx_ipc
        EXTRA_SOURCES tests/fcitx5/test_client.cpp
        DEFINITIONS
            ${ATOK_ENGINE_TEST_DEFINITIONS}
            ATOK_DEFAULT_DETAIL_VIEWER="${CMAKE_INSTALL_FULL_LIBDIR}/atokx3/atok-detail-viewer"
            ATOK_DEFAULT_HELP_OPENER="/tmp/opencode/atokx3-help-opener")
    add_test(NAME fcitx_ipc COMMAND test_fcitx_ipc)
    add_test(NAME fcitx_lifecycle_queue_reservation COMMAND test_fcitx_ipc --lifecycle-queue-reservation)
    add_test(NAME fcitx_lifecycle_queue_overflow COMMAND test_fcitx_ipc --lifecycle-queue-overflow)
    add_test(NAME fcitx_lifecycle_decision_reentry COMMAND test_fcitx_ipc --lifecycle-decision-reentry)
    foreach(lifecycle reset deactivate destroy)
        add_test(NAME fcitx_engine_lifecycle_pressure_${lifecycle}
                 COMMAND test_fcitx_ipc --engine-lifecycle-pressure ${lifecycle})
        set_tests_properties(fcitx_engine_lifecycle_pressure_${lifecycle} PROPERTIES TIMEOUT 15)
    endforeach()
    foreach(readback reactivate-character reactivate-mode-cycles mode-reply-character save)
        add_test(NAME fcitx_engine_readback_pressure_${readback}
                 COMMAND test_fcitx_ipc --engine-readback-pressure ${readback})
        set_tests_properties(fcitx_engine_readback_pressure_${readback} PROPERTIES TIMEOUT 20)
    endforeach()
    add_test(NAME fcitx_frontend_replay_fifo COMMAND test_fcitx_ipc --frontend-replay-fifo)
    set_tests_properties(fcitx_frontend_replay_fifo PROPERTIES TIMEOUT 15)
    add_test(NAME reset_two_escapes COMMAND test_fcitx_ipc --reset-two-escapes)
    add_test(NAME reset_three_escapes COMMAND test_fcitx_ipc --reset-three-escapes)
    atok_add_engine_test(test_worker_retry
        EXTRA_SOURCES tests/fcitx5/test_worker_retry.cpp
        DEFINITIONS
            ${ATOK_ENGINE_TEST_DEFINITIONS}
            ATOK_DEFAULT_DETAIL_VIEWER="${CMAKE_INSTALL_FULL_LIBDIR}/atokx3/atok-detail-viewer"
            ATOK_DEFAULT_HELP_OPENER="/tmp/opencode/atokx3-help-opener")
    add_test(NAME worker_retry COMMAND test_worker_retry)
    set_tests_properties(worker_retry PROPERTIES TIMEOUT 15)
    atok_add_engine_test(test_destroy_composition
        EXTRA_SOURCES tests/fcitx5/test_destroy_composition_red.cpp
        DEFINITIONS
            ${ATOK_ENGINE_TEST_DEFINITIONS}
            ATOK_DEFAULT_DETAIL_VIEWER="${CMAKE_INSTALL_FULL_LIBDIR}/atokx3/atok-detail-viewer"
            ATOK_DEFAULT_HELP_OPENER="/tmp/opencode/atokx3-help-opener")
    add_test(NAME destroy_composition COMMAND test_destroy_composition)
    add_test(NAME destroy_composition_active_candidate_policy
        COMMAND test_destroy_composition --active-destroy)
    set_tests_properties(destroy_composition destroy_composition_active_candidate_policy
        PROPERTIES TIMEOUT 15)
    foreach(character_type IN ITEMS hiragana wide-kana half-kana wide-alpha half-alpha)
        foreach(character_mode IN ITEMS kana roman)
            add_test(NAME fcitx_character_type_${character_type}_${character_mode}
                COMMAND test_fcitx_ipc --character-type ${character_type} ${character_mode})
        endforeach()
    endforeach()
    foreach(character_type IN ITEMS unknown missing wrong-token failed)
        add_test(NAME fcitx_character_type_invalid_${character_type}
            COMMAND test_fcitx_ipc --character-type ${character_type} kana)
    endforeach()
    add_test(NAME fcitx_character_type_truncated COMMAND test_fcitx_ipc --character-type truncated kana)
    add_test(NAME fcitx_character_type_wide-alpha-no-code COMMAND test_fcitx_ipc --character-type wide-alpha-no-code kana)
    add_test(NAME fcitx_character_type_focus-cancel COMMAND test_fcitx_ipc --character-type focus-cancel kana)
    add_test(NAME fcitx_character_type_save COMMAND test_fcitx_ipc --character-type-save)
    add_test(NAME fcitx_conversion_policy_config COMMAND test_fcitx_ipc --conversion-policy-config)
    foreach(conversion_trigger_mode IN ITEMS idle-cycle compose-henkan compose-muhenkan pending-compose pending-clear pending-order idle-remapped idle-unassigned idle-unassigned-shift pending-cancel pending-unassigned mode-deferred pending-off-following pending-refocus native-prefix-barrier)
        add_test(NAME fcitx_conversion_trigger_${conversion_trigger_mode} COMMAND test_fcitx_ipc --conversion-trigger ${conversion_trigger_mode})
        set_tests_properties(fcitx_conversion_trigger_${conversion_trigger_mode} PROPERTIES TIMEOUT 15)
    endforeach()
    foreach(conversion_policy_mode IN ITEMS
            policy-1-empty-muhenkan policy-1-empty-henkan
            policy-1-compose-muhenkan policy-1-compose-henkan
            policy-2-empty-muhenkan policy-2-empty-henkan
            policy-2-compose-muhenkan policy-2-compose-henkan
            policy-3-empty-muhenkan policy-3-empty-henkan
            policy-3-compose-muhenkan policy-3-compose-henkan
            policy-3-compose-repeat-muhenkan policy-3-compose-repeat-henkan
            policy-4-empty-muhenkan policy-4-empty-henkan
            policy-4-compose-muhenkan policy-4-compose-henkan
            policy-2-empty-unassigned-muhenkan
            policy-3-empty-unassigned-muhenkan
            policy-4-empty-unassigned-muhenkan
            policy-4-compose-unassigned-muhenkan)
        add_test(NAME fcitx_conversion_${conversion_policy_mode}
            COMMAND test_fcitx_ipc --conversion-trigger ${conversion_policy_mode})
        set_tests_properties(fcitx_conversion_${conversion_policy_mode} PROPERTIES TIMEOUT 15)
    endforeach()
    add_test(NAME fcitx_conversion_keymap COMMAND test_fcitx_ipc --conversion-keymap)
    foreach(native_forward_mode IN ITEMS forward prefix consume composing copy-consume shift multiple delayed no-code legacy focus-cancel repeat)
        add_test(NAME fcitx_native_forward_${native_forward_mode} COMMAND test_fcitx_ipc --native-forward-modifiers ${native_forward_mode})
        set_tests_properties(fcitx_native_forward_${native_forward_mode} PROPERTIES TIMEOUT 15)
    endforeach()
    foreach(ctrl_copy_mode IN ITEMS idle idle-atok composition pending-clear pending-compose idle-owned idle-modified mode-deferred pending-cancel idle-locks)
        add_test(NAME fcitx_ctrl_copy_${ctrl_copy_mode} COMMAND test_fcitx_ipc --ctrl-copy-routing ${ctrl_copy_mode})
        set_tests_properties(fcitx_ctrl_copy_${ctrl_copy_mode} PROPERTIES TIMEOUT 15)
    endforeach()
    add_test(NAME fcitx_ipc_unsolicited_after_done COMMAND test_fcitx_ipc --unsolicited-after-done)
    set_tests_properties(fcitx_ipc_unsolicited_after_done PROPERTIES TIMEOUT 15)
    add_test(NAME fcitx_escape_mode_recovery COMMAND test_fcitx_ipc --escape-mode-recovery)
    add_test(NAME fcitx_escape_mode_recovery_actual_key
        COMMAND test_fcitx_ipc --escape-mode-recovery-actual-key)
    add_test(NAME fcitx_escape_mode_recovery_queue COMMAND test_fcitx_ipc --escape-mode-recovery-queue)
    add_test(NAME fcitx_escape_mode_recovery_reset COMMAND test_fcitx_ipc --escape-mode-recovery-reset)
    add_test(NAME fcitx_escape_mode_recovery_save COMMAND test_fcitx_ipc --escape-mode-recovery-save)
    add_test(NAME fcitx_escape_mode_recovery_unmappable
        COMMAND test_fcitx_ipc --escape-mode-recovery-unmappable)
    add_test(NAME fcitx_escape_mode_recovery_placeholder
        COMMAND test_fcitx_ipc --escape-mode-recovery-placeholder)
    add_test(NAME fcitx_escape_mode_recovery_stale_epoch
        COMMAND test_fcitx_ipc --escape-mode-recovery-stale-epoch)
    add_test(NAME fcitx_escape_mode_recovery_stale_focus
        COMMAND test_fcitx_ipc --escape-mode-recovery-stale-focus)
    add_test(NAME fcitx_escape_mode_recovery_priority_failure
        COMMAND test_fcitx_ipc --escape-mode-recovery-priority-failure)
    set_tests_properties(fcitx_escape_mode_recovery fcitx_escape_mode_recovery_actual_key
        fcitx_escape_mode_recovery_queue
        fcitx_escape_mode_recovery_reset fcitx_escape_mode_recovery_save
        fcitx_escape_mode_recovery_unmappable fcitx_escape_mode_recovery_placeholder
        fcitx_escape_mode_recovery_stale_epoch fcitx_escape_mode_recovery_stale_focus
        fcitx_escape_mode_recovery_priority_failure
        PROPERTIES TIMEOUT 15)
    set_tests_properties(fcitx_ipc PROPERTIES TIMEOUT 30)
    add_test(NAME fcitx_installed_menu COMMAND test_fcitx_ipc --installed-menu)
    set_tests_properties(fcitx_installed_menu PROPERTIES TIMEOUT 10)
    add_test(NAME fcitx_installed_dicut_menu COMMAND test_fcitx_ipc --installed-dicut-menu)
    set_tests_properties(fcitx_installed_dicut_menu PROPERTIES TIMEOUT 15)
    add_test(NAME fcitx_installed_help_menu COMMAND test_fcitx_ipc --installed-help-menu)
    set_tests_properties(fcitx_installed_help_menu PROPERTIES TIMEOUT 15)
    add_test(NAME fcitx_installed_help_menu_missing COMMAND test_fcitx_ipc --installed-help-menu-missing)
    set_tests_properties(fcitx_installed_help_menu_missing PROPERTIES TIMEOUT 10)
    add_test(NAME fcitx_native_startup_timeout COMMAND test_fcitx_ipc --native-startup-timeout)
    set_tests_properties(fcitx_native_startup_timeout PROPERTIES TIMEOUT 10)
    add_test(NAME fcitx_aux_engine_coexist COMMAND test_fcitx_ipc --aux-coexist)
    set_tests_properties(fcitx_aux_engine_coexist PROPERTIES TIMEOUT 15)
    add_executable(test_fcitx_aux_service tests/fcitx5/test_aux_service.cpp)
    target_link_libraries(test_fcitx_aux_service PRIVATE atok_ipc)
    target_compile_options(test_fcitx_aux_service PRIVATE -Wall -Wextra -Werror)
    add_test(NAME fcitx_aux_service COMMAND test_fcitx_aux_service)
    set_tests_properties(fcitx_aux_service PROPERTIES TIMEOUT 15)
    add_executable(test_aux_request_lifetime tests/fcitx5/test_aux_request_lifetime_red.cpp)
    target_link_libraries(test_aux_request_lifetime PRIVATE atok_ipc)
    target_compile_options(test_aux_request_lifetime PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME fcitx_aux_request_lifetime COMMAND test_aux_request_lifetime)
    set_tests_properties(fcitx_aux_request_lifetime PROPERTIES TIMEOUT 15)
    foreach(aux_request_id_mode duplicate backwards wrap-nonzero wrap-zero reconnect)
        add_test(NAME fcitx_aux_request_id_${aux_request_id_mode}
            COMMAND test_aux_request_lifetime ${aux_request_id_mode})
        set_tests_properties(fcitx_aux_request_id_${aux_request_id_mode} PROPERTIES TIMEOUT 15)
    endforeach()
    add_executable(test_installed_gui tests/fcitx5/test_installed_gui.cpp src/fcitx5/native_worker.cpp)
    target_link_libraries(test_installed_gui PRIVATE atok_ipc)
    target_compile_options(test_installed_gui PRIVATE -Wall -Wextra -Werror)
    target_compile_definitions(test_installed_gui PRIVATE ${ATOK_INSTALLED_DEFINITIONS})
    add_test(NAME fcitx_installed_gui COMMAND test_installed_gui)
    set_tests_properties(fcitx_installed_gui PROPERTIES TIMEOUT 20)
    atok_add_engine_test(test_native_failure_cleanup
        EXTRA_SOURCES tests/fcitx5/test_native_failure_cleanup_red.cpp
        DEFINITIONS ${ATOK_ENGINE_TEST_DEFINITIONS})
    add_test(NAME fcitx_native_failure_cleanup COMMAND test_native_failure_cleanup)
    set_tests_properties(fcitx_native_failure_cleanup PROPERTIES TIMEOUT 15)
    add_test(NAME fcitx_native_startup_destroy
        COMMAND test_native_failure_cleanup --startup-destroy)
    set_tests_properties(fcitx_native_startup_destroy PROPERTIES TIMEOUT 15)
    add_test(NAME fcitx_native_startup_deactivate
        COMMAND test_native_failure_cleanup --startup-deactivate)
    set_tests_properties(fcitx_native_startup_deactivate PROPERTIES TIMEOUT 15)
    add_test(NAME fcitx_native_failure_unresponsive
        COMMAND test_native_failure_cleanup --unresponsive)
    set_tests_properties(fcitx_native_failure_unresponsive PROPERTIES TIMEOUT 30)
    atok_add_engine_test(test_native_aux_recovery
        EXTRA_SOURCES tests/fcitx5/test_native_aux_recovery.cpp
        DEFINITIONS ${ATOK_ENGINE_TEST_DEFINITIONS})
    add_test(NAME fcitx_native_aux_recovery COMMAND test_native_aux_recovery)
    set_tests_properties(fcitx_native_aux_recovery PROPERTIES TIMEOUT 15)
    atok_add_engine_test(test_installed_scope
        EXTRA_SOURCES tests/fcitx5/test_installed_scope.cpp
        DEFINITIONS ${ATOK_ENGINE_TEST_INSTALLED_DEFINITIONS})
    add_test(NAME fcitx_installed_scope COMMAND test_installed_scope)
    set_tests_properties(fcitx_installed_scope PROPERTIES TIMEOUT 20)
    atok_add_engine_test(test_prediction_engine
        EXTRA_SOURCES tests/fcitx5/test_prediction_engine.cpp
        DEFINITIONS ${ATOK_ENGINE_TEST_DEFINITIONS})
    atok_add_engine_test(test_prediction_recovery_red
        EXTRA_SOURCES tests/fcitx5/test_prediction_recovery_red.cpp
        DEFINITIONS ${ATOK_ENGINE_TEST_DEFINITIONS})
    add_test(NAME prediction_recovery_red COMMAND test_prediction_recovery_red)
    set_tests_properties(prediction_recovery_red PROPERTIES TIMEOUT 15)
    atok_add_engine_test(test_input_rejection_red
        EXTRA_SOURCES tests/fcitx5/test_input_rejection_red.cpp
        DEFINITIONS ${ATOK_ENGINE_TEST_DEFINITIONS})
    foreach(input_rejection_mode key key-5 lookup-3 lookup-5 lookup-unexpected
            select-1 select-3 select-5 select-unexpected)
        add_test(NAME input_rejection_${input_rejection_mode}
            COMMAND test_input_rejection_red ${input_rejection_mode})
        set_tests_properties(input_rejection_${input_rejection_mode} PROPERTIES TIMEOUT 15)
    endforeach()
    atok_add_engine_test(test_kana_keysym_recovery_red
        EXTRA_SOURCES tests/fcitx5/test_kana_keysym_recovery_red.cpp
        DEFINITIONS ${ATOK_ENGINE_TEST_DEFINITIONS})
    add_test(NAME kana_keysym_recovery_red COMMAND test_kana_keysym_recovery_red)
    set_tests_properties(kana_keysym_recovery_red PROPERTIES TIMEOUT 15)
    add_test(NAME prediction_engine COMMAND test_prediction_engine)
    add_test(NAME prediction_engine_multi COMMAND test_prediction_engine --multi)
    add_test(NAME prediction_engine_multi_first COMMAND test_prediction_engine --multi-first)
    add_test(NAME prediction_engine_proofreading COMMAND test_prediction_engine --proofreading)
    add_test(NAME prediction_engine_single_correction COMMAND test_prediction_engine --single-correction)
    add_test(NAME prediction_engine_stale COMMAND test_prediction_engine --stale)
    add_test(NAME prediction_engine_unfocus COMMAND test_prediction_engine --unfocus)
    add_test(NAME prediction_engine_unsupported COMMAND test_prediction_engine --unsupported)
    add_test(NAME prediction_engine_release_pending COMMAND test_prediction_engine --release-pending)
    set_tests_properties(prediction_engine_release_pending PROPERTIES TIMEOUT 15)
    add_test(NAME prediction_engine_release_cancel COMMAND test_prediction_engine --release-cancel)
    set_tests_properties(prediction_engine_release_cancel PROPERTIES TIMEOUT 15)
    add_test(NAME prediction_engine_query_overlap COMMAND test_prediction_engine --query-overlap)
    add_test(NAME prediction_engine_query_overlap_cancel COMMAND test_prediction_engine --query-overlap-cancel)
    set_tests_properties(prediction_engine_query_overlap prediction_engine_query_overlap_cancel PROPERTIES TIMEOUT 15)
    foreach(prediction_fault feedback page duplicate nosnapshot foreign-session heartbeat)
        add_test(NAME prediction_engine_${prediction_fault} COMMAND test_prediction_engine --${prediction_fault})
        set_tests_properties(prediction_engine_${prediction_fault} PROPERTIES TIMEOUT 15)
    endforeach()
    set_tests_properties(prediction_engine prediction_engine_stale prediction_engine_unfocus prediction_engine_unsupported PROPERTIES TIMEOUT 15)
    atok_add_engine_test(test_correction_queries
        EXTRA_SOURCES tests/fcitx5/test_correction_queries.cpp
        DEFINITIONS ${ATOK_ENGINE_TEST_DEFINITIONS})
    foreach(correction_query_mode IN ITEMS hide-drain no-repeat hide-focus-cancel hide-stale hide-invalid)
        add_test(NAME correction_query_${correction_query_mode} COMMAND test_correction_queries --${correction_query_mode})
        set_tests_properties(correction_query_${correction_query_mode} PROPERTIES TIMEOUT 15)
    endforeach()
    atok_add_engine_test(test_detail_engine
        EXTRA_SOURCES tests/fcitx5/test_detail_engine.cpp
        DEFINITIONS ${ATOK_ENGINE_TEST_DEFINITIONS}
        SELF_DETAIL_VIEWER)
    atok_add_engine_test(test_detail_save_engine
        EXTRA_SOURCES tests/fcitx5/test_detail_save_engine.cpp
        DEFINITIONS ${ATOK_ENGINE_TEST_DEFINITIONS}
        SELF_DETAIL_VIEWER)
    atok_add_engine_test(test_detail_save_handoff
        EXTRA_SOURCES tests/fcitx5/test_detail_save_handoff.cpp
        DEFINITIONS ${ATOK_ENGINE_TEST_DEFINITIONS}
        SELF_DETAIL_VIEWER)
    atok_add_engine_test(test_down_routing
        EXTRA_SOURCES tests/fcitx5/test_down_routing.cpp
        DEFINITIONS ${ATOK_ENGINE_TEST_DEFINITIONS}
        SELF_DETAIL_VIEWER)
    add_test(NAME down_routing COMMAND test_down_routing)
    set_tests_properties(down_routing PROPERTIES TIMEOUT 15)
    atok_add_engine_test(test_page_routing
        EXTRA_SOURCES tests/fcitx5/test_page_routing.cpp
        DEFINITIONS ${ATOK_ENGINE_TEST_DEFINITIONS}
        SELF_DETAIL_VIEWER)
    add_test(NAME page_routing COMMAND test_page_routing)
    set_tests_properties(page_routing PROPERTIES TIMEOUT 15)
    atok_add_engine_test(test_window_actions
        EXTRA_SOURCES tests/fcitx5/test_window_actions.cpp
        DEFINITIONS ${ATOK_ENGINE_TEST_DEFINITIONS}
        SELF_DETAIL_VIEWER)
    foreach(window_action IN ITEMS open-end open-ctrl-end open-shift-end open-letter cycle close duplicate no-action internal-only focus-cancel legacy disabled failed-done shared-explain reselect-show silent-end internal-show stale-show auto-hide-new-candidate auto-close-same-displayed auto-close-same-pending hide-query)
        add_test(NAME window_actions_${window_action} COMMAND test_window_actions ${window_action})
        set_tests_properties(window_actions_${window_action} PROPERTIES TIMEOUT 15)
    endforeach()
    add_test(NAME detail_save_engine COMMAND test_detail_save_engine)
    add_test(NAME detail_save_engine_candidate_key COMMAND test_detail_save_engine --candidate-key-alphabet)
    add_test(NAME detail_save_engine_candidate_key_invalid COMMAND test_detail_save_engine --candidate-key-invalid)
    add_test(NAME detail_save_engine_candidate_key_error COMMAND test_detail_save_engine --candidate-key-error)
    add_test(NAME detail_save_engine_candidate_key_malformed COMMAND test_detail_save_engine --candidate-key-malformed)
    add_test(NAME detail_save_engine_inactive COMMAND test_detail_save_engine --inactive)
    add_test(NAME detail_save_engine_early_key COMMAND test_detail_save_engine --early-key)
    add_test(NAME detail_save_engine_probe_failure COMMAND test_detail_save_engine --probe-failure)
    add_test(NAME detail_save_engine_late_destroy COMMAND test_detail_save_engine --late-destroy)
    add_test(NAME detail_save_engine_dictionary_toggle COMMAND test_detail_save_engine --dictionary-toggle)
    add_test(NAME detail_save_engine_disabled_stale_dictionary COMMAND test_detail_save_engine --disabled-stale-dictionary)
    add_test(NAME detail_save_engine_overlapped_native_finish
        COMMAND test_detail_save_engine --overlapped-native-finish)
    add_test(NAME detail_save_engine_stale_mode_done
        COMMAND test_detail_save_engine --stale-mode-done)
    add_test(NAME detail_save_engine_handoff_during_save
        COMMAND test_detail_save_handoff --handoff-during-save)
    set_tests_properties(detail_save_engine detail_save_engine_candidate_key
        detail_save_engine_candidate_key_invalid detail_save_engine_candidate_key_error
        detail_save_engine_candidate_key_malformed
        detail_save_engine_inactive detail_save_engine_early_key
        detail_save_engine_probe_failure detail_save_engine_late_destroy detail_save_engine_dictionary_toggle
        detail_save_engine_disabled_stale_dictionary detail_save_engine_overlapped_native_finish
        detail_save_engine_stale_mode_done detail_save_engine_handoff_during_save PROPERTIES TIMEOUT 30)
    add_test(NAME detail_engine COMMAND test_detail_engine)
    add_test(NAME detail_engine_explain COMMAND test_detail_engine --explain)
    add_test(NAME detail_engine_explain_shared_viewer COMMAND test_detail_engine --explain-dictionaries)
    add_test(NAME detail_engine_explain_unsupported COMMAND test_detail_engine --explain-unsupported)
    add_test(NAME detail_engine_explain_stale COMMAND test_detail_engine --explain-stale)
    add_test(NAME detail_engine_explain_transient_state COMMAND test_detail_engine --explain-transient)
    add_test(NAME detail_engine_explain_transient_engine COMMAND test_detail_engine --explain-transient-engine)
    add_test(NAME detail_engine_explain_transient_handoff COMMAND test_detail_engine --explain-transient-handoff)
    add_test(NAME detail_engine_explain_transient_mismatch COMMAND test_detail_engine --explain-transient-mismatch)
    add_test(NAME detail_engine_explain_unknown_error COMMAND test_detail_engine --explain-unknown-error)
    add_test(NAME detail_engine_explain_side_effect COMMAND test_detail_engine --explain-side-effect)
    set_tests_properties(detail_engine_explain detail_engine_explain_shared_viewer detail_engine_explain_unsupported detail_engine_explain_unknown_error detail_engine_explain_side_effect detail_engine_explain_stale detail_engine_explain_transient_state detail_engine_explain_transient_engine detail_engine_explain_transient_handoff detail_engine_explain_transient_mismatch PROPERTIES TIMEOUT 15)
    add_test(NAME detail_engine_dictionaries COMMAND test_detail_engine --dictionaries)
    add_test(NAME detail_engine_insert_capability COMMAND test_detail_engine --insert-capability)
    add_test(NAME detail_engine_insert_capability_off COMMAND test_detail_engine --insert-capability-off)
    add_test(NAME detail_engine_insert_capability_legacy_viewer
        COMMAND test_detail_engine --insert-capability-legacy-viewer)
    add_test(NAME detail_engine_insert_confirm COMMAND test_detail_engine --insert-confirm)
    add_test(NAME detail_engine_insert_double_click COMMAND test_detail_engine --insert-confirm-double)
    add_test(NAME detail_engine_insert_stale_request COMMAND test_detail_engine --insert-confirm-stale-request)
    add_test(NAME detail_engine_insert_focus_out COMMAND test_detail_engine --insert-confirm-focus-out)
    add_test(NAME detail_engine_insert_other_context COMMAND test_detail_engine --insert-confirm-other-context)
    add_test(NAME detail_engine_insert_timeout COMMAND test_detail_engine --insert-confirm-timeout)
    add_test(NAME detail_engine_insert_type22 COMMAND test_detail_engine --end-hidden-span-insert-confirm)
    add_test(NAME detail_engine_insert_type26 COMMAND test_detail_engine --end-hidden-span-correction-insert-confirm)
    add_test(NAME detail_engine_insert_active_tab_stale
        COMMAND test_detail_engine --end-hidden-span-correction-insert-active-tab-stale)
    add_test(NAME detail_engine_insert_after_span_navigation
        COMMAND test_detail_engine --end-hidden-span-correction-insert-after-navigation)
    add_test(NAME detail_engine_insert_no_clear COMMAND test_detail_engine --insert-confirm-no-clear)
    add_test(NAME detail_engine_insert_forward COMMAND test_detail_engine --insert-confirm-forward)
    add_test(NAME detail_engine_insert_commit_output COMMAND test_detail_engine --insert-confirm-commit)
    add_test(NAME detail_engine_insert_error COMMAND test_detail_engine --insert-confirm-error)
    add_test(NAME detail_engine_insert_error_forward_stale_commit
        COMMAND test_detail_engine --insert-confirm-error-forward-stale-commit)
    add_test(NAME detail_engine_insert_commit_forward_stale_commit
        COMMAND test_detail_engine --insert-confirm-commit-forward-stale-commit)
    add_test(NAME detail_engine_insert_focus_race
        COMMAND test_detail_engine --insert-confirm-focus-race)
    add_test(NAME detail_engine_insert_quarantine COMMAND test_detail_engine --insert-confirm-quarantine)
    add_test(NAME detail_engine_insert_input_drift COMMAND test_detail_engine --insert-confirm-drift)
    add_test(NAME detail_engine_insert_stale_display COMMAND test_detail_engine --insert-confirm-stale-display)
    add_test(NAME detail_engine_insert_span_capability
        COMMAND test_detail_engine --end-hidden-span-correction-insert-capability)
    add_test(NAME detail_engine_insert_span_capability_off
        COMMAND test_detail_engine --end-hidden-span-correction-insert-span-off)
    set_tests_properties(detail_engine_insert_capability detail_engine_insert_capability_off
        detail_engine_insert_capability_legacy_viewer detail_engine_insert_confirm
        detail_engine_insert_no_clear detail_engine_insert_forward detail_engine_insert_commit_output
        detail_engine_insert_error detail_engine_insert_quarantine detail_engine_insert_input_drift
        detail_engine_insert_stale_display detail_engine_insert_double_click
        detail_engine_insert_stale_request detail_engine_insert_focus_out
        detail_engine_insert_other_context detail_engine_insert_timeout
        detail_engine_insert_type22 detail_engine_insert_type26
        detail_engine_insert_after_span_navigation
        detail_engine_insert_active_tab_stale
        detail_engine_insert_error_forward_stale_commit
        detail_engine_insert_commit_forward_stale_commit
        detail_engine_insert_focus_race
        detail_engine_insert_span_capability detail_engine_insert_span_capability_off
        PROPERTIES TIMEOUT 15)
    add_test(NAME detail_engine_audio_dictionaries COMMAND test_detail_engine --audio-dictionaries)
    set_tests_properties(detail_engine_audio_dictionaries PROPERTIES TIMEOUT 15)
    add_test(NAME detail_engine_audio_navigation COMMAND test_detail_engine --audio-navigation)
    set_tests_properties(detail_engine_audio_navigation PROPERTIES TIMEOUT 15)
    add_test(NAME detail_engine_audio_navigation_slow_tail COMMAND test_detail_engine --audio-navigation)
    set_tests_properties(detail_engine_audio_navigation_slow_tail PROPERTIES TIMEOUT 15
        ENVIRONMENT "ATOK_TEST_DETAIL_AUDIO_SLOW_TAIL=1")
    add_test(NAME detail_engine_audio_span COMMAND test_detail_engine --end-hidden-span-audio)
    set_tests_properties(detail_engine_audio_span PROPERTIES TIMEOUT 15)
    add_test(NAME detail_engine_end_immediate COMMAND test_detail_engine --end-immediate)
    add_test(NAME detail_engine_end_immediate_homonym COMMAND test_detail_engine --end-immediate-homonym)
    add_test(NAME detail_engine_end_hidden COMMAND test_detail_engine --end-hidden)
    add_test(NAME detail_engine_end_hidden_dictionaries COMMAND test_detail_engine --end-hidden-dictionaries)
    foreach(hidden_change preedit caret feedback focus page ordinal)
        add_test(NAME detail_engine_end_hidden_change_${hidden_change}
            COMMAND test_detail_engine --end-hidden-change-${hidden_change})
        set_tests_properties(detail_engine_end_hidden_change_${hidden_change} PROPERTIES TIMEOUT 15)
    endforeach()
    add_test(NAME detail_engine_end_hidden_span COMMAND test_detail_engine --end-hidden-span)
    add_test(NAME detail_engine_end_hidden_span_q22_link
        COMMAND test_detail_engine --end-hidden-span-q22-link)
    add_test(NAME detail_engine_end_hidden_span_q22_home_return
        COMMAND test_detail_engine --end-hidden-span-q22-home-return)
    add_test(NAME detail_engine_end_hidden_span_q22_home_explain
        COMMAND test_detail_engine --end-hidden-span-q22-home-explain)
    add_test(NAME detail_engine_end_hidden_span_q22_gap
        COMMAND test_detail_engine --end-hidden-span-q22-gap)
    add_test(NAME detail_engine_end_hidden_span_q22_late_root_tab
        COMMAND test_detail_engine --end-hidden-span-q22-late-root-tab)
    set_tests_properties(detail_engine_end_hidden_span_q22_link detail_engine_end_hidden_span_q22_home_return
        detail_engine_end_hidden_span_q22_home_explain
        detail_engine_end_hidden_span_q22_gap detail_engine_end_hidden_span_q22_late_root_tab PROPERTIES TIMEOUT 20)
    add_test(NAME detail_engine_end_hidden_span_cancel COMMAND test_detail_engine --end-hidden-span-cancel)
    add_test(NAME detail_engine_end_hidden_span_correction COMMAND test_detail_engine --end-hidden-span-correction)
    add_test(NAME detail_engine_end_hidden_span_correction_cancel
        COMMAND test_detail_engine --end-hidden-span-correction-cancel)
    add_test(NAME detail_engine_end_hidden_span_correction_schema2
        COMMAND test_detail_engine --end-hidden-span-correction-schema2)
    add_test(NAME detail_engine_end_hidden_span_correction_schema2_nonroot
        COMMAND test_detail_engine --end-hidden-span-correction-schema2-nonroot)
    add_test(NAME detail_engine_end_hidden_span_correction_schema2_badword
        COMMAND test_detail_engine --end-hidden-span-correction-schema2-badword)
    add_test(NAME detail_engine_end_hidden_span_correction_schema2_multihop
        COMMAND test_detail_engine --end-hidden-span-correction-schema2-multihop)
    add_test(NAME detail_engine_end_hidden_span_correction_schema2_home_return
        COMMAND test_detail_engine --end-hidden-span-correction-schema2-home-return)
    set_tests_properties(detail_engine_end_hidden_span_correction_schema2_home_return PROPERTIES TIMEOUT 20)
    add_test(NAME detail_engine_end_hidden_span_correction_same_target_tabs
        COMMAND test_detail_engine --end-hidden-span-correction-same-target-tabs)
    set_tests_properties(detail_engine_end_hidden_span_correction_same_target_tabs PROPERTIES TIMEOUT 20)
    add_test(NAME detail_engine_end_hidden_span_correction_schema2_supersede
        COMMAND test_detail_engine --end-hidden-span-correction-schema2-supersede)
    add_test(NAME detail_engine_end_hidden_span_correction_schema2_link_estate
        COMMAND test_detail_engine --end-hidden-span-correction-schema2-link-estate)
    add_test(NAME detail_engine_end_hidden_span_correction_schema2_link_stale
        COMMAND test_detail_engine --end-hidden-span-correction-schema2-link-stale)
    add_test(NAME detail_engine_end_hidden_span_correction_schema2_old_worker_link
        COMMAND test_detail_engine --end-hidden-span-correction-schema2-old-worker-link)
    add_test(NAME detail_engine_end_hidden_span_correction_schema2_no_ack
        COMMAND test_detail_engine --end-hidden-span-correction-schema2-no-ack)
    add_test(NAME detail_engine_end_hidden_span_correction_schema2_bad_ack
        COMMAND test_detail_engine --end-hidden-span-correction-schema2-bad-ack)
    add_test(NAME detail_engine_end_hidden_span_correction_schema2_late_ack
        COMMAND test_detail_engine --end-hidden-span-correction-schema2-late-ack)
    add_test(NAME detail_engine_end_hidden_span_correction_schema2_legacy_viewer
        COMMAND test_detail_engine --end-hidden-span-correction-schema2-legacy-viewer)
    add_test(NAME detail_engine_end_hidden_span_correction_resources
        COMMAND test_detail_engine --end-hidden-span-correction-resources)
    add_test(NAME detail_engine_end_hidden_span_correction_audio
        COMMAND test_detail_engine --end-hidden-span-correction-audio)
    add_test(NAME detail_engine_end_hidden_span_correction_audio_missing
        COMMAND test_detail_engine --end-hidden-span-correction-audio-missing)
    add_test(NAME detail_engine_end_hidden_span_correction_audio_other_id
        COMMAND test_detail_engine --end-hidden-span-correction-audio-other-id)
    add_test(NAME detail_engine_end_hidden_span_correction_audio_malformed
        COMMAND test_detail_engine --end-hidden-span-correction-audio-malformed)
    add_test(NAME detail_engine_end_hidden_span_correction_malformed COMMAND test_detail_engine --end-hidden-span-correction-malformed)
    add_test(NAME detail_engine_end_hidden_span_correction_multi COMMAND test_detail_engine --end-hidden-span-correction-multi)
    add_test(NAME detail_engine_end_hidden_span_correction_old_worker COMMAND test_detail_engine --end-hidden-span-correction-old-worker)
    add_test(NAME detail_engine_end_hidden_span_correction_mismatch COMMAND test_detail_engine --end-hidden-span-correction-mismatch)
    add_test(NAME detail_engine_end_hidden_span_correction_wire_malformed COMMAND test_detail_engine --end-hidden-span-correction-wire-malformed)
    add_test(NAME detail_engine_end_hidden_span_correction_estate COMMAND test_detail_engine --end-hidden-span-correction-estate)
    add_test(NAME detail_engine_end_hidden_span_correction_side_effect COMMAND test_detail_engine --end-hidden-span-correction-side-effect)
    add_test(NAME detail_engine_end_hidden_span_correction_other_session COMMAND test_detail_engine --end-hidden-span-correction-other-session)
    add_test(NAME detail_engine_end_hidden_span_correction_hide COMMAND test_detail_engine --end-hidden-span-correction-hide)
    add_test(NAME detail_engine_end_hidden_span_correction_stale COMMAND test_detail_engine --end-hidden-span-correction-stale)
    add_test(NAME detail_engine_end_hidden_span_correction_focus COMMAND test_detail_engine --end-hidden-span-correction-focus)
    set_tests_properties(detail_engine_end_hidden_span_correction
        detail_engine_end_hidden_span_correction_resources detail_engine_end_hidden_span_correction_audio
        detail_engine_end_hidden_span_correction_schema2
        detail_engine_end_hidden_span_correction_audio_missing
        detail_engine_end_hidden_span_correction_audio_other_id
        detail_engine_end_hidden_span_correction_audio_malformed
        detail_engine_end_hidden_span_correction_malformed
        detail_engine_end_hidden_span_correction_multi detail_engine_end_hidden_span_correction_old_worker
        detail_engine_end_hidden_span_correction_mismatch detail_engine_end_hidden_span_correction_wire_malformed
        detail_engine_end_hidden_span_correction_estate detail_engine_end_hidden_span_correction_side_effect
        detail_engine_end_hidden_span_correction_other_session detail_engine_end_hidden_span_correction_hide
        detail_engine_end_hidden_span_correction_stale detail_engine_end_hidden_span_correction_focus
        detail_engine_end_hidden_span_correction_schema2_no_ack
        detail_engine_end_hidden_span_correction_schema2_bad_ack
        detail_engine_end_hidden_span_correction_schema2_late_ack
        detail_engine_end_hidden_span_correction_schema2_legacy_viewer
        PROPERTIES TIMEOUT 15)
    add_test(NAME detail_engine_cursor_diagnostics COMMAND test_detail_engine --cursor-diagnostics)
    add_test(NAME detail_engine_cursor_diagnostics_off COMMAND test_detail_engine --cursor-diagnostics-off)
    set_tests_properties(detail_engine_cursor_diagnostics detail_engine_cursor_diagnostics_off PROPERTIES TIMEOUT 15)
    set_tests_properties(detail_engine_end_hidden_span PROPERTIES TIMEOUT 15)
    foreach(span_failure headword caret no-snapshot)
        add_test(NAME detail_engine_end_hidden_span_${span_failure}
            COMMAND test_detail_engine --end-hidden-span-${span_failure})
        set_tests_properties(detail_engine_end_hidden_span_${span_failure} PROPERTIES TIMEOUT 15)
    endforeach()
    set_tests_properties(detail_engine_end_hidden_dictionaries PROPERTIES TIMEOUT 15)
    set_tests_properties(detail_engine_end_hidden PROPERTIES TIMEOUT 15)
    add_test(NAME detail_engine_resource_budget COMMAND test_detail_engine --resource-budget)
    add_test(NAME detail_engine_navigation COMMAND test_detail_engine --navigation)
    add_test(NAME detail_engine_navigation_stale COMMAND test_detail_engine --navigation-stale)
    add_test(NAME detail_engine_navigation_outside COMMAND test_detail_engine --navigation-outside)
    add_test(NAME detail_engine_navigation_chain COMMAND test_detail_engine --navigation-chain)
    add_test(NAME detail_engine_navigation_classification_a
        COMMAND test_detail_engine --navigation-classification-a)
    add_test(NAME detail_engine_navigation_classification_chi
        COMMAND test_detail_engine --navigation-classification-chi)
    add_test(NAME detail_engine_navigation_outside_miss COMMAND test_detail_engine --navigation-outside-miss)
    add_test(NAME detail_engine_unsupported COMMAND test_detail_engine --unsupported)
    add_test(NAME detail_engine_crash COMMAND test_detail_engine --crash)
    add_test(NAME detail_engine_stale COMMAND test_detail_engine --stale)
    add_test(NAME detail_engine_configured COMMAND test_detail_engine --configured)
    add_test(NAME detail_engine_atok_manual COMMAND test_detail_engine --atok-manual)
    add_test(NAME detail_engine_atok_disabled COMMAND test_detail_engine --atok-disabled)
    add_test(NAME detail_engine_dictionary_off COMMAND test_detail_engine --dictionary-off)
    add_test(NAME detail_engine_dictionary_off_manual COMMAND test_detail_engine --dictionary-off-manual)
    add_test(NAME detail_engine_settings_missing COMMAND test_detail_engine --settings-missing)
    add_test(NAME detail_engine_settings_reordered COMMAND test_detail_engine --settings-reordered)
    add_test(NAME detail_engine_settings_invalid COMMAND test_detail_engine --settings-invalid)
    add_test(NAME detail_engine_settings_error COMMAND test_detail_engine --settings-error)
    add_test(NAME detail_engine_settings_no_reply COMMAND test_detail_engine --settings-no-reply)
    add_test(NAME detail_engine_settings_malformed COMMAND test_detail_engine --settings-malformed)
    add_test(NAME detail_engine_settings_wrong_token COMMAND test_detail_engine --settings-wrong-token)
    add_test(NAME detail_engine_settings_wrong_key COMMAND test_detail_engine --settings-wrong-key)
    add_test(NAME detail_engine_settings_wrong_section COMMAND test_detail_engine --settings-wrong-section)
    add_test(NAME detail_engine_settings_multisession_after COMMAND test_detail_engine --settings-multisession-after)
    add_test(NAME detail_engine_settings_multisession_only COMMAND test_detail_engine --settings-multisession-only)
    add_test(NAME detail_engine_release COMMAND test_detail_engine --release)
    add_test(NAME detail_engine_release_fast COMMAND test_detail_engine --release-fast)
    add_test(NAME detail_engine_lifetime COMMAND test_detail_engine --lifetime)
    add_test(NAME detail_engine_homonym_suppressed COMMAND test_detail_engine --homonym-suppressed)
    set_tests_properties(detail_engine detail_engine_dictionaries detail_engine_navigation detail_engine_navigation_stale detail_engine_navigation_outside detail_engine_navigation_chain detail_engine_navigation_classification_a detail_engine_navigation_classification_chi detail_engine_navigation_outside_miss detail_engine_unsupported detail_engine_crash detail_engine_stale
        detail_engine_configured detail_engine_atok_manual detail_engine_atok_disabled
        detail_engine_settings_missing detail_engine_settings_reordered detail_engine_settings_invalid
        detail_engine_settings_error detail_engine_settings_malformed detail_engine_settings_wrong_token
        detail_engine_settings_no_reply
        detail_engine_settings_wrong_key detail_engine_settings_wrong_section
        detail_engine_settings_multisession_after detail_engine_settings_multisession_only
        detail_engine_release detail_engine_release_fast detail_engine_lifetime detail_engine_homonym_suppressed PROPERTIES TIMEOUT 15)
    atok_add_engine_test(test_electronic_real_engine
        EXTRA_SOURCES tests/fcitx5/test_electronic_real_engine.cpp
        DEFINITIONS ${ATOK_ENGINE_TEST_DEFINITIONS}
        SELF_DETAIL_VIEWER)
    atok_add_engine_test(test_detail_lifetime_engine
        EXTRA_SOURCES tests/fcitx5/test_detail_lifetime_engine.cpp
        DEFINITIONS ${ATOK_ENGINE_TEST_DEFINITIONS}
        SELF_DETAIL_VIEWER)
    if(ATOK_DETAIL_KWIN_PLACEMENT)
        foreach(anchor_engine_target IN ITEMS test_fcitx_ipc test_installed_scope test_prediction_engine test_detail_engine
                test_detail_save_engine test_electronic_real_engine test_detail_lifetime_engine)
            target_sources(${anchor_engine_target} PRIVATE src/fcitx5/wayland_detail_anchor_controller.cpp)
            target_link_libraries(${anchor_engine_target} PRIVATE atok_wayland_detail_anchor)
            target_compile_definitions(${anchor_engine_target} PRIVATE ATOK_DETAIL_KWIN_PLACEMENT=1)
        endforeach()
    endif()
    add_test(NAME detail_lifetime_key_navigation COMMAND test_detail_lifetime_engine --key-navigation)
    add_test(NAME detail_lifetime_close COMMAND test_detail_lifetime_engine --close)
    add_test(NAME detail_lifetime_focus COMMAND test_detail_lifetime_engine --focus)
    add_test(NAME detail_lifetime_race COMMAND test_detail_lifetime_engine --race)
    add_test(NAME detail_lifetime_empty COMMAND test_detail_lifetime_engine --empty)
    add_test(NAME detail_lifetime_close_pending COMMAND test_detail_lifetime_engine --close-pending)
    add_test(NAME detail_lifetime_auto_delay COMMAND test_detail_lifetime_engine --auto-delay)
    add_test(NAME detail_lifetime_auto_heartbeat COMMAND test_detail_lifetime_engine --auto-heartbeat)
    add_test(NAME detail_lifetime_viewer_restart COMMAND test_detail_lifetime_engine --viewer-restart)
    add_test(NAME detail_lifetime_viewer_restart_page COMMAND test_detail_lifetime_engine --viewer-restart-page)
    add_test(NAME detail_lifetime_viewer_restart_cooldown COMMAND test_detail_lifetime_engine --viewer-restart-cooldown)
    add_test(NAME detail_lifetime_viewer_restart_explain COMMAND test_detail_lifetime_engine --viewer-restart-explain)
    add_test(NAME detail_lifetime_viewer_worker_local_reject
        COMMAND test_detail_lifetime_engine --viewer-worker-local-reject)
    add_test(NAME detail_ensure_error_foreign_snapshot
        COMMAND test_detail_lifetime_engine --ensure-error-foreign-snapshot)
    add_test(NAME detail_ensure_error_1 COMMAND test_detail_lifetime_engine --ensure-error-1)
    add_test(NAME detail_ensure_error_5 COMMAND test_detail_lifetime_engine --ensure-error-5)
    add_test(NAME detail_ensure_error_unexpected COMMAND test_detail_lifetime_engine --ensure-error-unknown)
    add_test(NAME detail_ensure_error_unknown_code
        COMMAND test_detail_lifetime_engine --ensure-error-code-unknown)
    add_test(NAME detail_ensure_error_side_effect COMMAND test_detail_lifetime_engine --ensure-error-side-effect)
    add_test(NAME detail_ensure_error_forward COMMAND test_detail_lifetime_engine --ensure-error-forward)
    add_test(NAME detail_ensure_error_session_mismatch COMMAND test_detail_lifetime_engine --ensure-error-session-mismatch)
    add_test(NAME detail_ensure_error_done_mismatch COMMAND test_detail_lifetime_engine --ensure-error-done-mismatch)
    add_test(NAME detail_ensure_error_done_code_mismatch
        COMMAND test_detail_lifetime_engine --ensure-error-done-code-mismatch)
    add_test(NAME detail_ensure_error_partial_snapshot COMMAND test_detail_lifetime_engine --ensure-error-partial)
    add_test(NAME detail_ensure_error_stale_e_state COMMAND test_detail_lifetime_engine --ensure-error-stale-3)
    add_test(NAME detail_ensure_error_after_reject_snapshot
        COMMAND test_detail_lifetime_engine --ensure-error-after-reject-snapshot)
    add_test(NAME detail_ensure_error_stale_partial
        COMMAND test_detail_lifetime_engine --ensure-error-stale-partial)
    set_tests_properties(detail_lifetime_key_navigation detail_lifetime_close detail_lifetime_focus
        detail_lifetime_race detail_lifetime_empty detail_lifetime_close_pending
        detail_lifetime_auto_delay detail_lifetime_auto_heartbeat
        detail_lifetime_viewer_restart detail_lifetime_viewer_restart_page
        detail_lifetime_viewer_restart_cooldown detail_lifetime_viewer_restart_explain
        detail_lifetime_viewer_worker_local_reject detail_ensure_error_foreign_snapshot
        detail_ensure_error_1 detail_ensure_error_5
        detail_ensure_error_unexpected detail_ensure_error_unknown_code
        detail_ensure_error_side_effect
        detail_ensure_error_forward
        detail_ensure_error_session_mismatch detail_ensure_error_done_mismatch
        detail_ensure_error_done_code_mismatch
        detail_ensure_error_partial_snapshot detail_ensure_error_stale_e_state
        detail_ensure_error_after_reject_snapshot detail_ensure_error_stale_partial PROPERTIES TIMEOUT 15)
    add_executable(test_dicut_relay tests/fcitx5/test_dicut_relay.cpp)
    target_link_libraries(test_dicut_relay PRIVATE atok_ipc)
    target_compile_options(test_dicut_relay PRIVATE -Wall -Wextra -Werror)
    add_executable(test_fcitx_loader tests/fcitx5/test_loader.cpp)
    target_link_libraries(test_fcitx_loader PRIVATE Fcitx5::Core)
    target_compile_definitions(test_fcitx_loader PRIVATE
        ATOK_TEST_DATA_DIR="${CMAKE_CURRENT_BINARY_DIR}/data"
        ATOK_TEST_ADDON_DIR="${CMAKE_CURRENT_BINARY_DIR}")
    add_dependencies(test_fcitx_loader atokx3)
    add_test(NAME fcitx_loader COMMAND test_fcitx_loader)
    set_tests_properties(fcitx_loader PROPERTIES TIMEOUT 10)
    if(ATOK_SANITIZE)
        foreach(target test_fcitx_ipc test_conversion_key_policy test_fcitx_aux_service test_installed_gui test_installed_scope test_prediction_engine test_correction_queries test_detail_engine test_detail_lifetime_engine test_detail_save_engine test_fcitx_loader)
            target_compile_options(${target} PRIVATE -fno-pie)
            target_link_options(${target} PRIVATE -no-pie)
        endforeach()
    endif()
endif()
