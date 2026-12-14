cmake_minimum_required(VERSION 3.24)
project(gauderio_ui_kit VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(GUIK_BUILD_SHARED "Build Gauderio UI Kit and runtime dependencies as DLLs / shared libraries" ON)
option(GUIK_BUILD_MUSIC_WIDGETS "Build guik_widgets_music (100% UI, zero DSP)" ON)
option(GUIK_BUILD_SHOWCASE "Build interactive guik_showcase application" ON)
option(GUIK_BUILD_TESTS "Build guik_tests (Catch2 + WCAG + Golden Images)" ON)
option(GUIK_BUILD_SPIKES "Build Phase 0 architectural risk spikes & benchmarks" ON)
option(GUIK_BUILD_INNO_TOOLS "Build Windows Inno Setup real-time Splash DLL and token generator" ${WIN32})
option(GUIK_ENABLE_LTO "Enable Link Time Optimization in Release builds" OFF)

# Place all EXEs and DLLs together in CMAKE_BINARY_DIR, and import/static libs in CMAKE_BINARY_DIR/lib
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

if(GUIK_BUILD_SHARED)
    set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
    set(GUIK_LIB_TYPE SHARED)
    if(WIN32)
        # Clean native Windows DLL names (guik_core.dll, freetype.dll, harfbuzz.dll, yoga.dll, SDL3.dll)
        set(CMAKE_SHARED_LIBRARY_PREFIX "")
    endif()
else()
    set(GUIK_LIB_TYPE STATIC)
endif()

include(FetchContent)
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/GuikWin32Version.cmake")
set(FETCHCONTENT_QUIET OFF)

# Reuse pre-fetched *-src dependency trees from workspace (.guik-deps), vendor/, or user cache
# while keeping per-preset *-build directories isolated inside CMAKE_BINARY_DIR/_deps.
set(GUIK_DEPS_DIR "" CACHE PATH "Optional directory containing pre-fetched *-src dependency trees")

function(guik_reuse_cached_dep var_suffix dep_dir)
    if(DEFINED FETCHCONTENT_SOURCE_DIR_${var_suffix} AND NOT "${FETCHCONTENT_SOURCE_DIR_${var_suffix}}" STREQUAL "")
        return()
    endif()
    set(_guik_dep_candidates "")
    if(DEFINED GUIK_DEPS_DIR AND NOT "${GUIK_DEPS_DIR}" STREQUAL "")
        list(APPEND _guik_dep_candidates "${GUIK_DEPS_DIR}/${dep_dir}")
    endif()
    list(APPEND _guik_dep_candidates
        "${CMAKE_CURRENT_SOURCE_DIR}/vendor/${dep_dir}"
        "${CMAKE_CURRENT_SOURCE_DIR}/../.guik-deps/${dep_dir}"
    )
    if(DEFINED FETCHCONTENT_BASE_DIR AND NOT "${FETCHCONTENT_BASE_DIR}" STREQUAL "")
        list(APPEND _guik_dep_candidates "${FETCHCONTENT_BASE_DIR}/${dep_dir}")
    endif()
    if(DEFINED ENV{USERPROFILE} AND NOT "$ENV{USERPROFILE}" STREQUAL "")
        list(APPEND _guik_dep_candidates "$ENV{USERPROFILE}/.local/guik-deps/${dep_dir}")
    endif()
    if(DEFINED ENV{HOME} AND NOT "$ENV{HOME}" STREQUAL "")
        list(APPEND _guik_dep_candidates "$ENV{HOME}/.local/guik-deps/${dep_dir}")
    endif()
    foreach(_cand IN LISTS _guik_dep_candidates)
        if(EXISTS "${_cand}/CMakeLists.txt")
            set(FETCHCONTENT_SOURCE_DIR_${var_suffix} "${_cand}" CACHE PATH "" FORCE)
            return()
        endif()
    endforeach()
endfunction()

guik_reuse_cached_dep(SDL3 sdl3-src)
guik_reuse_cached_dep(YOGA yoga-src)
guik_reuse_cached_dep(FREETYPE freetype-src)
guik_reuse_cached_dep(HARFBUZZ harfbuzz-src)
guik_reuse_cached_dep(NLOHMANN_JSON nlohmann_json-src)
guik_reuse_cached_dep(CATCH2 catch2-src)

# ---------------------------------------------------------------------------
# Third-party dependencies (DLLs when GUIK_BUILD_SHARED=ON — ZERO audio/DSP!)
# ---------------------------------------------------------------------------
set(BUILD_SHARED_LIBS ${GUIK_BUILD_SHARED} CACHE BOOL "" FORCE)

# 1. SDL3 (Windowing, HiDPI, Events, IME, Clipboard -> SDL3.dll)
if(GUIK_BUILD_SHARED)
    set(SDL_SHARED ON CACHE BOOL "" FORCE)
    set(SDL_STATIC OFF CACHE BOOL "" FORCE)
else()
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
endif()
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_AUDIO OFF CACHE BOOL "" FORCE)      # STRICT: guik is 100% UI — ZERO audio!
set(SDL_CAMERA OFF CACHE BOOL "" FORCE)
set(SDL_HAPTIC OFF CACHE BOOL "" FORCE)
set(SDL_JOYSTICK OFF CACHE BOOL "" FORCE)
set(SDL_SENSOR OFF CACHE BOOL "" FORCE)
set(SDL_POWER OFF CACHE BOOL "" FORCE)
set(SDL_VULKAN OFF CACHE BOOL "" FORCE)
set(SDL_GPU OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    SDL3
    URL https://github.com/libsdl-org/SDL/archive/refs/tags/release-3.4.20.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)

# 2. Yoga (Flexbox Layout Engine -> yoga.dll when GUIK_BUILD_SHARED=ON)
FetchContent_Declare(
    yoga
    URL https://github.com/facebook/yoga/archive/refs/tags/v3.2.1.tar.gz
    SOURCE_SUBDIR yoga
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)

# 3. FreeType (Grayscale AA Glyph Rasterization -> freetype.dll)
set(FT_DISABLE_ZLIB ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BROTLI ON CACHE BOOL "" FORCE)
FetchContent_Declare(
    freetype
    URL https://github.com/freetype/freetype/archive/refs/tags/VER-2-13-3.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)

# 4. HarfBuzz (OpenType Shaping, Kerning, Ligatures, BiDi -> harfbuzz.dll)
set(HB_HAVE_FREETYPE OFF CACHE BOOL "" FORCE)
set(HB_HAVE_GLIB OFF CACHE BOOL "" FORCE)
set(HB_HAVE_GOBJECT OFF CACHE BOOL "" FORCE)
set(HB_HAVE_ICU OFF CACHE BOOL "" FORCE)
set(HB_HAVE_GRAPHITE2 OFF CACHE BOOL "" FORCE)
set(HB_HAVE_INTROSPECTION OFF CACHE BOOL "" FORCE)
set(HB_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(HB_BUILD_UTILS OFF CACHE BOOL "" FORCE)
set(HB_BUILD_SUBSET OFF CACHE BOOL "" FORCE)
set(HB_BUILD_RASTER OFF CACHE BOOL "" FORCE)
set(HB_BUILD_VECTOR OFF CACHE BOOL "" FORCE)
set(HB_BUILD_GPU OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    harfbuzz
    URL https://github.com/harfbuzz/harfbuzz/archive/refs/tags/15.2.0.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)

# 5. nlohmann/json (Header-only: ThemeTokens JSON I/O + i18n StringTable)
set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
set(JSON_Install OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    nlohmann_json
    URL https://github.com/nlohmann/json/archive/refs/tags/v3.12.0.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)

FetchContent_MakeAvailable(SDL3 yoga freetype harfbuzz nlohmann_json)

# Upstream Yoga hardcodes STATIC in yoga/CMakeLists.txt; build clean yoga.dll when GUIK_BUILD_SHARED=ON!
if(GUIK_BUILD_SHARED)
    get_target_property(GUIK_YOGA_SRCS yogacore SOURCES)
    get_target_property(GUIK_YOGA_INCS yogacore INTERFACE_INCLUDE_DIRECTORIES)
    add_library(guik_yoga SHARED ${GUIK_YOGA_SRCS})
    set_target_properties(guik_yoga PROPERTIES
        OUTPUT_NAME "yoga"
        CXX_STANDARD 20
        CXX_EXTENSIONS OFF
    )
    target_include_directories(guik_yoga PUBLIC ${GUIK_YOGA_INCS})
    if(WIN32)
        target_compile_definitions(guik_yoga PRIVATE _WINDLL)
        if(MINGW)
            target_link_options(guik_yoga PRIVATE -Wl,--export-all-symbols $<$<CONFIG:Release>:-s>)
        endif()
    endif()
    set(GUIK_YOGA_TARGET guik_yoga)
    set(GUIK_SDL_TARGET SDL3::SDL3-shared)
    if(MINGW)
        target_link_options(freetype PRIVATE $<$<CONFIG:Release>:-s>)
        target_link_options(harfbuzz PRIVATE -Wl,--export-all-symbols $<$<CONFIG:Release>:-s>)
    endif()
else()
    set(GUIK_YOGA_TARGET yogacore)
    set(GUIK_SDL_TARGET SDL3::SDL3-static)
endif()

# Catch2 is test-only: always link statically into guik_tests so no test DLL ships in output
if(GUIK_BUILD_TESTS)
    set(_saved_shared ${BUILD_SHARED_LIBS})
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(
        Catch2
        URL https://github.com/catchorg/Catch2/archive/refs/tags/v3.16.1.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(Catch2)
    set(BUILD_SHARED_LIBS ${_saved_shared} CACHE BOOL "" FORCE)
endif()

# Stage toolchain C++ runtime DLLs (libc++.dll, libunwind.dll, libwinpthread-1.dll) beside EXEs on MinGW/Windows
if(GUIK_BUILD_SHARED AND WIN32 AND MINGW)
    get_filename_component(GUIK_COMPILER_BIN_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)
    set(GUIK_STAGED_RUNTIME_DLLS "")
    foreach(rt_dll IN ITEMS libc++.dll libunwind.dll libwinpthread-1.dll)
        if(EXISTS "${GUIK_COMPILER_BIN_DIR}/${rt_dll}")
            add_custom_command(
                OUTPUT "${CMAKE_BINARY_DIR}/${rt_dll}"
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    "${GUIK_COMPILER_BIN_DIR}/${rt_dll}"
                    "${CMAKE_BINARY_DIR}/${rt_dll}"
                COMMENT "Staging MinGW runtime DLL: ${rt_dll}"
            )
            list(APPEND GUIK_STAGED_RUNTIME_DLLS "${CMAKE_BINARY_DIR}/${rt_dll}")
        endif()
    endforeach()
    if(GUIK_STAGED_RUNTIME_DLLS)
        add_custom_target(guik_stage_runtime_dlls ALL DEPENDS ${GUIK_STAGED_RUNTIME_DLLS})
    endif()
endif()

# Helper to configure clean DLL symbol exports + stripped release binaries on all guik_* shared libs
function(guik_configure_library target_name)
    if(GUIK_BUILD_SHARED AND WIN32 AND MINGW)
        target_link_options(${target_name} PRIVATE
            -Wl,--export-all-symbols
            -Wl,--enable-auto-import
            $<$<CONFIG:Release>:-Wl,--gc-sections -s>
        )
    elseif(NOT GUIK_BUILD_SHARED AND WIN32 AND MINGW)
        target_link_options(${target_name} PRIVATE
            $<$<CONFIG:Release>:-Wl,--gc-sections -s>
        )
    endif()
endfunction()

# Common compiler warning & link flags for our own targets
add_library(guik_build_options INTERFACE)
target_compile_features(guik_build_options INTERFACE cxx_std_20)
if(MSVC)
    target_compile_options(guik_build_options INTERFACE /W4 /permissive- /utf-8)
else()
    target_compile_options(guik_build_options INTERFACE
        -Wall -Wextra -Wpedantic -Wno-unused-parameter
        $<$<CONFIG:Release>:-ffunction-sections -fdata-sections>
    )
    if(WIN32)
        if(GUIK_BUILD_SHARED)
            target_link_options(guik_build_options INTERFACE
                -Wl,--enable-auto-import
                $<$<CONFIG:Release>:-Wl,--gc-sections -s>
            )
        else()
            target_link_options(guik_build_options INTERFACE
                $<$<CONFIG:Release>:-Wl,--gc-sections -s -static>
            )
        endif()
    endif()
endif()
target_compile_definitions(guik_build_options INTERFACE
    GUIK_ASSETS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets"
    GUIK_SHADERS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders"
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

# ---------------------------------------------------------------------------
# Target 1: guik_realtime_sync (Header-only C++20 STL — ZERO UI/GPU/Audio deps!)
# ---------------------------------------------------------------------------
add_library(guik_realtime_sync INTERFACE)
target_include_directories(guik_realtime_sync INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_compile_features(guik_realtime_sync INTERFACE cxx_std_20)
add_library(guik::realtime_sync ALIAS guik_realtime_sync)

# ---------------------------------------------------------------------------
# Embedded Bundled Assets (Jost + Space Mono TTFs & en-US/pt-BR Locales)
# Compiled into guik_core.dll so apps work anywhere with zero external fonts folder!
# ---------------------------------------------------------------------------
set(GUIK_EMBEDDED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(GUIK_EMBEDDED_HPP "${GUIK_EMBEDDED_DIR}/guik_embedded_assets.hpp")
set(GUIK_EMBEDDED_CPP "${GUIK_EMBEDDED_DIR}/guik_embedded_assets.cpp")
file(GLOB GUIK_ICON_SVGS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/*.svg")
list(SORT GUIK_ICON_SVGS)
set(GUIK_EMBEDDED_INPUTS
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/jost/Jost-Regular.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/jost/Jost-Medium.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/jost/Jost-SemiBold.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/jost/Jost-Bold.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/space-mono/SpaceMono-Regular.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/space-mono/SpaceMono-Bold.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/locales/en-US.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/locales/pt-BR.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_assets.cmake"
    ${GUIK_ICON_SVGS}
)
add_custom_command(
    OUTPUT "${GUIK_EMBEDDED_HPP}" "${GUIK_EMBEDDED_CPP}"
    COMMAND "${CMAKE_COMMAND}"
        "-DASSETS_DIR=${CMAKE_CURRENT_SOURCE_DIR}/assets"
        "-DOUT_HPP=${GUIK_EMBEDDED_HPP}"
        "-DOUT_CPP=${GUIK_EMBEDDED_CPP}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_assets.cmake"
    DEPENDS ${GUIK_EMBEDDED_INPUTS}
    COMMENT "Embedding bundled Jost/Space Mono fonts & locales into guik_core"
    VERBATIM
)

# ---------------------------------------------------------------------------
# Target 2: guik_core (guik_core.dll)
# ---------------------------------------------------------------------------
file(GLOB_RECURSE GUIK_CORE_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/*.cpp"
)
add_library(guik_core ${GUIK_LIB_TYPE} ${GUIK_CORE_SOURCES} "${GUIK_EMBEDDED_CPP}" "${GUIK_EMBEDDED_HPP}")
guik_configure_library(guik_core)
guik_add_win32_version_resource(guik_core
    PRODUCT_NAME "Gauderio UI Kit"
    DESCRIPTION "Gauderio UI Kit - Core Runtime, Layout & Theme Engine"
)
target_include_directories(guik_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${GUIK_EMBEDDED_DIR}>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(guik_core
    PUBLIC
        guik_build_options
        ${GUIK_SDL_TARGET}
        ${GUIK_YOGA_TARGET}
        nlohmann_json::nlohmann_json
        freetype
        harfbuzz
)
if(TARGET guik_stage_runtime_dlls)
    add_dependencies(guik_core guik_stage_runtime_dlls)
endif()
add_library(guik::core ALIAS guik_core)

# ---------------------------------------------------------------------------
# Target 3: guik_render_sdf (guik_render_sdf.dll / .so / .dylib)
# ---------------------------------------------------------------------------
set(GUIK_RENDER_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/src/render/font_manager.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/render/offscreen_renderer.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/render/sdf_batch_encoder.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/render/sdf_batch_encoder.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/render/svg_cache.cpp"
)
if(WIN32)
    list(APPEND GUIK_RENDER_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/render/d3d11_sdf_renderer.cpp")
elseif(APPLE)
    enable_language(OBJCXX)
    list(APPEND GUIK_RENDER_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/render/metal_sdf_renderer.mm")
else()
    list(APPEND GUIK_RENDER_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/render/opengl_sdf_renderer.cpp")
endif()
add_library(guik_render_sdf ${GUIK_LIB_TYPE} ${GUIK_RENDER_SOURCES})
guik_configure_library(guik_render_sdf)
guik_add_win32_version_resource(guik_render_sdf
    PRODUCT_NAME "Gauderio UI Kit"
    DESCRIPTION "Gauderio UI Kit - GPU SDF Renderer"
)
target_link_libraries(guik_render_sdf
    PUBLIC
        guik_core
)
if(WIN32)
    target_link_libraries(guik_render_sdf PUBLIC d3d11 dxgi d3dcompiler dwmapi)
elseif(APPLE)
    target_link_libraries(guik_render_sdf PUBLIC "-framework Metal" "-framework QuartzCore" "-framework Cocoa")
endif()
add_library(guik::render_sdf ALIAS guik_render_sdf)

# ---------------------------------------------------------------------------
# Target 4: guik_platform_extras (guik_platform_extras.dll)
# ---------------------------------------------------------------------------
file(GLOB_RECURSE GUIK_PLATFORM_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/*.cpp"
)
if(APPLE)
    enable_language(OBJCXX)
    file(GLOB_RECURSE GUIK_PLATFORM_OBJCXX_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/*.mm"
    )
    list(APPEND GUIK_PLATFORM_SOURCES ${GUIK_PLATFORM_OBJCXX_SOURCES})
endif()
add_library(guik_platform_extras ${GUIK_LIB_TYPE} ${GUIK_PLATFORM_SOURCES})
guik_configure_library(guik_platform_extras)
guik_add_win32_version_resource(guik_platform_extras
    PRODUCT_NAME "Gauderio UI Kit"
    DESCRIPTION "Gauderio UI Kit - Native Platform & Auto-Updater"
)
target_link_libraries(guik_platform_extras PUBLIC guik_core)
if(WIN32)
    target_link_libraries(guik_platform_extras PUBLIC user32 gdi32 dwmapi comctl32 ole32 uxtheme shell32 winhttp)
elseif(APPLE)
    target_link_libraries(guik_platform_extras PUBLIC "-framework Cocoa" "-framework QuartzCore" "-framework Foundation")
elseif(UNIX)
    find_package(X11 QUIET)
    if(X11_FOUND)
        target_compile_definitions(guik_platform_extras PRIVATE GUIK_HAS_X11=1)
        target_link_libraries(guik_platform_extras PRIVATE X11::X11)
    endif()
    find_package(CURL QUIET)
    if(CURL_FOUND)
        target_compile_definitions(guik_platform_extras PRIVATE GUIK_HAVE_CURL=1)
        target_link_libraries(guik_platform_extras PRIVATE CURL::libcurl)
    endif()
endif()
add_library(guik::platform_extras ALIAS guik_platform_extras)

# ---------------------------------------------------------------------------
# Target 5: guik_widgets_std (guik_widgets_std.dll — 76 Standard/Desktop/Exif Widgets)
# ---------------------------------------------------------------------------
file(GLOB_RECURSE GUIK_WIDGETS_STD_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/widgets/layout/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/widgets/overlays/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/widgets/inputs/*.cpp"
)
add_library(guik_widgets_std ${GUIK_LIB_TYPE} ${GUIK_WIDGETS_STD_SOURCES})
guik_configure_library(guik_widgets_std)
guik_add_win32_version_resource(guik_widgets_std
    PRODUCT_NAME "Gauderio UI Kit"
    DESCRIPTION "Gauderio UI Kit - Standard Desktop Widgets"
)
target_link_libraries(guik_widgets_std
    PUBLIC
        guik_core
        guik_render_sdf
        guik_platform_extras
)
add_library(guik::widgets_std ALIAS guik_widgets_std)

# ---------------------------------------------------------------------------
# Target 6: guik_widgets_music (guik_widgets_music.dll — 24 Music UI Widgets, ZERO DSP!)
# ---------------------------------------------------------------------------
if(GUIK_BUILD_MUSIC_WIDGETS)
    file(GLOB_RECURSE GUIK_WIDGETS_MUSIC_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/src/widgets/music/*.cpp"
    )
    add_library(guik_widgets_music ${GUIK_LIB_TYPE} ${GUIK_WIDGETS_MUSIC_SOURCES})
    guik_configure_library(guik_widgets_music)
    guik_add_win32_version_resource(guik_widgets_music
        PRODUCT_NAME "Gauderio UI Kit"
        DESCRIPTION "Gauderio UI Kit - Music & Audio UI Widgets"
    )
    target_link_libraries(guik_widgets_music
        PUBLIC
            guik_widgets_std
            guik_realtime_sync
    )
    add_library(guik::widgets_music ALIAS guik_widgets_music)
endif()

# ---------------------------------------------------------------------------
# Target 7: Phase 0 Risk Spikes & Benchmarks (spikes/)
# ---------------------------------------------------------------------------
if(GUIK_BUILD_SPIKES)
    add_executable(spike_01_multiwindow_rhi spikes/spike_01_multiwindow_rhi.cpp)
    target_link_libraries(spike_01_multiwindow_rhi PRIVATE guik_render_sdf guik_platform_extras)

    add_executable(spike_02_win32_chrome spikes/spike_02_win32_chrome.cpp)
    target_link_libraries(spike_02_win32_chrome PRIVATE guik_render_sdf guik_platform_extras)

    add_executable(spike_03_text_shaping_bidi spikes/spike_03_text_shaping_bidi.cpp)
    target_link_libraries(spike_03_text_shaping_bidi PRIVATE guik_core guik_render_sdf)

    add_executable(spike_04_realtime_sync_wakeup spikes/spike_04_realtime_sync_wakeup.cpp)
    target_link_libraries(spike_04_realtime_sync_wakeup PRIVATE guik_realtime_sync guik_core)

    add_executable(spike_05_gpu_benchmarks spikes/spike_05_gpu_benchmarks.cpp)
    target_link_libraries(spike_05_gpu_benchmarks PRIVATE guik_widgets_music guik_platform_extras)
endif()

# ---------------------------------------------------------------------------
# Target 8: guik_showcase & Consumer Blueprints (Thin EXEs linked to DLLs!)
# ---------------------------------------------------------------------------
if(GUIK_BUILD_SHOWCASE AND GUIK_BUILD_MUSIC_WIDGETS)
    file(GLOB_RECURSE GUIK_SHOWCASE_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/apps/showcase/*.cpp"
    )
    add_executable(guik_showcase ${GUIK_SHOWCASE_SOURCES})
    target_link_libraries(guik_showcase PRIVATE guik_widgets_music guik_platform_extras)

    # Selective consumer blueprints (Exif links ONLY guik_widgets_std.dll — ZERO music DLL!)
    add_executable(example_exif_minimal examples/exif_minimal/main.cpp)
    target_link_libraries(example_exif_minimal PRIVATE guik_widgets_std guik_platform_extras)

    add_executable(example_sampler_minimal examples/sampler_minimal/main.cpp)
    target_link_libraries(example_sampler_minimal PRIVATE guik_widgets_music guik_platform_extras)

    # Desktop GUI applications: suppress console popup window on Windows!
    if(WIN32)
        foreach(gui_target IN ITEMS guik_showcase example_exif_minimal example_sampler_minimal)
            if(MSVC)
                target_link_options(${gui_target} PRIVATE /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup)
            else()
                target_link_options(${gui_target} PRIVATE -mwindows)
            endif()
        endforeach()
    endif()
endif()

# ---------------------------------------------------------------------------
# Target 9: guik_tests (Catch2 — WCAG, Unit, Stress, D3D11 GPU Readback & Golden Images)
# ---------------------------------------------------------------------------
if(GUIK_BUILD_TESTS AND GUIK_BUILD_MUSIC_WIDGETS)
    enable_testing()
    file(GLOB_RECURSE GUIK_TEST_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp"
    )
    add_executable(guik_tests ${GUIK_TEST_SOURCES})
    target_link_libraries(guik_tests PRIVATE
        guik_widgets_music
        guik_platform_extras
        Catch2::Catch2WithMain
    )
    if(WIN32)
        target_link_libraries(guik_tests PRIVATE ws2_32 gdi32 user32)
        if(GUIK_BUILD_INNO_TOOLS)
            add_dependencies(guik_tests guik_inno_splash)
        endif()
    endif()
    add_test(NAME guik_all_tests COMMAND guik_tests)
    add_test(NAME guik_wcag_contrast COMMAND guik_tests "[wcag]")
endif()

# ---------------------------------------------------------------------------
# Target 10: Windows Inno Setup 7 (x64) Real-Time Splash DLL & Token Exporter
# Zero external runtime DLL deps (pure Win32/GDI + Splash CPU shader math).
# ---------------------------------------------------------------------------
if(WIN32 AND GUIK_BUILD_INNO_TOOLS)
    add_library(guik_inno_splash SHARED tools/inno_splash_dll.cpp)
    set_target_properties(guik_inno_splash PROPERTIES
        PREFIX ""
        OUTPUT_NAME "guik_inno_splash"
        CXX_STANDARD 20
        CXX_EXTENSIONS OFF
    )
    guik_add_win32_version_resource(guik_inno_splash
        PRODUCT_NAME "Gauderio UI Kit"
        DESCRIPTION "Gauderio UI Kit - Inno Setup Live Splash Compositor"
    )
    target_include_directories(guik_inno_splash PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_compile_definitions(guik_inno_splash PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(guik_inno_splash PRIVATE user32 gdi32 kernel32)
    if(MSVC)
        target_compile_options(guik_inno_splash PRIVATE /O2 /MT /GR- /EHs-c- /W4 /utf-8)
    else()
        target_compile_options(guik_inno_splash PRIVATE -O3 -fno-exceptions -fno-rtti -Wall -Wextra -Wpedantic)
        target_link_options(guik_inno_splash PRIVATE -static -Wl,--kill-at -Wl,--gc-sections -s)
    endif()

    add_executable(guik_inno_tokens tools/inno_tokens_gen.cpp)
    target_link_libraries(guik_inno_tokens PRIVATE guik_core)
    guik_add_win32_version_resource(guik_inno_tokens
        PRODUCT_NAME "Gauderio UI Kit"
        DESCRIPTION "Gauderio UI Kit - Inno Setup Theme Token Generator"
    )
endif()
