#include <jni.h>
#include "ControllerState.h"
#include <vulkan/vulkan.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <stdint.h>
namespace vert_shader {
static const uint32_t shader[] =
#include "diag_vert.h"
;
}
namespace frag_shader {
static const uint32_t shader[] =
#include "diag_frag.h"
;
}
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
    std::vector<VkImageView> imageViews;
    std::vector<VkFramebuffer> framebuffers;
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
    VkFormat swapFormat{VK_FORMAT_UNDEFINED};
    uint32_t vulkanApiVersion{VK_API_VERSION_1_0};
    VkRenderPass renderPass{VK_NULL_HANDLE};
    VkPipelineLayout pipelineLayout{VK_NULL_HANDLE};
    VkPipeline pipeline{VK_NULL_HANDLE};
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
std::mutex inputStateMutex;
BimBamVrControllerState controllerSnapshots[2]{};
BimBamVrHeadState headSnapshot{};
bool inputSnapshotsReady = false;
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
    XrGraphicsRequirementsVulkanKHR req{XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN_KHR};
    if (!xrOk(getRequirements(instance, system, &req),
              "xrGetVulkanGraphicsRequirementsKHR")) return false;
    if (req.minApiVersionSupported > req.maxApiVersionSupported) {
        LOGE("Runtime returned invalid Vulkan API version range");
        return false;
    }
    vulkanApiVersion = static_cast<uint32_t>(req.minApiVersionSupported);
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
    uint32_t loaderVersion = VK_API_VERSION_1_0;
    auto enumerateVersion = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
        vkGetInstanceProcAddr(VK_NULL_HANDLE, "vkEnumerateInstanceVersion"));
    if (enumerateVersion) enumerateVersion(&loaderVersion);
    if (vulkanApiVersion > loaderVersion) {
        LOGE("Runtime requires Vulkan API %u.%u.%u but loader supports %u.%u.%u",
            VK_VERSION_MAJOR(vulkanApiVersion), VK_VERSION_MINOR(vulkanApiVersion),
            VK_VERSION_PATCH(vulkanApiVersion), VK_VERSION_MAJOR(loaderVersion),
            VK_VERSION_MINOR(loaderVersion), VK_VERSION_PATCH(loaderVersion));
        return false;
    }
    app.apiVersion = vulkanApiVersion;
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
    swapFormat = static_cast<VkFormat>(format);

    for (int eye = 0; eye < 2; ++eye) {
        Eye& e = eyes[eye];
        e.width = viewConfig[eye].recommendedImageRectWidth;
        e.height = viewConfig[eye].recommendedImageRectHeight;
        XrSwapchainCreateInfo ci{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        ci.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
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
    VkAttachmentDescription attachment{};
    attachment.format = swapFormat;
    attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachment.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    VkAttachmentReference colorRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &colorRef;
    VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    rp.attachmentCount = 1;
    rp.pAttachments = &attachment;
    rp.subpassCount = 1;
    rp.pSubpasses = &subpass;
    if (!vkOk(vkCreateRenderPass(device, &rp, nullptr, &renderPass),
              "create diagnostic render pass")) return false;

    for (auto& eye : eyes) {
        eye.imageViews.resize(eye.images.size());
        eye.framebuffers.resize(eye.images.size());
        for (size_t i = 0; i < eye.images.size(); ++i) {
            VkImageViewCreateInfo iv{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            iv.image = eye.images[i].image;
            iv.viewType = VK_IMAGE_VIEW_TYPE_2D;
            iv.format = swapFormat;
            iv.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            if (!vkOk(vkCreateImageView(device, &iv, nullptr, &eye.imageViews[i]),
                      "create eye image view")) return false;
            VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
            fb.renderPass = renderPass;
            fb.attachmentCount = 1;
            fb.pAttachments = &eye.imageViews[i];
            fb.width = eye.width;
            fb.height = eye.height;
            fb.layers = 1;
            if (!vkOk(vkCreateFramebuffer(device, &fb, nullptr, &eye.framebuffers[i]),
                      "create eye framebuffer")) return false;
        }
    }

    VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    sm.codeSize = sizeof(vert_shader::shader);
    sm.pCode = vert_shader::shader;
    VkShaderModule vert = VK_NULL_HANDLE, frag = VK_NULL_HANDLE;
    if (!vkOk(vkCreateShaderModule(device, &sm, nullptr, &vert),
              "create diagnostic vertex shader")) return false;
    sm.codeSize = sizeof(frag_shader::shader);
    sm.pCode = frag_shader::shader;
    if (!vkOk(vkCreateShaderModule(device, &sm, nullptr, &frag),
              "create diagnostic fragment shader")) {
        vkDestroyShaderModule(device, vert, nullptr);
        return false;
    }

    VkPushConstantRange push{};
    push.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    push.offset = 0;
    push.size = sizeof(float) * 4;
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.pushConstantRangeCount = 1;
    pl.pPushConstantRanges = &push;
    bool pipelineOk = vkOk(vkCreatePipelineLayout(device, &pl, nullptr,
        &pipelineLayout), "create diagnostic pipeline layout");

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vert;
    stages[0].pName = "main";
    stages[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = frag;
    stages[1].pName = "main";
    VkPipelineVertexInputStateCreateInfo vertexInput{
        VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo assembly{
        VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{
        VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{
        VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.f;
    VkPipelineMultisampleStateCreateInfo ms{
        VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState blendAttachment{};
    blendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT |
        VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo blend{
        VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount = 1;
    blend.pAttachments = &blendAttachment;
    VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT,
                                      VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{
        VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = dynamicStates;
    VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    gp.stageCount = 2;
    gp.pStages = stages;
    gp.pVertexInputState = &vertexInput;
    gp.pInputAssemblyState = &assembly;
    gp.pViewportState = &viewport;
    gp.pRasterizationState = &raster;
    gp.pMultisampleState = &ms;
    gp.pColorBlendState = &blend;
    gp.pDynamicState = &dynamic;
    gp.layout = pipelineLayout;
    gp.renderPass = renderPass;
    gp.subpass = 0;
    pipelineOk = pipelineOk && vkOk(vkCreateGraphicsPipelines(device,
        VK_NULL_HANDLE, 1, &gp, nullptr, &pipeline), "create diagnostic graphics pipeline");
    vkDestroyShaderModule(device, vert, nullptr);
    vkDestroyShaderModule(device, frag, nullptr);
    if (!pipelineOk) return false;

    LOGI("Created independent eye swapchains and Vulkan stereo triangle diagnostic");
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
                    XR_ACTION_TYPE_POSE_INPUT, &gripPose[h], true) ||
            !action(h == 0 ? "left_aim_pose" : "right_aim_pose",
                    XR_ACTION_TYPE_POSE_INPUT, &aimPose[h], true) ||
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

    if (good) {
        BimBamVrHeadState snapshot{};
        snapshot.pose.position[0] = (views[0].pose.position.x + views[1].pose.position.x) * 0.5f;
        snapshot.pose.position[1] = (views[0].pose.position.y + views[1].pose.position.y) * 0.5f;
        snapshot.pose.position[2] = (views[0].pose.position.z + views[1].pose.position.z) * 0.5f;
        snapshot.pose.orientation_xyzw[0] = views[0].pose.orientation.x;
        snapshot.pose.orientation_xyzw[1] = views[0].pose.orientation.y;
        snapshot.pose.orientation_xyzw[2] = views[0].pose.orientation.z;
        snapshot.pose.orientation_xyzw[3] = views[0].pose.orientation.w;
        snapshot.pose.position_valid = (vs.viewStateFlags & XR_VIEW_STATE_POSITION_VALID_BIT) ? 1u : 0u;
        snapshot.pose.orientation_valid = (vs.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT) ? 1u : 0u;
        snapshot.pose.tracked = (vs.viewStateFlags & XR_VIEW_STATE_POSITION_TRACKED_BIT) &&
                                (vs.viewStateFlags & XR_VIEW_STATE_ORIENTATION_TRACKED_BIT);
        snapshot.valid = snapshot.pose.position_valid && snapshot.pose.orientation_valid;
        snapshot.predicted_display_time = static_cast<uint64_t>(fs.predictedDisplayTime);
        std::lock_guard<std::mutex> guard(inputStateMutex);
        headSnapshot = snapshot;
    }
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
                XrActionStateBoolean buttonState{XR_TYPE_ACTION_STATE_BOOLEAN};
                get.action = faceButtons;
                xrGetActionStateBoolean(session, &get, &buttonState);
                XrSpaceLocation grip{XR_TYPE_SPACE_LOCATION};
                XrSpaceLocation aim{XR_TYPE_SPACE_LOCATION};
                xrLocateSpace(gripSpaces[h], local, fs.predictedDisplayTime, &grip);
                xrLocateSpace(aimSpaces[h], local, fs.predictedDisplayTime, &aim);
                BimBamVrControllerState snapshot{};
                auto copyPose = [](const XrPosef& source, XrSpaceLocation& location,
                                   BimBamVrPose& target) {
                    target.position[0] = source.position.x;
                    target.position[1] = source.position.y;
                    target.position[2] = source.position.z;
                    target.orientation_xyzw[0] = source.orientation.x;
                    target.orientation_xyzw[1] = source.orientation.y;
                    target.orientation_xyzw[2] = source.orientation.z;
                    target.orientation_xyzw[3] = source.orientation.w;
                    target.position_valid = (location.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT) ? 1u : 0u;
                    target.orientation_valid = (location.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT) ? 1u : 0u;
                    target.tracked = (location.locationFlags & XR_SPACE_LOCATION_POSITION_TRACKED_BIT) &&
                                     (location.locationFlags & XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT);
                };
                copyPose(grip.pose, grip, snapshot.grip);
                copyPose(aim.pose, aim, snapshot.aim);
                snapshot.thumbstick[0] = axis.currentState.x;
                snapshot.thumbstick[1] = axis.currentState.y;
                snapshot.thumbstick_valid = axis.isActive ? 1u : 0u;
                snapshot.trigger = triggerState.currentState;
                snapshot.trigger_valid = triggerState.isActive ? 1u : 0u;
                snapshot.buttons = buttonState.currentState ? 1ull : 0ull;
                snapshot.buttons_valid = buttonState.isActive ? 1u : 0u;
                snapshot.connected = (snapshot.grip.position_valid ||
                                      snapshot.grip.orientation_valid) ? 1u : 0u;
                {
                    std::lock_guard<std::mutex> guard(inputStateMutex);
                    controllerSnapshots[h] = snapshot;
                    inputSnapshotsReady = true;
                }
                if ((grip.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT) &&
                    (frameNumber % 120 == 0))
                    LOGI("%s grip %.2f %.2f %.2f; aim-valid=%d; stick %.2f %.2f trigger %.2f button=%d",
                        h == 0 ? "left" : "right", grip.pose.position.x,
                        grip.pose.position.y, grip.pose.position.z,
                        (aim.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT) ? 1 : 0,
                        axis.currentState.x, axis.currentState.y,
                        triggerState.currentState, buttonState.currentState ? 1 : 0);
                if (buttonState.isActive && buttonState.currentState &&
                    buttonState.changedSinceLastSync) {
                    XrHapticVibration pulse{XR_TYPE_HAPTIC_VIBRATION};
                    pulse.amplitude = 0.25f;
                    pulse.duration = 35000000;
                    pulse.frequency = XR_FREQUENCY_UNSPECIFIED;
                    XrHapticActionInfo hapticInfo{XR_TYPE_HAPTIC_ACTION_INFO};
                    hapticInfo.action = haptic;
                    hapticInfo.subactionPath = hands[h];
                    xrApplyHapticFeedback(session, &hapticInfo,
                        reinterpret_cast<const XrHapticBaseHeader*>(&pulse));
                }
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
            VkClearValue clear{};
            clear.color.float32[0] = 0.015f;
            clear.color.float32[1] = 0.025f;
            clear.color.float32[2] = 0.055f;
            clear.color.float32[3] = 1.f;
            VkRenderPassBeginInfo render{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            render.renderPass = renderPass;
            render.framebuffer = e.framebuffers[imageIndex];
            render.renderArea.extent = {e.width, e.height};
            render.clearValueCount = 1;
            render.pClearValues = &clear;
            vkCmdBeginRenderPass(cmd, &render, VK_SUBPASS_CONTENTS_INLINE);
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
            VkViewport vp{0.f, 0.f, static_cast<float>(e.width),
                          static_cast<float>(e.height), 0.f, 1.f};
            VkRect2D scissor{{0, 0}, {e.width, e.height}};
            vkCmdSetViewport(cmd, 0, 1, &vp);
            vkCmdSetScissor(cmd, 0, 1, &scissor);
            const float push[4] = {
                eye == 0 ? -0.10f : 0.10f,
                eye == 0 ? 0.15f : 0.95f,
                eye == 0 ? 0.80f : 0.24f,
                eye == 0 ? 1.00f : 0.12f
            };
            vkCmdPushConstants(cmd, pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT,
                               0, sizeof(push), push);
            vkCmdDraw(cmd, 3, 1, 0, 0);
            vkCmdEndRenderPass(cmd);
            vkEndCommandBuffer(cmd);
            vkResetFences(device, 1, &fence);
            VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
            submit.commandBufferCount = 1;
            submit.pCommandBuffers = &cmd;
            if (!vkOk(vkQueueSubmit(queue, 1, &submit, fence), "submit eye render") ||
                !vkOk(vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX),
                      "wait eye render")) good = false;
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
    if (device) {
        for (auto& eye : eyes) {
            for (VkFramebuffer fb : eye.framebuffers)
                if (fb) vkDestroyFramebuffer(device, fb, nullptr);
            for (VkImageView view : eye.imageViews)
                if (view) vkDestroyImageView(device, view, nullptr);
        }
        if (pipeline) vkDestroyPipeline(device, pipeline, nullptr);
        if (pipelineLayout) vkDestroyPipelineLayout(device, pipelineLayout, nullptr);
        if (renderPass) vkDestroyRenderPass(device, renderPass, nullptr);
    }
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

extern "C" int32_t bimbam_vr_get_controller_state(
        uint32_t hand_index, BimBamVrControllerState* out_state) {
    if (hand_index > 1 || !out_state) return 0;
    std::lock_guard<std::mutex> guard(inputStateMutex);
    if (!inputSnapshotsReady) return 0;
    *out_state = controllerSnapshots[hand_index];
    return 1;
}

extern "C" int32_t bimbam_vr_get_head_state(BimBamVrHeadState* out_state) {
    if (!out_state) return 0;
    std::lock_guard<std::mutex> guard(inputStateMutex);
    if (!headSnapshot.valid) return 0;
    *out_state = headSnapshot;
    return 1;
}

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
