# Cross-platform local build number bumper for Gauderio suite applications.
# Reads build_number.txt and any locally cached refs/notes/build-counter (zero network access!),
# takes max(local, cached_note) + 1 (unless NO_BUMP=ON), validates uint16 range (0..65535),
# and writes build_number.txt.
#
# Expected -D variables:
#   SRC_DIR  - Application source root containing build_number.txt
#   NO_BUMP  - Optional ON/OFF flag (default OFF)

if(NOT DEFINED SRC_DIR OR "${SRC_DIR}" STREQUAL "")
    message(FATAL_ERROR "GuikBumpBuild.cmake requires -DSRC_DIR=<path>.")
endif()

set(_bn_file "${SRC_DIR}/build_number.txt")
set(_file_bn 0)
if(EXISTS "${_bn_file}")
    file(READ "${_bn_file}" _raw_file)
    string(STRIP "${_raw_file}" _raw_file)
    if(NOT _raw_file MATCHES "^[0-9]+$")
        message(FATAL_ERROR "Invalid build number '${_raw_file}' in ${_bn_file} (expected non-negative integer).")
    endif()
    set(_file_bn "${_raw_file}")
endif()

set(_note_bn 0)
find_package(Git QUIET)
if(GIT_FOUND AND EXISTS "${SRC_DIR}/.git")
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" -C "${SRC_DIR}" config --get-all remote.origin.fetch
        OUTPUT_VARIABLE _fetches
        RESULT_VARIABLE _frc
        ERROR_QUIET
    )
    if(_frc EQUAL 0 AND NOT "${_fetches}" MATCHES "refs/notes/build-counter")
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" -C "${SRC_DIR}" config --add remote.origin.fetch "+refs/notes/build-counter*:refs/notes/build-counter*"
            RESULT_VARIABLE _ign
            ERROR_QUIET
        )
    endif()

    execute_process(
        COMMAND "${GIT_EXECUTABLE}" -C "${SRC_DIR}" log -1 --format=%B refs/notes/build-counter
        OUTPUT_VARIABLE _raw_note
        OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE _nrc
        ERROR_QUIET
    )
    if(_nrc EQUAL 0 AND _raw_note MATCHES "^[0-9]+$")
        set(_note_bn "${_raw_note}")
    endif()
endif()

set(_base "${_file_bn}")
if(_note_bn GREATER _base)
    set(_base "${_note_bn}")
endif()

if(NO_BUMP)
    if(NOT EXISTS "${_bn_file}" OR NOT "${_base}" STREQUAL "${_file_bn}")
        file(WRITE "${_bn_file}" "${_base}\n")
    endif()
    message(STATUS "[build-number] current = ${_base} (no bump)")
    return()
endif()

math(EXPR _next "${_base} + 1")
if(_next GREATER 65535)
    message(FATAL_ERROR "Build number ${_next} exceeds Win32 VS_VERSION_INFO uint16 limit (65535). Bump MINOR/MAJOR version and reset build_number.txt.")
endif()

file(WRITE "${_bn_file}" "${_next}\n")
message(STATUS "[build-number] ${_file_bn} -> ${_next}")
