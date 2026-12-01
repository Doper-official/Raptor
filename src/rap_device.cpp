#include "rap_device.hpp"

// std headers
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <vector>

    // local callback functions


namespace rap {

    // Convert cooperative-matrix component types into readable names.
    static const char* getCooperativeMatrixComponentTypeName(
        VkComponentTypeKHR type) {

        switch (type) {
        case VK_COMPONENT_TYPE_FLOAT16_KHR:
            return "FLOAT16";

        case VK_COMPONENT_TYPE_FLOAT32_KHR:
            return "FLOAT32";

        case VK_COMPONENT_TYPE_FLOAT64_KHR:
            return "FLOAT64";

        case VK_COMPONENT_TYPE_SINT8_KHR:
            return "SINT8";

        case VK_COMPONENT_TYPE_SINT16_KHR:
            return "SINT16";

        case VK_COMPONENT_TYPE_SINT32_KHR:
            return "SINT32";

        case VK_COMPONENT_TYPE_SINT64_KHR:
            return "SINT64";

        case VK_COMPONENT_TYPE_UINT8_KHR:
            return "UINT8";

        case VK_COMPONENT_TYPE_UINT16_KHR:
            return "UINT16";

        case VK_COMPONENT_TYPE_UINT32_KHR:
            return "UINT32";

        case VK_COMPONENT_TYPE_UINT64_KHR:
            return "UINT64";

        case VK_COMPONENT_TYPE_BFLOAT16_KHR:
            return "BFLOAT16";

        default:
            return "UNKNOWN";
        }
    }

    // Convert Vulkan execution scopes into readable names.
    static const char* getCooperativeMatrixScopeName(
        VkScopeKHR scope) {

        switch (scope) {
        case VK_SCOPE_DEVICE_KHR:
            return "DEVICE";

        case VK_SCOPE_WORKGROUP_KHR:
            return "WORKGROUP";

        case VK_SCOPE_SUBGROUP_KHR:
            return "SUBGROUP";

        case VK_SCOPE_QUEUE_FAMILY_KHR:
            return "QUEUE_FAMILY";

        default:
            return "UNKNOWN";
        }
    }


    // Reports VK_KHR_cooperative_matrix support on one physical device.
    // This only queries support; it does NOT enable the extension on VkDevice.
    static void checkCooperativeMatrixKHR(
        VkInstance instance,
        VkPhysicalDevice gpu) {

        uint32_t extensionCount = 0;
        VkResult result = vkEnumerateDeviceExtensionProperties(
            gpu, nullptr, &extensionCount, nullptr);

        if (result != VK_SUCCESS) {
            std::cout << "  Could not enumerate device extensions.\n";
            return;
        }

        std::vector<VkExtensionProperties> extensions(extensionCount);

        result = vkEnumerateDeviceExtensionProperties(
            gpu, nullptr, &extensionCount, extensions.data());

        if (result != VK_SUCCESS) {
            std::cout << "  Could not read device extensions.\n";
            return;
        }

        bool extensionSupported = false;

        for (const auto& extension : extensions) {
            if (std::strcmp(
                extension.extensionName,
                VK_KHR_COOPERATIVE_MATRIX_EXTENSION_NAME) == 0) {
                extensionSupported = true;
                break;
            }
        }

        std::cout << "\n--- Cooperative Matrix KHR ---\n";

        if (!extensionSupported) {
            std::cout << "  VK_KHR_cooperative_matrix: NOT SUPPORTED\n";
            return;
        }

        std::cout << "  VK_KHR_cooperative_matrix: SUPPORTED\n";

        // Query the extension's feature bits.
        VkPhysicalDeviceCooperativeMatrixFeaturesKHR cooperativeFeatures{};
        cooperativeFeatures.sType =
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COOPERATIVE_MATRIX_FEATURES_KHR;

        VkPhysicalDeviceFeatures2 features{};
        features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
        features.pNext = &cooperativeFeatures;

        vkGetPhysicalDeviceFeatures2(gpu, &features);

        std::cout << "  cooperativeMatrix: "
            << (cooperativeFeatures.cooperativeMatrix ? "YES" : "NO")
            << '\n';

        std::cout << "  cooperativeMatrixRobustBufferAccess: "
            << (cooperativeFeatures.cooperativeMatrixRobustBufferAccess
                ? "YES" : "NO")
            << '\n';

        if (!cooperativeFeatures.cooperativeMatrix) {
            return;
        }

        // Load the extension command and enumerate supported matrix shapes/types.
        const auto getMatrixProperties =
            reinterpret_cast<PFN_vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR>(
                vkGetInstanceProcAddr(
                    instance,
                    "vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR"));

        if (getMatrixProperties == nullptr) {
            std::cout << "  Could not load cooperative-matrix properties command.\n";
            return;
        }

        uint32_t propertyCount = 0;
        result = getMatrixProperties(gpu, &propertyCount, nullptr);

        if (result != VK_SUCCESS || propertyCount == 0) {
            std::cout << "  No cooperative matrix configurations reported.\n";
            return;
        }

        std::vector<VkCooperativeMatrixPropertiesKHR> matrixProperties(
            propertyCount);

        for (auto& property : matrixProperties) {
            property.sType =
                VK_STRUCTURE_TYPE_COOPERATIVE_MATRIX_PROPERTIES_KHR;
        }

        result = getMatrixProperties(
            gpu, &propertyCount, matrixProperties.data());

        if (result != VK_SUCCESS && result != VK_INCOMPLETE) {
            std::cout << "  Failed to retrieve cooperative matrix configurations.\n";
            return;
        }

        std::cout << "  Supported matrix configurations: "
            << propertyCount << '\n';

        for (uint32_t i = 0; i < propertyCount; ++i) {
            const auto& property = matrixProperties[i];

            std::cout
                << "    Configuration #" << (i + 1) << '\n'
                << "      Matrix dimensions : "
                << property.MSize << " x " << property.KSize
                << "  *  "
                << property.KSize << " x " << property.NSize
                << "  =  "
                << property.MSize << " x " << property.NSize
                << '\n'

                << "      A component type  : "
                << getCooperativeMatrixComponentTypeName(property.AType)
                << '\n'

                << "      B component type  : "
                << getCooperativeMatrixComponentTypeName(property.BType)
                << '\n'

                << "      C component type  : "
                << getCooperativeMatrixComponentTypeName(property.CType)
                << '\n'

                << "      Result type       : "
                << getCooperativeMatrixComponentTypeName(property.ResultType)
                << '\n'

                << "      Scope             : "
                << getCooperativeMatrixScopeName(property.scope)
                << '\n'

                << "      Saturating        : "
                << (property.saturatingAccumulation ? "YES" : "NO")
                << "\n\n";
        }
    }

    static VKAPI_ATTR VkBool32 VKAPI_CALL debugCallback(
        VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
        VkDebugUtilsMessageTypeFlagsEXT messageType,
        const VkDebugUtilsMessengerCallbackDataEXT* pCallbackData,
        void* pUserData) {
        std::cerr << "validation layer: " << pCallbackData->pMessage << std::endl;

        return VK_FALSE;
    }

    VkResult CreateDebugUtilsMessengerEXT(
        VkInstance instance,
        const VkDebugUtilsMessengerCreateInfoEXT* pCreateInfo,
        const VkAllocationCallbacks* pAllocator,
        VkDebugUtilsMessengerEXT* pDebugMessenger) {
        auto func = (PFN_vkCreateDebugUtilsMessengerEXT)vkGetInstanceProcAddr(
            instance,
            "vkCreateDebugUtilsMessengerEXT");

        if (func != nullptr) {
            return func(instance, pCreateInfo, pAllocator, pDebugMessenger);
        }
        else {
            return VK_ERROR_EXTENSION_NOT_PRESENT;
        }
    }

    void DestroyDebugUtilsMessengerEXT(
        VkInstance instance,
        VkDebugUtilsMessengerEXT debugMessenger,
        const VkAllocationCallbacks* pAllocator) {
        auto func = (PFN_vkDestroyDebugUtilsMessengerEXT)vkGetInstanceProcAddr(
            instance,
            "vkDestroyDebugUtilsMessengerEXT");

        if (func != nullptr) {
            func(instance, debugMessenger, pAllocator);
        }
    }

    // class member functions
    RaptorDevice::RaptorDevice(RaptorWindow& window) : window{ window } {
        createInstance();
        setupDebugMessenger();
        createSurface();
        pickPhysicalDevice();
        createLogicalDevice();
        createCommandPool();
    }

    RaptorDevice::~RaptorDevice() {
        vkDestroyCommandPool(device_, commandPool, nullptr);
        vkDestroyDevice(device_, nullptr);

        if (enableValidationLayers) {
            DestroyDebugUtilsMessengerEXT(instance, debugMessenger, nullptr);
        }

        vkDestroySurfaceKHR(instance, surface_, nullptr);
        vkDestroyInstance(instance, nullptr);
    }

    void RaptorDevice::createInstance() {
        uint32_t loaderVersion = VK_API_VERSION_1_0;

        const VkResult loaderVersionResult =
            vkEnumerateInstanceVersion(&loaderVersion);

        if (loaderVersionResult != VK_SUCCESS ||
            loaderVersion < VK_API_VERSION_1_3) {
            throw std::runtime_error(
                "Raptor requires a Vulkan 1.3-capable loader!");
        }

        if (enableValidationLayers && !checkValidationLayerSupport()) {
            throw std::runtime_error(
                "validation layers requested, but not available!");
        }

        VkApplicationInfo appInfo = {};
        appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
        appInfo.pApplicationName = "RaptorEngine App";
        appInfo.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
        appInfo.pEngineName = "No Engine";
        appInfo.engineVersion = VK_MAKE_VERSION(1, 0, 0);
        appInfo.apiVersion = RAPTOR_VULKAN_API;

        VkInstanceCreateInfo createInfo = {};
        createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
        createInfo.pApplicationInfo = &appInfo;

        auto extensions = getRequiredExtensions();
        createInfo.enabledExtensionCount =
            static_cast<uint32_t>(extensions.size());
        createInfo.ppEnabledExtensionNames = extensions.data();

        VkDebugUtilsMessengerCreateInfoEXT debugCreateInfo;

        if (enableValidationLayers) {
            createInfo.enabledLayerCount =
                static_cast<uint32_t>(validationLayers.size());
            createInfo.ppEnabledLayerNames = validationLayers.data();

            populateDebugMessengerCreateInfo(debugCreateInfo);
            createInfo.pNext =
                (VkDebugUtilsMessengerCreateInfoEXT*)&debugCreateInfo;
        }
        else {
            createInfo.enabledLayerCount = 0;
            createInfo.pNext = nullptr;
        }

        if (vkCreateInstance(&createInfo, nullptr, &instance) != VK_SUCCESS) {
            throw std::runtime_error("failed to create instance!");
        }

        hasGflwRequiredInstanceExtensions();
    }

    //updated pick device
    void RaptorDevice::pickPhysicalDevice() {
        uint32_t deviceCount = 0;

        if (vkEnumeratePhysicalDevices(
            instance,
            &deviceCount,
            nullptr) != VK_SUCCESS ||
            deviceCount == 0) {
            throw std::runtime_error(
                "failed to find GPUs with Vulkan support!");
        }

        std::vector<VkPhysicalDevice> devices(deviceCount);

        if (vkEnumeratePhysicalDevices(
            instance,
            &deviceCount,
            devices.data()) != VK_SUCCESS) {
            throw std::runtime_error(
                "failed to enumerate Vulkan physical devices!");
        }

        VkPhysicalDevice bestDevice = VK_NULL_HANDLE;
        int64_t bestScore = -1;

        for (const auto& device : devices) {
            VkPhysicalDeviceProperties deviceProperties{};
            vkGetPhysicalDeviceProperties(
                device,
                &deviceProperties);

            std::cout << "\nFound GPU: "
                << deviceProperties.deviceName
                << "\n  Driver-advertised Vulkan API: "
                << VK_VERSION_MAJOR(deviceProperties.apiVersion) << "."
                << VK_VERSION_MINOR(deviceProperties.apiVersion) << "."
                << VK_VERSION_PATCH(deviceProperties.apiVersion)
                << "\n  Raptor requested Vulkan API: "
                << VK_VERSION_MAJOR(RAPTOR_VULKAN_API) << "."
                << VK_VERSION_MINOR(RAPTOR_VULKAN_API) << "."
                << VK_VERSION_PATCH(RAPTOR_VULKAN_API)
                << '\n';

            // A physical device can only be used with the Vulkan API version
            // advertised by its installed driver. Check this before running
            // the rest of the suitability checks so the rejection is explicit.
            if (deviceProperties.apiVersion < RAPTOR_VULKAN_API) {
                std::cout << "  Rejected: installed driver advertises Vulkan "
                    << VK_VERSION_MAJOR(deviceProperties.apiVersion) << "."
                    << VK_VERSION_MINOR(deviceProperties.apiVersion) << "."
                    << VK_VERSION_PATCH(deviceProperties.apiVersion)
                    << ", but Raptor requires Vulkan "
                    << VK_VERSION_MAJOR(RAPTOR_VULKAN_API) << "."
                    << VK_VERSION_MINOR(RAPTOR_VULKAN_API) << "."
                    << VK_VERSION_PATCH(RAPTOR_VULKAN_API)
                    << ". Update the graphics driver or use a compatible build.\n";
                continue;
            }

            if (!isDeviceSuitable(device)) {
                std::cout << "  Rejected: device is not suitable\n";
                continue;
            }

            // ----------------------------------------------------
            // 1. Prioritize GPU architecture/type.
            // ----------------------------------------------------

            int64_t score = 0;

            switch (deviceProperties.deviceType) {
            case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
                score += 1'000'000;
                break;

            case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
                score += 100'000;
                break;

            case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:
                score += 50'000;
                break;

            case VK_PHYSICAL_DEVICE_TYPE_CPU:
                score += 10'000;
                break;

            default:
                score += 1'000;
                break;
            }

            // ----------------------------------------------------
            // 2. Prefer GPUs with more dedicated local memory.
            // ----------------------------------------------------

            VkPhysicalDeviceMemoryProperties memoryProperties{};

            vkGetPhysicalDeviceMemoryProperties(
                device,
                &memoryProperties);

            VkDeviceSize localMemoryBytes = 0;

            for (uint32_t i = 0;
                i < memoryProperties.memoryHeapCount;
                ++i) {
                const auto& heap = memoryProperties.memoryHeaps[i];

                if (heap.flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) {
                    localMemoryBytes += heap.size;
                }
            }

            const uint64_t localMemoryMiB =
                localMemoryBytes / (1024ULL * 1024ULL);

            // Small contribution: memory size must not outweigh
            // the preference for a discrete GPU.
            score += static_cast<int64_t>(
                std::min<uint64_t>(localMemoryMiB, 1'000'000ULL) / 16ULL);

            // ----------------------------------------------------
            // 3. NVIDIA tie-breaker.
            // ----------------------------------------------------

            if (deviceProperties.vendorID == 0x10DE) {
                score += 5'000;
            }

            // ----------------------------------------------------
            // 4. Use image dimension capability as another factor.
            // ----------------------------------------------------

            score += static_cast<int64_t>(
                deviceProperties.limits.maxImageDimension2D);

            std::cout << "  Device type: ";

            switch (deviceProperties.deviceType) {
            case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
                std::cout << "Discrete GPU";
                break;

            case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
                std::cout << "Integrated GPU";
                break;

            case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:
                std::cout << "Virtual GPU";
                break;

            case VK_PHYSICAL_DEVICE_TYPE_CPU:
                std::cout << "CPU";
                break;

            default:
                std::cout << "Other";
                break;
            }

            std::cout << "\n  Device-local memory: "
                << localMemoryMiB
                << " MiB"
                << "\n  Score: "
                << score
                << '\n';

            // ----------------------------------------------------
            // 5. Select the highest-scoring suitable device.
            // ----------------------------------------------------

            if (score > bestScore) {
                bestScore = score;
                bestDevice = device;
            }
        }

        if (bestDevice == VK_NULL_HANDLE) {
            throw std::runtime_error(
                "failed to find a suitable GPU!");
        }

        physicalDevice = bestDevice;

        vkGetPhysicalDeviceProperties(
            physicalDevice,
            &properties);

        std::cout << "\nSelected GPU: "
            << properties.deviceName
            << "\nGPU max supported Vulkan API: "
            << VK_VERSION_MAJOR(properties.apiVersion) << "."
            << VK_VERSION_MINOR(properties.apiVersion) << "."
            << VK_VERSION_PATCH(properties.apiVersion)
            << "\nGPU requested Vulkan API: "
            << VK_VERSION_MAJOR(RAPTOR_VULKAN_API) << "."
            << VK_VERSION_MINOR(RAPTOR_VULKAN_API) << "."
            << VK_VERSION_PATCH(RAPTOR_VULKAN_API)
            << "\nSelected GPU score: "
            << bestScore
            << '\n';

        checkCooperativeMatrixKHR(instance, physicalDevice);
    }

    void RaptorDevice::createLogicalDevice() {
        QueueFamilyIndices indices =
            findQueueFamilies(physicalDevice);

        std::vector<VkDeviceQueueCreateInfo> queueCreateInfos;

        std::set<uint32_t> uniqueQueueFamilies = {
            indices.graphicsFamily,
            indices.presentFamily
        };

        float queuePriority = 1.0f;

        for (uint32_t queueFamily : uniqueQueueFamilies) {
            VkDeviceQueueCreateInfo queueCreateInfo{};

            queueCreateInfo.sType =
                VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;

            queueCreateInfo.queueFamilyIndex =
                queueFamily;

            queueCreateInfo.queueCount = 1;

            queueCreateInfo.pQueuePriorities =
                &queuePriority;

            queueCreateInfos.push_back(queueCreateInfo);
        }

        VkPhysicalDeviceFeatures deviceFeatures{};

        deviceFeatures.samplerAnisotropy =
            VK_TRUE;

        VkDeviceCreateInfo createInfo{};

        createInfo.sType =
            VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;

        createInfo.queueCreateInfoCount =
            static_cast<uint32_t>(
                queueCreateInfos.size());

        createInfo.pQueueCreateInfos =
            queueCreateInfos.data();

        createInfo.pEnabledFeatures =
            &deviceFeatures;

        createInfo.enabledExtensionCount =
            static_cast<uint32_t>(
                deviceExtensions.size());

        createInfo.ppEnabledExtensionNames =
            deviceExtensions.data();

        // RaptorDevice layers are deprecated/ignored.
        // Validation layers belong to the Vulkan instance.
        createInfo.enabledLayerCount = 0;
        createInfo.ppEnabledLayerNames = nullptr;

        if (vkCreateDevice(
            physicalDevice,
            &createInfo,
            nullptr,
            &device_) != VK_SUCCESS) {
            throw std::runtime_error(
                "failed to create logical device!");
        }

        vkGetDeviceQueue(
            device_,
            indices.graphicsFamily,
            0,
            &graphicsQueue_);

        vkGetDeviceQueue(
            device_,
            indices.presentFamily,
            0,
            &presentQueue_);
    }

    void RaptorDevice::createCommandPool() {
        QueueFamilyIndices queueFamilyIndices =
            findPhysicalQueueFamilies();

        VkCommandPoolCreateInfo poolInfo = {};
        poolInfo.sType =
            VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;

        poolInfo.queueFamilyIndex =
            queueFamilyIndices.graphicsFamily;

        poolInfo.flags =
            VK_COMMAND_POOL_CREATE_TRANSIENT_BIT |
            VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;

        if (vkCreateCommandPool(
            device_,
            &poolInfo,
            nullptr,
            &commandPool) != VK_SUCCESS) {
            throw std::runtime_error(
                "failed to create command pool!");
        }
    }

    void RaptorDevice::createSurface() {
        window.createWindowSurface(instance, &surface_);
    }

    bool RaptorDevice::isDeviceSuitable(VkPhysicalDevice device) {
        QueueFamilyIndices indices =
            findQueueFamilies(device);

        bool extensionsSupported =
            checkDeviceExtensionSupport(device);

        bool swapChainAdequate = false;

        if (extensionsSupported) {
            SwapChainSupportDetails swapChainSupport =
                querySwapChainSupport(device);

            swapChainAdequate =
                !swapChainSupport.formats.empty() &&
                !swapChainSupport.presentModes.empty();
        }

        VkPhysicalDeviceFeatures supportedFeatures{};
        vkGetPhysicalDeviceFeatures(
            device,
            &supportedFeatures);

        return indices.isComplete() &&
            extensionsSupported &&
            swapChainAdequate &&
            supportedFeatures.samplerAnisotropy;
    }

    void RaptorDevice::populateDebugMessengerCreateInfo(
        VkDebugUtilsMessengerCreateInfoEXT& createInfo) {
        createInfo = {};

        createInfo.sType =
            VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;

        createInfo.messageSeverity =
            VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;

        createInfo.messageType =
            VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;

        createInfo.pfnUserCallback = debugCallback;
        createInfo.pUserData = nullptr;
    }

    void RaptorDevice::setupDebugMessenger() {
        if (!enableValidationLayers) {
            return;
        }

        VkDebugUtilsMessengerCreateInfoEXT createInfo;

        populateDebugMessengerCreateInfo(createInfo);

        if (CreateDebugUtilsMessengerEXT(
            instance,
            &createInfo,
            nullptr,
            &debugMessenger) != VK_SUCCESS) {
            throw std::runtime_error(
                "failed to set up debug messenger!");
        }
    }

    bool RaptorDevice::checkValidationLayerSupport() {
        uint32_t layerCount;

        vkEnumerateInstanceLayerProperties(
            &layerCount,
            nullptr);

        std::vector<VkLayerProperties> availableLayers(layerCount);

        vkEnumerateInstanceLayerProperties(
            &layerCount,
            availableLayers.data());

        for (const char* layerName : validationLayers) {
            bool layerFound = false;

            for (const auto& layerProperties : availableLayers) {
                if (strcmp(
                    layerName,
                    layerProperties.layerName) == 0) {
                    layerFound = true;
                    break;
                }
            }

            if (!layerFound) {
                return false;
            }
        }

        return true;
    }

    std::vector<const char*> RaptorDevice::getRequiredExtensions() {
        uint32_t glfwExtensionCount = 0;

        const char** glfwExtensions;

        glfwExtensions =
            glfwGetRequiredInstanceExtensions(&glfwExtensionCount);

        std::vector<const char*> extensions(
            glfwExtensions,
            glfwExtensions + glfwExtensionCount);

        if (enableValidationLayers) {
            extensions.push_back(
                VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        }

        return extensions;
    }

    void RaptorDevice::hasGflwRequiredInstanceExtensions() {
        uint32_t extensionCount = 0;

        vkEnumerateInstanceExtensionProperties(
            nullptr,
            &extensionCount,
            nullptr);

        std::vector<VkExtensionProperties> extensions(
            extensionCount);

        vkEnumerateInstanceExtensionProperties(
            nullptr,
            &extensionCount,
            extensions.data());

        std::cout << "available extensions:" << std::endl;

        std::unordered_set<std::string> available;

        for (const auto& extension : extensions) {
            std::cout << "\t"
                << extension.extensionName
                << std::endl;

            available.insert(extension.extensionName);
        }

        std::cout << "required extensions:" << std::endl;

        auto requiredExtensions =
            getRequiredExtensions();

        for (const auto& required : requiredExtensions) {
            std::cout << "\t"
                << required
                << std::endl;

            if (available.find(required) == available.end()) {
                throw std::runtime_error(
                    "Missing required glfw extension");
            }
        }
    }

    bool RaptorDevice::checkDeviceExtensionSupport(
        VkPhysicalDevice device) {
        uint32_t extensionCount;

        vkEnumerateDeviceExtensionProperties(
            device,
            nullptr,
            &extensionCount,
            nullptr);

        std::vector<VkExtensionProperties> availableExtensions(
            extensionCount);

        vkEnumerateDeviceExtensionProperties(
            device,
            nullptr,
            &extensionCount,
            availableExtensions.data());

        std::set<std::string> requiredExtensions(
            deviceExtensions.begin(),
            deviceExtensions.end());

        for (const auto& extension : availableExtensions) {
            requiredExtensions.erase(
                extension.extensionName);
        }

        return requiredExtensions.empty();
    }

    QueueFamilyIndices RaptorDevice::findQueueFamilies(
        VkPhysicalDevice device) {
        QueueFamilyIndices indices;

        uint32_t queueFamilyCount = 0;

        vkGetPhysicalDeviceQueueFamilyProperties(
            device,
            &queueFamilyCount,
            nullptr);

        std::vector<VkQueueFamilyProperties> queueFamilies(
            queueFamilyCount);

        vkGetPhysicalDeviceQueueFamilyProperties(
            device,
            &queueFamilyCount,
            queueFamilies.data());

        int i = 0;

        for (const auto& queueFamily : queueFamilies) {
            if (queueFamily.queueCount > 0 &&
                queueFamily.queueFlags & VK_QUEUE_GRAPHICS_BIT) {
                indices.graphicsFamily = i;
                indices.graphicsFamilyHasValue = true;
            }

            VkBool32 presentSupport = false;

            vkGetPhysicalDeviceSurfaceSupportKHR(
                device,
                i,
                surface_,
                &presentSupport);

            if (queueFamily.queueCount > 0 &&
                presentSupport) {
                indices.presentFamily = i;
                indices.presentFamilyHasValue = true;
            }

            if (indices.isComplete()) {
                break;
            }

            i++;
        }

        return indices;
    }

    SwapChainSupportDetails RaptorDevice::querySwapChainSupport(
        VkPhysicalDevice device) {
        SwapChainSupportDetails details;

        vkGetPhysicalDeviceSurfaceCapabilitiesKHR(
            device,
            surface_,
            &details.capabilities);

        uint32_t formatCount;

        vkGetPhysicalDeviceSurfaceFormatsKHR(
            device,
            surface_,
            &formatCount,
            nullptr);

        if (formatCount != 0) {
            details.formats.resize(formatCount);

            vkGetPhysicalDeviceSurfaceFormatsKHR(
                device,
                surface_,
                &formatCount,
                details.formats.data());
        }

        uint32_t presentModeCount;

        vkGetPhysicalDeviceSurfacePresentModesKHR(
            device,
            surface_,
            &presentModeCount,
            nullptr);

        if (presentModeCount != 0) {
            details.presentModes.resize(presentModeCount);

            vkGetPhysicalDeviceSurfacePresentModesKHR(
                device,
                surface_,
                &presentModeCount,
                details.presentModes.data());
        }

        return details;
    }

    VkFormat RaptorDevice::findSupportedFormat(
        const std::vector<VkFormat>& candidates,
        VkImageTiling tiling,
        VkFormatFeatureFlags features) {
        for (VkFormat format : candidates) {
            VkFormatProperties props;

            vkGetPhysicalDeviceFormatProperties(
                physicalDevice,
                format,
                &props);

            if (tiling == VK_IMAGE_TILING_LINEAR &&
                (props.linearTilingFeatures & features) == features) {
                return format;
            }
            else if (
                tiling == VK_IMAGE_TILING_OPTIMAL &&
                (props.optimalTilingFeatures & features) == features) {
                return format;
            }
        }

        throw std::runtime_error(
            "failed to find supported format!");
    }

    uint32_t RaptorDevice::findMemoryType(
        uint32_t typeFilter,
        VkMemoryPropertyFlags properties) {
        VkPhysicalDeviceMemoryProperties memProperties;

        vkGetPhysicalDeviceMemoryProperties(
            physicalDevice,
            &memProperties);

        for (uint32_t i = 0;
            i < memProperties.memoryTypeCount;
            i++) {
            if ((typeFilter & (1 << i)) &&
                (memProperties.memoryTypes[i].propertyFlags & properties) ==
                properties) {
                return i;
            }
        }

        throw std::runtime_error(
            "failed to find suitable memory type!");
    }

    void RaptorDevice::createBuffer(
        VkDeviceSize size,
        VkBufferUsageFlags usage,
        VkMemoryPropertyFlags properties,
        VkBuffer& buffer,
        VkDeviceMemory& bufferMemory) {
        VkBufferCreateInfo bufferInfo{};

        bufferInfo.sType =
            VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;

        bufferInfo.size = size;
        bufferInfo.usage = usage;
        bufferInfo.sharingMode =
            VK_SHARING_MODE_EXCLUSIVE;

        if (vkCreateBuffer(
            device_,
            &bufferInfo,
            nullptr,
            &buffer) != VK_SUCCESS) {
            throw std::runtime_error(
                "failed to create vertex buffer!");
        }

        VkMemoryRequirements memRequirements;

        vkGetBufferMemoryRequirements(
            device_,
            buffer,
            &memRequirements);

        VkMemoryAllocateInfo allocInfo{};

        allocInfo.sType =
            VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;

        allocInfo.allocationSize =
            memRequirements.size;

        allocInfo.memoryTypeIndex =
            findMemoryType(
                memRequirements.memoryTypeBits,
                properties);

        if (vkAllocateMemory(
            device_,
            &allocInfo,
            nullptr,
            &bufferMemory) != VK_SUCCESS) {
            throw std::runtime_error(
                "failed to allocate vertex buffer memory!");
        }

        vkBindBufferMemory(
            device_,
            buffer,
            bufferMemory,
            0);
    }

    VkCommandBuffer RaptorDevice::beginSingleTimeCommands() {
        VkCommandBufferAllocateInfo allocInfo{};

        allocInfo.sType =
            VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;

        allocInfo.level =
            VK_COMMAND_BUFFER_LEVEL_PRIMARY;

        allocInfo.commandPool = commandPool;
        allocInfo.commandBufferCount = 1;

        VkCommandBuffer commandBuffer;

        vkAllocateCommandBuffers(
            device_,
            &allocInfo,
            &commandBuffer);

        VkCommandBufferBeginInfo beginInfo{};

        beginInfo.sType =
            VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;

        beginInfo.flags =
            VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

        vkBeginCommandBuffer(
            commandBuffer,
            &beginInfo);

        return commandBuffer;
    }

    void RaptorDevice::endSingleTimeCommands(
        VkCommandBuffer commandBuffer) {
        vkEndCommandBuffer(commandBuffer);

        VkSubmitInfo submitInfo{};

        submitInfo.sType =
            VK_STRUCTURE_TYPE_SUBMIT_INFO;

        submitInfo.commandBufferCount = 1;
        submitInfo.pCommandBuffers = &commandBuffer;

        vkQueueSubmit(
            graphicsQueue_,
            1,
            &submitInfo,
            VK_NULL_HANDLE);

        vkQueueWaitIdle(graphicsQueue_);

        vkFreeCommandBuffers(
            device_,
            commandPool,
            1,
            &commandBuffer);
    }

    void RaptorDevice::copyBuffer(
        VkBuffer srcBuffer,
        VkBuffer dstBuffer,
        VkDeviceSize size) {
        VkCommandBuffer commandBuffer =
            beginSingleTimeCommands();

        VkBufferCopy copyRegion{};

        copyRegion.srcOffset = 0;
        copyRegion.dstOffset = 0;
        copyRegion.size = size;

        vkCmdCopyBuffer(
            commandBuffer,
            srcBuffer,
            dstBuffer,
            1,
            &copyRegion);

        endSingleTimeCommands(commandBuffer);
    }

    void RaptorDevice::copyBufferToImage(
        VkBuffer buffer,
        VkImage image,
        uint32_t width,
        uint32_t height,
        uint32_t layerCount) {
        VkCommandBuffer commandBuffer =
            beginSingleTimeCommands();

        VkBufferImageCopy region{};

        region.bufferOffset = 0;
        region.bufferRowLength = 0;
        region.bufferImageHeight = 0;

        region.imageSubresource.aspectMask =
            VK_IMAGE_ASPECT_COLOR_BIT;

        region.imageSubresource.mipLevel = 0;
        region.imageSubresource.baseArrayLayer = 0;
        region.imageSubresource.layerCount = layerCount;

        region.imageOffset = { 0, 0, 0 };
        region.imageExtent = { width, height, 1 };

        vkCmdCopyBufferToImage(
            commandBuffer,
            buffer,
            image,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            1,
            &region);

        endSingleTimeCommands(commandBuffer);
    }

    void RaptorDevice::createImageWithInfo(
        const VkImageCreateInfo& imageInfo,
        VkMemoryPropertyFlags properties,
        VkImage& image,
        VkDeviceMemory& imageMemory) {
        if (vkCreateImage(
            device_,
            &imageInfo,
            nullptr,
            &image) != VK_SUCCESS) {
            throw std::runtime_error(
                "failed to create image!");
        }

        VkMemoryRequirements memRequirements;

        vkGetImageMemoryRequirements(
            device_,
            image,
            &memRequirements);

        VkMemoryAllocateInfo allocInfo{};

        allocInfo.sType =
            VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;

        allocInfo.allocationSize =
            memRequirements.size;

        allocInfo.memoryTypeIndex =
            findMemoryType(
                memRequirements.memoryTypeBits,
                properties);

        if (vkAllocateMemory(
            device_,
            &allocInfo,
            nullptr,
            &imageMemory) != VK_SUCCESS) {
            throw std::runtime_error(
                "failed to allocate image memory!");
        }

        if (vkBindImageMemory(
            device_,
            image,
            imageMemory,
            0) != VK_SUCCESS) {
            throw std::runtime_error(
                "failed to bind image memory!");
        }
    }


} // namespace rap
