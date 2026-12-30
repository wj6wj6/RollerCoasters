cmake_minimum_required(VERSION 3.25)
project(RollerCoasters VERSION 0.2.0 LANGUAGES C CXX)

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
    src/Render/OpenGL/AdvancedLighting.h src/Render/OpenGL/AdvancedLighting.cpp
    src/Render/Common/SunLight.h src/Render/Common/SunLight.cpp
    src/App/AppControl.h src/App/AppControl.cpp
    src/Render/Common/BlockMesh.h src/Render/Common/BlockMesh.cpp
    src/App/CallBacks.H src/App/CallBacks.cpp
    src/Edit/ChaseRig.h src/Edit/ChaseRig.cpp
    src/Render/Common/ClassicFrame.h
    src/Track/ControlPoint.H src/Track/ControlPoint.cpp
    src/Edit/ControlPointShape.h src/Edit/ControlPointShape.cpp
    src/Edit/DroneBuilder.h src/Edit/DroneBuilder.cpp
    src/Edit/EditKeys.h src/Edit/EditKeys.cpp
    src/Edit/EditOverlay.h src/Edit/EditOverlay.cpp
    src/App/Folders.h src/App/Folders.cpp
    src/App/FramePacer.h src/App/FramePacer.cpp
    src/Render/Common/Frustum.h src/Render/Common/Frustum.cpp
    src/App/GraphicsSettings.h src/App/GraphicsSettings.cpp
    src/App/GameMenu.h src/App/GameMenu.cpp
    src/App/ExpeditionCutscene.h src/App/ExpeditionCutscene.cpp
    src/App/JourneyHud.h src/App/JourneyHud.cpp
    src/App/JourneyPlay.h src/App/JourneyPlay.cpp src/App/JourneyBuild.cpp
    src/App/JourneyEvents.cpp src/App/JourneyWorks.cpp
    src/App/JourneyTestMode.h src/App/JourneyTestMode.cpp
    src/Render/Common/Headlight.h
    src/Edit/KeyBinds.h src/Edit/KeyBinds.cpp
    src/World/LandTextures.h src/World/LandTextures.cpp
    src/World/LandWaterMotion.h
    src/World/LandBuild.h src/World/LandScenery.cpp src/World/LandTerrain.cpp
    src/World/LandVillage.cpp src/World/LandBuildings.cpp src/World/LandTrees.cpp
    src/World/LandPlants.cpp src/World/LandLight.cpp
    src/World/LandGrid.h src/World/LandGrid.cpp
    src/World/LandMesh.h src/World/LandMesh.cpp src/World/LandFluidMesh.cpp
    src/World/LandScene.h src/World/LandMoving.cpp src/World/LandSupports.cpp
    src/World/Archipelago.h src/World/Archipelago.cpp
    src/World/EraLayer.h src/World/EraLayer.cpp
    src/World/JourneyMap.h src/World/JourneyMap.cpp
    src/World/WorkPlaces.h src/World/WorkPlaces.cpp src/World/RealmWorks.cpp
    src/World/LandShape.h src/World/LandShape.cpp
    src/World/LandWorld.h src/World/LandWorld.cpp
    src/Render/Common/MaterialLighting.h
    src/Render/Common/MaterialOptics.h
    src/Render/Common/Materials.h src/Render/Common/Materials.cpp
    src/Render/Common/MatrixMath.h
    src/World/Mobs.h src/World/Mobs.cpp
    src/World/OceanWorld.h src/World/OceanWorld.cpp
    src/World/CaveLayout.h src/World/CaveLayout.cpp
    src/World/ReefFish.h src/World/ReefFish.cpp
    src/World/SeaBuild.h src/World/SeaBuild.cpp src/World/SeaTerrain.cpp src/World/SeaRuins.cpp
    src/World/SeaGrid.h src/World/SeaGrid.cpp
    src/World/SeaLife.h src/World/SeaLife.cpp
    src/World/SeaMesh.h src/World/SeaMesh.cpp
    src/World/SeaTextures.h src/World/SeaTextures.cpp
    src/Perf/PerfGpu.h src/Perf/PerfGpu.cpp
    src/Perf/PerfOverlay.h src/Perf/PerfOverlay.cpp
    src/Perf/PerfStats.h src/Perf/PerfStats.cpp
    src/World/PixelArt.h src/World/PixelArt.cpp
    src/Edit/PlayerController.h src/Edit/PlayerController.cpp
    src/Edit/PointEditor.h src/Edit/PointEditor.cpp
    src/Edit/SceneCameras.h src/Edit/SceneCameras.cpp src/Edit/SceneView.h
    src/Render/OpenGL/GlProgram.h src/Render/OpenGL/GlProgram.cpp
    src/Render/OpenGL/PostEffects.h src/Render/OpenGL/PostEffects.cpp
    src/Render/Common/RenderPlan.h src/Render/Common/RenderPlan.cpp
    src/World/SeaCreatures.h src/World/SeaCreatures.cpp
    src/Render/Common/SeaGlsl.h src/Render/Common/SeaGlsl.cpp
    src/Render/Common/SeaPlan.h src/Render/Common/SeaPlan.cpp
    src/Render/Common/SeaUniforms.h src/Render/Common/SeaUniforms.cpp
    src/Render/Common/SunGlsl.h src/Render/Common/SunGlsl.cpp
    src/App/SavedOptions.h src/App/SavedOptions.cpp
    src/App/SceneClock.h
    src/App/SceneSettings.h
    src/Track/SubdivisionSurface.h src/Track/SubdivisionSurface.cpp
    src/World/TexturePack.h src/World/TexturePack.cpp
    src/Track/Track.H src/Track/Track.cpp
    src/Edit/TrackHistory.h src/Edit/TrackHistory.cpp
    src/Edit/TrackInsert.h src/Edit/TrackInsert.cpp
    src/Track/TrackRenderer.H src/Track/TrackRenderer.cpp
    src/Track/TrackSampling.h src/Track/TrackSampling.cpp
    src/Track/GrandTour.h src/Track/GrandTour.cpp
    src/Track/ExpeditionPuzzles.h src/Track/ExpeditionPuzzles.cpp
    src/Track/JourneyGame.h src/Track/JourneyGame.cpp
    src/Track/JourneyWake.h src/Track/JourneyWake.cpp
    src/Track/JourneySound.h src/Track/JourneySound.cpp
    src/Track/RailNetwork.h src/Track/RailNetwork.cpp
    src/Track/RailRoute.h src/Track/RailRoute.cpp
    src/Track/TourShow.h src/Track/TourShow.cpp
    src/Track/TourStory.h src/Track/TourStory.cpp
    src/Track/TourAudio.h src/Track/TourScore.cpp
    src/Track/TourScenes.h src/Track/TourScenes.cpp src/Track/TourAtlas.cpp
    src/Track/TourDragon.cpp src/Track/TourGallery.cpp src/Track/TourSparks.cpp
    src/Track/TrainModel.h src/Track/TrainModel.cpp
    src/Track/ShapeSmith.h src/Track/MachineShapes.h src/Track/MachineShapes.cpp
    src/Track/HandWorks.h src/Track/HandWorks.cpp
    src/Track/RelicShapes.h src/Track/RelicShapes.cpp
    src/App/TrainViewControl.cpp
    src/App/TrainViewEffects.cpp
    src/App/TrainViewVulkan.cpp
    src/Edit/TransformGizmo.h src/Edit/TransformGizmo.cpp
    src/Ui/Gui.h src/Ui/Gui.cpp
    src/Ui/GuiGl.h src/Ui/GuiGl.cpp
    src/Ui/PixelFont.h src/Ui/PixelFont.cpp
    src/Ui/UiAtlas.h src/Ui/UiAtlas.cpp
    src/Render/Common/UnderwaterOptics.h
    src/App/StillPicture.h
    src/Render/Vulkan/VulkanAverage.h src/Render/Vulkan/VulkanAverage.cpp
    src/Render/Vulkan/VulkanDlss.h src/Render/Vulkan/VulkanDlss.cpp
    src/Render/Vulkan/VulkanDrawSets.h src/Render/Vulkan/VulkanDrawSets.cpp
    src/Render/Vulkan/VulkanFrameGeneration.h src/Render/Vulkan/VulkanFrameGeneration.cpp
    src/Render/Vulkan/VulkanGame.h src/Render/Vulkan/VulkanGame.cpp
    src/Render/Vulkan/VulkanGui.h src/Render/Vulkan/VulkanGui.cpp
    src/Render/Vulkan/VulkanPreview.h src/Render/Vulkan/VulkanPreview.cpp
    src/Render/Vulkan/VulkanProbe.h src/Render/Vulkan/VulkanProbe.cpp
    src/Render/Vulkan/VulkanRayLight.h src/Render/Vulkan/VulkanRayLight.cpp
    src/Render/Vulkan/VulkanShadowTiles.h src/Render/Vulkan/VulkanShadowTiles.cpp
    src/Render/Vulkan/VulkanRays.h src/Render/Vulkan/VulkanRays.cpp
    src/Render/Vulkan/VulkanPlantRays.h src/Render/Vulkan/VulkanPlantRays.cpp
    src/Render/Vulkan/VulkanRenderer.h src/Render/Vulkan/VulkanRenderer.cpp
    src/Render/Vulkan/VulkanResources.h src/Render/Vulkan/VulkanResources.cpp
    src/Render/Vulkan/VulkanTerrain.h src/Render/Vulkan/VulkanTerrain.cpp
    src/Render/Common/TrackSpans.h
    src/Render/Vulkan/VulkanRide.h src/Render/Vulkan/VulkanRide.cpp
    src/Render/Vulkan/VulkanScene.h src/Render/Vulkan/VulkanScene.cpp
    src/Render/Vulkan/VulkanSea.h src/Render/Vulkan/VulkanSea.cpp
    src/Render/Vulkan/VulkanSeaLife.h src/Render/Vulkan/VulkanSeaLife.cpp
    src/Render/Vulkan/VulkanSeaPost.cpp
    src/Render/Vulkan/VulkanSeaUnderwater.cpp
    src/Render/Vulkan/VulkanSun.h src/Render/Vulkan/VulkanSun.cpp
    src/Render/Vulkan/VulkanWaves.h src/Render/Vulkan/VulkanWaves.cpp
    src/World/WaterFlow.h src/World/WaterFlow.cpp
    src/Render/OpenGL/WaterSurface.h src/Render/OpenGL/WaterSurface.cpp
    src/Render/Common/WaterWaves.h src/Render/Common/WaterWaves.cpp
    src/World/Realm.h src/World/RealmShape.cpp src/World/RealmRails.h src/World/RealmRails.cpp
    src/World/RealmLand.h src/World/RealmLand.cpp src/World/RealmSites.cpp
    src/World/RealmFar.h src/World/RealmFar.cpp
    src/World/WorldShape.h src/World/WorldShape.cpp
    src/World/ZipArchive.h src/World/ZipArchive.cpp)
include(src/IncludeFolders.cmake)
target_include_directories(RollerCoastersCore PUBLIC ${ROLLERCOASTERS_INCLUDE_FOLDERS})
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
    src/App/main.cpp
    src/App/TrainView.H src/App/TrainView.cpp
    src/App/TrainWindow.H src/App/TrainWindow.cpp src/Track/TourAudio.cpp
    src/App/WindowsKey.h)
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
        src/App/TouchpadGestures.H src/App/TouchpadGestures.cpp
        src/App/WindowsKey.cpp)
    # hid: HidP_* parse the raw precision touchpad reports.
    target_link_libraries(RollerCoasters PRIVATE RollerCoastersCore hid imm32 winmm)
    # A windowed program, so a double click opens the game alone, without a
    # console beside it. It still starts at main(), which finds the terminal it
    # was started from (useTerminal() in main.cpp).
    set_target_properties(RollerCoasters PROPERTIES WIN32_EXECUTABLE ON)
    target_link_options(RollerCoasters PRIVATE /ENTRY:mainCRTStartup)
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

# NVIDIA's SDKs are optional and stay out of source control.
include(src/NvidiaSdk.cmake)
set(ROLLERCOASTERS_NGX_DIR "${PROJECT_SOURCE_DIR}/out/ngx" CACHE PATH "Root of NVIDIA/DLSS")
if(WIN32)
    find_nvidia_sdk(ngx_dir ROLLERCOASTERS_NGX_DIR ngx
        include/nvsdk_ngx_helpers_vk.h
        lib/Windows_x86_64/x64/nvsdk_ngx_d.lib
        lib/Windows_x86_64/x64/nvsdk_ngx_d_dbg.lib
        lib/Windows_x86_64/rel/nvngx_dlss.dll
        LICENSE.txt)
endif()
if(ngx_dir)
    set(ngx_lib "${ngx_dir}/lib/Windows_x86_64")
    set(ngx_dll "${ngx_lib}/rel/nvngx_dlss.dll")
    target_include_directories(RollerCoastersCore SYSTEM PRIVATE "${ngx_dir}/include")
    set_source_files_properties(src/Render/Vulkan/VulkanDlss.cpp PROPERTIES COMPILE_DEFINITIONS ROLLERCOASTERS_NGX)
    target_link_libraries(RollerCoastersCore PRIVATE
        debug "${ngx_lib}/x64/nvsdk_ngx_d_dbg.lib" optimized "${ngx_lib}/x64/nvsdk_ngx_d.lib")
    add_custom_command(TARGET RollerCoasters POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${ngx_dll}" "$<TARGET_FILE_DIR:RollerCoasters>"
        VERBATIM)
    install(FILES "${ngx_dll}" DESTINATION .)
    install(FILES "${ngx_dir}/LICENSE.txt" DESTINATION licenses RENAME NVIDIA-RTX-LICENSE.txt)

    # Optional, dynamically loaded only on request. Ship signed production plugins only.
    set(ROLLERCOASTERS_SL_DIR "${PROJECT_SOURCE_DIR}/out/sl" CACHE PATH "Streamline SDK 2.14.16")
    set(sl_files sl.interposer.dll sl.common.dll sl.dlss_g.dll sl.reflex.dll sl.pcl.dll
        nvngx_dlssg.dll NvLowLatencyVk.dll reflex.license.txt nvngx_dlss.license.txt)
    list(TRANSFORM sl_files PREPEND "bin/x64/")
    find_nvidia_sdk(sl_dir ROLLERCOASTERS_SL_DIR sl
        include/sl_dlss_g.h ${sl_files} license.txt 3rd-party-licenses.md)
    if(sl_dir)
        set_source_files_properties(src/Render/Vulkan/VulkanFrameGeneration.cpp PROPERTIES
            COMPILE_DEFINITIONS ROLLERCOASTERS_STREAMLINE)
        target_include_directories(RollerCoastersCore SYSTEM PRIVATE "${sl_dir}/include")
        # Private explicit layer, used only by the game's Streamline swapchain.
        add_library(RollerCoastersFgSync MODULE src/Render/Vulkan/FgSync.cpp)
        target_link_libraries(RollerCoastersFgSync PRIVATE project_options volk)
        target_link_options(RollerCoastersFgSync PRIVATE /EXPORT:vkNegotiateLoaderLayerInterfaceVersion)
        set_target_properties(RollerCoastersFgSync PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/fgsync"
            LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/fgsync")
        add_dependencies(RollerCoasters RollerCoastersFgSync)
        set(fg_manifest "${PROJECT_SOURCE_DIR}/src/Render/Vulkan/FgSync.json")
        file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/fgsync/FgSync.json" INPUT "${fg_manifest}")
        install(TARGETS RollerCoastersFgSync DESTINATION fgsync)
        install(FILES "${fg_manifest}" DESTINATION fgsync)
        list(TRANSFORM sl_files PREPEND "${sl_dir}/")
        add_custom_command(TARGET RollerCoasters POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${sl_files} "$<TARGET_FILE_DIR:RollerCoasters>"
            VERBATIM)
        set(sl_licenses ${sl_files})
        list(FILTER sl_licenses INCLUDE REGEX "license")
        list(REMOVE_ITEM sl_files ${sl_licenses})
        install(FILES ${sl_files} DESTINATION .)
        install(FILES ${sl_licenses} DESTINATION licenses)
        install(FILES "${sl_dir}/license.txt" DESTINATION licenses RENAME Streamline-license.txt)
        install(FILES "${sl_dir}/3rd-party-licenses.md" DESTINATION licenses RENAME Streamline-third-party.md)
    endif()
endif()

# What a player gets: the program, what it reads and one page of help. The
# project's documents stay in the repository.
install(TARGETS RollerCoasters RUNTIME DESTINATION .)
install(FILES docs/player-guide.txt DESTINATION . RENAME 使用說明.txt)
install(DIRECTORY DESTINATION TrackFiles)
# where the user puts texture packs (TexturePack.h); none is shipped
install(DIRECTORY DESTINATION texturepacks)
install(DIRECTORY assets/ DESTINATION assets PATTERN "*.md" EXCLUDE)
