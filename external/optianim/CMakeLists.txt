cmake_minimum_required(VERSION 3.16)
project(OptiAnim LANGUAGES CXX)

add_library(OptiAnim STATIC
    Opti_Anim.cpp
    Opti_Anim_Sweep.cpp
    Opti_Anim_Combat.cpp
)
add_library(OptiAnim::OptiAnim ALIAS OptiAnim)

target_compile_features(OptiAnim PUBLIC cxx_std_20)
set_target_properties(OptiAnim PROPERTIES CXX_EXTENSIONS OFF)
target_include_directories(OptiAnim PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
