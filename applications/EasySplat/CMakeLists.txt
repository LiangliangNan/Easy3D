cmake_minimum_required(VERSION 3.12)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(EasySplat LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 11)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    find_package(Easy3D 3.0 CONFIG REQUIRED COMPONENTS viewer fileio core renderer util)
    set(CMAKE_INSTALL_RPATH "${Easy3D_LIBRARY_DIRS}")
endif()

add_executable(EasySplat
        main.cpp
        splat_model.h
        splat_model.cpp
        splat_math.h
        splat_math.cpp
        splat_renderer.h
        splat_renderer.cpp
        splat_viewer.h
        splat_viewer.cpp
        )

target_link_libraries(EasySplat PRIVATE
        easy3d::viewer
        easy3d::fileio
        easy3d::renderer
        easy3d::core
        easy3d::util
        )

if(DEFINED Easy3D_INCLUDE_DIR)
    target_include_directories(EasySplat PRIVATE ${Easy3D_INCLUDE_DIR})
endif()

set_target_properties(EasySplat PROPERTIES FOLDER "applications")
