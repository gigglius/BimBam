// Quest entry point: NativeActivity + OpenXR (GLES3) driving the 2014 engine and renderer.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <android/asset_manager.h>
#include <android/log.h>
#include <android_native_app_glue.h>
#include <jni.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <sys/stat.h>

#include <cmath>
#include <exception>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../engine/Engine.h"
#include "../engine/Log.h"
#include "../render/Renderer.h"

using namespace bb;

namespace {

constexpr float kMetersPerStud = 0.35f;

#define XR_CHECK(x)                                                         \
    do {                                                                    \
        XrResult r_ = (x);                                                  \
        if (XR_FAILED(r_)) { BB_LOGE("%s failed: %d", #x, (int)r_); return false; } \
    } while (0)

struct Swapchain {
    XrSwapchain handle = XR_NULL_HANDLE;
    int width = 0, height = 0;
    std::vector<XrSwapchainImageOpenGLESKHR> images;
    std::vector<GLuint> fbos;
    GLuint depth = 0;
};

struct App {
    android_app* android = nullptr;
    bool resumed = false;

    EGLDisplay display = EGL_NO_DISPLAY;
    EGLContext context = EGL_NO_CONTEXT;
    EGLSurface surface = EGL_NO_SURFACE;
    EGLConfig config = nullptr;

    XrInstance instance = XR_NULL_HANDLE;
    XrSystemId systemId = XR_NULL_SYSTEM_ID;
    XrSession session = XR_NULL_HANDLE;
    XrSessionState state = XR_SESSION_STATE_UNKNOWN;
    bool sessionRunning = false;
    XrSpace stageSpace = XR_NULL_HANDLE, viewSpace = XR_NULL_HANDLE;
    std::vector<XrViewConfigurationView> viewConfigs;
    std::vector<Swapchain> swapchains;

    XrActionSet actionSet = XR_NULL_HANDLE;
    XrAction moveAction = XR_NULL_HANDLE, turnAction = XR_NULL_HANDLE, jumpAction = XR_NULL_HANDLE;
    bool turnLatched = false;

    std::unique_ptr<Engine> engine;
    std::unique_ptr<Renderer> renderer;
    Assets assets;
    XrTime lastTime = 0;
    uint64_t renderedFrames = 0;
};

bool initEgl(App& app) {
    BB_LOGI("crashstage: EGL get display begin");
    app.display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (app.display == EGL_NO_DISPLAY) { BB_LOGE("crashstage: EGL eglGetDisplay failed error=0x%x", eglGetError()); return false; }
    EGLint major = 0, minor = 0;
    if (eglInitialize(app.display, &major, &minor) != EGL_TRUE) { BB_LOGE("crashstage: EGL eglInitialize failed error=0x%x", eglGetError()); return false; }
    BB_LOGI("crashstage: EGL initialized version=%d.%d", major, minor);
    const EGLint cfgAttr[] = {EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 0,
                              EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
    EGLint n = 0;
    if (!eglChooseConfig(app.display, cfgAttr, &app.config, 1, &n) || n == 0) { BB_LOGE("crashstage: EGL eglChooseConfig failed count=%d error=0x%x", n, eglGetError()); return false; }
    BB_LOGI("crashstage: EGL config selected");
    const EGLint ctxAttr[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    app.context = eglCreateContext(app.display, app.config, EGL_NO_CONTEXT, ctxAttr);
    if (app.context == EGL_NO_CONTEXT) { BB_LOGE("crashstage: EGL eglCreateContext failed error=0x%x", eglGetError()); return false; }
    BB_LOGI("crashstage: EGL ES3 context created");
    const EGLint pbAttr[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
    app.surface = eglCreatePbufferSurface(app.display, app.config, pbAttr);
    if (app.surface == EGL_NO_SURFACE) { BB_LOGE("crashstage: EGL eglCreatePbufferSurface failed error=0x%x", eglGetError()); return false; }
    BB_LOGI("crashstage: EGL pbuffer surface created");
    if (eglMakeCurrent(app.display, app.surface, app.surface, app.context) != EGL_TRUE) { BB_LOGE("crashstage: EGL eglMakeCurrent failed error=0x%x", eglGetError()); return false; }
    BB_LOGI("crashstage: EGL context current");
    return true;
}

XrPath path(App& app, const char* s) {
    XrPath p = XR_NULL_PATH;
    xrStringToPath(app.instance, s, &p);
    return p;
}

bool initActions(App& app) {
    XrActionSetCreateInfo asci{XR_TYPE_ACTION_SET_CREATE_INFO};
    strcpy(asci.actionSetName, "gameplay");
    strcpy(asci.localizedActionSetName, "Gameplay");
    XR_CHECK(xrCreateActionSet(app.instance, &asci, &app.actionSet));
    auto make = [&](XrAction& a, const char* name, XrActionType type) {
        XrActionCreateInfo ci{XR_TYPE_ACTION_CREATE_INFO};
        ci.actionType = type;
        strcpy(ci.actionName, name);
        strcpy(ci.localizedActionName, name);
        return xrCreateAction(app.actionSet, &ci, &a);
    };
    XR_CHECK(make(app.moveAction, "move", XR_ACTION_TYPE_VECTOR2F_INPUT));
    XR_CHECK(make(app.turnAction, "turn", XR_ACTION_TYPE_VECTOR2F_INPUT));
    XR_CHECK(make(app.jumpAction, "jump", XR_ACTION_TYPE_BOOLEAN_INPUT));
    std::vector<XrActionSuggestedBinding> b = {
        {app.moveAction, path(app, "/user/hand/left/input/thumbstick")},
        {app.turnAction, path(app, "/user/hand/right/input/thumbstick")},
        {app.jumpAction, path(app, "/user/hand/right/input/a/click")},
    };
    XrInteractionProfileSuggestedBinding sb{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
    sb.interactionProfile = path(app, "/interaction_profiles/oculus/touch_controller");
    sb.suggestedBindings = b.data();
    sb.countSuggestedBindings = static_cast<uint32_t>(b.size());
    XR_CHECK(xrSuggestInteractionProfileBindings(app.instance, &sb));
    XrSessionActionSetsAttachInfo ai{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
    ai.countActionSets = 1;
    ai.actionSets = &app.actionSet;
    XR_CHECK(xrAttachSessionActionSets(app.session, &ai));
    return true;
}

bool initXr(App& app) {
    BB_LOGI("startup: OpenXR loader initialization begin");
    PFN_xrInitializeLoaderKHR initLoader = nullptr;
    xrGetInstanceProcAddr(XR_NULL_HANDLE, "xrInitializeLoaderKHR", reinterpret_cast<PFN_xrVoidFunction*>(&initLoader));
    if (initLoader) {
        XrLoaderInitInfoAndroidKHR li{XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR};
        li.applicationVM = app.android->activity->vm;
        li.applicationContext = app.android->activity->clazz;
        initLoader(reinterpret_cast<XrLoaderInitInfoBaseHeaderKHR*>(&li));
    }
    const char* exts[] = {XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME, XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME};
    XrInstanceCreateInfoAndroidKHR android{XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR};
    android.applicationVM = app.android->activity->vm;
    android.applicationActivity = app.android->activity->clazz;
    XrInstanceCreateInfo ci{XR_TYPE_INSTANCE_CREATE_INFO};
    ci.next = &android;
    strcpy(ci.applicationInfo.applicationName, "BimBam 2014");
    ci.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);
    ci.enabledExtensionCount = 2;
    ci.enabledExtensionNames = exts;
    XR_CHECK(xrCreateInstance(&ci, &app.instance));
    BB_LOGI("startup: OpenXR instance created");

    XrSystemGetInfo sgi{XR_TYPE_SYSTEM_GET_INFO};
    sgi.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    XR_CHECK(xrGetSystem(app.instance, &sgi, &app.systemId));
    BB_LOGI("startup: OpenXR HMD system acquired");

    PFN_xrGetOpenGLESGraphicsRequirementsKHR getReq = nullptr;
    xrGetInstanceProcAddr(app.instance, "xrGetOpenGLESGraphicsRequirementsKHR", reinterpret_cast<PFN_xrVoidFunction*>(&getReq));
    XrGraphicsRequirementsOpenGLESKHR req{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_ES_KHR};
    if (getReq) getReq(app.instance, app.systemId, &req);

    BB_LOGI("crashstage: EGL initialization begin");
    if (!initEgl(app)) { BB_LOGE("crashstage: EGL initialization aborted"); return false; }
    BB_LOGI("crashstage: EGL initialization complete");

    XrGraphicsBindingOpenGLESAndroidKHR gb{XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR};
    gb.display = app.display;
    gb.config = app.config;
    gb.context = app.context;
    XrSessionCreateInfo sci{XR_TYPE_SESSION_CREATE_INFO};
    sci.next = &gb;
    sci.systemId = app.systemId;
    XR_CHECK(xrCreateSession(app.instance, &sci, &app.session));
    BB_LOGI("startup: OpenXR session created");

    XrReferenceSpaceCreateInfo rs{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    rs.poseInReferenceSpace.orientation.w = 1;
    rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_STAGE;
    if (XR_FAILED(xrCreateReferenceSpace(app.session, &rs, &app.stageSpace))) {
        rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR_EXT;
        if (XR_FAILED(xrCreateReferenceSpace(app.session, &rs, &app.stageSpace))) {
            rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
            XR_CHECK(xrCreateReferenceSpace(app.session, &rs, &app.stageSpace));
        }
    }
    rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
    XR_CHECK(xrCreateReferenceSpace(app.session, &rs, &app.viewSpace));

    uint32_t viewCount = 0;
    xrEnumerateViewConfigurationViews(app.instance, app.systemId, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &viewCount, nullptr);
    app.viewConfigs.resize(viewCount, {XR_TYPE_VIEW_CONFIGURATION_VIEW});
    xrEnumerateViewConfigurationViews(app.instance, app.systemId, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, viewCount, &viewCount,
                                      app.viewConfigs.data());

    uint32_t fmtCount = 0;
    xrEnumerateSwapchainFormats(app.session, 0, &fmtCount, nullptr);
    std::vector<int64_t> formats(fmtCount);
    xrEnumerateSwapchainFormats(app.session, fmtCount, &fmtCount, formats.data());
    int64_t format = GL_RGBA8;
    for (int64_t f : formats)
        if (f == GL_SRGB8_ALPHA8) format = f;

    for (auto& vc : app.viewConfigs) {
        Swapchain sc;
        sc.width = static_cast<int>(vc.recommendedImageRectWidth);
        sc.height = static_cast<int>(vc.recommendedImageRectHeight);
        XrSwapchainCreateInfo sci2{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        sci2.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        sci2.format = format;
        sci2.sampleCount = 1;
        sci2.width = static_cast<uint32_t>(sc.width);
        sci2.height = static_cast<uint32_t>(sc.height);
        sci2.faceCount = 1;
        sci2.arraySize = 1;
        sci2.mipCount = 1;
        XR_CHECK(xrCreateSwapchain(app.session, &sci2, &sc.handle));
        uint32_t imgCount = 0;
        xrEnumerateSwapchainImages(sc.handle, 0, &imgCount, nullptr);
        sc.images.resize(imgCount, {XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR});
        xrEnumerateSwapchainImages(sc.handle, imgCount, &imgCount, reinterpret_cast<XrSwapchainImageBaseHeader*>(sc.images.data()));
        glGenRenderbuffers(1, &sc.depth);
        glBindRenderbuffer(GL_RENDERBUFFER, sc.depth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, sc.width, sc.height);
        sc.fbos.resize(imgCount);
        glGenFramebuffers(static_cast<GLsizei>(imgCount), sc.fbos.data());
        BB_LOGI("crashstage: swapchain eye=%zu size=%dx%d images=%u", app.swapchains.size(), sc.width, sc.height, imgCount);
        for (uint32_t i = 0; i < imgCount; i++) {
            glBindFramebuffer(GL_FRAMEBUFFER, sc.fbos[i]);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sc.images[i].image, 0);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, sc.depth);
            GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
            if (status != GL_FRAMEBUFFER_COMPLETE) { BB_LOGE("crashstage: framebuffer incomplete eye=%zu image=%u status=0x%x glError=0x%x", app.swapchains.size(), i, status, glGetError()); return false; }
        }
        BB_LOGI("crashstage: framebuffer complete eye=%zu", app.swapchains.size());
        app.swapchains.push_back(std::move(sc));
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    BB_LOGI("startup: OpenXR swapchains created");
    if (!initActions(app)) return false;
    app.renderer = std::make_unique<Renderer>();
    app.renderer->init(app.assets.empty() ? nullptr : &app.assets);
    app.renderer->linearOutput = format == GL_SRGB8_ALPHA8;
    BB_LOGI("startup: renderer initialized; OpenXR startup complete");
    return true;
}

CFrame toCFrame(const XrPosef& p) {
    Quat q{p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w};
    return CFrame(Vec3(p.position.x, p.position.y, p.position.z) / kMetersPerStud, Mat3::fromQuat(q));
}

void pollEvents(App& app) {
    XrEventDataBuffer ev{XR_TYPE_EVENT_DATA_BUFFER};
    while (xrPollEvent(app.instance, &ev) == XR_SUCCESS) {
        if (ev.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
            auto* s = reinterpret_cast<XrEventDataSessionStateChanged*>(&ev);
            app.state = s->state;
            if (s->state == XR_SESSION_STATE_READY) {
                XrSessionBeginInfo bi{XR_TYPE_SESSION_BEGIN_INFO};
                bi.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                if (XR_SUCCEEDED(xrBeginSession(app.session, &bi))) app.sessionRunning = true;
            } else if (s->state == XR_SESSION_STATE_STOPPING) {
                xrEndSession(app.session);
                app.sessionRunning = false;
            } else if (s->state == XR_SESSION_STATE_EXITING || s->state == XR_SESSION_STATE_LOSS_PENDING) {
                ANativeActivity_finish(app.android->activity);
            }
        }
        ev = {XR_TYPE_EVENT_DATA_BUFFER};
    }
}

InputState readInput(App& app, XrTime time) {
    InputState in;
    XrActiveActionSet active{app.actionSet, XR_NULL_PATH};
    XrActionsSyncInfo si{XR_TYPE_ACTIONS_SYNC_INFO};
    si.countActiveActionSets = 1;
    si.activeActionSets = &active;
    xrSyncActions(app.session, &si);
    XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO};
    XrActionStateVector2f v{XR_TYPE_ACTION_STATE_VECTOR2F};
    gi.action = app.moveAction;
    if (XR_SUCCEEDED(xrGetActionStateVector2f(app.session, &gi, &v)) && v.isActive) in.move = {v.currentState.x, v.currentState.y};
    gi.action = app.turnAction;
    if (XR_SUCCEEDED(xrGetActionStateVector2f(app.session, &gi, &v)) && v.isActive) {
        // Snap turn (45 degrees) for comfort.
        float x = v.currentState.x;
        if (!app.turnLatched && std::fabs(x) > 0.7f) {
            in.turn = x > 0 ? -0.785398f : 0.785398f;
            app.turnLatched = true;
        } else if (std::fabs(x) < 0.3f) {
            app.turnLatched = false;
        }
    }
    XrActionStateBoolean b{XR_TYPE_ACTION_STATE_BOOLEAN};
    gi.action = app.jumpAction;
    if (XR_SUCCEEDED(xrGetActionStateBoolean(app.session, &gi, &b)) && b.isActive) in.jump = b.currentState;
    XrSpaceLocation loc{XR_TYPE_SPACE_LOCATION};
    if (XR_SUCCEEDED(xrLocateSpace(app.viewSpace, app.stageSpace, time, &loc)) &&
        (loc.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT)) {
        in.hasHead = true;
        in.headLocal = toCFrame(loc.pose);
    }
    return in;
}

void renderFrame(App& app) {
    const uint64_t frameNo = ++app.renderedFrames;
    const bool traceFrame = frameNo <= 3;
    if (traceFrame) BB_LOGI("crashstage: frame %llu wait begin", static_cast<unsigned long long>(frameNo));
    XrFrameState fs{XR_TYPE_FRAME_STATE};
    XrFrameWaitInfo wi{XR_TYPE_FRAME_WAIT_INFO};
    XrResult waitResult = xrWaitFrame(app.session, &wi, &fs);
    if (XR_FAILED(waitResult)) { BB_LOGE("crashstage: frame %llu xrWaitFrame failed result=%d", static_cast<unsigned long long>(frameNo), (int)waitResult); return; }
    XrFrameBeginInfo bi{XR_TYPE_FRAME_BEGIN_INFO};
    XrResult beginResult = xrBeginFrame(app.session, &bi);
    if (XR_FAILED(beginResult)) { BB_LOGE("crashstage: frame %llu xrBeginFrame failed result=%d", static_cast<unsigned long long>(frameNo), (int)beginResult); return; }
    if (traceFrame) BB_LOGI("crashstage: frame %llu begun shouldRender=%d", static_cast<unsigned long long>(frameNo), fs.shouldRender ? 1 : 0);

    double dt = app.lastTime ? (fs.predictedDisplayTime - app.lastTime) / 1e9 : 1 / 72.0;
    app.lastTime = fs.predictedDisplayTime;
    InputState in = readInput(app, fs.predictedDisplayTime);
    if (traceFrame) BB_LOGI("crashstage: frame %llu engine update begin", static_cast<unsigned long long>(frameNo));
    app.engine->update(dt, in);
    if (traceFrame) BB_LOGI("crashstage: frame %llu engine update complete", static_cast<unsigned long long>(frameNo));

    std::vector<XrCompositionLayerProjectionView> projViews;
    XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    std::vector<XrCompositionLayerBaseHeader*> layers;
    if (fs.shouldRender) {
        XrViewLocateInfo vli{XR_TYPE_VIEW_LOCATE_INFO};
        vli.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
        vli.displayTime = fs.predictedDisplayTime;
        vli.space = app.stageSpace;
        XrViewState vs{XR_TYPE_VIEW_STATE};
        std::vector<XrView> views(app.swapchains.size(), {XR_TYPE_VIEW});
        uint32_t n = 0;
        XrResult locateResult = xrLocateViews(app.session, &vli, &vs, static_cast<uint32_t>(views.size()), &n, views.data());
        if (XR_FAILED(locateResult)) BB_LOGE("crashstage: frame %llu xrLocateViews failed result=%d", static_cast<unsigned long long>(frameNo), (int)locateResult);
        else if (traceFrame) BB_LOGI("crashstage: frame %llu located views=%u", static_cast<unsigned long long>(frameNo), n);
        if (XR_FAILED(locateResult) || n != app.swapchains.size()) { BB_LOGE("crashstage: frame %llu invalid view count located=%u swapchains=%zu", static_cast<unsigned long long>(frameNo), n, app.swapchains.size()); n = 0; }

        CFrame camera = app.engine->cameraCFrame();
        CFrame worldFromHead = camera;
        CFrame headInv = in.hasHead ? in.headLocal.inverse() : CFrame();
        if (traceFrame) BB_LOGI("crashstage: frame %llu renderer prepare begin", static_cast<unsigned long long>(frameNo));
        app.renderer->prepare(*app.engine, camera.p);
        if (traceFrame) BB_LOGI("crashstage: frame %llu renderer prepare complete", static_cast<unsigned long long>(frameNo));
        projViews.resize(n, {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW});
        for (uint32_t i = 0; i < n; i++) {
            Swapchain& sc = app.swapchains[i];
            uint32_t idx = 0;
            XrSwapchainImageAcquireInfo ai{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
            XrResult acquireResult = xrAcquireSwapchainImage(sc.handle, &ai, &idx);
            if (XR_FAILED(acquireResult) || idx >= sc.fbos.size()) { BB_LOGE("crashstage: frame %llu eye=%u acquire failed result=%d index=%u fboCount=%zu", static_cast<unsigned long long>(frameNo), i, (int)acquireResult, idx, sc.fbos.size()); continue; }
            XrSwapchainImageWaitInfo swi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
            swi.timeout = XR_INFINITE_DURATION;
            XrResult imageWaitResult = xrWaitSwapchainImage(sc.handle, &swi);
            if (XR_FAILED(imageWaitResult)) { BB_LOGE("crashstage: frame %llu eye=%u image wait failed result=%d", static_cast<unsigned long long>(frameNo), i, (int)imageWaitResult); continue; }
            if (traceFrame) BB_LOGI("crashstage: frame %llu eye=%u render begin", static_cast<unsigned long long>(frameNo), i);
            glBindFramebuffer(GL_FRAMEBUFFER, sc.fbos[idx]);
            glViewport(0, 0, sc.width, sc.height);
            CFrame eyeWorld = worldFromHead * (headInv * toCFrame(views[i].pose));
            Mat4 view = Mat4::fromCFrame(eyeWorld.inverse());
            const XrFovf& f = views[i].fov;
            Mat4 proj = Mat4::perspectiveFov(f.angleLeft, f.angleRight, f.angleUp, f.angleDown, 0.1f, 5000.0f);
            app.renderer->renderView(view, proj, eyeWorld.p);
            GLenum renderError = glGetError();
            if (renderError != GL_NO_ERROR) BB_LOGE("crashstage: frame %llu eye=%u render GL error=0x%x", static_cast<unsigned long long>(frameNo), i, renderError);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);

            XrSwapchainImageReleaseInfo ri{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
            XrResult releaseResult = xrReleaseSwapchainImage(sc.handle, &ri);
            if (XR_FAILED(releaseResult)) BB_LOGE("crashstage: frame %llu eye=%u release failed result=%d", static_cast<unsigned long long>(frameNo), i, (int)releaseResult);
            else if (traceFrame) BB_LOGI("crashstage: frame %llu eye=%u render complete", static_cast<unsigned long long>(frameNo), i);
            projViews[i].pose = views[i].pose;
            projViews[i].fov = views[i].fov;
            projViews[i].subImage.swapchain = sc.handle;
            projViews[i].subImage.imageRect = {{0, 0}, {sc.width, sc.height}};
        }
        layer.space = app.stageSpace;
        layer.viewCount = n;
        layer.views = projViews.data();
        layers.push_back(reinterpret_cast<XrCompositionLayerBaseHeader*>(&layer));
    }
    XrFrameEndInfo ei{XR_TYPE_FRAME_END_INFO};
    ei.displayTime = fs.predictedDisplayTime;
    ei.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    ei.layerCount = static_cast<uint32_t>(layers.size());
    ei.layers = layers.data();
    XrResult endResult = xrEndFrame(app.session, &ei);
    if (XR_FAILED(endResult)) BB_LOGE("crashstage: frame %llu xrEndFrame failed result=%d", static_cast<unsigned long long>(frameNo), (int)endResult);
    else if (traceFrame) BB_LOGI("crashstage: frame %llu submitted layers=%u", static_cast<unsigned long long>(frameNo), ei.layerCount);
}

bool readAsset(android_app* a, const char* name, std::string& out) {
    AAsset* asset = AAssetManager_open(a->activity->assetManager, name, AASSET_MODE_BUFFER);
    if (!asset) return false;
    out.assign(static_cast<const char*>(AAsset_getBuffer(asset)), static_cast<size_t>(AAsset_getLength(asset)));
    AAsset_close(asset);
    return true;
}

bool readFile(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

std::string requestedGameId(android_app* a) {
    if (!a || !a->activity || !a->activity->vm || !a->activity->clazz) return "classic-test";
    JavaVM* vm = a->activity->vm;
    JNIEnv* env = nullptr;
    bool attached = false;
    jint status = vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return "classic-test";
        attached = true;
    } else if (status != JNI_OK) {
        return "classic-test";
    }
    std::string result = "classic-test";
    jclass activityClass = env->GetObjectClass(a->activity->clazz);
    jmethodID getIntent = env->GetMethodID(activityClass, "getIntent", "()Landroid/content/Intent;");
    if (getIntent) {
        jobject intent = env->CallObjectMethod(a->activity->clazz, getIntent);
        if (intent) {
            jclass intentClass = env->GetObjectClass(intent);
            jmethodID getStringExtra = env->GetMethodID(intentClass, "getStringExtra", "(Ljava/lang/String;)Ljava/lang/String;");
            if (getStringExtra) {
                jstring key = env->NewStringUTF("bimbam_game_id");
                auto value = static_cast<jstring>(env->CallObjectMethod(intent, getStringExtra, key));
                if (value && !env->ExceptionCheck()) {
                    const char* chars = env->GetStringUTFChars(value, nullptr);
                    if (chars) {
                        std::string candidate(chars);
                        if (candidate == "morph-test" || candidate == "classic-test") result = candidate;
                        env->ReleaseStringUTFChars(value, chars);
                    }
                }
                env->DeleteLocalRef(key);
            }
            env->DeleteLocalRef(intentClass);
            env->DeleteLocalRef(intent);
        }
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(activityClass);
    if (attached) vm->DetachCurrentThread();
    return result;
}

bool setupEngine(App& app) {
    BB_LOGI("crashstage: engine setup begin");
    android_app* a = app.android;
    std::string ext = a->activity->externalDataPath ? a->activity->externalDataPath : "";
    std::string obbDir = a->activity->obbPath ? a->activity->obbPath : "";
    // The user's own 2014 client data: OBB in the app's obb dir, or an extracted content folder.
    for (const std::string& p : {obbDir + "/main.1.com.roblox.client.obb", ext + "/main.1.com.roblox.client.obb"}) {
        struct stat st;
        if (stat(p.c_str(), &st) == 0) app.assets.addSource(openZipSource(p));
    }
    app.assets.addSource(openDirSource(ext + "/content2014"));
    BB_LOGI("2014 assets: put main.1.com.roblox.client.obb in %s", obbDir.c_str());

    BB_LOGI("startup: asset sources configured (%s)", app.assets.empty() ? "no OBB/content source" : "content source available");
    BB_LOGI("crashstage: Engine construction begin");
    try {
        app.engine = std::make_unique<Engine>();
    } catch (const std::exception& e) {
        BB_LOGE("crashstage: Engine construction failed: %s", e.what());
        return false;
    } catch (...) {
        BB_LOGE("crashstage: Engine construction failed: unknown exception");
        return false;
    }
    BB_LOGI("crashstage: Engine construction complete");
    std::string xml, err;
    const std::string gameId = requestedGameId(a);
    const std::string selectedPlace = ext + "/" + gameId + ".rbxlx";
    BB_LOGI("game selection: id=%s place=%s", gameId.c_str(), selectedPlace.c_str());
    bool havePlace = readFile(selectedPlace, xml);
    if (!havePlace) havePlace = readFile(ext + "/place.rbxlx", xml);
    if (!havePlace) havePlace = readAsset(a, ("places/" + gameId + ".rbxlx").c_str(), xml);
    if (!havePlace) havePlace = readAsset(a, "places/place.rbxlx", xml);
    BB_LOGI("crashstage: place input available=%d bytes=%zu", havePlace ? 1 : 0, xml.size());
    if (havePlace) {
        BB_LOGI("crashstage: place XML load begin");
        if (app.engine->loadPlaceXml(xml, err)) BB_LOGI("crashstage: place XML load complete");
        else { BB_LOGE("crashstage: place XML load failed: %s", err.c_str()); BB_LOGI("crashstage: default place fallback begin"); app.engine->loadDefaultPlace(); BB_LOGI("crashstage: default place fallback complete"); }
    } else { BB_LOGI("crashstage: no place file; default place fallback begin"); app.engine->loadDefaultPlace(); BB_LOGI("crashstage: default place fallback complete"); }
    BB_LOGI("crashstage: Engine::start begin");
    app.engine->start();
    BB_LOGI("crashstage: Engine::start complete");
    std::string demo;
    if (readAsset(a, "scripts/demo.lua", demo)) { BB_LOGI("crashstage: demo Lua execution begin bytes=%zu", demo.size()); bool ok = app.engine->scripts().runString(demo, "demo"); BB_LOGI("crashstage: demo Lua execution returned ok=%d", ok ? 1 : 0); }
    else BB_LOGI("crashstage: no demo Lua asset");
    BB_LOGI("crashstage: engine setup complete");
    return true;
}

void handleCmd(android_app* a, int32_t cmd) {
    auto* app = static_cast<App*>(a->userData);
    if (cmd == APP_CMD_RESUME) app->resumed = true;
    if (cmd == APP_CMD_PAUSE) app->resumed = false;
}

}  // namespace

void android_main(android_app* a) {
    if (a && a->activity && a->activity->internalDataPath) setLogFilePath(std::string(a->activity->internalDataPath) + "/crashlog.txt");
    BB_LOGI("startup: NativeActivity android_main entered");
    BB_LOGI("diagnostics: persistent log path=%s/crashlog.txt", a->activity->internalDataPath ? a->activity->internalDataPath : "unavailable");
    App app;
    app.android = a;
    a->userData = &app;
    a->onAppCmd = handleCmd;
    if (!setupEngine(app)) {
        BB_LOGE("startup: engine setup failed; stopping activity safely");
        ANativeActivity_finish(a->activity);
        return;
    }
    BB_LOGI("startup: entering OpenXR initialization");
    if (!initXr(app)) {
        BB_LOGE("OpenXR initialisation failed; this build needs a Quest/OpenXR runtime");
        ANativeActivity_finish(a->activity);
    }
    while (!a->destroyRequested) {
        int events;
        android_poll_source* src;
        int timeout = (!app.resumed && !app.sessionRunning) ? -1 : 0;
        while (ALooper_pollOnce(timeout, nullptr, &events, reinterpret_cast<void**>(&src)) >= 0) {
            if (src) src->process(a, src);
            if (a->destroyRequested) break;
            timeout = 0;
        }
        if (app.instance == XR_NULL_HANDLE) continue;
        pollEvents(app);
        if (app.sessionRunning) renderFrame(app);
    }
    app.renderer.reset();
    app.engine.reset();
    if (app.session) xrDestroySession(app.session);
    if (app.instance) xrDestroyInstance(app.instance);
}
