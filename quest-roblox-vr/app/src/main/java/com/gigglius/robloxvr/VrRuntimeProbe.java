package com.gigglius.robloxvr;

/**
 * Small native preflight for the Quest OpenXR loader.
 *
 * This class intentionally does not start a session. It lets the Android
 * shell report whether the packaged/device loader and its entry point exist
 * before the independent OpenXR session implementation is added.
 */
public final class VrRuntimeProbe {
    static {
        System.loadLibrary("bimbam_vr_bridge");
    }

    private VrRuntimeProbe() {}

    public static native String nativeInspectOpenXrLoader();
}
