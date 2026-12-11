cmake_minimum_required(VERSION 3.20)
project(outrun-vr-host LANGUAGES C CXX)

if(NOT WIN32)
    message(FATAL_ERROR "outrun-vr-host currently supports Windows only")
endif()

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "outrun-vr-host must be configured as x64 (-A x64)")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
set(BUILD_LOADER ON CACHE BOOL "" FORCE)
set(BUILD_API_LAYERS OFF CACHE BOOL "" FORCE)
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(BUILD_CONFORMANCE_TESTS OFF CACHE BOOL "" FORCE)
set(BUILD_SDK_TESTS OFF CACHE BOOL "" FORCE)
set(BUILD_ALL_EXTENSIONS OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    openxr_sdk
    GIT_REPOSITORY https://github.com/KhronosGroup/OpenXR-SDK.git
    GIT_TAG release-1.1.63
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(openxr_sdk)

execute_process(
    COMMAND git rev-parse --short=12 HEAD
    WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/.."
    OUTPUT_VARIABLE OUTRUN_VR_GIT_SHA
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
)
if(NOT OUTRUN_VR_GIT_SHA)
    set(OUTRUN_VR_GIT_SHA "unknown")
endif()

add_executable(outrun-vr-host
    src/main_r23.cpp
    src/ipc/v3_shadow_bridge.cpp
    src/diagnostics/runtime_watchdog.cpp
)
target_include_directories(outrun-vr-host PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src"
    "${CMAKE_CURRENT_LIST_DIR}/src"
)
target_compile_definitions(outrun-vr-host PRIVATE
    WIN32_LEAN_AND_MEAN NOMINMAX
    OUTRUN_VR_BUILD_SHA="${OUTRUN_VR_GIT_SHA}"
)
if(MSVC)
    # R23 remains the verified source/pose owner. R24 remains the visible
    # fallback authority. R32 adds an A/B SafeEye fallback and a final verified
    # DirectGPU single-projection path with asynchronous producer ACK; every
    # uncertain case still falls through to R26/R24.
    target_compile_options(outrun-vr-host PRIVATE
        "/FI${CMAKE_CURRENT_LIST_DIR}/src/runtime/openxr_api_compat.hpp"
        "/FI${CMAKE_CURRENT_LIST_DIR}/src/runtime/bounded_swapchain_wait.hpp"
        "/FI${CMAKE_CURRENT_LIST_DIR}/src/runtime/sbs_capture_override.hpp"
        "/FI${CMAKE_CURRENT_LIST_DIR}/src/runtime/d3d9ex_direct_passthrough.hpp"
        "/FI${CMAKE_CURRENT_LIST_DIR}/src/runtime/d3d9ex_direct_passthrough_r32.hpp"
        "/FI${CMAKE_CURRENT_LIST_DIR}/src/runtime/review_hardening.hpp"
        "/FI${CMAKE_CURRENT_LIST_DIR}/src/runtime/r21_runtime_hardening.hpp"
        "/FI${CMAKE_CURRENT_LIST_DIR}/src/runtime/r22_runtime_hardening.hpp"
        "/FI${CMAKE_CURRENT_LIST_DIR}/src/runtime/r23_runtime_hardening.hpp"
        "/FI${CMAKE_CURRENT_LIST_DIR}/src/runtime/r24_black_screen_guard.hpp"
        "/FI${CMAKE_CURRENT_LIST_DIR}/src/runtime/r26_recenter_hardening.hpp"
        "/FI${CMAKE_CURRENT_LIST_DIR}/src/runtime/r32_direct_submit.hpp"
        "/FI${CMAKE_CURRENT_LIST_DIR}/src/runtime/capture_wait_guard.hpp"
        "/FI${CMAKE_CURRENT_LIST_DIR}/src/runtime/r21_crash_diagnostics.hpp"
        "$<$<CONFIG:Release>:/Zi>"
    )
    target_link_options(outrun-vr-host PRIVATE
        "$<$<CONFIG:Release>:/DEBUG:FULL>"
        "$<$<CONFIG:RelWithDebInfo>:/DEBUG:FULL>"
    )
endif()
target_link_libraries(outrun-vr-host PRIVATE openxr_loader d3d11 dxgi d3dcompiler user32 dbghelp)

add_executable(outrun-vr-diagnostic
    src/diagnostic_pattern.cpp
)
target_compile_definitions(outrun-vr-diagnostic PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(outrun-vr-diagnostic PRIVATE openxr_loader d3d11 dxgi user32)

add_executable(outrun-vr-shader-smoke tests/stereo_shader_smoke.cpp)
target_include_directories(outrun-vr-shader-smoke PRIVATE "${CMAKE_CURRENT_LIST_DIR}/src")
target_compile_definitions(outrun-vr-shader-smoke PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(outrun-vr-shader-smoke PRIVATE d3dcompiler)

add_executable(outrun-vr-protocol-v3-smoke tests/protocol_v3_smoke.cpp)
target_include_directories(outrun-vr-protocol-v3-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src"
    "${CMAKE_CURRENT_LIST_DIR}/src"
)
target_compile_definitions(outrun-vr-protocol-v3-smoke PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)

add_executable(outrun-vr-core-math-smoke tests/core_math_smoke.cpp)
target_include_directories(outrun-vr-core-math-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src"
    "${CMAKE_CURRENT_LIST_DIR}/src"
)
target_compile_definitions(outrun-vr-core-math-smoke PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)

add_executable(outrun-vr-host-state-v3-channel-smoke tests/host_state_v3_channel_smoke.cpp)
target_include_directories(outrun-vr-host-state-v3-channel-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src"
    "${CMAKE_CURRENT_LIST_DIR}/src"
)
target_compile_definitions(outrun-vr-host-state-v3-channel-smoke PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)

add_executable(outrun-vr-v2-v3-shadow-conversion-smoke tests/v2_v3_shadow_conversion_smoke.cpp)
target_include_directories(outrun-vr-v2-v3-shadow-conversion-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src"
    "${CMAKE_CURRENT_LIST_DIR}/src"
)
target_compile_definitions(outrun-vr-v2-v3-shadow-conversion-smoke PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)

add_executable(outrun-vr-host-pose-v3-validation-smoke tests/host_pose_v3_validation_smoke.cpp)
target_include_directories(outrun-vr-host-pose-v3-validation-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src"
    "${CMAKE_CURRENT_LIST_DIR}/src"
)
target_compile_definitions(outrun-vr-host-pose-v3-validation-smoke PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)

# R23 behavior regressions. These are intentionally small enough to run in CI
# without a headset/game process and cover the fail-closed state machine plus
# host-owned verified-bundle identity/TTL semantics.
add_executable(outrun-vr-runtime-eligibility-smoke tests/runtime_eligibility_smoke.cpp)
target_include_directories(outrun-vr-runtime-eligibility-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src"
)
target_compile_definitions(outrun-vr-runtime-eligibility-smoke PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)

add_executable(outrun-vr-r23-verified-bundle-smoke tests/r23_verified_bundle_smoke.cpp)
target_include_directories(outrun-vr-r23-verified-bundle-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src"
    "${CMAKE_CURRENT_LIST_DIR}/src"
)
target_compile_definitions(outrun-vr-r23-verified-bundle-smoke PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(outrun-vr-r23-verified-bundle-smoke PRIVATE
    openxr_loader d3d11 dxgi d3dcompiler user32)

# R32 review regressions are pure policy tests: no headset, game or graphics
# device is needed to validate reset-relative safety and fail-closed decisions.
add_executable(outrun-vr-direct-hold-reuse-smoke tests/direct_hold_frame_reuse_smoke.cpp)
add_executable(outrun-vr-direct-ack-device-epoch-smoke tests/direct_ack_device_epoch_smoke.cpp)
target_include_directories(outrun-vr-direct-ack-device-epoch-smoke PRIVATE "${CMAKE_CURRENT_LIST_DIR}/src")
add_executable(outrun-vr-direct-ring-latest-smoke tests/direct_ring_latest_smoke.cpp)
target_include_directories(outrun-vr-direct-ring-latest-smoke PRIVATE "${CMAKE_CURRENT_LIST_DIR}/src")
# Copy-time EVENT ownership and R41 skip-ACK isolation (no HMD/driver).
add_executable(outrun-vr-direct-ring-skip-ack-smoke tests/test_direct_ring_skip_ack.cpp)
add_dependencies(outrun-vr-host outrun-vr-direct-ring-skip-ack-smoke)
add_custom_command(TARGET outrun-vr-direct-ring-skip-ack-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-direct-ring-skip-ack-smoke>"
    COMMENT "Run producer copy ownership, ring saturation and skip-ACK regression"
    VERBATIM)
add_executable(outrun-vr-projection-blit-upload-smoke tests/projection_blit_upload_smoke.cpp)
add_executable(outrun-vr-menu-projection-copy-smoke tests/menu_projection_slice_copy_smoke.cpp)
target_include_directories(outrun-vr-menu-projection-copy-smoke PRIVATE "${CMAKE_CURRENT_LIST_DIR}/src")
# F11 VR shell native position/size and reset fallback executable regression.
add_executable(outrun-vr-f11-shell-containment-smoke
    tests/f11_shell_containment_smoke.cpp)
target_include_directories(outrun-vr-f11-shell-containment-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-f11-shell-containment-smoke)
add_custom_command(TARGET outrun-vr-f11-shell-containment-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-f11-shell-containment-smoke>"
    COMMENT "Run native XR F11 drag/resize and reset fallback regressions"
    VERBATIM)
add_executable(outrun-vr-menu-content-aspect-smoke tests/menu_content_aspect_smoke.cpp)
# Run the real menu state/optical regression when the mandatory host builds.
add_dependencies(outrun-vr-host outrun-vr-menu-content-aspect-smoke)
add_custom_command(TARGET outrun-vr-menu-content-aspect-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-menu-content-aspect-smoke>"
    COMMENT "Run DX9Ex main-menu/selector optical coverage regression"
    VERBATIM)
# Contained menu/custom-sprite mapping must honor live viewport bounds
# when the original game's scale cache lags a D3D9Ex Reset/resize.
# Compile AND execute native source geometry in mandatory host Release CI.
add_executable(outrun-vr-menu-custom-quad-smoke tests/menu_custom_quad_smoke.cpp)
target_include_directories(outrun-vr-menu-custom-quad-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-menu-custom-quad-smoke)
add_custom_command(TARGET outrun-vr-menu-custom-quad-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-menu-custom-quad-smoke>"
    COMMENT "Run native menu custom quad reset/21:9/portrait containment regression"
    VERBATIM)
# Source-generation correctness for original x86 SpriteNode ring reuse.
# Exercise actual shared registry and cross-thread producer on the mandatory
# x64 host build, without any game data, HMD or Direct3D calls.
add_executable(outrun-vr-sprite-generation-smoke
    tests/sprite_node_generation_smoke.cpp)
target_include_directories(outrun-vr-sprite-generation-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-sprite-generation-smoke)
add_custom_command(TARGET outrun-vr-sprite-generation-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-sprite-generation-smoke>"
    COMMENT "Verify source generation across queued x86 ring reuse"
    VERBATIM)
# Original game 0x42D710 may run a partial priority queue (0..5/7)
# followed by a full walk within one frame. Compile/run the *production*
# semantic registry as a mandatory host build dependency; no HMD required.
add_executable(outrun-vr-partial-queue-lifetime-smoke
    ../tools/diagnostics/repro_partial_queue_semantic_lifetime_20261018.cpp)
target_include_directories(outrun-vr-partial-queue-lifetime-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-partial-queue-lifetime-smoke)
add_custom_command(TARGET outrun-vr-partial-queue-lifetime-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-partial-queue-lifetime-smoke>" --expect-fixed
    COMMENT "Verify partial/full original sprite priority queue lifetime at frame fence"
    VERBATIM)
# Verify that a native priority-list rebuild cannot retag a foreign queue
# under the previous game's original HUD producer. Pure C++ and no HMD.
add_executable(outrun-vr-sprite-root-stability-smoke
    tests/sprite_root_stability_smoke.cpp)
target_include_directories(outrun-vr-sprite-root-stability-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-sprite-root-stability-smoke)
add_custom_command(TARGET outrun-vr-sprite-root-stability-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-sprite-root-stability-smoke>"
    COMMENT "Verify original x86 sprite priority root stability"
    VERBATIM)
add_executable(outrun-vr-projected-sun-ray-smoke tests/projected_sun_ray_smoke.cpp)
target_include_directories(outrun-vr-projected-sun-ray-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-projected-sun-ray-smoke)
add_custom_command(TARGET outrun-vr-projected-sun-ray-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-projected-sun-ray-smoke>"
    COMMENT "Verify central sun ray convergence without changing outer flare discs"
    VERBATIM)
# Build the real game CalcBall3D2D correction without a Windows game or HMD.
add_executable(outrun-vr-stage-edge-cull-smoke tests/stage_edge_cull_smoke.cpp)
target_include_directories(outrun-vr-stage-edge-cull-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src"
)
# Host gate must compile this actual game-culling regression, not only declare it.
add_dependencies(outrun-vr-host outrun-vr-stage-edge-cull-smoke)
# The mandatory x64 host compilation also EXECUTES the game-side pure
# C++ viewport-mutation checks. This test does not require a headset.
add_custom_command(TARGET outrun-vr-stage-edge-cull-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-stage-edge-cull-smoke>"
    COMMENT "Run native stage edge-cull viewport and fallback regression"
    VERBATIM)
# Canonical PMT stage-culling gate recovered by cross-decompiling the original
# x86 executable against Quest render_node_visible_404b00 / walk_404d10.
add_executable(outrun-vr-pmt-node-cull-contract-smoke
    tests/pmt_node_culling_contract_smoke.cpp)
target_include_directories(outrun-vr-pmt-node-cull-contract-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-pmt-node-cull-contract-smoke)
add_custom_command(TARGET outrun-vr-pmt-node-cull-contract-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-pmt-node-cull-contract-smoke>"
    COMMENT "Run canonical PMT node-visible gate and patch-compatibility regression"
    VERBATIM)
# Protect the real C993 native c64 hook against reentrant game writes:
# this executable tests its source ownership transaction, not mock pixels.
add_executable(outrun-vr-lens-upload-transaction-smoke
    tests/lens_centre_upload_transaction_smoke.cpp)
target_include_directories(outrun-vr-lens-upload-transaction-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-lens-upload-transaction-smoke)
add_custom_command(TARGET outrun-vr-lens-upload-transaction-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-lens-upload-transaction-smoke>"
    COMMENT "Run exact C993 source/native reentrancy and fallback regression"
    VERBATIM)
# Execute source identity negative tests in the required x64 OpenXR host CI.
# A source-only HUD producer/queue reentry cannot republish old c64 ownership.
add_executable(outrun-vr-hud-native-source-smoke
    tests/hud_native_source_transaction_smoke.cpp)
target_include_directories(outrun-vr-hud-native-source-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-hud-native-source-smoke)
add_custom_command(TARGET outrun-vr-hud-native-source-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-hud-native-source-smoke>"
    COMMENT "Run R84 HUD native source callback and reentry regression"
    VERBATIM)
# Protect R84 game-world WVP against nested native SetVertexShaderConstantF:
# independent GPU input buffers and no stale successful outer publication.
add_executable(outrun-vr-game-wvp-native-upload-smoke
    tests/game_wvp_native_upload_smoke.cpp)
target_include_directories(outrun-vr-game-wvp-native-upload-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-game-wvp-native-upload-smoke)
add_custom_command(TARGET outrun-vr-game-wvp-native-upload-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-game-wvp-native-upload-smoke>"
    COMMENT "Run R84 world c64 reentrant native scratch/generation regression"
    VERBATIM)
# The mandatory x64 host CI compiles and executes real C993 game-eye math.
add_executable(outrun-vr-lens-eye-pose-smoke tests/lens_centre_eye_pose_smoke.cpp)
target_include_directories(outrun-vr-lens-eye-pose-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-lens-eye-pose-smoke)
add_custom_command(TARGET outrun-vr-lens-eye-pose-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-lens-eye-pose-smoke>"
    COMMENT "Run native C993 canted-eye and fail-closed regression"
    VERBATIM)
# Rank/rival Calc3D2D shader-c64 and XYZRHW share eye cant and IPD.
# Build AND execute portable positive/negative C++ in mandatory host CI.
add_executable(outrun-vr-rank-canted-eye-smoke
    tests/rank_marker_canted_eye_smoke.cpp)
target_include_directories(outrun-vr-rank-canted-eye-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-rank-canted-eye-smoke)
add_custom_command(TARGET outrun-vr-rank-canted-eye-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-rank-canted-eye-smoke>"
    COMMENT "Run R84 rank marker canted-eye and negative pose regression"
    VERBATIM)
# The full R84 shader ScreenHud plane needs independently canted
# head-local eye poses, an atomic invalid-pair fallback and intact HUD scale.
# Compile and execute its actual game-side pure C++ builder in Release host CI.
add_executable(outrun-vr-hud-shader-eye-smoke
    tests/hud_shader_canted_eye_smoke.cpp)
target_include_directories(outrun-vr-hud-shader-eye-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-hud-shader-eye-smoke)
add_custom_command(TARGET outrun-vr-hud-shader-eye-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-hud-shader-eye-smoke>"
    COMMENT "Run R84 shader ScreenHud binocular eye-pose and fallback regression"
    VERBATIM)
# The R84 exact +TIME/GOAL native GPU-eye pose and projection regression
# must compile AND execute in the mandatory OpenXR host gate (including Release).
add_executable(outrun-vr-stage-extension-eye-smoke
    tests/stage_extension_eye_plane_smoke.cpp)
target_include_directories(outrun-vr-stage-extension-eye-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-stage-extension-eye-smoke)
add_custom_command(TARGET outrun-vr-stage-extension-eye-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-stage-extension-eye-smoke>"
    COMMENT "Run native +TIME/GOAL stereo eye-pose and fallback regression"
    VERBATIM)
# Source-proven GOAL B9200 E8-return admission is compiled AND executed in
# the mandatory x64 host gate; no game executable or HMD is required.
add_executable(outrun-vr-goal-b9200-stack-smoke
    tests/goal_b9200_stack_provenance_smoke.cpp)
target_include_directories(outrun-vr-goal-b9200-stack-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-goal-b9200-stack-smoke)
add_custom_command(TARGET outrun-vr-goal-b9200-stack-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-goal-b9200-stack-smoke>"
    COMMENT "Run native exact GOAL B9200 E8 return-address/fallback regression"
    VERBATIM)
# Real game-side cockpit basis is compiled and executed by the mandatory host gate.
# Quest-inspired binocular sphere visibility. Cache per-eye tangents once
# per pose and fail open on invalid XR data. The original game culling hook
# is unchanged until exact world-space sphere inputs are established.
# Active C2C reflection-pass work scheduling: preserve 60 Hz rate while
# avoiding deferred cubemap redraw bursts after a late HMD frame.
add_executable(outrun-vr-reflection-budget-smoke
    tests/reflection_frame_budget_smoke.cpp)
target_include_directories(outrun-vr-reflection-budget-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-reflection-budget-smoke)
add_custom_command(TARGET outrun-vr-reflection-budget-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-reflection-budget-smoke>"
    COMMENT "Run original 60 Hz and XR reflection cubemap spike budget regression"
    VERBATIM)
add_executable(outrun-vr-quest-stereo-cull-smoke
    tests/quest_stereo_sphere_visibility_smoke.cpp)
target_include_directories(outrun-vr-quest-stereo-cull-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-quest-stereo-cull-smoke)
add_custom_command(TARGET outrun-vr-quest-stereo-cull-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-quest-stereo-cull-smoke>"
    COMMENT "Run Quest-inspired per-eye geometric visibility regression"
    VERBATIM)

# The game rebuilds scene-effect matrices outside the real cockpit
# render pass. Ensure the near-plane/vehicle scope is never leaked.
add_executable(outrun-vr-driver-seat-pass-smoke
    tests/driver_seat_render_pass_smoke.cpp)
target_include_directories(outrun-vr-driver-seat-pass-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-driver-seat-pass-smoke)
add_custom_command(TARGET outrun-vr-driver-seat-pass-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-driver-seat-pass-smoke>"
    COMMENT "Run real cockpit / scene-effect camera ownership regression"
    VERBATIM)

# The APK has an independent body-correction state; the original PC game
# already owns a car local->world matrix. Exercise optional, fail-closed
# car-rotation-aligned seat offset on the host with actual Release execution.
add_executable(outrun-vr-driver-seat-car-space-smoke
    tests/driver_seat_car_space_smoke.cpp)
target_include_directories(outrun-vr-driver-seat-car-space-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-driver-seat-car-space-smoke)
add_custom_command(TARGET outrun-vr-driver-seat-car-space-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-driver-seat-car-space-smoke>"
    COMMENT "Run car-body-aware cockpit camera correction regression"
    VERBATIM)

# Native Quest-style cockpit vehicle size calibration touches only the
# player's temporary render transform. Always execute negative input guards.
add_executable(outrun-vr-driver-seat-vehicle-scale-smoke
    tests/driver_seat_vehicle_scale_smoke.cpp)
target_include_directories(outrun-vr-driver-seat-vehicle-scale-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-driver-seat-vehicle-scale-smoke)
add_custom_command(TARGET outrun-vr-driver-seat-vehicle-scale-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-driver-seat-vehicle-scale-smoke>"
    COMMENT "Run player-car temporary matrix scaling and invalid-input regression"
    VERBATIM)

# Native driver workId + optional chrset source selection.
add_executable(outrun-vr-driver-occupant-smoke
    tests/driver_seat_occupant_smoke.cpp)
target_include_directories(outrun-vr-driver-occupant-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-driver-occupant-smoke)
add_custom_command(TARGET outrun-vr-driver-occupant-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-driver-occupant-smoke>"
    COMMENT "Run driver vs passenger identity regression"
    VERBATIM)
add_executable(outrun-vr-driver-seat-camera-smoke tests/driver_seat_camera_smoke.cpp)
target_include_directories(outrun-vr-driver-seat-camera-smoke PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-driver-seat-camera-smoke)
add_custom_command(TARGET outrun-vr-driver-seat-camera-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-driver-seat-camera-smoke>"
    COMMENT "Run Quest-derived cockpit camera and render eligibility regression"
    VERBATIM)

# RGB-only car-selector/menu DDS may retain an A8-shaped high-byte mask.
# Exercise the actual source classifier in Release before building the host.
# Preserve explicit D3DX format and mip requests in the R84 DDS uploader.
add_executable(outrun-vr-dds-fast-request-smoke tests/dds_fast_loader_request_smoke.cpp)
target_include_directories(outrun-vr-dds-fast-request-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-dds-fast-request-smoke)
add_custom_command(TARGET outrun-vr-dds-fast-request-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-dds-fast-request-smoke>"
    COMMENT "Check requested DDS format and mip generation native fallback"
    VERBATIM)

add_executable(outrun-vr-dds-alpha-mask-smoke tests/dds_alpha_mask_smoke.cpp)
target_include_directories(outrun-vr-dds-alpha-mask-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-dds-alpha-mask-smoke)
add_custom_command(TARGET outrun-vr-dds-alpha-mask-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-dds-alpha-mask-smoke>"
    COMMENT "Run opaque-versus-alpha DDS source mask regression"
    VERBATIM)

# Original UI/car-selector XST pack re-open with unchanged filename/slot
# must restart indexed DDS ordinals only on a native texture-counter rewind.
add_executable(outrun-vr-texture-pack-cursor-smoke
    tests/texture_pack_cursor_smoke.cpp)
target_include_directories(outrun-vr-texture-pack-cursor-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-texture-pack-cursor-smoke)
add_custom_command(TARGET outrun-vr-texture-pack-cursor-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-texture-pack-cursor-smoke>"
    COMMENT "Run same-XST UI/car-selector indexed DDS restart regression"
    VERBATIM)

# Replacement DDS UI/car-selector UV transforms must be transient across
# repeated original game sprite and mask submissions (Release-executed).
add_executable(outrun-vr-ui-sprite-uv-smoke
    tests/ui_sprite_uv_transaction_smoke.cpp)
target_include_directories(outrun-vr-ui-sprite-uv-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-ui-sprite-uv-smoke)
add_custom_command(TARGET outrun-vr-ui-sprite-uv-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-ui-sprite-uv-smoke>"
    COMMENT "Verify original UI sprite and mask UV restoration across draws"
    VERBATIM)

add_executable(outrun-vr-pause-eye-affine-smoke tests/pause_menu_eye_affine_smoke.cpp)
# ESC shader arrows and XYZRHW shell share an NDC-constant signed Y move.
# Exercise actual game-side clip matrix math during mandatory Release host CI.
add_executable(outrun-vr-pause-clip-shift-smoke tests/pause_menu_clip_shift_smoke.cpp)
target_include_directories(outrun-vr-pause-clip-shift-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-pause-clip-shift-smoke)
add_custom_command(TARGET outrun-vr-pause-clip-shift-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-pause-clip-shift-smoke>"
    COMMENT "Run native R84 pause shader/XYZRHW eye clip translation regression"
    VERBATIM)
# Quest-style native HUD command batch: owned by the live D3DXSprite hook.
# Source-token/callsite→R33 physical draw immutable identity regression.
add_executable(outrun-vr-render-command-snapshot-smoke
    tests/render_command_snapshot_smoke.cpp)
target_include_directories(outrun-vr-render-command-snapshot-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-render-command-snapshot-smoke)
add_custom_command(TARGET outrun-vr-render-command-snapshot-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-render-command-snapshot-smoke>"
    COMMENT "Run source-to-physical-GPU command snapshot and nested queue regression"
    VERBATIM)
add_executable(outrun-vr-hud-command-batch-smoke tests/hud_command_batch_smoke.cpp)
target_include_directories(outrun-vr-hud-command-batch-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-hud-command-batch-smoke)
add_custom_command(TARGET outrun-vr-hud-command-batch-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-hud-command-batch-smoke>"
    COMMENT "Run native HUD command batch transaction, mixed-owner, and Reset regression"
    VERBATIM)
# Original-game SceneEffect WVP ownership is compiled and checked by host CI.
add_executable(outrun-vr-scene-effect-wvp-smoke
    tests/scene_effect_wvp_provenance_smoke.cpp)
target_include_directories(outrun-vr-scene-effect-wvp-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-scene-effect-wvp-smoke)
add_custom_command(TARGET outrun-vr-scene-effect-wvp-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-scene-effect-wvp-smoke>"
    COMMENT "Run SceneEffect original c64/producer and queue negative regressions"
    VERBATIM)
# Opt-in WorldParticle DynamicVB: no original-UP retry after physical GPU
# submission, but preserve native alpha particles if first-eye binding fails.
add_executable(outrun-vr-r30-particle-gpu-fallback-smoke
    tests/r30_particle_gpu_fallback_smoke.cpp)
target_include_directories(outrun-vr-r30-particle-gpu-fallback-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-r30-particle-gpu-fallback-smoke)
add_custom_command(TARGET outrun-vr-r30-particle-gpu-fallback-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-r30-particle-gpu-fallback-smoke>"
    COMMENT "Run GPU particle pre-draw fallback and protected alpha-owner regression"
    VERBATIM)
add_executable(outrun-vr-stage-extension-owner-smoke tests/stage_extension_direct_owner_smoke.cpp)
add_executable(outrun-vr-rank-marker-fraction-smoke tests/rank_marker_fraction_smoke.cpp)
add_executable(outrun-vr-rank-physical-source-smoke
    tests/rank_marker_physical_source_smoke.cpp)
target_include_directories(outrun-vr-rank-physical-source-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src")
add_dependencies(outrun-vr-host outrun-vr-rank-physical-source-smoke)
add_custom_command(TARGET outrun-vr-rank-physical-source-smoke POST_BUILD
    COMMAND "$<TARGET_FILE:outrun-vr-rank-physical-source-smoke>"
    COMMENT "Run physical rank left/right native callback source regression"
    VERBATIM)

add_executable(outrun-vr-r62-rank-route-1000-smoke tests/r62_rank_route_1000_smoke.cpp)

add_executable(outrun-vr-r30-early-rhw-shadow-smoke tests/r30_early_rhw_shadow_smoke.cpp)
add_executable(outrun-vr-r30-indexed-up-bounds-smoke tests/r30_indexed_up_bounds_smoke.cpp)
add_executable(outrun-vr-r30-shadow-ranges-smoke tests/r30_shadow_ranges_smoke.cpp)
add_executable(outrun-vr-car-base-shadow-stereo-smoke tests/car_base_shadow_stereo_smoke.cpp)
target_include_directories(outrun-vr-car-base-shadow-stereo-smoke PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../src")
target_include_directories(outrun-vr-r30-early-rhw-shadow-smoke PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../src")
target_include_directories(outrun-vr-rank-marker-fraction-smoke PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../src")
add_executable(outrun-vr-goal-progress-owner-smoke tests/goal_progress_owner_smoke.cpp)
add_executable(outrun-vr-semantic-tag-hint-smoke tests/semantic_tag_hint_smoke.cpp)
# Source-compiled 10,000-case end-to-end ownership/eye/menu contract.
add_executable(outrun-vr-r84-dispatch-10000-smoke tests/r84_dispatch_10000_smoke.cpp)
target_include_directories(outrun-vr-r84-dispatch-10000-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src" "${CMAKE_CURRENT_LIST_DIR}/src")

add_executable(outrun-vr-hud-original-wvp-smoke tests/hud_original_wvp_smoke.cpp)
# This smoke test compiles the real shared Win32 UI spacing policy from
# ../src/vr/ui, unlike host-only menu aspect math under vrhost/src.
target_include_directories(outrun-vr-menu-content-aspect-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src"
    "${CMAKE_CURRENT_LIST_DIR}/src"
)
add_executable(outrun-vr-capture-descriptor-smoke tests/desktop_capture_descriptor_cache_smoke.cpp)
target_include_directories(outrun-vr-capture-descriptor-smoke PRIVATE "${CMAKE_CURRENT_LIST_DIR}/src")
target_include_directories(outrun-vr-direct-hold-reuse-smoke PRIVATE "${CMAKE_CURRENT_LIST_DIR}/src")
target_include_directories(outrun-vr-projection-blit-upload-smoke PRIVATE "${CMAKE_CURRENT_LIST_DIR}/src")

add_executable(outrun-vr-r32-policy-smoke tests/r32_policy_smoke.cpp)
target_include_directories(outrun-vr-r32-policy-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src"
)
target_compile_definitions(outrun-vr-r32-policy-smoke PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)

add_executable(outrun-vr-frame-pacing-smoke tests/frame_pacing_diagnostics_smoke.cpp)
target_include_directories(outrun-vr-frame-pacing-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src"
)

add_executable(outrun-vr-cadence-presented-wait-smoke tests/cadence_presented_wait_smoke.cpp)

add_executable(outrun-vr-cadence-schedule-smoke tests/cadence_schedule_smoke.cpp)

add_executable(outrun-vr-eye-extent-smoke tests/xr_eye_extent_smoke.cpp)
target_include_directories(outrun-vr-eye-extent-smoke PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src"
    "${CMAKE_CURRENT_LIST_DIR}/src"
)

foreach(target
    outrun-vr-host
    outrun-vr-diagnostic
    outrun-vr-shader-smoke
    outrun-vr-protocol-v3-smoke
    outrun-vr-core-math-smoke
    outrun-vr-host-state-v3-channel-smoke
    outrun-vr-v2-v3-shadow-conversion-smoke
    outrun-vr-host-pose-v3-validation-smoke
    outrun-vr-runtime-eligibility-smoke
    outrun-vr-r23-verified-bundle-smoke
    outrun-vr-direct-hold-reuse-smoke
    outrun-vr-direct-ack-device-epoch-smoke
    outrun-vr-direct-ring-latest-smoke
    outrun-vr-direct-ring-skip-ack-smoke
    outrun-vr-projection-blit-upload-smoke
    outrun-vr-menu-projection-copy-smoke
    outrun-vr-menu-content-aspect-smoke
    outrun-vr-texture-pack-cursor-smoke
    outrun-vr-dds-fast-request-smoke
    outrun-vr-stage-edge-cull-smoke
    outrun-vr-driver-seat-camera-smoke
    outrun-vr-driver-occupant-smoke
    outrun-vr-driver-seat-pass-smoke
    outrun-vr-quest-stereo-cull-smoke
    outrun-vr-reflection-budget-smoke
    outrun-vr-pause-eye-affine-smoke
    outrun-vr-hud-command-batch-smoke
    outrun-vr-render-command-snapshot-smoke
    outrun-vr-stage-extension-owner-smoke
    outrun-vr-rank-marker-fraction-smoke
    outrun-vr-r62-rank-route-1000-smoke
    outrun-vr-r30-early-rhw-shadow-smoke
    outrun-vr-r30-indexed-up-bounds-smoke
    outrun-vr-r30-particle-gpu-fallback-smoke
    outrun-vr-r30-shadow-ranges-smoke
    outrun-vr-goal-progress-owner-smoke
    outrun-vr-goal-b9200-stack-smoke
    outrun-vr-semantic-tag-hint-smoke
    outrun-vr-r84-dispatch-10000-smoke
    outrun-vr-hud-original-wvp-smoke
    outrun-vr-capture-descriptor-smoke
    outrun-vr-r32-policy-smoke
    outrun-vr-frame-pacing-smoke
    outrun-vr-cadence-presented-wait-smoke
    outrun-vr-cadence-schedule-smoke
    outrun-vr-eye-extent-smoke)
    set_target_properties(${target} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin"
        RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_BINARY_DIR}/bin"
        PDB_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin"
        PDB_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_BINARY_DIR}/bin"
    )
endforeach()
