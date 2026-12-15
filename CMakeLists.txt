# 3.13 required for target_sources() to resolve paths
# relative to current source dir
cmake_minimum_required(VERSION 3.13)

project(tempo-fixer)

find_package(OpenGL REQUIRED)
find_package(glad CONFIG REQUIRED)
find_package(SDL3 CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)

add_executable(tempo-fixer ${SRC_FILES})

add_subdirectory(src)

target_link_libraries(tempo-fixer PRIVATE
    OpenGL::GL
    glad::glad
    SDL3::SDL3
    imgui::imgui
)