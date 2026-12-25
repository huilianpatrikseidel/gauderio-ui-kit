# Build-time generator for dynamic build number headers and minimal version translation unit.
# Invoked by Ninja via add_custom_command whenever build_number.txt changes (zero CMake reconfigure).
#
# Expected -D variables:
#   SRC_DIR                - Application source root containing build_number.txt
#   BASE_VERSION           - MAJOR.MINOR.PATCH string (e.g. "1.0.0")
#   NAMESPACE              - C++ namespace for version accessors (e.g. "ege", "ds", "sss", "omc")
#   HEADER_NAME            - Static public header filename (e.g. "ege_version.hpp")
#   OUT_BUILD_H            - Output path for generated C/RC header with GUIK_DYN_* macros
#   OUT_CPP                - Output path for generated minimal C++ source file
#   OVERRIDE_BUILD_NUMBER  - Optional CMake cache override (CI)

if(DEFINED ENV{GUIK_BUILD_NUMBER} AND NOT "$ENV{GUIK_BUILD_NUMBER}" STREQUAL "")
    set(_bn "$ENV{GUIK_BUILD_NUMBER}")
elseif(DEFINED OVERRIDE_BUILD_NUMBER AND NOT "${OVERRIDE_BUILD_NUMBER}" STREQUAL "")
    set(_bn "${OVERRIDE_BUILD_NUMBER}")
elseif(EXISTS "${SRC_DIR}/build_number.txt")
    file(READ "${SRC_DIR}/build_number.txt" _bn)
else()
    set(_bn "1")
endif()

string(STRIP "${_bn}" _bn)

if(NOT _bn MATCHES "^[0-9]+$")
    message(FATAL_ERROR "Invalid build number '${_bn}' in ${SRC_DIR}/build_number.txt (expected non-negative integer).")
endif()

if(_bn GREATER 65535)
    message(FATAL_ERROR "Build number ${_bn} exceeds Win32 VS_VERSION_INFO uint16 limit (65535). Bump MINOR/MAJOR version and reset build_number.txt.")
endif()

get_filename_component(_out_dir "${OUT_BUILD_H}" DIRECTORY)
file(MAKE_DIRECTORY "${_out_dir}")

get_filename_component(_cpp_dir "${OUT_CPP}" DIRECTORY)
file(MAKE_DIRECTORY "${_cpp_dir}")

file(WRITE "${OUT_BUILD_H}"
"#pragma once
#define GUIK_DYN_BUILD_NUMBER ${_bn}
#define GUIK_DYN_VERSION_STR \"${BASE_VERSION}.${_bn}\"
"
)

file(WRITE "${OUT_CPP}"
"#include \"${HEADER_NAME}\"

namespace ${NAMESPACE} {
const char* appVersionString() noexcept { return \"${BASE_VERSION}.${_bn}\"; }
const char* appBaseVersionString() noexcept { return \"${BASE_VERSION}\"; }
int appBuildNumberValue() noexcept { return ${_bn}; }
} // namespace ${NAMESPACE}
"
)
