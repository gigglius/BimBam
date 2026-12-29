#include <jni.h>
#include <dlfcn.h>
#include <android/log.h>

namespace {
constexpr const char* kTag = "BimBamOpenXR";
using XrGetInstanceProcAddr = void*;

jstring MakeResult(JNIEnv* env, const char* message) {
    return env->NewStringUTF(message);
}
}  // namespace

extern "C" JNIEXPORT jstring JNICALL
Java_com_gigglius_robloxvr_VrRuntimeProbe_nativeInspectOpenXrLoader(
        JNIEnv* env, jclass /* clazz */) {
#if !defined(__aarch64__)
    return MakeResult(env, "abi=unsupported; required=arm64-v8a");
#else
    // This is deliberately a loader/entry-point preflight only. It does not
    // create an OpenXR instance, session, Vulkan device, or swapchain.
    void* loader = dlopen("libopenxr_loader.so", RTLD_NOW | RTLD_LOCAL);
    if (loader == nullptr) {
        __android_log_print(ANDROID_LOG_WARN, kTag,
                            "OpenXR loader unavailable: %s", dlerror());
        return MakeResult(env,
                "abi=arm64-v8a; loader=missing; session=not-started");
    }

    dlerror();
    void* entry = dlsym(loader, "xrGetInstanceProcAddr");
    const char* symbolError = dlerror();
    const bool entryPresent = entry != nullptr && symbolError == nullptr;

    __android_log_print(ANDROID_LOG_INFO, kTag,
                        "loader loaded; xrGetInstanceProcAddr=%s",
                        entryPresent ? "present" : "missing");

    dlclose(loader);
    return MakeResult(env, entryPresent
            ? "abi=arm64-v8a; loader=loaded; xrGetInstanceProcAddr=present; session=not-started"
            : "abi=arm64-v8a; loader=loaded; xrGetInstanceProcAddr=missing; session=not-started");
#endif
}
