# BimBam Unity / Quest 3 migration

This branch starts the Unity-based migration path for BimBam. The target is a standalone Android ARM64 application for Meta Quest 3, using Unity with OpenXR while porting the Roblox 2014 experience into Unity.

## Important boundary

The Artekk 0.4.4 APK is a compiled Unity application. It contains Unity runtime binaries and an OpenXR loader/plugin, but it is not an editable Unity project or a reusable copy of the Unity Editor. Do not copy `libunity.so`, `libil2cpp.so`, or Artekk's game-specific IL2CPP output into BimBam. Create/build BimBam with a properly installed and licensed Unity Editor and compatible Unity packages. Use Artekk only as a compatibility/reference sample unless its author has explicitly licensed reusable source or assets.

## Target

- Device: Meta Quest 3
- Platform: Android, `arm64-v8a`
- Engine: Unity (Editor version to be pinned after package and project compatibility checks)
- XR: OpenXR through Unity XR Plug-in Management
- Input: OpenXR controller input first; hand tracking as a separate follow-up
- Rendering: single-pass/multiview only after confirming Quest runtime and shader compatibility
- Experience: faithful 2014 Roblox-style client, UI, character, camera, and game behavior

## Migration strategy

1. **Foundation:** create a clean Unity project, pin the Editor/package versions, enable Android ARM64, configure Quest OpenXR, and prove a headset-rendered test scene.
2. **Input and camera:** map Quest controller actions, head pose, and locomotion to a clean input abstraction. Add hand tracking only after controller input is stable.
3. **2014 presentation:** recreate the original dashboard, menus, HUD, avatar proportions, materials, lighting, and audio using assets that BimBam is authorized to use.
4. **Client runtime:** port the Roblox 2014 client behavior in layers: scene/world representation, character controller, camera, physics interactions, UI, audio, and game scripts.
5. **Networking:** define a compatible client/server protocol and test against an authorized server implementation. Do not assume the original service endpoints remain available.
6. **Validation:** build an installable Quest APK, test cold launch/resume/suspend, controller tracking, both eye views, performance, and multiplayer.

## Keep the native research

Do not delete `quest-roblox-vr/reverse-engineering`. The existing JNI, EGL, render-loop, and first-frame research is still useful as a behavioral reference for porting the original client. It is not a Unity integration layer and should remain clearly separated from the new Unity implementation.

## Initial project layout

The Unity project should be added under `unity-port/Client` when a Unity Editor-generated project is available. Keep project-specific migration notes and test evidence in this directory. Avoid checking in generated `Library/`, `Temp/`, `obj/`, or local editor caches.

## Acceptance gates

- A clean Android ARM64 build succeeds from the Unity project.
- The app launches on Quest 3 and enters an OpenXR session.
- Head pose updates the Unity camera; left and right eye views are both presented.
- Controller input is received through OpenXR actions.
- No Artekk-specific game assemblies, assets, package identifiers, signing keys, or private data are included.
- Roblox 2014 behavior is marked complete only when implemented and tested, not merely represented by placeholder scenes.

## Current status

This commit documents the migration direction and acceptance gates only. It does not claim that a Unity project, Quest APK, Roblox gameplay port, or OpenXR runtime integration has been built yet.
