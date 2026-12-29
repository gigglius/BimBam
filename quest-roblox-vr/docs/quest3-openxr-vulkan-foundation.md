# Quest 3 OpenXR/Vulkan foundation

## Scope

This branch separates the Quest 3 VR platform layer from recovery of the
original Roblox 2014 engine. The Android shell and native VR platform code
are designed to build independently. No proprietary Roblox binary or game
data is loaded by this platform layer.

## Implemented source

- The Android NDK target is `bimbam_vr_bridge`, restricted to `arm64-v8a`.
- CMake fetches and builds the Khronos OpenXR loader from the Apache-2.0
  OpenXR-SDK-Source release tag `release-1.1.50`.
- Android activity `onResume` starts the native XR worker; `onPause`
  requests shutdown and joins it.
- Native startup checks `XR_KHR_android_create_instance` and
  `XR_KHR_vulkan_enable`, creates the OpenXR instance with the Android VM
  and Activity, and queries the HMD system.
- Vulkan physical-device selection is performed with
  `xrGetVulkanGraphicsDeviceKHR`; required instance and device extensions
  are queried from the runtime before creating Vulkan objects.
- The worker handles OpenXR READY, STOPPING, EXITING and loss-pending
  events. It waits for predicted frame timing and locates both eye views.
- Two independent Vulkan-backed OpenXR swapchains are created.
- Quest Touch bindings include left/right grip and aim poses, thumbsticks,
  trigger values, face buttons and haptic outputs.
- A standalone Vulkan triangle diagnostic is drawn separately into the
  left and right swapchains. The eye-specific horizontal offsets and colors
  make incorrect eye routing or duplicated-eye output easier to detect.
- All of this is independent of the original 2014 Roblox JNI bootstrap.

## Current limits

- The implementation currently uses `XR_KHR_vulkan_enable` (the original
  Vulkan binding extension), not `XR_KHR_vulkan_enable2`. It queries the
  runtime-approved physical device and extension lists before device
  creation.
- The diagnostic triangle is a platform test pattern, not a Roblox scene.
  Its per-eye shift is deliberately diagnostic and is not the final
  head-pose-derived world camera projection.
- Haptic actions are created and bound, with a short test pulse on a face-button
  press. Gameplay-specific haptic mapping is not implemented. Button and trigger
  state is not yet exposed through a stable engine-neutral public interface.
- The Vulkan instance API version is checked against the runtime-reported
  minimum and the loader-supported version before instance creation.
- No Quest 3 hardware result is claimed. GitHub Actions must first compile
  the native code; the instance, session, tracking, swapchains and visual
  stereo output still require headset testing.
- No color-space/tone-mapping match to the 2014 renderer has been attempted.

## Verification gates

- [ ] Android ARM64 CMake/Gradle build succeeds with the Khronos loader.
- [ ] OpenXR loader discovers the Quest runtime.
- [ ] OpenXR instance and HMD system initialize on Quest 3.
- [ ] READY/STOPPING lifecycle survives app pause/resume.
- [ ] Runtime-approved Vulkan physical device and queue initialize.
- [ ] Both eye swapchains acquire, render, release and submit.
- [ ] Head pose and Touch controller actions update.
- [ ] Stereo diagnostic triangle is visibly separated and stable at headset
      refresh rate.
- [ ] No dependency on original Roblox engine or game files.

A successful APK build is not evidence that the headset runtime, Vulkan
session, tracking or stereo rendering has been tested. Those require Quest 3
hardware verification.
