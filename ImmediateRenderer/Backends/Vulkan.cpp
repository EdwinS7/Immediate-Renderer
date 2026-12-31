#include "Vulkan.h"

#ifdef IMMEDIATE_VULKAN

#define VK_USE_PLATFORM_WIN32_KHR
#include <vulkan/vulkan.h>

#include "VulkanShaders.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace Immediate::Vulkan
{
    namespace
    {
        constexpr VkFormat TextureFormat = VK_FORMAT_R8G8B8A8_UNORM;

        bool Failed(VkResult Result) noexcept { return Result != VK_SUCCESS; }

        struct TextureResource
        {
            VkImage Image = VK_NULL_HANDLE;
            VkImageView View = VK_NULL_HANDLE;
            VkDeviceMemory Memory = VK_NULL_HANDLE;
        };

        void TransitionImageLayout(VkCommandBuffer Command, VkImage Image, VkImageLayout OldLayout,
                                   VkImageLayout NewLayout)
        {
            VkImageMemoryBarrier Barrier{};
            Barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
            Barrier.oldLayout = OldLayout;
            Barrier.newLayout = NewLayout;
            Barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            Barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            Barrier.image = Image;
            Barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};

            VkPipelineStageFlags SourceStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
            VkPipelineStageFlags DestinationStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
            VkAccessFlags SourceAccess = {};
            VkAccessFlags DestinationAccess = {};

            switch (OldLayout)
            {
            case VK_IMAGE_LAYOUT_UNDEFINED:
                break;
            case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
                SourceStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
                SourceAccess = VK_ACCESS_TRANSFER_WRITE_BIT;
                break;
            case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
                SourceStage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
                SourceAccess = VK_ACCESS_SHADER_READ_BIT;
                break;
            default:
                break;
            }
            switch (NewLayout)
            {
            case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
                DestinationStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
                DestinationAccess = VK_ACCESS_TRANSFER_WRITE_BIT;
                break;
            case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
                DestinationStage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
                DestinationAccess = VK_ACCESS_SHADER_READ_BIT;
                break;
            default:
                break;
            }

            Barrier.srcAccessMask = SourceAccess;
            Barrier.dstAccessMask = DestinationAccess;
            vkCmdPipelineBarrier(Command, SourceStage, DestinationStage, 0, 0, nullptr, 0, nullptr, 1, &Barrier);
        }

    } // namespace

    struct Renderer::Implementation
    {
        VkInstance Instance = VK_NULL_HANDLE;
        VkSurfaceKHR Surface = VK_NULL_HANDLE;
        VkPhysicalDevice PhysicalDevice = VK_NULL_HANDLE;
        VkDevice Device = VK_NULL_HANDLE;
        VkQueue GraphicsQueue = VK_NULL_HANDLE;
        uint32_t GraphicsQueueFamily = 0;

        // Swap chain.
        VkSwapchainKHR Swapchain = VK_NULL_HANDLE;
        VkFormat SwapchainFormat = VK_FORMAT_B8G8R8A8_UNORM;
        VkExtent2D SwapchainExtent{0, 0};
        std::vector<VkImage> Images;
        std::vector<VkImageView> ImageViews;
        std::vector<VkFramebuffer> Framebuffers;
        bool VSyncRequested = false;

        // Rendering.
        VkRenderPass RenderPass = VK_NULL_HANDLE;
        VkDescriptorSetLayout DescriptorSetLayout = VK_NULL_HANDLE;
        VkPipelineLayout PipelineLayout = VK_NULL_HANDLE;
        VkPipeline TrianglePipeline = VK_NULL_HANDLE;
        VkPipeline LinePipeline = VK_NULL_HANDLE;
        VkSampler LinearSampler = VK_NULL_HANDLE;
        VkDescriptorPool DescriptorPool = VK_NULL_HANDLE;
        std::unordered_map<uint32_t, VkDescriptorSet> DescriptorSets;      // slot -> set
        std::unordered_map<uint32_t, TextureResource> TextureResources;    // slot -> image/view/memory

        VkClearColorValue ClearColor{};

        // Geometry: host-visible, persistently mapped, written with memcpy.
        VkBuffer VertexBuffer = VK_NULL_HANDLE;
        VkDeviceMemory VertexMemory = VK_NULL_HANDLE;
        void* VertexMapped = nullptr;
        size_t VertexCapacity = 0;
        VkBuffer IndexBuffer = VK_NULL_HANDLE;
        VkDeviceMemory IndexMemory = VK_NULL_HANDLE;
        void* IndexMapped = nullptr;
        size_t IndexCapacity = 0;

        // Frame synchronization.
        VkCommandPool CommandPool = VK_NULL_HANDLE;
        VkCommandBuffer CommandBuffer = VK_NULL_HANDLE;
        VkFence FrameFence = VK_NULL_HANDLE;
        VkSemaphore ImageAcquiredSemaphore = VK_NULL_HANDLE;
        bool FenceSignaled = true;
        uint32_t AcquiredImageIndex = 0;
        bool FrameSubmitted = false;
    };

    namespace
    {
        // Uploads one region of an RGBA8 image through a transient staging
        // buffer. Uploads are rare and small enough that the synchronous
        // round trip (submit + wait idle) is acceptable.
        bool UploadImageRegion(VkDevice Device, VkPhysicalDevice PhysicalDevice, VkQueue Queue,
                               uint32_t QueueFamily, VkImage Image, uint32_t RegionX, uint32_t RegionY,
                               uint32_t RegionW, uint32_t RegionH, VkImageLayout CurrentLayout,
                               const void* Pixels)
        {
            const size_t RowBytes = static_cast<size_t>(RegionW) * 4;
            const size_t TotalBytes = RowBytes * static_cast<size_t>(RegionH);

            // ---- Staging buffer ----
            VkBufferCreateInfo BufferInfo{};
            BufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
            BufferInfo.size = TotalBytes;
            BufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
            BufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            VkBuffer Staging = VK_NULL_HANDLE;
            if (Failed(vkCreateBuffer(Device, &BufferInfo, nullptr, &Staging)))
                return false;

            VkMemoryRequirements BufferRequirements{};
            vkGetBufferMemoryRequirements(Device, Staging, &BufferRequirements);
            VkMemoryAllocateInfo BufferAlloc{};
            BufferAlloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
            BufferAlloc.allocationSize = BufferRequirements.size;
            {
                VkPhysicalDeviceMemoryProperties Properties{};
                vkGetPhysicalDeviceMemoryProperties(PhysicalDevice, &Properties);
                uint32_t TypeIndex = ~0u;
                for (uint32_t Index = 0; Index < Properties.memoryTypeCount; ++Index)
                {
                    if ((BufferRequirements.memoryTypeBits & (1u << Index)) &&
                        (Properties.memoryTypes[Index].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT))
                    {
                        TypeIndex = Index;
                        break;
                    }
                }
                if (TypeIndex == ~0u)
                {
                    vkDestroyBuffer(Device, Staging, nullptr);
                    return false;
                }
                BufferAlloc.memoryTypeIndex = TypeIndex;
            }
            VkDeviceMemory StagingMemory = VK_NULL_HANDLE;
            if (Failed(vkAllocateMemory(Device, &BufferAlloc, nullptr, &StagingMemory)))
            {
                vkDestroyBuffer(Device, Staging, nullptr);
                return false;
            }
            vkBindBufferMemory(Device, Staging, StagingMemory, 0);

            void* Mapped = nullptr;
            if (Failed(vkMapMemory(Device, StagingMemory, 0, TotalBytes, 0, &Mapped)))
            {
                vkFreeMemory(Device, StagingMemory, nullptr);
                vkDestroyBuffer(Device, Staging, nullptr);
                return false;
            }
            std::memcpy(Mapped, Pixels, TotalBytes);
            vkUnmapMemory(Device, StagingMemory);

            // ---- Transient command buffer ----
            VkCommandPoolCreateInfo PoolInfo{};
            PoolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
            PoolInfo.queueFamilyIndex = QueueFamily;
            PoolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
            VkCommandPool Pool = VK_NULL_HANDLE;
            if (Failed(vkCreateCommandPool(Device, &PoolInfo, nullptr, &Pool)))
            {
                vkFreeMemory(Device, StagingMemory, nullptr);
                vkDestroyBuffer(Device, Staging, nullptr);
                return false;
            }

            VkCommandBufferAllocateInfo Alloc{};
            Alloc.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
            Alloc.commandPool = Pool;
            Alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
            Alloc.commandBufferCount = 1;
            VkCommandBuffer Command = VK_NULL_HANDLE;
            bool Ok = !Failed(vkAllocateCommandBuffers(Device, &Alloc, &Command));

            if (Ok)
            {
                VkCommandBufferBeginInfo Begin{};
                Begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
                Begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
                Ok = !Failed(vkBeginCommandBuffer(Command, &Begin));
            }
            if (Ok)
            {
                TransitionImageLayout(Command, Image, CurrentLayout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

                VkBufferImageCopy Region{};
                Region.bufferRowLength = 0;
                Region.bufferImageHeight = 0;
                Region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                Region.imageOffset = {static_cast<int32_t>(RegionX), static_cast<int32_t>(RegionY), 0};
                Region.imageExtent = {RegionW, RegionH, 1};
                vkCmdCopyBufferToImage(Command, Staging, Image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &Region);

                TransitionImageLayout(Command, Image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

                Ok = !Failed(vkEndCommandBuffer(Command));
            }
            if (Ok)
            {
                VkSubmitInfo Submit{};
                Submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
                Submit.commandBufferCount = 1;
                Submit.pCommandBuffers = &Command;
                Ok = !Failed(vkQueueSubmit(Queue, 1, &Submit, VK_NULL_HANDLE));
                if (Ok)
                    vkQueueWaitIdle(Queue);
            }

            vkFreeCommandBuffers(Device, Pool, 1, &Command);
            vkDestroyCommandPool(Device, Pool, nullptr);
            vkFreeMemory(Device, StagingMemory, nullptr);
            vkDestroyBuffer(Device, Staging, nullptr);
            return Ok;
        }
    } // namespace

    Renderer::Renderer()
    {
        State = std::make_unique<Implementation>();
    }

    std::unique_ptr<Renderer> Renderer::Create(const RendererDescription& Description)
    {
        if (!Description.Window)
            return nullptr;

        auto Instance = std::unique_ptr<Renderer>(new Renderer());
        if (!Instance->Initialize(Description))
            return nullptr;
        return Instance;
    }

    Renderer::~Renderer()
    {
        if (!State)
            return;
        Implementation& S = *State;
        if (S.Device == VK_NULL_HANDLE)
            return;

        vkDeviceWaitIdle(S.Device);

        for (auto& Entry : S.DescriptorSets)
        {
            if (Entry.second != VK_NULL_HANDLE && S.DescriptorPool != VK_NULL_HANDLE)
                vkFreeDescriptorSets(S.Device, S.DescriptorPool, 1, &Entry.second);
        }
        S.DescriptorSets.clear();

        if (S.DescriptorPool != VK_NULL_HANDLE)
            vkDestroyDescriptorPool(S.Device, S.DescriptorPool, nullptr);
        if (S.LinearSampler != VK_NULL_HANDLE)
            vkDestroySampler(S.Device, S.LinearSampler, nullptr);
        if (S.LinePipeline != VK_NULL_HANDLE)
            vkDestroyPipeline(S.Device, S.LinePipeline, nullptr);
        if (S.TrianglePipeline != VK_NULL_HANDLE)
            vkDestroyPipeline(S.Device, S.TrianglePipeline, nullptr);
        if (S.PipelineLayout != VK_NULL_HANDLE)
            vkDestroyPipelineLayout(S.Device, S.PipelineLayout, nullptr);
        if (S.DescriptorSetLayout != VK_NULL_HANDLE)
            vkDestroyDescriptorSetLayout(S.Device, S.DescriptorSetLayout, nullptr);

        for (VkFramebuffer Framebuffer : S.Framebuffers)
            vkDestroyFramebuffer(S.Device, Framebuffer, nullptr);
        for (VkImageView View : S.ImageViews)
            vkDestroyImageView(S.Device, View, nullptr);
        if (S.Swapchain != VK_NULL_HANDLE)
            vkDestroySwapchainKHR(S.Device, S.Swapchain, nullptr);
        if (S.RenderPass != VK_NULL_HANDLE)
            vkDestroyRenderPass(S.Device, S.RenderPass, nullptr);

        if (S.CommandBuffer != VK_NULL_HANDLE && S.CommandPool != VK_NULL_HANDLE)
            vkFreeCommandBuffers(S.Device, S.CommandPool, 1, &S.CommandBuffer);
        if (S.CommandPool != VK_NULL_HANDLE)
            vkDestroyCommandPool(S.Device, S.CommandPool, nullptr);
        if (S.ImageAcquiredSemaphore != VK_NULL_HANDLE)
            vkDestroySemaphore(S.Device, S.ImageAcquiredSemaphore, nullptr);
        if (S.FrameFence != VK_NULL_HANDLE)
            vkDestroyFence(S.Device, S.FrameFence, nullptr);

        if (S.VertexBuffer != VK_NULL_HANDLE)
            vkDestroyBuffer(S.Device, S.VertexBuffer, nullptr);
        if (S.VertexMemory != VK_NULL_HANDLE)
            vkFreeMemory(S.Device, S.VertexMemory, nullptr);
        if (S.IndexBuffer != VK_NULL_HANDLE)
            vkDestroyBuffer(S.Device, S.IndexBuffer, nullptr);
        if (S.IndexMemory != VK_NULL_HANDLE)
            vkFreeMemory(S.Device, S.IndexMemory, nullptr);

        if (S.Device != VK_NULL_HANDLE)
            vkDestroyDevice(S.Device, nullptr);
        if (S.Surface != VK_NULL_HANDLE)
            vkDestroySurfaceKHR(S.Instance, S.Surface, nullptr);
        if (S.Instance != VK_NULL_HANDLE)
            vkDestroyInstance(S.Instance, nullptr);
    }

    bool Renderer::CreateDevice(const RendererDescription& Description)
    {
        Implementation& S = *State;
        S.VSyncRequested = Description.VSync;

        // ---- Instance ----
        const char* InstanceExtensions[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
        VkInstanceCreateInfo InstanceInfo{};
        InstanceInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
        InstanceInfo.enabledExtensionCount = 2;
        InstanceInfo.ppEnabledExtensionNames = InstanceExtensions;
        if (Failed(vkCreateInstance(&InstanceInfo, nullptr, &S.Instance)))
            return false;

        // ---- Surface ----
        VkWin32SurfaceCreateInfoKHR SurfaceInfo{};
        SurfaceInfo.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
        SurfaceInfo.hwnd = reinterpret_cast<HWND>(Description.Window);
        SurfaceInfo.hinstance = GetModuleHandleW(nullptr);
        if (Failed(vkCreateWin32SurfaceKHR(S.Instance, &SurfaceInfo, nullptr, &S.Surface)))
            return false;

        // Track the client size from the start; QueueResize updates it later.
        {
            RECT Client{0, 0, 0, 0};
            if (GetClientRect(SurfaceInfo.hwnd, &Client))
                SetSurfaceSize(static_cast<std::uint32_t>(Client.right - Client.left),
                               static_cast<std::uint32_t>(Client.bottom - Client.top));
        }

        // ---- Physical device: prefer a discrete GPU ----
        uint32_t DeviceCount = 0;
        vkEnumeratePhysicalDevices(S.Instance, &DeviceCount, nullptr);
        if (DeviceCount == 0)
            return false;
        std::vector<VkPhysicalDevice> Devices(DeviceCount);
        vkEnumeratePhysicalDevices(S.Instance, &DeviceCount, Devices.data());

        for (const VkPhysicalDevice Candidate : Devices)
        {
            VkPhysicalDeviceProperties Properties{};
            vkGetPhysicalDeviceProperties(Candidate, &Properties);
            if (Properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)
            {
                S.PhysicalDevice = Candidate;
                break;
            }
        }
        if (S.PhysicalDevice == VK_NULL_HANDLE)
            S.PhysicalDevice = Devices.front();

        // ---- Queue family: graphics + presentation on one family ----
        uint32_t FamilyCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(S.PhysicalDevice, &FamilyCount, nullptr);
        std::vector<VkQueueFamilyProperties> Families(FamilyCount);
        vkGetPhysicalDeviceQueueFamilyProperties(S.PhysicalDevice, &FamilyCount, Families.data());

        bool Found = false;
        for (uint32_t Index = 0; Index < FamilyCount; ++Index)
        {
            if ((Families[Index].queueFlags & VK_QUEUE_GRAPHICS_BIT) == 0)
                continue;
            VkBool32 PresentSupported = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(S.PhysicalDevice, Index, S.Surface, &PresentSupported);
            if (PresentSupported)
            {
                S.GraphicsQueueFamily = Index;
                Found = true;
                break;
            }
        }
        if (!Found)
            return false;

        // ---- Logical device ----
        const float QueuePriority = 1.f;
        VkDeviceQueueCreateInfo QueueInfo{};
        QueueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        QueueInfo.queueFamilyIndex = S.GraphicsQueueFamily;
        QueueInfo.queueCount = 1;
        QueueInfo.pQueuePriorities = &QueuePriority;

        const char* DeviceExtensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
        VkDeviceCreateInfo DeviceInfo{};
        DeviceInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
        DeviceInfo.queueCreateInfoCount = 1;
        DeviceInfo.pQueueCreateInfos = &QueueInfo;
        DeviceInfo.enabledExtensionCount = 1;
        DeviceInfo.ppEnabledExtensionNames = DeviceExtensions;
        if (Failed(vkCreateDevice(S.PhysicalDevice, &DeviceInfo, nullptr, &S.Device)))
            return false;
        vkGetDeviceQueue(S.Device, S.GraphicsQueueFamily, 0, &S.GraphicsQueue);

        // ---- Swap chain ----
        {
            VkSurfaceCapabilitiesKHR Capabilities{};
            if (Failed(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(S.PhysicalDevice, S.Surface, &Capabilities)))
                return false;

            // Surface format: prefer BGRA8 unorm, non-linear (matches the
            // Direct3D backends' byte-for-byte output).
            uint32_t FormatCount = 0;
            vkGetPhysicalDeviceSurfaceFormatsKHR(S.PhysicalDevice, S.Surface, &FormatCount, nullptr);
            if (FormatCount == 0)
                return false;
            std::vector<VkSurfaceFormatKHR> Formats(FormatCount);
            vkGetPhysicalDeviceSurfaceFormatsKHR(S.PhysicalDevice, S.Surface, &FormatCount, Formats.data());
            for (const VkSurfaceFormatKHR& Format : Formats)
            {
                if (Format.format == VK_FORMAT_B8G8R8A8_UNORM)
                {
                    S.SwapchainFormat = VK_FORMAT_B8G8R8A8_UNORM;
                    break;
                }
            }

            // Extent: the window size, clamped into the surface limits.
            const uint32_t Width = GetWidth();
            const uint32_t Height = GetHeight();
            VkExtent2D Extent{};
            if (Capabilities.currentExtent.width != ~0u)
            {
                Extent = Capabilities.currentExtent;
            }
            else
            {
                Extent = {std::clamp(Width, Capabilities.minImageExtent.width, Capabilities.maxImageExtent.width),
                          std::clamp(Height, Capabilities.minImageExtent.height, Capabilities.maxImageExtent.height)};
            }
            S.SwapchainExtent = Extent;

            uint32_t ImageCount = 2;
            if (Capabilities.maxImageCount > 0)
                ImageCount = std::clamp(ImageCount, 1u, Capabilities.maxImageCount);

            // Present mode: FIFO with VSync, immediate without.
            uint32_t PresentModeCount = 0;
            vkGetPhysicalDeviceSurfacePresentModesKHR(S.PhysicalDevice, S.Surface, &PresentModeCount, nullptr);
            std::vector<VkPresentModeKHR> PresentModes(PresentModeCount);
            vkGetPhysicalDeviceSurfacePresentModesKHR(S.PhysicalDevice, S.Surface, &PresentModeCount,
                                                      PresentModes.data());
            const VkPresentModeKHR DesiredMode =
                Description.VSync ? VK_PRESENT_MODE_FIFO_KHR : VK_PRESENT_MODE_IMMEDIATE_KHR;
            VkPresentModeKHR PresentMode = VK_PRESENT_MODE_FIFO_KHR;
            for (const VkPresentModeKHR Mode : PresentModes)
            {
                if (Mode == DesiredMode)
                {
                    PresentMode = Mode;
                    break;
                }
            }

            VkSwapchainCreateInfoKHR SwapchainInfo{};
            SwapchainInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
            SwapchainInfo.surface = S.Surface;
            SwapchainInfo.minImageCount = ImageCount;
            SwapchainInfo.imageFormat = S.SwapchainFormat;
            SwapchainInfo.imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
            SwapchainInfo.imageExtent = Extent;
            SwapchainInfo.imageArrayLayers = 1;
            SwapchainInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
            SwapchainInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
            SwapchainInfo.preTransform = Capabilities.currentTransform;
            SwapchainInfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
            SwapchainInfo.presentMode = PresentMode;
            SwapchainInfo.clipped = VK_TRUE;
            if (Failed(vkCreateSwapchainKHR(S.Device, &SwapchainInfo, nullptr, &S.Swapchain)))
                return false;

            uint32_t AcquiredCount = 0;
            vkGetSwapchainImagesKHR(S.Device, S.Swapchain, &AcquiredCount, nullptr);
            S.Images.resize(AcquiredCount);
            vkGetSwapchainImagesKHR(S.Device, S.Swapchain, &AcquiredCount, S.Images.data());

            S.ImageViews.resize(AcquiredCount);
            for (uint32_t Index = 0; Index < AcquiredCount; ++Index)
            {
                VkImageViewCreateInfo ViewInfo{};
                ViewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
                ViewInfo.image = S.Images[Index];
                ViewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
                ViewInfo.format = S.SwapchainFormat;
                ViewInfo.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                if (Failed(vkCreateImageView(S.Device, &ViewInfo, nullptr, &S.ImageViews[Index])))
                    return false;
            }
        }

        // ---- Render pass ----
        {
            VkAttachmentDescription Attachment{};
            Attachment.format = S.SwapchainFormat;
            Attachment.samples = VK_SAMPLE_COUNT_1_BIT;
            Attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            Attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            Attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            Attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
            Attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            Attachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

            VkAttachmentReference ColorReference{};
            ColorReference.attachment = 0;
            ColorReference.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

            VkSubpassDescription Subpass{};
            Subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
            Subpass.colorAttachmentCount = 1;
            Subpass.pColorAttachments = &ColorReference;

            VkSubpassDependency Dependency{};
            Dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
            Dependency.dstSubpass = 0;
            Dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
            Dependency.srcAccessMask = {};
            Dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
            Dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

            VkRenderPassCreateInfo PassInfo{};
            PassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
            PassInfo.attachmentCount = 1;
            PassInfo.pAttachments = &Attachment;
            PassInfo.subpassCount = 1;
            PassInfo.pSubpasses = &Subpass;
            PassInfo.dependencyCount = 1;
            PassInfo.pDependencies = &Dependency;
            if (Failed(vkCreateRenderPass(S.Device, &PassInfo, nullptr, &S.RenderPass)))
                return false;
        }

        // ---- Framebuffers ----
        {
            S.Framebuffers.resize(S.ImageViews.size());
            for (size_t Index = 0; Index < S.ImageViews.size(); ++Index)
            {
                VkFramebufferCreateInfo FramebufferInfo{};
                FramebufferInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
                FramebufferInfo.renderPass = S.RenderPass;
                FramebufferInfo.attachmentCount = 1;
                FramebufferInfo.pAttachments = &S.ImageViews[Index];
                FramebufferInfo.width = S.SwapchainExtent.width;
                FramebufferInfo.height = S.SwapchainExtent.height;
                FramebufferInfo.layers = 1;
                if (Failed(vkCreateFramebuffer(S.Device, &FramebufferInfo, nullptr, &S.Framebuffers[Index])))
                    return false;
            }
        }

        // ---- Descriptor set layout: one combined image sampler ----
        {
            VkDescriptorSetLayoutBinding Binding{};
            Binding.binding = 0;
            Binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            Binding.descriptorCount = 1;
            Binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

            VkDescriptorSetLayoutCreateInfo LayoutInfo{};
            LayoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
            LayoutInfo.bindingCount = 1;
            LayoutInfo.pBindings = &Binding;
            if (Failed(vkCreateDescriptorSetLayout(S.Device, &LayoutInfo, nullptr, &S.DescriptorSetLayout)))
                return false;
        }

        // ---- Pipeline layout: descriptor set + 16-byte push constant ----
        {
            VkPushConstantRange PushRange{};
            PushRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
            PushRange.size = sizeof(float) * 4;
            PushRange.offset = 0;

            VkPipelineLayoutCreateInfo LayoutInfo{};
            LayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
            LayoutInfo.setLayoutCount = 1;
            LayoutInfo.pSetLayouts = &S.DescriptorSetLayout;
            LayoutInfo.pushConstantRangeCount = 1;
            LayoutInfo.pPushConstantRanges = &PushRange;
            if (Failed(vkCreatePipelineLayout(S.Device, &LayoutInfo, nullptr, &S.PipelineLayout)))
                return false;
        }

        // ---- Sampler: linear, clamped ----
        {
            VkSamplerCreateInfo SamplerInfo{};
            SamplerInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
            SamplerInfo.magFilter = VK_FILTER_LINEAR;
            SamplerInfo.minFilter = VK_FILTER_LINEAR;
            SamplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            SamplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            SamplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            SamplerInfo.anisotropyEnable = VK_FALSE;
            SamplerInfo.maxLod = 1.f;
            SamplerInfo.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
            if (Failed(vkCreateSampler(S.Device, &SamplerInfo, nullptr, &S.LinearSampler)))
                return false;
        }

        // ---- Descriptor pool ----
        {
            VkDescriptorPoolSize PoolSize{};
            PoolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            PoolSize.descriptorCount = 128;

            VkDescriptorPoolCreateInfo PoolInfo{};
            PoolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
            PoolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
            PoolInfo.maxSets = 128;
            PoolInfo.poolSizeCount = 1;
            PoolInfo.pPoolSizes = &PoolSize;
            if (Failed(vkCreateDescriptorPool(S.Device, &PoolInfo, nullptr, &S.DescriptorPool)))
                return false;
        }

        // ---- Pipelines (triangle list and line list) ----
        {
            auto CreatePipeline = [&](VkPrimitiveTopology Topology, VkPipeline& OutPipeline) -> bool {
                VkShaderModuleCreateInfo ModuleInfo{};
                ModuleInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;

                VkShaderModule VertexModule = VK_NULL_HANDLE;
                ModuleInfo.codeSize = VertexShaderSpvSize;
                ModuleInfo.pCode = reinterpret_cast<const uint32_t*>(VertexShaderSpv);
                if (Failed(vkCreateShaderModule(S.Device, &ModuleInfo, nullptr, &VertexModule)))
                    return false;

                VkShaderModule FragmentModule = VK_NULL_HANDLE;
                ModuleInfo.codeSize = FragmentShaderSpvSize;
                ModuleInfo.pCode = reinterpret_cast<const uint32_t*>(FragmentShaderSpv);
                if (Failed(vkCreateShaderModule(S.Device, &ModuleInfo, nullptr, &FragmentModule)))
                {
                    vkDestroyShaderModule(S.Device, VertexModule, nullptr);
                    return false;
                }

                VkPipelineShaderStageCreateInfo Stages[2]{};
                Stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
                Stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
                Stages[0].module = VertexModule;
                Stages[0].pName = "main";
                Stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
                Stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
                Stages[1].module = FragmentModule;
                Stages[1].pName = "main";

                // GpuVertex: float2 position, raw sint2 UV, raw uint4 color.
                // UNORM16/UBYTE4N are not guaranteed vertex-buffer formats, so
                // the raw integers are normalized in the vertex shader.
                VkVertexInputBindingDescription Binding{};
                Binding.binding = 0;
                Binding.stride = sizeof(GpuVertex);
                Binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

                VkVertexInputAttributeDescription Attributes[3] = {
                    {0, 0, VK_FORMAT_R32G32_SFLOAT, static_cast<uint32_t>(offsetof(GpuVertex, X))},
                    {1, 0, VK_FORMAT_R16G16_SINT, static_cast<uint32_t>(offsetof(GpuVertex, U))},
                    {2, 0, VK_FORMAT_R8G8B8A8_UINT, static_cast<uint32_t>(offsetof(GpuVertex, PackedColor))}};

                VkPipelineVertexInputStateCreateInfo VertexInput{};
                VertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
                VertexInput.vertexBindingDescriptionCount = 1;
                VertexInput.pVertexBindingDescriptions = &Binding;
                VertexInput.vertexAttributeDescriptionCount = 3;
                VertexInput.pVertexAttributeDescriptions = Attributes;

                VkPipelineInputAssemblyStateCreateInfo InputAssembly{};
                InputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
                InputAssembly.topology = Topology;
                InputAssembly.primitiveRestartEnable = VK_FALSE;

                const VkDynamicState DynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
                VkPipelineDynamicStateCreateInfo DynamicState{};
                DynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
                DynamicState.dynamicStateCount = 2;
                DynamicState.pDynamicStates = DynamicStates;

                VkPipelineMultisampleStateCreateInfo Multisample{};
                Multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
                Multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

                VkPipelineColorBlendAttachmentState BlendAttachment{};
                BlendAttachment.blendEnable = VK_TRUE;
                BlendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
                BlendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                BlendAttachment.colorBlendOp = VK_BLEND_OP_ADD;
                BlendAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
                BlendAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                BlendAttachment.alphaBlendOp = VK_BLEND_OP_ADD;
                BlendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                                 VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
                VkPipelineColorBlendStateCreateInfo ColorBlend{};
                ColorBlend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
                ColorBlend.attachmentCount = 1;
                ColorBlend.pAttachments = &BlendAttachment;

                VkPipelineViewportStateCreateInfo Viewport{};
                Viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
                Viewport.viewportCount = 1;
                Viewport.scissorCount = 1;

                VkPipelineRasterizationStateCreateInfo Rasterization{};
                Rasterization.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
                Rasterization.polygonMode = VK_POLYGON_MODE_FILL;
                Rasterization.cullMode = VK_CULL_MODE_NONE;
                Rasterization.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
                Rasterization.lineWidth = 1.f;

                VkGraphicsPipelineCreateInfo PipelineInfo{};
                PipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
                PipelineInfo.stageCount = 2;
                PipelineInfo.pStages = Stages;
                PipelineInfo.pVertexInputState = &VertexInput;
                PipelineInfo.pInputAssemblyState = &InputAssembly;
                PipelineInfo.pViewportState = &Viewport;
                PipelineInfo.pRasterizationState = &Rasterization;
                PipelineInfo.pMultisampleState = &Multisample;
                PipelineInfo.pColorBlendState = &ColorBlend;
                PipelineInfo.pDynamicState = &DynamicState;
                PipelineInfo.layout = S.PipelineLayout;
                PipelineInfo.renderPass = S.RenderPass;
                PipelineInfo.subpass = 0;

                const bool Ok =
                    !Failed(vkCreateGraphicsPipelines(S.Device, VK_NULL_HANDLE, 1, &PipelineInfo, nullptr,
                                                      &OutPipeline));
                vkDestroyShaderModule(S.Device, VertexModule, nullptr);
                vkDestroyShaderModule(S.Device, FragmentModule, nullptr);
                return Ok;
            };

            if (!CreatePipeline(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, S.TrianglePipeline))
                return false;
            if (!CreatePipeline(VK_PRIMITIVE_TOPOLOGY_LINE_LIST, S.LinePipeline))
                return false;
        }

        // ---- Command pool / buffer, fence, semaphore ----
        {
            VkCommandPoolCreateInfo PoolInfo{};
            PoolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
            PoolInfo.queueFamilyIndex = S.GraphicsQueueFamily;
            PoolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
            if (Failed(vkCreateCommandPool(S.Device, &PoolInfo, nullptr, &S.CommandPool)))
                return false;

            VkCommandBufferAllocateInfo AllocInfo{};
            AllocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
            AllocInfo.commandPool = S.CommandPool;
            AllocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
            AllocInfo.commandBufferCount = 1;
            if (Failed(vkAllocateCommandBuffers(S.Device, &AllocInfo, &S.CommandBuffer)))
                return false;

            VkFenceCreateInfo FenceInfo{};
            FenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
            FenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT; // first frame does not wait
            if (Failed(vkCreateFence(S.Device, &FenceInfo, nullptr, &S.FrameFence)))
                return false;

            VkSemaphoreCreateInfo SemaphoreInfo{};
            SemaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
            if (Failed(vkCreateSemaphore(S.Device, &SemaphoreInfo, nullptr, &S.ImageAcquiredSemaphore)))
                return false;
        }

        return true;
    }

    bool Renderer::ResizeSurface(std::uint32_t, std::uint32_t)
    {
        // The swap chain is recreated lazily when an acquire reports the
        // surface extent is out of date; nothing to do here.
        return true;
    }

    void Renderer::StartFrame()
    {
        // Everything per-frame happens in SubmitBatches/PresentSurface.
    }

    void Renderer::ClearSurface(Color ClearColor)
    {
        Implementation& S = *State;
        S.ClearColor.float32[0] = ClearColor.R / 255.f;
        S.ClearColor.float32[1] = ClearColor.G / 255.f;
        S.ClearColor.float32[2] = ClearColor.B / 255.f;
        S.ClearColor.float32[3] = ClearColor.A / 255.f;
    }

    bool Renderer::LoadTexture(std::uint32_t Slot, std::uint32_t Width, std::uint32_t Height, const void* Pixels)
    {
        UnloadTexture(Slot);
        if (Width == 0 || Height == 0)
            return false;
        Implementation& S = *State;

        // ---- Image ----
        VkImageCreateInfo ImageInfo{};
        ImageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        ImageInfo.imageType = VK_IMAGE_TYPE_2D;
        ImageInfo.format = TextureFormat;
        ImageInfo.extent = {Width, Height, 1};
        ImageInfo.mipLevels = 1;
        ImageInfo.arrayLayers = 1;
        ImageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
        ImageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
        ImageInfo.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        ImageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        VkImage Image = VK_NULL_HANDLE;
        if (Failed(vkCreateImage(S.Device, &ImageInfo, nullptr, &Image)))
            return false;

        VkMemoryRequirements Requirements{};
        vkGetImageMemoryRequirements(S.Device, Image, &Requirements);
        VkMemoryAllocateInfo AllocInfo{};
        AllocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        AllocInfo.allocationSize = Requirements.size;
        {
            VkPhysicalDeviceMemoryProperties Properties{};
            vkGetPhysicalDeviceMemoryProperties(S.PhysicalDevice, &Properties);
            uint32_t TypeIndex = ~0u;
            const VkMemoryPropertyFlags Preferred = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
            for (uint32_t Index = 0; Index < Properties.memoryTypeCount; ++Index)
            {
                if ((Requirements.memoryTypeBits & (1u << Index)) &&
                    (Properties.memoryTypes[Index].propertyFlags & Preferred) == Preferred)
                {
                    TypeIndex = Index;
                    break;
                }
            }
            if (TypeIndex == ~0u)
            {
                for (uint32_t Index = 0; Index < Properties.memoryTypeCount; ++Index)
                {
                    if ((Requirements.memoryTypeBits & (1u << Index)) &&
                        (Properties.memoryTypes[Index].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT))
                    {
                        TypeIndex = Index;
                        break;
                    }
                }
            }
            if (TypeIndex == ~0u)
            {
                vkDestroyImage(S.Device, Image, nullptr);
                return false;
            }
            AllocInfo.memoryTypeIndex = TypeIndex;
        }
        VkDeviceMemory Memory = VK_NULL_HANDLE;
        if (Failed(vkAllocateMemory(S.Device, &AllocInfo, nullptr, &Memory)))
        {
            vkDestroyImage(S.Device, Image, nullptr);
            return false;
        }
        vkBindImageMemory(S.Device, Image, Memory, 0);

        // ---- View ----
        VkImageViewCreateInfo ViewInfo{};
        ViewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        ViewInfo.image = Image;
        ViewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        ViewInfo.format = TextureFormat;
        ViewInfo.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkImageView View = VK_NULL_HANDLE;
        if (Failed(vkCreateImageView(S.Device, &ViewInfo, nullptr, &View)))
        {
            vkFreeMemory(S.Device, Memory, nullptr);
            vkDestroyImage(S.Device, Image, nullptr);
            return false;
        }

        // ---- Upload ----
        if (!UploadImageRegion(S.Device, S.PhysicalDevice, S.GraphicsQueue, S.GraphicsQueueFamily, Image, 0, 0,
                          Width, Height, VK_IMAGE_LAYOUT_UNDEFINED, Pixels))
        {
            vkDestroyImageView(S.Device, View, nullptr);
            vkFreeMemory(S.Device, Memory, nullptr);
            vkDestroyImage(S.Device, Image, nullptr);
            return false;
        }

        // ---- Descriptor set for this slot ----
        VkDescriptorSetAllocateInfo SetAlloc{};
        SetAlloc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        SetAlloc.descriptorPool = S.DescriptorPool;
        SetAlloc.descriptorSetCount = 1;
        SetAlloc.pSetLayouts = &S.DescriptorSetLayout;
        VkDescriptorSet Set = VK_NULL_HANDLE;
        if (Failed(vkAllocateDescriptorSets(S.Device, &SetAlloc, &Set)))
        {
            vkDestroyImageView(S.Device, View, nullptr);
            vkFreeMemory(S.Device, Memory, nullptr);
            vkDestroyImage(S.Device, Image, nullptr);
            return false;
        }

        VkDescriptorImageInfo ImageDescriptor{};
        ImageDescriptor.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        ImageDescriptor.imageView = View;
        ImageDescriptor.sampler = S.LinearSampler;
        VkWriteDescriptorSet Write{};
        Write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        Write.dstSet = Set;
        Write.dstBinding = 0;
        Write.descriptorCount = 1;
        Write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        Write.pImageInfo = &ImageDescriptor;
        vkUpdateDescriptorSets(S.Device, 1, &Write, 0, nullptr);

        S.DescriptorSets.emplace(Slot, Set);
        S.TextureResources.emplace(Slot, TextureResource{Image, View, Memory});
        return true;
    }

    void Renderer::WriteTexture(std::uint32_t Slot, std::uint32_t X, std::uint32_t Y, std::uint32_t Width,
                                std::uint32_t Height, const void* Pixels)
    {
        Implementation& S = *State;
        const auto Iter = S.TextureResources.find(Slot);
        if (Iter == S.TextureResources.end() || !Pixels || Width == 0 || Height == 0)
            return;

        UploadImageRegion(S.Device, S.PhysicalDevice, S.GraphicsQueue, S.GraphicsQueueFamily,
                          Iter->second.Image, X, Y, Width, Height, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                          Pixels);
    }

    void Renderer::UnloadTexture(std::uint32_t Slot)
    {
        Implementation& S = *State;
        const auto SetIter = S.DescriptorSets.find(Slot);
        if (SetIter != S.DescriptorSets.end())
        {
            if (SetIter->second != VK_NULL_HANDLE && S.DescriptorPool != VK_NULL_HANDLE)
                vkFreeDescriptorSets(S.Device, S.DescriptorPool, 1, &SetIter->second);
            S.DescriptorSets.erase(SetIter);
        }

        const auto ResourceIter = S.TextureResources.find(Slot);
        if (ResourceIter != S.TextureResources.end())
        {
            vkDestroyImageView(S.Device, ResourceIter->second.View, nullptr);
            vkFreeMemory(S.Device, ResourceIter->second.Memory, nullptr);
            vkDestroyImage(S.Device, ResourceIter->second.Image, nullptr);
            S.TextureResources.erase(ResourceIter);
        }
    }

    bool Renderer::ReserveGeometry(std::size_t VertexBytes, std::size_t IndexBytes)
    {
        Implementation& S = *State;

        auto CreateMappedBuffer = [&](VkDeviceSize Size, VkBufferUsageFlags Usage, VkBuffer& OutBuffer,
                                      VkDeviceMemory& OutMemory, void*& OutMapped) -> bool {
            VkBufferCreateInfo BufferInfo{};
            BufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
            BufferInfo.size = Size;
            BufferInfo.usage = Usage;
            BufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            if (Failed(vkCreateBuffer(S.Device, &BufferInfo, nullptr, &OutBuffer)))
                return false;

            VkMemoryRequirements Requirements{};
            vkGetBufferMemoryRequirements(S.Device, OutBuffer, &Requirements);
            VkMemoryAllocateInfo AllocInfo{};
            AllocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
            AllocInfo.allocationSize = Requirements.size;
            {
                VkPhysicalDeviceMemoryProperties Properties{};
                vkGetPhysicalDeviceMemoryProperties(S.PhysicalDevice, &Properties);
                uint32_t TypeIndex = ~0u;
                const VkMemoryPropertyFlags Preferred =
                    VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                    VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
                for (uint32_t Index = 0; Index < Properties.memoryTypeCount; ++Index)
                {
                    if ((Requirements.memoryTypeBits & (1u << Index)) &&
                        (Properties.memoryTypes[Index].propertyFlags & Preferred) == Preferred)
                    {
                        TypeIndex = Index;
                        break;
                    }
                }
                if (TypeIndex == ~0u)
                {
                    for (uint32_t Index = 0; Index < Properties.memoryTypeCount; ++Index)
                    {
                        if ((Requirements.memoryTypeBits & (1u << Index)) &&
                            (Properties.memoryTypes[Index].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT))
                        {
                            TypeIndex = Index;
                            break;
                        }
                    }
                }
                if (TypeIndex == ~0u)
                {
                    vkDestroyBuffer(S.Device, OutBuffer, nullptr);
                    OutBuffer = VK_NULL_HANDLE;
                    return false;
                }
                AllocInfo.memoryTypeIndex = TypeIndex;
            }
            if (Failed(vkAllocateMemory(S.Device, &AllocInfo, nullptr, &OutMemory)))
            {
                vkDestroyBuffer(S.Device, OutBuffer, nullptr);
                OutBuffer = VK_NULL_HANDLE;
                return false;
            }
            vkBindBufferMemory(S.Device, OutBuffer, OutMemory, 0);
            if (Failed(vkMapMemory(S.Device, OutMemory, 0, Size, 0, &OutMapped)))
            {
                vkFreeMemory(S.Device, OutMemory, nullptr);
                vkDestroyBuffer(S.Device, OutBuffer, nullptr);
                OutBuffer = VK_NULL_HANDLE;
                OutMemory = VK_NULL_HANDLE;
                OutMapped = nullptr;
                return false;
            }
            return true;
        };

        if (VertexBytes > S.VertexCapacity)
        {
            if (S.VertexBuffer != VK_NULL_HANDLE)
            {
                vkUnmapMemory(S.Device, S.VertexMemory);
                vkDestroyBuffer(S.Device, S.VertexBuffer, nullptr);
                vkFreeMemory(S.Device, S.VertexMemory, nullptr);
                S.VertexBuffer = VK_NULL_HANDLE;
                S.VertexMemory = VK_NULL_HANDLE;
                S.VertexMapped = nullptr;
            }
            const size_t NewCapacity = (std::max)(VertexBytes * 2, size_t(256 * 1024));
            if (!CreateMappedBuffer(static_cast<VkDeviceSize>(NewCapacity), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                                    S.VertexBuffer, S.VertexMemory, S.VertexMapped))
                return false;
            S.VertexCapacity = NewCapacity;
        }

        if (IndexBytes > S.IndexCapacity)
        {
            if (S.IndexBuffer != VK_NULL_HANDLE)
            {
                vkUnmapMemory(S.Device, S.IndexMemory);
                vkDestroyBuffer(S.Device, S.IndexBuffer, nullptr);
                vkFreeMemory(S.Device, S.IndexMemory, nullptr);
                S.IndexBuffer = VK_NULL_HANDLE;
                S.IndexMemory = VK_NULL_HANDLE;
                S.IndexMapped = nullptr;
            }
            const size_t NewCapacity = (std::max)(IndexBytes * 2, size_t(256 * 1024));
            if (!CreateMappedBuffer(static_cast<VkDeviceSize>(NewCapacity), VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                                    S.IndexBuffer, S.IndexMemory, S.IndexMapped))
                return false;
            S.IndexCapacity = NewCapacity;
        }

        return true;
    }

    void Renderer::WriteVertexData(const void* Data, std::size_t Offset, std::size_t Bytes)
    {
        Implementation& S = *State;
        if (S.VertexMapped)
            std::memcpy(static_cast<std::uint8_t*>(S.VertexMapped) + Offset, Data, Bytes);
    }

    void Renderer::WriteIndexData(const void* Data, std::size_t Offset, std::size_t Bytes)
    {
        Implementation& S = *State;
        if (S.IndexMapped)
            std::memcpy(static_cast<std::uint8_t*>(S.IndexMapped) + Offset, Data, Bytes);
    }

    void Renderer::SubmitBatches(std::span<const DrawBatch> Batches)
    {
        Implementation& S = *State;
        const uint32_t Width = GetWidth();
        const uint32_t Height = GetHeight();
        if (Width == 0 || Height == 0 || S.SwapchainExtent.width == 0 || S.SwapchainExtent.height == 0)
            return;

        S.FrameSubmitted = false;

        // Wait for the previous frame, then reuse the command buffer.
        if (!S.FenceSignaled)
            vkWaitForFences(S.Device, 1, &S.FrameFence, VK_TRUE, ~0ull);
        vkResetFences(S.Device, 1, &S.FrameFence);

        // Acquire; recreate the swap chain when the surface is out of date.
        VkResult AcquireResult =
            vkAcquireNextImageKHR(S.Device, S.Swapchain, ~0ull, S.ImageAcquiredSemaphore, VK_NULL_HANDLE,
                                  &S.AcquiredImageIndex);
        if (AcquireResult == VK_ERROR_OUT_OF_DATE_KHR || AcquireResult == VK_SUBOPTIMAL_KHR)
        {
            if (!RecreateSwapchain(Width, Height))
                return;
            AcquireResult =
                vkAcquireNextImageKHR(S.Device, S.Swapchain, ~0ull, S.ImageAcquiredSemaphore, VK_NULL_HANDLE,
                                      &S.AcquiredImageIndex);
        }

        if (AcquireResult != VK_SUCCESS && AcquireResult != VK_SUBOPTIMAL_KHR)
            return;

        // ---- Record ----
        if (Failed(vkResetCommandBuffer(S.CommandBuffer, 0)))
            return;

        VkCommandBufferBeginInfo BeginInfo{};
        BeginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        BeginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        if (Failed(vkBeginCommandBuffer(S.CommandBuffer, &BeginInfo)))
            return;

        VkClearValue ClearValue{};
        ClearValue.color = S.ClearColor;
        VkRect2D RenderArea{{0, 0}, S.SwapchainExtent};
        VkRenderPassBeginInfo RenderPassBegin{};
        RenderPassBegin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        RenderPassBegin.renderPass = S.RenderPass;
        RenderPassBegin.framebuffer = S.Framebuffers[S.AcquiredImageIndex];
        RenderPassBegin.renderArea = RenderArea;
        RenderPassBegin.clearValueCount = 1;
        RenderPassBegin.pClearValues = &ClearValue;
        vkCmdBeginRenderPass(S.CommandBuffer, &RenderPassBegin, VK_SUBPASS_CONTENTS_INLINE);

        VkViewport Viewport{0.f, 0.f, static_cast<float>(S.SwapchainExtent.width),
                            static_cast<float>(S.SwapchainExtent.height), 0.f, 1.f};
        vkCmdSetViewport(S.CommandBuffer, 0, 1, &Viewport);

        // Vulkan's viewport maps NDC y = -1 to the TOP of the framebuffer (the window
        // y axis grows downward), the opposite of D3D/OpenGL where NDC y = +1 is top.
        // So the Y scale/translate signs are flipped relative to the other backends:
        // screen y = 0 must map to NDC -1 and screen y = H to NDC +1.
        const float Transform[4] = {2.f / static_cast<float>(S.SwapchainExtent.width),
                                    2.f / static_cast<float>(S.SwapchainExtent.height), -1.f, -1.f};
        vkCmdPushConstants(S.CommandBuffer, S.PipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Transform),
                           Transform);

        VkPipeline CurrentPipeline = VK_NULL_HANDLE;
        for (const DrawBatch& Batch : Batches)
        {
            const auto SetIter = S.DescriptorSets.find(Batch.Texture);
            if (SetIter == S.DescriptorSets.end() || SetIter->second == VK_NULL_HANDLE)
                continue;

            const VkPipeline Pipeline =
                Batch.Topology == PrimitiveTopology::LineList ? S.LinePipeline : S.TrianglePipeline;
            if (Pipeline != CurrentPipeline)
            {
                vkCmdBindPipeline(S.CommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, Pipeline);
                CurrentPipeline = Pipeline;
            }

            if (Batch.HasScissor && !Batch.Scissor.IsEmpty())
            {
                VkRect2D Scissor{{Batch.Scissor.Left, Batch.Scissor.Top},
                                 {static_cast<uint32_t>(Batch.Scissor.Right - Batch.Scissor.Left),
                                  static_cast<uint32_t>(Batch.Scissor.Bottom - Batch.Scissor.Top)}};
                vkCmdSetScissor(S.CommandBuffer, 0, 1, &Scissor);
            }
            else
            {
                VkRect2D Scissor{{0, 0}, {S.SwapchainExtent.width, S.SwapchainExtent.height}};
                vkCmdSetScissor(S.CommandBuffer, 0, 1, &Scissor);
            }

            vkCmdBindDescriptorSets(S.CommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, S.PipelineLayout, 0, 1,
                                    &SetIter->second, 0, nullptr);

            const VkDeviceSize Offset = 0;
            vkCmdBindVertexBuffers(S.CommandBuffer, 0, 1, &S.VertexBuffer, &Offset);
            vkCmdBindIndexBuffer(S.CommandBuffer, S.IndexBuffer, 0, VK_INDEX_TYPE_UINT32);

            vkCmdDrawIndexed(S.CommandBuffer, Batch.IndexCount, 1, Batch.StartIndex, 0, 0);
        }

        vkCmdEndRenderPass(S.CommandBuffer);
        if (Failed(vkEndCommandBuffer(S.CommandBuffer)))
            return;

        // ---- Submit ----
        const VkPipelineStageFlags WaitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo SubmitInfo{};
        SubmitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        SubmitInfo.waitSemaphoreCount = 1;
        SubmitInfo.pWaitSemaphores = &S.ImageAcquiredSemaphore;
        SubmitInfo.pWaitDstStageMask = &WaitStage;
        SubmitInfo.commandBufferCount = 1;
        SubmitInfo.pCommandBuffers = &S.CommandBuffer;
        if (Failed(vkQueueSubmit(S.GraphicsQueue, 1, &SubmitInfo, S.FrameFence)))
            return;

        S.FenceSignaled = false;
        S.FrameSubmitted = true;
    }

    bool Renderer::RecreateSwapchain(uint32_t Width, uint32_t Height)
    {
        Implementation& S = *State;
        vkDeviceWaitIdle(S.Device);

        for (VkFramebuffer Framebuffer : S.Framebuffers)
            vkDestroyFramebuffer(S.Device, Framebuffer, nullptr);
        S.Framebuffers.clear();
        for (VkImageView View : S.ImageViews)
            vkDestroyImageView(S.Device, View, nullptr);
        S.ImageViews.clear();
        vkDestroySwapchainKHR(S.Device, S.Swapchain, nullptr);
        S.Swapchain = VK_NULL_HANDLE;

        VkSurfaceCapabilitiesKHR Capabilities{};
        if (Failed(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(S.PhysicalDevice, S.Surface, &Capabilities)))
            return false;

        VkExtent2D Extent{};
        if (Capabilities.currentExtent.width != ~0u)
            Extent = Capabilities.currentExtent;
        else
            Extent = {std::clamp(Width, Capabilities.minImageExtent.width, Capabilities.maxImageExtent.width),
                      std::clamp(Height, Capabilities.minImageExtent.height, Capabilities.maxImageExtent.height)};
        if (Extent.width == 0 || Extent.height == 0)
            return false;
        S.SwapchainExtent = Extent;

        uint32_t ImageCount = 2;
        if (Capabilities.maxImageCount > 0)
            ImageCount = std::clamp(ImageCount, 1u, Capabilities.maxImageCount);

        uint32_t PresentModeCount = 0;
        vkGetPhysicalDeviceSurfacePresentModesKHR(S.PhysicalDevice, S.Surface, &PresentModeCount, nullptr);
        std::vector<VkPresentModeKHR> PresentModes(PresentModeCount);
        vkGetPhysicalDeviceSurfacePresentModesKHR(S.PhysicalDevice, S.Surface, &PresentModeCount,
                                                  PresentModes.data());
        const VkPresentModeKHR DesiredMode =
            S.VSyncRequested ? VK_PRESENT_MODE_FIFO_KHR : VK_PRESENT_MODE_IMMEDIATE_KHR;
        VkPresentModeKHR PresentMode = VK_PRESENT_MODE_FIFO_KHR;
        for (const VkPresentModeKHR Mode : PresentModes)
        {
            if (Mode == DesiredMode)
            {
                PresentMode = Mode;
                break;
            }
        }

        VkSwapchainCreateInfoKHR SwapchainInfo{};
        SwapchainInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
        SwapchainInfo.surface = S.Surface;
        SwapchainInfo.minImageCount = ImageCount;
        SwapchainInfo.imageFormat = S.SwapchainFormat;
        SwapchainInfo.imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
        SwapchainInfo.imageExtent = Extent;
        SwapchainInfo.imageArrayLayers = 1;
        SwapchainInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        SwapchainInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        SwapchainInfo.preTransform = Capabilities.currentTransform;
        SwapchainInfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        SwapchainInfo.presentMode = PresentMode;
        SwapchainInfo.clipped = VK_TRUE;
        if (Failed(vkCreateSwapchainKHR(S.Device, &SwapchainInfo, nullptr, &S.Swapchain)))
            return false;

        uint32_t AcquiredCount = 0;
        vkGetSwapchainImagesKHR(S.Device, S.Swapchain, &AcquiredCount, nullptr);
        S.Images.resize(AcquiredCount);
        vkGetSwapchainImagesKHR(S.Device, S.Swapchain, &AcquiredCount, S.Images.data());

        S.ImageViews.resize(AcquiredCount);
        for (uint32_t Index = 0; Index < AcquiredCount; ++Index)
        {
            VkImageViewCreateInfo ViewInfo{};
            ViewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
            ViewInfo.image = S.Images[Index];
            ViewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
            ViewInfo.format = S.SwapchainFormat;
            ViewInfo.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            if (Failed(vkCreateImageView(S.Device, &ViewInfo, nullptr, &S.ImageViews[Index])))
                return false;
        }

        S.Framebuffers.resize(AcquiredCount);
        for (uint32_t Index = 0; Index < AcquiredCount; ++Index)
        {
            VkFramebufferCreateInfo FramebufferInfo{};
            FramebufferInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
            FramebufferInfo.renderPass = S.RenderPass;
            FramebufferInfo.attachmentCount = 1;
            FramebufferInfo.pAttachments = &S.ImageViews[Index];
            FramebufferInfo.width = Extent.width;
            FramebufferInfo.height = Extent.height;
            FramebufferInfo.layers = 1;
            if (Failed(vkCreateFramebuffer(S.Device, &FramebufferInfo, nullptr, &S.Framebuffers[Index])))
                return false;
        }
        return true;
    }

    bool Renderer::PresentSurface(bool VSync)
    {
        Implementation& S = *State;
        (void)VSync; // the swap chain present mode is fixed at creation

        if (!S.FrameSubmitted)
            return true;

        VkPresentInfoKHR PresentInfo{};
        PresentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
        PresentInfo.waitSemaphoreCount = 1;
        PresentInfo.pWaitSemaphores = &S.ImageAcquiredSemaphore;
        PresentInfo.swapchainCount = 1;
        PresentInfo.pSwapchains = &S.Swapchain;
        PresentInfo.pImageIndices = &S.AcquiredImageIndex;

        const VkResult Result = vkQueuePresentKHR(S.GraphicsQueue, &PresentInfo);
        // SUBOPTIMAL/OUT_OF_DATE: the next acquire recreates the swap chain.
        return Result == VK_SUCCESS || Result == VK_SUBOPTIMAL_KHR;
    }
} // namespace Immediate::Vulkan

#endif // IMMEDIATE_VULKAN