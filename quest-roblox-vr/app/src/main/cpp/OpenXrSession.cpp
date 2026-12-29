#define XR_USE_PLATFORM_ANDROID
#define XR_USE_GRAPHICS_API_VULKAN
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <vulkan/vulkan.h>
#include <android/log.h>
#include <jni.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {
constexpr char TAG[] = "BimBamOpenXR";
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__)

bool xrOk(XrResult r, const char* what) {
    if (XR_SUCCEEDED(r)) return true;
    LOGE("%s: OpenXR error %d", what, (int)r);
    return false;
}
bool vkOk(VkResult r, const char* what) {
    if (r == VK_SUCCESS) return true;
    LOGE("%s: Vulkan error %d", what, (int)r);
    return false;
}

std::vector<const char*> splitExtensions(const std::string& text) {
    std::vector<const char*> names;
    static thread_local std::vector<std::string> storage;
    storage.clear();
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find(' ', pos);
        if (end == std::string::npos) end = text.size();
        if (end > pos) storage.emplace_back(text.substr(pos, end - pos));
        pos = end + 1;
    }
    for (const auto& s : storage) names.push_back(s.c_str());
    return names;
}

bool hasExtension(const char* wanted) {
    uint32_t count = 0;
    if (!xrOk(xrEnumerateInstanceExtensionProperties(nullptr, 0, &count, nullptr),
              "enumerate extensions count")) return false;
    std::vector<XrExtensionProperties> props(count);
    for (auto& p : props) p.type = XR_TYPE_EXTENSION_PROPERTIES;
    if (!xrOk(xrEnumerateInstanceExtensionProperties(nullptr, count, &count,
              props.data()), "enumerate extensions")) return false;
    for (const auto& p : props)
        if (std::strcmp(p.extensionName, wanted) == 0) return true;
    return false;
}

struct Eye {
    XrSwapchain swapchain{XR_NULL_HANDLE};
    uint32_t width{0}, height{0};
    std::vector<XrSwapchainImageVulkanKHR> images;
};

struct Runtime {
    JavaVM* vm{};
    jobject activity{};
    std::atomic<bool> stop{false};
    std::thread thread;
    XrInstance instance{XR_NULL_HANDLE};
    XrSystemId system{XR_NULL_SYSTEM_ID};
    XrSession session{XR_NULL_HANDLE};
    XrSpace local{XR_NULL_HANDLE};
    VkInstance vkInstance{VK_NULL_HANDLE};
    VkPhysicalDevice physical{VK_NULL_HANDLE};
    VkDevice device{VK_NULL_HANDLE};
    VkQueue queue{VK_NULL_HANDLE};
    uint32_t queueFamily{};
    VkCommandPool commandPool{VK_NULL_HANDLE};
    VkCommandBuffer commands[2]{};
    VkFence fence{VK_NULL_HANDLE};
    Eye eyes[2];
    XrView views[2]{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}};
    XrViewConfigurationView viewConfig[2]{
        {XR_TYPE_VIEW_CONFIGURATION_VIEW}, {XR_TYPE_VIEW_CONFIGURATION_VIEW}};
    XrActionSet actionSet{XR_NULL_HANDLE};
    XrAction gripPose[2]{XR_NULL_HANDLE, XR_NULL_HANDLE};
    XrAction aimPose[2]{XR_NULL_HANDLE, XR_NULL_HANDLE};
    XrAction stick[2]{XR_NULL_HANDLE, XR_NULL_HANDLE};
    XrAction trigger{XR_NULL_HANDLE};
    XrAction faceButtons{XR_NULL_HANDLE};
    XrAction haptic{XR_NULL_HANDLE};
    XrPath hands[2]{XR_NULL_PATH, XR_NULL_PATH};
    XrSpace gripSpaces[2]{XR_NULL_HANDLE, XR_NULL_HANDLE};
    XrSpace aimSpaces[2]{XR_NULL_HANDLE, XR_NULL_HANDLE};
    bool running{false};
    bool inputReady{false};
    unsigned frameNumber{0};

    bool initialize();
    bool createVulkan();
    bool createSwapchains();
    bool createInput();
    void run();
    void events();
    void frame();
    void shutdown();
};

std::mutex runtimeMutex;
std::unique_ptr<Runtime> activeRuntime;

bool Runtime::initialize() {
    if (!hasExtension(XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME) ||
        !hasExtension(XR_KHR_VULKAN_ENABLE_EXTENSION_NAME)) {
        LOGE("Quest runtime must expose XR_KHR_android_create_instance and XR_KHR_vulkan_enable");
        return false;
    }
    const char* extensions[] = {
        XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME,
        XR_KHR_VULKAN_ENABLE_EXTENSION_NAME
    };
    XrInstanceCreateInfoAndroidKHR androidInfo{
        XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR};
    androidInfo.applicationVM = vm;
    androidInfo.applicationActivity = activity;
    XrInstanceCreateInfo ci{XR_TYPE_INSTANCE_CREATE_INFO};
    ci.next = &androidInfo;
    std::strncpy(ci.applicationInfo.applicationName, "BimBam VR",
                 XR_MAX_APPLICATION_NAME_SIZE - 1);
    std::strncpy(ci.applicationInfo.engineName, "BimBam OpenXR Platform",
                 XR_MAX_ENGINE_NAME_SIZE - 1);
    ci.applicationInfo.applicationVersion = 1;
    ci.applicationInfo.engineVersion = 1;
    ci.applicationInfo.apiVersion = XR_CURRENT_API_VERSION;
    ci.enabledExtensionCount = 2;
    ci.enabledExtensionNames = extensions;
    if (!xrOk(xrCreateInstance(&ci, &instance), "xrCreateInstance")) return false;

    XrSystemGetInfo si{XR_TYPE_SYSTEM_GET_INFO};
    si.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    if (!xrOk(xrGetSystem(instance, &si, &system), "xrGetSystem")) return false;

    PFN_xrGetVulkanGraphicsRequirementsKHR getRequirements{};
    if (!xrOk(xrGetInstanceProcAddr(instance, "xrGetVulkanGraphicsRequirementsKHR",
        reinterpret_cast<PFN_xrVoidFunction*>(&getRequirements)),
        "get Vulkan requirements function")) return false;
    XrVulkanGraphicsRequirementsKHR req{XR_TYPE_VULKAN_GRAPHICS_REQUIREMENTS_KHR};
    if (!xrOk(getRequirements(instance, system, &req),
              "xrGetVulkanGraphicsRequirementsKHR")) return false;
    LOGI("Runtime Vulkan API range %u.%u.%u..%u.%u.%u",
        XR_VERSION_MAJOR(req.minApiVersionSupported),
        XR_VERSION_MINOR(req.minApiVersionSupported),
        XR_VERSION_PATCH(req.minApiVersionSupported),
        XR_VERSION_MAJOR(req.maxApiVersionSupported),
        XR_VERSION_MINOR(req.maxApiVersionSupported),
        XR_VERSION_PATCH(req.maxApiVersionSupported));

    if (!createVulkan()) return false;

    XrGraphicsBindingVulkanKHR binding{XR_TYPE_GRAPHICS_BINDING_VULKAN_KHR};
    binding.instance = vkInstance;
    binding.physicalDevice = physical;
    binding.device = device;
    binding.queueFamilyIndex = queueFamily;
    binding.queueIndex = 0;
    XrSessionCreateInfo sessionInfo{XR_TYPE_SESSION_CREATE_INFO};
    sessionInfo.next = &binding;
    sessionInfo.systemId = system;
    if (!xrOk(xrCreateSession(instance, &sessionInfo, &session),
              "xrCreateSession")) return false;

    XrReferenceSpaceCreateInfo spaceInfo{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    spaceInfo.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    spaceInfo.poseInReferenceSpace.orientation.w = 1.f;
    if (!xrOk(xrCreateReferenceSpace(session, &spaceInfo, &local),
              "xrCreateReferenceSpace")) return false;

    uint32_t count = 0;
    if (!xrOk(xrEnumerateViewConfigurationViews(instance, system,
        XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &count, nullptr),
        "view config count") || count != 2) return false;
    if (!xrOk(xrEnumerateViewConfigurationViews(instance, system,
        XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 2, &count, viewConfig),
        "view config")) return false;

    if (!createSwapchains() || !createInput()) return false;
    LOGI("OpenXR instance and HMD system initialized; session and two eye swapchains ready");
    return true;
}

bool Runtime::createVulkan() {
    PFN_xrGetVulkanInstanceExtensionsKHR getInstExt{};
    PFN_xrGetVulkanDeviceExtensionsKHR getDevExt{};
    PFN_xrGetVulkanGraphicsDeviceKHR getGraphicsDevice{};
    auto get = [&](const char* name, PFN_xrVoidFunction* fn) {
        return xrOk(xrGetInstanceProcAddr(instance, name, fn), name);
    };
    if (!get("xrGetVulkanInstanceExtensionsKHR",
             reinterpret_cast<PFN_xrVoidFunction*>(&getInstExt)) ||
        !get("xrGetVulkanDeviceExtensionsKHR",
             reinterpret_cast<PFN_xrVoidFunction*>(&getDevExt)) ||
        !get("xrGetVulkanGraphicsDeviceKHR",
             reinterpret_cast<PFN_xrVoidFunction*>(&getGraphicsDevice))) return false;

    uint32_t n = 0;
    if (!xrOk(getInstExt(instance, system, 0, &n, nullptr),
              "Vulkan instance extension count")) return false;
    std::string instanceExts(n, '\0');
    if (!xrOk(getInstExt(instance, system, n, &n, instanceExts.data()),
              "Vulkan instance extensions")) return false;
    auto instanceNames = splitExtensions(instanceExts);

    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "BimBam VR";
    app.applicationVersion = 1;
    app.pEngineName = "BimBam";
    app.engineVersion = 1;
    app.apiVersion = VK_API_VERSION_1_0;
    VkInstanceCreateInfo vi{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    vi.pApplicationInfo = &app;
    vi.enabledExtensionCount = static_cast<uint32_t>(instanceNames.size());
    vi.ppEnabledExtensionNames = instanceNames.data();
    if (!vkOk(vkCreateInstance(&vi, nullptr, &vkInstance), "vkCreateInstance"))
        return false;

    if (!xrOk(getGraphicsDevice(instance, system, vkInstance, &physical),
              "xrGetVulkanGraphicsDeviceKHR")) return false;

    if (!xrOk(getDevExt(instance, system, 0, &n, nullptr),
              "Vulkan device extension count")) return false;
    std::string deviceExts(n, '\0');
    if (!xrOk(getDevExt(instance, system, n, &n, deviceExts.data()),
              "Vulkan device extensions")) return false;
    auto deviceNames = splitExtensions(deviceExts);

    uint32_t familyCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &familyCount, nullptr);
    std::vector<VkQueueFamilyProperties> families(familyCount);
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &familyCount, families.data());
    bool found = false;
    for (uint32_t i = 0; i < familyCount; ++i) {
        if (families[i].queueCount && (families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)) {
            queueFamily = i;
            found = true;
            break;
        }
    }
    if (!found) { LOGE("Runtime-selected GPU has no graphics queue"); return false; }

    float priority = 1.f;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueFamilyIndex = queueFamily;
    qi.queueCount = 1;
    qi.pQueuePriorities = &priority;
    VkPhysicalDeviceFeatures features{};
    VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    di.queueCreateInfoCount = 1;
    di.pQueueCreateInfos = &qi;
    di.enabledExtensionCount = static_cast<uint32_t>(deviceNames.size());
    di.ppEnabledExtensionNames = deviceNames.data();
    di.pEnabledFeatures = &features;
    if (!vkOk(vkCreateDevice(physical, &di, nullptr, &device), "vkCreateDevice"))
        return false;
    vkGetDeviceQueue(device, queueFamily, 0, &queue);

    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(physical, &properties);
    LOGI("OpenXR-selected Vulkan GPU: %s; graphics queue family %u",
         properties.deviceName, queueFamily);

    VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pool.queueFamilyIndex = queueFamily;
    if (!vkOk(vkCreateCommandPool(device, &pool, nullptr, &commandPool),
              "vkCreateCommandPool")) return false;
    VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    alloc.commandPool = commandPool;
    alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    alloc.commandBufferCount = 2;
    if (!vkOk(vkAllocateCommandBuffers(device, &alloc, commands),
              "vkAllocateCommandBuffers")) return false;
    VkFenceCreateInfo fenceInfo{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    if (!vkOk(vkCreateFence(device, &fenceInfo, nullptr, &fence),
              "vkCreateFence")) return false;
    return true;
}

bool Runtime::createSwapchains() {
    uint32_t count = 0;
    if (!xrOk(xrEnumerateSwapchainFormats(session, 0, &count, nullptr),
              "swapchain format count")) return false;
    std::vector<int64_t> formats(count);
    if (!xrOk(xrEnumerateSwapchainFormats(session, count, &count, formats.data()),
              "swapchain formats")) return false;
    int64_t format = 0;
    const int64_t candidates[] = {VK_FORMAT_R8G8B8A8_SRGB,
        VK_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_R8G8B8A8_UNORM,
        VK_FORMAT_B8G8R8A8_UNORM};
    for (int64_t candidate : candidates)
        if (std::find(formats.begin(), formats.end(), candidate) != formats.end()) {
            format = candidate; break;
        }
    if (!format) { LOGE("No supported RGBA/BGRA 8-bit swapchain format"); return false; }

    for (int eye = 0; eye < 2; ++eye) {
        Eye& e = eyes[eye];
        e.width = viewConfig[eye].recommendedImageRectWidth;
        e.height = viewConfig[eye].recommendedImageRectHeight;
        XrSwapchainCreateInfo ci{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        ci.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT |
                        XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT;
        ci.format = format;
        ci.sampleCount = 1;
        ci.width = e.width;
        ci.height = e.height;
        ci.faceCount = 1;
        ci.arraySize = 1;
        ci.mipCount = 1;
        if (!xrOk(xrCreateSwapchain(session, &ci, &e.swapchain),
                  eye == 0 ? "create left swapchain" : "create right swapchain"))
            return false;
        uint32_t images = 0;
        if (!xrOk(xrEnumerateSwapchainImages(e.swapchain, 0, &images, nullptr),
                  "swapchain image count")) return false;
        e.images.resize(images);
        for (auto& image : e.images) image.type = XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR;
        if (!xrOk(xrEnumerateSwapchainImages(e.swapchain, images, &images,
            reinterpret_cast<XrSwapchainImageBaseHeader*>(e.images.data())),
            "enumerate Vulkan swapchain images")) return false;
    }
    LOGI("Created independent left and right eye swapchains");
    return true;
}

bool Runtime::createInput() {
    XrActionSetCreateInfo set{XR_TYPE_ACTION_SET_CREATE_INFO};
    std::strncpy(set.actionSetName, "gameplay", XR_MAX_ACTION_SET_NAME_SIZE - 1);
    std::strncpy(set.localizedActionSetName, "Gameplay",
                 XR_MAX_LOCALIZED_ACTION_SET_NAME_SIZE - 1);
    if (!xrOk(xrCreateActionSet(instance, &set, &actionSet), "xrCreateActionSet"))
        return false;
    xrStringToPath(instance, "/user/hand/left", &hands[0]);
    xrStringToPath(instance, "/user/hand/right", &hands[1]);

    auto action = [&](const char* name, XrActionType type, XrAction* out,
                      bool both = false) {
        XrActionCreateInfo ci{XR_TYPE_ACTION_CREATE_INFO};
        std::strncpy(ci.actionName, name, XR_MAX_ACTION_NAME_SIZE - 1);
        std::strncpy(ci.localizedActionName, name,
                     XR_MAX_LOCALIZED_ACTION_NAME_SIZE - 1);
        ci.actionType = type;
        ci.countSubactionPaths = both ? 2 : 0;
        ci.subactionPaths = both ? hands : nullptr;
        return xrOk(xrCreateAction(actionSet, &ci, out), name);
    };
    for (int h = 0; h < 2; ++h) {
        if (!action(h == 0 ? "left_grip_pose" : "right_grip_pose",
                    XR_ACTION_TYPE_POSE_INPUT, &gripPose[h]) ||
            !action(h == 0 ? "left_aim_pose" : "right_aim_pose",
                    XR_ACTION_TYPE_POSE_INPUT, &aimPose[h]) ||
            !action(h == 0 ? "left_thumbstick" : "right_thumbstick",
                    XR_ACTION_TYPE_VECTOR2F_INPUT, &stick[h])) return false;
    }
    if (!action("trigger", XR_ACTION_TYPE_FLOAT_INPUT, &trigger, true) ||
        !action("face_buttons", XR_ACTION_TYPE_BOOLEAN_INPUT, &faceButtons, true) ||
        !action("haptic", XR_ACTION_TYPE_VIBRATION_OUTPUT, &haptic, true)) return false;

    auto path = [&](const char* s, XrPath* p) {
        return xrOk(xrStringToPath(instance, s, p), s);
    };
    const char* names[] = {
        "/user/hand/left/input/grip/pose", "/user/hand/right/input/grip/pose",
        "/user/hand/left/input/aim/pose", "/user/hand/right/input/aim/pose",
        "/user/hand/left/input/thumbstick", "/user/hand/right/input/thumbstick",
        "/user/hand/left/input/trigger/value", "/user/hand/right/input/trigger/value",
        "/user/hand/left/input/x/click", "/user/hand/left/input/y/click",
        "/user/hand/right/input/a/click", "/user/hand/right/input/b/click",
        "/user/hand/left/output/haptic", "/user/hand/right/output/haptic"
    };
    XrPath p[14]{};
    for (int i = 0; i < 14; ++i) if (!path(names[i], &p[i])) return false;
    XrActionSuggestedBinding b[] = {
        {gripPose[0],p[0]}, {gripPose[1],p[1]}, {aimPose[0],p[2]}, {aimPose[1],p[3]},
        {stick[0],p[4]}, {stick[1],p[5]}, {trigger,p[6]}, {trigger,p[7]},
        {faceButtons,p[8]}, {faceButtons,p[9]}, {faceButtons,p[10]}, {faceButtons,p[11]},
        {haptic,p[12]}, {haptic,p[13]}
    };
    XrPath profile;
    if (!path("/interaction_profiles/oculus/touch_controller", &profile)) return false;
    XrInteractionProfileSuggestedBinding suggested{
        XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
    suggested.interactionProfile = profile;
    suggested.countSuggestedBindings = 14;
    suggested.suggestedBindings = b;
    if (!xrOk(xrSuggestInteractionProfileBindings(instance, &suggested),
              "suggest Touch controller bindings")) return false;
    XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
    attach.countActionSets = 1;
    attach.actionSets = &actionSet;
    if (!xrOk(xrAttachSessionActionSets(session, &attach), "attach action sets"))
        return false;

    for (int h = 0; h < 2; ++h) {
        XrActionSpaceCreateInfo ci{XR_TYPE_ACTION_SPACE_CREATE_INFO};
        ci.action = gripPose[h];
        ci.subactionPath = hands[h];
        ci.poseInActionSpace.orientation.w = 1.f;
        if (!xrOk(xrCreateActionSpace(session, &ci, &gripSpaces[h]),
                  "create grip action space")) return false;
        ci.action = aimPose[h];
        if (!xrOk(xrCreateActionSpace(session, &ci, &aimSpaces[h]),
                  "create aim action space")) return false;
    }
    inputReady = true;
    LOGI("Quest Touch pose, thumbstick, trigger, face-button and haptic actions attached");
    return true;
}

void Runtime::events() {
    XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
    while (xrPollEvent(instance, &event) == XR_SUCCESS) {
        if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
            auto* state = reinterpret_cast<XrEventDataSessionStateChanged*>(&event);
            LOGI("Session state=%d", (int)state->state);
            if (state->state == XR_SESSION_STATE_READY && !running) {
                XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO};
                begin.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                if (xrOk(xrBeginSession(session, &begin), "xrBeginSession")) running = true;
            } else if (state->state == XR_SESSION_STATE_STOPPING && running) {
                xrOk(xrEndSession(session), "xrEndSession");
                running = false;
            } else if (state->state == XR_SESSION_STATE_EXITING ||
                       state->state == XR_SESSION_STATE_LOSS_PENDING) stop = true;
        } else if (event.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) {
            stop = true;
        }
        event = {XR_TYPE_EVENT_DATA_BUFFER};
    }
}

void Runtime::frame() {
    XrFrameWaitInfo wi{XR_TYPE_FRAME_WAIT_INFO};
    XrFrameState fs{XR_TYPE_FRAME_STATE};
    if (!xrOk(xrWaitFrame(session, &wi, &fs), "xrWaitFrame")) return;
    XrFrameBeginInfo bi{XR_TYPE_FRAME_BEGIN_INFO};
    if (!xrOk(xrBeginFrame(session, &bi), "xrBeginFrame")) return;

    XrViewState vs{XR_TYPE_VIEW_STATE};
    XrViewLocateInfo locate{XR_TYPE_VIEW_LOCATE_INFO};
    locate.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    locate.displayTime = fs.predictedDisplayTime;
    locate.space = local;
    uint32_t viewCount = 0;
    bool good = xrOk(xrLocateViews(session, &locate, &vs, 2, &viewCount, views),
                     "xrLocateViews") && viewCount == 2;

    if (good && frameNumber % 120 == 0) {
        const float headX = (views[0].pose.position.x + views[1].pose.position.x) * 0.5f;
        const float headY = (views[0].pose.position.y + views[1].pose.position.y) * 0.5f;
        const float headZ = (views[0].pose.position.z + views[1].pose.position.z) * 0.5f;
        LOGI("Head/eye midpoint pose %.2f %.2f %.2f", headX, headY, headZ);
    }

    if (good && inputReady) {
        XrActiveActionSet active{actionSet, XR_NULL_PATH};
        XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};
        sync.countActiveActionSets = 1;
        sync.activeActionSets = &active;
        if (XR_SUCCEEDED(xrSyncActions(session, &sync))) {
            for (int h = 0; h < 2; ++h) {
                XrActionStateVector2f axis{XR_TYPE_ACTION_STATE_VECTOR2F};
                XrActionStateGetInfo get{XR_TYPE_ACTION_STATE_GET_INFO};
                get.action = stick[h];
                xrGetActionStateVector2f(session, &get, &axis);
                XrActionStateFloat triggerState{XR_TYPE_ACTION_STATE_FLOAT};
                get.action = trigger;
                get.subactionPath = hands[h];
                xrGetActionStateFloat(session, &get, &triggerState);
                XrSpaceLocation grip{XR_TYPE_SPACE_LOCATION};
                xrLocateSpace(gripSpaces[h], local, fs.predictedDisplayTime, &grip);
                if ((grip.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT) &&
                    (frameNumber % 120 == 0))
                    LOGI("%s grip pose %.2f %.2f %.2f; stick %.2f %.2f trigger %.2f",
                        h == 0 ? "left" : "right", grip.pose.position.x,
                        grip.pose.position.y, grip.pose.position.z,
                        axis.currentState.x, axis.currentState.y,
                        triggerState.currentState);
            }
        }
    }
    if (good && fs.shouldRender) {
        for (int eye = 0; eye < 2; ++eye) {
            Eye& e = eyes[eye];
            uint32_t imageIndex = 0;
            XrSwapchainImageAcquireInfo acquire{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
            if (!xrOk(xrAcquireSwapchainImage(e.swapchain, &acquire, &imageIndex),
                      "acquire eye image")) { good = false; break; }
            XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
            wait.timeout = XR_INFINITE_DURATION;
            if (!xrOk(xrWaitSwapchainImage(e.swapchain, &wait), "wait eye image")) {
                XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
                xrReleaseSwapchainImage(e.swapchain, &release);
                good = false; break;
            }
            VkCommandBuffer cmd = commands[eye];
            vkResetCommandBuffer(cmd, 0);
            VkCommandBufferBeginInfo cb{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
            cb.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            vkBeginCommandBuffer(cmd, &cb);
            VkImage image = e.images[imageIndex].image;
            VkImageMemoryBarrier toTransfer{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            toTransfer.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            toTransfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            toTransfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toTransfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toTransfer.image = image;
            toTransfer.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
            toTransfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                &toTransfer);
            // Different left/right colors make eye routing immediately visible.
            VkClearColorValue color{};
            color.float32[0] = eye == 0 ? 0.08f : 0.34f;
            color.float32[1] = eye == 0 ? 0.30f : 0.08f;
            color.float32[2] = eye == 0 ? 0.62f : 0.18f;
            color.float32[3] = 1.f;
            VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
            vkCmdClearColorImage(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                 &color, 1, &range);
            VkImageMemoryBarrier toColor{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            toColor.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            toColor.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
                                    VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            toColor.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            toColor.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            toColor.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toColor.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toColor.image = image;
            toColor.subresourceRange = range;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, nullptr,
                0, nullptr, 1, &toColor);
            vkEndCommandBuffer(cmd);
            vkResetFences(device, 1, &fence);
            VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
            submit.commandBufferCount = 1;
            submit.pCommandBuffers = &cmd;
            if (!vkOk(vkQueueSubmit(queue, 1, &submit, fence), "submit eye clear") ||
                !vkOk(vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX),
                      "wait eye clear")) good = false;
            XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
            if (!xrOk(xrReleaseSwapchainImage(e.swapchain, &release),
                      "release eye image")) good = false;
            if (!good) break;
        }
    }

    XrCompositionLayerProjectionView projection[2]{
        {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW},
        {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}};
    for (int eye = 0; eye < 2; ++eye) {
        projection[eye].pose = views[eye].pose;
        projection[eye].fov = views[eye].fov;
        projection[eye].subImage.swapchain = eyes[eye].swapchain;
        projection[eye].subImage.imageRect.extent = {
            (int32_t)eyes[eye].width, (int32_t)eyes[eye].height};
    }
    XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    layer.space = local;
    layer.viewCount = 2;
    layer.views = projection;
    const XrCompositionLayerBaseHeader* layers[] = {
        reinterpret_cast<const XrCompositionLayerBaseHeader*>(&layer)};
    XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};
    end.displayTime = fs.predictedDisplayTime;
    end.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    end.layerCount = (good && fs.shouldRender) ? 1u : 0u;
    end.layers = layers;
    xrOk(xrEndFrame(session, &end), "xrEndFrame");
    ++frameNumber;
    if (frameNumber == 1) LOGI("First stereo diagnostic frame submitted");
}

void Runtime::run() {
    JNIEnv* env = nullptr;
    if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return;
    if (initialize()) {
        while (!stop.load()) {
            events();
            if (stop.load()) break;
            if (running) frame();
            else std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        if (running) {
            xrRequestExitSession(session);
            for (int i = 0; i < 100 && running; ++i) {
                events();
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
        }
    }
    shutdown();
    vm->DetachCurrentThread();
}

void Runtime::shutdown() {
    if (device) vkDeviceWaitIdle(device);
    for (auto& eye : eyes)
        if (eye.swapchain) xrDestroySwapchain(eye.swapchain);
    for (auto& space : gripSpaces) if (space) xrDestroySpace(space);
    for (auto& space : aimSpaces) if (space) xrDestroySpace(space);
    if (local) xrDestroySpace(local);
    if (session) xrDestroySession(session);
    if (actionSet) xrDestroyActionSet(actionSet);
    if (fence && device) vkDestroyFence(device, fence, nullptr);
    if (commandPool && device) vkDestroyCommandPool(device, commandPool, nullptr);
    if (device) vkDestroyDevice(device, nullptr);
    if (vkInstance) vkDestroyInstance(vkInstance, nullptr);
    if (instance) xrDestroyInstance(instance);
    LOGI("OpenXR/Vulkan shutdown complete");
}
} // namespace

extern "C" JNIEXPORT jboolean JNICALL
Java_com_gigglius_robloxvr_VrRuntimeProbe_nativeStartSession(
        JNIEnv* env, jclass, jobject activity) {
    std::lock_guard<std::mutex> lock(runtimeMutex);
    if (activeRuntime) return JNI_TRUE;
    auto runtime = std::make_unique<Runtime>();
    if (env->GetJavaVM(&runtime->vm) != JNI_OK) return JNI_FALSE;
    runtime->activity = env->NewGlobalRef(activity);
    if (!runtime->activity) return JNI_FALSE;
    Runtime* raw = runtime.get();
    raw->thread = std::thread([raw] { raw->run(); });
    activeRuntime = std::move(runtime);
    return JNI_TRUE;
}

extern "C" JNIEXPORT void JNICALL
Java_com_gigglius_robloxvr_VrRuntimeProbe_nativeStopSession(JNIEnv* env, jclass) {
    std::unique_ptr<Runtime> runtime;
    {
        std::lock_guard<std::mutex> lock(runtimeMutex);
        if (!activeRuntime) return;
        activeRuntime->stop = true;
        runtime = std::move(activeRuntime);
    }
    if (runtime->thread.joinable()) runtime->thread.join();
    if (runtime->activity) env->DeleteGlobalRef(runtime->activity);
}
