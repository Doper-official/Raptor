#include "systems/vsm_page_marking_system.hpp"

#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace rap {
    namespace {
        std::vector<char> readSpirv(const std::string& path) {
            std::ifstream file(path, std::ios::ate | std::ios::binary);
            if (!file.is_open()) {
                throw std::runtime_error("Failed to open compute shader: " + path);
            }

            const auto size = static_cast<size_t>(file.tellg());
            if (size == 0 || size % sizeof(uint32_t) != 0) {
                throw std::runtime_error("Invalid SPIR-V file: " + path);
            }

            std::vector<char> code(size);
            file.seekg(0);
            file.read(code.data(), static_cast<std::streamsize>(size));
            if (!file) {
                throw std::runtime_error("Failed to read compute shader: " + path);
            }
            return code;
        }
    }

    VsmPageMarkingSystem::VsmPageMarkingSystem(RaptorDevice& device)
        : device{device} {
        createBuffers();
        createDescriptors();
        createPipeline();
    }

    VsmPageMarkingSystem::~VsmPageMarkingSystem() {
        if (pipeline != VK_NULL_HANDLE) {
            vkDestroyPipeline(device.device(), pipeline, nullptr);
        }
        if (pipelineLayout != VK_NULL_HANDLE) {
            vkDestroyPipelineLayout(device.device(), pipelineLayout, nullptr);
        }
    }

    void VsmPageMarkingSystem::createBuffers() {
        constexpr VkDeviceSize bytes =
            sizeof(uint32_t) * VIRTUAL_PAGE_TOTAL;

        for (auto& buffer : requestBuffers) {
            buffer = std::make_unique<RapBuffer>(
                device,
                bytes,
                1,
                VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                    VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        }
    }

    void VsmPageMarkingSystem::createDescriptors() {
        descriptorSetLayout = RaptorDescriptorSetLayout::Builder{device}
            .addBinding(
                0,
                VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                VK_SHADER_STAGE_COMPUTE_BIT)
            .addBinding(
                1,
                VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                VK_SHADER_STAGE_COMPUTE_BIT)
            .build();

        descriptorPool = RaptorDescriptorPool::Builder{device}
            .addPoolSize(
                VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                RaptorSwapChain::MAX_FRAMES_IN_FLIGHT)
            .addPoolSize(
                VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                RaptorSwapChain::MAX_FRAMES_IN_FLIGHT)
            .setMaxSets(RaptorSwapChain::MAX_FRAMES_IN_FLIGHT)
            .build();

        for (uint32_t i = 0; i < RaptorSwapChain::MAX_FRAMES_IN_FLIGHT; ++i) {
            if (!descriptorPool->allocateDescriptor(
                descriptorSetLayout->getDescriptorSetLayout(),
                descriptorSets[i])) {
                throw std::runtime_error("Failed to allocate VSM page-marking descriptor set");
            }

            const VkDescriptorBufferInfo bufferInfo =
                requestBuffers[i]->descriptorInfo();

            VkWriteDescriptorSet bufferWrite{};
            bufferWrite.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            bufferWrite.dstSet = descriptorSets[i];
            bufferWrite.dstBinding = 1;
            bufferWrite.descriptorCount = 1;
            bufferWrite.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            bufferWrite.pBufferInfo = &bufferInfo;

            vkUpdateDescriptorSets(device.device(), 1, &bufferWrite, 0, nullptr);
        }
    }

    void VsmPageMarkingSystem::createPipeline() {
        VkPushConstantRange pushRange{};
        pushRange.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
        pushRange.offset = 0;
        pushRange.size = sizeof(PushConstants);

        VkPipelineLayoutCreateInfo layoutInfo{};
        layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        layoutInfo.setLayoutCount = 1;
        const VkDescriptorSetLayout setLayout =
            descriptorSetLayout->getDescriptorSetLayout();
        layoutInfo.pSetLayouts = &setLayout;
        layoutInfo.pushConstantRangeCount = 1;
        layoutInfo.pPushConstantRanges = &pushRange;

        if (vkCreatePipelineLayout(
            device.device(), &layoutInfo, nullptr, &pipelineLayout) != VK_SUCCESS) {
            throw std::runtime_error("Failed to create VSM page-marking pipeline layout");
        }

        const auto code = readSpirv("shaders/vsm_page_marking.comp.spv");

        VkShaderModuleCreateInfo moduleInfo{};
        moduleInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        moduleInfo.codeSize = code.size();
        moduleInfo.pCode = reinterpret_cast<const uint32_t*>(code.data());

        VkShaderModule shaderModule = VK_NULL_HANDLE;
        if (vkCreateShaderModule(
            device.device(), &moduleInfo, nullptr, &shaderModule) != VK_SUCCESS) {
            throw std::runtime_error("Failed to create VSM page-marking shader module");
        }

        VkPipelineShaderStageCreateInfo stage{};
        stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        stage.module = shaderModule;
        stage.pName = "main";

        VkComputePipelineCreateInfo pipelineInfo{};
        pipelineInfo.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
        pipelineInfo.stage = stage;
        pipelineInfo.layout = pipelineLayout;

        const VkResult result = vkCreateComputePipelines(
            device.device(),
            VK_NULL_HANDLE,
            1,
            &pipelineInfo,
            nullptr,
            &pipeline);

        vkDestroyShaderModule(device.device(), shaderModule, nullptr);

        if (result != VK_SUCCESS) {
            throw std::runtime_error("Failed to create VSM page-marking compute pipeline");
        }
    }

    void VsmPageMarkingSystem::mark(
        VkCommandBuffer commandBuffer,
        VkImageView depthImageView,
        VkSampler depthSampler,
        VkExtent2D depthExtent,
        const glm::mat4& inverseViewProjection,
        const glm::mat4& lightViewProjection,
        uint32_t frameIndex) {

        if (frameIndex >= RaptorSwapChain::MAX_FRAMES_IN_FLIGHT) {
            throw std::runtime_error("VSM page-marking frame index out of range");
        }
        if (depthImageView == VK_NULL_HANDLE ||
            depthSampler == VK_NULL_HANDLE ||
            depthExtent.width == 0 ||
            depthExtent.height == 0) {
            throw std::runtime_error("Invalid G-buffer depth input for VSM page marking");
        }

        VkDescriptorImageInfo imageInfo{};
        imageInfo.sampler = depthSampler;
        imageInfo.imageView = depthImageView;
        imageInfo.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;

        VkWriteDescriptorSet imageWrite{};
        imageWrite.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        imageWrite.dstSet = descriptorSets[frameIndex];
        imageWrite.dstBinding = 0;
        imageWrite.descriptorCount = 1;
        imageWrite.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        imageWrite.pImageInfo = &imageInfo;
        vkUpdateDescriptorSets(device.device(), 1, &imageWrite, 0, nullptr);

        const VkDeviceSize bufferSize =
            sizeof(uint32_t) * VIRTUAL_PAGE_TOTAL;

        vkCmdFillBuffer(
            commandBuffer,
            requestBuffers[frameIndex]->getBuffer(),
            0,
            bufferSize,
            0u);

        VkBufferMemoryBarrier clearToCompute{};
        clearToCompute.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
        clearToCompute.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        clearToCompute.dstAccessMask = VK_ACCESS_SHADER_READ_BIT |
            VK_ACCESS_SHADER_WRITE_BIT;
        clearToCompute.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        clearToCompute.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        clearToCompute.buffer = requestBuffers[frameIndex]->getBuffer();
        clearToCompute.offset = 0;
        clearToCompute.size = bufferSize;

        vkCmdPipelineBarrier(
            commandBuffer,
            VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            0,
            0, nullptr,
            1, &clearToCompute,
            0, nullptr);

        // Geometry pass dependency makes depth writes visible to shader reads.
        PushConstants constants{};
        constants.inverseViewProjection = inverseViewProjection;
        constants.lightViewProjection = lightViewProjection;

        vkCmdBindPipeline(
            commandBuffer,
            VK_PIPELINE_BIND_POINT_COMPUTE,
            pipeline);

        vkCmdBindDescriptorSets(
            commandBuffer,
            VK_PIPELINE_BIND_POINT_COMPUTE,
            pipelineLayout,
            0,
            1,
            &descriptorSets[frameIndex],
            0,
            nullptr);

        vkCmdPushConstants(
            commandBuffer,
            pipelineLayout,
            VK_SHADER_STAGE_COMPUTE_BIT,
            0,
            sizeof(PushConstants),
            &constants);

        constexpr uint32_t GROUP_SIZE = 8;
        vkCmdDispatch(
            commandBuffer,
            (depthExtent.width + GROUP_SIZE - 1) / GROUP_SIZE,
            (depthExtent.height + GROUP_SIZE - 1) / GROUP_SIZE,
            1);

        VkBufferMemoryBarrier computeToNext{};
        computeToNext.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
        computeToNext.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        computeToNext.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        computeToNext.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        computeToNext.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        computeToNext.buffer = requestBuffers[frameIndex]->getBuffer();
        computeToNext.offset = 0;
        computeToNext.size = bufferSize;

        vkCmdPipelineBarrier(
            commandBuffer,
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            0,
            0, nullptr,
            1, &computeToNext,
            0, nullptr);
    }

    VkBuffer VsmPageMarkingSystem::getRequestBuffer(uint32_t frameIndex) const {
        if (frameIndex >= RaptorSwapChain::MAX_FRAMES_IN_FLIGHT) {
            throw std::runtime_error("VSM page-marking frame index out of range");
        }
        return requestBuffers[frameIndex]->getBuffer();
    }

} // namespace rap
