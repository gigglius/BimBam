cmake_minimum_required(VERSION 3.22.1)
project(bimbam_vr_bridge LANGUAGES CXX)

add_library(bimbam_vr_bridge SHARED VrRuntimeProbe.cpp)

target_compile_features(bimbam_vr_bridge PRIVATE cxx_std_17)
target_compile_options(bimbam_vr_bridge PRIVATE -Wall -Wextra -Werror)
target_link_libraries(bimbam_vr_bridge PRIVATE dl log)
