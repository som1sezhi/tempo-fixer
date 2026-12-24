# 3.13 required for target_sources() to resolve paths
# relative to current source dir
# 3.24 required for CMAKE_COMPILE_WARNING_AS_ERROR
cmake_minimum_required(VERSION 3.24)

project(tempo-fixer)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(OpenGL REQUIRED)
find_package(glad CONFIG REQUIRED)
find_package(SDL3 CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)
find_package(SDL3_mixer CONFIG REQUIRED)
find_package(FFTW3f CONFIG REQUIRED)

add_executable(tempo-fixer)

add_subdirectory(src)

target_link_libraries(tempo-fixer PRIVATE
    OpenGL::GL
    glad::glad
    SDL3::SDL3
    imgui::imgui
    SDL3_mixer::SDL3_mixer
    FFTW3::fftw3f
)

find_path(TINYCOLORMAP_INCLUDE_DIRS "tinycolormap.hpp" REQUIRED)
target_include_directories(tempo-fixer PRIVATE ${TINYCOLORMAP_INCLUDE_DIRS})

# TBB needed for std::execution::par on gcc
if(UNIX AND NOT APPLE)
    find_package(TBB CONFIG REQUIRED)
    target_link_libraries(tempo-fixer PRIVATE TBB::tbb)
    # TODO: handle clang?
endif()