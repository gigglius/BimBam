cmake_minimum_required(VERSION 3.22.1)
project(bimbam_vr_bridge LANGUAGES C CXX)

include(FetchContent)
set(BUILD_LOADER ON CACHE BOOL "" FORCE)
set(DYNAMIC_LOADER ON CACHE BOOL "" FORCE)
set(BUILD_API_LAYERS OFF CACHE BOOL "" FORCE)
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(BUILD_CONFORMANCE_TESTS OFF CACHE BOOL "" FORCE)
set(BUILD_SPECIFICATION OFF CACHE BOOL "" FORCE)
set(BUILD_ALL_EXTENSIONS OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    openxr_sdk_source
    GIT_REPOSITORY https://github.com/KhronosGroup/OpenXR-SDK-Source.git
    GIT_TAG release-1.1.50
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(openxr_sdk_source)

find_library(VULKAN_LIBRARY vulkan REQUIRED)
find_library(ANDROID_LIBRARY android REQUIRED)
find_library(LOG_LIBRARY log REQUIRED)
find_program(GLSLC glslc
    HINTS
        "${ANDROID_NDK}/shader-tools/linux-x86_64"
        "${CMAKE_ANDROID_NDK}/shader-tools/linux-x86_64"
    REQUIRED
)
set(DIAG_SHADER_DIR "${CMAKE_CURRENT_BINARY_DIR}/diagnostic_shaders")
file(MAKE_DIRECTORY "${DIAG_SHADER_DIR}")
add_custom_command(
    OUTPUT "${DIAG_SHADER_DIR}/diag_vert.h"
    COMMAND "${GLSLC}" -mfmt=c -fshader-stage=vert
            "${CMAKE_CURRENT_SOURCE_DIR}/diagnostic.vert"
            -o "${DIAG_SHADER_DIR}/diag_vert.h"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/diagnostic.vert"
    VERBATIM
)
add_custom_command(
    OUTPUT "${DIAG_SHADER_DIR}/diag_frag.h"
    COMMAND "${GLSLC}" -mfmt=c -fshader-stage=frag
            "${CMAKE_CURRENT_SOURCE_DIR}/diagnostic.frag"
            -o "${DIAG_SHADER_DIR}/diag_frag.h"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/diagnostic.frag"
    VERBATIM
)
add_custom_target(bimbam_diagnostic_shaders
    DEPENDS "${DIAG_SHADER_DIR}/diag_vert.h" "${DIAG_SHADER_DIR}/diag_frag.h"
)

add_library(bimbam_vr_bridge SHARED
    VrRuntimeProbe.cpp
    OpenXrSession.cpp
    "${DIAG_SHADER_DIR}/diag_vert.h"
    "${DIAG_SHADER_DIR}/diag_frag.h"
)
add_dependencies(bimbam_vr_bridge bimbam_diagnostic_shaders)
target_include_directories(bimbam_vr_bridge PRIVATE "${DIAG_SHADER_DIR}")
target_compile_features(bimbam_vr_bridge PRIVATE cxx_std_17)
target_compile_definitions(bimbam_vr_bridge PRIVATE
    XR_USE_PLATFORM_ANDROID
    XR_USE_GRAPHICS_API_VULKAN
)
target_compile_options(bimbam_vr_bridge PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(bimbam_vr_bridge PRIVATE
    OpenXR::openxr_loader
    ${VULKAN_LIBRARY}
    ${ANDROID_LIBRARY}
    ${LOG_LIBRARY}
)
