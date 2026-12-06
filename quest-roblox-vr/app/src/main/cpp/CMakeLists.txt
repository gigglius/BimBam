cmake_minimum_required(VERSION 3.22.1)
project(bimbam C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(OpenXR REQUIRED CONFIG)

add_library(native_app_glue STATIC ${ANDROID_NDK}/sources/android/native_app_glue/android_native_app_glue.c)
target_include_directories(native_app_glue PUBLIC ${ANDROID_NDK}/sources/android/native_app_glue)

# Lua 5.1 is compiled as C++ so script errors unwind with exceptions instead of longjmp.
file(GLOB LUA_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/third_party/lua51/*.c)
list(FILTER LUA_SOURCES EXCLUDE REGEX "/(lua|luac|print)\\.c$")
set_source_files_properties(${LUA_SOURCES} PROPERTIES LANGUAGE CXX)

file(GLOB ENGINE_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/engine/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/render/*.cpp)

add_library(bimbam SHARED
    platform/android_main.cpp
    ${ENGINE_SOURCES}
    ${LUA_SOURCES}
    third_party/pugixml/pugixml.cpp
    third_party/miniz/miniz.c)

target_compile_definitions(bimbam PRIVATE XR_USE_PLATFORM_ANDROID XR_USE_GRAPHICS_API_OPENGL_ES)
target_link_options(bimbam PRIVATE -u ANativeActivity_onCreate)
target_link_libraries(bimbam native_app_glue OpenXR::openxr_loader android log EGL GLESv3)
