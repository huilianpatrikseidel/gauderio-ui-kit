# Reusable build-time version stamp generator for Gauderio UI Kit consumer applications.
# Isolates the changing build number into a tiny generated STATIC library and RC header
# so incrementing build_number.txt never triggers a CMake reconfigure or UI recompilation.
include_guard(GLOBAL)

set(_GUIK_SYNC_BUILD_HEADER_SCRIPT "${CMAKE_CURRENT_LIST_DIR}/GuikSyncBuildHeader.cmake" CACHE INTERNAL
    "Path to build-time dynamic build header generator")

set(GUIK_BUILD_NUMBER "" CACHE STRING "Optional explicit build number override for CI")

function(guik_setup_app_build_number)
    cmake_parse_arguments(ARG "" "TARGET;NAMESPACE;SOURCE_DIR;PROJECT_VERSION" "" ${ARGN})

    if(NOT DEFINED ARG_TARGET OR "${ARG_TARGET}" STREQUAL "")
        message(FATAL_ERROR "guik_setup_app_build_number: TARGET is required")
    endif()
    if(NOT DEFINED ARG_NAMESPACE OR "${ARG_NAMESPACE}" STREQUAL "")
        message(FATAL_ERROR "guik_setup_app_build_number: NAMESPACE is required")
    endif()
    if(NOT DEFINED ARG_SOURCE_DIR OR "${ARG_SOURCE_DIR}" STREQUAL "")
        set(ARG_SOURCE_DIR "${CMAKE_SOURCE_DIR}")
    endif()
    if(NOT DEFINED ARG_PROJECT_VERSION OR "${ARG_PROJECT_VERSION}" STREQUAL "")
        set(ARG_PROJECT_VERSION "${PROJECT_VERSION}")
    endif()

    set(_bn_file "${ARG_SOURCE_DIR}/build_number.txt")
    if(NOT EXISTS "${_bn_file}")
        file(WRITE "${_bn_file}" "1\n")
    endif()

    set(_gen_dir "${CMAKE_BINARY_DIR}/generated")
    file(MAKE_DIRECTORY "${_gen_dir}")

    set(_hpp "${_gen_dir}/${ARG_TARGET}.hpp")
    set(_build_h "${_gen_dir}/${ARG_TARGET}_build.h")
    set(_cpp "${_gen_dir}/${ARG_TARGET}.cpp")

    set(_hpp_content
"#pragma once

namespace ${ARG_NAMESPACE} {
const char* appVersionString() noexcept;
const char* appBaseVersionString() noexcept;
int appBuildNumberValue() noexcept;
} // namespace ${ARG_NAMESPACE}
"
    )
    set(_write_hpp TRUE)
    if(EXISTS "${_hpp}")
        file(READ "${_hpp}" _existing_hpp)
        if("${_existing_hpp}" STREQUAL "${_hpp_content}")
            set(_write_hpp FALSE)
        endif()
    endif()
    if(_write_hpp)
        file(WRITE "${_hpp}" "${_hpp_content}")
    endif()

    add_custom_command(
        OUTPUT "${_build_h}" "${_cpp}"
        COMMAND "${CMAKE_COMMAND}"
            "-DSRC_DIR=${ARG_SOURCE_DIR}"
            "-DBASE_VERSION=${ARG_PROJECT_VERSION}"
            "-DNAMESPACE=${ARG_NAMESPACE}"
            "-DHEADER_NAME=${ARG_TARGET}.hpp"
            "-DOUT_BUILD_H=${_build_h}"
            "-DOUT_CPP=${_cpp}"
            "-DOVERRIDE_BUILD_NUMBER=${GUIK_BUILD_NUMBER}"
            -P "${_GUIK_SYNC_BUILD_HEADER_SCRIPT}"
        DEPENDS
            "${_bn_file}"
            "${_GUIK_SYNC_BUILD_HEADER_SCRIPT}"
        COMMENT "Updating ${ARG_TARGET} build stamp from build_number.txt"
        VERBATIM
    )

    add_custom_target(${ARG_TARGET}_stamp DEPENDS "${_build_h}" "${_cpp}")

    add_library(${ARG_TARGET} STATIC "${_cpp}" "${_hpp}")
    add_dependencies(${ARG_TARGET} ${ARG_TARGET}_stamp)
    set_target_properties(${ARG_TARGET} PROPERTIES
        POSITION_INDEPENDENT_CODE ON
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
    )
    target_include_directories(${ARG_TARGET} PUBLIC "${_gen_dir}")

    set_property(GLOBAL PROPERTY GUIK_ACTIVE_BUILD_HEADER "${_build_h}")
    set_property(GLOBAL PROPERTY GUIK_ACTIVE_BUILD_HEADER_DIR "${_gen_dir}")
    set_property(GLOBAL PROPERTY GUIK_ACTIVE_BUILD_HEADER_NAME "${ARG_TARGET}_build.h")
    set_property(GLOBAL PROPERTY GUIK_ACTIVE_BUILD_STAMP_TARGET "${ARG_TARGET}_stamp")
endfunction()
