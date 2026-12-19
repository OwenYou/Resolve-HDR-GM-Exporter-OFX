# Generates build_info.cpp at build time with exact build timestamp (to the second)
# and the Git commit hash of SOURCE_DIR.
#
# Required variables passed via -D:
#   SOURCE_DIR       - Project root directory
#   OUTPUT_FILE      - Output path for generated build_info.cpp
#   PROJECT_VERSION  - Semantic version string (a.b.c)

if(NOT DEFINED SOURCE_DIR OR NOT DEFINED OUTPUT_FILE OR NOT DEFINED PROJECT_VERSION)
    message(FATAL_ERROR "generate_build_info.cmake requires SOURCE_DIR, OUTPUT_FILE, and PROJECT_VERSION")
endif()

string(TIMESTAMP HDRGM_BUILD_NUMBER "%Y%m%d-%H%M%S")
string(TIMESTAMP HDRGM_BUILD_TIMESTAMP "%Y-%m-%d %H:%M:%S")

set(HDRGM_GIT_SHORT "unknown")
set(HDRGM_GIT_FULL "unknown")

find_package(Git QUIET)
if(Git_FOUND)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" rev-parse --short=7 HEAD
        WORKING_DIRECTORY "${SOURCE_DIR}"
        RESULT_VARIABLE _git_short_rc
        OUTPUT_VARIABLE _git_short_out
        ERROR_QUIET
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD
        WORKING_DIRECTORY "${SOURCE_DIR}"
        RESULT_VARIABLE _git_full_rc
        OUTPUT_VARIABLE _git_full_out
        ERROR_QUIET
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    if(_git_short_rc EQUAL 0 AND NOT _git_short_out STREQUAL "")
        set(HDRGM_GIT_SHORT "${_git_short_out}")
        if(_git_full_rc EQUAL 0 AND NOT _git_full_out STREQUAL "")
            set(HDRGM_GIT_FULL "${_git_full_out}")
        else()
            set(HDRGM_GIT_FULL "${_git_short_out}")
        endif()

        # Check whether tracked files have uncommitted modifications.
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" status --porcelain --untracked-files=no
            WORKING_DIRECTORY "${SOURCE_DIR}"
            RESULT_VARIABLE _git_status_rc
            OUTPUT_VARIABLE _git_status_out
            ERROR_QUIET
            OUTPUT_STRIP_TRAILING_WHITESPACE
        )
        if(_git_status_rc EQUAL 0 AND NOT _git_status_out STREQUAL "")
            set(HDRGM_GIT_SHORT "${HDRGM_GIT_SHORT}-dirty")
            set(HDRGM_GIT_FULL "${HDRGM_GIT_FULL}-dirty")
        endif()
    endif()
endif()

set(HDRGM_FULL_LABEL "${PROJECT_VERSION} (build ${HDRGM_BUILD_NUMBER}, ${HDRGM_GIT_SHORT})")

get_filename_component(_out_dir "${OUTPUT_FILE}" DIRECTORY)
file(MAKE_DIRECTORY "${_out_dir}")

file(WRITE "${OUTPUT_FILE}" "// Auto-generated at build time by cmake/generate_build_info.cmake. Do not edit.
#include \"build_info.h\"

namespace hdrgm {
namespace build_info {

const char* versionString() { return \"${PROJECT_VERSION}\"; }
const char* buildNumber() { return \"${HDRGM_BUILD_NUMBER}\"; }
const char* buildTimestamp() { return \"${HDRGM_BUILD_TIMESTAMP}\"; }
const char* gitCommitShort() { return \"${HDRGM_GIT_SHORT}\"; }
const char* gitCommitFull() { return \"${HDRGM_GIT_FULL}\"; }
const char* fullVersionLabel() { return \"${HDRGM_FULL_LABEL}\"; }

}  // namespace build_info
}  // namespace hdrgm
")
