cmake_minimum_required(VERSION 3.21)
project(zpilot LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# The shared platform layer is C++20. Keep the executable on the same static
# CRT so its callbacks and audio stream cross the library boundary safely.
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# Release and RelWithDebInfo are compiled for speed with full inlining. CMake's
# MSVC RelWithDebInfo downgrades /O2's implied /Ob2 to /Ob1; replace /Ob1 with
# /Ob2 rather than appending (which triggers D9025) for C and C++ before any
# library or codec is added.
if(MSVC)
    foreach(_zp_lang IN ITEMS C CXX)
        if(DEFINED CMAKE_${_zp_lang}_FLAGS_RELWITHDEBINFO)
            string(REGEX REPLACE "(^| )/Ob1( |$)" "\\1/Ob2\\2"
                CMAKE_${_zp_lang}_FLAGS_RELWITHDEBINFO "${CMAKE_${_zp_lang}_FLAGS_RELWITHDEBINFO}")
        endif()
    endforeach()
endif()

# libdesktop's and libfiles' pins are in cmake/dd-dependencies.json. A sibling ../libdesktop or ../libfiles checkout is
# built in its place when there is one, so a local edit there reaches this build at once; CI and a fresh clone build
# the pins.
option(DD_SIBLINGS "Build a dependency from the sibling checkout its declaration names, where one exists" ON)
include(FetchContent)
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/dependencies.cmake")
dd_load_dependencies("${CMAKE_CURRENT_SOURCE_DIR}/cmake/dd-dependencies.json")

# Screenshots are encoded with the lightweight standalone libfiles::png target;
# zpilot carries no PNG implementation of its own and builds only the PNG codec.
set(LIBFILES_JPEG OFF)
set(LIBFILES_PNG ON)
set(LIBFILES_WEBP OFF)
set(LIBFILES_HEIF OFF)
set(LIBFILES_JXL OFF)
set(LIBFILES_RAW OFF)
set(LIBFILES_GIF OFF)
set(LIBFILES_TIFF OFF)
dd_dependency_arguments("${CMAKE_CURRENT_SOURCE_DIR}/cmake/dd-dependencies.json" libfiles libfiles_acquisition)
FetchContent_Declare(libfiles ${libfiles_acquisition} SYSTEM EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(libfiles)

find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
# Windows takes the icon as an ICO resource; Unix desktops embed a bitmap compiled in.
if(WIN32)
    set(ZPILOT_ICON "${CMAKE_CURRENT_BINARY_DIR}/generated/zpilot.ico")
    set(ZPILOT_ICON_RC "${CMAKE_CURRENT_BINARY_DIR}/generated/zpilot-icon.rc")
    file(TO_NATIVE_PATH "${ZPILOT_ICON}" ZPILOT_ICON_NATIVE)
    string(REPLACE "\\" "\\\\" ZPILOT_ICON_NATIVE "${ZPILOT_ICON_NATIVE}")
    file(GENERATE OUTPUT "${ZPILOT_ICON_RC}" CONTENT "1 ICON \"${ZPILOT_ICON_NATIVE}\"\n")
    set(ZPILOT_ICON_ARGS --output "${ZPILOT_ICON}")
    set(ZPILOT_ICON_SOURCES "${ZPILOT_ICON}" "${ZPILOT_ICON_RC}")
    set(ZPILOT_ICON_EMBED "")
else()
    set(ZPILOT_ICON "${CMAKE_CURRENT_BINARY_DIR}/generated/app-icon.bmp")
    set(ZPILOT_ICON_ARGS --output "${ZPILOT_ICON}" --size 128)
    set(ZPILOT_ICON_SOURCES "")
    set(ZPILOT_ICON_EMBED EMBED "${ZPILOT_ICON}")
    if(APPLE)
        set(ZPILOT_ICON_ICNS "${CMAKE_CURRENT_BINARY_DIR}/generated/app-icon.icns")
        add_custom_command(OUTPUT "${ZPILOT_ICON_ICNS}"
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/generate_icon.py"
                    --output "${ZPILOT_ICON_ICNS}"
            DEPENDS tools/generate_icon.py tools/iconlib.py
            COMMENT "Generating zpilot's macOS bundle icon"
            VERBATIM)
        list(APPEND ZPILOT_ICON_EMBED ICON_ICNS "${ZPILOT_ICON_ICNS}")
    endif()
endif()
add_custom_command(OUTPUT "${ZPILOT_ICON}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/generate_icon.py" ${ZPILOT_ICON_ARGS}
    DEPENDS tools/generate_icon.py tools/iconlib.py
    COMMENT "Generating zpilot's procedural desktop icon"
    VERBATIM)
if(WIN32)
    set_source_files_properties("${ZPILOT_ICON}" PROPERTIES HEADER_FILE_ONLY TRUE)
    set_source_files_properties("${ZPILOT_ICON_RC}" PROPERTIES OBJECT_DEPENDS "${ZPILOT_ICON}")
endif()

libdesktop_add_app(zpilot
    SOURCES
        ${ZPILOT_ICON_SOURCES}
        src/Main.cpp
        src/Input.cpp
        src/Renderer.cpp
        src/Geometry.cpp
        src/Field.cpp
        src/Font.cpp
        src/Synth.cpp
        src/Physics.cpp
        src/Profile.cpp
        src/Game.cpp
        src/Audio.h
        src/Common.h
        src/Input.h
        src/Renderer.h
        src/Geometry.h
        src/Field.h
        src/Font.h
        src/Synth.h
        src/Physics.h
        src/Profile.h
        src/Game.h
    DESCRIPTION "zpilot"
    OUTPUT_NAME zpilot
    ${ZPILOT_ICON_EMBED}
)

target_include_directories(zpilot PRIVATE src)
target_link_libraries(zpilot PRIVATE libdesktop::ui libfiles::png)

# Keep MSVC's default /fp:precise rather than /fp:fast so seeded generation,
# fixed-step simulation and std::isfinite in AudioSampleToPcm16 remain
# deterministic across Debug, Release and Linux builds.
if (MSVC)
    target_compile_options(zpilot PRIVATE /W4 /MP /EHsc)
    target_compile_definitions(zpilot PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(zpilot PRIVATE -Wall -Wextra)
endif()

include(CTest)
if(BUILD_TESTING)
    add_test(NAME zpilot_icon COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/generate_icon.py" ${ZPILOT_ICON_ARGS} --check)
    set_tests_properties(zpilot_icon PROPERTIES TIMEOUT 30 LABELS "zpilot;headless")

    add_executable(zpilot_tests
        tests/smoke.cpp
        tests/input.cpp
        tests/simulation.cpp
        src/Field.cpp
        src/Font.cpp
        src/Game.cpp
        src/Geometry.cpp
        src/Input.cpp
        src/Physics.cpp
        src/Profile.cpp
        src/Renderer.cpp
        src/Synth.cpp
    )
    target_include_directories(zpilot_tests PRIVATE src)
    target_link_libraries(zpilot_tests PRIVATE libdesktop::ui libfiles::png)
    if(MSVC)
        target_compile_options(zpilot_tests PRIVATE /W4 /EHsc)
        target_compile_definitions(zpilot_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(zpilot_tests PRIVATE -Wall -Wextra)
    endif()
    add_test(NAME zpilot_unit COMMAND zpilot_tests)
    set_tests_properties(zpilot_unit PROPERTIES TIMEOUT 30 LABELS "zpilot;headless")

    add_test(NAME zpilot_capture
        COMMAND pwsh -NoProfile -File "${PROJECT_SOURCE_DIR}/tests/capture.ps1"
            -Exe "$<TARGET_FILE:zpilot>" -WorkDir "${CMAKE_CURRENT_BINARY_DIR}" -Headless)
    set_tests_properties(zpilot_capture PROPERTIES TIMEOUT 660 LABELS "zpilot;headless")
    if(NOT WIN32)
        # SDL's offscreen video driver and its dummy audio device: the capture needs neither a display nor a sound card.
        set_tests_properties(zpilot_capture PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIO_DRIVER=dummy")
    endif()

    # The game's agent session, driven as an agent drives it, out of sight.
    libdesktop_add_agent_test(zpilot LABELS "zpilot;headless")

    # -profile:<folder>: refused naming none, and the pilot's record kept in the folder a session names.
    add_test(NAME zpilot_profile
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/agent_profile.py" "${libdesktop_SOURCE_DIR}/tools"
            "$<TARGET_FILE:zpilot>")
    set_tests_properties(zpilot_profile PROPERTIES TIMEOUT 180 LABELS "zpilot;headless")
    if(NOT WIN32)
        set_tests_properties(zpilot_profile PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIO_DRIVER=dummy")
    endif()

    # End-to-end headless MCP session test covering planet listing, mission launch, deterministic flight stepping and controls.
    add_test(NAME zpilot_mcp
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/test_mcp_session.py" "${libdesktop_SOURCE_DIR}/tools"
            "$<TARGET_FILE:zpilot>")
    set_tests_properties(zpilot_mcp PROPERTIES TIMEOUT 180 LABELS "zpilot;headless")
    if(NOT WIN32)
        set_tests_properties(zpilot_mcp PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIO_DRIVER=dummy")
    endif()
endif()
