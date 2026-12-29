# Quest 3 OpenXR/Vulkan foundation

## Scope

This branch separates the Quest 3 VR platform layer from recovery of the
original Roblox 2014 engine. The Android shell and native VR platform code
must be independently buildable and testable. No proprietary Roblox binary
or game data is required by this layer.

## Current implementation in this branch

- Adds an Android NDK CMake target, `bimbam_vr_bridge`.
- Restricts this native bridge to the Quest 3 64-bit ABI, `arm64-v8a`.
- Adds a safe OpenXR loader preflight using `dlopen` and
  `dlsym("xrGetInstanceProcAddr")`.
- Exposes the result to Java so the Android shell can log the loader state.
- Does **not** claim to create an OpenXR instance/session or Vulkan device.

The loader probe is intentionally small. It proves only that the loader
shared object can be loaded and that its main entry point is exported. It
does not prove that a headset runtime is active or that a session can start.

## Required next layers

### 1. OpenXR instance and Android lifecycle

Use the official OpenXR headers and loader, enable the Android instance
extension, provide the Android VM and application context, enumerate the
HMD system, and handle session state transitions. Begin the session only
when the runtime reports READY. End it on STOPPING and release all XR
resources on instance teardown.

### 2. Vulkan runtime compatibility

Enable `XR_KHR_vulkan_enable2` when advertised. Query the runtime's Vulkan
instance/device requirements, select the runtime-approved physical device,
and create the Vulkan device through the OpenXR extension path. Keep queue
family/index selection consistent with the runtime requirements.

### 3. Frame loop and stereo swapchains

Wait for each predicted frame, call `xrBeginFrame`, locate both views at
the predicted display time, acquire/wait/release the two eye swapchain
images, and submit both projection views through `xrEndFrame`. The first
test renderer should draw a simple diagnostic scene with distinct left/right
view markers; it must not depend on Roblox engine code.

### 4. Tracking and controller actions

Create an action set for pose, aim pose, sticks, buttons, triggers, and
haptics. Bind the supported Quest Touch interaction profile. Keep tracking
and input state in the VR platform layer; expose a stable engine-neutral
interface for the recovered 2014 engine later.

### 5. Shader and rendering contract

Use a minimal Vulkan diagnostic shader first. Keep shader compilation,
color-space decisions, and per-eye render targets inside the platform test
renderer. The 2014 engine's shaders and material pipeline are a separate
integration task; do not transplant proprietary modern Roblox shader packs.

### 6. Engine isolation

The OpenXR/Vulkan layer must build and run without loading `libroblox.so`,
`libfmodex.so`, or reading the original OBB. The legacy engine bootstrap
remains gated until a compatible ARM64 engine and verified JNI startup
contract are available.

## Verification gates

- [ ] Android ARM64 native bridge compiles in GitHub Actions.
- [ ] OpenXR loader and entry point are found on Quest 3.
- [ ] OpenXR instance and HMD system initialize on Quest 3.
- [ ] READY/STOPPING lifecycle survives app pause/resume.
- [ ] Runtime-approved Vulkan device and queue initialize.
- [ ] Two independent eye swapchains render and submit.
- [ ] Head pose and Touch controller actions update.
- [ ] Diagnostic scene is stable at headset refresh rate.
- [ ] No dependency on original Roblox engine or game files.

A successful APK build is not evidence that the headset runtime, Vulkan
session, tracking, or stereo rendering has been tested. Those require
Quest 3 hardware verification.
