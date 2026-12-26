# The folders under src/ whose headers are included by name alone
# ("LandWorld.h", not "World/LandWorld.h"), so a file can move between them
# without its includers changing. For the program (../CMakeLists.txt) and the
# Linux checks (../tests/linux/CMakeLists.txt); win32-syntax.sh reads the
# foreach line below. src/Render is for "shaders/SpirV.h", src itself for "Ui/..." and
# "Utilities/...".
set(ROLLERCOASTERS_INCLUDE_FOLDERS "${CMAKE_CURRENT_LIST_DIR}")
foreach(folder App Edit Perf Render Render/Common Render/OpenGL Render/Vulkan Track World)
    list(APPEND ROLLERCOASTERS_INCLUDE_FOLDERS "${CMAKE_CURRENT_LIST_DIR}/${folder}")
endforeach()
