cmake_minimum_required(VERSION 3.18)
cmake_policy(SET CMP0091 NEW)

project(HDRGainMapExporterOFX VERSION 0.2.0 LANGUAGES C CXX)
if(APPLE)
    enable_language(OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(MSVC)
    # Match prebuilt libjpeg-turbo (/MD) and DaVinci Resolve OFX host runtime.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
endif()

option(HDRGM_BUILD_TESTS "Build standalone C++ pipeline verification CLI" ON)

# -----------------------------------------------------------------------------
# Locate static libjpeg-turbo (Option A: fully static linkage into .ofx binary)
# -----------------------------------------------------------------------------
set(JPEG_ROOT "" CACHE PATH "Install prefix containing include/jpeglib.h and static libjpeg")

set(_JPEG_SEARCH_PREFIXES)
if(JPEG_ROOT)
    list(APPEND _JPEG_SEARCH_PREFIXES "${JPEG_ROOT}")
endif()
if(WIN32)
    list(APPEND _JPEG_SEARCH_PREFIXES
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/prebuilt/win64"
        "C:/msvcinstalls")
elseif(APPLE)
    list(APPEND _JPEG_SEARCH_PREFIXES
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/prebuilt/macos"
        "$ENV{HOME}/uhdr-deps"
        "/opt/homebrew/opt/jpeg-turbo"
        "/usr/local/opt/jpeg-turbo")
endif()

find_path(JPEG_STATIC_INCLUDE_DIR
    NAMES jpeglib.h
    PATHS ${_JPEG_SEARCH_PREFIXES}
    PATH_SUFFIXES include
)

if(WIN32)
    find_library(JPEG_STATIC_LIBRARY
        NAMES jpeg-static libjpeg-static
        PATHS ${_JPEG_SEARCH_PREFIXES}
        PATH_SUFFIXES lib lib64
    )
else()
    find_library(JPEG_STATIC_LIBRARY
        NAMES libjpeg.a
        PATHS ${_JPEG_SEARCH_PREFIXES}
        PATH_SUFFIXES lib lib64
    )
endif()

if(NOT JPEG_STATIC_INCLUDE_DIR OR NOT JPEG_STATIC_LIBRARY)
    message(FATAL_ERROR
        "Static libjpeg-turbo not found!\n"
        "  JPEG_STATIC_INCLUDE_DIR = ${JPEG_STATIC_INCLUDE_DIR}\n"
        "  JPEG_STATIC_LIBRARY     = ${JPEG_STATIC_LIBRARY}\n"
        "Please pass -DJPEG_ROOT=<prefix> (e.g. C:/msvcinstalls on Windows or ~/uhdr-deps on macOS).")
endif()
message(STATUS "Using static libjpeg-turbo: ${JPEG_STATIC_LIBRARY} (headers: ${JPEG_STATIC_INCLUDE_DIR})")

find_package(Threads REQUIRED)

# -----------------------------------------------------------------------------
# Vendored patched libultrahdr (static library, hidden symbols, XMP + ISO 21496-1)
# -----------------------------------------------------------------------------
set(UHDR_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libultrahdr")

file(GLOB_RECURSE UHDR_IMAGEIO_SRCS
    "${UHDR_ROOT}/third_party/image_io/src/*.cc"
)
add_library(uhdr_image_io STATIC ${UHDR_IMAGEIO_SRCS})
target_include_directories(uhdr_image_io PRIVATE
    "${UHDR_ROOT}/third_party/image_io/includes"
    "${UHDR_ROOT}/third_party/image_io/src/modp_b64"
    "${UHDR_ROOT}/third_party/image_io/src/modp_b64/modp_b64"
)
set_target_properties(uhdr_image_io PROPERTIES
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES
)

file(GLOB UHDR_CORE_SRCS "${UHDR_ROOT}/lib/src/*.cpp")

# Enable ARM NEON kernels on Apple Silicon / AArch64 (single-arch arm64 builds)
set(_ENABLE_ARM_NEON OFF)
if(APPLE)
    if(CMAKE_OSX_ARCHITECTURES STREQUAL "arm64")
        set(_ENABLE_ARM_NEON ON)
    elseif(NOT CMAKE_OSX_ARCHITECTURES AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64)$")
        set(_ENABLE_ARM_NEON ON)
    endif()
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64|ARM64)$")
    set(_ENABLE_ARM_NEON ON)
endif()

if(_ENABLE_ARM_NEON)
    file(GLOB UHDR_NEON_SRCS "${UHDR_ROOT}/lib/src/dsp/arm/*.cpp")
    list(APPEND UHDR_CORE_SRCS ${UHDR_NEON_SRCS})
endif()

add_library(uhdr_static STATIC ${UHDR_CORE_SRCS})
target_compile_definitions(uhdr_static PRIVATE
    UHDR_WRITE_XMP
    UHDR_WRITE_ISO
    $<$<BOOL:${_ENABLE_ARM_NEON}>:UHDR_ENABLE_INTRINSICS>
)
if(MSVC)
    target_compile_definitions(uhdr_static PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
    target_compile_options(uhdr_static PRIVATE /wd4244 /wd4267 /wd4305 /wd4838 /wd26812)
else()
    target_compile_options(uhdr_static PRIVATE -ffunction-sections -fdata-sections)
endif()
target_include_directories(uhdr_static
    PUBLIC "${UHDR_ROOT}"
    PRIVATE
        "${UHDR_ROOT}/lib/include"
        "${UHDR_ROOT}/third_party/image_io/includes"
        "${JPEG_STATIC_INCLUDE_DIR}"
)
target_link_libraries(uhdr_static PRIVATE uhdr_image_io "${JPEG_STATIC_LIBRARY}" Threads::Threads)
set_target_properties(uhdr_static PROPERTIES
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES
)

# -----------------------------------------------------------------------------
# Vendored Exiv2 (static library, zero external deps: BMFF/CR3/HEIC/RAW/JPEG/TIFF)
# -----------------------------------------------------------------------------
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(EXIV2_ENABLE_BMFF ON CACHE BOOL "" FORCE)
set(EXIV2_ENABLE_BROTLI OFF CACHE BOOL "" FORCE)
set(EXIV2_ENABLE_XMP OFF CACHE BOOL "" FORCE)
set(EXIV2_ENABLE_PNG OFF CACHE BOOL "" FORCE)
set(EXIV2_ENABLE_NLS OFF CACHE BOOL "" FORCE)
set(EXIV2_ENABLE_LENSDATA ON CACHE BOOL "" FORCE)
set(EXIV2_ENABLE_DYNAMIC_RUNTIME ON CACHE BOOL "" FORCE)
set(EXIV2_ENABLE_WEBREADY OFF CACHE BOOL "" FORCE)
set(EXIV2_ENABLE_CURL OFF CACHE BOOL "" FORCE)
set(EXIV2_ENABLE_VIDEO OFF CACHE BOOL "" FORCE)
set(EXIV2_ENABLE_INIH OFF CACHE BOOL "" FORCE)
set(EXIV2_ENABLE_FILESYSTEM_ACCESS ON CACHE BOOL "" FORCE)
set(EXIV2_BUILD_SAMPLES OFF CACHE BOOL "" FORCE)
set(EXIV2_BUILD_EXIV2_COMMAND OFF CACHE BOOL "" FORCE)
set(EXIV2_BUILD_UNIT_TESTS OFF CACHE BOOL "" FORCE)
set(EXIV2_BUILD_FUZZ_TESTS OFF CACHE BOOL "" FORCE)
set(EXIV2_BUILD_DOC OFF CACHE BOOL "" FORCE)

add_subdirectory(third_party/exiv2 EXCLUDE_FROM_ALL)
set_target_properties(exiv2lib exiv2lib_int PROPERTIES
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES
)

# -----------------------------------------------------------------------------
# Vendored OpenFX 1.4 Support C++ Library
# -----------------------------------------------------------------------------
set(OFX_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/openfx")
set(OFX_SUPPORT_SRCS
    "${OFX_ROOT}/Support/Library/ofxsCore.cpp"
    "${OFX_ROOT}/Support/Library/ofxsImageEffect.cpp"
    "${OFX_ROOT}/Support/Library/ofxsInteract.cpp"
    "${OFX_ROOT}/Support/Library/ofxsLog.cpp"
    "${OFX_ROOT}/Support/Library/ofxsMultiThread.cpp"
    "${OFX_ROOT}/Support/Library/ofxsParams.cpp"
    "${OFX_ROOT}/Support/Library/ofxsProperty.cpp"
    "${OFX_ROOT}/Support/Library/ofxsPropertyValidation.cpp"
)
add_library(ofxs_support STATIC ${OFX_SUPPORT_SRCS})
target_include_directories(ofxs_support PUBLIC
    "${OFX_ROOT}/OpenFX-1.4/include"
    "${OFX_ROOT}/Support/include"
)
if(MSVC)
    target_compile_definitions(ofxs_support PUBLIC WINDOWS NOMINMAX _CRT_SECURE_NO_WARNINGS)
    target_compile_options(ofxs_support PRIVATE /wd4244 /wd4267 /wd4996)
else()
    target_compile_options(ofxs_support PRIVATE -Wno-deprecated-declarations)
endif()
set_target_properties(ofxs_support PROPERTIES
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES
)

# -----------------------------------------------------------------------------
# Version & Build Metadata (SemVer a.b.c, per-build second timestamp, Git SHA)
# -----------------------------------------------------------------------------
set(HDRGM_GENERATED_DIR "${CMAKE_BINARY_DIR}/generated")
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/version_config.h.in"
    "${HDRGM_GENERATED_DIR}/version_config.h"
    @ONLY
)

string(TIMESTAMP HDRGM_PLIST_BUILD_VERSION "%Y%m%d.%H%M%S")

set(HDRGM_BUILD_INFO_CPP "${HDRGM_GENERATED_DIR}/build_info.cpp")
# Including an uncreated sentinel in OUTPUT guarantees build_info.cpp is refreshed
# on every build without re-running CMake configure or recompiling other sources.
add_custom_command(
    OUTPUT
        "${HDRGM_BUILD_INFO_CPP}"
        "${HDRGM_GENERATED_DIR}/_always_refresh_build_info.stamp"
    COMMAND ${CMAKE_COMMAND}
        "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
        "-DOUTPUT_FILE=${HDRGM_BUILD_INFO_CPP}"
        "-DPROJECT_VERSION=${PROJECT_VERSION}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/generate_build_info.cmake"
    COMMENT "Updating build timestamp and Git commit info"
    VERBATIM
)

add_library(hdrgm_build_info STATIC
    src/build_info.h
    "${HDRGM_BUILD_INFO_CPP}"
)
target_include_directories(hdrgm_build_info PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${HDRGM_GENERATED_DIR}"
)
if(MSVC)
    target_compile_options(hdrgm_build_info PRIVATE /utf-8)
endif()
set_target_properties(hdrgm_build_info PROPERTIES
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES
)

# -----------------------------------------------------------------------------
# Core Color Pipeline + UltraHDR Exporter Library (reused by OFX plugins & tests)
# -----------------------------------------------------------------------------
add_library(hdrgm_core STATIC
    src/color_pipeline.h
    src/color_pipeline.cpp
    src/exif_metadata.h
    src/exif_metadata.cpp
    src/preview_overlay.h
    src/preview_overlay.cpp
    src/uhdr_exporter.h
    src/uhdr_exporter.cpp
)
target_include_directories(hdrgm_core
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src"
    PRIVATE "${CMAKE_BINARY_DIR}"
)
target_link_libraries(hdrgm_core PUBLIC hdrgm_build_info uhdr_static Threads::Threads PRIVATE Exiv2::exiv2lib)
if(MSVC)
    target_compile_definitions(hdrgm_core PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
    target_compile_options(hdrgm_core PRIVATE /utf-8)
endif()
set_target_properties(hdrgm_core PROPERTIES
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES
)

# -----------------------------------------------------------------------------
# OpenFX Plugin Targets -> English & Simplified Chinese bundles (side-by-side)
# -----------------------------------------------------------------------------
set(OFX_PLUGIN_SRCS
    src/i18n.h
    src/plugin.h
    src/plugin.cpp
    src/frame_cache.h
    src/frame_cache.cpp
    src/file_dialog.h
    src/main_thread_dispatch.h
)
if(WIN32)
    list(APPEND OFX_PLUGIN_SRCS
        src/file_dialog_win.cpp
        src/main_thread_dispatch_win.cpp
    )
elseif(APPLE)
    list(APPEND OFX_PLUGIN_SRCS
        src/file_dialog_mac.mm
        src/main_thread_dispatch_mac.mm
    )
endif()

function(add_hdrgm_ofx_target TARGET_NAME BUNDLE_NAME LANG_ZH)
    set(_target_srcs ${OFX_PLUGIN_SRCS})
    if(WIN32)
        if(LANG_ZH)
            set(HDRGM_RC_DESCRIPTION "HDR GainMap Exporter OpenFX Plugin (Simplified Chinese)")
        else()
            set(HDRGM_RC_DESCRIPTION "HDR GainMap Exporter OpenFX Plugin (English)")
        endif()
        set(HDRGM_BUNDLE_NAME "${BUNDLE_NAME}")
        set(_rc_file "${HDRGM_GENERATED_DIR}/${BUNDLE_NAME}_version.rc")
        configure_file(
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/plugin_version.rc.in"
            "${_rc_file}"
            @ONLY
        )
        list(APPEND _target_srcs "${_rc_file}")
    endif()

    add_library(${TARGET_NAME} MODULE ${_target_srcs})
    target_link_libraries(${TARGET_NAME} PRIVATE hdrgm_core ofxs_support)
    target_compile_definitions(${TARGET_NAME} PRIVATE HDRGM_LANG_ZH=${LANG_ZH})

    set(OFX_BUNDLE_ROOT "${CMAKE_BINARY_DIR}/${BUNDLE_NAME}.ofx.bundle")
    set(OFX_BUNDLE_LICENSES_DIR "${OFX_BUNDLE_ROOT}/Contents/Resources/licenses")

    if(WIN32)
        target_link_libraries(${TARGET_NAME} PRIVATE ole32 shell32 uuid)
        if(MSVC)
            target_compile_options(${TARGET_NAME} PRIVATE /utf-8)
        endif()
        set(OFX_BUNDLE_BIN_DIR "${OFX_BUNDLE_ROOT}/Contents/Win64")
    elseif(APPLE)
        target_link_libraries(${TARGET_NAME} PRIVATE "-framework AppKit" "-framework Foundation")
        set(OFX_BUNDLE_BIN_DIR "${OFX_BUNDLE_ROOT}/Contents/MacOS")
        target_link_options(${TARGET_NAME} PRIVATE
            "-Wl,-exported_symbol,_OfxGetNumberOfPlugins"
            "-Wl,-exported_symbol,_OfxGetPlugin"
        )
        if(LANG_ZH)
            set(HDRGM_BUNDLE_REGION "zh-Hans")
            set(HDRGM_BUNDLE_IDENTIFIER "com.hdrgm.GainMapExporter.zh")
        else()
            set(HDRGM_BUNDLE_REGION "en")
            set(HDRGM_BUNDLE_IDENTIFIER "com.hdrgm.GainMapExporter")
        endif()
        set(HDRGM_BUNDLE_NAME "${BUNDLE_NAME}")
        set(HDRGM_BUNDLE_EXECUTABLE "${BUNDLE_NAME}.ofx")
        configure_file(
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Info.plist.in"
            "${OFX_BUNDLE_ROOT}/Contents/Info.plist"
            @ONLY
        )
    else()
        set(OFX_BUNDLE_BIN_DIR "${OFX_BUNDLE_ROOT}/Contents/Linux-x86-64")
    endif()

    set_target_properties(${TARGET_NAME} PROPERTIES
        OUTPUT_NAME "${BUNDLE_NAME}"
        PREFIX ""
        SUFFIX ".ofx"
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN YES
        LIBRARY_OUTPUT_DIRECTORY "${OFX_BUNDLE_BIN_DIR}"
        RUNTIME_OUTPUT_DIRECTORY "${OFX_BUNDLE_BIN_DIR}"
        LIBRARY_OUTPUT_DIRECTORY_RELEASE "${OFX_BUNDLE_BIN_DIR}"
        RUNTIME_OUTPUT_DIRECTORY_RELEASE "${OFX_BUNDLE_BIN_DIR}"
        LIBRARY_OUTPUT_DIRECTORY_DEBUG "${OFX_BUNDLE_BIN_DIR}"
        RUNTIME_OUTPUT_DIRECTORY_DEBUG "${OFX_BUNDLE_BIN_DIR}"
    )

    # Package open-source license and attribution notices into each binary bundle.
    add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${OFX_BUNDLE_LICENSES_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
            "${CMAKE_CURRENT_SOURCE_DIR}/NOTICE.md"
            "${CMAKE_CURRENT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md"
            "${OFX_BUNDLE_LICENSES_DIR}/"
        COMMENT "Copying open-source license notices into ${BUNDLE_NAME}.ofx.bundle"
    )
endfunction()

add_hdrgm_ofx_target(HDRGainMapExporter HDRGainMapExporter 0)
add_hdrgm_ofx_target(HDRGainMapExporter_ZH HDRGainMapExporter_ZH 1)

# -----------------------------------------------------------------------------
# Standalone Verification Test CLI
# -----------------------------------------------------------------------------
if(HDRGM_BUILD_TESTS)
    add_executable(test_pipeline tests/test_pipeline.cpp)
    target_link_libraries(test_pipeline PRIVATE hdrgm_core)
    if(MSVC)
        target_compile_definitions(test_pipeline PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
        target_compile_options(test_pipeline PRIVATE /utf-8)
    endif()
endif()
