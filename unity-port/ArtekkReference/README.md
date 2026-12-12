# Artekk 0.4.4 reference package

The original user-supplied APK is approximately 237 MB. It is not embedded in this Git repository because the available GitHub file operation cannot upload a binary of this size. Keep the APK unchanged in local storage or publish it privately as a GitHub Release asset/Git LFS object only if you have the right to redistribute it.

## Local extraction

```bash
python tools/import_artekk_reference.py "/path/to/Artekk 0.4.4.apk"
```

The script extracts all APK entries under `unity-port/ArtekkReference/extracted/` and writes a SHA-256 extraction report. The APK itself remains untouched.

## Integration boundary

This is a reference archive, not a Unity project. Do not blindly copy Artekk's `libunity.so`, `libil2cpp.so`, `libgame.so`, game assets, package identifiers, signing material, or app-specific managed metadata into BimBam. These are compiled/runtime or game-specific components. Rebuild BimBam with the Unity Editor and packages declared in `unity-port/Client/Packages/manifest.json`; use extracted material for compatibility inspection only unless its license expressly permits reuse.

The APK's Unity OpenXR subsystem manifest reports plugin version 1.18.0. Its `boot.config` also contains Unity XR startup flags. Treat those as observed reference values, not proof that every flag is supported by a new BimBam Unity project.
