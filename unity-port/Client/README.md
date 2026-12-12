# BimBam Unity Client

Initial Unity project scaffold for the Quest 3 migration.

## Editor and packages

- Unity Editor baseline: 6000.6.0f1
- OpenXR: 1.18.0
- XR Plug-in Management: 4.5.0
- Input System: 1.14.2

The package manifest pins the initial package set. Unity Package Manager must resolve the versions successfully before this scaffold is considered importable. If Unity reports a package/editor incompatibility, update the manifest and record the tested versions rather than silently substituting packages.

## First editor setup

1. Install Unity 6000.6 with Android Build Support, Android SDK & NDK Tools, and OpenJDK.
2. Open this folder in Unity Hub.
3. Let Package Manager resolve `Packages/manifest.json`.
4. In Project Settings > XR Plug-in Management, enable OpenXR for Android.
5. In OpenXR Android settings, enable the Meta Quest feature group required by the installed Meta/Unity package versions.
6. Select Android / Meta Quest as the build target, set scripting backend to IL2CPP, and set target architecture to ARM64.
7. Create a startup scene with an XR Origin and a Main Camera under its Camera Offset. Add `BimBam.XR.BimBamXRStatus` to a scene object.
8. Add the startup scene to Build Profiles / Scenes In Build and build to a Quest 3.

## First acceptance test

- Unity resolves all packages without errors.
- Android ARM64 player build completes.
- App starts on Quest 3 and enters the OpenXR runtime.
- Head pose updates the XR camera.
- Diagnostic logs show the head device and, when paired, left/right controller devices.

This scaffold does not yet contain the Roblox client, a full avatar, locomotion, hand tracking, multiplayer, or a verified Quest APK. Those are separate milestones.
