// Host check of LARECOMP_FB_LOOP's Vulkan usage (runtime/nvn/vulkan/exec.c fbl_*, device.c), run on Mesa's lavapipe
// under the Khronos validation layer (tools/run_host_tests.sh; skipped without them): a draw samples the color target
// its own dynamic-rendering pass already wrote. Modes:
//   split       the pass ended, a barrier, begun again with LOAD (what exec.c does without the switch)
//   loop        one pass, VK_EXT_attachment_feedback_loop_layout + _dynamic_state, layout GENERAL as in exec.c,
//               the state set before each draw (vkCmdSetAttachmentFeedbackLoopEnableEXT); STATIC_MID=1: a pipeline
//               with the state static (exec.c's clear) bound between, and the state set again after it (ss_forget)
//   loop_usage  the same with VK_IMAGE_USAGE_ATTACHMENT_FEEDBACK_LOOP_BIT_EXT on the image (exec.c leaves it out,
//               like Peanuts Native: no effect on Turnip's compression)
//   loop_barrier the loop and, before the draw that samples, a barrier inside the pass (VK_KHR_dynamic_rendering_local_read:
//               by region, COLOR_ATTACHMENT_OUTPUT / COLOR_ATTACHMENT_WRITE -> FRAGMENT_SHADER / SHADER_SAMPLED_READ - what the
//               Turnip agent named, PR #3 7665307566: Turnip emits CCU_CLEAN_COLOR and a UCHE invalidate for it), the state
//               set back to 0 right after the draw (Turnip marks the pass for system memory only on a change of value)
//   none        one pass, nothing announced (undefined in Vulkan)
// NOSET=1 leaves out the first set: the layer must report VUID-vkCmdDraw-None-08877 (the check is live); NOLR=1 with
// loop_barrier leaves dynamicRenderingLocalRead off: the barrier inside the pass must be reported.
// Lavapipe draws in order with no tile memory, so the pixels check the commands, not Turnip's behaviour.
#include <vulkan/vulkan.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CK(x) do { VkResult r_ = (x); if (r_) { fprintf(stderr, "%s: %d\n", #x, r_); exit(2); } } while (0)
static int nerr;
static VKAPI_ATTR VkBool32 VKAPI_CALL dbg(VkDebugUtilsMessageSeverityFlagBitsEXT s, VkDebugUtilsMessageTypeFlagsEXT t,
                                          const VkDebugUtilsMessengerCallbackDataEXT *d, void *u) {
    (void)t, (void)u;
    if (s >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) { nerr++; fprintf(stderr, "VAL: %s\n", d->pMessage); }
    return VK_FALSE;
}
static VkShaderModule sm(VkDevice d, const char *p) {
    FILE *f = fopen(p, "rb"); if (!f) exit(3);
    static char buf[65536]; size_t n = fread(buf, 1, sizeof buf, f); fclose(f);
    VkShaderModuleCreateInfo ci = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = n, .pCode = (uint32_t *)buf};
    VkShaderModule m; CK(vkCreateShaderModule(d, &ci, NULL, &m)); return m;
}
static uint32_t memtype(VkPhysicalDevice pd, uint32_t bits, VkMemoryPropertyFlags want) {
    VkPhysicalDeviceMemoryProperties mp; vkGetPhysicalDeviceMemoryProperties(pd, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++) if ((bits >> i & 1) && (mp.memoryTypes[i].propertyFlags & want) == want) return i;
    exit(4);
}
int main(int argc, char **argv) {
    const char *mode = argc > 1 ? argv[1] : "loop", *dir = argc > 2 ? argv[2] : ".";
    int split = !strcmp(mode, "split"), none = !strcmp(mode, "none"), loop = !split && !none;
    int barrier = !strcmp(mode, "loop_barrier");
#ifndef VK_KHR_dynamic_rendering_local_read
    if (barrier) { printf("skip: loop_barrier needs Vulkan headers with VK_KHR_dynamic_rendering_local_read\n"); return 0; }
#endif
    int usage_bit = !strcmp(mode, "loop_usage") || !strcmp(mode, "loop_layout"), fl_layout = !strcmp(mode, "loop_layout");
    const char *layers[] = {"VK_LAYER_KHRONOS_validation"};
    const char *iext[] = {VK_EXT_DEBUG_UTILS_EXTENSION_NAME};
    VkApplicationInfo ai = {VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3};
    VkInstanceCreateInfo ici = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &ai, .enabledLayerCount = 1,
                                .ppEnabledLayerNames = layers, .enabledExtensionCount = 1, .ppEnabledExtensionNames = iext};
    VkInstance in; CK(vkCreateInstance(&ici, NULL, &in));
    VkDebugUtilsMessengerCreateInfoEXT mci = {VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT,
        .messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT,
        .messageType = 7, .pfnUserCallback = dbg};
    VkDebugUtilsMessengerEXT msg;
    ((PFN_vkCreateDebugUtilsMessengerEXT)vkGetInstanceProcAddr(in, "vkCreateDebugUtilsMessengerEXT"))(in, &mci, NULL, &msg);
    uint32_t n = 1; VkPhysicalDevice pd; vkEnumeratePhysicalDevices(in, &n, &pd);
#ifdef VK_KHR_dynamic_rendering_local_read
    VkPhysicalDeviceDynamicRenderingLocalReadFeaturesKHR lrf = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_LOCAL_READ_FEATURES_KHR, .dynamicRenderingLocalRead = VK_TRUE};
    void *lr_next = barrier && !getenv("NOLR") ? &lrf : NULL;
#define LR_EXT VK_KHR_DYNAMIC_RENDERING_LOCAL_READ_EXTENSION_NAME
#else
    void *lr_next = NULL;
#define LR_EXT ""
#endif
    VkPhysicalDeviceAttachmentFeedbackLoopDynamicStateFeaturesEXT fds = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ATTACHMENT_FEEDBACK_LOOP_DYNAMIC_STATE_FEATURES_EXT, .pNext = lr_next, .attachmentFeedbackLoopDynamicState = VK_TRUE};
    VkPhysicalDeviceAttachmentFeedbackLoopLayoutFeaturesEXT fll = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ATTACHMENT_FEEDBACK_LOOP_LAYOUT_FEATURES_EXT, .pNext = &fds, .attachmentFeedbackLoopLayout = VK_TRUE};
    VkPhysicalDeviceVulkan13Features f13 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .pNext = loop ? &fll : NULL, .dynamicRendering = VK_TRUE, .synchronization2 = VK_TRUE};
    const char *dext[] = {VK_EXT_ATTACHMENT_FEEDBACK_LOOP_LAYOUT_EXTENSION_NAME, VK_EXT_ATTACHMENT_FEEDBACK_LOOP_DYNAMIC_STATE_EXTENSION_NAME,
                          LR_EXT};
    float prio = 1;
    VkDeviceQueueCreateInfo qci = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = &prio};
    VkDeviceCreateInfo dci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &f13, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci,
                              .enabledExtensionCount = loop ? (barrier && !getenv("NOLR") ? 3 : 2) : 0, .ppEnabledExtensionNames = dext};
    VkDevice d; CK(vkCreateDevice(pd, &dci, NULL, &d));
    VkQueue q; vkGetDeviceQueue(d, 0, 0, &q);
    PFN_vkCmdSetAttachmentFeedbackLoopEnableEXT setfl = (PFN_vkCmdSetAttachmentFeedbackLoopEnableEXT)vkGetDeviceProcAddr(d, "vkCmdSetAttachmentFeedbackLoopEnableEXT");
    const uint32_t W = 64, H = 64;
    VkImageCreateInfo ii = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM,
        .extent = {W, H, 1}, .mipLevels = 1, .arrayLayers = 1, .samples = 1, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                 (usage_bit ? VK_IMAGE_USAGE_ATTACHMENT_FEEDBACK_LOOP_BIT_EXT : 0)};
    VkImage img; CK(vkCreateImage(d, &ii, NULL, &img));
    VkMemoryRequirements mr; vkGetImageMemoryRequirements(d, img, &mr);
    VkMemoryAllocateInfo mai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = memtype(pd, mr.memoryTypeBits, 0)};
    VkDeviceMemory im; CK(vkAllocateMemory(d, &mai, NULL, &im)); CK(vkBindImageMemory(d, img, im, 0));
    VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = W * H * 4, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT};
    VkBuffer buf; CK(vkCreateBuffer(d, &bi, NULL, &buf));
    vkGetBufferMemoryRequirements(d, buf, &mr);
    mai.allocationSize = mr.size, mai.memoryTypeIndex = memtype(pd, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkDeviceMemory bm; CK(vkAllocateMemory(d, &mai, NULL, &bm)); CK(vkBindBufferMemory(d, buf, bm, 0));
    VkImageViewCreateInfo vci = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = img, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = ii.format,
                                 .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    VkImageView view; CK(vkCreateImageView(d, &vci, NULL, &view));
    VkSamplerCreateInfo sci = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    VkSampler smp; CK(vkCreateSampler(d, &sci, NULL, &smp));
    VkImageLayout lay = fl_layout ? VK_IMAGE_LAYOUT_ATTACHMENT_FEEDBACK_LOOP_OPTIMAL_EXT : VK_IMAGE_LAYOUT_GENERAL;
    VkDescriptorSetLayoutBinding b = {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT};
    VkDescriptorSetLayoutCreateInfo dl = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1, .pBindings = &b};
    VkDescriptorSetLayout dsl; CK(vkCreateDescriptorSetLayout(d, &dl, NULL, &dsl));
    VkDescriptorPoolSize ps = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1};
    VkDescriptorPoolCreateInfo dpi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &ps};
    VkDescriptorPool dp; CK(vkCreateDescriptorPool(d, &dpi, NULL, &dp));
    VkDescriptorSetAllocateInfo dai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dp, .descriptorSetCount = 1, .pSetLayouts = &dsl};
    VkDescriptorSet ds; CK(vkAllocateDescriptorSets(d, &dai, &ds));
    VkDescriptorImageInfo dii = {smp, view, lay};
    VkWriteDescriptorSet wd = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &dii};
    vkUpdateDescriptorSets(d, 1, &wd, 0, NULL);
    VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &dsl};
    VkPipelineLayout pl; CK(vkCreatePipelineLayout(d, &pli, NULL, &pl));
    char p[512];
    snprintf(p, sizeof p, "%s/vs.vert.spv", dir); VkShaderModule vs = sm(d, p);
    snprintf(p, sizeof p, "%s/fs_write.frag.spv", dir); VkShaderModule fw = sm(d, p);
    snprintf(p, sizeof p, "%s/fs_read.frag.spv", dir); VkShaderModule fr = sm(d, p);
    VkPipeline pipe[3];
    for (int k = 0; k < 3; k++) {
        VkPipelineShaderStageCreateInfo st[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vs, .pName = "main"},
                                                 {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = k == 1 ? fr : fw, .pName = "main"}};
        VkPipelineVertexInputStateCreateInfo vi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
        VkPipelineViewportStateCreateInfo vp = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1};
        VkPipelineRasterizationStateCreateInfo rs = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .lineWidth = 1};
        VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = 1};
        VkPipelineColorBlendAttachmentState ba = {.colorWriteMask = 15};
        VkPipelineColorBlendStateCreateInfo cb = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &ba};
        VkDynamicState dy[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_ATTACHMENT_FEEDBACK_LOOP_ENABLE_EXT};
        VkPipelineDynamicStateCreateInfo dyi = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = loop && k < 2 ? 3 : 2, .pDynamicStates = dy};
        VkPipelineRenderingCreateInfo rci = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, .colorAttachmentCount = 1, .pColorAttachmentFormats = &ii.format};
        VkGraphicsPipelineCreateInfo gci = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &rci, .stageCount = 2, .pStages = st,
            .pVertexInputState = &vi, .pInputAssemblyState = &ia, .pViewportState = &vp, .pRasterizationState = &rs,
            .pMultisampleState = &ms, .pColorBlendState = &cb, .pDynamicState = &dyi, .layout = pl};
        CK(vkCreateGraphicsPipelines(d, VK_NULL_HANDLE, 1, &gci, NULL, &pipe[k]));
    }
    VkCommandPoolCreateInfo cpi = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    VkCommandPool cp; CK(vkCreateCommandPool(d, &cpi, NULL, &cp));
    VkCommandBufferAllocateInfo cai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cp, .commandBufferCount = 1};
    VkCommandBuffer c; CK(vkAllocateCommandBuffers(d, &cai, &c));
    VkCommandBufferBeginInfo cbi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    CK(vkBeginCommandBuffer(c, &cbi));
    VkImageMemoryBarrier2 ib = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2, .srcStageMask = VK_PIPELINE_STAGE_2_NONE,
        .dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, .dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = lay, .image = img, .subresourceRange = vci.subresourceRange};
    VkDependencyInfo di = {VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &ib};
    vkCmdPipelineBarrier2(c, &di);
    VkRenderingAttachmentInfo ca = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = view, .imageLayout = lay,
                                    .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE};
    VkRenderingInfo ri = {VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = {{0, 0}, {W, H}}, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &ca};
    VkViewport v = {0, 0, W, H, 0, 1};
    VkRect2D left = {{0, 0}, {W / 2, H}}, all = {{0, 0}, {W, H}};
    vkCmdBeginRendering(c, &ri);
    vkCmdSetViewport(c, 0, 1, &v);
    if (loop && !getenv("NOSET")) setfl(c, 0);
    vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe[0]);
    vkCmdSetScissor(c, 0, 1, &left);
    vkCmdDraw(c, 3, 1, 0, 0);
    if (split) {
        vkCmdEndRendering(c);
        VkMemoryBarrier2 mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, .srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
            .srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, .dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
            .dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT};
        VkDependencyInfo d2 = {VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .memoryBarrierCount = 1, .pMemoryBarriers = &mb};
        vkCmdPipelineBarrier2(c, &d2);
        ca.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        vkCmdBeginRendering(c, &ri);
        vkCmdSetViewport(c, 0, 1, &v);
    }
    if (getenv("STATIC_MID")) {  // (a pipeline with the state static, like exec.c's clear, then the game's again)
        if (loop) setfl(c, VK_IMAGE_ASPECT_COLOR_BIT);
        vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe[2]);
        VkRect2D none = {{0, 0}, {1, 1}};
        vkCmdSetScissor(c, 0, 1, &none);
        vkCmdDraw(c, 3, 1, 0, 0);
        vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe[1]);
        if (loop) setfl(c, VK_IMAGE_ASPECT_COLOR_BIT);  // (exec.c: ss_forget, then the draw's set)
    } else {
        if (loop) setfl(c, VK_IMAGE_ASPECT_COLOR_BIT);
        vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe[1]);
    }
    if (barrier) {  // (exec.c fbl_barrier: the earlier draws' writes made visible to the texture reads, inside the pass)
        VkMemoryBarrier2 mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, .srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
            .srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, .dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
            .dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT};
        VkDependencyInfo d2 = {VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT,
                               .memoryBarrierCount = 1, .pMemoryBarriers = &mb};
        vkCmdPipelineBarrier2(c, &d2);
    }
    vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, 0, 1, &ds, 0, NULL);
    vkCmdSetScissor(c, 0, 1, &all);
    vkCmdDraw(c, 3, 1, 0, 0);
    if (barrier) setfl(c, 0);  // (back to 0 right after: the next pass's decal is a change again)
    vkCmdEndRendering(c);
    VkMemoryBarrier2 mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, .srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        .srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, .dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT, .dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT};
    VkDependencyInfo d3 = {VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .memoryBarrierCount = 1, .pMemoryBarriers = &mb};
    vkCmdPipelineBarrier2(c, &d3);
    VkBufferImageCopy rg = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {W, H, 1}};
    vkCmdCopyImageToBuffer(c, img, lay, buf, 1, &rg);
    CK(vkEndCommandBuffer(c));
    VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &c};
    CK(vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE)); CK(vkQueueWaitIdle(q));
    uint8_t *px; CK(vkMapMemory(d, bm, 0, W * H * 4, 0, (void **)&px));
    int bad = 0;
    for (uint32_t y = 0; y < H; y++) for (uint32_t x = 0; x < W; x++) {
        uint8_t *t = px + (y * W + x) * 4;
        int want_r = x < W / 2 ? 255 : 0;
        if (t[0] != want_r || t[1] != 255 || t[2] != 0) bad++;
    }
    printf("%s%s: %d wrong pixels of %u, %d validation messages\n", mode, getenv("STATIC_MID") ? " (static pipeline between)" : "",
           bad, W * H, nerr);
    return bad || nerr;
}
