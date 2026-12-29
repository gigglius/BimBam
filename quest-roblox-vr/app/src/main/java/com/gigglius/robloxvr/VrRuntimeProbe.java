package com.gigglius.robloxvr;

import android.app.Activity;

/**
 * Native Quest OpenXR/Vulkan platform entry points.
 * The session is independent of the legacy Roblox 2014 engine.
 */
public final class VrRuntimeProbe {
    static {
        System.loadLibrary("bimbam_vr_bridge");
    }

    private VrRuntimeProbe() {}

    public static native String nativeInspectOpenXrLoader();
    public static native boolean nativeStartSession(Activity activity);
    public static native void nativeStopSession();
}
