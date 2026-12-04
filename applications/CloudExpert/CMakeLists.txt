cmake_minimum_required(VERSION 3.12)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(CloudExpert LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 11)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    find_package(Easy3D 3.0 CONFIG REQUIRED)
    set(CMAKE_INSTALL_RPATH "${Easy3D_LIBRARY_DIRS}")
endif()

# The viewer and its test are compiled from these sources directly; there is no separate
# CloudExpert library in the build tree.
set(CLOUDEXPERT_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
set(CLOUDEXPERT_SOURCES
        "${CLOUDEXPERT_DIR}/cloud_document.cpp"
        "${CLOUDEXPERT_DIR}/lod.cpp"
        "${CLOUDEXPERT_DIR}/native_format.cpp"
        "${CLOUDEXPERT_DIR}/potree.cpp"
        "${CLOUDEXPERT_DIR}/spatial_store.cpp"
        )

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    find_path(CLOUDEXPERT_JSON_INCLUDE_DIR nlohmann/json.hpp)
    if(NOT CLOUDEXPERT_JSON_INCLUDE_DIR)
        message(FATAL_ERROR "CloudExpert requires the nlohmann JSON headers")
    endif()
else()
    set(CLOUDEXPERT_JSON_INCLUDE_DIR "${PROJECT_SOURCE_DIR}/3rd_party")
endif()

# Brotli is optional: without it, Brotli-compressed Potree nodes are reported as unsupported.
set(CLOUDEXPERT_BROTLI_LIBS "")
set(CLOUDEXPERT_BROTLI_INCLUDES "")
set(CLOUDEXPERT_BROTLI_OPTS "")
set(CLOUDEXPERT_BROTLI_DEFS "")
find_package(Brotli CONFIG QUIET)
if(TARGET Brotli::decoder)
    list(APPEND CLOUDEXPERT_BROTLI_LIBS Brotli::decoder)
    list(APPEND CLOUDEXPERT_BROTLI_DEFS CLOUDEXPERT_HAVE_BROTLI)
else()
    find_package(PkgConfig QUIET)
    if(PKG_CONFIG_FOUND)
        pkg_check_modules(CLOUDEXPERT_BROTLI_DECODER QUIET libbrotlidec)
    endif()
    if(CLOUDEXPERT_BROTLI_DECODER_FOUND)
        list(APPEND CLOUDEXPERT_BROTLI_INCLUDES ${CLOUDEXPERT_BROTLI_DECODER_INCLUDE_DIRS})
        list(APPEND CLOUDEXPERT_BROTLI_LIBS ${CLOUDEXPERT_BROTLI_DECODER_LINK_LIBRARIES})
        list(APPEND CLOUDEXPERT_BROTLI_OPTS ${CLOUDEXPERT_BROTLI_DECODER_CFLAGS_OTHER})
        list(APPEND CLOUDEXPERT_BROTLI_DEFS CLOUDEXPERT_HAVE_BROTLI)
    else()
        message(STATUS "CloudExpert: Brotli decoder not found; Brotli-compressed Potree data will not be supported")
    endif()
endif()

# Shared build settings for every CloudExpert executable (the viewer and its test).
function(cloudexpert_configure target)
    target_include_directories(${target} PRIVATE "${CLOUDEXPERT_DIR}" "${CLOUDEXPERT_JSON_INCLUDE_DIR}")
    target_link_libraries(${target} PRIVATE
            easy3d::core
            easy3d::fileio
            easy3d::util
            ${CLOUDEXPERT_BROTLI_LIBS}
            )
    if(CLOUDEXPERT_BROTLI_INCLUDES)
        target_include_directories(${target} PRIVATE ${CLOUDEXPERT_BROTLI_INCLUDES})
    endif()
    if(CLOUDEXPERT_BROTLI_OPTS)
        target_compile_options(${target} PRIVATE ${CLOUDEXPERT_BROTLI_OPTS})
    endif()
    if(CLOUDEXPERT_BROTLI_DEFS)
        target_compile_definitions(${target} PRIVATE ${CLOUDEXPERT_BROTLI_DEFS})
    endif()
endfunction()

add_executable(CloudExpert main.cpp cloud_viewer.cpp ${CLOUDEXPERT_SOURCES})
cloudexpert_configure(CloudExpert)
target_link_libraries(CloudExpert PRIVATE
        easy3d::algo
        easy3d::viewer
        )
set_target_properties(CloudExpert PROPERTIES FOLDER "applications")

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    install(TARGETS CloudExpert RUNTIME DESTINATION bin)
elseif(Easy3D_BUILD_TESTS)
    add_subdirectory(tests)
endif()
