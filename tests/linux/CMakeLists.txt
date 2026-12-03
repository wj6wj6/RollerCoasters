# Linux build of the platform-neutral code and its CTest checks, for the cheap
# Linux CI job. The real app needs Windows (Win32 window and input),
# so the Windows workflow and scripts/check.ps1 stay the full gate; this only
# catches compile errors, warnings and failing checks early.
#
#   cmake -S tests/linux -B out/build/linux -G Ninja
#   cmake --build out/build/linux
#   xvfb-run -a ctest --test-dir out/build/linux --output-on-failure
cmake_minimum_required(VERSION 3.25)
project(RollerCoastersLinuxChecks LANGUAGES C CXX)

if(WIN32)
    message(FATAL_ERROR "tests/linux is the Linux CI build. On Windows use scripts/check.ps1.")
endif()

get_filename_component(ROOT "${PROJECT_SOURCE_DIR}/../.." ABSOLUTE)
find_package(OpenGL REQUIRED COMPONENTS OpenGL)

add_library(project_options INTERFACE)
target_compile_features(project_options INTERFACE cxx_std_17)
# stubs/ stands in for <windows.h> and the Windows-cased GL headers.
target_include_directories(project_options INTERFACE "${PROJECT_SOURCE_DIR}/stubs")
target_compile_definitions(project_options INTERFACE ROLLERCOASTERS_VERSION="linux-check")
# Warnings are errors, as with /W3 /WX on Windows. MSVC-only pragmas are ignored.
target_compile_options(project_options INTERFACE -Wall -Werror -Wno-unknown-pragmas
    "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include ${PROJECT_SOURCE_DIR}/stubs/msvc_crt.h>")

add_library(opengl INTERFACE)
target_link_libraries(opengl INTERFACE OpenGL::GL ${OPENGL_glu_LIBRARY})

add_library(glad STATIC "${ROOT}/include/glad4.6/src/glad.c")
target_include_directories(glad SYSTEM PUBLIC "${ROOT}/include/glad4.6/include")
target_link_libraries(glad PUBLIC ${CMAKE_DL_LIBS})

# Vulkan through volk, as on Windows; volk opens libvulkan.so.1 at run time.
add_library(volk STATIC "${ROOT}/include/volk-1.4.341/volk.c")
target_include_directories(volk SYSTEM PUBLIC "${ROOT}/include/volk-1.4.341"
    "${ROOT}/include/vulkan-headers-1.4.341/include")
target_compile_definitions(volk PUBLIC VK_NO_PROTOTYPES)
target_link_libraries(volk PUBLIC ${CMAKE_DL_LIBS})

# GLFW for X11, for the checks that open a window (VulkanPreviewCheck, GuiParityCheck);
# the app's GLFW is built for Win32 only. GLFW opens libX11 and the rest at
# run time and needs only their headers here (install-packages.sh).
set(GLFW_DIR "${ROOT}/include/glfw-3.4")
add_library(glfw_x11 STATIC
    ${GLFW_DIR}/src/context.c ${GLFW_DIR}/src/init.c ${GLFW_DIR}/src/input.c
    ${GLFW_DIR}/src/monitor.c ${GLFW_DIR}/src/platform.c ${GLFW_DIR}/src/vulkan.c
    ${GLFW_DIR}/src/window.c ${GLFW_DIR}/src/egl_context.c ${GLFW_DIR}/src/osmesa_context.c
    ${GLFW_DIR}/src/null_init.c ${GLFW_DIR}/src/null_monitor.c ${GLFW_DIR}/src/null_window.c
    ${GLFW_DIR}/src/null_joystick.c
    ${GLFW_DIR}/src/posix_module.c ${GLFW_DIR}/src/posix_time.c ${GLFW_DIR}/src/posix_thread.c
    ${GLFW_DIR}/src/posix_poll.c ${GLFW_DIR}/src/linux_joystick.c
    ${GLFW_DIR}/src/x11_init.c ${GLFW_DIR}/src/x11_monitor.c ${GLFW_DIR}/src/x11_window.c
    ${GLFW_DIR}/src/xkb_unicode.c ${GLFW_DIR}/src/glx_context.c)
target_include_directories(glfw_x11 SYSTEM PUBLIC "${GLFW_DIR}/include")
target_compile_definitions(glfw_x11 PRIVATE _GLFW_X11 _DEFAULT_SOURCE)
target_link_libraries(glfw_x11 PUBLIC ${CMAKE_DL_LIBS} m pthread)

file(WRITE "${CMAKE_BINARY_DIR}/stb_image.c"
    "#define STB_IMAGE_IMPLEMENTATION\n#define STBI_ONLY_PNG\n#define STBI_NO_STDIO\n"
    "#include <stb_image.h>\n")
add_library(stb_image STATIC "${CMAKE_BINARY_DIR}/stb_image.c")
target_include_directories(stb_image SYSTEM PUBLIC "${ROOT}/include/stb-2.30")

file(GLOB utility_sources CONFIGURE_DEPENDS "${ROOT}/src/Utilities/*.cpp")
add_library(Utilities STATIC ${utility_sources})
target_include_directories(Utilities PUBLIC "${ROOT}/src/Utilities")
# GLFW's header only: GlfwInput.cpp reads its key numbers; the window code is Windows-only.
target_include_directories(Utilities SYSTEM PUBLIC "${ROOT}/include/glfw-3.4/include")
target_link_libraries(Utilities PUBLIC project_options opengl stb_image)

enable_testing()
# check(<name> [TIMEOUT s] [GUI] SOURCES <files relative to the repo> LIBS <targets>
#       [ARGS <command line>])
function(check name)
    cmake_parse_arguments(CHECK "GUI" "TIMEOUT" "SOURCES;LIBS;ARGS" ${ARGN})
    list(TRANSFORM CHECK_SOURCES PREPEND "${ROOT}/")
    add_executable(${name} "${ROOT}/tests/${name}.cpp" ${CHECK_SOURCES})
    target_include_directories(${name} PRIVATE "${ROOT}/src")
    target_link_libraries(${name} PRIVATE project_options ${CHECK_LIBS})
    add_test(NAME ${name} COMMAND ${name} ${CHECK_ARGS})
    if(NOT CHECK_TIMEOUT)
        set(CHECK_TIMEOUT 30)
    endif()
    set_tests_properties(${name} PROPERTIES TIMEOUT ${CHECK_TIMEOUT})
endfunction()

check(GestureMotionCheck LIBS Utilities)
check(FlyCamCheck LIBS Utilities)
check(CameraMatrixCheck LIBS Utilities)
check(WaterFlowCheck SOURCES src/WaterFlow.cpp)
check(WaterWavesCheck TIMEOUT 60 SOURCES src/WaterWaves.cpp LIBS Utilities)
set_tests_properties(WaterWavesCheck PROPERTIES WORKING_DIRECTORY "${ROOT}")
check(EditKeysCheck SOURCES src/EditKeys.cpp src/KeyBinds.cpp LIBS Utilities)
check(KeyBindsCheck SOURCES src/KeyBinds.cpp LIBS Utilities)
check(SavedOptionsCheck SOURCES src/SavedOptions.cpp LIBS Utilities)
check(HeadLookCheck LIBS Utilities)
check(TwoFingerGestureCheck LIBS Utilities)
check(TrackRoundTripCheck SOURCES src/Track.cpp src/ControlPoint.cpp LIBS Utilities)
check(TrackSpacingCheck
    SOURCES src/Track.cpp src/ControlPoint.cpp src/TrackRenderer.cpp src/TrackSampling.cpp
    LIBS Utilities glad)
check(TrackSubdivisionCheck
    SOURCES src/Track.cpp src/ControlPoint.cpp src/TrackRenderer.cpp src/TrackSampling.cpp
    LIBS Utilities glad)
check(GizmoDragCheck SOURCES src/TransformGizmo.cpp LIBS glad)
check(TrackHistoryCheck SOURCES src/TrackHistory.cpp src/Track.cpp src/ControlPoint.cpp
    LIBS Utilities)
check(TrackInsertCheck
    SOURCES src/TrackInsert.cpp src/Track.cpp src/ControlPoint.cpp src/TransformGizmo.cpp
    LIBS Utilities glad)
check(GuiCheck SOURCES src/Ui/Gui.cpp src/Ui/PixelFont.cpp src/Ui/UiAtlas.cpp)
check(PerfStatsCheck SOURCES src/PerfStats.cpp src/PerfOverlay.cpp src/Ui/Gui.cpp
    src/Ui/PixelFont.cpp src/Ui/UiAtlas.cpp)
check(FoldersCheck SOURCES src/Folders.cpp)
check(GlfwInputCheck LIBS Utilities)
check(WindowsKeyCheck)
check(FrustumCheck SOURCES src/Frustum.cpp LIBS glad)
# lavapipe (mesa-vulkan-drivers, install-packages.sh) is the card here, so the
# real probe must find one.
check(VulkanProbeCheck SOURCES src/VulkanProbe.cpp LIBS volk ARGS --require-loader)
# The preview window, drawn by lavapipe under Xvfb (or the real card on a
# desktop) with the validation layer watching every call when installed.
# CI installs it (vulkan-validationlayers, install-packages.sh) and turns
# this on, so a missing layer fails there instead of skipping the check.
option(ROLLERCOASTERS_REQUIRE_VALIDATION
    "VulkanPreviewCheck and GuiParityCheck fail without the validation layer" OFF)
if(ROLLERCOASTERS_REQUIRE_VALIDATION)
    set(preview_args --require-validation)
endif()
# Every card the Linux checks meet (lavapipe, NVIDIA, RADV) writes timestamps.
set(vulkan_gui_sources src/VulkanGui.cpp src/VulkanRenderer.cpp src/VulkanProbe.cpp
    src/Ui/Gui.cpp src/Ui/PixelFont.cpp src/Ui/UiAtlas.cpp)
check(VulkanPreviewCheck
    SOURCES src/VulkanPreview.cpp ${vulkan_gui_sources}
    LIBS Utilities volk glfw_x11 ARGS --require-timestamps ${preview_args})
# Step 4: the interface drawn by OpenGL (llvmpipe) and Vulkan (lavapipe), compared.
check(GuiParityCheck
    SOURCES src/Ui/GuiGl.cpp ${vulkan_gui_sources}
    LIBS glad volk glfw_x11 ARGS --require ${preview_args})
check(ChaseRigCheck SOURCES src/ChaseRig.cpp)
check(MobsCheck SOURCES src/Mobs.cpp src/PixelArt.cpp LIBS glad)
check(TexturePackCheck
    SOURCES src/TexturePack.cpp src/ZipArchive.cpp src/LandTextures.cpp src/PixelArt.cpp
    LIBS Utilities glad)
check(AppControlCheck
    SOURCES src/AppControl.cpp src/Track.cpp src/ControlPoint.cpp src/TexturePack.cpp
        src/ZipArchive.cpp src/LandTextures.cpp src/PixelArt.cpp
    LIBS Utilities glad)
check(BlockMeshCheck SOURCES src/BlockMesh.cpp LIBS glad)
check(RenderCacheCheck
    SOURCES src/AdvancedLighting.cpp src/TrainModel.cpp src/Track.cpp src/ControlPoint.cpp
        src/TrackRenderer.cpp src/TrackSampling.cpp src/PixelArt.cpp src/TexturePack.cpp
        src/ZipArchive.cpp src/LandTextures.cpp
    LIBS Utilities glad)
check(OceanRideClearanceCheck TIMEOUT 120
    SOURCES src/OceanWorld.cpp src/BlockMesh.cpp src/Frustum.cpp src/LandTextures.cpp src/PixelArt.cpp
        src/WorldShape.cpp src/TexturePack.cpp src/ZipArchive.cpp src/Track.cpp
        src/ControlPoint.cpp
    LIBS Utilities glad)
check(LandRideClearanceCheck TIMEOUT 120
    SOURCES src/LandWorld.cpp src/BlockMesh.cpp src/Frustum.cpp src/LandTextures.cpp src/Mobs.cpp
        src/OceanWorld.cpp src/PixelArt.cpp src/TexturePack.cpp src/WaterFlow.cpp src/WorldShape.cpp
        src/ZipArchive.cpp src/Track.cpp src/ControlPoint.cpp
    LIBS Utilities glad)

# Compile the rest of the app as well (not linked), so an error in code that no
# check uses still shows up here. These five need the real Win32 API; the
# MinGW pass in win32-syntax.sh covers them.
file(GLOB app_sources CONFIGURE_DEPENDS "${ROOT}/src/*.cpp" "${ROOT}/src/Ui/*.cpp")
list(FILTER app_sources EXCLUDE REGEX "/(main|TrainView|TrainWindow|TouchpadGestures|WindowsKey)\\.cpp$")
add_library(AppObjects OBJECT ${app_sources})
target_include_directories(AppObjects PRIVATE "${ROOT}/src")
target_include_directories(AppObjects SYSTEM PRIVATE "${ROOT}/include/glm-0.9.8.5/glm")
target_link_libraries(AppObjects PRIVATE project_options Utilities glad volk glfw_x11)
