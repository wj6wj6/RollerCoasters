# Every CTest check, declared once for both builds: the root CMakeLists.txt
# (Windows) and tests/linux/CMakeLists.txt include this file after they have
# made the RollerCoastersCore library. A new check is one line here plus its
# tests/<name>.cpp; scripts/check.ps1 makes sure each file has its line.
#
#   check(<name> [TIMEOUT seconds] [IN_ROOT] [ARGS <command line>])
#
# Each check links RollerCoastersCore, so it gets the project's warnings
# (and /analyze) and only the parts of the program it uses. IN_ROOT runs it
# from the repository root, for checks that read assets/. Before including
# this file a build may set ROLLERCOASTERS_PROBE_ARGS,
# ROLLERCOASTERS_PREVIEW_ARGS and ROLLERCOASTERS_PARITY_ARGS, the command
# lines of the three Vulkan checks.
get_filename_component(_checks_root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

function(check name)
    cmake_parse_arguments(CHECK "IN_ROOT" "TIMEOUT" "ARGS" ${ARGN})
    add_executable(${name} "${_checks_root}/tests/${name}.cpp")
    target_link_libraries(${name} PRIVATE RollerCoastersCore)
    add_test(NAME ${name} COMMAND ${name} ${CHECK_ARGS})
    if(NOT CHECK_TIMEOUT)
        set(CHECK_TIMEOUT 30)
    endif()
    set_tests_properties(${name} PROPERTIES TIMEOUT ${CHECK_TIMEOUT} LABELS integration)
    if(CHECK_IN_ROOT)
        set_tests_properties(${name} PROPERTIES WORKING_DIRECTORY "${_checks_root}")
    endif()
endfunction()

check(AppControlCheck)
check(BlockMeshCheck)
check(CameraMatrixCheck)
check(ChaseRigCheck)
check(DroneBuilderCheck)
check(EditKeysCheck)
check(EditingAidsCheck)
check(EraLayerCheck)
check(ExpeditionPlayCheck TIMEOUT 60)
check(ExpeditionPuzzlesCheck TIMEOUT 60)
check(FlyCamCheck)
check(FoldersCheck)
check(FramePacerCheck)
check(FrustumCheck)
check(GestureMotionCheck)
check(GizmoDragCheck)
check(GlfwInputCheck)
check(GraphicsSettingsCheck)
check(GuiCheck)
check(HandReachCheck TIMEOUT 120)
check(HandWorksCheck TIMEOUT 120)
check(HeadLookCheck)
check(JourneyCheck TIMEOUT 120)
check(JourneyTestModeCheck)
check(KeyBindsCheck)
check(LandRideClearanceCheck TIMEOUT 120)
check(LandWindingCheck TIMEOUT 120)
check(LavaSeamCheck TIMEOUT 120)
check(MaterialsCheck)
check(MobsCheck)
check(OceanRideClearanceCheck TIMEOUT 120)
check(PerfStatsCheck)
check(PlayerControllerCheck)
check(PointEditorCheck)
check(RailNetworkCheck)
check(RenderCacheCheck)
check(RenderPlanCheck)
check(SavedOptionsCheck)
check(SceneCamerasCheck)
check(SceneClockCheck)
check(SeaCreaturesCheck)
check(SeaUniformsCheck)
check(StillPictureCheck)
check(SubdivisionSurfaceCheck)
check(TexturePackCheck)
check(TrackHistoryCheck)
check(TrackInsertCheck)
check(TrackRoundTripCheck)
check(TourShowCheck)
check(TourStoryCheck)
check(TourAudioCheck)
check(TrackSpacingCheck)
check(TrackSubdivisionCheck)
check(TwoFingerGestureCheck)
check(WaterFlowCheck)
check(WaterWavesCheck TIMEOUT 60 IN_ROOT)
check(WindowsKeyCheck)
# Without a Vulkan loader (a computer with no graphics driver) only the card
# choice is checked; tests/linux passes --require-loader (lavapipe).
check(VulkanProbeCheck ARGS ${ROLLERCOASTERS_PROBE_ARGS})
# Opens the Vulkan preview window for a few frames; skipped on a computer with
# no Vulkan card. tests/linux can require the validation layer.
# (it builds the big island and the sea floor on lavapipe: 56 s on CI's runner before step
# 10a, too near 60)
check(VulkanPreviewCheck TIMEOUT 180 ARGS ${ROLLERCOASTERS_PREVIEW_ARGS})
# Step 4: the interface drawn by OpenGL and by Vulkan, compared pixel by pixel;
# skipped without a Vulkan card or a screen unless --require (tests/linux).
check(GuiParityCheck TIMEOUT 60 ARGS ${ROLLERCOASTERS_PARITY_ARGS})
# Step 5: the island drawn by the fixed lights, the blocks shader and Vulkan, compared.
check(TerrainParityCheck TIMEOUT 120 ARGS ${ROLLERCOASTERS_PARITY_ARGS})
# Step 6: the track and the train drawn by OpenGL and by Vulkan, compared.
check(RideParityCheck TIMEOUT 60 ARGS ${ROLLERCOASTERS_PARITY_ARGS})
# Step 7: Lighting on (the sun, the shadow maps) drawn by OpenGL and by Vulkan, compared.
check(SunParityCheck TIMEOUT 120 IN_ROOT ARGS ${ROLLERCOASTERS_PARITY_ARGS})
# ADR 0037: ray-traced shadows against the shadow maps and against the sun's direction.
check(RayShadowCheck TIMEOUT 120 ARGS ${ROLLERCOASTERS_PARITY_ARGS})
# ... and ray-traced reflections: a mirror against a camera looking out of it, the sea against the
# mirrored picture.
check(RayReflectionCheck TIMEOUT 120 ARGS ${ROLLERCOASTERS_PARITY_ARGS})
# ... and the ray-traced indirect light: the open, a red wall in the sun, a room; and Path
# Tracing's average of many pictures of them.
check(RayLightCheck TIMEOUT 180 ARGS ${ROLLERCOASTERS_PARITY_ARGS})
# Step 8a: the sky and the sea (HDR, reflection, refraction, tone mapping) drawn by OpenGL
# and by Vulkan, compared; and the six shader files SeaGlsl::port() makes from OpenGL's GLSL.
check(SeaParityCheck TIMEOUT 120 IN_ROOT ARGS ${ROLLERCOASTERS_PARITY_ARGS})
# Step 10f: the game's window drawn with Vulkan (VulkanGame): the title, the loading screen,
# the flat island with Lighting off and on, Quit to Title.
check(VulkanGameCheck TIMEOUT 300 IN_ROOT ARGS ${ROLLERCOASTERS_PARITY_ARGS})
# Step 10: the big island with the demo ride on it, lit by the sun (the trestles, the
# headlight), drawn by OpenGL and by Vulkan, compared.
check(SceneryParityCheck TIMEOUT 120 IN_ROOT ARGS ${ROLLERCOASTERS_PARITY_ARGS})
# Step 10h: Lighting off on the flat island (the planar shadows, the Fly camera's horizon),
# drawn by OpenGL and by Vulkan (VulkanScene, the window's stencil), compared.
check(ClassicParityCheck TIMEOUT 120 IN_ROOT ARGS ${ROLLERCOASTERS_PARITY_ARGS})

# Where the build finds NVIDIA's SDKs (src/NvidiaSdk.cmake): a CMake script, no program.
add_test(NAME NvidiaSdkCheck COMMAND "${CMAKE_COMMAND}"
    "-DWORK=${CMAKE_CURRENT_BINARY_DIR}" -P "${_checks_root}/tests/NvidiaSdkCheck.cmake")
set_tests_properties(NvidiaSdkCheck PROPERTIES TIMEOUT 30 LABELS integration)
