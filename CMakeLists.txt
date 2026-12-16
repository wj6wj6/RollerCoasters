cmake_minimum_required(VERSION 3.25)
project(RollerCoasters VERSION 0.1.0 LANGUAGES C CXX)

if(NOT WIN32 OR NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC"
        OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "RollerCoasters needs Windows x64 with MSVC or clang-cl (Win32 input, the bundled OpenGL import libraries). Use the windows or clang preset.")
endif()

option(ROLLERCOASTERS_BUILD_TESTS "Build regression and integration checks" ON)
option(ROLLERCOASTERS_ANALYZE "Run MSVC static analysis on first-party C++" OFF)

add_library(project_options INTERFACE)
target_compile_features(project_options INTERFACE cxx_std_17)
target_compile_definitions(project_options INTERFACE
    _XKEYCHECK_H
    ROLLERCOASTERS_VERSION="${PROJECT_VERSION}")
target_compile_options(project_options INTERFACE /W3 /WX /utf-8)
if(ROLLERCOASTERS_ANALYZE)
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
        message(FATAL_ERROR "MSVC static analysis requires the analyze preset. Build Clang separately with the clang preset.")
    endif()
    target_compile_options(project_options INTERFACE /analyze /analyze:external-)
endif()

# OpenGL and GLU: the course's headers (include/GL) and import libraries (lib/).
add_library(opengl INTERFACE)
target_include_directories(opengl SYSTEM INTERFACE "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(opengl INTERFACE
    "${PROJECT_SOURCE_DIR}/lib/OpenGL32.Lib"
    "${PROJECT_SOURCE_DIR}/lib/GlU32.Lib")

# Generated third-party C is built separately from the first-party warning policy.
add_library(glad STATIC include/glad4.6/src/glad.c)
target_include_directories(glad SYSTEM PUBLIC "${PROJECT_SOURCE_DIR}/include/glad4.6/include")

# GLFW 3.4 (include/glfw-3.4, zlib licence): the window, its OpenGL context and
# the input. Built from source for Win32 only, outside the first-party warning
# policy like glad.
set(GLFW_DIR "${PROJECT_SOURCE_DIR}/include/glfw-3.4")
add_library(glfw STATIC
    ${GLFW_DIR}/src/context.c ${GLFW_DIR}/src/init.c ${GLFW_DIR}/src/input.c
    ${GLFW_DIR}/src/monitor.c ${GLFW_DIR}/src/platform.c ${GLFW_DIR}/src/vulkan.c
    ${GLFW_DIR}/src/window.c ${GLFW_DIR}/src/egl_context.c ${GLFW_DIR}/src/osmesa_context.c
    ${GLFW_DIR}/src/null_init.c ${GLFW_DIR}/src/null_monitor.c ${GLFW_DIR}/src/null_window.c
    ${GLFW_DIR}/src/null_joystick.c
    ${GLFW_DIR}/src/win32_init.c ${GLFW_DIR}/src/win32_joystick.c ${GLFW_DIR}/src/win32_module.c
    ${GLFW_DIR}/src/win32_monitor.c ${GLFW_DIR}/src/win32_time.c ${GLFW_DIR}/src/win32_thread.c
    ${GLFW_DIR}/src/win32_window.c ${GLFW_DIR}/src/wgl_context.c)
target_include_directories(glfw SYSTEM PUBLIC "${GLFW_DIR}/include")
target_compile_definitions(glfw PRIVATE _GLFW_WIN32 UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_link_libraries(glfw PRIVATE gdi32 user32 shell32)

# stb_image 2.30 (include/stb-2.30, public domain): decodes the PNG pictures of
# texture packs. Its implementation is one generated C file, outside the
# first-party warning policy like glad.
file(WRITE "${CMAKE_BINARY_DIR}/stb_image.c"
    "#define STB_IMAGE_IMPLEMENTATION\n#define STBI_ONLY_PNG\n#define STBI_NO_STDIO\n"
    "#include <stb_image.h>\n")
add_library(stb_image STATIC "${CMAKE_BINARY_DIR}/stb_image.c")
target_include_directories(stb_image SYSTEM PUBLIC "${PROJECT_SOURCE_DIR}/include/stb-2.30")

# Vulkan 1.4.341 (include/vulkan-headers-1.4.341: the C headers only, Apache-2.0
# or MIT) and volk 1.4.341 (include/volk-1.4.341, MIT), which loads
# vulkan-1.dll at run time like glad does for OpenGL, so nothing links against
# the Vulkan loader and the program still starts without it. See
# docs/adr/0022-vulkan-alongside-opengl.md. Outside the first-party warning
# policy like glad.
add_library(volk STATIC include/volk-1.4.341/volk.c)
target_include_directories(volk SYSTEM PUBLIC
    "${PROJECT_SOURCE_DIR}/include/volk-1.4.341"
    "${PROJECT_SOURCE_DIR}/include/vulkan-headers-1.4.341/include")
target_compile_definitions(volk PUBLIC VK_NO_PROTOTYPES)

add_library(Utilities
    src/Utilities/3DUtils.h src/Utilities/3DUtils.cpp
    src/Utilities/ArcBallCam.H src/Utilities/ArcBallCam.cpp
    src/Utilities/FlyCam.H src/Utilities/FlyCam.cpp
    src/Utilities/HeadLook.H src/Utilities/HeadLook.cpp
    src/Utilities/Input.H
    src/Utilities/GlfwInput.H src/Utilities/GlfwInput.cpp
    src/Utilities/Platform.H src/Utilities/PlatformLoop.cpp
    src/Utilities/Pnt3f.H src/Utilities/Pnt3f.cpp
    src/Utilities/TwoFingerGesture.H src/Utilities/TwoFingerGesture.cpp
    src/Utilities/Utf8File.H)
# stb_image goes along with Utilities: every target that builds TexturePack.cpp links it.
target_link_libraries(Utilities PUBLIC project_options opengl stb_image)
target_include_directories(Utilities PUBLIC "${PROJECT_SOURCE_DIR}/src/Utilities")
# GlfwInput.cpp reads GLFW's key and button numbers from its header.
target_include_directories(Utilities SYSTEM PUBLIC "${GLFW_DIR}/include")

# Everything but the Win32 front end, compiled (and analysed) once for the
# program and every check. A static library, so a check links only the parts
# it uses. tests/linux builds the same set from a glob.
add_library(RollerCoastersCore STATIC
    src/AdvancedLighting.h src/AdvancedLighting.cpp
    src/SunLight.h src/SunLight.cpp
    src/AppControl.h src/AppControl.cpp
    src/BlockMesh.h src/BlockMesh.cpp
    src/CallBacks.H src/CallBacks.cpp
    src/ChaseRig.h src/ChaseRig.cpp
    src/ClassicFrame.h
    src/ControlPoint.H src/ControlPoint.cpp
    src/ControlPointShape.h src/ControlPointShape.cpp
    src/EditKeys.h src/EditKeys.cpp
    src/EditOverlay.h src/EditOverlay.cpp
    src/Folders.h src/Folders.cpp
    src/FramePacer.h src/FramePacer.cpp
    src/Frustum.h src/Frustum.cpp
    src/GraphicsSettings.h src/GraphicsSettings.cpp
    src/GameMenu.h src/GameMenu.cpp
    src/Headlight.h
    src/KeyBinds.h src/KeyBinds.cpp
    src/LandTextures.h src/LandTextures.cpp
    src/LandWaterMotion.h
    src/LandWorld.h src/LandWorld.cpp
    src/MaterialLighting.h
    src/MaterialOptics.h
    src/Materials.h src/Materials.cpp
    src/MatrixMath.h
    src/Mobs.h src/Mobs.cpp
    src/OceanWorld.h src/OceanWorld.cpp
    src/PerfGpu.h src/PerfGpu.cpp
    src/PerfOverlay.h src/PerfOverlay.cpp
    src/PerfStats.h src/PerfStats.cpp
    src/PixelArt.h src/PixelArt.cpp
    src/PostEffects.h src/PostEffects.cpp
    src/RenderPlan.h src/RenderPlan.cpp
    src/SeaCreatures.h src/SeaCreatures.cpp
    src/SeaGlsl.h src/SeaGlsl.cpp
    src/SeaPlan.h src/SeaPlan.cpp
    src/SavedOptions.h src/SavedOptions.cpp
    src/SceneSettings.h
    src/TexturePack.h src/TexturePack.cpp
    src/Track.H src/Track.cpp
    src/TrackHistory.h src/TrackHistory.cpp
    src/TrackInsert.h src/TrackInsert.cpp
    src/TrackRenderer.H src/TrackRenderer.cpp
    src/TrackSampling.h src/TrackSampling.cpp
    src/TrainModel.h src/TrainModel.cpp
    src/TrainViewControl.cpp
    src/TrainViewEffects.cpp
    src/TrainViewVulkan.cpp
    src/TransformGizmo.h src/TransformGizmo.cpp
    src/Ui/Gui.h src/Ui/Gui.cpp
    src/Ui/GuiGl.h src/Ui/GuiGl.cpp
    src/Ui/PixelFont.h src/Ui/PixelFont.cpp
    src/Ui/UiAtlas.h src/Ui/UiAtlas.cpp
    src/UnderwaterOptics.h
    src/VulkanGame.h src/VulkanGame.cpp
    src/VulkanGui.h src/VulkanGui.cpp
    src/VulkanPreview.h src/VulkanPreview.cpp
    src/VulkanProbe.h src/VulkanProbe.cpp
    src/VulkanRenderer.h src/VulkanRenderer.cpp
    src/VulkanResources.h src/VulkanResources.cpp
    src/VulkanTerrain.h src/VulkanTerrain.cpp
    src/VulkanRide.h src/VulkanRide.cpp
    src/VulkanScene.h src/VulkanScene.cpp
    src/VulkanSea.h src/VulkanSea.cpp
    src/VulkanSeaLife.h src/VulkanSeaLife.cpp
    src/VulkanSeaPost.cpp
    src/VulkanSeaUnderwater.cpp
    src/VulkanSun.h src/VulkanSun.cpp
    src/VulkanWaves.h src/VulkanWaves.cpp
    src/WaterFlow.h src/WaterFlow.cpp
    src/WaterSurface.h src/WaterSurface.cpp
    src/WaterWaves.h src/WaterWaves.cpp
    src/WorldShape.h src/WorldShape.cpp
    src/ZipArchive.h src/ZipArchive.cpp)
target_include_directories(RollerCoastersCore PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_include_directories(RollerCoastersCore SYSTEM PUBLIC
    "${PROJECT_SOURCE_DIR}/include/glm-0.9.8.5/glm")
# shell32: Folders.cpp opens a folder in Explorer (ShellExecuteW).
target_link_libraries(RollerCoastersCore PUBLIC Utilities glad glfw volk shell32)

# The Win32 front end: the window, raw touchpad input and the Windows key hook.
add_executable(RollerCoasters
    src/main.cpp
    src/TouchpadGestures.H src/TouchpadGestures.cpp
    src/TrainView.H src/TrainView.cpp
    src/TrainWindow.H src/TrainWindow.cpp
    src/WindowsKey.h src/WindowsKey.cpp)
# hid: HidP_* parse the raw precision touchpad reports.
target_link_libraries(RollerCoasters PRIVATE RollerCoastersCore hid imm32 winmm)
# Load/Save read and write TrackFiles\ beside the exe (main() moves there), so
# the build makes the folder and Visual Studio debugs from the exe's folder.
add_custom_command(TARGET RollerCoasters POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:RollerCoasters>/TrackFiles"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:RollerCoasters>/texturepacks"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${PROJECT_SOURCE_DIR}/assets"
        "$<TARGET_FILE_DIR:RollerCoasters>/assets"
    VERBATIM)
set_target_properties(RollerCoasters PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:RollerCoasters>")

if(ROLLERCOASTERS_BUILD_TESTS)
    enable_testing()
    # The same checks as tests/linux, declared once in tests/Checks.cmake.
    include(tests/Checks.cmake)

    add_test(NAME VersionCheck COMMAND RollerCoasters --version)
    set_tests_properties(VersionCheck PROPERTIES TIMEOUT 10
        PASS_REGULAR_EXPRESSION "RollerCoasters ${PROJECT_VERSION}" LABELS smoke)
endif()

install(TARGETS RollerCoasters RUNTIME DESTINATION .)
install(FILES README.md CONTRIBUTING.md AGENTS.md DESTINATION .)
install(DIRECTORY docs/ DESTINATION docs)
install(DIRECTORY DESTINATION TrackFiles)
# where the user puts texture packs (TexturePack.h); none is shipped
install(DIRECTORY DESTINATION texturepacks)
install(DIRECTORY assets/ DESTINATION assets)
