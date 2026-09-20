cmake_minimum_required(VERSION 3.21)
project(zpilot LANGUAGES C VERSION 1.1.0)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# Keep the executable on the same static CRT as the libraries it links.
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# Release and RelWithDebInfo are compiled for speed with full inlining. CMake's
# MSVC RelWithDebInfo downgrades /O2's implied /Ob2 to /Ob1; replace /Ob1 with
# /Ob2 rather than appending (which triggers D9025) for C before any
# library or codec is added.
if(MSVC)
    foreach(_zp_lang IN ITEMS C)
        if(DEFINED CMAKE_${_zp_lang}_FLAGS_RELWITHDEBINFO)
            string(REGEX REPLACE "(^| )/Ob1( |$)" "\\1/Ob2\\2"
                CMAKE_${_zp_lang}_FLAGS_RELWITHDEBINFO "${CMAKE_${_zp_lang}_FLAGS_RELWITHDEBINFO}")
        endif()
    endforeach()
endif()

option(ZPILOT_SANITIZE "Build with AddressSanitizer (and fatal UBSan with GCC)" OFF)
if(ZPILOT_SANITIZE)
    # Keep Debug checks and symbols, but optimize the instrumented software renderer
    # so the full headless flight fits the same deadline without dropping frames.
    if(MSVC)
        foreach(_zp_lang IN ITEMS C CXX)
            string(REGEX REPLACE "/(RTC[1csu]+|Od|Ob0)" "" CMAKE_${_zp_lang}_FLAGS_DEBUG
                "${CMAKE_${_zp_lang}_FLAGS_DEBUG}")
        endforeach()
        add_compile_options(/fsanitize=address "$<$<CONFIG:Debug>:/O2>")
        add_link_options(/INCREMENTAL:NO)
    elseif(CMAKE_C_COMPILER_ID STREQUAL "GNU")
        add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer
            "$<$<CONFIG:Debug>:-O1>")
        add_link_options(-fsanitize=address,undefined)
    else()
        add_compile_options(-fsanitize=address -fno-omit-frame-pointer "$<$<CONFIG:Debug>:-O1>")
        add_link_options(-fsanitize=address)
    endif()
endif()

# dd's C settings, the same script in every repository: dd_c_target(target) on every first-party C target.
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/dd-c.cmake")

# libdesktop's and libfiles' pins are in cmake/dd-dependencies.json. A sibling ../libdesktop or ../libfiles checkout is
# built in its place when there is one, so a local edit there reaches this build at once. The pins are revisions with
# C++ APIs, so a clone without the siblings, such as CI's, stops at the check for pf_run and lf_encode_png below.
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

FetchContent_GetProperties(libdesktop)
set(_zp_platform_header "${libdesktop_SOURCE_DIR}/include/libdesktop/platform/app.h")
set(_zp_encode_header "${libfiles_SOURCE_DIR}/include/libfiles/encode.h")
if(EXISTS "${_zp_platform_header}" AND EXISTS "${_zp_encode_header}")
    file(STRINGS "${_zp_platform_header}" _zp_platform_api REGEX "^int[ \t]+pf_run[(]" LIMIT_COUNT 1)
    file(STRINGS "${_zp_encode_header}" _zp_encode_api REGEX "^dd_status[ \t]+lf_encode_png[(]" LIMIT_COUNT 1)
endif()
if(NOT _zp_platform_api OR NOT _zp_encode_api)
    message(FATAL_ERROR "zpilot needs the C APIs of libdesktop and libfiles. "
        "The older C++ revisions cannot build this port; use the C-port siblings or update the pins to published C revisions.")
endif()

# The icon is drawn by tools/generate_icon.py, with no imported artwork. It is drawn as the build is configured, since
# libdesktop_add_app takes an icon that exists: the ICO, and beside it the bitmap that is the window's icon off Windows
# and the macOS bundle's ICNS, which libdesktop_add_app finds there.
find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
set(ZPILOT_ICON_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/icon")
file(MAKE_DIRECTORY "${ZPILOT_ICON_DIR}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/generate_icon.py" "${CMAKE_CURRENT_SOURCE_DIR}/tools/iconlib.py")
set(ZPILOT_ICON_OUTPUTS "zpilot.ico" "app-icon.bmp")
if(APPLE)
    list(APPEND ZPILOT_ICON_OUTPUTS "app-icon.icns")
endif()
foreach(_zp_icon IN LISTS ZPILOT_ICON_OUTPUTS)
    set(_zp_icon_args --output "${ZPILOT_ICON_DIR}/${_zp_icon}")
    if(_zp_icon STREQUAL "app-icon.bmp")
        list(APPEND _zp_icon_args --size 128)
    endif()
    execute_process(
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/generate_icon.py" ${_zp_icon_args}
        RESULT_VARIABLE _zp_icon_result)
    if(NOT _zp_icon_result EQUAL 0)
        message(FATAL_ERROR "tools/generate_icon.py could not draw ${_zp_icon}")
    endif()
endforeach()

# What the game is, and the application's tests build it too: everything but the entry, app.c. The system's own parts
# are fenced into files of their own, one for Windows and one for POSIX.
set(ZPILOT_GAME_SOURCES
    src/args.c
    src/args.h
    src/audio.h
    src/common.h
    src/field.c
    src/field.h
    src/figures.c
    src/figures.h
    src/files.c
    src/files.h
    src/font.c
    src/font.h
    src/game.c
    src/game.h
    src/game_draw.c
    src/input.c
    src/input.h
    src/os.h
    src/physics.c
    src/physics.h
    src/placement.c
    src/placement.h
    src/profile.c
    src/profile.h
    src/renderer.c
    src/renderer.h
    src/synth.c
    src/synth.h
    src/terrain.c
    src/terrain.h
    src/writer.c
    src/writer.h
)
if(WIN32)
    list(APPEND ZPILOT_GAME_SOURCES src/os_win.c src/placement_win.c)
else()
    list(APPEND ZPILOT_GAME_SOURCES src/os_posix.c src/placement_posix.c)
endif()

# The application: C17 on libdesktop's platform and views, the game one canvas painted through draw's recorder.
# Keep MSVC's default /fp:precise rather than /fp:fast so seeded generation, the fixed-step simulation and the audio
# conversion remain deterministic across Debug, Release and Linux builds.
libdesktop_add_app(zpilot
    SOURCES
        src/app.c
        ${ZPILOT_GAME_SOURCES}
    ICON        "${ZPILOT_ICON_DIR}/zpilot.ico"
    DESCRIPTION "zpilot"
    OUTPUT_NAME zpilot
)
dd_c_target(zpilot)
target_include_directories(zpilot PRIVATE src include)
target_link_libraries(zpilot PRIVATE libdesktop::ui libfiles::png)

include(CTest)
if(BUILD_TESTING)
    add_test(NAME zpilot_icon COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/generate_icon.py" --output "${ZPILOT_ICON_DIR}/zpilot.ico" --check)
    set_tests_properties(zpilot_icon PROPERTIES TIMEOUT 30 LABELS "zpilot;headless")

    # The game's suites, one program over the game's sources (tests/zpilot_tests.h), a test for each suite.
    add_executable(zpilot_tests
        tests/dd_test.h
        tests/fixture.c
        tests/fixture.h
        tests/input_tests.c
        tests/profile_tests.c
        tests/simulation_tests.c
        tests/writer_tests.c
        tests/zpilot_tests.h
        tests/zpilot_tests_main.c
        ${ZPILOT_GAME_SOURCES}
    )
    dd_c_target(zpilot_tests)
    target_include_directories(zpilot_tests PRIVATE src include tests)
    target_link_libraries(zpilot_tests PRIVATE libdesktop::platform libdesktop::ui libfiles::png)
    foreach(suite IN ITEMS record switch input simulation pcm writer)
        add_test(NAME zpilot-${suite} COMMAND zpilot_tests "${suite}.*")
        set_tests_properties(zpilot-${suite} PROPERTIES TIMEOUT 60 LABELS "zpilot;headless")
    endforeach()

    # The vendored dd.h and dd_test.h are dd's own (cmake/dd-h.cmake).
    add_test(NAME dd-h COMMAND ${CMAKE_COMMAND} -DROOT=${PROJECT_SOURCE_DIR} -P ${PROJECT_SOURCE_DIR}/cmake/dd-h.cmake)
    set_tests_properties(dd-h PROPERTIES LABELS "zpilot;headless")

    # dd's allocation-site test: no C source of zpilot's calls the C runtime's allocator, or passes it on. The tests'
    # runner, tests/dd_test.h, takes its tally's memory from malloc, as every repository's does.
    add_test(NAME alloc-sites COMMAND "${CMAKE_COMMAND}" "-DROOT=${CMAKE_CURRENT_SOURCE_DIR}" "-DDIRS=src;tests"
        "-DALLOWED=tests/dd_test.h" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/alloc-sites.cmake")
    set_tests_properties(alloc-sites PROPERTIES LABELS "zpilot;headless" TIMEOUT 60
        PASS_REGULAR_EXPRESSION "alloc-sites: [1-9][0-9]* C files checked, none allocates outside the base")

    add_test(NAME zpilot_capture
        COMMAND pwsh -NoProfile -File "${PROJECT_SOURCE_DIR}/tests/capture.ps1"
            -Exe "$<TARGET_FILE:zpilot>" -WorkDir "${CMAKE_CURRENT_BINARY_DIR}" -Headless)
    set_tests_properties(zpilot_capture PROPERTIES TIMEOUT 660 LABELS "zpilot;headless")
    # The game's agent session, driven as an agent drives it, out of sight.
    libdesktop_add_agent_test(zpilot LABELS "zpilot;headless")

    # -profile:<folder>: refused naming none, and the pilot's record kept in the folder a session names.
    add_test(NAME zpilot_profile
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/agent_profile.py" "${LIBDESKTOP_CMAKE_DIR}/../tools"
            "$<TARGET_FILE:zpilot>")
    set_tests_properties(zpilot_profile PROPERTIES TIMEOUT 180 LABELS "zpilot;headless")
    # End-to-end headless MCP session test covering planet listing, mission launch, deterministic flight stepping and
    # controls.
    add_test(NAME zpilot_mcp
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/test_mcp_session.py" "${LIBDESKTOP_CMAKE_DIR}/../tools"
            "$<TARGET_FILE:zpilot>")
    set_tests_properties(zpilot_mcp PROPERTIES TIMEOUT 180 LABELS "zpilot;headless")
    if(APPLE)
        set(_zp_sdl_video dummy)
    elseif(NOT WIN32)
        set(_zp_sdl_video offscreen)
    endif()
    if(DEFINED _zp_sdl_video)
        set_tests_properties(zpilot_capture zpilot_profile zpilot_mcp PROPERTIES
            ENVIRONMENT "SDL_VIDEODRIVER=${_zp_sdl_video};SDL_AUDIO_DRIVER=dummy")
    endif()
endif()
