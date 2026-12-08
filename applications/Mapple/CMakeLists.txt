get_filename_component(name ${CMAKE_CURRENT_SOURCE_DIR} NAME)

add_executable(${name}
        main.cpp
        mapple_viewer.h
        mapple_viewer.cpp
        settings.h
        settings.cpp
        imgui_layer.h
        imgui_layer.cpp
        camera_path/keyframe_timeline.h
        camera_path/keyframe_timeline.cpp
        camera_path/camera_path_io.h
        camera_path/camera_path_io.cpp
        camera_path/camera_path.h
        camera_path/camera_path.cpp
        camera_path/keyframe_editor.h
        camera_path/keyframe_editor.cpp
        camera_path/keyframe_gizmo.h
        camera_path/keyframe_gizmo.cpp
        camera_path/generated_path.h
        ui/menu.cpp
        ui/panels.cpp
        ui/process.cpp
        ui/snapshot.cpp
        ui/animation.cpp
        ui/path_generation.cpp
        ui/properties.cpp
        )
set_target_properties(${name} PROPERTIES FOLDER "applications")
target_include_directories(${name} PRIVATE ${Easy3D_INCLUDE_DIR})
target_link_libraries(${name} PRIVATE
        3rd_imgui
        easy3d::algo
        easy3d::core
        easy3d::gui
        easy3d::renderer
        easy3d::util
        easy3d::viewer
        )

if (TARGET easy3d::algo_ext)
    # Adds the CGAL-backed commands (clipping/splitting/slicing) and defines HAS_CGAL.
    target_link_libraries(${name} PRIVATE easy3d::algo_ext)
endif ()

if (Easy3D_HAS_FFMPEG AND TARGET easy3d::video)
    # Records the camera path into a video file; defines HAS_FFMPEG for the sources.
    target_link_libraries(${name} PRIVATE easy3d::video)
endif ()

if (WIN32)
    # Windows takes the application icon from the executable's resources, so the
    # icon is compiled in here. macOS gets the same artwork from the .app bundle
    # built below (deploy/package_mapple.py wraps it again for a distributable).
    enable_language(RC)
    target_sources(${name} PRIVATE icons/Mapple.rc)
endif ()

file(GLOB MAPPLE_ICONS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/icons/*.png")

if (APPLE)
    # macOS takes an application's icon and Dock identity from its .app bundle, so the
    # build produces one and CLion or a command-line build gets the icon
    # without going through deploy/package_mapple.py. The toolbar/menu PNGs go into the
    # bundle's Resources, next to Mapple.icns, the standard place for an app's own files, so a
    # build-tree .app shows the icons as well. The packaged app adds the Easy3D resources to that
    # same folder (deploy/package_mapple.py), which a build tree does not carry at all.
    target_sources(${name} PRIVATE icons/Mapple.icns ${MAPPLE_ICONS})
    set_source_files_properties(icons/Mapple.icns PROPERTIES MACOSX_PACKAGE_LOCATION "Resources")
    set_source_files_properties(${MAPPLE_ICONS} PROPERTIES MACOSX_PACKAGE_LOCATION "Resources/icons")
    set(MAPPLE_VERSION "${Easy3D_VERSION_MAJOR}.${Easy3D_VERSION_MINOR}.${Easy3D_VERSION_PATCH}")
    set_target_properties(${name} PROPERTIES
            MACOSX_BUNDLE TRUE
            MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
            MACOSX_BUNDLE_ICON_FILE "Mapple.icns"
            MACOSX_BUNDLE_BUNDLE_NAME ${name}
            MACOSX_BUNDLE_GUI_IDENTIFIER "org.easy3d.${name}"
            MACOSX_BUNDLE_SHORT_VERSION_STRING "${MAPPLE_VERSION}"
            MACOSX_BUNDLE_BUNDLE_VERSION "${MAPPLE_VERSION}"
            )
else ()
    # No bundle elsewhere: one resources folder next to the executable, holding the PNGs
    # in resources/icons, the layout deploy/package_mapple.py also produces.
    set(MAPPLE_ICON_COPIES "")
    foreach (icon ${MAPPLE_ICONS})
        list(APPEND MAPPLE_ICON_COPIES COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${icon}" "$<TARGET_FILE_DIR:${name}>/resources/icons")
    endforeach ()
    add_custom_command(TARGET ${name} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${name}>/resources/icons"
            ${MAPPLE_ICON_COPIES}
            COMMENT "Copying Mapple icons"
            VERBATIM)
endif ()

target_compile_definitions(${name} PRIVATE "APP_TITLE=\"${name}\"")
