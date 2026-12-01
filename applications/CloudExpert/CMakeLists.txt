cmake_minimum_required(VERSION 3.12)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(CloudExpert LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 11)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    find_package(Easy3D 3.0 CONFIG REQUIRED)
    set(CMAKE_INSTALL_RPATH "${Easy3D_LIBRARY_DIRS}")
endif()

add_library(CloudExpert_core STATIC
        cloud_document.cpp
        lod.cpp
        native_format.cpp
        potree.cpp
        spatial_store.cpp
        )
target_include_directories(CloudExpert_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(CloudExpert_core PUBLIC
        easy3d::core
        easy3d::fileio
        easy3d::util
        )
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    find_path(CLOUDEXPERT_JSON_INCLUDE_DIR nlohmann/json.hpp)
    if(NOT CLOUDEXPERT_JSON_INCLUDE_DIR)
        message(FATAL_ERROR "CloudExpert requires the nlohmann JSON headers")
    endif()
    target_include_directories(CloudExpert_core PRIVATE "${CLOUDEXPERT_JSON_INCLUDE_DIR}")
else()
    target_include_directories(CloudExpert_core PRIVATE "${PROJECT_SOURCE_DIR}/3rd_party")
endif()

# Brotli is optional: without it, Brotli-compressed Potree nodes are reported as unsupported.
find_package(Brotli CONFIG QUIET)
if(TARGET Brotli::decoder)
    target_link_libraries(CloudExpert_core PRIVATE Brotli::decoder)
    target_compile_definitions(CloudExpert_core PRIVATE CLOUDEXPERT_HAVE_BROTLI)
else()
    find_package(PkgConfig QUIET)
    if(PKG_CONFIG_FOUND)
        pkg_check_modules(CLOUDEXPERT_BROTLI QUIET libbrotlidec)
    endif()
    if(CLOUDEXPERT_BROTLI_FOUND)
        target_include_directories(CloudExpert_core PRIVATE ${CLOUDEXPERT_BROTLI_INCLUDE_DIRS})
        target_link_libraries(CloudExpert_core PRIVATE ${CLOUDEXPERT_BROTLI_LINK_LIBRARIES})
        target_compile_options(CloudExpert_core PRIVATE ${CLOUDEXPERT_BROTLI_CFLAGS_OTHER})
        target_compile_definitions(CloudExpert_core PRIVATE CLOUDEXPERT_HAVE_BROTLI)
    else()
        message(STATUS "CloudExpert: Brotli decoder not found; Brotli-compressed Potree data will not be supported")
    endif()
endif()

add_executable(CloudExpert main.cpp cloud_viewer.cpp)
target_link_libraries(CloudExpert PRIVATE
        CloudExpert_core
        easy3d::algo
        easy3d::viewer
        )
set_target_properties(CloudExpert PROPERTIES FOLDER "applications")

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    install(TARGETS CloudExpert RUNTIME DESTINATION bin)
elseif(Easy3D_BUILD_TESTS)
    add_subdirectory(tests)
endif()
