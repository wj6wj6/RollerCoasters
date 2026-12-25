cmake_minimum_required(VERSION 3.25)
project(RollerCoasters VERSION 0.1.0 LANGUAGES C CXX)

# Windows x64 with MSVC or clang-cl (Win32 input, the bundled OpenGL import
# libraries), or Linux on X11 (Wayland desktops through XWayland) with the
# system's OpenGL and GLU. See docs/adr/0033-linux-build.md.
if(WIN32)
    if(NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC" OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR "On Windows RollerCoasters needs x64 with MSVC or clang-cl. Use the windows or clang preset.")
    endif()
    set(ROLLERCOASTERS_LINUX OFF)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(ROLLERCOASTERS_LINUX ON)
else()
    message(FATAL_ERROR "RollerCoasters builds on Windows x64 (MSVC or clang-cl) and on Linux. ${CMAKE_SYSTEM_NAME} is not supported.")
endif()

option(ROLLERCOASTERS_BUILD_TESTS "Build regression and integration checks" ON)
option(ROLLERCOASTERS_ANALYZE "Run MSVC static analysis on first-party C++" OFF)

add_library(project_options INTERFACE)
target_compile_features(project_options INTERFACE cxx_std_17)
target_compile_definitions(project_options INTERFACE
    ROLLERCOASTERS_VERSION="${PROJECT_VERSION}")
if(ROLLERCOASTERS_LINUX)
    # C++17 exactly: newer GCC defaults to C++20, where path::u8string()
    # returns std::u8string and the UTF-8 path code (Utf8File.H) no longer builds.
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
    # Warnings are errors, as /W3 /WX on Windows; ON for clang (the linux
    # preset, CI). Another compiler or version may warn about new things:
    # -DROLLERCOASTERS_WARNINGS_AS_ERRORS=OFF still builds then.
    option(ROLLERCOASTERS_WARNINGS_AS_ERRORS "Linux: treat compiler warnings as errors" ON)
    # MSVC's #pragma warning is for Windows only.
    target_compile_options(project_options INTERFACE -Wall -Wno-unknown-pragmas)
    if(ROLLERCOASTERS_WARNINGS_AS_ERRORS)
        target_compile_options(project_options INTERFACE -Werror)
    endif()
    if(ROLLERCOASTERS_ANALYZE)
        message(FATAL_ERROR "MSVC static analysis runs on Windows only (the analyze preset).")
    endif()
else()
    target_compile_definitions(project_options INTERFACE _XKEYCHECK_H)
    target_compile_options(project_options INTERFACE /W3 /WX /utf-8)
    if(ROLLERCOASTERS_ANALYZE)
        if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
            message(FATAL_ERROR "MSVC static analysis requires the analyze preset. Build Clang separately with the clang preset.")
        endif()
        target_compile_options(project_options INTERFACE /analyze /analyze:external-)
    endif()
endif()

# OpenGL and GLU: on Windows the course's headers (include/GL) and import
# libraries (lib/); on Linux the system's (libGL from the driver, Mesa's GLU).
add_library(opengl INTERFACE)
if(ROLLERCOASTERS_LINUX)
    set(OpenGL_GL_PREFERENCE GLVND)
    find_package(OpenGL REQUIRED COMPONENTS OpenGL)
    if(NOT OPENGL_GLU_FOUND)
        message(FATAL_ERROR "GLU was not found: install Mesa's GLU (libglu1-mesa-dev on Debian and Ubuntu, glu on Arch).")
    endif()
    target_link_libraries(opengl INTERFACE OpenGL::GL OpenGL::GLU)
else()
    target_include_directories(opengl SYSTEM INTERFACE "${PROJECT_SOURCE_DIR}/include")
    target_link_libraries(opengl INTERFACE
        "${PROJECT_SOURCE_DIR}/lib/OpenGL32.Lib"
        "${PROJECT_SOURCE_DIR}/lib/GlU32.Lib")
endif()

# Generated third-party C is built separately from the first-party warning policy.
add_library(glad STATIC include/glad4.6/src/glad.c)
target_include_directories(glad SYSTEM PUBLIC "${PROJECT_SOURCE_DIR}/include/glad4.6/include")
target_link_libraries(glad PUBLIC ${CMAKE_DL_LIBS})

# GLFW 3.4 (include/glfw-3.4, zlib licence): the window, its OpenGL context and
# the input. Built from source, outside the first-party warning policy like
# glad: for Win32 on Windows, for X11 on Linux (it opens libX11 and the rest
# at run time and needs only their headers to build).
set(GLFW_DIR "${PROJECT_SOURCE_DIR}/include/glfw-3.4")
add_library(glfw STATIC
    ${GLFW_DIR}/src/context.c ${GLFW_DIR}/src/init.c ${GLFW_DIR}/src/input.c
    ${GLFW_DIR}/src/monitor.c ${GLFW_DIR}/src/platform.c ${GLFW_DIR}/src/vulkan.c
    ${GLFW_DIR}/src/window.c ${GLFW_DIR}/src/egl_context.c ${GLFW_DIR}/src/osmesa_context.c
    ${GLFW_DIR}/src/null_init.c ${GLFW_DIR}/src/null_monitor.c ${GLFW_DIR}/src/null_window.c
    ${GLFW_DIR}/src/null_joystick.c)
target_include_directories(glfw SYSTEM PUBLIC "${GLFW_DIR}/include")
if(ROLLERCOASTERS_LINUX)
    find_package(X11 REQUIRED)
    foreach(header X11_Xrandr_INCLUDE_PATH X11_Xinerama_INCLUDE_PATH X11_Xcursor_INCLUDE_PATH
            X11_Xi_INCLUDE_PATH X11_Xkb_INCLUDE_PATH)
        if(NOT ${header})
            message(FATAL_ERROR "GLFW needs the X11 headers: libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev on Debian and Ubuntu (tests/linux/install-packages.sh), libx11 libxrandr libxinerama libxcursor libxi on Arch.")
        endif()
    endforeach()
    target_sources(glfw PRIVATE
        ${GLFW_DIR}/src/posix_module.c ${GLFW_DIR}/src/posix_time.c ${GLFW_DIR}/src/posix_thread.c
        ${GLFW_DIR}/src/posix_poll.c ${GLFW_DIR}/src/linux_joystick.c
        ${GLFW_DIR}/src/x11_init.c ${GLFW_DIR}/src/x11_monitor.c ${GLFW_DIR}/src/x11_window.c
        ${GLFW_DIR}/src/xkb_unicode.c ${GLFW_DIR}/src/glx_context.c)
    target_include_directories(glfw SYSTEM PRIVATE ${X11_INCLUDE_DIR})
    target_compile_definitions(glfw PRIVATE _GLFW_X11 _DEFAULT_SOURCE)
    find_package(Threads REQUIRED)
    target_link_libraries(glfw PRIVATE ${CMAKE_DL_LIBS} m Threads::Threads)
else()
    target_sources(glfw PRIVATE
        ${GLFW_DIR}/src/win32_init.c ${GLFW_DIR}/src/win32_joystick.c ${GLFW_DIR}/src/win32_module.c
        ${GLFW_DIR}/src/win32_monitor.c ${GLFW_DIR}/src/win32_time.c ${GLFW_DIR}/src/win32_thread.c
        ${GLFW_DIR}/src/win32_window.c ${GLFW_DIR}/src/wgl_context.c)
    target_compile_definitions(glfw PRIVATE _GLFW_WIN32 UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
    target_link_libraries(glfw PRIVATE gdi32 user32 shell32)
endif()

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
# (on Linux volk opens libvulkan.so.1 the same way, through dlopen)
target_link_libraries(volk PUBLIC ${CMAKE_DL_LIBS})

add_library(Utilities
    src/Utilities/3DUtils.h src/Utilities/3DUtils.cpp
    src/Utilities/ArcBallCam.H src/Utilities/ArcBallCam.cpp
    src/Utilities/FlyCam.H src/Utilities/FlyCam.cpp
    src/Utilities/HeadLook.H src/Utilities/HeadLook.cpp
    src/Utilities/Input.H
    src/Utilities/GlfwInput.H src/Utilities/GlfwInput.cpp
    src/Utilities/Platform.H src/Utilities/PlatformLoop.cpp
    src/Utilities/Pnt3f.H src/Utilities/Pnt3f.cpp
    src/Utilities/SystemGL.h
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
    src/SceneClock.h
    src/SceneSettings.h
    src/SubdivisionSurface.h src/SubdivisionSurface.cpp
    src/TexturePack.h src/TexturePack.cpp
    src/Track.H src/Track.cpp
    src/TrackHistory.h src/TrackHistory.cpp
    src/TrackInsert.h src/TrackInsert.cpp
    src/TrackRenderer.H src/TrackRenderer.cpp
    src/TrackSampling.h src/TrackSampling.cpp
    src/TourShow.h src/TourAudio.h src/TourScore.cpp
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
    src/StillPicture.h
    src/VulkanAverage.h src/VulkanAverage.cpp
    src/VulkanGame.h src/VulkanGame.cpp
    src/VulkanGui.h src/VulkanGui.cpp
    src/VulkanPreview.h src/VulkanPreview.cpp
    src/VulkanProbe.h src/VulkanProbe.cpp
    src/VulkanRayLight.h src/VulkanRayLight.cpp
    src/VulkanRays.h src/VulkanRays.cpp
    src/VulkanPlantRays.h src/VulkanPlantRays.cpp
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
target_link_libraries(RollerCoastersCore PUBLIC Utilities glad glfw volk)
if(NOT ROLLERCOASTERS_LINUX)
    # shell32: Folders.cpp opens a folder in Explorer (ShellExecuteW).
    target_link_libraries(RollerCoastersCore PUBLIC shell32)
endif()

# The front end: the window, its loop and the view. On Windows also the raw
# touchpad input and the Windows key hook, which Linux has no counterpart of.
add_executable(RollerCoasters
    src/main.cpp
    src/TrainView.H src/TrainView.cpp
    src/TrainWindow.H src/TrainWindow.cpp src/TourAudio.cpp
    src/WindowsKey.h)
if(ROLLERCOASTERS_LINUX)
    target_link_libraries(RollerCoasters PRIVATE RollerCoastersCore Threads::Threads)
    find_path(PULSE_INCLUDE_DIR pulse/simple.h)
    find_library(PULSE_SIMPLE_LIBRARY pulse-simple)
    if(PULSE_INCLUDE_DIR AND PULSE_SIMPLE_LIBRARY)
        target_compile_definitions(RollerCoasters PRIVATE ROLLERCOASTERS_PULSE)
        target_include_directories(RollerCoasters SYSTEM PRIVATE ${PULSE_INCLUDE_DIR})
        target_link_libraries(RollerCoasters PRIVATE ${PULSE_SIMPLE_LIBRARY})
    endif()
else()
    target_sources(RollerCoasters PRIVATE
        src/TouchpadGestures.H src/TouchpadGestures.cpp
        src/WindowsKey.cpp)
    # hid: HidP_* parse the raw precision touchpad reports.
    target_link_libraries(RollerCoasters PRIVATE RollerCoastersCore hid imm32 winmm)
endif()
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
    # On Linux they run from tests/linux (tests/linux/check.sh), whose
    # stand-in windows.h also catches names the Windows SDK's macros break;
    # this build adds the program's own smoke tests only.
    if(NOT ROLLERCOASTERS_LINUX)
        include(tests/Checks.cmake)
    endif()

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
