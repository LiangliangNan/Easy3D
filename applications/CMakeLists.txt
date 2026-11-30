add_subdirectory(Mapple)
add_subdirectory(CloudExpert)

add_subdirectory(FigureMaker)

if(Easy3D_ENABLE_VULKAN)
    add_subdirectory(VulkanViewer)
endif()
