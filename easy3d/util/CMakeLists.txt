set(module util)

find_package(Threads REQUIRED)
set(private_dependencies)
set(public_dependencies Threads::Threads)

set(${module}_headers
        dialogs.h
        file_system.h
        initializer.h
        line_stream.h
        logging.h
        progress.h
        resource.h
        setting.h
        signal.h
        stop_watch.h
        string.h
        timer.h
        tokenizer.h
        version.h
        )

set(${module}_sources
        file_system.cpp
        initializer.cpp
        logging.cpp
        progress.cpp
        resource.cpp
        setting.cpp
        stop_watch.cpp
        string.cpp
        version.cpp
        )

# The dialogs are implemented once per platform: the build compiles that platform's implementation and
# later applies what it needs (see the end of this file).
set(dialog_source)
set(dialog_definitions)
set(dialog_includes)
set(dialog_libraries)
if (APPLE)      # guaranteed to have
    set(dialog_source dialogs/dialogs_macos.cpp)
    # Objective-C++, which the compiler accepts when told the language.
    set_source_files_properties(${dialog_source} PROPERTIES COMPILE_OPTIONS "-x;objective-c++")
    set(dialog_libraries "-framework Cocoa" "-framework UniformTypeIdentifiers")
elseif (WIN32)  # guaranteed to have
    set(dialog_source dialogs/dialogs_win32.cpp)
    # No Windows library is linked for the dialogs: COM, the shell and the task dialog are reached
    # through entry points the implementation looks up at run time (see dialogs/dialogs_win32.cpp),
    # so the library loads in any process. A static import of TaskDialogIndirect() in particular
    # binds ordinal 345, an export only ComCtl32 v6 (reached through an application manifest) has,
    # which made the library unloadable everywhere else.
else ()
    set(dialog_source dialogs/dialogs_linux.cpp)
    # GTK draws the dialogs when its development files are installed, otherwise the desktop's helper
    # programs do (zenity or kdialog), so a build machine without a GUI toolkit still configures.
    find_package(PkgConfig QUIET)
    if (PkgConfig_FOUND)
        pkg_check_modules(GTK3 QUIET gtk+-3.0 gio-2.0)
    endif ()
    if (GTK3_FOUND)
        set(dialog_definitions EASY3D_WITH_GTK)
        set(dialog_includes ${GTK3_INCLUDE_DIRS})
        set(dialog_libraries ${GTK3_LIBRARIES})
        # Wayland parenting needs the Wayland client library; X11 parenting works without it.
        pkg_check_modules(WAYLAND_CLIENT QUIET wayland-client)
        if (WAYLAND_CLIENT_FOUND)
            list(APPEND dialog_definitions EASY3D_WITH_WAYLAND)
            list(APPEND dialog_includes ${WAYLAND_CLIENT_INCLUDE_DIRS})
            list(APPEND dialog_libraries ${WAYLAND_CLIENT_LIBRARIES})
        endif ()
        message(STATUS "Easy3D dialogs: using GTK3")
    else ()
        message(STATUS "Easy3D dialogs: GTK3 not found, using zenity or kdialog")
    endif ()
endif ()
list(APPEND ${module}_sources ${dialog_source})

add_module(${module} "${${module}_headers}" "${${module}_sources}" "${private_dependencies}" "${public_dependencies}")
if(NOT Easy3D_ENABLE_VULKAN)
    target_compile_definitions(easy3d_util PRIVATE EASY3D_RESOURCE_OPENGL)
endif()

# The resources directory
target_compile_definitions(easy3d_${module}
        PUBLIC
        "Easy3D_VERSION_MAJOR=${Easy3D_VERSION_MAJOR}"
        "Easy3D_VERSION_MINOR=${Easy3D_VERSION_MINOR}"
        "Easy3D_VERSION_PATCH=${Easy3D_VERSION_PATCH}"
        "Easy3D_VERSION_STRING=\"${Easy3D_VERSION_STRING}\""
        "Easy3D_VERSION_NUMBER=${Easy3D_VERSION_NUMBER}"
        ELPP_FEATURE_ALL
        ELPP_STL_LOGGING
        ELPP_THREAD_SAFE
        ELPP_NO_DEFAULT_LOG_FILE
        ELPP_DISABLE_DEFAULT_CRASH_HANDLING
        "$<BUILD_INTERFACE:Easy3D_RESOURCE_DIR=\"${Easy3D_ROOT}/resources\">"
        "$<INSTALL_INTERFACE:Easy3D_RESOURCE_DIR=\"${Easy3D_INSTALL_RESOURCE_DIR}\">"
        )

if (Easy3D_BUILD_SHARED_LIBS)
# We do want to export the symbols in easyloggingpp
    target_compile_definitions(easy3d_${module}
            PUBLIC ELPP_AS_DLL
            PRIVATE ELPP_EXPORT_SYMBOLS)
endif ()

### update EASY3D_VERSION_NR and EASY3D_RELEASE_DATE
file(READ "${CMAKE_CURRENT_LIST_DIR}/version.h" file_content)
string(REGEX REPLACE "EASY3D_VERSION_NR 10[0-9]0[0-9]0[0-9]" "EASY3D_VERSION_NR ${Easy3D_VERSION_NUMBER}" file_content "${file_content}")
string(TIMESTAMP TODAY "%Y%m%d")
string(REGEX REPLACE "EASY3D_RELEASE_DATE [0-9][0-9][0-9][0-9][0-9][0-9][0-9][0-9]" "EASY3D_RELEASE_DATE ${TODAY}" file_content "${file_content}")
file(WRITE ${CMAKE_CURRENT_LIST_DIR}/version.h "${file_content}")

install_module(${module})
# Install easylogging++.h to the installation directory
install(FILES "${Easy3D_THIRD_PARTY}/easyloggingpp/easylogging++.h"
        DESTINATION "${Easy3D_INSTALL_INCLUDE_DIR}/3rd_party/easyloggingpp")

# What the platform's implementation chosen above needs from the build.
if (dialog_definitions)
    target_compile_definitions(easy3d_${module} PRIVATE ${dialog_definitions})
endif ()
if (dialog_includes)
    target_include_directories(easy3d_${module} PRIVATE ${dialog_includes})
endif ()
if (dialog_libraries)
    target_link_libraries(easy3d_${module} PRIVATE ${dialog_libraries})
endif ()
