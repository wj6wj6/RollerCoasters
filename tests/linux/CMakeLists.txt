# Linux build of the platform-neutral code and its CTest checks, for the cheap
# Linux CI job. The program itself builds on Linux from the root
# CMakeLists.txt (the linux preset, ci.yml's linux-app job); this build adds
# the checks, with a stand-in windows.h that also catches names the Windows
# SDK's macros break. The Windows workflow and scripts/check.ps1 stay the
# full gate for MSVC, clang-cl and /analyze.
#
#   tests/linux/check.sh build test   (or by hand:)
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
# -Wshadow and -Wframe-larger-than stand in for what MSVC /analyze stops most
# often: C6246 (a local hides another) and C6262 (over 16 KB of stack).
target_compile_options(project_options INTERFACE -Wall -Werror -Wno-unknown-pragmas
    -Wshadow -Wframe-larger-than=16384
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

# GLFW for X11, for the one check that opens a window (VulkanPreviewCheck);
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

# The program without its front end (main, TrainView and TrainWindow, built
# by the root CMakeLists.txt on Linux; TouchpadGestures and WindowsKey,
# Windows only, which the MinGW pass in win32-syntax.sh covers), compiled
# once for every check. As a glob, so code that no check uses is still
# compiled here.
file(GLOB_RECURSE core_sources CONFIGURE_DEPENDS "${ROOT}/src/*.cpp")
string(REGEX REPLACE "([][+.*()^$?|{}\\])" "\\\\\\1" root_regex "${ROOT}")
list(FILTER core_sources EXCLUDE REGEX "^${root_regex}/src/Utilities/")
list(FILTER core_sources EXCLUDE REGEX
    "^${root_regex}/src/(App/(main|TrainView|TrainWindow|TouchpadGestures|WindowsKey)|Track/TourAudio)\\.cpp$")
add_library(RollerCoastersCore STATIC ${core_sources})
include("${ROOT}/src/IncludeFolders.cmake")
target_include_directories(RollerCoastersCore PUBLIC ${ROLLERCOASTERS_INCLUDE_FOLDERS})
target_include_directories(RollerCoastersCore SYSTEM PUBLIC "${ROOT}/include/glm-0.9.8.5/glm")
target_link_libraries(RollerCoastersCore PUBLIC Utilities glad volk glfw_x11)

enable_testing()
# lavapipe (mesa-vulkan-drivers, install-packages.sh) is the card here, so the
# real probe must find one.
set(ROLLERCOASTERS_PROBE_ARGS --require-loader)
# The preview window, drawn by lavapipe under Xvfb (or the real card on a
# desktop) with the validation layer watching every call when installed.
# CI installs it (vulkan-validationlayers, install-packages.sh) and turns
# this on, so a missing layer fails there instead of skipping the check.
# Every card the Linux checks meet (lavapipe, NVIDIA, RADV) writes timestamps.
set(ROLLERCOASTERS_PREVIEW_ARGS --require-timestamps)
# Step 4: the interface drawn by OpenGL (llvmpipe) and Vulkan (lavapipe), compared.
set(ROLLERCOASTERS_PARITY_ARGS --require)
option(ROLLERCOASTERS_REQUIRE_VALIDATION
    "VulkanPreviewCheck and GuiParityCheck fail without the validation layer" OFF)
if(ROLLERCOASTERS_REQUIRE_VALIDATION)
    list(APPEND ROLLERCOASTERS_PREVIEW_ARGS --require-validation)
    list(APPEND ROLLERCOASTERS_PARITY_ARGS --require-validation)
endif()
include("${ROOT}/tests/Checks.cmake")
